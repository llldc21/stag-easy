#include "WavPlayer.h"

#include <algorithm>
#include <cmath>
#include <cstdint>
#include <cstring>
#include <filesystem>
#include <fstream>
#include <iterator>

namespace {

std::uint32_t readU32(const unsigned char* p) {
  return static_cast<std::uint32_t>(p[0]) | (static_cast<std::uint32_t>(p[1]) << 8) |
         (static_cast<std::uint32_t>(p[2]) << 16) | (static_cast<std::uint32_t>(p[3]) << 24);
}
std::uint16_t readU16(const unsigned char* p) {
  return static_cast<std::uint16_t>(p[0] | (p[1] << 8));
}

} // namespace

bool WavPlayer::load(const std::string& path, std::string& error,
                     std::size_t maxMemoryBytes) {
  std::ifstream file(path, std::ios::binary);
  if (!file) {
    error = "cannot open " + path;
    return false;
  }
  std::vector<unsigned char> bytes((std::istreambuf_iterator<char>(file)),
                                  std::istreambuf_iterator<char>());
  if (bytes.size() < 44 || std::memcmp(bytes.data(), "RIFF", 4) != 0 ||
      std::memcmp(bytes.data() + 8, "WAVE", 4) != 0) {
    error = "not a WAV file";
    return false;
  }

  int channels = 1;
  int bits = 16;
  int format = 1;
  int rate = 44100;
  const unsigned char* data = nullptr;
  std::size_t dataSize = 0;

  std::size_t offset = 12;
  while (offset + 8 <= bytes.size()) {
    const unsigned char* chunk = bytes.data() + offset;
    const std::uint32_t size = readU32(chunk + 4);
    const std::size_t body = offset + 8;
    if (std::memcmp(chunk, "fmt ", 4) == 0 && body + 16 <= bytes.size()) {
      format = readU16(bytes.data() + body);
      channels = readU16(bytes.data() + body + 2);
      rate = static_cast<int>(readU32(bytes.data() + body + 4));
      bits = readU16(bytes.data() + body + 14);
    } else if (std::memcmp(chunk, "data", 4) == 0) {
      data = bytes.data() + body;
      dataSize = std::min<std::size_t>(size, bytes.size() - body);
    }
    offset = body + size + (size & 1u);
  }
  if (data == nullptr || dataSize == 0 || channels < 1) {
    error = "WAV has no audio data";
    return false;
  }

  const int frameBytes = (bits / 8) * channels;
  if (frameBytes <= 0) {
    error = "unsupported WAV format";
    return false;
  }
  const std::size_t frames = dataSize / static_cast<std::size_t>(frameBytes);
  // Both channels are kept as float, so this is the exact decoded size.
  const std::size_t memoryBytes = frames * 2u * sizeof(float);
  if (maxMemoryBytes > 0 && memoryBytes > maxMemoryBytes) {
    error = "WAV too large: " + std::to_string(memoryBytes) + " bytes (limit " +
            std::to_string(maxMemoryBytes) + ")";
    return false;
  }
  left_.assign(frames, 0.0f);
  right_.assign(frames, 0.0f);

  auto sampleAt = [&](std::size_t frame, int channel) -> float {
    const unsigned char* p = data + frame * frameBytes + channel * (bits / 8);
    if (format == 3 && bits == 32) {
      float value = 0.0f;
      std::memcpy(&value, p, sizeof(value));
      return value;
    }
    if (bits == 16) {
      return static_cast<float>(static_cast<std::int16_t>(readU16(p))) / 32768.0f;
    }
    if (bits == 24) {
      std::int32_t value = (p[0] << 8) | (p[1] << 16) | (p[2] << 24);
      return static_cast<float>(value) / 2147483648.0f;
    }
    return 0.0f;
  };

  for (std::size_t i = 0; i < frames; ++i) {
    left_[i] = sampleAt(i, 0);
    right_[i] = channels > 1 ? sampleAt(i, 1) : left_[i];
  }
  sampleRate_ = rate;
  name_ = std::filesystem::path(path).filename().string();
  return true;
}

void WavPlayer::setData(std::vector<float> left, std::vector<float> right,
                        int sampleRate, int rootNote, std::string name) {
  left_ = std::move(left);
  right_ = std::move(right);
  sampleRate_ = sampleRate;
  rootNote_ = rootNote;
  name_ = std::move(name);
}

void WavPlayer::prepare(double sampleRate) {
  outputRate_ = sampleRate > 0 ? sampleRate : sampleRate_;
}

void WavPlayer::noteOn(int note, float velocity) {
  if (!loaded()) {
    return;
  }
  Voice* target = nullptr;
  for (auto& voice : voices_) {
    if (!voice.active) {
      target = &voice;
      break;
    }
  }
  if (target == nullptr) {
    target = &voices_[0];
    for (auto& voice : voices_) {
      if (voice.envelope < target->envelope) {
        target = &voice;
      }
    }
  }
  *target = Voice{};
  target->active = true;
  target->note = note;
  target->ratio = std::pow(2.0, (note - rootNote_) / 12.0) *
                  (static_cast<double>(sampleRate_) / outputRate_);
  target->gain = std::clamp(velocity, 0.0f, 1.0f) * 0.6f;
}

void WavPlayer::noteOff(int note) {
  for (auto& voice : voices_) {
    if (voice.active && voice.note == note) {
      voice.releasing = true;
    }
  }
}

void WavPlayer::allNotesOff() {
  for (auto& voice : voices_) {
    voice.releasing = true;
  }
}

void WavPlayer::render(float* outL, float* outR, int numSamples) {
  if (!loaded()) {
    return;
  }
  const std::size_t length = left_.size();
  for (int i = 0; i < numSamples; ++i) {
    float mixL = 0.0f;
    float mixR = 0.0f;
    for (auto& voice : voices_) {
      if (!voice.active) {
        continue;
      }
      std::size_t index = static_cast<std::size_t>(voice.position);
      if (index + 1 >= length) {
        if (!loop_ || length < 2) {
          voice.active = false;
          continue;
        }
        voice.position = std::fmod(voice.position, static_cast<double>(length));
        index = static_cast<std::size_t>(voice.position);
        if (index + 1 >= length) {
          voice.position = 0.0;
          index = 0;
        }
      }
      const float frac = static_cast<float>(voice.position - static_cast<double>(index));
      const float l = left_[index] + (left_[index + 1] - left_[index]) * frac;
      const float r = right_[index] + (right_[index + 1] - right_[index]) * frac;
      const float target = voice.releasing ? 0.0f : 1.0f;
      voice.envelope += (target - voice.envelope) * 0.002f;
      mixL += l * voice.gain * voice.envelope;
      mixR += r * voice.gain * voice.envelope;
      voice.position += voice.ratio;
      if (voice.releasing && voice.envelope < 0.001f) {
        voice.active = false;
      }
    }
    outL[i] += mixL * gain_;
    outR[i] += mixR * gain_;
  }
}
