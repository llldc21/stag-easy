#include "io/Migrations.hpp"

#include <json-c/json.h>

#include "core/Types.hpp"
#include "io/Json.hpp"

namespace stag {

namespace {

// One function per version jump. Each jump gets its own test.
void migrateV0toV1(json_object* root) {
  if (!json::has(root, "bpm")) {
    json_object_object_add(root, "bpm", json_object_new_double(120.0));
  }
  if (!json::has(root, "masterVolume")) {
    json_object_object_add(root, "masterVolume", json_object_new_double(0.8));
  }
  if (!json::has(root, "masterReverb")) {
    json_object_object_add(root, "masterReverb", json_object_new_double(0.2));
  }
  if (!json::has(root, "layers")) {
    json_object_object_add(root, "layers", json_object_new_array());
  }
  if (!json::has(root, "drumpadOctave")) {
    json_object_object_add(root, "drumpadOctave", json_object_new_int(3));
  }
  if (!json::has(root, "drumpadContinuous")) {
    json_object_object_add(root, "drumpadContinuous", json_object_new_boolean(0));
  }
  json_object_object_add(root, "version", json_object_new_int(1));
}

void migrateV1toV2(json_object* root) {
  // The plugin chain defaults are filled by presetFromJson when the key is
  // absent, so the migration only advances the version.
  json_object_object_add(root, "version", json_object_new_int(2));
}

void migrateV2toV3(json_object* root) {
  // drumPads is left absent on purpose: AppCore seeds it once from the legacy
  // global timbre. A present empty array means "no pad timbre", explicitly.
  json_object_object_add(root, "version", json_object_new_int(3));
}

} // namespace

int documentVersion(json_object* root) {
  json_object* value = json::get(root, "version");
  if (!value || !json_object_is_type(value, json_type_int)) {
    return -1;
  }
  return static_cast<int>(json_object_get_int64(value));
}

bool migrateToCurrent(json_object* root, std::string& error) {
  int version = documentVersion(root);
  if (version < 0) {
    error = "missing version";
    return false;
  }
  if (version > kPresetVersion) {
    error = "future version " + std::to_string(version);
    return false;
  }
  while (version < kPresetVersion) {
    switch (version) {
      case 0:
        migrateV0toV1(root);
        version = 1;
        break;
      case 1:
        migrateV1toV2(root);
        version = 2;
        break;
      case 2:
        migrateV2toV3(root);
        version = 3;
        break;
      default:
        error = "no migration from version " + std::to_string(version);
        return false;
    }
  }
  error.clear();
  return true;
}

} // namespace stag
