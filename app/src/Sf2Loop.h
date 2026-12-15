#pragma once

#include <filesystem>
#include <string>

namespace stag {

// Writes a copy of an SF2 whose samples loop, so a held continuous-pad note
// never runs out of sample. Returns an empty string when the file cannot be
// patched (caller falls back to the original soundfont).
std::string makeLoopedSoundfont(const std::string& soundfont,
                                const std::filesystem::path& outputDir);

} // namespace stag
