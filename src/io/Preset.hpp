#pragma once

#include <string>
#include <utility>
#include <vector>

#include "core/Types.hpp"

struct json_object;

namespace stag {

struct CcMapEntry {
  int cc = 0;
  ParamId target = ParamId::Volume;
};

// One entry of the master insert chain. Params are normalized 0..1 and their
// meaning depends on the plugin id: eq {low, mid, high}, comp {threshold,
// ratio, makeup}, limit {ceiling, release}.
struct PluginState {
  std::string id;
  std::string name;
  bool enabled = true;
  std::vector<float> params;
  // Opaque plugin state for hosted Audio Units, base64 plist. Empty for the
  // built-in effects, whose state is the params.
  std::string state;
};

struct LayerData {
  std::string id;
  std::string name;
  std::string color;
  std::string samplePath;
  bool enabled = true;
  bool mute = false;
  bool solo = false;
  float volume = 0.8f;
  float pan = 0.0f;
  float cutoff = 1.0f;
  float reverb = 0.0f;
  float attack = 0.0f;
  float velocity = 1.0f; // velocity sensitivity of incoming notes
  float release = 0.1f;
  int noteLow = 0;
  int noteHigh = 127;
  int velLow = 1;
  int velHigh = 127;
  int transpose = 0;
  int midiChannel = 0; // -1 = Omni
  std::vector<CcMapEntry> ccMap;
  // Per-layer reverb AU. Empty id means no AU: reverb is the legacy send to the
  // master reverb. With an AU, reverb is the wet mix of this insert.
  PluginState reverbAu;
  // Unknown JSON fields, kept verbatim so a resave never drops them.
  std::vector<std::pair<std::string, std::string>> extras;
};

// The default master chain, also used by the UI when no preset is loaded.
std::vector<PluginState> defaultPlugins();

// One drumpad timbre. note is one of kDrumPadNotes.
struct PadTimbre {
  int note = -1;
  std::string path;
  // Unknown JSON fields, kept verbatim so a resave never drops them.
  std::vector<std::pair<std::string, std::string>> extras;
};

struct Preset {
  int version = kPresetVersion;
  std::string id;
  std::string name;
  std::string bank;
  double bpm = 120.0;
  float masterVolume = 0.8f;
  float masterReverb = 0.2f;
  std::vector<LayerData> layers;
  std::vector<PluginState> plugins = defaultPlugins();
  int drumpadOctave = 3;
  bool drumpadContinuous = false;
  std::vector<PadTimbre> drumPads;
  // True when the JSON had the drumPads key, even an empty one. Not serialized:
  // it tells an old preset (seed the legacy global timbre) from an explicit [].
  bool drumPadsSpecified = false;
  std::vector<std::pair<std::string, std::string>> extras;
};

const char* paramIdName(ParamId id);
bool paramIdFromName(const std::string& name, ParamId& out);

// Caller owns the returned object.
json_object* presetToJson(const Preset& preset);
// Field-by-field validation: invalid values fall back to defaults with a warning.
// Returns false only when root is not a JSON object.
bool presetFromJson(json_object* root, Preset& out, std::vector<std::string>& warnings);

// Whether current has content changes worth saving against saved. Volume
// (masterVolume) and the number of effects do not count, by owner decision.
bool presetNeedsSave(const Preset& saved, const Preset& current);

} // namespace stag
