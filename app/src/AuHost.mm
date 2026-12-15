#import <Cocoa/Cocoa.h>
#import <AudioToolbox/AudioToolbox.h>
#import <AudioToolbox/AUCocoaUIView.h>

#include "AuHost.h"

#include <algorithm>
#include <atomic>
#include <cstdio>
#include <cstring>

namespace stag {

namespace {

std::string encodeId(const AudioComponentDescription& desc) {
  char buffer[40] = {};
  std::snprintf(buffer, sizeof(buffer), "au:%08x:%08x:%08x",
                static_cast<unsigned>(desc.componentType),
                static_cast<unsigned>(desc.componentSubType),
                static_cast<unsigned>(desc.componentManufacturer));
  return buffer;
}

bool decodeId(const std::string& id, AudioComponentDescription& out) {
  unsigned type = 0;
  unsigned subtype = 0;
  unsigned manufacturer = 0;
  if (std::sscanf(id.c_str(), "au:%8x:%8x:%8x", &type, &subtype, &manufacturer) != 3) {
    return false;
  }
  out.componentType = static_cast<OSType>(type);
  out.componentSubType = static_cast<OSType>(subtype);
  out.componentManufacturer = static_cast<OSType>(manufacturer);
  out.componentFlags = 0;
  out.componentFlagsMask = 0;
  return true;
}

AudioComponent findComponent(const AudioComponentDescription& wanted) {
  AudioComponentDescription query = {kAudioUnitType_Effect, 0, 0, 0, 0};
  AudioComponent component = nullptr;
  while ((component = AudioComponentFindNext(component, &query))) {
    AudioComponentDescription found = {};
    if (AudioComponentGetDescription(component, &found) == noErr &&
        found.componentType == wanted.componentType &&
        found.componentSubType == wanted.componentSubType &&
        found.componentManufacturer == wanted.componentManufacturer) {
      return component;
    }
  }
  return nullptr;
}

std::string componentName(AudioComponent component) {
  CFStringRef name = nullptr;
  if (AudioComponentCopyName(component, &name) != noErr || !name) {
    return {};
  }
  NSString* text = (__bridge_transfer NSString*)name;
  return text.UTF8String ? std::string(text.UTF8String) : std::string();
}

void splitName(const std::string& full, std::string& manufacturer, std::string& name) {
  const std::size_t separator = full.find(": ");
  if (separator == std::string::npos) {
    manufacturer.clear();
    name = full;
    return;
  }
  manufacturer = full.substr(0, separator);
  name = full.substr(separator + 2);
}

} // namespace

struct AuHost::Impl {
  double sampleRate = 48000.0;
  int maxBlock = 512;
  AudioComponentInstance unit = nullptr;
  AudioComponentDescription description = {};
  std::string identifier;
  std::string name;
  std::atomic<bool> bypassed{false};
  double sampleTime = 0.0;
  float* pendingL = nullptr;
  float* pendingR = nullptr;
  NSWindow* editorWindow = nil;
  NSView* editorView = nil;
  id<AUCocoaUIBase> editorFactory = nil;

  static OSStatus inputProc(void* refCon, AudioUnitRenderActionFlags* flags,
                            const AudioTimeStamp* timestamp, UInt32 busNumber,
                            UInt32 frameCount, AudioBufferList* data) {
    (void)flags;
    (void)timestamp;
    (void)busNumber;
    Impl* self = static_cast<Impl*>(refCon);
    if (!self || !data) {
      return noErr;
    }
    if (data->mNumberBuffers == 1 && data->mBuffers[0].mNumberChannels == 2) {
      float* out = static_cast<float*>(data->mBuffers[0].mData);
      if (!out || !self->pendingL || !self->pendingR) {
        return noErr;
      }
      for (UInt32 i = 0; i < frameCount; ++i) {
        out[2 * i] = self->pendingL[i];
        out[2 * i + 1] = self->pendingR[i];
      }
      return noErr;
    }
    for (UInt32 b = 0; b < data->mNumberBuffers; ++b) {
      float* out = static_cast<float*>(data->mBuffers[b].mData);
      const float* in = b == 0 ? self->pendingL : self->pendingR;
      if (!out || !in) {
        continue;
      }
      for (UInt32 i = 0; i < frameCount; ++i) {
        out[i] = in[i];
      }
    }
    return noErr;
  }

  void unload() {
    if (editorWindow) {
      [editorWindow close];
      editorWindow = nil;
    }
    editorView = nil;
    editorFactory = nil;
    if (unit) {
      AudioUnitUninitialize(unit);
      AudioComponentInstanceDispose(unit);
      unit = nullptr;
    }
    identifier.clear();
    name.clear();
    sampleTime = 0.0;
    bypassed.store(false, std::memory_order_relaxed);
  }
};

AuHost::AuHost() : impl_(new Impl()) {}
AuHost::~AuHost() {
  impl_->unload();
  delete impl_;
}

std::vector<AuHost::Info> AuHost::listEffects() {
  std::vector<Info> effects;
  AudioComponentDescription query = {kAudioUnitType_Effect, 0, 0, 0, 0};
  AudioComponent component = nullptr;
  while ((component = AudioComponentFindNext(component, &query))) {
    AudioComponentDescription found = {};
    if (AudioComponentGetDescription(component, &found) != noErr) {
      continue;
    }
    Info info;
    info.id = encodeId(found);
    splitName(componentName(component), info.manufacturer, info.name);
    effects.push_back(std::move(info));
  }
  std::sort(effects.begin(), effects.end(), [](const Info& a, const Info& b) {
    return a.name == b.name ? a.manufacturer < b.manufacturer : a.name < b.name;
  });
  return effects;
}

bool AuHost::prepare(double sampleRate, int maxBlock, std::string& error) {
  if (sampleRate <= 0.0 || maxBlock <= 0) {
    error = "invalid audio format";
    return false;
  }
  impl_->sampleRate = sampleRate;
  impl_->maxBlock = maxBlock;
  error.clear();
  return true;
}

bool AuHost::load(const std::string& pluginId, const std::string& stateBase64, std::string& error) {
  impl_->unload();
  AudioComponentDescription description = {};
  if (!decodeId(pluginId, description)) {
    error = "id de AU inválido";
    return false;
  }
  AudioComponent component = findComponent(description);
  if (!component) {
    error = "AU não encontrado: " + pluginId;
    return false;
  }
  AudioComponentInstance unit = nullptr;
  if (AudioComponentInstanceNew(component, &unit) != noErr || !unit) {
    error = "não foi possível instanciar o AU";
    return false;
  }

  AudioStreamBasicDescription format = {};
  format.mSampleRate = impl_->sampleRate;
  format.mFormatID = kAudioFormatLinearPCM;
  format.mFormatFlags = kAudioFormatFlagsNativeFloatPacked | kAudioFormatFlagIsNonInterleaved;
  format.mBytesPerPacket = sizeof(float);
  format.mFramesPerPacket = 1;
  format.mBytesPerFrame = sizeof(float);
  format.mChannelsPerFrame = 2;
  format.mBitsPerChannel = 32;

  OSStatus status = AudioUnitSetProperty(unit, kAudioUnitProperty_StreamFormat,
                                         kAudioUnitScope_Input, 0, &format, sizeof(format));
  if (status == noErr) {
    status = AudioUnitSetProperty(unit, kAudioUnitProperty_StreamFormat,
                                  kAudioUnitScope_Output, 0, &format, sizeof(format));
  }
  AURenderCallbackStruct callback = {&Impl::inputProc, impl_};
  if (status == noErr) {
    status = AudioUnitSetProperty(unit, kAudioUnitProperty_SetRenderCallback,
                                  kAudioUnitScope_Input, 0, &callback, sizeof(callback));
  }
  UInt32 maxFrames = static_cast<UInt32>(impl_->maxBlock);
  if (status == noErr) {
    status = AudioUnitSetProperty(unit, kAudioUnitProperty_MaximumFramesPerSlice,
                                  kAudioUnitScope_Global, 0, &maxFrames, sizeof(maxFrames));
  }

  if (status == noErr && !stateBase64.empty()) {
    NSString* text = [NSString stringWithUTF8String:stateBase64.c_str()];
    NSData* data = text ? [[NSData alloc] initWithBase64EncodedString:text options:0] : nil;
    id plist = data ? [NSPropertyListSerialization propertyListWithData:data
                                                               options:0
                                                                format:nil
                                                                 error:nil]
                   : nil;
    if (plist) {
      CFPropertyListRef ref = (__bridge CFPropertyListRef)plist;
      AudioUnitSetProperty(unit, kAudioUnitProperty_ClassInfo, kAudioUnitScope_Global, 0, &ref,
                           sizeof(ref));
    }
  }

  if (status == noErr) {
    status = AudioUnitInitialize(unit);
  }
  if (status != noErr) {
    AudioComponentInstanceDispose(unit);
    error = "falha ao preparar o AU (" + std::to_string(static_cast<int>(status)) + ")";
    return false;
  }

  impl_->unit = unit;
  impl_->description = description;
  impl_->identifier = pluginId;
  impl_->name = componentName(component);
  error.clear();
  return true;
}

void AuHost::unload() { impl_->unload(); }

bool AuHost::loaded() const { return impl_->unit != nullptr; }
std::string AuHost::pluginId() const { return impl_->identifier; }
std::string AuHost::name() const { return impl_->name; }

void AuHost::setBypassed(bool bypassed) {
  impl_->bypassed.store(bypassed, std::memory_order_relaxed);
}
bool AuHost::bypassed() const {
  return impl_->bypassed.load(std::memory_order_relaxed);
}

void AuHost::process(float* left, float* right, int frames) {
  if (!impl_->unit || frames <= 0 || impl_->bypassed.load(std::memory_order_relaxed)) {
    return;
  }
  impl_->pendingL = left;
  impl_->pendingR = right;
  struct {
    AudioBufferList list;
    AudioBuffer second;
  } storage = {};
  storage.list.mNumberBuffers = 2;
  storage.list.mBuffers[0].mNumberChannels = 1;
  storage.list.mBuffers[0].mDataByteSize = static_cast<UInt32>(frames) * sizeof(float);
  storage.list.mBuffers[0].mData = left;
  storage.second.mNumberChannels = 1;
  storage.second.mDataByteSize = static_cast<UInt32>(frames) * sizeof(float);
  storage.second.mData = right;

  AudioTimeStamp timestamp = {};
  timestamp.mSampleTime = impl_->sampleTime;
  timestamp.mFlags = kAudioTimeStampSampleTimeValid;
  impl_->sampleTime += frames;
  AudioUnitRenderActionFlags flags = 0;
  AudioUnitRender(impl_->unit, &flags, &timestamp, 0, static_cast<UInt32>(frames),
                  &storage.list);
  impl_->pendingL = nullptr;
  impl_->pendingR = nullptr;
}

std::string AuHost::stateBase64() const {
  if (!impl_->unit) {
    return {};
  }
  CFPropertyListRef classInfo = nullptr;
  UInt32 size = sizeof(classInfo);
  if (AudioUnitGetProperty(impl_->unit, kAudioUnitProperty_ClassInfo, kAudioUnitScope_Global, 0,
                           &classInfo, &size) != noErr ||
      !classInfo) {
    return {};
  }
  NSData* data = [NSPropertyListSerialization dataWithPropertyList:(__bridge id)classInfo
                                                            format:NSPropertyListBinaryFormat_v1_0
                                                           options:0
                                                             error:nil];
  CFRelease(classInfo);
  if (!data) {
    return {};
  }
  NSString* text = [data base64EncodedStringWithOptions:0];
  return text ? std::string(text.UTF8String) : std::string();
}

void AuHost::openEditor() {
  if (!impl_->unit) {
    return;
  }
  (void)[NSApplication sharedApplication];
  if (impl_->editorWindow) {
    [impl_->editorWindow makeKeyAndOrderFront:nil];
    return;
  }
  AudioUnitCocoaViewInfo viewInfo = {};
  UInt32 size = sizeof(viewInfo);
  if (AudioUnitGetProperty(impl_->unit, kAudioUnitProperty_CocoaUI, kAudioUnitScope_Global, 0,
                           &viewInfo, &size) != noErr) {
    return;
  }
  NSString* className = (__bridge NSString*)viewInfo.mCocoaAUViewClass[0];
  NSURL* bundleUrl = (__bridge NSURL*)viewInfo.mCocoaAUViewBundleLocation;
  Class factoryClass = className ? NSClassFromString(className) : Nil;
  if (!factoryClass && bundleUrl) {
    NSBundle* bundle = [NSBundle bundleWithURL:bundleUrl];
    [bundle load];
    factoryClass = className ? [bundle classNamed:className] : Nil;
  }
  if (!factoryClass) {
    return;
  }
  id<AUCocoaUIBase> factory = (id<AUCocoaUIBase>)[[factoryClass alloc] init];
  NSView* view = [factory uiViewForAudioUnit:impl_->unit withSize:NSMakeSize(900, 600)];
  if (!view) {
    return;
  }
  NSWindow* window = [[NSWindow alloc]
      initWithContentRect:view.frame
                styleMask:(NSWindowStyleMaskTitled | NSWindowStyleMaskClosable |
                           NSWindowStyleMaskMiniaturizable)
                  backing:NSBackingStoreBuffered
                    defer:NO];
  window.title = [NSString stringWithUTF8String:impl_->name.c_str()];
  window.contentView = view;
  window.releasedWhenClosed = NO;
  [window makeKeyAndOrderFront:nil];
  impl_->editorFactory = factory;
  impl_->editorView = view;
  impl_->editorWindow = window;
}

} // namespace stag
