#include "scene/sceneLoader.h"
#include <algorithm>
#include <iostream>
#include <unordered_map>
#include "core/assert.h"
#include "core/log.h"
#include "scene/sceneNodes.h"

#include <glm/gtc/matrix_transform.hpp>
#include <glm/gtc/quaternion.hpp>
#include <glm/gtc/type_ptr.hpp>

#define TINYGLTF_IMPLEMENTATION
#define STB_IMAGE_IMPLEMENTATION
#define STB_IMAGE_WRITE_IMPLEMENTATION
#include "tiny_gltf.h"

namespace caldera {

namespace {

// Appends one triangle primitive's vertices and indices to the shared scene
// buffers. Indices stay local to the primitive; vertexOffset rebases them.
PrimitiveData appendPrimitive(const tinygltf::Model& model,
                              const tinygltf::Primitive& primitive,
                              uint32_t material_index, Scene& scene) {
  const uint32_t firstVertex = static_cast<uint32_t>(scene.vertices.size());
  PrimitiveData data{.firstIndex = static_cast<uint32_t>(scene.indices.size()),
                     .vertexOffset = static_cast<int32_t>(firstVertex),
                     .materialIndex = material_index};
  std::unordered_map<Vertex, uint32_t> uniqueVertices;

  const tinygltf::Accessor& posAccessor =
    model.accessors[primitive.attributes.at("POSITION")];
  const tinygltf::BufferView& posBufferView =
    model.bufferViews[posAccessor.bufferView];
  const tinygltf::Buffer& posBuffer = model.buffers[posBufferView.buffer];

  // A primitive without indices draws its vertices in order.
  const bool hasIndices = primitive.indices >= 0;
  const tinygltf::Accessor& indexAccessor =
    hasIndices ? model.accessors[primitive.indices] : posAccessor;
  const unsigned char* indexData = nullptr;
  if (hasIndices) {
    const tinygltf::BufferView& indexBufferView =
      model.bufferViews[indexAccessor.bufferView];
    indexData = &model.buffers[indexBufferView.buffer]
                   .data[indexBufferView.byteOffset + indexAccessor.byteOffset];
  }

  bool hasTexCoords =
    primitive.attributes.find("TEXCOORD_0") != primitive.attributes.end();
  const tinygltf::Accessor* texCoordAccessor = nullptr;
  const tinygltf::BufferView* texCoordBufferView = nullptr;
  const tinygltf::Buffer* texCoordBuffer = nullptr;
  if (hasTexCoords) {
    texCoordAccessor = &model.accessors[primitive.attributes.at("TEXCOORD_0")];
    texCoordBufferView = &model.bufferViews[texCoordAccessor->bufferView];
    texCoordBuffer = &model.buffers[texCoordBufferView->buffer];
  }

  bool hasNormals =
    primitive.attributes.find("NORMAL") != primitive.attributes.end();
  const tinygltf::Accessor* normalAccessor = nullptr;
  const tinygltf::BufferView* normalBufferView = nullptr;
  const tinygltf::Buffer* normalBuffer = nullptr;
  if (hasNormals) {
    normalAccessor = &model.accessors[primitive.attributes.at("NORMAL")];
    normalBufferView = &model.bufferViews[normalAccessor->bufferView];
    normalBuffer = &model.buffers[normalBufferView->buffer];
  }

  for (size_t i = 0; i < indexAccessor.count; i++) {
    uint32_t index = static_cast<uint32_t>(i);
    if (hasIndices) {
      if (indexAccessor.componentType ==
          TINYGLTF_COMPONENT_TYPE_UNSIGNED_SHORT) {
        index = reinterpret_cast<const uint16_t*>(indexData)[i];
      } else if (indexAccessor.componentType ==
                 TINYGLTF_COMPONENT_TYPE_UNSIGNED_INT) {
        index = reinterpret_cast<const uint32_t*>(indexData)[i];
      } else if (indexAccessor.componentType ==
                 TINYGLTF_COMPONENT_TYPE_UNSIGNED_BYTE) {
        index = reinterpret_cast<const uint8_t*>(indexData)[i];
      }
    }

    Vertex vertex{};

    size_t posStride = posAccessor.ByteStride(posBufferView);
    if (posStride == 0)
      posStride = sizeof(float) * 3;
    const float* pos = reinterpret_cast<const float*>(
      &posBuffer.data[posBufferView.byteOffset + posAccessor.byteOffset +
                      index * posStride]);
    vertex.pos = {pos[0], pos[1], pos[2]};

    if (hasNormals) {
      size_t normalStride = normalAccessor->ByteStride(*normalBufferView);
      if (normalStride == 0)
        normalStride = sizeof(float) * 3;
      const float* normal = reinterpret_cast<const float*>(
        &normalBuffer->data[normalBufferView->byteOffset +
                            normalAccessor->byteOffset + index * normalStride]);
      vertex.normal = {normal[0], normal[1], normal[2]};
    } else {
      vertex.normal = {0.0f, 0.0f, 1.0f};
    }

    if (hasTexCoords) {
      size_t uvStride = texCoordAccessor->ByteStride(*texCoordBufferView);
      if (uvStride == 0)
        uvStride = sizeof(float) * 2;
      const float* uv = reinterpret_cast<const float*>(
        &texCoordBuffer->data[texCoordBufferView->byteOffset +
                              texCoordAccessor->byteOffset + index * uvStride]);
      vertex.uv = {uv[0], uv[1]};
    } else {
      vertex.uv = {0.0f, 0.0f};
    }

    vertex.color = {1.0f, 1.0f, 1.0f};

    const uint32_t localIndex =
      static_cast<uint32_t>(scene.vertices.size()) - firstVertex;
    const auto [it, inserted] = uniqueVertices.try_emplace(vertex, localIndex);
    if (inserted)
      scene.vertices.push_back(vertex);
    scene.indices.push_back(it->second);
  }

  data.indexCount =
    static_cast<uint32_t>(scene.indices.size()) - data.firstIndex;
  return data;
}

// glTF gives a node's local transform either as a matrix or as TRS.
glm::mat4 localMatrix(const tinygltf::Node& node) {
  if (node.matrix.size() == 16)
    return glm::mat4(glm::make_mat4(node.matrix.data()));  // both column-major

  glm::mat4 translation{1.0f};
  glm::mat4 rotation{1.0f};
  glm::mat4 scale{1.0f};
  if (node.translation.size() == 3)
    translation = glm::translate(
      glm::mat4(1.0f), glm::vec3(glm::make_vec3(node.translation.data())));
  if (node.rotation.size() == 4)  // glTF stores xyzw; glm::quat takes wxyz
    rotation = glm::mat4_cast(glm::quat(static_cast<float>(node.rotation[3]),
                                        static_cast<float>(node.rotation[0]),
                                        static_cast<float>(node.rotation[1]),
                                        static_cast<float>(node.rotation[2])));
  if (node.scale.size() == 3)
    scale =
      glm::scale(glm::mat4(1.0f), glm::vec3(glm::make_vec3(node.scale.data())));
  return translation * rotation * scale;
}

// Debug dump of the raw per-node arrays, as stored; validates nothing. Arrays
// may disagree in size (a broken addNode), so each column prints what exists.
void logHierarchy(const Scene& scene) {
  // shortcut: first 64 rows only, so bistro doesn't flood the log; add a
  // filter if a big scene needs inspecting.
  constexpr size_t kMaxRows = 64;
  logInfo("hierarchy: %zu, local: %zu, world: %zu, meshIndex: %zu, names: %zu",
          scene.hierarchy.size(), scene.localTransforms.size(),
          scene.worldTransforms.size(), scene.meshIndexList.size(),
          scene.nodeNames.size());
  logInfo("  id parent first  next  last level  mesh  name");
  const size_t rows = std::min(scene.hierarchy.size(), kMaxRows);
  for (size_t i = 0; i < rows; ++i) {
    const Hierarchy& h = scene.hierarchy[i];
    logInfo("%4zu %6d %5d %5d %5d %5d %5d  %s", i, h.parent, h.firstChild,
            h.nextSibling, h.lastSibling, h.level,
            i < scene.meshIndexList.size() ? scene.meshIndexList[i] : -99,
            i < scene.nodeNames.size() ? scene.nodeNames[i].c_str() : "?");
  }
  if (scene.hierarchy.size() > rows)
    logInfo("  ... %zu more", scene.hierarchy.size() - rows);
}

int32_t addSubtree(const tinygltf::Model& model, int gltf_node, int32_t parent,
                   int32_t level, Scene& scene) {
  const tinygltf::Node& node = model.nodes[gltf_node];
  const int32_t id = addNode(scene, parent, level);
  const size_t size = static_cast<size_t>(id) + 1;
  const bool contractHeld =
    id >= 0 && scene.nodeNames.size() == size &&
    scene.hierarchy.size() == size && scene.localTransforms.size() == size &&
    scene.worldTransforms.size() == size && scene.meshIndexList.size() == size;
  if (!contractHeld) {
    logError("addNode(parent %d, level %d) returned id %d", parent, level, id);
    logHierarchy(scene);
  }
  CALDERA_ASSERT_MSG(contractHeld,
                     "addNode broke its contract: every per-node array must "
                     "grow by one and the id must be the old size");

  scene.localTransforms[id] = localMatrix(node);
  scene.meshIndexList[id] = node.mesh;
  scene.nodeNames[id] =
    node.name.empty() ? "node " + std::to_string(gltf_node) : node.name;

  for (int child : node.children)
    addSubtree(model, child, id, level + 1, scene);
  return id;
}

}  // namespace

Scene SceneLoader::load(const std::string& path) {
  tinygltf::Model model;
  tinygltf::TinyGLTF loader;
  std::string err;
  std::string warn;

  // .glb is a binary container; .gltf is JSON. tinygltf has a separate entry
  // point per form, so dispatch on the extension instead of only ever
  // parsing ASCII (which silently failed to open every .glb launch option).
  const bool isBinary =
    path.size() >= 4 && path.compare(path.size() - 4, 4, ".glb") == 0;
  const bool loaded = isBinary
                        ? loader.LoadBinaryFromFile(&model, &err, &warn, path)
                        : loader.LoadASCIIFromFile(&model, &err, &warn, path);

  if (!warn.empty())
    std::cout << "glTF warning: " << warn << "\n";
  if (!err.empty())
    std::cout << "glTF error: " << err << "\n";
  CALDERA_ASSERT_MSG(loaded, "Failed to load glTF model '%s': %s", path.c_str(),
                     err.empty() ? "(no detail)" : err.c_str());

  Scene scene;

  // Absent textures and absent materials both resolve to a white image
  // appended after the glTF images (the glTF default base color is white).
  const uint32_t whiteImage = static_cast<uint32_t>(model.images.size());
  bool needsWhiteImage = false;

  for (const auto& material : model.materials) {
    const int texture = material.pbrMetallicRoughness.baseColorTexture.index;
    const int image = texture >= 0 ? model.textures[texture].source : -1;
    needsWhiteImage |= image < 0;
    scene.materials.push_back(
      {.baseColorTexture =
         image >= 0 ? static_cast<uint32_t>(image) : whiteImage});
  }
  const uint32_t defaultMaterial =
    static_cast<uint32_t>(model.materials.size());
  bool needsDefaultMaterial = false;

  uint32_t skippedPrimitives = 0;
  for (const auto& gltfMesh : model.meshes) {
    Mesh mesh{.firstPrimitive = static_cast<uint32_t>(scene.primitives.size())};
    for (const auto& primitive : gltfMesh.primitives) {
      // Topology is pipeline state; the one pipeline draws triangle lists.
      if (primitive.mode != TINYGLTF_MODE_TRIANGLES) {
        logWarn(
          "glTF mesh '%s': skipping primitive with mode %d (only "
          "triangles, mode 4, are supported)",
          gltfMesh.name.c_str(), primitive.mode);
        ++skippedPrimitives;
        continue;
      }
      needsDefaultMaterial |= primitive.material < 0;
      const uint32_t materialIndex =
        primitive.material >= 0 ? static_cast<uint32_t>(primitive.material)
                                : defaultMaterial;
      scene.primitives.push_back(
        appendPrimitive(model, primitive, materialIndex, scene));
    }
    mesh.primitiveCount =
      static_cast<uint32_t>(scene.primitives.size()) - mesh.firstPrimitive;
    scene.meshes.push_back(mesh);
  }

  if (needsDefaultMaterial) {
    scene.materials.push_back({.baseColorTexture = whiteImage});
    needsWhiteImage = true;
  }

  scene.images.reserve(model.images.size() + 1);
  for (const auto& image : model.images) {
    scene.images.push_back(ImageData{
      .width = image.width, .height = image.height, .pixels = image.image});
  }
  if (needsWhiteImage)
    scene.images.push_back(
      ImageData{.width = 1, .height = 1, .pixels = {255, 255, 255, 255}});

  logInfo(
    "glTF '%s': %zu nodes, %zu meshes, %zu primitives (%u skipped), "
    "%zu materials, %zu images",
    path.c_str(), model.nodes.size(), scene.meshes.size(),
    scene.primitives.size(), skippedPrimitives, scene.materials.size(),
    scene.images.size());

  if (model.scenes.empty()) {
    logWarn("glTF '%s' has no scenes; nothing to draw", path.c_str());
    return scene;
  }
  const tinygltf::Scene& gltfScene =
    model.scenes[model.defaultScene >= 0 ? model.defaultScene : 0];
  std::vector<int32_t> roots;
  for (int root : gltfScene.nodes)
    roots.push_back(addSubtree(model, root, -1, 0, scene));
  logHierarchy(scene);
  reserveCapactiy(scene);

  for (int32_t root : roots)
    markAsChanged(scene, root);

  return scene;
}

}  // namespace caldera
