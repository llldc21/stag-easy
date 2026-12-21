#pragma once

#include <algorithm>

namespace stag {

// Dry/wet gains of a layer reverb insert. Linear by owner decision: dry and
// wet are correlated at the start of a reverb, so equal power would raise the
// level around the middle of the knob. mix 0 is exactly dry, 1 exactly wet.
struct WetDryGain {
  float dry;
  float wet;
};

inline WetDryGain wetDryGain(float mix) {
  const float clamped = std::clamp(mix, 0.0f, 1.0f);
  return WetDryGain{1.0f - clamped, clamped};
}

} // namespace stag
