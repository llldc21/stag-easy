#pragma once

#include <filesystem>
#include <string>
#include <vector>

#include "io/Preset.hpp"

namespace stag {

enum class LoadStatus { Ok, ReadOnly, Corrupt, Missing };

struct PresetLoadResult {
  LoadStatus status = LoadStatus::Missing;
  Preset preset;
  std::string message;
};

// JSON preset files with atomic writes, version migration and safe handling of
// corrupt or future documents.
class PresetRepository {
public:
  explicit PresetRepository(std::filesystem::path dir);

  PresetLoadResult load(const std::string& id) const;
  bool save(const Preset& preset, std::string& error) const;
  std::vector<std::string> listIds() const;
  std::filesystem::path pathFor(const std::string& id) const;
  static bool validId(const std::string& id);

private:
  std::filesystem::path dir_;
};

} // namespace stag
