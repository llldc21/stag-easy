#pragma once

#include <cstdint>
#include <string>
#include <vector>

namespace stag {

struct AudioDeviceInfo {
  std::string id;
  std::string name;
  double defaultSampleRate = 44100.0;
  int maxBufferSize = 1024;
};

struct AudioConfig {
  std::string deviceId;
  double sampleRate = 44100.0;
  int bufferSize = 256;
};

// Platform boundary for CoreAudio. The implementation runs on the target Mac
// (spike S1) and calls Master::render() on the audio thread under the thread
// rules of the refinement: no allocation, lock or I/O inside the callback.
class AudioEngine {
public:
  virtual ~AudioEngine() = default;
  virtual std::vector<AudioDeviceInfo> devices() const = 0;
  virtual bool open(const AudioConfig& config, std::string& error) = 0;
  virtual void close() = 0;
  // Measured, never a fixed constant.
  virtual double measuredRoundTripLatencyMs() const = 0;
  virtual std::uint64_t xrunCount() const = 0;
};

} // namespace stag
