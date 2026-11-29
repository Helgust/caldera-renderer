#include "scene/sceneNodes.h"
#include <cinttypes>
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
  scene.meshIndex.push_back(-1);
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

// TODO(core): one DrawData per (node with a mesh) x (primitive of that mesh).
// Called once after load; main.cpp uploads the result to the drawData buffer
// in this exact order, and the draw loop's firstInstance must be the index
// into it. materialIndex defaults to the primitive's material.
// Stub: an empty list, so nothing is drawn.
std::vector<DrawData> buildDrawData(const Scene& scene) {
  return {};
}

}  // namespace caldera
