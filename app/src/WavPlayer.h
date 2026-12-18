#pragma once

#include <array>
#include <cstddef>
#include <string>
#include <vector>

// Minimal polyphonic WAV sample player. load() runs outside the audio thread;
// noteOn/noteOff/render are real-time safe.
class WavPlayer {
public:
  WavPlayer() = default;

  // maxMemoryBytes > 0 refuses a file whose decoded samples would not fit,
  // after reading the header and before allocating them.
  bool load(const std::string& path, std::string& error,
            std::size_t maxMemoryBytes = 0);
  // Replaces the sample with in-memory data (used for rendered sustain loops).
  void setData(std::vector<float> left, std::vector<float> right, int sampleRate,
               int rootNote, std::string name);
  void prepare(double sampleRate);
  // A looping player keeps sounding until noteOff, even past the sample end.
  void setLoop(bool loop) { loop_ = loop; }
  void noteOn(int note, float velocity);
  void noteOff(int note);
  void allNotesOff();
  void setGain(float gain) { gain_ = gain; }
  void render(float* outL, float* outR, int numSamples);

  bool loaded() const { return sampleRate_ > 0 && !left_.empty(); }
  std::string name() const { return name_; }
  std::size_t memoryBytes() const { return (left_.size() + right_.size()) * sizeof(float); }

private:
  struct Voice {
    bool active = false;
    bool releasing = false;
    int note = -1;
    double position = 0.0;
    double ratio = 1.0;
    float gain = 0.0f;
    float envelope = 0.0f;
  };

  static constexpr int kVoices = 16;
  std::vector<float> left_;
  std::vector<float> right_;
  int sampleRate_ = 0;
  int rootNote_ = 60;
  double outputRate_ = 48000.0;
  std::array<Voice, kVoices> voices_{};
  float gain_ = 1.0f;
  bool loop_ = false;
  std::string name_;
};
