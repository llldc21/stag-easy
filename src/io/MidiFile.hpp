#pragma once

#include <filesystem>
#include <string>
#include <vector>

#include "core/Types.hpp"

namespace stag {

// Writes a type-0 Standard MIDI File from timestamped channel events.
// Timestamps are nanoseconds from one monotonic clock; the earliest event
// becomes tick 0. Channel messages only (status 0x80..0xEF); others are skipped.
// Runs outside the audio thread.
bool writeMidiFile(const std::filesystem::path& path, const std::vector<MidiEvent>& events,
                   double bpm, std::string& error, int ppq = 480);

} // namespace stag
