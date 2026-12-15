#pragma once

#include <algorithm>
#include <atomic>
#include <cstddef>
#include <vector>

namespace stag {

// Master bus: 3-band EQ, bus compressor, global reverb send and a peak
// limiter. prepare() runs outside the audio thread; render() is real-time safe.
// The plugin setters may be called from the UI thread: they only store atomics.
class Master {
public:
  void prepare(double sampleRate, int maxBlock);
  void setVolume(float volume);
  void setReverbSend(float send);
  float volume() const { return volume_; }
  float reverbSend() const { return reverbSend_; }

  // Plugin parameters use 0..1, the same normalized range as the preset.
  void setEqEnabled(bool on);
  void setEqLow(float value);
  void setEqMid(float value);
  void setEqHigh(float value);
  void setCompressorEnabled(bool on);
  void setCompressorThreshold(float value);
  void setCompressorRatio(float value);
  void setCompressorMakeup(float value);
  void setLimiterEnabled(bool on);
  void setLimiterCeiling(float value);
  void setLimiterRelease(float value);

  void render(float* outL, float* outR, int numSamples);
  float lastPeakL() const { return peakL_; }
  float lastPeakR() const { return peakR_; }

private:
  struct Biquad {
    float b0 = 1.0f;
    float b1 = 0.0f;
    float b2 = 0.0f;
    float a1 = 0.0f;
    float a2 = 0.0f;
    float z1 = 0.0f;
    float z2 = 0.0f;

    void reset() { z1 = z2 = 0.0f; }
    float process(float input) {
      const float output = b0 * input + z1;
      z1 = b1 * input - a1 * output + z2;
      z2 = b2 * input - a2 * output;
      return output;
    }
    void setLowShelf(double sampleRate, float gainDb, float frequency);
    void setPeaking(double sampleRate, float gainDb, float frequency, float q);
    void setHighShelf(double sampleRate, float gainDb, float frequency);
  };

  static float normalizedGainDb(float value);

  void updateEq();
  void updateCompressor();
  void updateLimiter();
  // Damped comb filter (Schroeder reverb building block).
  struct Comb {
    std::vector<float> buffer;
    std::size_t index = 0;
    float filterState = 0.0f;
    float feedback = 0.80f;
    float damp = 0.30f;

    void prepare(std::size_t length) {
      buffer.assign(std::max<std::size_t>(length, 1), 0.0f);
      index = 0;
      filterState = 0.0f;
    }

    float process(float input) {
      const float delayed = buffer[index];
      filterState = delayed * (1.0f - damp) + filterState * damp;
      buffer[index] = input + filterState * feedback;
      if (++index >= buffer.size()) {
        index = 0;
      }
      return delayed;
    }
  };

  struct Allpass {
    std::vector<float> buffer;
    std::size_t index = 0;
    float feedback = 0.5f;

    void prepare(std::size_t length) {
      buffer.assign(std::max<std::size_t>(length, 1), 0.0f);
      index = 0;
    }

    float process(float input) {
      const float delayed = buffer[index];
      const float output = -input + delayed;
      buffer[index] = input + delayed * feedback;
      if (++index >= buffer.size()) {
        index = 0;
      }
      return output;
    }
  };

  double sampleRate_ = 44100.0;
  float volume_ = 0.8f;
  float reverbSend_ = 0.2f;
  float limiterGain_ = 1.0f;
  float releaseCoef_ = 0.0f;
  float peakL_ = 0.0f;
  float peakR_ = 0.0f;
  std::vector<Comb> combsL_;
  std::vector<Comb> combsR_;
  std::vector<Allpass> allpassL_;
  std::vector<Allpass> allpassR_;

  // Plugin parameters, written by the UI thread and read once per block.
  std::atomic<bool> eqEnabled_{true};
  std::atomic<float> eqLow_{0.52f};
  std::atomic<float> eqMid_{0.48f};
  std::atomic<float> eqHigh_{0.55f};
  std::atomic<bool> compressorEnabled_{false};
  std::atomic<float> compressorThreshold_{0.62f};
  std::atomic<float> compressorRatio_{0.40f};
  std::atomic<float> compressorMakeup_{0.18f};
  std::atomic<bool> limiterEnabled_{true};
  std::atomic<float> limiterCeiling_{0.94f};
  std::atomic<float> limiterRelease_{0.35f};

  // Audio-thread state and the last applied parameters.
  Biquad eqLowL_;
  Biquad eqLowR_;
  Biquad eqMidL_;
  Biquad eqMidR_;
  Biquad eqHighL_;
  Biquad eqHighR_;
  bool appliedEqEnabled_ = false;
  float appliedEqLow_ = -1.0f;
  float appliedEqMid_ = -1.0f;
  float appliedEqHigh_ = -1.0f;

  float compAttack_ = 0.0f;
  float compRelease_ = 0.0f;
  float compEnvelope_ = 0.0f;
  bool appliedCompressorEnabled_ = false;
  float appliedCompressorThreshold_ = -1.0f;
  float appliedCompressorRatio_ = -1.0f;
  float appliedCompressorMakeup_ = -1.0f;

  bool appliedLimiterEnabled_ = false;
  float appliedLimiterCeiling_ = -1.0f;
  float appliedLimiterRelease_ = -1.0f;
};

} // namespace stag
