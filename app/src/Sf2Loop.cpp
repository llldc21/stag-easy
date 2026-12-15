#include "Sf2Loop.h"

#include <cstdint>
#include <cstring>
#include <fstream>
#include <iterator>
#include <vector>

namespace stag {
namespace {

std::uint32_t readU32(const unsigned char* p) {
  return static_cast<std::uint32_t>(p[0]) | (static_cast<std::uint32_t>(p[1]) << 8) |
         (static_cast<std::uint32_t>(p[2]) << 16) | (static_cast<std::uint32_t>(p[3]) << 24);
}

std::uint16_t readU16(const unsigned char* p) {
  return static_cast<std::uint16_t>(p[0] | (p[1] << 8));
}

void writeU32(unsigned char* p, std::uint32_t value) {
  p[0] = static_cast<unsigned char>(value & 0xFF);
  p[1] = static_cast<unsigned char>((value >> 8) & 0xFF);
  p[2] = static_cast<unsigned char>((value >> 16) & 0xFF);
  p[3] = static_cast<unsigned char>((value >> 24) & 0xFF);
}

void writeU16(unsigned char* p, std::uint16_t value) {
  p[0] = static_cast<unsigned char>(value & 0xFF);
  p[1] = static_cast<unsigned char>((value >> 8) & 0xFF);
}

struct Chunk {
  std::size_t body = 0;
  std::size_t size = 0;
};

// Walks RIFF subchunks in [begin, end).
template <typename Fn>
void walkChunks(const unsigned char* data, std::size_t begin, std::size_t end, Fn fn) {
  std::size_t offset = begin;
  while (offset + 8 <= end) {
    const std::size_t size = readU32(data + offset + 4);
    const std::size_t body = offset + 8;
    if (body + size > end) {
      break;
    }
    fn(data + offset, body, size);
    offset = body + size + (size & 1u);
  }
}

} // namespace

std::string makeLoopedSoundfont(const std::string& soundfont,
                                const std::filesystem::path& outputDir) {
  std::ifstream file(soundfont, std::ios::binary);
  if (!file) {
    return {};
  }
  std::vector<unsigned char> bytes((std::istreambuf_iterator<char>(file)),
                                  std::istreambuf_iterator<char>());
  if (bytes.size() < 12 || std::memcmp(bytes.data(), "RIFF", 4) != 0 ||
      std::memcmp(bytes.data() + 8, "sfbk", 4) != 0) {
    return {};
  }

  Chunk shdr;
  Chunk igen;
  Chunk ibag;
  walkChunks(bytes.data(), 12, bytes.size(), [&](const unsigned char* id, std::size_t body,
                                                 std::size_t size) {
    if (std::memcmp(id, "LIST", 4) != 0 || size < 4 ||
        std::memcmp(bytes.data() + body, "pdta", 4) != 0) {
      return;
    }
    walkChunks(bytes.data(), body + 4, body + size, [&](const unsigned char* sub,
                                                        std::size_t subBody,
                                                        std::size_t subSize) {
      if (std::memcmp(sub, "shdr", 4) == 0) {
        shdr = {subBody, subSize};
      } else if (std::memcmp(sub, "igen", 4) == 0) {
        igen = {subBody, subSize};
      } else if (std::memcmp(sub, "ibag", 4) == 0) {
        ibag = {subBody, subSize};
      }
    });
  });
  if (shdr.size < 46 || igen.size < 4 || ibag.size < 8) {
    return {};
  }

  int patchedSamples = 0;

  // Give every sample a loop over its middle, where the waveform is steady.
  const std::size_t samples = shdr.size / 46 - 1;
  for (std::size_t i = 0; i < samples; ++i) {
    unsigned char* record = bytes.data() + shdr.body + i * 46;
    const std::uint32_t start = readU32(record + 20);
    const std::uint32_t end = readU32(record + 24);
    const std::uint32_t loopStart = readU32(record + 28);
    const std::uint32_t loopEnd = readU32(record + 32);
    if (end <= start + 4000 || loopEnd > loopStart) {
      continue; // too short, or already looped by the instrument
    }
    const std::uint32_t length = end - start;
    writeU32(record + 28, start + length * 2 / 5);
    writeU32(record + 32, start + length * 3 / 5);
    ++patchedSamples;
  }

  // A zone without a sample-mode generator plays one-shot. Reuse its unused
  // fine-tune generator (always 0 here) for "loop continuously" instead of
  // shifting every bag index.
  const std::size_t bags = ibag.size / 4;
  for (std::size_t bag = 0; bag + 1 < bags; ++bag) {
    const unsigned char* records = bytes.data() + ibag.body;
    const std::uint16_t first = readU16(records + bag * 4);
    const std::uint16_t last = readU16(records + (bag + 1) * 4);
    if (last <= first || (last - first) * 4 > igen.size) {
      continue;
    }
    unsigned char* gens = bytes.data() + igen.body;
    bool hasSampleMode = false;
    int fineTune = -1;
    for (std::uint16_t gen = first; gen < last; ++gen) {
      const std::uint16_t oper = readU16(gens + gen * 4);
      const std::int16_t amount = static_cast<std::int16_t>(readU16(gens + gen * 4 + 2));
      if (oper == 54) {
        hasSampleMode = true;
        break;
      }
      if (oper == 52 && amount == 0) {
        fineTune = gen;
      }
    }
    if (!hasSampleMode && fineTune >= 0) {
      writeU16(gens + fineTune * 4, 54);
      writeU16(gens + fineTune * 4 + 2, 1);
    }
  }

  if (patchedSamples == 0) {
    return {};
  }

  std::error_code ec;
  std::filesystem::create_directories(outputDir, ec);
  const std::filesystem::path source(soundfont);
  const std::size_t hash = std::hash<std::string>{}(soundfont);
  const std::filesystem::path output =
      outputDir / (source.stem().string() + "-loop-" + std::to_string(hash) + ".sf2");
  std::ofstream out(output, std::ios::binary);
  if (!out) {
    return {};
  }
  out.write(reinterpret_cast<const char*>(bytes.data()),
            static_cast<std::streamsize>(bytes.size()));
  if (!out) {
    return {};
  }
  return output.string();
}

} // namespace stag
