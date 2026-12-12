#include "scene/camera.h"

#include <glm/gtc/matrix_transform.hpp>
#include <glm/gtc/quaternion.hpp>

#include "core/json.h"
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
  const Json json = {
    {"position", camera.position}, {"yaw", camera.yaw},
    {"pitch", camera.pitch},       {"roll", camera.roll},
    {"fovY", camera.fovY},         {"zNear", camera.zNear},
    {"zFar", camera.zFar},
  };
  return writeJsonFile(path, json);
}

bool loadCameraPose(Camera& camera, const std::string& path) {
  Json json;
  if (!readJsonFile(path, json))
    return false;
  Camera c = camera;
  try {
    // at() throws on a missing key: a partial pose is an error, not defaults.
    json.at("position").get_to(c.position);
    json.at("yaw").get_to(c.yaw);
    json.at("pitch").get_to(c.pitch);
    json.at("roll").get_to(c.roll);
    json.at("fovY").get_to(c.fovY);
    json.at("zNear").get_to(c.zNear);
    json.at("zFar").get_to(c.zFar);
  } catch (const Json::exception& e) {
    logError("camera: %s: %s", path.c_str(), e.what());
    return false;
  }
  camera = c;
  return true;
}

}  // namespace caldera
