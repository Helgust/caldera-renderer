#include "scene/camera.h"

#include <cstdio>

#include <glm/gtc/matrix_transform.hpp>
#include <glm/gtc/quaternion.hpp>

#include "core/log.h"

namespace caldera {

glm::mat3 makeRotMatrix(const Camera& camera) {
  const glm::quat rotQuat =
    glm::angleAxis(camera.yaw, glm::vec3(0.0f, 1.0f, 0.0f)) *
    glm::angleAxis(camera.pitch, glm::vec3(1.0f, 0.0f, 0.0f)) *
    glm::angleAxis(camera.roll, glm::vec3(0.0f, 0.0f, 1.0f));
  return glm::mat3_cast(rotQuat);
}

void updateCamera(Camera& camera, const CameraInput& input, float dt) {
  camera.roll += -input.roll * camera.rollSpeed * dt;
  camera.pitch += -input.look.y * camera.lookSpeed;
  if (camera.pitch < -glm::half_pi<float>())
    camera.pitch = -glm::half_pi<float>();
  else if (camera.pitch > glm::half_pi<float>())
    camera.pitch = glm::half_pi<float>();
  camera.yaw += -input.look.x * camera.lookSpeed;

  camera.position += makeRotMatrix(camera) *
                     glm::vec3(input.move.x, input.move.y, -input.move.z) *
                     camera.moveSpeed * dt;
}

glm::mat4 viewMatrix(const Camera& camera) {
  const glm::mat4 t = glm::translate(glm::mat4(1.0f), -camera.position);
  const glm::mat4 r = glm::transpose(makeRotMatrix(camera));
  return r * t;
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
