#pragma once
#include <cstdint>
#include <vector>

#include "scene/sceneLoader.h"

namespace caldera {

// TODO(core): CPU/GPU layout of DrawData (CLR-50 "Open"). Only the ticket's
// fields are declared so main.cpp can size and upload the buffer. Yours: the
// reserved flags word and padding, a static_assert on sizeof/offsetof, and the
// Slang mirror, proven equal (reflection or a probe reading drawData[1]).
// Contract: matrixIndex < Scene::worldTransforms.size();
// materialIndex < Scene::materials.size().
struct DrawData {
  uint32_t matrixIndex;
  uint32_t materialIndex;
};

// Contracts sit on each definition in sceneNodes.cpp.
int32_t addNode(Scene& scene, int32_t parent, int32_t level);
void reserveCapactiy(Scene& scene);
void markAsChanged(Scene& scene, int32_t node);
void recalculateWorldTransforms(Scene& scene);
std::vector<DrawData> buildDrawData(const Scene& scene);

}  // namespace caldera
