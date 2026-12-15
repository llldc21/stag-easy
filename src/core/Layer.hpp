#pragma once

#include <cstdint>
#include <vector>

#include "core/Types.hpp"
#include "engine/SamplerEngine.hpp"

namespace stag {

// One layer: note filtering plus mix gain/pan around a SamplerEngine.
// prepare() runs outside the audio thread; after it, every method is
// real-time safe (no allocation, no lock, no I/O).
class Layer {
public:
  Layer(std::uint32_t id, SamplerEngine* engine);

  void prepare(int maxBlock);

  std::uint32_t id() const { return id_; }
  bool hasEngine() const { return engine_ != nullptr; }
  void setEngine(SamplerEngine* engine) { engine_ = engine; }

  void setEnabled(bool on) { enabled_ = on; }
  bool enabled() const { return enabled_; }
  void setMute(bool on) { mute_ = on; }
  bool mute() const { return mute_; }
  void setSolo(bool on) { solo_ = on; }
  bool solo() const { return solo_; }
  void setVolume(float volume);
  float volume() const { return volume_; }
  void setPan(float pan);
  float pan() const { return pan_; }

  void setNoteRange(int low, int high);
  void setVelocityRange(int low, int high);
  void setTranspose(int semitones) { transpose_ = semitones; }
  int transpose() const { return transpose_; }
  void setChannel(int channel) { channel_ = channel; } // -1 = Omni
  int channel() const { return channel_; }

  bool accepts(int channel, int note, int velocity) const;
  bool audible(bool anySolo) const;

  void noteOn(int channel, int note, float velocity);
  void noteOff(int channel, int note);
  void allNotesOff();

  // Adds this layer's gained/panned signal into outL/outR (does not clear).
  void render(float* outL, float* outR, int numSamples);
  float peak() const { return peak_; }

private:
  std::uint32_t id_;
  SamplerEngine* engine_;
  bool enabled_ = true;
  bool mute_ = false;
  bool solo_ = false;
  float volume_ = 0.8f;
  float pan_ = 0.0f;
  int noteLow_ = 0;
  int noteHigh_ = 127;
  int velLow_ = 1;
  int velHigh_ = 127;
  int transpose_ = 0;
  int channel_ = -1;
  float peak_ = 0.0f;
  std::vector<float> scratchL_;
  std::vector<float> scratchR_;
};

} // namespace stag
