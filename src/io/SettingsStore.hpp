#pragma once

#include <filesystem>
#include <string>

#include "core/Types.hpp"

namespace stag {

struct Settings {
  int version = kSettingsVersion;
  std::string audioDeviceId;
  double sampleRate = 44100.0;
  int bufferSize = 256;
  std::string midiInputId;
  int footswitchNext = -1;
  int footswitchPrev = -1;
  std::string samplesPath;
  std::string presetsPath;
  std::string setlistId;
  std::string drumTimbrePath;
  std::string continuousTimbrePath;
  float drumVolume = 1.0f;
  float continuousVolume = 1.0f;
};

// settings.json: validated on load, invalid values fall back to defaults.
class SettingsStore {
public:
  explicit SettingsStore(std::filesystem::path file);

  Settings load(std::string* warning = nullptr) const;
  bool save(const Settings& settings, std::string& error) const;

private:
  std::filesystem::path file_;
};

bool isValidBufferSize(int bufferSize);
bool isValidSampleRate(double sampleRate);

} // namespace stag
