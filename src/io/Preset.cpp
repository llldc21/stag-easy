#include "io/Preset.hpp"

#include <json-c/json.h>

#include <algorithm>
#include <set>

#include "core/DrumPads.hpp"
#include "io/Json.hpp"

namespace stag {

namespace {

const std::set<std::string> kPresetKeys = {
    "version", "id", "name", "bank", "bpm", "masterVolume", "masterReverb",
    "layers", "plugins", "drumpadOctave", "drumpadContinuous", "drumPads"};

const std::set<std::string> kPadKeys = {"note", "path"};

constexpr std::size_t kMaxTimbrePath = 4096;

constexpr std::size_t kMaxPluginParams = 16;

const std::set<std::string> kLayerKeys = {
    "id", "name", "color", "samplePath", "enabled", "mute", "solo", "volume",
    "pan", "cutoff", "reverb", "attack", "release", "noteLow", "noteHigh",
    "velLow", "velHigh", "transpose", "midiChannel", "ccMap", "reverbAu"};

float clamp01(double value) {
  return static_cast<float>(std::clamp(value, 0.0, 1.0));
}

int clampInt(int value, int low, int high) {
  return std::clamp(value, low, high);
}

float readFloat01(json_object* obj, const char* key, float fallback,
                  std::vector<std::string>& warnings) {
  if (!json::has(obj, key)) {
    return fallback;
  }
  const double raw = json::getDouble(obj, key, fallback);
  if (raw < 0.0 || raw > 1.0) {
    warnings.emplace_back(std::string(key) + " out of range, clamped");
  }
  return clamp01(raw);
}

int readIntClamped(json_object* obj, const char* key, int fallback, int low, int high,
                   std::vector<std::string>& warnings) {
  if (!json::has(obj, key)) {
    return fallback;
  }
  const int raw = json::getInt(obj, key, fallback);
  if (raw < low || raw > high) {
    warnings.emplace_back(std::string(key) + " out of range, clamped");
  }
  return clampInt(raw, low, high);
}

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

PluginState pluginFromJson(json_object* item, std::vector<std::string>& warnings) {
  PluginState plugin;
  plugin.id = json::getString(item, "id", "");
  plugin.name = json::getString(item, "name", "");
  plugin.enabled = json::getBool(item, "enabled", true);
  plugin.state = json::getString(item, "state", "");
  json_object* params = json::get(item, "params");
  if (params && json_object_is_type(params, json_type_array)) {
    const std::size_t count = json_object_array_length(params);
    const std::size_t keep = std::min(count, kMaxPluginParams);
    if (count > keep) {
      warnings.emplace_back("plugin has too many params, extra dropped");
    }
    for (std::size_t i = 0; i < keep; ++i) {
      json_object* value = json_object_array_get_idx(params, i);
      const double raw = value ? json_object_get_double(value) : 0.0;
      if (raw < 0.0 || raw > 1.0) {
        warnings.emplace_back("plugin param out of range, clamped");
      }
      plugin.params.push_back(clamp01(raw));
    }
  }
  return plugin;
}

json_object* pluginToJson(const PluginState& plugin) {
  json_object* obj = json_object_new_object();
  json_object_object_add(obj, "id", json_object_new_string(plugin.id.c_str()));
  json_object_object_add(obj, "name", json_object_new_string(plugin.name.c_str()));
  json_object_object_add(obj, "enabled", json_object_new_boolean(plugin.enabled));
  json_object* params = json_object_new_array();
  for (float value : plugin.params) {
    json_object_array_add(params, json_object_new_double(value));
  }
  json_object_object_add(obj, "params", params);
  json_object_object_add(obj, "state", json_object_new_string(plugin.state.c_str()));
  return obj;
}

LayerData layerFromJson(json_object* item, std::vector<std::string>& warnings) {
  LayerData layer;
  layer.id = json::getString(item, "id", "");
  layer.name = json::getString(item, "name", "");
  layer.color = json::getString(item, "color", "");
  layer.samplePath = json::getString(item, "samplePath", "");
  layer.enabled = json::getBool(item, "enabled", true);
  layer.mute = json::getBool(item, "mute", false);
  layer.solo = json::getBool(item, "solo", false);
  layer.volume = readFloat01(item, "volume", 0.8f, warnings);
  layer.pan = static_cast<float>(std::clamp(json::getDouble(item, "pan", 0.0), -1.0, 1.0));
  layer.cutoff = readFloat01(item, "cutoff", 1.0f, warnings);
  layer.reverb = readFloat01(item, "reverb", 0.0f, warnings);
  layer.attack = readFloat01(item, "attack", 0.0f, warnings);
  layer.velocity = readFloat01(item, "velocity", 1.0f, warnings);
  layer.release = readFloat01(item, "release", 0.1f, warnings);
  layer.noteLow = readIntClamped(item, "noteLow", 0, 0, 127, warnings);
  layer.noteHigh = readIntClamped(item, "noteHigh", 127, 0, 127, warnings);
  layer.velLow = readIntClamped(item, "velLow", 1, 1, 127, warnings);
  layer.velHigh = readIntClamped(item, "velHigh", 127, 1, 127, warnings);
  layer.transpose = readIntClamped(item, "transpose", 0, -48, 48, warnings);
  layer.midiChannel = readIntClamped(item, "midiChannel", 0, -1, 15, warnings);

  json_object* map = json::get(item, "ccMap");
  if (map && json_object_is_type(map, json_type_array)) {
    const std::size_t count = json_object_array_length(map);
    for (std::size_t i = 0; i < count; ++i) {
      json_object* entry = json_object_array_get_idx(map, i);
      if (!entry || !json_object_is_type(entry, json_type_object)) {
        warnings.emplace_back("ccMap entry is not an object, skipped");
        continue;
      }
      CcMapEntry binding;
      binding.cc = clampInt(json::getInt(entry, "cc", -1), -1, 127);
      ParamId target;
      if (binding.cc < 0 || !paramIdFromName(json::getString(entry, "target", ""), target)) {
        warnings.emplace_back("ccMap entry invalid, skipped");
        continue;
      }
      binding.target = target;
      layer.ccMap.push_back(binding);
    }
  }
  json_object* reverbAu = json::get(item, "reverbAu");
  if (reverbAu && json_object_is_type(reverbAu, json_type_object)) {
    layer.reverbAu = pluginFromJson(reverbAu, warnings);
    if (!layer.reverbAu.id.empty() && layer.reverbAu.id.rfind("au:", 0) != 0) {
      warnings.emplace_back("layer reverbAu id is not an AU, ignored");
      layer.reverbAu = PluginState{};
    }
  }
  collectExtras(item, kLayerKeys, layer.extras);
  return layer;
}

json_object* layerToJson(const LayerData& layer) {
  json_object* obj = json_object_new_object();
  json_object_object_add(obj, "id", json_object_new_string(layer.id.c_str()));
  json_object_object_add(obj, "name", json_object_new_string(layer.name.c_str()));
  json_object_object_add(obj, "color", json_object_new_string(layer.color.c_str()));
  json_object_object_add(obj, "samplePath", json_object_new_string(layer.samplePath.c_str()));
  json_object_object_add(obj, "enabled", json_object_new_boolean(layer.enabled));
  json_object_object_add(obj, "mute", json_object_new_boolean(layer.mute));
  json_object_object_add(obj, "solo", json_object_new_boolean(layer.solo));
  json_object_object_add(obj, "volume", json_object_new_double(layer.volume));
  json_object_object_add(obj, "pan", json_object_new_double(layer.pan));
  json_object_object_add(obj, "cutoff", json_object_new_double(layer.cutoff));
  json_object_object_add(obj, "reverb", json_object_new_double(layer.reverb));
  json_object_object_add(obj, "attack", json_object_new_double(layer.attack));
  json_object_object_add(obj, "velocity", json_object_new_double(layer.velocity));
  json_object_object_add(obj, "release", json_object_new_double(layer.release));
  json_object_object_add(obj, "noteLow", json_object_new_int(layer.noteLow));
  json_object_object_add(obj, "noteHigh", json_object_new_int(layer.noteHigh));
  json_object_object_add(obj, "velLow", json_object_new_int(layer.velLow));
  json_object_object_add(obj, "velHigh", json_object_new_int(layer.velHigh));
  json_object_object_add(obj, "transpose", json_object_new_int(layer.transpose));
  json_object_object_add(obj, "midiChannel", json_object_new_int(layer.midiChannel));
  json_object* map = json_object_new_array();
  for (const CcMapEntry& binding : layer.ccMap) {
    json_object* entry = json_object_new_object();
    json_object_object_add(entry, "cc", json_object_new_int(binding.cc));
    json_object_object_add(entry, "target", json_object_new_string(paramIdName(binding.target)));
    json_object_array_add(map, entry);
  }
  json_object_object_add(obj, "ccMap", map);
  if (!layer.reverbAu.id.empty()) {
    json_object_object_add(obj, "reverbAu", pluginToJson(layer.reverbAu));
  }
  applyExtras(obj, layer.extras);
  return obj;
}

json_object* padToJson(const PadTimbre& pad) {
  json_object* obj = json_object_new_object();
  json_object_object_add(obj, "note", json_object_new_int(pad.note));
  json_object_object_add(obj, "path", json_object_new_string(pad.path.c_str()));
  applyExtras(obj, pad.extras);
  return obj;
}

} // namespace

std::vector<PluginState> defaultPlugins() {
  return {
      {"eq", "Master EQ", true, {0.52f, 0.48f, 0.55f}, ""},
      {"comp", "Bus Comp", false, {0.62f, 0.40f, 0.18f}, ""},
      {"limit", "Limiter", true, {0.94f, 0.35f}, ""},
  };
}

const char* paramIdName(ParamId id) {
  switch (id) {
    case ParamId::Volume: return "volume";
    case ParamId::Pan: return "pan";
    case ParamId::Cutoff: return "cutoff";
    case ParamId::Reverb: return "reverb";
    case ParamId::Attack: return "attack";
    case ParamId::Release: return "release";
    case ParamId::Expression: return "expression";
    case ParamId::MasterVolume: return "masterVolume";
    case ParamId::MasterReverb: return "masterReverb";
  }
  return "volume";
}

bool paramIdFromName(const std::string& name, ParamId& out) {
  for (ParamId id : {ParamId::Volume, ParamId::Pan, ParamId::Cutoff, ParamId::Reverb,
                     ParamId::Attack, ParamId::Release, ParamId::Expression,
                     ParamId::MasterVolume, ParamId::MasterReverb}) {
    if (name == paramIdName(id)) {
      out = id;
      return true;
    }
  }
  return false;
}

bool presetFromJson(json_object* root, Preset& out, std::vector<std::string>& warnings) {
  if (!root || !json_object_is_type(root, json_type_object)) {
    return false;
  }
  Preset preset;
  preset.version = json::getInt(root, "version", kPresetVersion);
  preset.id = json::getString(root, "id", "");
  preset.name = json::getString(root, "name", "");
  preset.bank = json::getString(root, "bank", "");
  preset.bpm = std::clamp(json::getDouble(root, "bpm", 120.0), 20.0, 300.0);
  preset.masterVolume = readFloat01(root, "masterVolume", 0.8f, warnings);
  preset.masterReverb = readFloat01(root, "masterReverb", 0.2f, warnings);
  preset.drumpadOctave = readIntClamped(root, "drumpadOctave", 3, 0, 8, warnings);
  preset.drumpadContinuous = json::getBool(root, "drumpadContinuous", false);

  json_object* plugins = json::get(root, "plugins");
  if (plugins && json_object_is_type(plugins, json_type_array)) {
    std::vector<PluginState> parsed;
    const std::size_t count = json_object_array_length(plugins);
    for (std::size_t i = 0; i < count; ++i) {
      json_object* item = json_object_array_get_idx(plugins, i);
      if (!item || !json_object_is_type(item, json_type_object)) {
        warnings.emplace_back("plugin is not an object, skipped");
        continue;
      }
      PluginState plugin = pluginFromJson(item, warnings);
      if (plugin.id.empty()) {
        warnings.emplace_back("plugin without id, skipped");
        continue;
      }
      parsed.push_back(std::move(plugin));
    }
    if (!parsed.empty()) {
      preset.plugins = std::move(parsed);
    }
  }

  json_object* layers = json::get(root, "layers");
  if (layers && json_object_is_type(layers, json_type_array)) {
    const std::size_t count = json_object_array_length(layers);
    const std::size_t keep = std::min<std::size_t>(count, kMaxLayers);
    if (count > keep) {
      warnings.emplace_back("more than " + std::to_string(kMaxLayers) + " layers, extra dropped");
    }
    for (std::size_t i = 0; i < keep; ++i) {
      json_object* item = json_object_array_get_idx(layers, i);
      if (!item || !json_object_is_type(item, json_type_object)) {
        warnings.emplace_back("layer is not an object, skipped");
        continue;
      }
      preset.layers.push_back(layerFromJson(item, warnings));
    }
  }

  json_object* pads = json::get(root, "drumPads");
  if (pads) {
    preset.drumPadsSpecified = true;
    if (!json_object_is_type(pads, json_type_array)) {
      warnings.emplace_back("drumPads is not an array, ignored");
    } else {
      const std::size_t count = json_object_array_length(pads);
      for (std::size_t i = 0; i < count; ++i) {
        json_object* item = json_object_array_get_idx(pads, i);
        if (!item || !json_object_is_type(item, json_type_object)) {
          warnings.emplace_back("drum pad entry is not an object, skipped");
          continue;
        }
        PadTimbre pad;
        pad.note = json::getInt(item, "note", -1);
        pad.path = json::getString(item, "path", "");
        if (drumPadIndex(pad.note) < 0) {
          warnings.emplace_back("drum pad note invalid, skipped");
          continue;
        }
        if (pad.path.empty()) {
          warnings.emplace_back("drum pad without path, skipped");
          continue;
        }
        if (pad.path.size() > kMaxTimbrePath) {
          warnings.emplace_back("drum pad path too long, skipped");
          continue;
        }
        collectExtras(item, kPadKeys, pad.extras);
        const auto duplicate = std::find_if(
            preset.drumPads.begin(), preset.drumPads.end(),
            [&pad](const PadTimbre& other) { return other.note == pad.note; });
        if (duplicate != preset.drumPads.end()) {
          warnings.emplace_back("duplicate drum pad note, last one wins");
          *duplicate = std::move(pad);
        } else if (preset.drumPads.size() >=
                   static_cast<std::size_t>(kDrumPadCount)) {
          warnings.emplace_back("more than 6 drum pads, extra dropped");
        } else {
          preset.drumPads.push_back(std::move(pad));
        }
      }
    }
  }

  collectExtras(root, kPresetKeys, preset.extras);
  out = std::move(preset);
  return true;
}

json_object* presetToJson(const Preset& preset) {
  json_object* root = json_object_new_object();
  json_object_object_add(root, "version", json_object_new_int(preset.version));
  json_object_object_add(root, "id", json_object_new_string(preset.id.c_str()));
  json_object_object_add(root, "name", json_object_new_string(preset.name.c_str()));
  json_object_object_add(root, "bank", json_object_new_string(preset.bank.c_str()));
  json_object_object_add(root, "bpm", json_object_new_double(preset.bpm));
  json_object_object_add(root, "masterVolume", json_object_new_double(preset.masterVolume));
  json_object_object_add(root, "masterReverb", json_object_new_double(preset.masterReverb));
  json_object* plugins = json_object_new_array();
  for (const PluginState& plugin : preset.plugins) {
    json_object_array_add(plugins, pluginToJson(plugin));
  }
  json_object_object_add(root, "plugins", plugins);
  json_object* layers = json_object_new_array();
  for (const LayerData& layer : preset.layers) {
    json_object_array_add(layers, layerToJson(layer));
  }
  json_object_object_add(root, "layers", layers);
  json_object_object_add(root, "drumpadOctave", json_object_new_int(preset.drumpadOctave));
  json_object_object_add(root, "drumpadContinuous",
                         json_object_new_boolean(preset.drumpadContinuous));
  json_object* pads = json_object_new_array();
  for (const PadTimbre& pad : preset.drumPads) {
    json_object_array_add(pads, padToJson(pad));
  }
  json_object_object_add(root, "drumPads", pads);
  applyExtras(root, preset.extras);
  return root;
}

namespace {

bool extrasEqual(const std::vector<std::pair<std::string, std::string>>& a,
                 const std::vector<std::pair<std::string, std::string>>& b) {
  return a == b;
}

bool ccMapEqual(const std::vector<CcMapEntry>& a, const std::vector<CcMapEntry>& b) {
  if (a.size() != b.size()) {
    return false;
  }
  for (std::size_t i = 0; i < a.size(); ++i) {
    if (a[i].cc != b[i].cc || a[i].target != b[i].target) {
      return false;
    }
  }
  return true;
}

bool pluginEqual(const PluginState& a, const PluginState& b) {
  return a.id == b.id && a.name == b.name && a.enabled == b.enabled &&
         a.params == b.params && a.state == b.state;
}

bool layerEqual(const LayerData& a, const LayerData& b) {
  return a.id == b.id && a.name == b.name && a.color == b.color &&
         a.samplePath == b.samplePath && a.enabled == b.enabled && a.mute == b.mute &&
         a.solo == b.solo && a.volume == b.volume && a.pan == b.pan &&
         a.cutoff == b.cutoff && a.reverb == b.reverb && a.attack == b.attack &&
         a.velocity == b.velocity && a.release == b.release && a.noteLow == b.noteLow &&
         a.noteHigh == b.noteHigh && a.velLow == b.velLow && a.velHigh == b.velHigh &&
         a.transpose == b.transpose && a.midiChannel == b.midiChannel &&
         ccMapEqual(a.ccMap, b.ccMap) && pluginEqual(a.reverbAu, b.reverbAu) &&
         extrasEqual(a.extras, b.extras);
}

bool pluginListEqualIgnoringCount(const std::vector<PluginState>& a,
                                 const std::vector<PluginState>& b) {
  // Compare by id, not by position: reordering or removing an effect is not a
  // content change under the owner's rule.
  const auto samePlugin = [](const std::vector<PluginState>& list,
                             const PluginState& plugin) {
    return std::any_of(list.begin(), list.end(), [&plugin](const PluginState& other) {
      return other.id == plugin.id && pluginEqual(other, plugin);
    });
  };
  const auto hasId = [](const std::vector<PluginState>& list, const std::string& id) {
    return std::any_of(list.begin(), list.end(),
                       [&id](const PluginState& plugin) { return plugin.id == id; });
  };
  for (const PluginState& plugin : a) {
    if (hasId(b, plugin.id) && !samePlugin(b, plugin)) {
      return false;
    }
  }
  for (const PluginState& plugin : b) {
    if (hasId(a, plugin.id) && !samePlugin(a, plugin)) {
      return false;
    }
  }
  return true;
}

} // namespace

bool presetNeedsSave(const Preset& saved, const Preset& current) {
  if (saved.name != current.name || saved.bank != current.bank ||
      saved.bpm != current.bpm || saved.masterReverb != current.masterReverb ||
      saved.drumpadOctave != current.drumpadOctave ||
      saved.drumpadContinuous != current.drumpadContinuous ||
      saved.drumPadsSpecified != current.drumPadsSpecified ||
      !extrasEqual(saved.extras, current.extras) ||
      !pluginListEqualIgnoringCount(saved.plugins, current.plugins)) {
    return true;
  }
  // masterVolume is deliberately ignored.
  if (saved.layers.size() != current.layers.size() ||
      saved.drumPads.size() != current.drumPads.size()) {
    return true;
  }
  for (std::size_t i = 0; i < saved.layers.size(); ++i) {
    if (!layerEqual(saved.layers[i], current.layers[i])) {
      return true;
    }
  }
  for (std::size_t i = 0; i < saved.drumPads.size(); ++i) {
    if (saved.drumPads[i].note != current.drumPads[i].note ||
        saved.drumPads[i].path != current.drumPads[i].path) {
      return true;
    }
  }
  return false;
}

} // namespace stag
