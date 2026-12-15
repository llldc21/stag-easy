#include "io/SetlistRepository.hpp"

#include <json-c/json.h>

#include <algorithm>
#include <random>
#include <system_error>

#include "core/Types.hpp"
#include "io/FileUtil.hpp"
#include "io/Json.hpp"
#include "io/Setlist.hpp"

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

bool hasTooManyScenes(const Setlist& setlist) {
  for (const SetlistEntry& entry : setlist.entries) {
    if (sceneCount(entry) > static_cast<std::size_t>(kMaxScenesPerSong)) {
      return true;
    }
  }
  return false;
}

} // namespace

SetlistRepository::SetlistRepository(std::filesystem::path dir) : dir_(std::move(dir)) {}

bool SetlistRepository::validId(const std::string& id) {
  if (id.empty() || id.size() > 128) {
    return false;
  }
  return id.find('/') == std::string::npos && id.find('\\') == std::string::npos &&
         id != "." && id != "..";
}

std::string SetlistRepository::newId() {
  std::random_device device;
  static const char* hex = "0123456789abcdef";
  std::string out;
  for (int group = 0; group < 8; ++group) {
    if (group == 2 || group == 4 || group == 6) {
      out.push_back('-');
    }
    const unsigned int value = device() & 0xFFFFu;
    out.push_back(hex[(value >> 12) & 0xF]);
    out.push_back(hex[(value >> 8) & 0xF]);
    out.push_back(hex[(value >> 4) & 0xF]);
    out.push_back(hex[value & 0xF]);
  }
  return out;
}

std::filesystem::path SetlistRepository::pathFor(const std::string& id) const {
  return dir_ / (id + ".json");
}

SetlistLoadResult SetlistRepository::load(const std::string& id) const {
  SetlistLoadResult result;
  if (!validId(id)) {
    result.status = SetlistLoadStatus::Corrupt;
    result.message = "invalid setlist id";
    return result;
  }
  const std::filesystem::path path = pathFor(id);
  std::error_code ec;
  if (!std::filesystem::exists(path, ec)) {
    result.status = SetlistLoadStatus::Missing;
    result.message = "setlist not found: " + id;
    return result;
  }
  std::string text;
  if (!io::readFile(path, text, result.message)) {
    result.status = SetlistLoadStatus::Corrupt;
    return result;
  }
  json::Owned root = parseJson(text);
  if (!root || !json_object_is_type(root.get(), json_type_object)) {
    std::filesystem::path backup;
    std::string backupError;
    io::backupFile(path, ".corrupt-" + io::timestampNow(), backup, backupError);
    result.status = SetlistLoadStatus::Corrupt;
    result.setlist.id = newId();
    result.message = "invalid JSON; backup at " + backup.string();
    return result;
  }

  std::vector<std::string> warnings;
  if (!setlistFromJson(root.get(), result.setlist, warnings)) {
    std::filesystem::path backup;
    std::string backupError;
    io::backupFile(path, ".corrupt-" + io::timestampNow(), backup, backupError);
    result.status = SetlistLoadStatus::Corrupt;
    result.setlist = Setlist{};
    result.setlist.id = newId();
    result.message = "setlist is not an object; backup at " + backup.string();
    return result;
  }
  if (result.setlist.id.empty()) {
    result.setlist.id = id;
  }
  if (result.setlist.version > 1) {
    result.status = SetlistLoadStatus::ReadOnly;
    result.message = "setlist version " + std::to_string(result.setlist.version) +
                     " is newer; opened read-only";
    return result;
  }
  if (result.setlist.entries.size() > static_cast<std::size_t>(kMaxSongsPerSetlist)) {
    result.setlist.entries.resize(static_cast<std::size_t>(kMaxSongsPerSetlist));
    warnings.emplace_back("setlist has more than " + std::to_string(kMaxSongsPerSetlist) +
                          " songs; extra entries not shown");
    result.status = SetlistLoadStatus::ReadOnly;
  } else if (hasTooManyScenes(result.setlist)) {
    warnings.emplace_back("a song has more than " + std::to_string(kMaxScenesPerSong) +
                          " scenes; import disabled");
    result.status = SetlistLoadStatus::ReadOnly;
  } else {
    result.status = SetlistLoadStatus::Ok;
  }
  result.message = joinWarnings(warnings);
  return result;
}

bool SetlistRepository::save(const Setlist& setlist, std::string& error) const {
  if (!validId(setlist.id)) {
    error = "invalid setlist id";
    return false;
  }
  const std::filesystem::path path = pathFor(setlist.id);
  std::error_code ec;
  if (std::filesystem::exists(path, ec)) {
    std::string text;
    std::string readError;
    if (!io::readFile(path, text, readError)) {
      error = "cannot inspect existing setlist: " + readError;
      return false;
    }
    json::Owned root = parseJson(text);
    if (!root) {
      error = "existing setlist is corrupt; refusing to overwrite";
      return false;
    }
    if (json::getInt(root.get(), "version", 1) > 1) {
      error = "existing setlist has a newer version; refusing to overwrite";
      return false;
    }
  }
  json::Owned root(setlistToJson(setlist));
  const std::string text = json_object_to_json_string_ext(root.get(), JSON_C_TO_STRING_PRETTY);
  return io::writeAtomic(path, text + "\n", error);
}

std::vector<std::string> SetlistRepository::listIds() const {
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
