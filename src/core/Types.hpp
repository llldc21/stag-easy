#pragma once

#include <cstdint>

namespace stag {

inline constexpr int kMaxLayers = 8;
inline constexpr int kDrumPadCount = 6;
inline constexpr int kMaxSongsPerSetlist = 128;
inline constexpr int kMaxScenesPerSong = 16;
inline constexpr int kMaxSetlists = 32;
inline constexpr int kPresetVersion = 3;
inline constexpr int kSettingsVersion = 1;

enum class ParamId : std::uint8_t {
  Volume,
  Pan,
  Cutoff,
  Reverb,
  Attack,
  Release,
  Expression,
  MasterVolume,
  MasterReverb,
};

struct ParamEvent {
  std::uint32_t layerId = 0;
  ParamId id = ParamId::Volume;
  float value = 0.0f;
};

struct MidiEvent {
  std::uint64_t timestampNanos = 0;
  std::uint8_t status = 0;
  std::uint8_t data1 = 0;
  std::uint8_t data2 = 0;
};

inline constexpr std::uint8_t kCcSustain = 64;

inline bool isNoteOn(const MidiEvent& e) {
  return (e.status & 0xF0u) == 0x90u && e.data2 > 0;
}
inline bool isNoteOff(const MidiEvent& e) {
  return (e.status & 0xF0u) == 0x80u || ((e.status & 0xF0u) == 0x90u && e.data2 == 0);
}
inline bool isControlChange(const MidiEvent& e) {
  return (e.status & 0xF0u) == 0xB0u;
}
inline int midiChannel(const MidiEvent& e) {
  return e.status & 0x0Fu;
}

} // namespace stag
