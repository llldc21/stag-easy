#pragma once

#include <string>
#include <vector>

#include "core/ParamQueue.hpp"
#include "core/Types.hpp"

namespace stag {

struct MidiDeviceInfo {
  std::string id;
  std::string name;
};

// Platform boundary for CoreMIDI. The callback only pushes timestamped events
// into the lock-free queue; it never interprets notes or channels.
class MidiInput {
public:
  virtual ~MidiInput() = default;
  virtual std::vector<MidiDeviceInfo> devices() const = 0;
  virtual bool open(const std::string& deviceId, MidiQueue& queue, std::string& error) = 0;
  virtual void close() = 0;
  virtual void setQueue(MidiQueue* queue) = 0;
};

} // namespace stag
