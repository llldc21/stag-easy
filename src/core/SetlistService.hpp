#pragma once

#include <cstddef>
#include <string>
#include <utility>
#include <vector>

namespace stag {

struct SetlistScene {
  std::string label;
  std::vector<std::string> chart;
  std::vector<std::pair<std::string, std::string>> extras;
};

struct SetlistEntry {
  std::string presetId;
  std::string name;
  // Legacy summary: label of the first scene. Not the active scene.
  std::string scene;
  std::string key;
  int capo = 0;
  std::string writtenKey;
  std::vector<SetlistScene> scenes;
  std::vector<std::pair<std::string, std::string>> extras;
};

struct Setlist {
  int version = 1;
  std::string id;
  std::string name;
  std::vector<SetlistEntry> entries;
  std::vector<std::pair<std::string, std::string>> extras;
};

// Fills an empty scenes list from the legacy scene string. Never rewrites a file.
void normalizeSetlist(Setlist& list);
// Scenes after normalization: at least one when the entry has a legacy scene.
std::size_t sceneCount(const SetlistEntry& entry);

// Appends one song after checking the song and scene limits. The setlist is
// unchanged on failure.
bool appendSong(Setlist& list, SetlistEntry song, std::string& error);

// The preset used when a setlist entry has no presetId.
inline constexpr const char* kDefaultPresetId = "main";

// Preset id an entry points to; an empty entry loads the default preset.
std::string presetIdFor(const SetlistEntry& entry);
bool entryNeedsPresetId(const SetlistEntry& entry);

// Ordered setlist with circular next/prev, driven by buttons or a learned CC.
class SetlistService {
public:
  bool load(Setlist list, std::string& error);
  const Setlist& list() const { return list_; }
  std::size_t index() const { return index_; }
  const SetlistEntry* current() const;
  const SetlistEntry* next();
  const SetlistEntry* prev();
  bool goTo(std::size_t index);

private:
  Setlist list_;
  std::size_t index_ = 0;
};

} // namespace stag
