#pragma once
#include <cstddef>
#include <cstdint>
#include <string>
#include <vector>

#define GLM_ENABLE_EXPERIMENTAL
#include <glm/glm.hpp>
#include <glm/gtx/hash.hpp>

namespace caldera {

struct Vertex {
  glm::vec3 pos;
  glm::vec3 normal;
  glm::vec2 uv;
  glm::vec3 color;

  // Exact (bit-for-bit) equality. Two requirements force this:
  //   1. unordered_map needs equal keys to hash equal; std::hash below hashes
  //      raw float bits, so equality must match those exact bits.
  //   2. epsilon equality isn't transitive, so it's not a valid equivalence
  //      relation for a hashed container in the first place.
  // Identical glTF vertices are bit-identical, so no tolerance is needed.
  bool operator==(const Vertex& other) const {
    return pos == other.pos && normal == other.normal && uv == other.uv &&
           color == other.color;
  }
};

}  // namespace caldera

// Hash must live in std:: — specialise on the fully-qualified type
namespace std {
template <>
struct hash<caldera::Vertex> {
  size_t operator()(caldera::Vertex const& v) const {
    return ((hash<glm::vec3>()(v.pos) ^ (hash<glm::vec3>()(v.normal) << 1)) >>
            1) ^
           (hash<glm::vec3>()(v.color) << 1) ^ (hash<glm::vec2>()(v.uv) << 1);
  }
};
}  // namespace std

namespace caldera {

struct ImageData {
  int width{0};
  int height{0};
  std::vector<unsigned char> pixels;
};

// Groups the primitives a node references; they sit contiguously in
// Scene::primitives. Indexed by glTF mesh index.
struct Mesh {
  uint32_t firstPrimitive{0};
  uint32_t primitiveCount{0};
};

// TODO(core): CPU/GPU layout of PrimitiveData (CLR-50 "Open"). Only the
// ticket's fields are declared here so the loader can fill them. Yours:
// padding, a static_assert on sizeof/offsetof, and the Slang mirror, proven
// equal (reflection or a probe shader).
// Contract: firstIndex/indexCount select the range in Scene::indices;
// vertexOffset is added to each index to reach Scene::vertices;
// materialIndex < Scene::materials.size().
struct PrimitiveData {
  uint32_t firstIndex;
  uint32_t indexCount;
  int32_t vertexOffset;
  uint32_t materialIndex;
};

// Uploaded as-is to the materials buffer; the Slang mirror is part of the
// shader-indexing hole in shader.slang.
struct Material {
  uint32_t baseColorTexture;  // slot in the bindless textures[] array
};

// Node links as indices into the per-node arrays, -1 for none. lastSibling is
// kept on the first child only, so appending a sibling is O(1).
struct Hierarchy {
  int parent;
  int firstChild;
  int nextSibling;
  int lastSibling;
  int level;
};

struct Scene {
  std::vector<Vertex> vertices;
  std::vector<uint32_t> indices;
  std::vector<ImageData> images;
  std::vector<Material> materials;
  std::vector<PrimitiveData> primitives;
  std::vector<Mesh> meshes;

  // Per node, all the same length: addNode() grows every one of them, and a
  // node's id is the index it returned.
  std::vector<Hierarchy> hierarchy;
  std::vector<glm::mat4> localTransforms;
  std::vector<glm::mat4> worldTransforms;
  std::vector<int32_t> meshIndex;  // into meshes, -1 if the node has no mesh
  std::vector<std::string> nodeNames;

  // Dirty nodes per hierarchy level, filled by markAsChanged() and drained
  // by recalculateWorldTransforms().
  std::vector<std::vector<int>> needUpdateNodes;
};

class SceneLoader {
 public:
  Scene load(const std::string& path);
};

}  // namespace caldera
