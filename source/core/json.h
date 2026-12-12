#pragma once
#include <string>

#include <glm/vec3.hpp>
#include <nlohmann/json.hpp>

// JSON is the format for every config and settings file (see ARCHITECTURE.md,
// load-bearing decisions). nlohmann/json reports bad keys and types by
// throwing Json::exception: a loader catches it, logs, and keeps its old state.

namespace caldera {

using Json = nlohmann::json;

// Logs and returns false on a missing file or a syntax error; out is untouched.
bool readJsonFile(const std::string& path, Json& out);
// Pretty-printed with a 2-space indent. Logs and returns false on failure.
bool writeJsonFile(const std::string& path, const Json& json);

}  // namespace caldera

// glm::vec3 <-> [x, y, z]. Lives in glm so nlohmann finds it through ADL.
namespace glm {
inline void to_json(nlohmann::json& json, const vec3& v) {
  json = {v.x, v.y, v.z};
}

inline void from_json(const nlohmann::json& json, vec3& v) {
  if (json.size() != 3)
    throw nlohmann::json::other_error::create(
      501, "expected [x, y, z], got " + json.dump(), &json);
  json.at(0).get_to(v.x);
  json.at(1).get_to(v.y);
  json.at(2).get_to(v.z);
}
}  // namespace glm
