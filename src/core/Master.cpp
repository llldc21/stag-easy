#include "core/Master.hpp"

#include <algorithm>
#include <cmath>

namespace stag {

namespace {

constexpr double kPi = 3.14159265358979323846;

float clamp01(float value) {
  return std::clamp(value, 0.0f, 1.0f);
}

} // namespace

void Master::Biquad::setLowShelf(double sampleRate, float gainDb, float frequency) {
  const double A = std::pow(10.0, static_cast<double>(gainDb) / 40.0);
  const double w0 = 2.0 * kPi * static_cast<double>(frequency) / sampleRate;
  const double cosw = std::cos(w0);
  const double alpha = std::sin(w0) / 2.0 * std::sqrt(2.0);
  const double beta = 2.0 * std::sqrt(A) * alpha;
  const double a0 = (A + 1.0) + (A - 1.0) * cosw + beta;
  b0 = static_cast<float>(A * ((A + 1.0) - (A - 1.0) * cosw + beta) / a0);
  b1 = static_cast<float>(2.0 * A * ((A - 1.0) - (A + 1.0) * cosw) / a0);
  b2 = static_cast<float>(A * ((A + 1.0) - (A - 1.0) * cosw - beta) / a0);
  a1 = static_cast<float>(-2.0 * ((A - 1.0) + (A + 1.0) * cosw) / a0);
  a2 = static_cast<float>(((A + 1.0) + (A - 1.0) * cosw - beta) / a0);
}

void Master::Biquad::setPeaking(double sampleRate, float gainDb, float frequency, float q) {
  const double A = std::pow(10.0, static_cast<double>(gainDb) / 40.0);
  const double w0 = 2.0 * kPi * static_cast<double>(frequency) / sampleRate;
  const double cosw = std::cos(w0);
  const double alpha = std::sin(w0) / (2.0 * static_cast<double>(q));
  const double a0 = 1.0 + alpha / A;
  b0 = static_cast<float>((1.0 + alpha * A) / a0);
  b1 = static_cast<float>(-2.0 * cosw / a0);
  b2 = static_cast<float>((1.0 - alpha * A) / a0);
  a1 = static_cast<float>(-2.0 * cosw / a0);
  a2 = static_cast<float>((1.0 - alpha / A) / a0);
}

void Master::Biquad::setHighShelf(double sampleRate, float gainDb, float frequency) {
  const double A = std::pow(10.0, static_cast<double>(gainDb) / 40.0);
  const double w0 = 2.0 * kPi * static_cast<double>(frequency) / sampleRate;
  const double cosw = std::cos(w0);
  const double alpha = std::sin(w0) / 2.0 * std::sqrt(2.0);
  const double beta = 2.0 * std::sqrt(A) * alpha;
  const double a0 = (A + 1.0) - (A - 1.0) * cosw + beta;
  b0 = static_cast<float>(A * ((A + 1.0) + (A - 1.0) * cosw + beta) / a0);
  b1 = static_cast<float>(-2.0 * A * ((A - 1.0) + (A + 1.0) * cosw) / a0);
  b2 = static_cast<float>(A * ((A + 1.0) + (A - 1.0) * cosw - beta) / a0);
  a1 = static_cast<float>(2.0 * ((A - 1.0) - (A + 1.0) * cosw) / a0);
  a2 = static_cast<float>(((A + 1.0) - (A - 1.0) * cosw - beta) / a0);
}

float Master::normalizedGainDb(float value) {
  return (clamp01(value) - 0.5f) * 24.0f;
}

void Master::setEqEnabled(bool on) { eqEnabled_.store(on, std::memory_order_relaxed); }
void Master::setEqLow(float value) { eqLow_.store(clamp01(value), std::memory_order_relaxed); }
void Master::setEqMid(float value) { eqMid_.store(clamp01(value), std::memory_order_relaxed); }
void Master::setEqHigh(float value) { eqHigh_.store(clamp01(value), std::memory_order_relaxed); }

void Master::setCompressorEnabled(bool on) {
  compressorEnabled_.store(on, std::memory_order_relaxed);
}
void Master::setCompressorThreshold(float value) {
  compressorThreshold_.store(clamp01(value), std::memory_order_relaxed);
}
void Master::setCompressorRatio(float value) {
  compressorRatio_.store(clamp01(value), std::memory_order_relaxed);
}
void Master::setCompressorMakeup(float value) {
  compressorMakeup_.store(clamp01(value), std::memory_order_relaxed);
}

void Master::setLimiterEnabled(bool on) {
  limiterEnabled_.store(on, std::memory_order_relaxed);
}
void Master::setLimiterCeiling(float value) {
  limiterCeiling_.store(clamp01(value), std::memory_order_relaxed);
}
void Master::setLimiterRelease(float value) {
  limiterRelease_.store(clamp01(value), std::memory_order_relaxed);
}

void Master::updateEq() {
  const float low = eqLow_.load(std::memory_order_relaxed);
  const float mid = eqMid_.load(std::memory_order_relaxed);
  const float high = eqHigh_.load(std::memory_order_relaxed);
  appliedEqEnabled_ = eqEnabled_.load(std::memory_order_relaxed);
  if (low != appliedEqLow_) {
    appliedEqLow_ = low;
    eqLowL_.setLowShelf(sampleRate_, normalizedGainDb(low), 120.0f);
    eqLowR_.setLowShelf(sampleRate_, normalizedGainDb(low), 120.0f);
  }
  if (mid != appliedEqMid_) {
    appliedEqMid_ = mid;
    eqMidL_.setPeaking(sampleRate_, normalizedGainDb(mid), 1000.0f, 0.9f);
    eqMidR_.setPeaking(sampleRate_, normalizedGainDb(mid), 1000.0f, 0.9f);
  }
  if (high != appliedEqHigh_) {
    appliedEqHigh_ = high;
    eqHighL_.setHighShelf(sampleRate_, normalizedGainDb(high), 6000.0f);
    eqHighR_.setHighShelf(sampleRate_, normalizedGainDb(high), 6000.0f);
  }
}

void Master::updateCompressor() {
  appliedCompressorEnabled_ = compressorEnabled_.load(std::memory_order_relaxed);
  appliedCompressorThreshold_ = compressorThreshold_.load(std::memory_order_relaxed);
  appliedCompressorRatio_ = compressorRatio_.load(std::memory_order_relaxed);
  appliedCompressorMakeup_ = compressorMakeup_.load(std::memory_order_relaxed);
  if (!appliedCompressorEnabled_) {
    compEnvelope_ = 0.0f;
  }
}

void Master::updateLimiter() {
  appliedLimiterEnabled_ = limiterEnabled_.load(std::memory_order_relaxed);
  appliedLimiterCeiling_ = limiterCeiling_.load(std::memory_order_relaxed);
  const float release = limiterRelease_.load(std::memory_order_relaxed);
  if (release != appliedLimiterRelease_) {
    appliedLimiterRelease_ = release;
    const float seconds = 0.005f + release * 0.3f;
    releaseCoef_ = 1.0f - std::exp(-1.0f / static_cast<float>(seconds * sampleRate_));
  }
}

void Master::prepare(double sampleRate, int /*maxBlock*/) {
  sampleRate_ = sampleRate > 0.0 ? sampleRate : 44100.0;
  const double scale = sampleRate_ / 44100.0;
  static constexpr std::size_t kCombLengths[4] = {1116, 1188, 1277, 1356};
  static constexpr std::size_t kAllpassLengths[2] = {556, 441};
  combsL_.clear();
  combsR_.clear();
  allpassL_.clear();
  allpassR_.clear();
  for (std::size_t i = 0; i < 4; ++i) {
    Comb left;
    left.prepare(static_cast<std::size_t>(kCombLengths[i] * scale));
    combsL_.push_back(std::move(left));
    Comb right;
    right.prepare(static_cast<std::size_t>((kCombLengths[i] + 23) * scale));
    combsR_.push_back(std::move(right));
  }
  for (std::size_t i = 0; i < 2; ++i) {
    Allpass left;
    left.prepare(static_cast<std::size_t>(kAllpassLengths[i] * scale));
    allpassL_.push_back(std::move(left));
    Allpass right;
    right.prepare(static_cast<std::size_t>((kAllpassLengths[i] + 17) * scale));
    allpassR_.push_back(std::move(right));
  }
  limiterGain_ = 1.0f;
  peakL_ = peakR_ = 0.0f;

  eqLowL_.reset();
  eqLowR_.reset();
  eqMidL_.reset();
  eqMidR_.reset();
  eqHighL_.reset();
  eqHighR_.reset();
  appliedEqLow_ = appliedEqMid_ = appliedEqHigh_ = -1.0f;
  compAttack_ = 1.0f - std::exp(-1.0f / static_cast<float>(0.005 * sampleRate_));
  compRelease_ = 1.0f - std::exp(-1.0f / static_cast<float>(0.120 * sampleRate_));
  compEnvelope_ = 0.0f;
  appliedLimiterRelease_ = -1.0f;
  updateEq();
  updateCompressor();
  updateLimiter();
}

void Master::setVolume(float volume) {
  volume_ = std::clamp(volume, 0.0f, 1.0f);
}

void Master::setReverbSend(float send) {
  reverbSend_ = std::clamp(send, 0.0f, 1.0f);
}

void Master::render(float* outL, float* outR, int numSamples) {
  updateEq();
  updateCompressor();
  updateLimiter();

  const bool eqOn = appliedEqEnabled_;
  const bool compOn = appliedCompressorEnabled_;
  const float thresholdLin =
      std::pow(10.0f, (-48.0f + appliedCompressorThreshold_ * 48.0f) / 20.0f);
  const float ratio = 1.0f + appliedCompressorRatio_ * 19.0f;
  const float makeupLin = std::pow(10.0f, appliedCompressorMakeup_ * 24.0f / 20.0f);
  const bool limiterOn = appliedLimiterEnabled_;
  const float ceiling = 0.7f + appliedLimiterCeiling_ * 0.3f;

  float peakL = 0.0f;
  float peakR = 0.0f;
  for (int i = 0; i < numSamples; ++i) {
    float left = outL[i];
    float right = outR[i];
    if (eqOn) {
      left = eqLowL_.process(left);
      right = eqLowR_.process(right);
      left = eqMidL_.process(left);
      right = eqMidR_.process(right);
      left = eqHighL_.process(left);
      right = eqHighR_.process(right);
    }
    if (compOn) {
      const float level = std::max(std::abs(left), std::abs(right));
      const float coefficient = level > compEnvelope_ ? compAttack_ : compRelease_;
      compEnvelope_ += coefficient * (level - compEnvelope_);
      float gain = makeupLin;
      if (compEnvelope_ > thresholdLin) {
        gain *= (thresholdLin + (compEnvelope_ - thresholdLin) / ratio) / compEnvelope_;
      }
      left *= gain;
      right *= gain;
    }

    const float dryL = left;
    const float dryR = right;
    float wetL = dryL * reverbSend_;
    float wetR = dryR * reverbSend_;
    for (Comb& comb : combsL_) {
      wetL += comb.process(wetL * 0.25f) * 0.25f;
    }
    for (Comb& comb : combsR_) {
      wetR += comb.process(wetR * 0.25f) * 0.25f;
    }
    for (Allpass& allpass : allpassL_) {
      wetL = allpass.process(wetL);
    }
    for (Allpass& allpass : allpassR_) {
      wetR = allpass.process(wetR);
    }

    left = (dryL + wetL * 0.5f) * volume_;
    right = (dryR + wetR * 0.5f) * volume_;

    const float peak = std::max(std::abs(left), std::abs(right));
    const float target = limiterOn && peak > ceiling ? ceiling / peak : 1.0f;
    if (target < limiterGain_) {
      limiterGain_ = target; // instant attack
    } else {
      limiterGain_ += (target - limiterGain_) * releaseCoef_;
    }
    left *= limiterGain_;
    right *= limiterGain_;
    // Safety clamp: the simple limiter has no lookahead, so one sample can overshoot.
    // shortcut: no lookahead limiter, upgrade when mastering quality matters.
    left = std::clamp(left, -1.0f, 1.0f);
    right = std::clamp(right, -1.0f, 1.0f);
    outL[i] = left;
    outR[i] = right;
    peakL = std::max(peakL, std::abs(left));
    peakR = std::max(peakR, std::abs(right));
  }
  peakL_ = peakL;
  peakR_ = peakR;
}

} // namespace stag
