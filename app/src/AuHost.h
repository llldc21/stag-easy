#pragma once

#include <string>
#include <vector>

namespace stag {

// Hosts one Audio Unit effect in the master chain on macOS. The header is pure
// C++: AppCore includes it, while AuHost.mm owns the AudioToolbox objects.
class AuHost {
public:
  struct Info {
    std::string id;
    std::string name;
    std::string manufacturer;
  };

  AuHost();
  ~AuHost();
  AuHost(const AuHost&) = delete;
  AuHost& operator=(const AuHost&) = delete;

  static std::vector<Info> listEffects();

  bool prepare(double sampleRate, int maxBlock, std::string& error);
  // Loads an effect by the id from listEffects(). Call with audio stopped.
  bool load(const std::string& pluginId, const std::string& stateBase64, std::string& error);
  void unload();

  bool loaded() const;
  std::string pluginId() const;
  std::string name() const;
  // Serialized plugin state, safe to store in the preset.
  std::string stateBase64() const;

  void setBypassed(bool bypassed);
  bool bypassed() const;

  // Audio thread: processes left/right in place.
  void process(float* left, float* right, int frames);

  // Main thread: opens (or re-focuses) the plugin's own editor window.
  void openEditor();

private:
  struct Impl;
  Impl* impl_;
};

} // namespace stag
