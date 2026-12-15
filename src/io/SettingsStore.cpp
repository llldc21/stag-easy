#include "io/SettingsStore.hpp"

#include <json-c/json.h>

#include <algorithm>
#include <array>
#include <cmath>

#include "io/FileUtil.hpp"
#include "io/Json.hpp"

namespace stag {

namespace {

constexpr std::array<int, 5> kBufferSizes = {64, 128, 256, 512, 1024};
constexpr std::array<double, 4> kSampleRates = {44100.0, 48000.0, 88200.0, 96000.0};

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

} // namespace

bool isValidBufferSize(int bufferSize) {
  return std::find(kBufferSizes.begin(), kBufferSizes.end(), bufferSize) != kBufferSizes.end();
}

bool isValidSampleRate(double sampleRate) {
  return std::find(kSampleRates.begin(), kSampleRates.end(), sampleRate) != kSampleRates.end();
}

SettingsStore::SettingsStore(std::filesystem::path file) : file_(std::move(file)) {}

Settings SettingsStore::load(std::string* warning) const {
  Settings settings;
  std::string text;
  std::string readError;
  std::error_code ec;
  if (!std::filesystem::exists(file_, ec)) {
    if (warning) {
      warning->clear();
    }
    return settings;
  }
  if (!io::readFile(file_, text, readError)) {
    if (warning) {
      *warning = readError;
    }
    return settings;
  }
  json::Owned root = parseJson(text);
  if (!root || !json_object_is_type(root.get(), json_type_object)) {
    if (warning) {
      *warning = "settings.json is corrupt; using defaults";
    }
    return settings;
  }
  settings.version = json::getInt(root.get(), "version", kSettingsVersion);
  json_object* audio = json::get(root.get(), "audio");
  if (audio && json_object_is_type(audio, json_type_object)) {
    settings.audioDeviceId = json::getString(audio, "deviceId", "");
    settings.sampleRate = json::getDouble(audio, "sampleRate", 44100.0);
    settings.bufferSize = json::getInt(audio, "bufferSize", 256);
  }
  json_object* midi = json::get(root.get(), "midi");
  if (midi && json_object_is_type(midi, json_type_object)) {
    settings.midiInputId = json::getString(midi, "inputId", "");
    json_object* footswitch = json::get(midi, "footswitch");
    if (footswitch && json_object_is_type(footswitch, json_type_object)) {
      settings.footswitchNext = json::getInt(footswitch, "next", -1);
      settings.footswitchPrev = json::getInt(footswitch, "prev", -1);
    }
  }
  json_object* paths = json::get(root.get(), "paths");
  if (paths && json_object_is_type(paths, json_type_object)) {
    settings.samplesPath = json::getString(paths, "samples", "");
    settings.presetsPath = json::getString(paths, "presets", "");
  }
  json_object* setlist = json::get(root.get(), "setlist");
  if (setlist && json_object_is_type(setlist, json_type_object)) {
    settings.setlistId = json::getString(setlist, "id", "");
  }
  json_object* pads = json::get(root.get(), "pads");
  if (pads && json_object_is_type(pads, json_type_object)) {
    settings.drumTimbrePath = json::getString(pads, "drumTimbre", "");
    settings.continuousTimbrePath = json::getString(pads, "continuousTimbre", "");
    settings.drumVolume = static_cast<float>(json::getDouble(pads, "drumVolume", 1.0));
    settings.continuousVolume =
        static_cast<float>(json::getDouble(pads, "continuousVolume", 1.0));
  }

  std::string issues;
  if (!isValidBufferSize(settings.bufferSize)) {
    settings.bufferSize = 256;
    issues += "invalid bufferSize, using 256; ";
  }
  if (!isValidSampleRate(settings.sampleRate)) {
    settings.sampleRate = 44100.0;
    issues += "invalid sampleRate, using 44100; ";
  }
  const auto validVolume = [](float volume) {
    return std::isfinite(volume) && volume >= 0.0f && volume <= 1.0f;
  };
  if (!validVolume(settings.drumVolume)) {
    settings.drumVolume = 1.0f;
    issues += "invalid drumVolume, using 1; ";
  }
  if (!validVolume(settings.continuousVolume)) {
    settings.continuousVolume = 1.0f;
    issues += "invalid continuousVolume, using 1; ";
  }
  if (warning) {
    *warning = issues;
  }
  return settings;
}

bool SettingsStore::save(const Settings& settings, std::string& error) const {
  if (!isValidBufferSize(settings.bufferSize)) {
    error = "invalid buffer size";
    return false;
  }
  if (!isValidSampleRate(settings.sampleRate)) {
    error = "invalid sample rate";
    return false;
  }
  const auto validVolume = [](float volume) {
    return std::isfinite(volume) && volume >= 0.0f && volume <= 1.0f;
  };
  if (!validVolume(settings.drumVolume) || !validVolume(settings.continuousVolume)) {
    error = "invalid pad volume";
    return false;
  }
  json::Owned root(json_object_new_object());
  json_object_object_add(root.get(), "version", json_object_new_int(settings.version));

  json_object* audio = json_object_new_object();
  json_object_object_add(audio, "deviceId", json_object_new_string(settings.audioDeviceId.c_str()));
  json_object_object_add(audio, "sampleRate", json_object_new_double(settings.sampleRate));
  json_object_object_add(audio, "bufferSize", json_object_new_int(settings.bufferSize));
  json_object_object_add(root.get(), "audio", audio);

  json_object* midi = json_object_new_object();
  json_object_object_add(midi, "inputId", json_object_new_string(settings.midiInputId.c_str()));
  json_object* footswitch = json_object_new_object();
  json_object_object_add(footswitch, "next", json_object_new_int(settings.footswitchNext));
  json_object_object_add(footswitch, "prev", json_object_new_int(settings.footswitchPrev));
  json_object_object_add(midi, "footswitch", footswitch);
  json_object_object_add(root.get(), "midi", midi);

  json_object* paths = json_object_new_object();
  json_object_object_add(paths, "samples", json_object_new_string(settings.samplesPath.c_str()));
  json_object_object_add(paths, "presets", json_object_new_string(settings.presetsPath.c_str()));
  json_object_object_add(root.get(), "paths", paths);

  json_object* setlist = json_object_new_object();
  json_object_object_add(setlist, "id", json_object_new_string(settings.setlistId.c_str()));
  json_object_object_add(root.get(), "setlist", setlist);

  json_object* pads = json_object_new_object();
  json_object_object_add(pads, "drumTimbre",
                         json_object_new_string(settings.drumTimbrePath.c_str()));
  json_object_object_add(pads, "continuousTimbre",
                         json_object_new_string(settings.continuousTimbrePath.c_str()));
  json_object_object_add(pads, "drumVolume", json_object_new_double(settings.drumVolume));
  json_object_object_add(pads, "continuousVolume",
                         json_object_new_double(settings.continuousVolume));
  json_object_object_add(root.get(), "pads", pads);

  const std::string text =
      json_object_to_json_string_ext(root.get(), JSON_C_TO_STRING_PRETTY);
  return io::writeAtomic(file_, text + "\n", error);
}

} // namespace stag
