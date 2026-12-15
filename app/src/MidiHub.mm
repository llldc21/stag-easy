#include "MidiHub.h"

#include <CoreMIDI/CoreMIDI.h>

#include <array>
#include <chrono>
#include <cstdio>
#include <mutex>
#include <sstream>

struct MidiHub::Impl {
  MIDIClientRef client = 0;
  MIDIPortRef inputPort = 0;
  MIDIEndpointRef virtualDestination = 0;
  std::vector<MIDIEndpointRef> sources;
  std::vector<MIDIEndpointRef> connected;

  // Protects sources/connected and the byte parser. CoreMIDI may call the read
  // proc from more than one thread (input port and virtual destination), and
  // the parser state must survive across packets. Not the audio thread, so a
  // plain mutex is fine.
  std::mutex mutex;
  std::uint8_t runningStatus = 0;
  std::uint8_t pendingData[2] = {};
  int pendingCount = 0;
  bool inSysEx = false;
};

namespace {

std::string endpointName(MIDIEndpointRef endpoint) {
  CFStringRef name = nullptr;
  if (MIDIObjectGetStringProperty(endpoint, kMIDIPropertyDisplayName, &name) != noErr ||
      name == nullptr) {
    return "MIDI";
  }
  std::array<char, 256> buffer{};
  CFStringGetCString(name, buffer.data(), buffer.size(), kCFStringEncodingUTF8);
  CFRelease(name);
  return std::string(buffer.data());
}

void readProc(const MIDIPacketList* packets, void* refCon, void* /*connectRef*/) {
  auto* self = static_cast<MidiHub*>(refCon);
  self->handlePacketList(packets);
}

void notifyProc(const MIDINotification* notification, void* refCon) {
  auto* self = static_cast<MidiHub*>(refCon);
  switch (notification->messageID) {
  case kMIDIMsgSetupChanged:
  case kMIDIMsgObjectAdded:
  case kMIDIMsgObjectRemoved:
    self->refreshSources();
    break;
  default:
    break;
  }
}

} // namespace

MidiHub::~MidiHub() { close(); }

bool MidiHub::open(Sink sink, std::string& error) {
  close();
  sink_ = std::move(sink);
  impl_ = new Impl();

  // The notify proc runs on the run loop of this (main) thread, so refreshes
  // are serialized with close() on the same thread.
  if (MIDIClientCreate(CFSTR("StagEasy"), notifyProc, this, &impl_->client) != noErr) {
    error = "cannot create CoreMIDI client";
    return false;
  }
  if (MIDIInputPortCreate(impl_->client, CFSTR("StagEasy In"), readProc, this,
                          &impl_->inputPort) != noErr) {
    error = "cannot create CoreMIDI input port";
    return false;
  }

  refreshSources();

  // Virtual destination so the app can be played from any MIDI app or a test
  // tool, even when no hardware keyboard is connected.
  MIDIDestinationCreate(impl_->client, CFSTR("StagEasy In"), readProc, this,
                        &impl_->virtualDestination);
  return true;
}

void MidiHub::refreshSources() {
  if (impl_ == nullptr) {
    return;
  }
  std::lock_guard<std::mutex> lock(impl_->mutex);
  std::vector<MIDIEndpointRef> current;
  const ItemCount count = MIDIGetNumberOfSources();
  for (ItemCount i = 0; i < count; ++i) {
    MIDIEndpointRef source = MIDIGetSource(i);
    if (source != 0) {
      current.push_back(source);
    }
  }

  auto contains = [](const std::vector<MIDIEndpointRef>& list, MIDIEndpointRef endpoint) {
    for (MIDIEndpointRef entry : list) {
      if (entry == endpoint) {
        return true;
      }
    }
    return false;
  };

  for (MIDIEndpointRef endpoint : impl_->connected) {
    if (!contains(current, endpoint)) {
      MIDIPortDisconnectSource(impl_->inputPort, endpoint);
    }
  }
  std::vector<MIDIEndpointRef> connected;
  for (MIDIEndpointRef endpoint : current) {
    if (contains(impl_->connected, endpoint)) {
      connected.push_back(endpoint);
      continue;
    }
    if (MIDIPortConnectSource(impl_->inputPort, endpoint, nullptr) == noErr) {
      connected.push_back(endpoint);
      std::fprintf(stderr, "midi: connected %s\n", endpointName(endpoint).c_str());
    } else {
      std::fprintf(stderr, "midi: cannot connect %s\n", endpointName(endpoint).c_str());
    }
  }
  impl_->sources = std::move(current);
  impl_->connected = std::move(connected);
}

void MidiHub::close() {
  if (impl_ == nullptr) {
    return;
  }
  if (impl_->inputPort != 0) {
    MIDIPortDispose(impl_->inputPort);
  }
  if (impl_->virtualDestination != 0) {
    MIDIEndpointDispose(impl_->virtualDestination);
  }
  if (impl_->client != 0) {
    MIDIClientDispose(impl_->client);
  }
  delete impl_;
  impl_ = nullptr;
}

int MidiHub::sourceCount() const {
  if (impl_ == nullptr) {
    return 0;
  }
  std::lock_guard<std::mutex> lock(impl_->mutex);
  return static_cast<int>(impl_->sources.size());
}

std::string MidiHub::sourceNames() const {
  if (impl_ == nullptr) {
    return "";
  }
  std::lock_guard<std::mutex> lock(impl_->mutex);
  std::ostringstream out;
  for (std::size_t i = 0; i < impl_->sources.size(); ++i) {
    if (i != 0) {
      out << ", ";
    }
    out << endpointName(impl_->sources[i]);
  }
  return out.str();
}

void MidiHub::handlePacketList(const void* packetList) {
  if (impl_ == nullptr) {
    return;
  }
  const auto* list = static_cast<const MIDIPacketList*>(packetList);
  const auto now = std::chrono::steady_clock::now().time_since_epoch();
  const auto nanos =
      std::chrono::duration_cast<std::chrono::nanoseconds>(now).count();

  std::lock_guard<std::mutex> lock(impl_->mutex);
  const MIDIPacket* packet = &list->packet[0];
  for (UInt32 i = 0; i < list->numPackets; ++i) {
    for (UInt16 j = 0; j < packet->length; ++j) {
      const std::uint8_t byte = packet->data[j];

      // Realtime messages may appear between any two bytes and must not
      // disturb running status or a message being assembled.
      if (byte >= 0xF8) {
        continue;
      }
      if (byte == 0xF0) {
        impl_->inSysEx = true;
        impl_->runningStatus = 0;
        impl_->pendingCount = 0;
        continue;
      }
      if (impl_->inSysEx) {
        if (byte == 0xF7) {
          impl_->inSysEx = false;
        }
        continue;
      }
      if (byte >= 0x80) {
        // System common cancels running status; channel messages set it.
        impl_->runningStatus = byte >= 0xF0 ? 0 : byte;
        impl_->pendingCount = 0;
        continue;
      }
      const std::uint8_t status = impl_->runningStatus;
      if (status == 0) {
        continue;
      }
      const std::uint8_t kind = status & 0xF0;
      if (kind == 0xC0 || kind == 0xD0) {
        if (sink_) {
          sink_(stag::MidiEvent{static_cast<std::uint64_t>(nanos), status, byte, 0});
        }
        continue;
      }
      if (kind != 0x80 && kind != 0x90 && kind != 0xA0 && kind != 0xB0 &&
          kind != 0xE0) {
        continue;
      }
      impl_->pendingData[impl_->pendingCount++] = byte;
      if (impl_->pendingCount == 2) {
        impl_->pendingCount = 0;
        if (sink_) {
          sink_(stag::MidiEvent{static_cast<std::uint64_t>(nanos), status,
                                impl_->pendingData[0], impl_->pendingData[1]});
        }
      }
    }
    packet = MIDIPacketNext(packet);
  }
}
