#pragma once

#include <filesystem>
#include <string>
#include <vector>

#include "core/SetlistService.hpp"

namespace stag {

enum class SetlistLoadStatus { Ok, ReadOnly, Corrupt, Missing };

struct SetlistLoadResult {
  SetlistLoadStatus status = SetlistLoadStatus::Missing;
  Setlist setlist;
  std::string message;
};

// One JSON file per setlist under setlists/<uuid>.json, atomic writes, corrupt
// documents backed up and never overwritten, future versions read-only.
class SetlistRepository {
public:
  explicit SetlistRepository(std::filesystem::path dir);

  SetlistLoadResult load(const std::string& id) const;
  bool save(const Setlist& setlist, std::string& error) const;
  std::vector<std::string> listIds() const;
  std::filesystem::path pathFor(const std::string& id) const;
  static bool validId(const std::string& id);
  static std::string newId();

private:
  std::filesystem::path dir_;
};

} // namespace stag
