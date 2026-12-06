#include "scene/sceneNodes.h"
#include <cinttypes>
#include <cstdint>
#include <vector>
#include "core/assert.h"
#include "sceneLoader.h"

namespace caldera {

// Appends a node (parent -1 for a root) and links it into parent's child
// list. Grows every per-node array by one; returns the new id. Existing ids
// never change.
int32_t addNode(Scene& scene, int32_t parent, int32_t level) {
  Hierarchy newNode = Hierarchy{};

  int32_t newNodeID = static_cast<int32_t>(scene.hierarchy.size());
  newNode.level = level;
  newNode.parent = parent;
  if (parent < 0) {
    // this is a root node then
    newNode.parent = -1;
    newNode.firstChild = -1;
    newNode.nextSibling = -1;
    newNode.lastSibling = -1;
  } else {
    if (scene.hierarchy[parent].firstChild < 0) {
      scene.hierarchy[parent].firstChild = newNodeID;
      newNode.firstChild = -1;
      newNode.nextSibling = -1;
      newNode.lastSibling = newNodeID;
    } else {
      int firstChldId = scene.hierarchy[parent].firstChild;
      int lastSimblId = scene.hierarchy[firstChldId].lastSibling;
      scene.hierarchy[lastSimblId].nextSibling = newNodeID;
      scene.hierarchy[firstChldId].lastSibling = newNodeID;
      newNode.firstChild = -1;
      newNode.nextSibling = -1;
      newNode.lastSibling = -1;
    }
  }
  scene.nodeNames.push_back(std::string());
  scene.hierarchy.push_back(newNode);
  scene.localTransforms.push_back(glm::mat4(1.0f));
  scene.worldTransforms.push_back(glm::mat4(1.0f));
  scene.meshIndexList.push_back(-1);
  return newNodeID;
}

void reserveCapactiy(Scene& scene) {
  int maxLevel = -1;
  for (int i = 0; i < scene.hierarchy.size(); i++) {
    int currLevel = scene.hierarchy[i].level;
    if (currLevel > maxLevel) {
      maxLevel = currLevel;
    }
  }
  scene.needUpdateNodes.resize(maxLevel + 1);
}

// Queues the node and its whole subtree, each into its level's dirty list,
// for the next recalculateWorldTransforms().
void markAsChanged(Scene& scene, int32_t node) {
  int currLevel = scene.hierarchy[node].level;
  if (scene.hierarchy.size() == 0)
    return;
  scene.needUpdateNodes[currLevel].push_back(node);
  int firstChildId = scene.hierarchy[node].firstChild;
  if (firstChildId > 0) {
    int childLevel = scene.hierarchy[firstChildId].level;
    while (scene.hierarchy[firstChildId].nextSibling != -1) {
      markAsChanged(scene, firstChildId);
      firstChildId = scene.hierarchy[firstChildId].nextSibling;
    }
    markAsChanged(scene, firstChildId);
  }
}

// Level order puts every parent before its children. Lists are cleared
// (capacity kept), so a frame with no changes does no work.
void recalculateWorldTransforms(Scene& scene) {
  for (auto& elem : scene.needUpdateNodes[0]) {
    scene.worldTransforms[elem] = scene.localTransforms[elem];
  }

  for (int i = 1; i < scene.needUpdateNodes.size(); i++) {
    for (auto& elem : scene.needUpdateNodes[i]) {
      int parentId =
        scene.hierarchy[elem].parent;  // we guarantee that parent >= 0
      scene.worldTransforms[elem] =
        scene.worldTransforms[parentId] * scene.localTransforms[elem];
    }
  }

  for (auto& level : scene.needUpdateNodes) {
    level.clear();
  }
}

// One entry per draw = (node with a mesh) x (primitive of that mesh), built
// once after load. Both arrays have the same length and are indexed by the
// draw index i:
//   drawData[i]      -> uploaded to the GPU; the shader reads it through
//                       firstInstance == i (matrix index + material index).
//   primitiveIndexList[i] -> CPU only; index into scene.primitives, which the
//                       draw loop reads for indexCount/firstIndex/vertexOffset.
// Order: node id ascending, then the mesh's primitives in order. Nodes
// without a mesh produce no draws. materialIndex defaults to the primitive's
// material.
DrawList buildDrawList(const Scene& scene) {
  DrawList result;
  for (size_t i = 0; i < scene.worldTransforms.size(); i++) {
    int32_t meshId = scene.meshIndexList[i];
    if (meshId < 0)
      continue;
    uint32_t primitiveId = scene.meshes[meshId].firstPrimitive;
    uint32_t primCount = scene.meshes[meshId].primitiveCount;

    for (uint32_t j = 0; j < primCount; j++) {
      DrawData newData;
      newData.matrixIndex = i;
      newData.materialIndex = scene.primitives[primitiveId + j].materialIndex;
      result.primitiveIndexList.push_back(primitiveId + j);
      result.drawData.push_back(newData);
    }
  }
  return result;
}

}  // namespace caldera
