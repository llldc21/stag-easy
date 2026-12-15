#pragma once

#include <atomic>
#include <cstdint>
#include <functional>
#include <string>

// CoreAudio default-output stream. render() runs on the audio thread and must
// stay real-time safe (no allocation, lock or I/O).
class AudioOutput {
public:
  using RenderFn = std::function<void(float* outL, float* outR, int numSamples)>;

  AudioOutput() = default;
  ~AudioOutput();
  AudioOutput(const AudioOutput&) = delete;
  AudioOutput& operator=(const AudioOutput&) = delete;

  bool open(RenderFn render, int requestedBufferSize, std::string& error);
  void close();

  double sampleRate() const { return sampleRate_; }
  int bufferSize() const { return bufferSize_; }
  // Measured from the device properties and the active buffer, never fixed.
  double measuredOutputLatencyMs() const;
  std::uint64_t xrunCount() const { return xruns_.load(); }

  // Internal: the CoreAudio callback entry point.
  void renderBlock(float* outL, float* outR, int numSamples);

private:
  struct Impl;
  Impl* impl_ = nullptr;
  RenderFn render_;
  double sampleRate_ = 48000.0;
  int bufferSize_ = 256;
  std::atomic<std::uint64_t> xruns_{0};
};
