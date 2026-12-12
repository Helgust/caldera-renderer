#pragma once
#include <string>

#include <glm/glm.hpp>

#include "input/input.h"

namespace caldera {

// Free-fly camera in the style of Dagor's FlyMode: orientation is three
// angles, and the rotation is rebuilt from them every frame. All zero = the
// old fixed view: looking at the origin from 6 units back, +Y up.
struct Camera {
  glm::vec3 position{0.0f, 0.0f, 6.0f};
  float yaw{0.0f};        // radians, + turns left (around world +Y)
  float pitch{0.0f};      // radians, + looks up
  float roll{0.0f};       // radians, + image turns clockwise on screen
  float fovY{0.785398f};  // radians (45 degrees)
  float zNear{0.1f};
  float zFar{32.0f};
  float moveSpeed{2.0f};    // world units per second
  float lookSpeed{0.005f};  // radians per pixel of mouse motion
  float rollSpeed{1.5f};    // radians per second
};

void updateCamera(Camera& camera, const CameraInput& input, float dt);
glm::mat4 viewMatrix(const Camera& camera);
glm::mat3 makeRotMatrix(const Camera& camera);

// Pose = position, yaw, pitch, roll, fovY, zNear, zFar, as a JSON object
// keyed by the member names (angles in radians).
bool saveCameraPose(const Camera& camera, const std::string& path);
// Leaves the camera untouched and returns false on a missing or bad file.
bool loadCameraPose(Camera& camera, const std::string& path);

}  // namespace caldera
