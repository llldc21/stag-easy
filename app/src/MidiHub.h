#pragma once

#include <functional>
#include <string>
#include <vector>

#include "core/Types.hpp"

// CoreMIDI input. The callback only parses bytes into MidiEvent and hands them
// to the sink; it never interprets notes or channels.
class MidiHub {
public:
  using Sink = std::function<void(const stag::MidiEvent&)>;

  MidiHub() = default;
  ~MidiHub();
  MidiHub(const MidiHub&) = delete;
  MidiHub& operator=(const MidiHub&) = delete;

  bool open(Sink sink, std::string& error);
  void close();

  int sourceCount() const;
  std::string sourceNames() const;

  // Internal: CoreMIDI callback entry points.
  void handlePacketList(const void* packetList);
  // Connects new CoreMIDI sources and drops removed ones. Runs on setup
  // notifications, so a keyboard plugged in after launch is picked up.
  void refreshSources();

private:
  struct Impl;
  Impl* impl_ = nullptr;
  Sink sink_;
};
