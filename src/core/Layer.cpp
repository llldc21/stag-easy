#include "core/Layer.hpp"

#include <algorithm>
#include <cmath>

namespace stag {

Layer::Layer(std::uint32_t id, SamplerEngine* engine) : id_(id), engine_(engine) {}

void Layer::prepare(int maxBlock) {
  const std::size_t size = static_cast<std::size_t>(std::max(maxBlock, 0));
  scratchL_.assign(size, 0.0f);
  scratchR_.assign(size, 0.0f);
}

void Layer::setVolume(float volume) {
  volume_ = std::clamp(volume, 0.0f, 1.0f);
}

void Layer::setPan(float pan) {
  pan_ = std::clamp(pan, -1.0f, 1.0f);
}

void Layer::setNoteRange(int low, int high) {
  if (low > high) {
    std::swap(low, high);
  }
  noteLow_ = std::clamp(low, 0, 127);
  noteHigh_ = std::clamp(high, 0, 127);
}

void Layer::setVelocityRange(int low, int high) {
  if (low > high) {
    std::swap(low, high);
  }
  velLow_ = std::clamp(low, 1, 127);
  velHigh_ = std::clamp(high, 1, 127);
}

bool Layer::accepts(int channel, int note, int velocity) const {
  if (channel_ != -1 && channel != channel_) {
    return false;
  }
  const int played = note + transpose_;
  if (played < noteLow_ || played > noteHigh_) {
    return false;
  }
  return velocity >= velLow_ && velocity <= velHigh_;
}

bool Layer::audible(bool anySolo) const {
  return enabled_ && !mute_ && (!anySolo || solo_);
}

void Layer::noteOn(int channel, int note, float velocity) {
  if (!engine_ || !accepts(channel, note, static_cast<int>(velocity * 127.0f))) {
    return;
  }
  engine_->noteOn(channel < 0 ? 0 : channel, note + transpose_, velocity);
}

void Layer::noteOff(int channel, int note) {
  if (!engine_) {
    return;
  }
  engine_->noteOff(channel < 0 ? 0 : channel, note + transpose_);
}

void Layer::allNotesOff() {
  if (engine_) {
    engine_->allNotesOff();
  }
}

void Layer::render(float* outL, float* outR, int numSamples) {
  peak_ = 0.0f;
  if (!engine_ || numSamples <= 0) {
    return;
  }
  // prepare() sizes the scratch buffers; if the block is larger, stay silent
  // instead of allocating on the audio thread.
  if (static_cast<std::size_t>(numSamples) > scratchL_.size()) {
    return;
  }
  engine_->render(scratchL_.data(), scratchR_.data(), numSamples);
  // Equal-power pan: center keeps both channels at ~0.707.
  const float angle = (pan_ + 1.0f) * 0.25f * 3.14159265358979323846f;
  const float gainL = std::cos(angle) * volume_;
  const float gainR = std::sin(angle) * volume_;
  for (int i = 0; i < numSamples; ++i) {
    const float left = scratchL_[static_cast<std::size_t>(i)] * gainL;
    const float right = scratchR_[static_cast<std::size_t>(i)] * gainR;
    outL[i] += left;
    outR[i] += right;
    peak_ = std::max({peak_, std::abs(left), std::abs(right)});
  }
}

} // namespace stag
