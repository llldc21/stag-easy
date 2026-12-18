#include "core/SetlistService.hpp"

#include "core/Types.hpp"

namespace stag {

void normalizeSetlist(Setlist& list) {
  for (SetlistEntry& entry : list.entries) {
    if (entry.scenes.empty()) {
      SetlistScene scene;
      scene.label = entry.scene;
      entry.scenes.push_back(std::move(scene));
    }
  }
}

std::size_t sceneCount(const SetlistEntry& entry) {
  if (!entry.scenes.empty()) {
    return entry.scenes.size();
  }
  return entry.scene.empty() ? 0 : 1;
}

std::string presetIdFor(const SetlistEntry& entry) {
  return entry.presetId.empty() ? kDefaultPresetId : entry.presetId;
}

bool entryNeedsPresetId(const SetlistEntry& entry) { return entry.presetId.empty(); }

bool appendSong(Setlist& list, SetlistEntry song, std::string& error) {
  if (list.entries.size() >= static_cast<std::size_t>(kMaxSongsPerSetlist)) {
    error = "a setlist já tem " + std::to_string(kMaxSongsPerSetlist) + " músicas";
    return false;
  }
  if (song.scenes.empty()) {
    SetlistScene scene;
    scene.label = song.scene;
    song.scenes.push_back(std::move(scene));
  }
  if (song.scenes.size() > static_cast<std::size_t>(kMaxScenesPerSong)) {
    error = "a música tem " + std::to_string(song.scenes.size()) + " cenas; o máximo é " +
            std::to_string(kMaxScenesPerSong);
    return false;
  }
  if (song.scene.empty()) {
    song.scene = song.scenes.front().label;
  }
  list.entries.push_back(std::move(song));
  error.clear();
  return true;
}

bool SetlistService::load(Setlist list, std::string& error) {
  if (list.entries.size() > static_cast<std::size_t>(kMaxSongsPerSetlist)) {
    error = "setlist exceeds " + std::to_string(kMaxSongsPerSetlist) + " songs";
    return false;
  }
  normalizeSetlist(list);
  list_ = std::move(list);
  index_ = 0;
  error.clear();
  return true;
}

const SetlistEntry* SetlistService::current() const {
  if (list_.entries.empty()) {
    return nullptr;
  }
  return &list_.entries[index_];
}

const SetlistEntry* SetlistService::next() {
  if (list_.entries.empty()) {
    return nullptr;
  }
  index_ = (index_ + 1) % list_.entries.size();
  return &list_.entries[index_];
}

const SetlistEntry* SetlistService::prev() {
  if (list_.entries.empty()) {
    return nullptr;
  }
  index_ = (index_ + list_.entries.size() - 1) % list_.entries.size();
  return &list_.entries[index_];
}

bool SetlistService::goTo(std::size_t index) {
  if (index >= list_.entries.size()) {
    return false;
  }
  index_ = index;
  return true;
}

} // namespace stag
