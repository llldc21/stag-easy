#include "core/CcLearn.hpp"

#include <algorithm>

namespace stag {

void CcLearn::start(ParamId target, std::uint32_t layerId) {
  active_ = true;
  target_ = target;
  layerId_ = layerId;
}

void CcLearn::cancel() {
  active_ = false;
}

bool CcLearn::onCc(int cc) {
  if (!active_ || cc < 0 || cc > 127) {
    return false;
  }
  // Last learned wins for the same target; other targets on this CC stay.
  std::erase_if(bindings_, [this](const CcBinding& binding) {
    return binding.target == target_ && binding.layerId == layerId_;
  });
  bindings_.push_back(CcBinding{cc, target_, layerId_});
  active_ = false;
  return true;
}

std::vector<ParamEvent> CcLearn::apply(int cc, int value) const {
  std::vector<ParamEvent> events;
  const float normalized = static_cast<float>(std::clamp(value, 0, 127)) / 127.0f;
  for (const CcBinding& binding : bindings_) {
    if (binding.cc == cc) {
      events.push_back(ParamEvent{binding.layerId, binding.target, normalized});
    }
  }
  return events;
}

void CcLearn::clearFor(std::uint32_t layerId, ParamId target) {
  std::erase_if(bindings_, [layerId, target](const CcBinding& binding) {
    return binding.layerId == layerId && binding.target == target;
  });
}

} // namespace stag
