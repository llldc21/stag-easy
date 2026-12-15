#include "core/Mixer.hpp"

#include <algorithm>

namespace stag {

bool Mixer::addLayer(Layer* layer) {
  if (!layer || layers_.size() >= static_cast<std::size_t>(kMaxLayers)) {
    return false;
  }
  layers_.push_back(layer);
  return true;
}

void Mixer::prepare(int maxBlock) {
  for (Layer* layer : layers_) {
    layer->prepare(maxBlock);
  }
}

bool Mixer::anySolo() const {
  return std::any_of(layers_.begin(), layers_.end(),
                     [](const Layer* layer) { return layer->solo(); });
}

void Mixer::render(float* outL, float* outR, int numSamples) {
  std::fill(outL, outL + numSamples, 0.0f);
  std::fill(outR, outR + numSamples, 0.0f);
  const bool solo = anySolo();
  for (Layer* layer : layers_) {
    if (layer->audible(solo)) {
      layer->render(outL, outR, numSamples);
    }
  }
}

void Mixer::allNotesOff() {
  for (Layer* layer : layers_) {
    layer->allNotesOff();
  }
}

} // namespace stag
