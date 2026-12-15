#pragma once

#include <cstddef>
#include <vector>

#include "core/Layer.hpp"

namespace stag {

// Sums up to kMaxLayers audible layers. addLayer()/prepare() run outside the
// audio thread; render() does not allocate.
class Mixer {
public:
  bool addLayer(Layer* layer);
  void prepare(int maxBlock);
  void clear() { layers_.clear(); }
  std::size_t layerCount() const { return layers_.size(); }
  const std::vector<Layer*>& layers() const { return layers_; }
  bool anySolo() const;

  void render(float* outL, float* outR, int numSamples);
  void allNotesOff();

private:
  std::vector<Layer*> layers_;
};

} // namespace stag
