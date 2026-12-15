#pragma once

#include <cstdint>
#include <vector>

#include "core/Types.hpp"

namespace stag {

struct CcBinding {
  int cc = 0;
  ParamId target = ParamId::Volume;
  std::uint32_t layerId = 0;
};

// Dynamic CC learn: no default map. Every control gets any CC by learn, and
// the map is saved in the preset. A CC may drive several targets; a target
// keeps only its last learned CC.
class CcLearn {
public:
  void start(ParamId target, std::uint32_t layerId);
  void cancel();
  bool active() const { return active_; }
  ParamId pendingTarget() const { return target_; }
  std::uint32_t pendingLayer() const { return layerId_; }

  // Captures the CC while learning. Returns false when not learning or out of range.
  bool onCc(int cc);
  std::vector<ParamEvent> apply(int cc, int value) const;

  void clearAll() { bindings_.clear(); }
  void clearFor(std::uint32_t layerId, ParamId target);
  const std::vector<CcBinding>& bindings() const { return bindings_; }

private:
  std::vector<CcBinding> bindings_;
  bool active_ = false;
  ParamId target_ = ParamId::Volume;
  std::uint32_t layerId_ = 0;
};

} // namespace stag
