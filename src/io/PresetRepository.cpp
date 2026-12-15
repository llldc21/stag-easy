#include "io/PresetRepository.hpp"

#include <json-c/json.h>

#include <algorithm>
#include <system_error>

#include "core/Types.hpp"
#include "io/FileUtil.hpp"
#include "io/Json.hpp"
#include "io/Migrations.hpp"

namespace stag {

namespace {

json::Owned parseJson(const std::string& text) {
  json_tokener* tokener = json_tokener_new();
  json_object* root = json_tokener_parse_ex(tokener, text.c_str(), static_cast<int>(text.size()));
  const bool ok = json_tokener_get_error(tokener) == json_tokener_success && root;
  json_tokener_free(tokener);
  if (!ok) {
    if (root) {
      json_object_put(root);
    }
    return json::Owned();
  }
  return json::Owned(root);
}

std::string joinWarnings(const std::vector<std::string>& warnings) {
  std::string out;
  for (const std::string& warning : warnings) {
    if (!out.empty()) {
      out += "; ";
    }
    out += warning;
  }
  return out;
}

} // namespace

PresetRepository::PresetRepository(std::filesystem::path dir) : dir_(std::move(dir)) {}

bool PresetRepository::validId(const std::string& id) {
  if (id.empty() || id.size() > 128) {
    return false;
  }
  return id.find('/') == std::string::npos && id.find('\\') == std::string::npos &&
         id != "." && id != "..";
}

std::filesystem::path PresetRepository::pathFor(const std::string& id) const {
  return dir_ / (id + ".json");
}

PresetLoadResult PresetRepository::load(const std::string& id) const {
  PresetLoadResult result;
  if (!validId(id)) {
    result.status = LoadStatus::Corrupt;
    result.message = "invalid preset id";
    return result;
  }
  const std::filesystem::path path = pathFor(id);
  std::error_code ec;
  if (!std::filesystem::exists(path, ec)) {
    result.status = LoadStatus::Missing;
    result.message = "preset not found: " + id;
    return result;
  }
  std::string text;
  if (!io::readFile(path, text, result.message)) {
    result.status = LoadStatus::Corrupt;
    return result;
  }
  json::Owned root = parseJson(text);
  if (!root || !json_object_is_type(root.get(), json_type_object)) {
    std::filesystem::path backup;
    std::string backupError;
    io::backupFile(path, ".corrupt-" + io::timestampNow(), backup, backupError);
    result.status = LoadStatus::Corrupt;
    result.message = "invalid JSON; backup at " + backup.string();
    return result;
  }

  const int version = documentVersion(root.get());
  if (version < 0) {
    std::filesystem::path backup;
    std::string backupError;
    io::backupFile(path, ".corrupt-" + io::timestampNow(), backup, backupError);
    result.status = LoadStatus::Corrupt;
    result.message = "missing version; backup at " + backup.string();
    return result;
  }

  std::vector<std::string> warnings;
  if (version > kPresetVersion) {
    presetFromJson(root.get(), result.preset, warnings);
    result.preset.version = version;
    result.status = LoadStatus::ReadOnly;
    result.message = "preset version " + std::to_string(version) + " is newer; opened read-only";
    return result;
  }
  if (version < kPresetVersion) {
    std::string migrateError;
    if (!migrateToCurrent(root.get(), migrateError)) {
      std::filesystem::path backup;
      std::string backupError;
      io::backupFile(path, ".corrupt-" + io::timestampNow(), backup, backupError);
      result.status = LoadStatus::Corrupt;
      result.message = "migration failed: " + migrateError;
      return result;
    }
    warnings.push_back("migrated from version " + std::to_string(version));
  }
  if (!presetFromJson(root.get(), result.preset, warnings)) {
    std::filesystem::path backup;
    std::string backupError;
    io::backupFile(path, ".corrupt-" + io::timestampNow(), backup, backupError);
    result.status = LoadStatus::Corrupt;
    result.message = "preset is not an object; backup at " + backup.string();
    return result;
  }
  result.status = LoadStatus::Ok;
  result.message = joinWarnings(warnings);
  return result;
}

bool PresetRepository::save(const Preset& preset, std::string& error) const {
  if (!validId(preset.id)) {
    error = "invalid preset id";
    return false;
  }
  const std::filesystem::path path = pathFor(preset.id);
  std::error_code ec;
  if (std::filesystem::exists(path, ec)) {
    std::string text;
    std::string readError;
    if (!io::readFile(path, text, readError)) {
      error = "cannot inspect existing preset: " + readError;
      return false;
    }
    json::Owned root = parseJson(text);
    const int version = root ? documentVersion(root.get()) : -1;
    if (!root || version < 0) {
      error = "existing preset is corrupt; refusing to overwrite";
      return false;
    }
    if (version > kPresetVersion) {
      error = "existing preset has a newer version; refusing to overwrite";
      return false;
    }
  }
  json::Owned root(presetToJson(preset));
  const std::string text = json_object_to_json_string_ext(root.get(), JSON_C_TO_STRING_PRETTY);
  return io::writeAtomic(path, text + "\n", error);
}

std::vector<std::string> PresetRepository::listIds() const {
  std::vector<std::string> ids;
  std::error_code ec;
  if (!std::filesystem::exists(dir_, ec)) {
    return ids;
  }
  for (const auto& entry : std::filesystem::directory_iterator(dir_, ec)) {
    if (ec) {
      break;
    }
    if (entry.is_regular_file() && entry.path().extension() == ".json") {
      ids.push_back(entry.path().stem().string());
    }
  }
  std::sort(ids.begin(), ids.end());
  return ids;
}

} // namespace stag
