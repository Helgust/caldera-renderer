#include "core/json.h"

#include <cstdio>

#include "core/log.h"

namespace caldera {

bool readJsonFile(const std::string& path, Json& out) {
  FILE* file = std::fopen(path.c_str(), "r");
  if (!file) {
    logError("json: can't read %s", path.c_str());
    return false;
  }
  try {
    Json json = Json::parse(file);
    std::fclose(file);
    out = std::move(json);
    return true;
  } catch (const Json::parse_error& e) {
    std::fclose(file);
    logError("json: %s: %s", path.c_str(), e.what());
    return false;
  }
}

bool writeJsonFile(const std::string& path, const Json& json) {
  FILE* file = std::fopen(path.c_str(), "w");
  if (!file) {
    logError("json: can't write %s", path.c_str());
    return false;
  }
  const std::string text = json.dump(2) + '\n';
  const bool ok = std::fwrite(text.data(), 1, text.size(), file) == text.size();
  if (std::fclose(file) != 0 || !ok) {
    logError("json: failed writing %s", path.c_str());
    return false;
  }
  return true;
}

}  // namespace caldera
