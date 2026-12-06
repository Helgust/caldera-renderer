#pragma once
#include <cstddef>
#include <cstdint>
#include <vector>

#include "scene/sceneLoader.h"

namespace caldera {

// Contract: matrixIndex < Scene::worldTransforms.size();
// materialIndex < Scene::materials.size().
struct DrawData {
  uint32_t matrixIndex;
  uint32_t materialIndex;
};

struct DrawList {
  std::vector<DrawData> drawData;
  std::vector<uint32_t> primitiveIndexList;
};

static_assert(sizeof(DrawData) == 8, "Wrong sizeof!");
static_assert(alignof(DrawData) == 4, "Wrong align!");
static_assert(offsetof(DrawData, matrixIndex) == 0,
              "Wrong offset for matrixIndex!");
static_assert(offsetof(DrawData, materialIndex) == 4,
              "Wrong offset for materialIndex!");

// Contracts sit on each definition in sceneNodes.cpp.
int32_t addNode(Scene& scene, int32_t parent, int32_t level);
void reserveCapactiy(Scene& scene);
void markAsChanged(Scene& scene, int32_t node);
void recalculateWorldTransforms(Scene& scene);
DrawList buildDrawList(const Scene& scene);

}  // namespace caldera
