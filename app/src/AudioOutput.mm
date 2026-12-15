#include "AudioOutput.h"

#include <AudioToolbox/AudioToolbox.h>
#include <CoreAudio/CoreAudio.h>

#include <algorithm>
#include <atomic>
#include <chrono>
#include <vector>

struct AudioOutput::Impl {
  AudioUnit unit = nullptr;
  AudioDeviceID device = kAudioObjectUnknown;
  UInt32 deviceLatencyFrames = 0;
  UInt32 safetyOffsetFrames = 0;
  std::atomic<std::uint64_t> xruns{0};
};

namespace {

OSStatus renderProc(void* refCon, AudioUnitRenderActionFlags* flags,
                    const AudioTimeStamp* timestamp, UInt32 bus, UInt32 frames,
                    AudioBufferList* ioData) {
  auto* self = static_cast<AudioOutput*>(refCon);
  if (ioData == nullptr || ioData->mNumberBuffers < 2) {
    return noErr;
  }
  float* left = static_cast<float*>(ioData->mBuffers[0].mData);
  float* right = static_cast<float*>(ioData->mBuffers[1].mData);
  if (left == nullptr || right == nullptr) {
    return noErr;
  }
  if ((flags != nullptr) && (*flags & kAudioUnitRenderAction_OutputIsSilence)) {
    std::fill(left, left + frames, 0.0f);
    std::fill(right, right + frames, 0.0f);
    return noErr;
  }
  self->renderBlock(left, right, static_cast<int>(frames));
  return noErr;
}

AudioDeviceID defaultOutputDevice() {
  AudioObjectPropertyAddress address{kAudioHardwarePropertyDefaultOutputDevice,
                                     kAudioObjectPropertyScopeGlobal,
                                     kAudioObjectPropertyElementMain};
  AudioDeviceID device = kAudioObjectUnknown;
  UInt32 size = sizeof(device);
  if (AudioObjectGetPropertyData(kAudioObjectSystemObject, &address, 0, nullptr, &size,
                                 &device) != noErr) {
    return kAudioObjectUnknown;
  }
  return device;
}

UInt32 deviceProperty(AudioDeviceID device, AudioObjectPropertySelector selector,
                      AudioObjectPropertyScope scope) {
  AudioObjectPropertyAddress address{selector, scope, kAudioObjectPropertyElementMain};
  UInt32 value = 0;
  UInt32 size = sizeof(value);
  if (AudioObjectGetPropertyData(device, &address, 0, nullptr, &size, &value) != noErr) {
    return 0;
  }
  return value;
}

} // namespace

AudioOutput::~AudioOutput() { close(); }

void AudioOutput::renderBlock(float* outL, float* outR, int numSamples) {
  if (!render_) {
    std::fill(outL, outL + numSamples, 0.0f);
    std::fill(outR, outR + numSamples, 0.0f);
    return;
  }
  const auto begin = std::chrono::steady_clock::now();
  render_(outL, outR, numSamples);
  const double elapsed =
      std::chrono::duration<double>(std::chrono::steady_clock::now() - begin).count();
  if (sampleRate_ > 0.0 && elapsed > static_cast<double>(numSamples) / sampleRate_) {
    ++xruns_;
  }
}

bool AudioOutput::open(RenderFn render, int requestedBufferSize, std::string& error) {
  close();
  render_ = std::move(render);
  impl_ = new Impl();

  impl_->device = defaultOutputDevice();
  if (impl_->device == kAudioObjectUnknown) {
    error = "no default output device";
    return false;
  }

  AudioComponentDescription desc{};
  desc.componentType = kAudioUnitType_Output;
  desc.componentSubType = kAudioUnitSubType_DefaultOutput;
  desc.componentManufacturer = kAudioUnitManufacturer_Apple;
  AudioComponent component = AudioComponentFindNext(nullptr, &desc);
  if (component == nullptr) {
    error = "default output audio unit not found";
    return false;
  }
  if (AudioComponentInstanceNew(component, &impl_->unit) != noErr) {
    error = "cannot create output audio unit";
    return false;
  }

  // Device sample rate, read from the hardware itself.
  AudioStreamBasicDescription hardware{};
  UInt32 size = sizeof(hardware);
  if (AudioUnitGetProperty(impl_->unit, kAudioUnitProperty_StreamFormat,
                           kAudioUnitScope_Output, 0, &hardware, &size) == noErr &&
      hardware.mSampleRate > 0.0) {
    sampleRate_ = hardware.mSampleRate;
  }

  // Buffer size on the device (frames per callback).
  AudioObjectPropertyAddress bufferAddress{kAudioDevicePropertyBufferFrameSize,
                                           kAudioObjectPropertyScopeGlobal,
                                           kAudioObjectPropertyElementMain};
  UInt32 bufferFrames = static_cast<UInt32>(
      std::clamp(requestedBufferSize, 64, 1024));
  if (AudioObjectSetPropertyData(impl_->device, &bufferAddress, 0, nullptr,
                                 sizeof(bufferFrames), &bufferFrames) == noErr) {
    bufferSize_ = static_cast<int>(bufferFrames);
  } else {
    bufferSize_ = static_cast<int>(requestedBufferSize);
  }

  AudioStreamBasicDescription format{};
  format.mSampleRate = sampleRate_;
  format.mFormatID = kAudioFormatLinearPCM;
  format.mFormatFlags =
      kAudioFormatFlagIsFloat | kAudioFormatFlagIsPacked | kAudioFormatFlagIsNonInterleaved;
  format.mChannelsPerFrame = 2;
  format.mBitsPerChannel = 32;
  format.mFramesPerPacket = 1;
  format.mBytesPerFrame = 4;
  format.mBytesPerPacket = 4;
  if (AudioUnitSetProperty(impl_->unit, kAudioUnitProperty_StreamFormat,
                           kAudioUnitScope_Input, 0, &format, sizeof(format)) != noErr) {
    error = "cannot set float stream format";
    return false;
  }

  AURenderCallbackStruct callback{};
  callback.inputProc = renderProc;
  callback.inputProcRefCon = this;
  if (AudioUnitSetProperty(impl_->unit, kAudioUnitProperty_SetRenderCallback,
                           kAudioUnitScope_Input, 0, &callback, sizeof(callback)) != noErr) {
    error = "cannot install render callback";
    return false;
  }

  if (AudioUnitInitialize(impl_->unit) != noErr) {
    error = "cannot initialize audio unit";
    return false;
  }

  impl_->deviceLatencyFrames =
      deviceProperty(impl_->device, kAudioDevicePropertyLatency, kAudioObjectPropertyScopeOutput);
  impl_->safetyOffsetFrames =
      deviceProperty(impl_->device, kAudioDevicePropertySafetyOffset,
                     kAudioObjectPropertyScopeOutput);

  if (AudioOutputUnitStart(impl_->unit) != noErr) {
    error = "cannot start audio output";
    return false;
  }
  return true;
}

void AudioOutput::close() {
  if (impl_ == nullptr) {
    return;
  }
  if (impl_->unit != nullptr) {
    AudioOutputUnitStop(impl_->unit);
    AudioUnitUninitialize(impl_->unit);
    AudioComponentInstanceDispose(impl_->unit);
    impl_->unit = nullptr;
  }
  delete impl_;
  impl_ = nullptr;
}

double AudioOutput::measuredOutputLatencyMs() const {
  if (impl_ == nullptr || sampleRate_ <= 0.0) {
    return 0.0;
  }
  const double frames = static_cast<double>(bufferSize_ + impl_->deviceLatencyFrames +
                                            impl_->safetyOffsetFrames);
  return frames / sampleRate_ * 1000.0;
}
