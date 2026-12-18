#pragma once

#include <array>

#include "core/Types.hpp"

namespace stag {

// Fixed order of the six drumpad pads. The index is the same in the audio
// engine, the preset, the status snapshot and the tests.
inline constexpr std::array<int, kDrumPadCount> kDrumPadNotes = {36, 38, 39, 42, 46, 69};
inline constexpr std::array<const char*, kDrumPadCount> kDrumPadNames = {
    "Kick", "Snare", "Clap", "Hat C", "Hat O", "Perc"};

// -1 when the note is not one of the pads.
inline int drumPadIndex(int note) {
  for (int i = 0; i < kDrumPadCount; ++i) {
    if (kDrumPadNotes[static_cast<std::size_t>(i)] == note) {
      return i;
    }
  }
  return -1;
}

inline const char* drumPadName(int note) {
  const int index = drumPadIndex(note);
  return index >= 0 ? kDrumPadNames[static_cast<std::size_t>(index)] : "Pad";
}

} // namespace stag
