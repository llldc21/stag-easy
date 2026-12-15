#include "io/MidiFile.hpp"

#include <algorithm>
#include <cmath>
#include <cstdint>
#include <fstream>

namespace stag {

namespace {

constexpr std::uint32_t kMaxDelta = 0x0FFFFFFF;

void appendU16(std::string& out, std::uint16_t value) {
  out.push_back(static_cast<char>((value >> 8) & 0xFF));
  out.push_back(static_cast<char>(value & 0xFF));
}

void appendU32(std::string& out, std::uint32_t value) {
  out.push_back(static_cast<char>((value >> 24) & 0xFF));
  out.push_back(static_cast<char>((value >> 16) & 0xFF));
  out.push_back(static_cast<char>((value >> 8) & 0xFF));
  out.push_back(static_cast<char>(value & 0xFF));
}

void appendVlq(std::string& out, std::uint32_t value) {
  value &= kMaxDelta;
  std::uint8_t bytes[4];
  int count = 0;
  bytes[count++] = static_cast<std::uint8_t>(value & 0x7F);
  while ((value >>= 7) != 0) {
    bytes[count++] = static_cast<std::uint8_t>((value & 0x7F) | 0x80);
  }
  while (count > 0) {
    out.push_back(static_cast<char>(bytes[--count]));
  }
}

void appendChannelEvent(std::string& track, std::uint32_t delta, const MidiEvent& event) {
  appendVlq(track, delta);
  track.push_back(static_cast<char>(event.status));
  track.push_back(static_cast<char>(event.data1));
  const std::uint8_t kind = event.status & 0xF0u;
  if (kind != 0xC0u && kind != 0xD0u) {
    track.push_back(static_cast<char>(event.data2));
  }
}

} // namespace

bool writeMidiFile(const std::filesystem::path& path, const std::vector<MidiEvent>& events,
                   double bpm, std::string& error, int ppq) {
  if (bpm <= 0.0 || ppq <= 0) {
    error = "invalid tempo or resolution";
    return false;
  }

  std::vector<MidiEvent> sorted;
  sorted.reserve(events.size());
  for (const MidiEvent& event : events) {
    if ((event.status & 0x80u) != 0 && (event.status & 0xF0u) != 0xF0u) {
      sorted.push_back(event);
    }
  }
  std::stable_sort(sorted.begin(), sorted.end(), [](const MidiEvent& a, const MidiEvent& b) {
    return a.timestampNanos < b.timestampNanos;
  });

  const std::uint64_t start = sorted.empty() ? 0 : sorted.front().timestampNanos;
  const double ticksPerNano = bpm * static_cast<double>(ppq) / 60.0e9;

  std::string track;
  const std::uint32_t tempo = static_cast<std::uint32_t>(std::llround(60.0e6 / bpm));
  appendVlq(track, 0);
  track.push_back(static_cast<char>(0xFF));
  track.push_back(static_cast<char>(0x51));
  track.push_back(static_cast<char>(0x03));
  track.push_back(static_cast<char>((tempo >> 16) & 0xFF));
  track.push_back(static_cast<char>((tempo >> 8) & 0xFF));
  track.push_back(static_cast<char>(tempo & 0xFF));

  std::uint32_t lastTick = 0;
  for (const MidiEvent& event : sorted) {
    const double exact = static_cast<double>(event.timestampNanos - start) * ticksPerNano;
    const auto absolute = static_cast<std::uint32_t>(std::llround(exact));
    const std::uint32_t delta = absolute > lastTick ? std::min(absolute - lastTick, kMaxDelta) : 0;
    lastTick += delta;
    appendChannelEvent(track, delta, event);
  }

  appendVlq(track, 0);
  track.push_back(static_cast<char>(0xFF));
  track.push_back(static_cast<char>(0x2F));
  track.push_back(static_cast<char>(0x00));

  std::string header;
  header.append("MThd", 4);
  appendU32(header, 6);
  appendU16(header, 0);
  appendU16(header, 1);
  appendU16(header, static_cast<std::uint16_t>(ppq));

  std::error_code ec;
  if (path.has_parent_path()) {
    std::filesystem::create_directories(path.parent_path(), ec);
  }
  std::ofstream out(path, std::ios::binary | std::ios::trunc);
  if (!out) {
    error = "cannot write " + path.string();
    return false;
  }
  std::string chunk;
  chunk.append("MTrk", 4);
  appendU32(chunk, static_cast<std::uint32_t>(track.size()));
  chunk += track;
  out.write(header.data(), static_cast<std::streamsize>(header.size()));
  out.write(chunk.data(), static_cast<std::streamsize>(chunk.size()));
  if (!out) {
    error = "write failed for " + path.string();
    return false;
  }
  return true;
}

} // namespace stag
