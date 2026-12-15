#include "io/Setlist.hpp"

#include <json-c/json.h>

#include <algorithm>
#include <set>

#include "core/Types.hpp"
#include "io/Json.hpp"

namespace stag {

namespace {

void collectExtras(json_object* obj, const std::set<std::string>& known,
                   std::vector<std::pair<std::string, std::string>>& out) {
  if (!obj || !json_object_is_type(obj, json_type_object)) {
    return;
  }
  json_object_object_foreach(obj, key, value) {
    if (known.count(key) == 0) {
      out.emplace_back(key, json_object_to_json_string_ext(value, JSON_C_TO_STRING_PLAIN));
    }
  }
}

void applyExtras(json_object* obj, const std::vector<std::pair<std::string, std::string>>& extras) {
  for (const auto& [key, text] : extras) {
    json_object* value = json_tokener_parse(text.c_str());
    if (value) {
      json_object_object_add(obj, key.c_str(), value);
    }
  }
}

const std::set<std::string> kRootKeys = {"version", "id", "name", "entries"};
const std::set<std::string> kEntryKeys = {"presetId", "name",      "scene", "key",
                                         "capo",     "writtenKey", "scenes"};
const std::set<std::string> kSceneKeys = {"label", "chart"};

SetlistScene sceneFromJson(json_object* obj, std::vector<std::string>& warnings) {
  SetlistScene scene;
  if (!obj || !json_object_is_type(obj, json_type_object)) {
    warnings.emplace_back("setlist scene is not an object, skipped");
    return scene;
  }
  scene.label = json::getString(obj, "label", "");
  json_object* chart = json::get(obj, "chart");
  if (chart && json_object_is_type(chart, json_type_array)) {
    const std::size_t count = json_object_array_length(chart);
    for (std::size_t i = 0; i < count; ++i) {
      json_object* line = json_object_array_get_idx(chart, i);
      if (line && json_object_is_type(line, json_type_string)) {
        scene.chart.emplace_back(json_object_get_string(line));
      } else {
        warnings.emplace_back("chart line is not text, skipped");
      }
    }
  }
  collectExtras(obj, kSceneKeys, scene.extras);
  return scene;
}

json_object* sceneToJson(const SetlistScene& scene) {
  json_object* obj = json_object_new_object();
  json_object_object_add(obj, "label", json_object_new_string(scene.label.c_str()));
  json_object* chart = json_object_new_array();
  for (const std::string& line : scene.chart) {
    json_object_array_add(chart, json_object_new_string(line.c_str()));
  }
  json_object_object_add(obj, "chart", chart);
  applyExtras(obj, scene.extras);
  return obj;
}

SetlistEntry entryFromJson(json_object* obj, std::vector<std::string>& warnings) {
  SetlistEntry entry;
  if (!obj || !json_object_is_type(obj, json_type_object)) {
    warnings.emplace_back("setlist entry is not an object, skipped");
    return entry;
  }
  entry.presetId = json::getString(obj, "presetId", "");
  entry.name = json::getString(obj, "name", "");
  entry.scene = json::getString(obj, "scene", "");
  entry.key = json::getString(obj, "key", "");
  entry.capo = std::clamp(json::getInt(obj, "capo", 0), 0, 24);
  entry.writtenKey = json::getString(obj, "writtenKey", "");
  json_object* scenes = json::get(obj, "scenes");
  if (scenes && json_object_is_type(scenes, json_type_array)) {
    const std::size_t count = json_object_array_length(scenes);
    for (std::size_t i = 0; i < count; ++i) {
      SetlistScene scene = sceneFromJson(json_object_array_get_idx(scenes, i), warnings);
      entry.scenes.push_back(std::move(scene));
    }
  }
  collectExtras(obj, kEntryKeys, entry.extras);
  return entry;
}

json_object* entryToJson(const SetlistEntry& entry) {
  json_object* obj = json_object_new_object();
  json_object_object_add(obj, "presetId", json_object_new_string(entry.presetId.c_str()));
  json_object_object_add(obj, "name", json_object_new_string(entry.name.c_str()));
  json_object_object_add(obj, "scene", json_object_new_string(entry.scene.c_str()));
  json_object_object_add(obj, "key", json_object_new_string(entry.key.c_str()));
  json_object_object_add(obj, "capo", json_object_new_int(entry.capo));
  json_object_object_add(obj, "writtenKey", json_object_new_string(entry.writtenKey.c_str()));
  json_object* scenes = json_object_new_array();
  for (const SetlistScene& scene : entry.scenes) {
    json_object_array_add(scenes, sceneToJson(scene));
  }
  json_object_object_add(obj, "scenes", scenes);
  applyExtras(obj, entry.extras);
  return obj;
}

} // namespace

json_object* setlistToJson(const Setlist& setlist) {
  json_object* root = json_object_new_object();
  json_object_object_add(root, "version", json_object_new_int(setlist.version));
  json_object_object_add(root, "id", json_object_new_string(setlist.id.c_str()));
  json_object_object_add(root, "name", json_object_new_string(setlist.name.c_str()));
  json_object* entries = json_object_new_array();
  for (const SetlistEntry& entry : setlist.entries) {
    json_object_array_add(entries, entryToJson(entry));
  }
  json_object_object_add(root, "entries", entries);
  applyExtras(root, setlist.extras);
  return root;
}

bool setlistFromJson(json_object* root, Setlist& out, std::vector<std::string>& warnings) {
  if (!root || !json_object_is_type(root, json_type_object)) {
    return false;
  }
  out.version = json::getInt(root, "version", 1);
  out.id = json::getString(root, "id", "");
  out.name = json::getString(root, "name", "");
  json_object* entries = json::get(root, "entries");
  if (entries && json_object_is_type(entries, json_type_array)) {
    const std::size_t count = json_object_array_length(entries);
    for (std::size_t i = 0; i < count; ++i) {
      out.entries.push_back(entryFromJson(json_object_array_get_idx(entries, i), warnings));
    }
  }
  collectExtras(root, kRootKeys, out.extras);
  return true;
}

} // namespace stag
