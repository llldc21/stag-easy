#pragma once

#include <array>
#include <atomic>
#include <cstddef>
#include <utility>

#include "core/Types.hpp"

namespace stag {

// Single-producer / single-consumer lock-free ring buffer.
// Capacity must be a power of two. push/pop never allocate and never lock,
// so the MIDI thread and the audio thread can share one safely.
template <typename T, std::size_t Capacity>
class SpscQueue {
  static_assert(Capacity >= 2, "capacity must be at least 2");
  static_assert((Capacity & (Capacity - 1)) == 0, "capacity must be a power of two");

public:
  bool push(const T& value) {
    const std::size_t head = head_.load(std::memory_order_relaxed);
    const std::size_t next = (head + 1) & kMask;
    if (next == tail_.load(std::memory_order_acquire)) {
      return false; // full
    }
    buffer_[head] = value;
    head_.store(next, std::memory_order_release);
    return true;
  }

  bool pop(T& out) {
    const std::size_t tail = tail_.load(std::memory_order_relaxed);
    if (tail == head_.load(std::memory_order_acquire)) {
      return false; // empty
    }
    out = std::move(buffer_[tail]);
    tail_.store((tail + 1) & kMask, std::memory_order_release);
    return true;
  }

  bool empty() const {
    return head_.load(std::memory_order_acquire) == tail_.load(std::memory_order_acquire);
  }

  std::size_t size() const {
    const std::size_t h = head_.load(std::memory_order_acquire);
    const std::size_t t = tail_.load(std::memory_order_acquire);
    return (h - t) & kMask;
  }

  static constexpr std::size_t capacity() { return Capacity - 1; }

private:
  static constexpr std::size_t kMask = Capacity - 1;
  std::array<T, Capacity> buffer_{};
  alignas(64) std::atomic<std::size_t> head_{0};
  alignas(64) std::atomic<std::size_t> tail_{0};
};

using ParamQueue = SpscQueue<ParamEvent, 1024>;
using MidiQueue = SpscQueue<MidiEvent, 1024>;

} // namespace stag
