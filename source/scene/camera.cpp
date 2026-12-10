#include "scene/camera.h"

#include <cstdio>

#include <glm/gtc/matrix_transform.hpp>

#include "core/log.h"

namespace caldera {

void updateCamera(Camera& camera, const CameraInput& input, float dt) {
  // TODO(core): free-fly update from one frame of input.
  // - input.look (pixels) changes yaw and pitch, scaled by lookSpeed: mouse
  //   right turns right, mouse down (+y) looks down.
  // - input.roll changes roll at rollSpeed * dt.
  // - Looking straight up or down and pushing further never flips the view
  //   upside down.
  // - input.move moves position along the camera's current right/up/forward,
  //   as viewMatrix sees them, at moveSpeed * dt.
  // - Zero input leaves the camera exactly as it was (--bench relies on it).
  (void)camera;
  (void)input;
  (void)dt;
}

glm::mat4 viewMatrix(const Camera& camera) {
  // TODO(core): world -> view space, built from position and yaw/pitch/roll.
  // No glm::lookAt and no glm::eulerAngle*: compose the rotations yourself.
  // - Yaw turns around world +Y, pitch around the camera's own right, roll
  //   around its own view axis (the Dagor FlyMode order).
  // - Must fit main.cpp's glm::perspective: the default Camera has to give
  //   the same matrix as the placeholder below.
  // - shader.slang uses (float3x3)(view * model) for normals, so the upper
  //   3x3 must be a pure rotation.
  (void)camera;
  return glm::translate(glm::mat4(1.0f), glm::vec3{0.0f, 0.0f, -6.0f});
}

bool saveCameraPose(const Camera& camera, const std::string& path) {
  FILE* file = std::fopen(path.c_str(), "w");
  if (!file) {
    logError("camera: can't write %s", path.c_str());
    return false;
  }
  const Camera& c = camera;
  std::fprintf(file, "%.9g %.9g %.9g  %.9g %.9g %.9g  %.9g %.9g %.9g\n",
               c.position.x, c.position.y, c.position.z, c.yaw, c.pitch, c.roll,
               c.fovY, c.zNear, c.zFar);
  std::fclose(file);
  return true;
}

bool loadCameraPose(Camera& camera, const std::string& path) {
  FILE* file = std::fopen(path.c_str(), "r");
  if (!file) {
    logError("camera: can't read %s", path.c_str());
    return false;
  }
  Camera c = camera;
  const int read = std::fscanf(
    file, "%f %f %f %f %f %f %f %f %f", &c.position.x, &c.position.y,
    &c.position.z, &c.yaw, &c.pitch, &c.roll, &c.fovY, &c.zNear, &c.zFar);
  std::fclose(file);
  if (read != 9) {
    logError("camera: %s has %d of 9 numbers", path.c_str(), read);
    return false;
  }
  camera = c;
  return true;
}

}  // namespace caldera
