#pragma once

#include <cstdint>
#include <filesystem>
#include <string>

namespace stag {

enum class EngineParam : std::uint8_t { Cutoff, Reverb, Attack, Release };

// One instance per layer. load() and prepare() run outside the audio thread;
// every other method is real-time safe: no allocation, no lock, no I/O.
class SamplerEngine {
public:
  virtual ~SamplerEngine() = default;

  virtual bool load(const std::filesystem::path& file, std::string& error) = 0;
  virtual void prepare(double sampleRate, int maxBlock) = 0;
  virtual void noteOn(int channel, int note, float velocity) = 0;
  virtual void noteOff(int channel, int note) = 0;
  virtual void allNotesOff() = 0;
  virtual void setParam(EngineParam id, float normalized) = 0;
  virtual void render(float* outL, float* outR, int numSamples) = 0;
  virtual float lastRenderPeak() const = 0;
};

} // namespace stag
