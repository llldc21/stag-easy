#pragma once

#include <algorithm>
#include <cmath>
#include <filesystem>
#include <string>

#include "engine/SamplerEngine.hpp"

namespace stag::test {

// Minimal polyphonic sine engine used only by the tests.
class TestEngine : public SamplerEngine {
public:
  static constexpr int kMaxVoices = 32;

  bool load(const std::filesystem::path&, std::string&) override { return true; }
  void prepare(double sampleRate, int) override { sampleRate_ = sampleRate; }
  void noteOn(int, int note, float velocity) override {
    lastNoteOn = note;
    if (voices_ < kMaxVoices) {
      notes_[voices_] = note;
      amps_[voices_] = velocity;
      phases_[voices_] = 0.0f;
      ++voices_;
    }
  }
  void noteOff(int, int note) override {
    for (int i = 0; i < voices_; ++i) {
      if (notes_[i] == note) {
        amps_[i] = 0.0f;
      }
    }
  }
  void allNotesOff() override { voices_ = 0; }
  void setParam(EngineParam, float) override {}
  void render(float* outL, float* outR, int numSamples) override {
    for (int i = 0; i < numSamples; ++i) {
      float sum = 0.0f;
      for (int v = 0; v < voices_; ++v) {
        if (amps_[v] <= 0.0f) {
          continue;
        }
        sum += amps_[v] * std::sin(phases_[v]);
        const double frequency = 440.0 * std::pow(2.0, (notes_[v] - 69) / 12.0);
        phases_[v] += static_cast<float>(2.0 * 3.141592653589793 * frequency / sampleRate_);
        if (phases_[v] > 6.283185307f) {
          phases_[v] -= 6.283185307f;
        }
      }
      sum *= gain;
      outL[i] = sum;
      outR[i] = sum;
      lastPeak_ = std::max(lastPeak_, std::abs(sum));
    }
  }
  float lastRenderPeak() const override { return lastPeak_; }

  int lastNoteOn = -1;
  int voices() const { return voices_; }
  float gain = 0.2f;

private:
  double sampleRate_ = 44100.0;
  int notes_[kMaxVoices]{};
  float amps_[kMaxVoices]{};
  float phases_[kMaxVoices]{};
  int voices_ = 0;
  float lastPeak_ = 0.0f;
};

} // namespace stag::test
