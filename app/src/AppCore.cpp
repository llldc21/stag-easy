#include "AppCore.h"

#include <algorithm>
#include <cctype>
#include <chrono>
#include <cmath>
#include <cstdio>
#include <cstdlib>
#include <ctime>
#include <fstream>
#include <set>
#include <thread>

#include "core/ReverbMix.hpp"
#include "io/MidiFile.hpp"
#include "io/SetlistRepository.hpp"
#include "Sf2Loop.h"

namespace {

std::string lowerExtension(const std::filesystem::path& path) {
  std::string ext = path.extension().string();
  std::transform(ext.begin(), ext.end(), ext.begin(),
                 [](unsigned char c) { return static_cast<char>(std::tolower(c)); });
  return ext;
}

std::filesystem::path homeDirectory() {
  const char* home = std::getenv("HOME");
  return home != nullptr ? std::filesystem::path(home) : std::filesystem::path(".");
}

float peakOf(const float* data, int count) {
  float peak = 0.0f;
  for (int i = 0; i < count; ++i) {
    peak = std::max(peak, std::abs(data[i]));
  }
  return peak;
}

std::string megabytes(std::size_t bytes) {
  const double value = static_cast<double>(bytes) / (1024.0 * 1024.0);
  char text[32];
  std::snprintf(text, sizeof(text), "%.0f MB", value);
  return text;
}

void writeSineWav(const std::filesystem::path& path, float frequency = 440.0f,
                  int frames = 12000) {
  constexpr int kRate = 48000;
  const int kFrames = frames;
  std::ofstream out(path, std::ios::binary);
  const auto u32 = [&](std::uint32_t v) {
    const char bytes[4] = {static_cast<char>(v & 0xFF), static_cast<char>((v >> 8) & 0xFF),
                          static_cast<char>((v >> 16) & 0xFF),
                          static_cast<char>((v >> 24) & 0xFF)};
    out.write(bytes, 4);
  };
  const auto u16 = [&](std::uint16_t v) {
    const char bytes[2] = {static_cast<char>(v & 0xFF), static_cast<char>((v >> 8) & 0xFF)};
    out.write(bytes, 2);
  };
  out.write("RIFF", 4);
  u32(36 + kFrames * 2);
  out.write("WAVEfmt ", 8);
  u32(16);
  u16(1);
  u16(1);
  u32(kRate);
  u32(kRate * 2);
  u16(2);
  u16(16);
  out.write("data", 4);
  u32(kFrames * 2);
  for (int i = 0; i < kFrames; ++i) {
    const float value = 0.4f * std::sin(2.0f * 3.14159265f * frequency * i / kRate);
    u16(static_cast<std::uint16_t>(static_cast<std::int16_t>(value * 32767.0f)));
  }
}

} // namespace

bool parseLayerParam(const std::string& name, LayerParam& out) {
  static const std::pair<const char*, LayerParam> kNames[] = {
      {"enabled", LayerParam::Enabled},     {"mute", LayerParam::Mute},
      {"solo", LayerParam::Solo},           {"volume", LayerParam::Volume},
      {"pan", LayerParam::Pan},             {"cutoff", LayerParam::Cutoff},
      {"reverb", LayerParam::Reverb},       {"attack", LayerParam::Attack},
      {"velocity", LayerParam::Velocity},
      {"release", LayerParam::Release},     {"noteLow", LayerParam::NoteLow},
      {"noteHigh", LayerParam::NoteHigh},   {"velLow", LayerParam::VelLow},
      {"velHigh", LayerParam::VelHigh},     {"transpose", LayerParam::Transpose},
      {"midiChannel", LayerParam::MidiChannel},
  };
  for (const auto& [key, param] : kNames) {
    if (name == key) {
      out = param;
      return true;
    }
  }
  return false;
}

std::uint64_t AppCore::nowNanos() {
  const auto now = std::chrono::steady_clock::now().time_since_epoch();
  return static_cast<std::uint64_t>(
      std::chrono::duration_cast<std::chrono::nanoseconds>(now).count());
}

void AppCore::applyLayerParam(stag::LayerData& data, LayerParam param, float value) {
  const auto unit = [](float v) { return std::clamp(v, 0.0f, 1.0f); };
  const auto whole = [](float v, int low, int high) {
    return std::clamp(static_cast<int>(std::lround(v)), low, high);
  };
  switch (param) {
  case LayerParam::Enabled:
    data.enabled = value >= 0.5f;
    break;
  case LayerParam::Mute:
    data.mute = value >= 0.5f;
    break;
  case LayerParam::Solo:
    data.solo = value >= 0.5f;
    break;
  case LayerParam::Volume:
    data.volume = unit(value);
    break;
  case LayerParam::Pan:
    data.pan = std::clamp(value, -1.0f, 1.0f);
    break;
  case LayerParam::Cutoff:
    data.cutoff = unit(value);
    break;
  case LayerParam::Reverb:
    data.reverb = unit(value);
    break;
  case LayerParam::Attack:
    data.attack = unit(value);
    break;
  case LayerParam::Velocity:
    data.velocity = unit(value);
    break;
  case LayerParam::Release:
    data.release = unit(value);
    break;
  case LayerParam::NoteLow:
    data.noteLow = whole(value, 0, 127);
    break;
  case LayerParam::NoteHigh:
    data.noteHigh = whole(value, 0, 127);
    break;
  case LayerParam::VelLow:
    data.velLow = whole(value, 1, 127);
    break;
  case LayerParam::VelHigh:
    data.velHigh = whole(value, 1, 127);
    break;
  case LayerParam::Transpose:
    data.transpose = whole(value, -48, 48);
    break;
  case LayerParam::MidiChannel:
    data.midiChannel = whole(value, -1, 15);
    break;
  }
}

AppCore::AppCore() {
  master_.prepare(48000.0, 1024);
  for (auto& peak : layerPeak_) {
    peak.store(0.0f);
  }
}

AppCore::~AppCore() { stop(); }

bool AppCore::start(int bufferSize, std::string& error) {
  support_ = homeDirectory() / "Library/Application Support/StagEasy";
  std::error_code ec;
  std::filesystem::create_directories(support_, ec);

  std::string warning;
  stag::SettingsStore settingsStore(support_ / "settings.json");
  settings_ = settingsStore.load(&warning);
  drumVolume_.store(std::clamp(settings_.drumVolume, 0.0f, 1.0f));
  continuousVolume_.store(std::clamp(settings_.continuousVolume, 0.0f, 1.0f));
  if (stag::isValidBufferSize(settings_.bufferSize)) {
    bufferSize = settings_.bufferSize;
  }
  bufferSize_ = bufferSize;
  samples_ = settings_.samplesPath.empty() ? support_ / "Samples"
                                          : std::filesystem::path(settings_.samplesPath);
  presets_ = settings_.presetsPath.empty() ? support_ / "presets"
                                          : std::filesystem::path(settings_.presetsPath);
  setlists_ = support_ / "setlists";
  std::filesystem::create_directories(samples_, ec);
  std::filesystem::create_directories(presets_, ec);
  std::filesystem::create_directories(setlists_, ec);

  if (!audio_.open([this](float* l, float* r, int n) { render(l, r, n); }, bufferSize,
                   error)) {
    return false;
  }
  if (!synth_.prepare(audio_.sampleRate(), error)) {
    return false;
  }
  configureSynthChannels();
  settings_.sampleRate = audio_.sampleRate();
  master_.prepare(audio_.sampleRate(), 1024);
  applyPadVolume(true);
  applyPadVolume(false);

  if (!loadInitialState(error)) {
    return false;
  }
  if (!loadActiveSetlist(error)) {
    return false;
  }
  loadPresetPadTimbres(error);
  applyPadVolume(true);
  if (!settings_.continuousTimbrePath.empty()) {
    std::string loadError;
    if (!loadContinuousTimbreLocked(settings_.continuousTimbrePath, loadError)) {
      error = loadError;
    }
  }

  if (!midi_.open([this](const stag::MidiEvent& event) { midiIn(event); }, error)) {
    return false;
  }

  ready_.store(true, std::memory_order_release);
  started_ = true;
  return true;
}

void AppCore::stop() {
  ready_.store(false);
  midi_.close();
  audio_.close();
  synth_.shutdown();
  started_ = false;
}

bool AppCore::loadInitialState(std::string& error) {
  stag::PresetRepository repository(presets_);
  const stag::PresetLoadResult loaded = repository.load("main");
  bool needsSave = loaded.status != stag::LoadStatus::Ok;
  if (loaded.status == stag::LoadStatus::Ok) {
    preset_ = loaded.preset;
    preset_.id = "main";
  } else {
    createDefaultPreset();
  }
  presetReadOnly_ = loaded.status == stag::LoadStatus::ReadOnly;

  // One-time seed from the legacy global drumpad timbre. After this the preset
  // is the only source: a pad without an entry is silent.
  if (!preset_.drumPadsSpecified) {
    preset_.drumPadsSpecified = true;
    preset_.drumPads.clear();
    if (!settings_.drumTimbrePath.empty()) {
      for (int note : stag::kDrumPadNotes) {
        preset_.drumPads.push_back(stag::PadTimbre{note, settings_.drumTimbrePath, {}});
      }
    }
    needsSave = true;
  }

  layerCount_ = static_cast<int>(std::min<std::size_t>(preset_.layers.size(), stag::kMaxLayers));
  preset_.layers.resize(static_cast<std::size_t>(layerCount_));
  for (int i = 0; i < layerCount_; ++i) {
    auto& layer = layers_[i];
    layer.data = preset_.layers[i];
    layer.channel = i;
    if (!layer.data.samplePath.empty()) {
      std::string loadError;
      if (!loadLayerTimbre(i, layer.data.samplePath, loadError)) {
        error = loadError; // a missing timbre is reported, but the app still runs
      }
    } else {
      applyLayerMix(i);
    }
  }

  master_.setVolume(preset_.masterVolume);
  masterVolume_.store(preset_.masterVolume, std::memory_order_relaxed);
  master_.setReverbSend(preset_.masterReverb);
  applyPluginStates();
  std::string auError;
  reloadAuSlotsLocked(auError);
  if (!auError.empty()) {
    error = auError; // a missing plugin is reported, but the app still runs
  }
  std::string layerAuError;
  reloadLayerReverbAus(layerAuError);
  if (!layerAuError.empty() && error.empty()) {
    error = layerAuError;
  }
  auRevision_ = 1;
  refreshStatusStrings();

  if (needsSave && !presetReadOnly_) {
    std::string saveError;
    savePreset(saveError);
  }
  savedPreset_ = preset_;
  return true;
}

bool AppCore::loadActiveSetlist(std::string& error) {
  stag::SetlistRepository repository(setlists_);
  std::string id = settings_.setlistId;
  stag::SetlistLoadResult loaded;
  if (!id.empty()) {
    loaded = repository.load(id);
  }
  if (id.empty() || loaded.status == stag::SetlistLoadStatus::Missing ||
      loaded.status == stag::SetlistLoadStatus::Corrupt) {
    stag::Setlist fresh;
    fresh.id = stag::SetlistRepository::newId();
    fresh.name = "Setlist";
    std::string saveError;
    if (!repository.save(fresh, saveError)) {
      error = saveError;
      return false;
    }
    settings_.setlistId = fresh.id;
    saveSettings();
    loaded.status = stag::SetlistLoadStatus::Ok;
    loaded.setlist = std::move(fresh);
    loaded.message.clear();
  }
  setlistReadOnly_ = loaded.status == stag::SetlistLoadStatus::ReadOnly;
  setlistMessage_ = loaded.message;
  std::string loadError;
  if (!setlistService_.load(loaded.setlist, loadError)) {
    stag::Setlist empty;
    empty.id = loaded.setlist.id;
    empty.name = loaded.setlist.name;
    setlistService_.load(empty, loadError);
    setlistMessage_ = loadError;
  }
  ++setlistRevision_;
  error.clear();
  return true;
}

AppCore::ChartPreview AppCore::previewChart(const std::string& text,
                                            const std::string& fileName) const {
  ChartPreview preview;
  if (!stag::chartFileNameAllowed(fileName)) {
    preview.message = "use um arquivo .txt ou .md";
    return preview;
  }
  const stag::ChartParseResult parsed = stag::parseChart(text);
  if (!parsed.ok) {
    preview.line = parsed.line;
    preview.message = parsed.message;
    return preview;
  }
  preview.ok = true;
  preview.name = parsed.song.name;
  preview.key = parsed.song.key;
  preview.capo = parsed.song.capo;
  preview.writtenKey = parsed.song.writtenKey;
  for (const stag::ChartScene& scene : parsed.song.scenes) {
    preview.labels.push_back(scene.label);
  }
  return preview;
}

AppCore::ChartImport AppCore::importChart(const std::string& text, const std::string& fileName) {
  ChartImport result;
  if (!stag::chartFileNameAllowed(fileName)) {
    result.message = "use um arquivo .txt ou .md";
    return result;
  }
  const stag::ChartParseResult parsed = stag::parseChart(text);
  if (!parsed.ok) {
    result.line = parsed.line;
    result.message = parsed.message;
    return result;
  }
  std::lock_guard<std::recursive_mutex> control(controlMutex_);
  if (setlistReadOnly_) {
    result.message = "a setlist está somente leitura";
    return result;
  }
  stag::SetlistEntry song;
  song.presetId = preset_.id.empty() ? "main" : preset_.id;
  song.name = parsed.song.name;
  song.key = parsed.song.key;
  song.capo = parsed.song.capo;
  song.writtenKey = parsed.song.writtenKey;
  for (const stag::ChartScene& scene : parsed.song.scenes) {
    stag::SetlistScene entry;
    entry.label = scene.label;
    entry.chart = scene.chart;
    song.scenes.push_back(std::move(entry));
  }
  song.scene = song.scenes.front().label;

  stag::Setlist candidate = setlistService_.list();
  std::string appendError;
  if (!stag::appendSong(candidate, std::move(song), appendError)) {
    result.message = appendError;
    return result;
  }
  stag::SetlistRepository repository(setlists_);
  std::string saveError;
  if (!repository.save(candidate, saveError)) {
    result.message = saveError;
    return result;
  }
  std::string loadError;
  if (!setlistService_.load(candidate, loadError)) {
    result.message = loadError;
    return result;
  }
  setlistService_.goTo(candidate.entries.size() - 1);
  ++setlistRevision_;
  result.ok = true;
  result.name = parsed.song.name;
  result.scenes = static_cast<int>(parsed.song.scenes.size());
  return result;
}

AppCore::SetlistSnapshot AppCore::setlistSnapshot() const {
  std::lock_guard<std::recursive_mutex> control(controlMutex_);
  SetlistSnapshot snapshot;
  snapshot.index = setlistService_.index();
  snapshot.revision = setlistRevision_;
  snapshot.readOnly = setlistReadOnly_;
  snapshot.message = setlistMessage_;
  snapshot.setlist = setlistService_.list();
  return snapshot;
}

bool AppCore::presetDirty() const {
  std::lock_guard<std::recursive_mutex> control(controlMutex_);
  return stag::presetNeedsSave(savedPreset_, preset_);
}

AppCore::SetlistMoveResult AppCore::moveSetlist(std::size_t target, bool discardChanges) {
  std::lock_guard<std::recursive_mutex> control(controlMutex_);
  SetlistMoveResult result;
  const stag::Setlist& list = setlistService_.list();
  if (target >= list.entries.size()) {
    result.state = SetlistMove::Failed;
    result.message = "música inválida";
    return result;
  }
  if (target == setlistService_.index()) {
    result.state = SetlistMove::Unchanged;
    return result;
  }
  if (!discardChanges && presetDirty()) {
    result.state = SetlistMove::NeedsDecision;
    result.message = "alterações não salvas";
    return result;
  }
  const stag::SetlistEntry& entry = list.entries[target];
  const std::string id = stag::presetIdFor(entry);
  std::string error;
  if (!switchPreset(id, error)) {
    result.state = SetlistMove::Failed;
    result.message = error;
    setlistMessage_ = error;
    return result;
  }
  setlistService_.goTo(target);
  ++setlistRevision_;
  setlistMessage_.clear();
  result.state = SetlistMove::Applied;
  if (!error.empty()) {
    result.message = error;
    setlistMessage_ = error;
  } else if (stag::entryNeedsPresetId(entry)) {
    result.message = "entrada sem preset; usando main";
    setlistMessage_ = result.message;
  }
  return result;
}

AppCore::SetlistMoveResult AppCore::setlistNext(bool discardChanges) {
  std::lock_guard<std::recursive_mutex> control(controlMutex_);
  const std::size_t count = setlistService_.list().entries.size();
  if (count == 0) {
    return SetlistMoveResult{SetlistMove::Unchanged, {}};
  }
  return moveSetlist((setlistService_.index() + 1) % count, discardChanges);
}

AppCore::SetlistMoveResult AppCore::setlistPrev(bool discardChanges) {
  std::lock_guard<std::recursive_mutex> control(controlMutex_);
  const std::size_t count = setlistService_.list().entries.size();
  if (count == 0) {
    return SetlistMoveResult{SetlistMove::Unchanged, {}};
  }
  return moveSetlist((setlistService_.index() + count - 1) % count, discardChanges);
}

AppCore::SetlistMoveResult AppCore::setlistGoTo(std::size_t index, bool discardChanges) {
  std::lock_guard<std::recursive_mutex> control(controlMutex_);
  return moveSetlist(index, discardChanges);
}

void AppCore::createDefaultPreset() {
  preset_ = stag::Preset{};
  preset_.id = "main";
  preset_.name = "StagEasy Live";
  preset_.masterVolume = 0.8f;
  preset_.masterReverb = 0.2f;

  stag::LayerData layer;
  layer.id = "layer-1";
  layer.name = "Piano";
  layer.color = "#f5b544";
  layer.midiChannel = -1;

  std::set<std::filesystem::path> candidates;
  std::error_code ec;
  const auto music = homeDirectory() / "Music/SoundFonts";
  if (std::filesystem::is_directory(music, ec)) {
    for (const auto& entry : std::filesystem::directory_iterator(music, ec)) {
      if (entry.is_regular_file() && lowerExtension(entry.path()) == ".sf2") {
        candidates.insert(entry.path());
      }
    }
  }
  if (!candidates.empty()) {
    layer.samplePath = candidates.begin()->string();
    layer.name = candidates.begin()->stem().string();
  }
  preset_.layers.push_back(layer);
}

void AppCore::refreshStatusStrings() {
  std::lock_guard<std::mutex> lock(statusMutex_);
  timbreName_.clear();
  for (int i = 0; i < layerCount_; ++i) {
    if (!layers_[i].data.samplePath.empty()) {
      timbreName_ = std::filesystem::path(layers_[i].data.samplePath).filename().string();
      break;
    }
  }
  presetName_ = preset_.name;
  presetId_ = preset_.id;
}

void AppCore::applyLayerMix(int index) {
  if (index < 0 || index >= layerCount_) {
    return;
  }
  auto& layer = layers_[index];
  bool anySolo = false;
  for (int i = 0; i < layerCount_; ++i) {
    anySolo = anySolo || layers_[i].data.solo;
  }
  const bool audible =
      layer.data.enabled && !layer.data.mute && (!anySolo || layer.data.solo);
  FluidEngine* engine = layer.synth.get();
  if (!audible && layer.audible) {
    if (engine) {
      engine->controlChange(layer.channel, 120, 0); // all sounds off
    }
    layer.wav.allNotesOff();
  }
  layer.audible = audible;

  const int volume =
      audible ? static_cast<int>(std::lround(layer.data.volume * 127.0f)) : 0;
  if (engine) {
    engine->controlChange(layer.channel, 7, volume);
    engine->controlChange(
        layer.channel, 10,
        static_cast<int>(std::lround((layer.data.pan * 0.5f + 0.5f) * 127.0f)));
    engine->controlChange(layer.channel, 74,
                          static_cast<int>(std::lround(layer.data.cutoff * 127.0f)));
    // With a loaded AU the send is off: the knob is the AU wet mix instead.
    const bool hasReverbAu = layer.reverbAu && layer.reverbAu->loaded();
    engine->controlChange(
        layer.channel, 91,
        hasReverbAu ? 0 : static_cast<int>(std::lround(layer.data.reverb * 127.0f)));
    engine->controlChange(layer.channel, 73,
                          static_cast<int>(std::lround(layer.data.attack * 127.0f)));
    engine->controlChange(layer.channel, 72,
                          static_cast<int>(std::lround(layer.data.release * 127.0f)));
    engine->controlChange(layer.channel, 11, 127);
  }
  layer.wav.setGain(audible ? layer.data.volume : 0.0f);
}

void AppCore::applyAllLayerMix() {
  for (int i = 0; i < layerCount_; ++i) {
    applyLayerMix(i);
  }
}

bool AppCore::reloadAuSlotsLocked(std::string& error) {
  for (auto& host : auSlots_) {
    host->unload();
  }
  auSlots_.clear();
  std::vector<stag::PluginState> kept;
  kept.reserve(preset_.plugins.size());
  std::vector<stag::PluginState> failed;
  for (const stag::PluginState& plugin : preset_.plugins) {
    if (plugin.id.rfind("au:", 0) != 0) {
      kept.push_back(plugin);
      continue;
    }
    if (static_cast<int>(auSlots_.size()) >= kMaxAuSlots) {
      error = "limite de " + std::to_string(kMaxAuSlots) + " AUs";
      failed.push_back(plugin);
      continue;
    }
    auto host = std::make_unique<stag::AuHost>();
    std::string auError;
    if (!host->prepare(audio_.sampleRate(), 1024, auError) ||
        !host->load(plugin.id, plugin.state, auError)) {
      error = auError.empty() ? "AU indisponível: " + plugin.id : auError;
      failed.push_back(plugin); // keep it so a save does not erase the entry
      continue;
    }
    host->setBypassed(!plugin.enabled);
    auSlots_.push_back(std::move(host));
    kept.push_back(plugin);
  }
  // Missing AUs go last: the loaded hosts still pair with the first AU entries.
  for (stag::PluginState& plugin : failed) {
    kept.push_back(std::move(plugin));
  }
  preset_.plugins = std::move(kept);
  return error.empty();
}

bool AppCore::reloadLayerReverbAus(std::string& error) {
  bool ok = true;
  for (int i = 0; i < layerCount_; ++i) {
    auto& layer = layers_[i];
    if (layer.reverbAu) {
      layer.reverbAu->unload();
      layer.reverbAu.reset();
    }
    layer.reverbBypassed = false;
    const stag::PluginState& saved = layer.data.reverbAu;
    if (saved.id.empty()) {
      applyLayerMix(i);
      continue;
    }
    auto host = std::make_unique<stag::AuHost>();
    std::string auError;
    const double rate = audio_.sampleRate() > 0.0 ? audio_.sampleRate() : 48000.0;
    if (!host->prepare(rate, 1024, auError) ||
        !host->load(saved.id, saved.state, auError)) {
      // Keep the entry: a save must not erase an AU that is only missing now.
      if (ok) {
        error = auError.empty() ? "AU indisponível: " + saved.id : auError;
      }
      ok = false;
      applyLayerMix(i);
      continue;
    }
    host->setBypassed(!saved.enabled);
    layer.reverbBypassed = !saved.enabled;
    layer.reverbAu = std::move(host);
    applyLayerMix(i);
  }
  return ok;
}

void AppCore::applyPluginStates() {
  for (const stag::PluginState& plugin : preset_.plugins) {
    const auto param = [&plugin](std::size_t index, float fallback) {
      return index < plugin.params.size() ? plugin.params[index] : fallback;
    };
    if (plugin.id == "eq") {
      master_.setEqEnabled(plugin.enabled);
      master_.setEqLow(param(0, 0.52f));
      master_.setEqMid(param(1, 0.48f));
      master_.setEqHigh(param(2, 0.55f));
    } else if (plugin.id == "comp") {
      master_.setCompressorEnabled(plugin.enabled);
      master_.setCompressorThreshold(param(0, 0.62f));
      master_.setCompressorRatio(param(1, 0.40f));
      master_.setCompressorMakeup(param(2, 0.18f));
    } else if (plugin.id == "limit") {
      master_.setLimiterEnabled(plugin.enabled);
      master_.setLimiterCeiling(param(0, 0.94f));
      master_.setLimiterRelease(param(1, 0.35f));
    }
  }
}

void AppCore::applyLayerCommand(const LayerCommand& command) {
  if (command.layer < 0 || command.layer >= layerCount_) {
    return;
  }
  applyLayerParam(layers_[command.layer].data, command.param, command.value);
  switch (command.param) {
  case LayerParam::Enabled:
  case LayerParam::Mute:
  case LayerParam::Solo:
    applyAllLayerMix();
    break;
  case LayerParam::Volume:
  case LayerParam::Pan:
  case LayerParam::Cutoff:
  case LayerParam::Reverb:
  case LayerParam::Attack:
  case LayerParam::Release:
    applyLayerMix(command.layer);
    break;
  default:
    break;
  }
}

void AppCore::configureSynthChannels() {
  for (int channel : kPadChannels) {
    synth_.setChannelType(channel, true);
  }
}

bool AppCore::acquireSoundfont(const std::string& path, int& id, std::string& error) {
  const auto found = soundfonts_.find(path);
  if (found != soundfonts_.end()) {
    id = found->second;
    ++soundfontRefs_[id];
    return true;
  }
  if (!synth_.loadSoundfont(path, id, error)) {
    return false;
  }
  soundfonts_[path] = id;
  ++soundfontRefs_[id];
  return true;
}

void AppCore::releaseSoundfont(int id) {
  const auto found = soundfontRefs_.find(id);
  if (found == soundfontRefs_.end()) {
    return;
  }
  if (found->second > 1) {
    --found->second;
    return;
  }
  soundfontRefs_.erase(found);
  for (auto entry = soundfonts_.begin(); entry != soundfonts_.end();) {
    if (entry->second == id) {
      entry = soundfonts_.erase(entry);
    } else {
      ++entry;
    }
  }
  std::string error;
  synth_.unloadSoundfont(id, error);
}

std::size_t AppCore::padMemoryBytesLocked() const {
  std::size_t total = 0;
  std::set<std::string> wavPaths;
  std::set<std::string> sf2Paths;
  for (const PadRuntime& pad : drumPads_) {
    if (pad.wavLoaded) {
      wavPaths.insert(pad.path);
    } else if (pad.synthLoaded) {
      sf2Paths.insert(pad.path);
    }
  }
  for (const std::string& path : wavPaths) {
    const auto found = padWavPlayers_.find(path);
    if (found != padWavPlayers_.end() && found->second) {
      total += found->second->memoryBytes();
    }
  }
  for (const std::string& path : sf2Paths) {
    std::error_code ec;
    const auto size = std::filesystem::file_size(path, ec);
    if (!ec) {
      total += static_cast<std::size_t>(size);
    }
  }
  return total;
}

void AppCore::releasePadResources(PadRuntime& pad) {
  if (pad.wavLoaded) {
    const auto found = padWavRefs_.find(pad.path);
    if (found != padWavRefs_.end()) {
      if (found->second > 1) {
        --found->second;
      } else {
        padWavRefs_.erase(found);
        padWavPlayers_.erase(pad.path);
      }
    }
  }
  if (pad.soundfontId >= 0) {
    releaseSoundfont(pad.soundfontId);
  }
  pad.wav.reset();
  pad.wavLoaded = false;
  pad.soundfontId = -1;
  pad.synthLoaded = false;
}

FluidEngine* AppCore::ensureLayerSynth(int index, std::string& error) {
  if (index < 0 || index >= stag::kMaxLayers) {
    error = "invalid layer";
    return nullptr;
  }
  auto& layer = layers_[index];
  if (!layer.synth) {
    auto engine = std::make_unique<FluidEngine>();
    const double rate = audio_.sampleRate() > 0.0 ? audio_.sampleRate() : 48000.0;
    if (!engine->prepare(rate, error)) {
      return nullptr;
    }
    layer.synth = std::move(engine);
  }
  if (layer.layerL.size() < static_cast<std::size_t>(kMaxBlockSize)) {
    layer.layerL.resize(kMaxBlockSize);
    layer.layerR.resize(kMaxBlockSize);
    layer.wetL.resize(kMaxBlockSize);
    layer.wetR.resize(kMaxBlockSize);
  }
  return layer.synth.get();
}

bool AppCore::loadLayerTimbre(int index, const std::string& path, std::string& error) {
  if (index < 0 || index >= layerCount_) {
    error = "invalid layer";
    return false;
  }
  const std::filesystem::path file(path);
  const std::string ext = lowerExtension(file);
  auto& layer = layers_[index];
  FluidEngine* engine = ensureLayerSynth(index, error);
  if (engine == nullptr) {
    return false;
  }

  if (ext == ".sf2") {
    int id = -1;
    if (!engine->loadSoundfont(path, id, error)) {
      return false;
    }
    std::string presetName;
    if (!engine->selectProgram(layer.channel, id, layer.bank, layer.program, &presetName,
                               error)) {
      std::string ignored;
      engine->unloadSoundfont(id, ignored);
      return false;
    }
    if (layer.soundfontId >= 0 && layer.soundfontId != id) {
      std::string ignored;
      engine->unloadSoundfont(layer.soundfontId, ignored);
    }
    layer.soundfontId = id;
    // The drum pad keeps its own timbre: a layer timbre never selects a kit.
    layer.synthLoaded = true;
    layer.wavLoaded = false;
    layer.data.name = presetName.empty() ? file.stem().string() : presetName;
  } else if (ext == ".wav") {
    if (!layer.wav.load(path, error)) {
      return false;
    }
    layer.wav.prepare(audio_.sampleRate());
    if (layer.soundfontId >= 0) {
      std::string ignored;
      engine->unloadSoundfont(layer.soundfontId, ignored);
      layer.soundfontId = -1;
    }
    layer.wavLoaded = true;
    layer.synthLoaded = false;
    layer.data.name = layer.wav.name();
  } else {
    error = "formato não suportado: " + ext;
    return false;
  }

  layer.data.samplePath = path;
  applyLayerMix(index);
  return true;
}

bool AppCore::loadTimbre(int layerIndex, const std::string& path, std::string& error) {
  std::lock_guard<std::recursive_mutex> control(controlMutex_);
  const double oldRate = audio_.sampleRate();
  const int oldBuffer = bufferSize_;
  ready_.store(false);
  audio_.close();

  bool ok = loadLayerTimbre(layerIndex, path, error);
  if (ok) {
    preset_.layers.resize(static_cast<std::size_t>(layerCount_));
    for (int i = 0; i < layerCount_; ++i) {
      preset_.layers[i] = layers_[i].data;
    }
    layersRevision_.fetch_add(1);
    refreshStatusStrings();
    std::string saveError;
    savePreset(saveError);
  }

  std::string reopenError;
  if (!audio_.open([this](float* l, float* r, int n) { render(l, r, n); }, oldBuffer,
                   reopenError)) {
    error = reopenError;
    return false;
  }
  if (std::abs(audio_.sampleRate() - oldRate) > 0.5) {
    synth_.prepare(audio_.sampleRate(), reopenError);
    reloadTimbresAfterPrepare();
  }
  ready_.store(true);
  return ok;
}

// Audio is stopped by the caller. Loads a timbre for the drumpad or for the
// continuous pads on their own channels, independent of the layer timbres.
bool AppCore::loadContinuousTimbreLocked(const std::string& path, std::string& error) {
  const std::filesystem::path file(path);
  const std::string ext = lowerExtension(file);
  const int channel = kContinuousChannel;

  synth_.controlChange(channel, 120, 0); // all sounds off before switching
  continuousWav_.allNotesOff();
  activeContinuousNote_ = -1;

  std::string name;
  if (ext == ".sf2") {
    // Continuous pads must outlast one-shot samples, so they load a copy of
    // the soundfont whose samples loop.
    const std::filesystem::path loopDir = support_.empty()
        ? std::filesystem::temp_directory_path() / "StagEasy-loops"
        : support_ / "loops";
    std::string loadPath = path;
    const std::string looped = stag::makeLoopedSoundfont(path, loopDir);
    if (!looped.empty()) {
      loadPath = looped;
    }
    int id = -1;
    const auto found = soundfonts_.find(loadPath);
    const bool cached = found != soundfonts_.end();
    if (cached) {
      id = found->second;
    }
    const int oldId = continuousSoundfontId_;
    bool acquired = false;
    if (!cached || id != oldId) {
      if (!acquireSoundfont(loadPath, id, error)) {
        return false;
      }
      acquired = true;
    }
    if (!synth_.selectProgram(channel, id, 0, 0, &name, error)) {
      if (acquired) {
        releaseSoundfont(id);
      }
      return false;
    }
    if (acquired) {
      if (oldId >= 0) {
        releaseSoundfont(oldId);
      }
      continuousSoundfontId_ = id;
    }
    continuousWavLoaded_ = false;
    continuousTimbreLoaded_ = true;
  } else if (ext == ".wav") {
    if (!continuousWav_.load(path, error)) {
      return false;
    }
    continuousWav_.prepare(audio_.sampleRate());
    continuousWav_.setLoop(true);
    if (continuousSoundfontId_ >= 0) {
      releaseSoundfont(continuousSoundfontId_);
      continuousSoundfontId_ = -1;
    }
    continuousWavLoaded_ = true;
    continuousTimbreLoaded_ = true;
    name = continuousWav_.name();
  } else {
    error = "formato não suportado: " + ext;
    return false;
  }

  {
    std::lock_guard<std::mutex> lock(statusMutex_);
    continuousTimbreName_ = name;
  }
  applyPadVolume(false);
  return true;
}

void AppCore::loadPresetPadTimbres(std::string& error) {
  for (const stag::PadTimbre& entry : preset_.drumPads) {
    const int index = stag::drumPadIndex(entry.note);
    if (index < 0) {
      continue;
    }
    std::string loadError;
    // A pad over the size cap stays empty and silent; the other pads load.
    if (!installPadTimbreLocked(index, entry.path, nullptr, false, true, loadError)) {
      error = loadError; // reported, but the app still runs
    }
  }
}

bool AppCore::installPadTimbreLocked(int index, const std::string& path,
                                     std::shared_ptr<WavPlayer> decoded, bool persist,
                                     bool enforceLimits, std::string& error) {  if (index < 0 || index >= stag::kDrumPadCount) {
    error = "pad inválido";
    return false;
  }
  if (persist && presetReadOnly_) {
    error = "preset somente leitura";
    return false;
  }
  const std::filesystem::path file(path);
  const std::string ext = lowerExtension(file);
  std::error_code ec;
  if (!std::filesystem::exists(file, ec) || !std::filesystem::is_regular_file(file, ec)) {
    error = "arquivo não encontrado: " + path;
    return false;
  }
  if (ext != ".wav" && ext != ".sf2") {
    error = "formato não suportado: " + ext;
    return false;
  }

  PadRuntime old = drumPads_[static_cast<std::size_t>(index)];
  const int channel = kPadChannels[static_cast<std::size_t>(index)];
  synth_.controlChange(channel, 120, 0); // all sounds off before switching
  if (old.wav) {
    // Release only this pad's note: the player is shared by path, so
    // allNotesOff would cut a neighbour pad playing the same WAV.
    old.wav->noteOff(old.note);
  }

  PadRuntime fresh;
  fresh.note = stag::kDrumPadNotes[static_cast<std::size_t>(index)];
  fresh.channel = channel;
  fresh.path = path;
  if (ext == ".wav") {
    const auto cached = padWavPlayers_.find(path);
    if (cached != padWavPlayers_.end()) {
      fresh.wav = cached->second;
    } else if (decoded) {
      fresh.wav = decoded;
    } else {
      fresh.wav = std::make_shared<WavPlayer>();
      if (!fresh.wav->load(path, error, enforceLimits ? maxPadBytes_ : 0)) {
        return false;
      }
      fresh.wav->prepare(audio_.sampleRate());
    }
    if (enforceLimits && fresh.wav->memoryBytes() > maxPadBytes_) {
      error = "timbre grande demais: " + megabytes(fresh.wav->memoryBytes()) +
              " (limite " + megabytes(maxPadBytes_) + " por pad)";
      return false;
    }
    if (padWavPlayers_.find(path) == padWavPlayers_.end()) {
      padWavPlayers_[path] = fresh.wav;
    }
    ++padWavRefs_[path];
    fresh.wavLoaded = true;
    fresh.name = fresh.wav->name();
  } else {
    const auto size = std::filesystem::file_size(file, ec);
    if (enforceLimits && !ec && size > maxPadBytes_) {
      error = "timbre grande demais: " + megabytes(static_cast<std::size_t>(size)) +
              " (limite " + megabytes(maxPadBytes_) + " por pad)";
      return false;
    }
    if (!acquireSoundfont(path, fresh.soundfontId, error)) {
      return false;
    }
    if (!synth_.selectDrumKit(channel, fresh.soundfontId)) {
      releaseSoundfont(fresh.soundfontId);
      error = "kit de bateria não encontrado em " + file.filename().string();
      return false;
    }
    fresh.synthLoaded = true;
    fresh.name = file.stem().string();
  }

  drumPads_[static_cast<std::size_t>(index)] = fresh;
  const auto rollback = [&]() {
    PadRuntime installed = drumPads_[static_cast<std::size_t>(index)];
    releasePadResources(installed);
    drumPads_[static_cast<std::size_t>(index)] = old;
  };

  if (enforceLimits) {
    const std::size_t total = padMemoryBytesLocked();
    if (total > maxPadsBytes_) {
      rollback();
      error = "memória dos pads cheia: " + megabytes(total) + " de " +
              megabytes(maxPadsBytes_);
      return false;
    }
  }

  if (persist) {
    const stag::Preset previous = preset_;
    auto& pads = preset_.drumPads;
    pads.erase(std::remove_if(pads.begin(), pads.end(),
                              [&fresh](const stag::PadTimbre& pad) {
                                return pad.note == fresh.note;
                              }),
               pads.end());
    pads.push_back(stag::PadTimbre{fresh.note, path, {}});
    preset_.drumPadsSpecified = true;
    if (!savePreset(error)) {
      preset_ = previous;
      rollback();
      return false;
    }
  }

  releasePadResources(old);
  return true;
}

bool AppCore::loadDrumPadTimbre(int note, const std::string& path, std::string& error) {
  const int index = stag::drumPadIndex(note);
  if (index < 0) {
    error = "pad inválido";
    return false;
  }
  if (presetReadOnly_) {
    error = "preset somente leitura";
    return false;
  }
  const std::string ext = lowerExtension(path);
  if (ext != ".wav" && ext != ".sf2") {
    error = "formato não suportado: " + ext;
    return false;
  }

  // Decode the WAV before taking the control lock, so the UI and the audio
  // thread keep running during the slow part. The size cap is checked from the
  // header, before the samples are allocated.
  std::shared_ptr<WavPlayer> decoded;
  if (ext == ".wav") {
    decoded = std::make_shared<WavPlayer>();
    if (!decoded->load(path, error, maxPadBytes_)) {
      return false;
    }
    decoded->prepare(audio_.sampleRate());
  }

  std::lock_guard<std::recursive_mutex> control(controlMutex_);
  const double oldRate = audio_.sampleRate();
  const int oldBuffer = bufferSize_;
  ready_.store(false);
  audio_.close();

  const bool ok = installPadTimbreLocked(index, path, decoded, true, true, error);

  std::string reopenError;
  if (!reopenAudioLocked(oldBuffer, oldRate, reopenError)) {
    error = reopenError;
    return false;
  }
  return ok;
}

bool AppCore::removeDrumPadTimbre(int note, std::string& error) {
  const int index = stag::drumPadIndex(note);
  if (index < 0) {
    error = "pad inválido";
    return false;
  }
  std::lock_guard<std::recursive_mutex> control(controlMutex_);
  if (presetReadOnly_) {
    error = "preset somente leitura";
    return false;
  }
  const double oldRate = audio_.sampleRate();
  const int oldBuffer = bufferSize_;
  ready_.store(false);
  audio_.close();

  const bool ok = removeDrumPadTimbreLocked(note, error);

  std::string reopenError;
  if (!reopenAudioLocked(oldBuffer, oldRate, reopenError)) {
    error = reopenError;
    return false;
  }
  return ok;
}

bool AppCore::removeDrumPadTimbreLocked(int note, std::string& error) {
  const int index = stag::drumPadIndex(note);
  if (index < 0) {
    error = "pad inválido";
    return false;
  }
  const stag::Preset previous = preset_;
  auto& pads = preset_.drumPads;
  pads.erase(std::remove_if(pads.begin(), pads.end(),
                            [note](const stag::PadTimbre& pad) { return pad.note == note; }),
             pads.end());
  preset_.drumPadsSpecified = true;
  if (!savePreset(error)) {
    preset_ = previous;
    return false;
  }

  PadRuntime& pad = drumPads_[static_cast<std::size_t>(index)];
  synth_.controlChange(pad.channel, 120, 0);
  if (pad.wav) {
    // Only this pad's note; the WAV player may be shared with another pad.
    pad.wav->noteOff(pad.note);
  }
  releasePadResources(pad);
  PadRuntime fresh;
  fresh.note = note;
  fresh.channel = kPadChannels[static_cast<std::size_t>(index)];
  pad = fresh;
  applyPadVolume(true);
  return true;
}

bool AppCore::loadContinuousTimbre(const std::string& path, std::string& error) {
  std::lock_guard<std::recursive_mutex> control(controlMutex_);
  const double oldRate = audio_.sampleRate();
  const int oldBuffer = bufferSize_;
  ready_.store(false);
  audio_.close();

  const bool ok = loadContinuousTimbreLocked(path, error);

  std::string reopenError;
  if (!reopenAudioLocked(oldBuffer, oldRate, reopenError)) {
    error = reopenError;
    return false;
  }
  if (ok) {
    settings_.continuousTimbrePath = path;
    saveSettings();
  }
  return ok;
}

void AppCore::releaseAllRuntimeLocked() {
  synth_.allNotesOff();
  for (int i = 0; i < layerCount_; ++i) {
    layers_[i].wav.allNotesOff();
    if (layers_[i].synth) {
      layers_[i].synth->allNotesOff();
      if (layers_[i].soundfontId >= 0) {
        std::string ignored;
        layers_[i].synth->unloadSoundfont(layers_[i].soundfontId, ignored);
      }
    }
    layers_[i].soundfontId = -1;
    if (layers_[i].reverbAu) {
      layers_[i].reverbAu->unload();
    }
  }
  for (const auto& entry : padWavPlayers_) {
    if (entry.second) {
      entry.second->allNotesOff();
    }
  }
  continuousWav_.allNotesOff();
  if (continuousSoundfontId_ >= 0) {
    releaseSoundfont(continuousSoundfontId_);
    continuousSoundfontId_ = -1;
  }

  // Drop queued notes so nothing resumes after the switch.
  stag::MidiEvent event;
  while (midiQueue_.pop(event)) {
  }
  UiCommand command;
  while (uiQueue_.pop(command)) {
  }
  LayerCommand layerCommand;
  while (layerQueue_.pop(layerCommand)) {
  }
  for (auto& held : layerHeld_) {
    held.fill(false);
  }
  for (auto& sounding : layerSounding_) {
    sounding.fill(false);
  }
  sustainDown_ = false;
  activeContinuousNote_ = -1;
  pendingMasterVolume_.store(-1.0f);
  pendingLowCut_.store(-1.0f);
  appliedDrumVolume_ = -1.0f;
  appliedContinuousVolume_ = -1.0f;

  for (PadRuntime& pad : drumPads_) {
    releasePadResources(pad);
  }
  drumPads_ = {};
  padWavPlayers_.clear();
  padWavRefs_.clear();

  for (int i = 0; i < layerCount_; ++i) {
    layers_[i] = LayerRuntime{};
  }
  layerCount_ = 0;
  for (auto& host : auSlots_) {
    host->unload();
  }
  auSlots_.clear();
  soundfonts_.clear();
  soundfontRefs_.clear();
  continuousWav_ = WavPlayer{};
  continuousWavLoaded_ = false;
  continuousTimbreLoaded_ = false;
}

bool AppCore::applyPresetLocked(const stag::Preset& preset, bool readOnly,
                                std::string& error) {
  releaseAllRuntimeLocked();
  preset_ = preset;
  if (preset_.id.empty()) {
    preset_.id = stag::kDefaultPresetId;
  }
  presetReadOnly_ = readOnly;

  layerCount_ =
      static_cast<int>(std::min<std::size_t>(preset_.layers.size(), stag::kMaxLayers));
  preset_.layers.resize(static_cast<std::size_t>(layerCount_));
  for (int i = 0; i < layerCount_; ++i) {
    auto& layer = layers_[i];
    layer.data = preset_.layers[i];
    layer.channel = i;
    if (!layer.data.samplePath.empty()) {
      std::string loadError;
      if (!loadLayerTimbre(i, layer.data.samplePath, loadError) && error.empty()) {
        error = loadError; // a missing timbre is reported, the preset still applies
      }
    } else {
      applyLayerMix(i);
    }
  }

  std::string padError;
  loadPresetPadTimbres(padError);
  if (!padError.empty() && error.empty()) {
    error = padError;
  }

  // The continuous pad is a settings timbre, not part of the preset: keep it.
  if (!settings_.continuousTimbrePath.empty()) {
    std::string continuousError;
    if (!loadContinuousTimbreLocked(settings_.continuousTimbrePath, continuousError) &&
        error.empty()) {
      error = continuousError;
    }
  }

  master_.setVolume(preset_.masterVolume);
  masterVolume_.store(preset_.masterVolume, std::memory_order_relaxed);
  master_.setReverbSend(preset_.masterReverb);
  applyPluginStates();
  std::string auError;
  reloadAuSlotsLocked(auError);
  if (!auError.empty() && error.empty()) {
    error = auError;
  }
  std::string layerAuError;
  reloadLayerReverbAus(layerAuError);
  if (!layerAuError.empty() && error.empty()) {
    error = layerAuError;
  }

  layersRevision_.fetch_add(1);
  ++auRevision_;
  refreshStatusStrings();
  applyPadVolume(true);
  applyPadVolume(false);
  savedPreset_ = preset_;
  return true;
}

bool AppCore::switchPreset(const std::string& id, std::string& error) {
  std::lock_guard<std::recursive_mutex> control(controlMutex_);
  stag::PresetRepository repository(presets_);
  const stag::PresetLoadResult loaded = repository.load(id);
  if (loaded.status != stag::LoadStatus::Ok &&
      loaded.status != stag::LoadStatus::ReadOnly) {
    error = loaded.message.empty() ? "preset não encontrado: " + id : loaded.message;
    return false;
  }

  const bool running = started_;
  const double oldRate = audio_.sampleRate();
  const int oldBuffer = bufferSize_;
  const stag::Preset previousPreset = preset_;
  const bool previousReadOnly = presetReadOnly_;
  const stag::Preset previousSaved = savedPreset_;

  if (recording()) {
    uiRecordStop(); // the audio thread finishes the take
    const auto deadline = std::chrono::steady_clock::now() + std::chrono::milliseconds(500);
    while (recording() && std::chrono::steady_clock::now() < deadline) {
      std::this_thread::sleep_for(std::chrono::milliseconds(2));
    }
    if (recording()) {
      error = "não consegui parar a gravação";
      return false;
    }
  }
  fadeTarget_.store(0.0f, std::memory_order_relaxed);
  if (running) {
    std::this_thread::sleep_for(std::chrono::milliseconds(20));
    ready_.store(false, std::memory_order_release);
    audio_.close();
  }

  std::string applyError;
  stag::Preset applied = loaded.preset;
  applied.id = id; // the file we loaded decides where the next save goes
  applyPresetLocked(applied, loaded.status == stag::LoadStatus::ReadOnly, applyError);

  if (running && !reopenAudioLocked(oldBuffer, oldRate, error)) {
    // The setlist index did not move, so put the previous preset back.
    std::string restoreError;
    applyPresetLocked(previousPreset, previousReadOnly, restoreError);
    savedPreset_ = previousSaved;
    std::string reopenError;
    reopenAudioLocked(oldBuffer, oldRate, reopenError);
    fadeTarget_.store(1.0f, std::memory_order_relaxed);
    return false;
  }
  if (!running) {
    fadeGain_ = 1.0f;
  }
  fadeTarget_.store(1.0f, std::memory_order_relaxed);
  if (!applyError.empty() && error.empty()) {
    error = applyError; // a missing timbre or AU is a warning, not a failed switch
  }
  return true;
}

void AppCore::reloadTimbresAfterPrepare() {
  // prepare() recreates the synth: old ids are dead. Drop them without
  // unloading, keep the WAV players, then restore every timbre.
  soundfonts_.clear();
  soundfontRefs_.clear();
  for (int i = 0; i < layerCount_; ++i) {
    if (layers_[i].synth) {
      std::string engineError;
      layers_[i].synth->prepare(audio_.sampleRate(), engineError);
    }
    layers_[i].soundfontId = -1;
    layers_[i].synthLoaded = false;
  }
  for (PadRuntime& pad : drumPads_) {
    pad.soundfontId = -1;
    pad.synthLoaded = false;
    if (pad.wav) {
      pad.wav->prepare(audio_.sampleRate());
    }
  }
  continuousSoundfontId_ = -1;
  configureSynthChannels();

  std::string ignored;
  for (int i = 0; i < layerCount_; ++i) {
    if (!layers_[i].data.samplePath.empty()) {
      loadLayerTimbre(i, layers_[i].data.samplePath, ignored);
    }
  }
  std::string auError;
  reloadLayerReverbAus(auError);
  for (const stag::PadTimbre& entry : preset_.drumPads) {
    const int index = stag::drumPadIndex(entry.note);
    if (index >= 0) {
      installPadTimbreLocked(index, entry.path, nullptr, false, true, ignored);
    }
  }
  if (!settings_.continuousTimbrePath.empty()) {
    loadContinuousTimbreLocked(settings_.continuousTimbrePath, ignored);
  }
  applyPadVolume(true);
  applyPadVolume(false);
}


bool AppCore::addLayer(std::string& error) {
  std::lock_guard<std::recursive_mutex> control(controlMutex_);
  if (layerCount_ >= stag::kMaxLayers) {
    error = "limite de 8 camadas";
    return false;
  }
  const double oldRate = audio_.sampleRate();
  const int oldBuffer = bufferSize_;
  ready_.store(false);
  audio_.close();

  const int index = layerCount_;
  stag::LayerData data;
  data.id = "layer-" + std::to_string(index + 1);
  data.name = "Camada " + std::to_string(index + 1);
  static const char* kColors[] = {"#f5b544", "#a78bfa", "#22d3ee", "#4ade80",
                                 "#f472b6", "#fb923c", "#60a5fa", "#facc15"};
  data.color = kColors[index % 8];
  data.midiChannel = -1;
  layers_[index].data = data;
  layers_[index].channel = index;
  layers_[index].synthLoaded = false;
  layers_[index].wavLoaded = false;
  layers_[index].audible = true;
  ++layerCount_;
  if (preset_.layers.size() <= static_cast<std::size_t>(index)) {
    preset_.layers.resize(static_cast<std::size_t>(index) + 1);
  }
  preset_.layers[static_cast<std::size_t>(index)] = data;
  layersRevision_.fetch_add(1);

  std::string reopenError;
  if (!audio_.open([this](float* l, float* r, int n) { render(l, r, n); }, oldBuffer,
                   reopenError)) {
    error = reopenError;
    return false;
  }
  if (std::abs(audio_.sampleRate() - oldRate) > 0.5) {
    synth_.prepare(audio_.sampleRate(), reopenError);
    reloadTimbresAfterPrepare();
  }
  ready_.store(true);
  refreshStatusStrings();
  return true;
}

bool AppCore::removeLayer(int index, std::string& error) {
  std::lock_guard<std::recursive_mutex> control(controlMutex_);
  if (index < 0 || index >= layerCount_) {
    error = "invalid layer";
    return false;
  }
  if (layerCount_ <= 1) {
    error = "pelo menos uma camada";
    return false;
  }
  const double oldRate = audio_.sampleRate();
  const int oldBuffer = bufferSize_;
  ready_.store(false);
  audio_.close();

  if (layers_[index].synth) {
    layers_[index].synth->controlChange(layers_[index].channel, 120, 0); // all sounds off
    if (layers_[index].soundfontId >= 0) {
      std::string ignored;
      layers_[index].synth->unloadSoundfont(layers_[index].soundfontId, ignored);
      layers_[index].soundfontId = -1;
    }
  }
  layers_[index].wav.allNotesOff();
  if (layers_[index].reverbAu) {
    layers_[index].reverbAu->unload();
  }
  for (int i = index; i < layerCount_ - 1; ++i) {
    layers_[i] = std::move(layers_[i + 1]);
  }
  layers_[layerCount_ - 1] = LayerRuntime{};
  --layerCount_;
  preset_.layers.erase(preset_.layers.begin() + index);
  preset_.layers.resize(static_cast<std::size_t>(layerCount_));

  for (int i = 0; i < layerCount_; ++i) {
    layers_[i].channel = i;
    applyLayerMix(i);
  }
  // The synth programs live on the old channels, so reload every remaining
  // timbre after the shift.
  for (int i = 0; i < layerCount_; ++i) {
    if (!layers_[i].data.samplePath.empty()) {
      std::string reloadError;
      loadLayerTimbre(i, layers_[i].data.samplePath, reloadError);
    }
  }
  layersRevision_.fetch_add(1);
  refreshStatusStrings();
  std::string saveError;
  savePreset(saveError);

  std::string reopenError;
  if (!audio_.open([this](float* l, float* r, int n) { render(l, r, n); }, oldBuffer,
                   reopenError)) {
    error = reopenError;
    return false;
  }
  if (std::abs(audio_.sampleRate() - oldRate) > 0.5) {
    synth_.prepare(audio_.sampleRate(), reopenError);
    reloadTimbresAfterPrepare();
  }
  ready_.store(true);
  return true;
}

bool AppCore::savePreset(std::string& error) {
  std::lock_guard<std::recursive_mutex> control(controlMutex_);
  if (preset_.id.empty()) {
    preset_.id = "main";
  }
  if (!stag::PresetRepository::validId(preset_.id)) {
    error = "id de preset inválido";
    return false;
  }
  const std::vector<std::size_t> auIndices = auPluginIndices();
  for (std::size_t i = 0; i < auSlots_.size() && i < auIndices.size(); ++i) {
    stag::PluginState& plugin = preset_.plugins[auIndices[i]];
    plugin.name = auSlots_[i]->name();
    plugin.state = auSlots_[i]->stateBase64();
    plugin.enabled = !auSlots_[i]->bypassed();
  }
  if (preset_.layers.size() != static_cast<std::size_t>(layerCount_)) {
    preset_.layers.resize(static_cast<std::size_t>(layerCount_));
  }
  for (int i = 0; i < layerCount_; ++i) {
    stag::PluginState& plugin = preset_.layers[static_cast<std::size_t>(i)].reverbAu;
    if (plugin.id.empty() || !layers_[i].reverbAu || !layers_[i].reverbAu->loaded()) {
      continue; // a missing AU keeps its saved state
    }
    plugin.name = layers_[i].reverbAu->name();
    plugin.state = layers_[i].reverbAu->stateBase64();
    plugin.enabled = !layers_[i].reverbAu->bypassed();
  }
  stag::PresetRepository repository(presets_);
  if (!repository.save(preset_, error)) {
    return false;
  }
  savedPreset_ = preset_;
  return true;
}

std::string AppCore::newPresetId(const std::string& name) const {
  std::string base;
  for (const unsigned char c : name) {
    if (std::isalnum(c) != 0) {
      base.push_back(static_cast<char>(std::tolower(c)));
    } else if (!base.empty() && base.back() != '-') {
      base.push_back('-');
    }
  }
  while (!base.empty() && base.back() == '-') {
    base.pop_back();
  }
  if (base.empty()) {
    base = "song";
  }
  stag::PresetRepository repository(presets_);
  const std::vector<std::string> ids = repository.listIds();
  std::string candidate = base;
  for (int suffix = 2;; ++suffix) {
    std::error_code ec;
    const bool listed = std::find(ids.begin(), ids.end(), candidate) != ids.end();
    if (!listed && !std::filesystem::exists(repository.pathFor(candidate), ec)) {
      return candidate;
    }
    candidate = base + "-" + std::to_string(suffix);
  }
}

bool AppCore::saveActivePreset(std::string& error) {
  std::lock_guard<std::recursive_mutex> control(controlMutex_);
  const stag::SetlistEntry* entry = setlistService_.current();
  if (entry == nullptr || !stag::entryNeedsPresetId(*entry)) {
    return savePreset(error);
  }
  if (presetReadOnly_) {
    error = "preset somente leitura";
    return false;
  }
  const std::size_t index = setlistService_.index();
  const std::string id = newPresetId(entry->name);
  preset_.id = id;
  if (!savePreset(error)) {
    return false; // creates the preset once
  }
  stag::Setlist updated = setlistService_.list();
  updated.entries[index].presetId = id;
  stag::SetlistRepository repository(setlists_);
  if (!repository.save(updated, error)) {
    return false; // the preset exists; the entry keeps its empty id
  }
  std::string loadError;
  if (!setlistService_.load(updated, loadError)) {
    error = loadError;
    return false;
  }
  setlistService_.goTo(index);
  ++setlistRevision_;
  setlistMessage_.clear();
  return true;
}

bool AppCore::saveSettings() {
  std::lock_guard<std::recursive_mutex> control(controlMutex_);
  settings_.bufferSize = bufferSize_;
  settings_.samplesPath = samples_.string();
  settings_.presetsPath = presets_.string();
  settings_.drumVolume = drumVolume_.load();
  settings_.continuousVolume = continuousVolume_.load();
  stag::SettingsStore store(support_ / "settings.json");
  std::string error;
  return store.save(settings_, error);
}

std::vector<std::size_t> AppCore::auPluginIndices() const {
  std::vector<std::size_t> indices;
  for (std::size_t i = 0; i < preset_.plugins.size(); ++i) {
    if (preset_.plugins[i].id.rfind("au:", 0) == 0) {
      indices.push_back(i);
    }
  }
  return indices;
}

bool AppCore::reopenAudioLocked(int bufferSize, double oldRate, std::string& error) {
  std::string reopenError;
  if (!audio_.open([this](float* l, float* r, int n) { render(l, r, n); }, bufferSize,
                   reopenError)) {
    error = reopenError;
    return false;
  }
  if (std::abs(audio_.sampleRate() - oldRate) > 0.5) {
    synth_.prepare(audio_.sampleRate(), reopenError);
    reloadTimbresAfterPrepare();
  }
  ready_.store(true);
  return true;
}

bool AppCore::addAu(const std::string& id, std::string& error) {
  std::lock_guard<std::recursive_mutex> control(controlMutex_);
  if (static_cast<int>(auSlots_.size()) >= kMaxAuSlots) {
    error = "limite de " + std::to_string(kMaxAuSlots) + " AUs";
    return false;
  }
  const double oldRate = audio_.sampleRate();
  const int oldBuffer = bufferSize_;
  const double sampleRate = audio_.sampleRate();
  ready_.store(false);
  audio_.close();

  auto host = std::make_unique<stag::AuHost>();
  const bool ok = host->prepare(sampleRate, 1024, error) && host->load(id, "", error);
  if (ok) {
    host->setBypassed(false);
    auSlots_.push_back(std::move(host));
    stag::PluginState entry;
    entry.id = id;
    entry.name = auSlots_.back()->name();
    entry.enabled = true;
    preset_.plugins.push_back(std::move(entry));
    ++auRevision_;
    std::string saveError;
    savePreset(saveError); // audio is stopped, so the AU state snapshot is safe
  }
  if (!reopenAudioLocked(oldBuffer, oldRate, error)) {
    return false;
  }
  return ok;
}

bool AppCore::removeAu(int index, std::string& error) {
  std::lock_guard<std::recursive_mutex> control(controlMutex_);
  if (index < 0 || index >= static_cast<int>(auSlots_.size())) {
    error = "AU inválido";
    return false;
  }
  const double oldRate = audio_.sampleRate();
  const int oldBuffer = bufferSize_;
  ready_.store(false);
  audio_.close();

  auSlots_[static_cast<std::size_t>(index)]->unload();
  auSlots_.erase(auSlots_.begin() + index);
  const std::vector<std::size_t> indices = auPluginIndices();
  if (index < static_cast<int>(indices.size())) {
    preset_.plugins.erase(preset_.plugins.begin() +
                          static_cast<std::ptrdiff_t>(indices[static_cast<std::size_t>(index)]));
  }
  ++auRevision_;
  std::string saveError;
  savePreset(saveError); // audio is stopped, so the AU state snapshot is safe

  return reopenAudioLocked(oldBuffer, oldRate, error);
}

bool AppCore::moveAu(int index, int delta, std::string& error) {
  std::lock_guard<std::recursive_mutex> control(controlMutex_);
  const int target = index + delta;
  if (index < 0 || index >= static_cast<int>(auSlots_.size()) || target < 0 ||
      target >= static_cast<int>(auSlots_.size())) {
    error = "posição inválida";
    return false;
  }
  const double oldRate = audio_.sampleRate();
  const int oldBuffer = bufferSize_;
  ready_.store(false);
  audio_.close();

  std::swap(auSlots_[static_cast<std::size_t>(index)],
            auSlots_[static_cast<std::size_t>(target)]);
  const std::vector<std::size_t> indices = auPluginIndices();
  if (index < static_cast<int>(indices.size()) && target < static_cast<int>(indices.size())) {
    std::swap(preset_.plugins[indices[static_cast<std::size_t>(index)]],
              preset_.plugins[indices[static_cast<std::size_t>(target)]]);
  }
  ++auRevision_;
  std::string saveError;
  savePreset(saveError);

  return reopenAudioLocked(oldBuffer, oldRate, error);
}

void AppCore::setAuBypassed(int index, bool bypassed) {
  std::lock_guard<std::recursive_mutex> control(controlMutex_);
  if (index < 0 || index >= static_cast<int>(auSlots_.size())) {
    return;
  }
  auSlots_[static_cast<std::size_t>(index)]->setBypassed(bypassed);
  const std::vector<std::size_t> indices = auPluginIndices();
  if (index < static_cast<int>(indices.size())) {
    preset_.plugins[indices[static_cast<std::size_t>(index)]].enabled = !bypassed;
  }
  ++auRevision_;
}

void AppCore::openPluginEditor(int index) {
  std::lock_guard<std::recursive_mutex> control(controlMutex_);
  if (index >= 0 && index < static_cast<int>(auSlots_.size())) {
    auSlots_[static_cast<std::size_t>(index)]->openEditor();
  }
}

bool AppCore::addLayerReverbAu(int layerIndex, const std::string& id, std::string& error) {
  std::lock_guard<std::recursive_mutex> control(controlMutex_);
  if (layerIndex < 0 || layerIndex >= layerCount_) {
    error = "camada inválida";
    return false;
  }
  if (presetReadOnly_) {
    error = "preset somente leitura";
    return false;
  }
  if (preset_.layers.size() <= static_cast<std::size_t>(layerIndex)) {
    error = "camada sem preset";
    return false;
  }
  const double oldRate = audio_.sampleRate();
  const int oldBuffer = bufferSize_;
  const double sampleRate = audio_.sampleRate() > 0.0 ? audio_.sampleRate() : 48000.0;
  ready_.store(false);
  audio_.close();

  auto host = std::make_unique<stag::AuHost>();
  std::string auError;
  const bool ok = host->prepare(sampleRate, 1024, auError) && host->load(id, "", auError);
  if (ok) {
    if (layers_[layerIndex].reverbAu) {
      layers_[layerIndex].reverbAu->unload();
    }
    layers_[layerIndex].reverbAu = std::move(host);
    layers_[layerIndex].reverbBypassed = false;
    stag::PluginState entry;
    entry.id = id;
    entry.name = layers_[layerIndex].reverbAu->name();
    entry.enabled = true;
    preset_.layers[static_cast<std::size_t>(layerIndex)].reverbAu = entry;
    layers_[layerIndex].data.reverbAu = entry;
    applyLayerMix(layerIndex);
    std::string saveError;
    savePreset(saveError); // audio is stopped, so the AU state snapshot is safe
    layersRevision_.fetch_add(1);
  } else {
    error = auError.empty() ? "falha ao carregar o AU" : auError;
  }
  if (!reopenAudioLocked(oldBuffer, oldRate, error)) {
    return false;
  }
  return ok;
}

bool AppCore::removeLayerReverbAu(int layerIndex, std::string& error) {
  std::lock_guard<std::recursive_mutex> control(controlMutex_);
  if (layerIndex < 0 || layerIndex >= layerCount_) {
    error = "camada inválida";
    return false;
  }
  if (presetReadOnly_) {
    error = "preset somente leitura";
    return false;
  }
  const double oldRate = audio_.sampleRate();
  const int oldBuffer = bufferSize_;
  ready_.store(false);
  audio_.close();

  if (layers_[layerIndex].reverbAu) {
    layers_[layerIndex].reverbAu->unload();
    layers_[layerIndex].reverbAu.reset();
  }
  layers_[layerIndex].reverbBypassed = false;
  if (layerIndex < static_cast<int>(preset_.layers.size())) {
    preset_.layers[static_cast<std::size_t>(layerIndex)].reverbAu = stag::PluginState{};
  }
  layers_[layerIndex].data.reverbAu = stag::PluginState{};
  applyLayerMix(layerIndex);
  std::string saveError;
  savePreset(saveError);
  layersRevision_.fetch_add(1);
  return reopenAudioLocked(oldBuffer, oldRate, error);
}

void AppCore::setLayerReverbBypassed(int layerIndex, bool bypassed) {
  std::lock_guard<std::recursive_mutex> control(controlMutex_);
  if (layerIndex < 0 || layerIndex >= layerCount_ || !layers_[layerIndex].reverbAu) {
    return;
  }
  layers_[layerIndex].reverbAu->setBypassed(bypassed);
  layers_[layerIndex].reverbBypassed = bypassed;
  if (layerIndex < static_cast<int>(preset_.layers.size())) {
    preset_.layers[static_cast<std::size_t>(layerIndex)].reverbAu.enabled = !bypassed;
  }
  layers_[layerIndex].data.reverbAu.enabled = !bypassed;
  applyLayerMix(layerIndex);
  layersRevision_.fetch_add(1);
}

void AppCore::openLayerReverbEditor(int layerIndex) {
  std::lock_guard<std::recursive_mutex> control(controlMutex_);
  if (layerIndex >= 0 && layerIndex < layerCount_ && layers_[layerIndex].reverbAu) {
    layers_[layerIndex].reverbAu->openEditor();
  }
}

void AppCore::recordEvent(const stag::MidiEvent& event) {
  if (!recording_.load(std::memory_order_relaxed)) {
    return;
  }
  if (recordedCount_ >= kMaxRecordedEvents) {
    recordOverflow_ = true;
    finishRecording();
    return;
  }
  recorded_[recordedCount_++] = event;
  liveRecorded_.store(recordedCount_, std::memory_order_relaxed);
}

void AppCore::finishRecording() {
  recording_.store(false, std::memory_order_release);
  liveRecorded_.store(recordedCount_, std::memory_order_relaxed);
  recordReadyCount_.store(recordedCount_, std::memory_order_release);
  recordDone_.store(true, std::memory_order_release);
}

bool AppCore::takeFinishedRecording(std::string& path, std::string& error) {
  if (!recordDone_.exchange(false, std::memory_order_acq_rel)) {
    return false;
  }
  const std::uint32_t count = recordReadyCount_.load(std::memory_order_acquire);
  const std::vector<stag::MidiEvent> events(recorded_.begin(), recorded_.begin() + count);

  std::error_code ec;
  const std::filesystem::path dir = support_ / "recordings";
  std::filesystem::create_directories(dir, ec);
  const std::time_t now = std::time(nullptr);
  std::tm local{};
  localtime_r(&now, &local);
  char stamp[32] = {};
  std::strftime(stamp, sizeof(stamp), "%Y%m%d-%H%M%S", &local);
  const std::filesystem::path file = dir / (std::string("rec-") + stamp + ".mid");
  if (!stag::writeMidiFile(file, events, preset_.bpm, error)) {
    return true;
  }
  {
    std::lock_guard<std::mutex> lock(recordMutex_);
    lastRecording_ = file.string();
  }
  path = file.string();
  return true;
}

void AppCore::midiIn(const stag::MidiEvent& event) { midiQueue_.push(event); }

void AppCore::uiNoteOn(int note, int velocity, bool drum, bool continuous) {
  UiCommand command;
  command.type = UiCommand::Type::NoteOn;
  command.note = note;
  command.velocity = velocity;
  command.drum = drum;
  command.continuous = continuous;
  command.timestampNanos = nowNanos();
  uiQueue_.push(command);
}

void AppCore::uiNoteOff(int note, bool drum, bool continuous) {
  UiCommand command;
  command.type = UiCommand::Type::NoteOff;
  command.note = note;
  command.drum = drum;
  command.continuous = continuous;
  command.timestampNanos = nowNanos();
  uiQueue_.push(command);
}

void AppCore::uiLayerParam(int layer, LayerParam param, float value) {
  std::lock_guard<std::recursive_mutex> control(controlMutex_);
  if (layer < 0 || layer >= layerCount_) {
    return;
  }
  if (layer < static_cast<int>(preset_.layers.size())) {
    applyLayerParam(preset_.layers[layer], param, value);
  }
  LayerCommand command;
  command.layer = layer;
  command.param = param;
  command.value = value;
  layerQueue_.push(command);
}

void AppCore::uiPluginStates(const std::vector<stag::PluginState>& plugins) {
  std::lock_guard<std::recursive_mutex> control(controlMutex_);
  preset_.plugins = plugins;
  applyPluginStates();
}

void AppCore::uiRecordStart() {
  UiCommand command;
  command.type = UiCommand::Type::RecordStart;
  uiQueue_.push(command);
}

void AppCore::uiRecordStop() {
  UiCommand command;
  command.type = UiCommand::Type::RecordStop;
  uiQueue_.push(command);
}

void AppCore::uiMasterVolume(float normalized) {
  const float value = std::clamp(normalized, 0.0f, 1.0f);
  masterVolume_.store(value, std::memory_order_relaxed);
  pendingMasterVolume_.store(value);
}

void AppCore::uiPadVolume(bool drum, float normalized) {
  (drum ? drumVolume_ : continuousVolume_).store(std::clamp(normalized, 0.0f, 1.0f));
}

void AppCore::uiLowCut(float normalized) {
  pendingLowCut_.store(std::clamp(normalized, 0.0f, 1.0f));
}

void AppCore::uiPanic() {
  UiCommand command;
  command.type = UiCommand::Type::Panic;
  uiQueue_.push(command);
}

void AppCore::render(float* outL, float* outR, int numSamples) {
  if (!ready_.load(std::memory_order_acquire)) {
    std::fill(outL, outL + numSamples, 0.0f);
    std::fill(outR, outR + numSamples, 0.0f);
    return;
  }
  drainQueues();

  const float master = pendingMasterVolume_.exchange(-1.0f);
  if (master >= 0.0f) {
    master_.setVolume(master);
  }
  const float drumVolume = drumVolume_.load(std::memory_order_relaxed);
  if (std::abs(drumVolume - appliedDrumVolume_) > 1e-6f) {
    appliedDrumVolume_ = drumVolume;
    applyPadVolume(true);
  }
  const float continuousVolume = continuousVolume_.load(std::memory_order_relaxed);
  if (std::abs(continuousVolume - appliedContinuousVolume_) > 1e-6f) {
    appliedContinuousVolume_ = continuousVolume;
    applyPadVolume(false);
  }

  std::fill(outL, outL + numSamples, 0.0f);
  std::fill(outR, outR + numSamples, 0.0f);
  synth_.render(outL, outR, numSamples);
  for (int i = 0; i < layerCount_; ++i) {
    auto& layer = layers_[i];
    if (numSamples > kMaxBlockSize ||
        layer.layerL.size() < static_cast<std::size_t>(numSamples)) {
      // The AU path needs the pre-allocated block; the dry path does not.
      if (layer.wavLoaded) {
        layer.wav.render(outL, outR, numSamples);
      }
      continue;
    }
    float* layerL = layer.layerL.data();
    float* layerR = layer.layerR.data();
    std::fill_n(layerL, numSamples, 0.0f);
    std::fill_n(layerR, numSamples, 0.0f);
    if (layer.synth && layer.synthLoaded) {
      layer.synth->render(layerL, layerR, numSamples);
    }
    if (layer.wavLoaded) {
      layer.wav.render(layerL, layerR, numSamples);
    }

    if (layer.reverbAu && layer.reverbAu->loaded()) {
      float* wetL = layer.wetL.data();
      float* wetR = layer.wetR.data();
      std::copy_n(layerL, numSamples, wetL);
      std::copy_n(layerR, numSamples, wetR);
      // The host's bypass flag is atomic: read it, not the UI mirror.
      const bool bypassed = layer.reverbAu->bypassed();
      if (!bypassed) {
        layer.reverbAu->process(wetL, wetR, numSamples);
      }
      // Bypass is the dry path at any mix; otherwise linear dry/wet.
      const stag::WetDryGain gain =
          bypassed ? stag::WetDryGain{1.0f, 0.0f} : stag::wetDryGain(layer.data.reverb);
      for (int s = 0; s < numSamples; ++s) {
        layerL[s] = layerL[s] * gain.dry + wetL[s] * gain.wet;
        layerR[s] = layerR[s] * gain.dry + wetR[s] * gain.wet;
      }
    }

    for (int s = 0; s < numSamples; ++s) {
      outL[s] += layerL[s];
      outR[s] += layerR[s];
    }
    bool sounding = false;
    for (bool note : layerSounding_[static_cast<std::size_t>(i)]) {
      sounding = sounding || note;
    }
    const float target = sounding && layer.audible ? 1.0f : 0.0f;
    float& env = layerEnv_[static_cast<std::size_t>(i)];
    env = target > env ? target : env * 0.9f;
    const float level =
        std::max(peakOf(layerL, numSamples), peakOf(layerR, numSamples)) * env;
    auto& held = layerPeak_[static_cast<std::size_t>(i)];
    held.store(std::max(level, held.load(std::memory_order_relaxed) * 0.98f),
               std::memory_order_relaxed);
  }
  for (const auto& entry : padWavPlayers_) {
    if (entry.second) {
      entry.second->render(outL, outR, numSamples);
    }
  }
  if (continuousWavLoaded_) {
    continuousWav_.render(outL, outR, numSamples);
  }
  for (const auto& host : auSlots_) {
    host->process(outL, outR, numSamples);
  }
  master_.render(outL, outR, numSamples);

  const float cut = pendingLowCut_.exchange(-1.0f);
  if (cut >= 0.0f) {
    lowCut_ = cut;
  }
  if (lowCut_ > 0.0f) {
    // One-pole high-pass: removes the low end from the master bus.
    const float cutoff = 20.0f + lowCut_ * lowCut_ * 800.0f;
    const float rc = 1.0f / (2.0f * 3.14159265f * cutoff);
    const float dt = 1.0f / static_cast<float>(audio_.sampleRate());
    const float alpha = rc / (rc + dt);
    float* channels[2] = {outL, outR};
    for (int c = 0; c < 2; ++c) {
      for (int i = 0; i < numSamples; ++i) {
        const float x = channels[c][i];
        const float y = alpha * (lowCutY1_[c] + x - lowCutX1_[c]);
        lowCutX1_[c] = x;
        lowCutY1_[c] = y;
        channels[c][i] = y;
      }
    }
  }
  const float target = fadeTarget_.load(std::memory_order_relaxed);
  const double rate = audio_.sampleRate() > 0.0 ? audio_.sampleRate() : 48000.0;
  const float step = 1.0f / static_cast<float>(0.005 * rate);
  if (fadeGain_ != target || target < 1.0f) {
    for (int i = 0; i < numSamples; ++i) {
      if (fadeGain_ < target) {
        fadeGain_ = std::min(target, fadeGain_ + step);
      } else if (fadeGain_ > target) {
        fadeGain_ = std::max(target, fadeGain_ - step);
      }
      outL[i] *= fadeGain_;
      outR[i] *= fadeGain_;
    }
  }
  const float blockPeak = std::max(peakOf(outL, numSamples), peakOf(outR, numSamples));
  peak_.store(std::max(blockPeak, peak_.load() * 0.98f));
}

void AppCore::drainQueues() {
  LayerCommand layerCommand;
  while (layerQueue_.pop(layerCommand)) {
    applyLayerCommand(layerCommand);
  }
  stag::MidiEvent event;
  while (midiQueue_.pop(event)) {
    processMidiEvent(event);
  }
  UiCommand command;
  while (uiQueue_.pop(command)) {
    processUiCommand(command);
  }
}

void AppCore::processMidiEvent(const stag::MidiEvent& event) {
  recordEvent(event);
  const int channel = stag::midiChannel(event);
  if (stag::isNoteOn(event)) {
    routeNoteOn(channel, event.data1, event.data2);
  } else if (stag::isNoteOff(event)) {
    routeNoteOff(channel, event.data1);
  } else if (stag::isControlChange(event)) {
    routeControlChange(channel, event.data1, event.data2);
  } else if ((event.status & 0xF0u) == 0xE0u) {
    for (int i = 0; i < layerCount_; ++i) {
      if (layers_[i].synth) {
        layers_[i].synth->pitchBend(layers_[i].channel, (event.data2 << 7) | event.data1);
      }
    }
  }
}

void AppCore::routeNoteOn(int channel, int note, int velocity) {
  bool anySolo = false;
  for (int i = 0; i < layerCount_; ++i) {
    if (layers_[i].data.solo) {
      anySolo = true;
    }
  }
  for (int i = 0; i < layerCount_; ++i) {
    auto& layer = layers_[i];
    const auto& data = layer.data;
    if (!data.enabled || data.mute || (anySolo && !data.solo)) {
      continue;
    }
    if (data.midiChannel >= 0 && data.midiChannel != channel) {
      continue;
    }
    if (note < data.noteLow || note > data.noteHigh || velocity < data.velLow ||
        velocity > data.velHigh) {
      continue;
    }
    const int transposed = note + data.transpose;
    if (transposed < 0 || transposed > 127) {
      continue;
    }
    const int shaped = std::clamp(
        static_cast<int>(std::lround(velocity * data.velocity)), 1, 127);
    if (layer.synthLoaded && layer.synth) {
      layer.synth->noteOn(layer.channel, transposed, shaped);
    }
    if (layer.wavLoaded) {
      layer.wav.noteOn(transposed, shaped / 127.0f);
    }
    layerHeld_[static_cast<std::size_t>(i)][static_cast<std::size_t>(transposed)] = true;
    layerSounding_[static_cast<std::size_t>(i)][static_cast<std::size_t>(transposed)] = true;
  }
}

void AppCore::routeNoteOff(int channel, int note) {
  for (int i = 0; i < layerCount_; ++i) {
    auto& layer = layers_[i];
    const auto& data = layer.data;
    if (data.midiChannel >= 0 && data.midiChannel != channel) {
      continue;
    }
    const int transposed = note + data.transpose;
    if (layer.synthLoaded && layer.synth) {
      layer.synth->noteOff(layer.channel, transposed);
    }
    if (layer.wavLoaded) {
      layer.wav.noteOff(transposed);
    }
    if (transposed >= 0 && transposed < 128) {
      const auto noteIndex = static_cast<std::size_t>(transposed);
      layerHeld_[static_cast<std::size_t>(i)][noteIndex] = false;
      if (!sustainDown_) {
        layerSounding_[static_cast<std::size_t>(i)][noteIndex] = false;
      }
    }
  }
}

void AppCore::routePadNoteOn(bool drum, int note, int velocity) {
  if (drum) {
    const int index = stag::drumPadIndex(note);
    if (index < 0) {
      return;
    }
    const PadRuntime& pad = drumPads_[static_cast<std::size_t>(index)];
    if (pad.wavLoaded && pad.wav) {
      pad.wav->noteOn(note, velocity / 127.0f);
    } else if (pad.synthLoaded) {
      synth_.noteOn(pad.channel, note, velocity);
    }
    // No timbre: the pad is silent. It never falls back to a global kit.
    return;
  }
  if (!continuousWavLoaded_ && !continuousTimbreLoaded_) {
    const float volume = continuousVolume_.load(std::memory_order_relaxed);
    const int shaped = std::clamp(static_cast<int>(std::lround(velocity * volume)), 1, 127);
    routeNoteOn(0, note, shaped);
    return;
  }
  // Continuous pads are monophonic: release the held note before the new one.
  if (activeContinuousNote_ >= 0 && activeContinuousNote_ != note) {
    if (continuousWavLoaded_) {
      continuousWav_.noteOff(activeContinuousNote_);
    } else {
      synth_.noteOff(kContinuousChannel, activeContinuousNote_);
    }
  }
  if (continuousWavLoaded_) {
    continuousWav_.noteOn(note, velocity / 127.0f);
  } else {
    synth_.noteOn(kContinuousChannel, note, velocity);
  }
  activeContinuousNote_ = note;
}

void AppCore::routePadNoteOff(bool drum, int note) {
  if (drum) {
    const int index = stag::drumPadIndex(note);
    if (index < 0) {
      return;
    }
    const PadRuntime& pad = drumPads_[static_cast<std::size_t>(index)];
    if (pad.wavLoaded && pad.wav) {
      pad.wav->noteOff(note);
    } else if (pad.synthLoaded) {
      synth_.noteOff(pad.channel, note);
    }
    return;
  }
  if (continuousWavLoaded_) {
    continuousWav_.noteOff(note);
  } else if (continuousTimbreLoaded_) {
    synth_.noteOff(kContinuousChannel, note);
  } else {
    routeNoteOff(0, note);
  }
  if (activeContinuousNote_ == note) {
    activeContinuousNote_ = -1;
  }
}

void AppCore::applyPadVolume(bool drum) {
  const float volume =
      std::clamp((drum ? drumVolume_ : continuousVolume_).load(std::memory_order_relaxed),
                 0.0f, 1.0f);
  const int cc = static_cast<int>(std::lround(volume * 127.0f));
  if (drum) {
    if (synth_.ready()) {
      for (int channel : kPadChannels) {
        synth_.controlChange(channel, 7, cc);
      }
    }
    for (const auto& entry : padWavPlayers_) {
      if (entry.second) {
        entry.second->setGain(volume);
      }
    }
    return;
  }
  if (synth_.ready()) {
    synth_.controlChange(kContinuousChannel, 7, cc);
  }
  continuousWav_.setGain(volume);
}

void AppCore::routeControlChange(int channel, int controller, int value) {
  if (controller == stag::kCcSustain) {
    sustainDown_ = value >= 64;
    if (!sustainDown_) {
      for (int i = 0; i < layerCount_; ++i) {
        for (std::size_t note = 0; note < 128; ++note) {
          layerSounding_[static_cast<std::size_t>(i)][note] =
              layerHeld_[static_cast<std::size_t>(i)][note];
        }
      }
    }
    for (int i = 0; i < layerCount_; ++i) {
      if (layers_[i].synth) {
        layers_[i].synth->controlChange(layers_[i].channel, controller, value);
      }
    }
    for (int padChannel : kPadChannels) {
      synth_.controlChange(padChannel, controller, value);
    }
    return;
  }
  for (int i = 0; i < layerCount_; ++i) {
    auto& layer = layers_[i];
    if (layer.data.midiChannel >= 0 && layer.data.midiChannel != channel) {
      continue;
    }
    bool mapped = false;
    for (const auto& entry : layer.data.ccMap) {
      if (entry.cc != controller) {
        continue;
      }
      mapped = true;
      switch (entry.target) {
      case stag::ParamId::Volume:
        if (layer.synth) layer.synth->controlChange(layer.channel, 7, value);
        break;
      case stag::ParamId::Pan:
        if (layer.synth) layer.synth->controlChange(layer.channel, 10, value);
        break;
      case stag::ParamId::Cutoff:
        if (layer.synth) layer.synth->controlChange(layer.channel, 74, value);
        break;
      case stag::ParamId::Reverb:
        if (layer.synth) layer.synth->controlChange(layer.channel, 91, value);
        break;
      case stag::ParamId::Expression:
        if (layer.synth) layer.synth->controlChange(layer.channel, 11, value);
        break;
      case stag::ParamId::MasterVolume:
        pendingMasterVolume_.store(value / 127.0f);
        break;
      case stag::ParamId::MasterReverb:
        master_.setReverbSend(value / 127.0f);
        break;
      default:
        break;
      }
    }
    if (!mapped && layer.synth) {
      layer.synth->controlChange(layer.channel, controller, value);
    }
  }
}

void AppCore::processUiCommand(const UiCommand& command) {
  switch (command.type) {
  case UiCommand::Type::NoteOn:
  case UiCommand::Type::NoteOff: {
    const int recordChannel =
        command.drum ? kRecordDrumChannel
        : command.continuous
            ? ((continuousWavLoaded_ || continuousTimbreLoaded_) ? kContinuousChannel : 0)
            : 0;
    stag::MidiEvent recorded;
    recorded.timestampNanos = command.timestampNanos;
    recorded.status = static_cast<std::uint8_t>(
        recordChannel | (command.type == UiCommand::Type::NoteOn ? 0x90 : 0x80));
    recorded.data1 = static_cast<std::uint8_t>(command.note);
    recorded.data2 = static_cast<std::uint8_t>(command.velocity);
    recordEvent(recorded);
    if (command.type == UiCommand::Type::NoteOn) {
      if (command.drum || command.continuous) {
        routePadNoteOn(command.drum, command.note, command.velocity);
      } else {
        routeNoteOn(0, command.note, command.velocity);
        if (layerCount_ == 0) {
          synth_.noteOn(0, command.note, command.velocity);
        }
      }
    } else if (command.drum || command.continuous) {
      routePadNoteOff(command.drum, command.note);
    } else {
      routeNoteOff(0, command.note);
    }
    break;
  }
  case UiCommand::Type::Master:
    break;
  case UiCommand::Type::Panic:
    panic();
    break;
  case UiCommand::Type::RecordStart:
    recordedCount_ = 0;
    recordOverflow_ = false;
    liveRecorded_.store(0, std::memory_order_relaxed);
    recording_.store(true, std::memory_order_release);
    break;
  case UiCommand::Type::RecordStop:
    if (recording_.load(std::memory_order_relaxed)) {
      finishRecording();
    }
    break;
  }
}

void AppCore::panic() {
  synth_.allNotesOff();
  activeContinuousNote_ = -1;
  sustainDown_ = false;
  for (int i = 0; i < layerCount_; ++i) {
    if (layers_[i].synth) {
      layers_[i].synth->allNotesOff();
    }
    layers_[i].wav.allNotesOff();
    layerHeld_[static_cast<std::size_t>(i)].fill(false);
    layerSounding_[static_cast<std::size_t>(i)].fill(false);
    layerEnv_[static_cast<std::size_t>(i)] = 0.0f;
  }
  for (const auto& entry : padWavPlayers_) {
    if (entry.second) {
      entry.second->allNotesOff();
    }
  }
  continuousWav_.allNotesOff();
}

AppCore::Status AppCore::status() const {
  Status status;
  status.latencyMs = audio_.measuredOutputLatencyMs();
  status.bufferSize = audio_.bufferSize();
  status.sampleRate = audio_.sampleRate();
  status.midiSources = midi_.sourceCount();
  status.midiNames = midi_.sourceNames();
  status.engine = "FluidSynth + WAV";
  status.xruns = audio_.xrunCount();
  status.peak = peak_.load();
  status.recording = recording_.load(std::memory_order_relaxed);
  status.recorded = liveRecorded_.load(std::memory_order_relaxed);
  status.drumVolume = drumVolume_.load(std::memory_order_relaxed);
  status.continuousVolume = continuousVolume_.load(std::memory_order_relaxed);
  status.masterVolume = masterVolume_.load(std::memory_order_relaxed);
  status.layersRevision = layersRevision_.load(std::memory_order_relaxed);
  {
    std::lock_guard<std::mutex> lock(recordMutex_);
    status.lastRecording = lastRecording_;
  }
  // A timbre load runs on a background thread and holds this lock; skip the
  // layer snapshot for that tick instead of blocking the UI thread.
  std::unique_lock<std::recursive_mutex> control(controlMutex_, std::try_to_lock);
  if (control.owns_lock()) {
    status.dirty = stag::presetNeedsSave(savedPreset_, preset_);
    status.plugins = preset_.plugins;
    for (int i = 0; i < layerCount_ && i < static_cast<int>(preset_.layers.size()); ++i) {
      const stag::LayerData& layer = preset_.layers[static_cast<std::size_t>(i)];
      LayerStatus entry;
      entry.id = layer.id.empty() ? "layer-" + std::to_string(i + 1) : layer.id;
      entry.name = layer.name.empty() ? "Camada " + std::to_string(i + 1) : layer.name;
      const std::string ext = lowerExtension(layer.samplePath);
      entry.engine = ext == ".wav" ? "WAV" : "SF2";
      entry.source = layer.samplePath.empty() ? "sem timbre"
                    : std::filesystem::path(layer.samplePath).filename().string();
      entry.color = layer.color;
      entry.enabled = layer.enabled;
      entry.mute = layer.mute;
      entry.solo = layer.solo;
      entry.volume = layer.volume;
      entry.pan = layer.pan;
      entry.cutoff = layer.cutoff;
      entry.reverb = layer.reverb;
      entry.attack = layer.attack;
      entry.velocity = layer.velocity;
      entry.release = layer.release;
      entry.noteLow = layer.noteLow;
      entry.noteHigh = layer.noteHigh;
      entry.velLow = layer.velLow;
      entry.velHigh = layer.velHigh;
      entry.transpose = layer.transpose;
      entry.midiChannel = layer.midiChannel;
      entry.reverbAuId = layer.reverbAu.id;
      entry.reverbAuName = layer.reverbAu.name;
      entry.reverbAuBypassed = layers_[i].reverbBypassed;
      status.layers.push_back(entry);
    }
    for (int i = 0; i < stag::kDrumPadCount; ++i) {
      const PadRuntime& pad = drumPads_[static_cast<std::size_t>(i)];
      PadStatus entry;
      entry.note = pad.note >= 0 ? pad.note : stag::kDrumPadNotes[static_cast<std::size_t>(i)];
      entry.name = pad.name;
      entry.path = pad.path;
      entry.loaded = pad.wavLoaded || pad.synthLoaded;
      status.drumPads.push_back(std::move(entry));
    }
    for (const auto& host : auSlots_) {
      AuStatus entry;
      entry.id = host->pluginId();
      entry.name = host->name();
      entry.bypassed = host->bypassed();
      status.auSlots.push_back(std::move(entry));
    }
    status.auRevision = auRevision_;
  }
  {
    std::lock_guard<std::mutex> lock(statusMutex_);
    status.timbre = timbreName_;
    status.preset = presetName_;
    status.presetId = presetId_;
    status.continuousTimbre = continuousTimbreName_;
    status.lowCut = pendingLowCut_.load() >= 0.0f ? pendingLowCut_.load() : lowCut_;
  }
  return status;
}

AppCore::Levels AppCore::levels() const {
  Levels levels;
  levels.peak = peak_.load(std::memory_order_relaxed);
  for (std::size_t i = 0; i < levels.layers.size(); ++i) {
    levels.layers[i] = layerPeak_[i].load(std::memory_order_relaxed);
  }
  return levels;
}

std::string AppCore::timbreName() const {
  std::lock_guard<std::mutex> lock(statusMutex_);
  return timbreName_;
}

std::string AppCore::presetName() const {
  std::lock_guard<std::mutex> lock(statusMutex_);
  return presetName_;
}

int AppCore::runSelfTest() {
  int failures = 0;
  const auto temp = std::filesystem::temp_directory_path() / "stageasy-selftest";
  std::error_code ec;
  std::filesystem::remove_all(temp, ec);
  std::filesystem::create_directories(temp, ec);
  constexpr int kFrames = 48000;
  constexpr int kBlock = 512;

  // Renders the whole core and returns the output RMS.
  auto renderEnergy = [](AppCore& target, int blocks = 8) {
    constexpr int kSize = 256;
    std::array<float, kSize> left{};
    std::array<float, kSize> right{};
    double sum = 0.0;
    int count = 0;
    for (int b = 0; b < blocks; ++b) {
      left.fill(0.0f);
      right.fill(0.0f);
      target.render(left.data(), right.data(), kSize);
      for (float value : left) {
        sum += static_cast<double>(value) * value;
        ++count;
      }
      for (float value : right) {
        sum += static_cast<double>(value) * value;
        ++count;
      }
    }
    return count > 0 ? std::sqrt(sum / count) : 0.0;
  };

  // 1. SF2 through FluidSynth.
  std::filesystem::path soundfont;
  const auto music = homeDirectory() / "Music/SoundFonts";
  if (std::filesystem::is_directory(music, ec)) {
    for (const auto& entry : std::filesystem::directory_iterator(music, ec)) {
      if (entry.is_regular_file() && lowerExtension(entry.path()) == ".sf2") {
        soundfont = entry.path();
        break;
      }
    }
  }
  if (soundfont.empty()) {
    std::printf("SKIP sf2: no soundfont in ~/Music/SoundFonts\n");
  } else {
    FluidEngine synth;
    std::string error;
    int id = -1;
    std::string name;
    if (!synth.prepare(48000.0, error) || !synth.loadSoundfont(soundfont.string(), id, error) ||
        !synth.selectProgram(0, id, 0, 0, &name, error)) {
      std::printf("FAIL sf2: %s\n", error.c_str());
      ++failures;
    } else {
      std::vector<float> left(kBlock), right(kBlock);
      synth.noteOn(0, 60, 100);
      double energy = 0.0;
      for (int offset = 0; offset < kFrames; offset += kBlock) {
        std::fill(left.begin(), left.end(), 0.0f);
        std::fill(right.begin(), right.end(), 0.0f);
        synth.render(left.data(), right.data(), kBlock);
        for (int i = 0; i < kBlock; ++i) {
          energy += static_cast<double>(left[i]) * left[i];
        }
      }
      synth.noteOff(0, 60);
      const double rms = std::sqrt(energy / kFrames);
      if (rms > 1e-4) {
        std::printf("PASS sf2: %s, rms %.5f\n", name.c_str(), rms);
      } else {
        std::printf("FAIL sf2: silent render (rms %.6f)\n", rms);
        ++failures;
      }
    }
  }

  // 2. WAV sample player.
  {
    const auto wavPath = temp / "tone.wav";
    writeSineWav(wavPath);
    WavPlayer player;
    std::string error;
    if (!player.load(wavPath.string(), error)) {
      std::printf("FAIL wav load: %s\n", error.c_str());
      ++failures;
    } else {
      player.prepare(48000.0);
      player.noteOn(60, 1.0f);
      std::vector<float> left(kBlock), right(kBlock);
      double energy = 0.0;
      for (int offset = 0; offset < 8192; offset += kBlock) {
        std::fill(left.begin(), left.end(), 0.0f);
        std::fill(right.begin(), right.end(), 0.0f);
        player.render(left.data(), right.data(), kBlock);
        for (int i = 0; i < kBlock; ++i) {
          energy += static_cast<double>(left[i]) * left[i];
        }
      }
      const double rms = std::sqrt(energy / 8192);
      if (rms > 1e-4) {
        std::printf("PASS wav: rms %.5f\n", rms);
      } else {
        std::printf("FAIL wav: silent render\n");
        ++failures;
      }
    }
  }

  // 3. Preset persistence through the shared core.
  {
    stag::PresetRepository repository(temp / "presets");
    stag::Preset preset;
    preset.id = "selftest";
    preset.name = "Self Test";
    preset.masterVolume = 0.5f;
    stag::LayerData layer;
    layer.id = "layer-1";
    layer.name = "Pad";
    layer.samplePath = "/tmp/pad.sf2";
    layer.transpose = -3;
    preset.layers.push_back(layer);
    std::string error;
    if (!repository.save(preset, error)) {
      std::printf("FAIL preset save: %s\n", error.c_str());
      ++failures;
    } else {
      const auto loaded = repository.load("selftest");
      if (loaded.status == stag::LoadStatus::Ok && loaded.preset.name == "Self Test" &&
          loaded.preset.layers.size() == 1 && loaded.preset.layers[0].transpose == -3) {
        std::printf("PASS preset round-trip\n");
      } else {
        std::printf("FAIL preset round-trip: %s\n", loaded.message.c_str());
        ++failures;
      }
    }
  }

  // 4. Layer parameter mapping.
  {
    stag::LayerData layer;
    applyLayerParam(layer, LayerParam::Volume, 0.25f);
    applyLayerParam(layer, LayerParam::Mute, 1.0f);
    applyLayerParam(layer, LayerParam::NoteLow, 200.0f);
    applyLayerParam(layer, LayerParam::MidiChannel, -2.0f);
    applyLayerParam(layer, LayerParam::Transpose, 99.0f);
    LayerParam parsed = LayerParam::Volume;
    const bool parses = parseLayerParam("cutoff", parsed) && parsed == LayerParam::Cutoff &&
                        !parseLayerParam("nope", parsed);
    if (parses && std::abs(layer.volume - 0.25f) < 1e-6f && layer.mute && layer.noteLow == 127 &&
        layer.midiChannel == -1 && layer.transpose == 48) {
      std::printf("PASS layer params\n");
    } else {
      std::printf("FAIL layer params\n");
      ++failures;
    }
  }

  // 5. Recording end to end: UI commands -> audio thread -> MIDI file.
  {
    const char* oldHome = std::getenv("HOME");
    const std::string savedHome = oldHome != nullptr ? oldHome : "";
    const std::filesystem::path recordHome = temp / "record-home";
    std::filesystem::create_directories(recordHome, ec);
    setenv("HOME", recordHome.string().c_str(), 1);
    {
      AppCore core;
      std::string error;
      if (!core.start(256, error)) {
        std::printf("SKIP record: %s\n", error.c_str());
      } else {
        core.uiLayerParam(0, LayerParam::Volume, 0.5f);
        core.uiLayerParam(0, LayerParam::Mute, 1.0f);
        core.uiLayerParam(0, LayerParam::Mute, 0.0f);
        core.uiRecordStart();
        std::this_thread::sleep_for(std::chrono::milliseconds(40));
        core.uiNoteOn(60, 100, false);
        std::this_thread::sleep_for(std::chrono::milliseconds(80));
        core.uiNoteOff(60, false);
        std::this_thread::sleep_for(std::chrono::milliseconds(40));
        core.uiRecordStop();

        std::string path;
        std::string recordError;
        bool handled = false;
        for (int i = 0; i < 100 && !handled; ++i) {
          handled = core.takeFinishedRecording(path, recordError);
          if (!handled) {
            std::this_thread::sleep_for(std::chrono::milliseconds(20));
          }
        }
        // AU slots: add two, reorder, bypass, remove.
        {
          std::string auError;
          bool auOk = false;
          std::string auId;
          for (const stag::AuHost::Info& effect : stag::AuHost::listEffects()) {
            if (effect.manufacturer != "Apple") {
              continue;
            }
            if (core.addAu(effect.id, auError)) {
              auOk = true;
              auId = effect.id;
              break;
            }
          }
          if (!auOk) {
            std::printf("SKIP au slots: no Apple AU loaded\n");
          } else {
            auOk = core.addAu(auId, auError) && core.moveAu(0, 1, auError);
            core.setAuBypassed(0, true);
            auOk = auOk && core.status().auSlots.size() == 2 &&
                   core.status().auSlots[0].bypassed;
            auOk = auOk && core.removeAu(0, auError) && core.removeAu(0, auError) &&
                   core.status().auSlots.empty();
            if (auOk) {
              std::printf("PASS au slots\n");
            } else {
              std::printf("FAIL au slots: %s\n", auError.c_str());
              ++failures;
            }
          }
        }
        // Layer reverb AU: one slot on layer 0, layer 1 without AU, master and
        // the other layer untouched. A missing AU is reported and kept.
        {
          std::string layerAuId;
          for (const stag::AuHost::Info& effect : stag::AuHost::listEffects()) {
            if (effect.manufacturer == "Apple") {
              layerAuId = effect.id;
              break;
            }
          }
          if (layerAuId.empty()) {
            std::printf("SKIP layer au: no Apple AU loaded\n");
          } else {
            std::string layerError;
            const bool twoLayers =
                core.status().layers.size() >= 2 || core.addLayer(layerError);
            const std::size_t masterBefore = core.status().auSlots.size();
            const std::size_t pluginsBefore = core.preset_.plugins.size();
            bool ok = twoLayers && core.addLayerReverbAu(0, layerAuId, layerError);
            const AppCore::Status afterAdd = core.status();
            ok = ok && afterAdd.layers.size() >= 2 &&
                 afterAdd.layers[0].reverbAuId == layerAuId &&
                 afterAdd.layers[1].reverbAuId.empty() &&
                 afterAdd.auSlots.size() == masterBefore &&
                 core.preset_.plugins.size() == pluginsBefore &&
                 core.preset_.layers[0].reverbAu.id == layerAuId;
            // Same AU on layer 1: a separate instance and bypass state.
            ok = ok && core.addLayerReverbAu(1, layerAuId, layerError) &&
                 core.status().layers[1].reverbAuId == layerAuId;
            core.setLayerReverbBypassed(1, true);
            ok = ok && core.status().layers[1].reverbAuBypassed &&
                 !core.status().layers[0].reverbAuBypassed;
            core.setLayerReverbBypassed(0, true);
            ok = ok && core.status().layers[0].reverbAuBypassed;
            core.setLayerReverbBypassed(0, false);
            core.setLayerReverbBypassed(1, false);
            ok = ok && !core.status().layers[0].reverbAuBypassed &&
                 !core.status().layers[1].reverbAuBypassed;

            stag::PluginState missing{"au:missing.plugin", "Missing", true, {}, ""};
            core.preset_.layers[0].reverbAu = missing;
            core.layers_[0].data.reverbAu = missing;
            std::string missingError;
            core.reloadLayerReverbAus(missingError);
            ok = ok && !missingError.empty() &&
                 core.preset_.layers[0].reverbAu.id == "au:missing.plugin";

            ok = ok && core.removeLayerReverbAu(1, layerError) &&
                 core.status().layers[1].reverbAuId.empty();
            ok = ok && core.removeLayerReverbAu(0, layerError) &&
                 core.status().layers[0].reverbAuId.empty() &&
                 core.preset_.layers[0].reverbAu.id.empty();
            if (ok) {
              std::printf("PASS layer au\n");
            } else {
              std::printf("FAIL layer au: %s\n", layerError.c_str());
              ++failures;
            }
          }
        }
        core.stop();
        std::ifstream file(path, std::ios::binary);
        const std::string bytes((std::istreambuf_iterator<char>(file)),
                                std::istreambuf_iterator<char>());
        if (handled && recordError.empty() && bytes.rfind("MThd", 0) == 0 &&
            bytes.find(std::string("\x90\x3C\x64", 3)) != std::string::npos) {
          std::printf("PASS record: %s\n",
                      std::filesystem::path(path).filename().string().c_str());
        } else {
          std::printf("FAIL record: %s\n",
                      recordError.empty() ? "note not found in file" : recordError.c_str());
          ++failures;
        }
      }
    }
    setenv("HOME", savedHome.c_str(), 1);
  }

  // 6. Per-pad timbres: independent players, silent empty pad, invalid file,
  // replace, persistence, remove and one shared volume.
  {
    AppCore core;
    std::string error;
    const char* stage = "prepare";
    bool ok = core.synth_.prepare(48000.0, error);
    if (ok) {
      core.configureSynthChannels();
      core.presets_ = temp / "pad-presets";
      std::filesystem::create_directories(core.presets_, ec);
      core.preset_.id = "main";
    }

    const int frequencies[stag::kDrumPadCount] = {220, 247, 262, 294, 330, 349};
    std::array<std::filesystem::path, stag::kDrumPadCount> wavs;
    for (int i = 0; i < stag::kDrumPadCount; ++i) {
      wavs[static_cast<std::size_t>(i)] =
          temp / ("pad-" + std::to_string(i) + ".wav");
      writeSineWav(wavs[static_cast<std::size_t>(i)],
                   static_cast<float>(frequencies[i]));
    }
    auto rms = [](WavPlayer& player, int frames) {
      constexpr int kBlock = 256;
      std::array<float, kBlock> left{};
      std::array<float, kBlock> right{};
      double sum = 0.0;
      int count = 0;
      for (int done = 0; done < frames; done += kBlock) {
        left.fill(0.0f);
        right.fill(0.0f);
        player.render(left.data(), right.data(), kBlock);
        for (float value : left) {
          sum += static_cast<double>(value) * value;
          ++count;
        }
      }
      return count > 0 ? std::sqrt(sum / count) : 0.0;
    };

    auto samePads = [](const std::vector<stag::PadTimbre>& a,
                       const std::vector<stag::PadTimbre>& b) {
      if (a.size() != b.size()) {
        return false;
      }
      for (std::size_t i = 0; i < a.size(); ++i) {
        if (a[i].note != b[i].note || a[i].path != b[i].path) {
          return false;
        }
      }
      return true;
    };

    for (int i = 0; i < stag::kDrumPadCount && ok; ++i) {
      ok = core.installPadTimbreLocked(i, wavs[static_cast<std::size_t>(i)].string(),
                                      nullptr, true, false, error);
    }
    const AppCore::Status padStatus = core.status();
    if (ok) stage = "status";
    ok = ok && padStatus.drumPads.size() == static_cast<std::size_t>(stag::kDrumPadCount);
    for (int i = 0; i < stag::kDrumPadCount && ok; ++i) {
      ok = padStatus.drumPads[static_cast<std::size_t>(i)].loaded &&
           padStatus.drumPads[static_cast<std::size_t>(i)].note ==
               stag::kDrumPadNotes[static_cast<std::size_t>(i)];
    }

    // A1: each pad renders alone through routePadNoteOn, the other players
    // stay silent.
    if (ok) stage = "A1";
    core.ready_.store(true);
    for (int i = 0; i < stag::kDrumPadCount && ok; ++i) {
      auto& pad = core.drumPads_[static_cast<std::size_t>(i)];
      if (!pad.wav) {
        ok = false;
        break;
      }
      core.routePadNoteOn(true, pad.note, 100);
      const double energy = renderEnergy(core);
      core.routePadNoteOff(true, pad.note);
      pad.wav->allNotesOff();
      rms(*pad.wav, 8192); // let the release finish
      ok = ok && energy > 1e-4;
      for (int j = 0; j < stag::kDrumPadCount; ++j) {
        if (j == i || !core.drumPads_[static_cast<std::size_t>(j)].wav) {
          continue;
        }
        ok = ok && rms(*core.drumPads_[static_cast<std::size_t>(j)].wav, 256) < 1e-6;
      }
    }

    // A5/A12: reloading one pad replaces only that pad.
    if (ok) stage = "A5";
    const std::string kickName = core.drumPads_[0].name;
    const std::string snareName = core.drumPads_[1].name;
    const std::string percName = core.drumPads_[5].name;
    const auto kick2 = temp / "kick-2.wav";
    writeSineWav(kick2, 180.0f);
    ok = core.installPadTimbreLocked(0, kick2.string(), nullptr, true, false, error) && ok;
    ok = ok && core.drumPads_[1].name == snareName && core.drumPads_[5].name == percName;
    // A5: the untouched Snare and Perc still sound, not only keep their names.
    for (const int note : {38, 69}) {
      core.routePadNoteOn(true, note, 100);
      const double energy = renderEnergy(core);
      core.routePadNoteOff(true, note);
      auto& pad = core.drumPads_[static_cast<std::size_t>(stag::drumPadIndex(note))];
      pad.wav->allNotesOff();
      rms(*pad.wav, 8192);
      ok = ok && energy > 1e-4;
    }
    // A12: the replacement really sounds and keeps one preset entry.
    ok = ok && core.drumPads_[0].path == kick2.string() &&
         core.drumPads_[0].name != kickName;
    core.routePadNoteOn(true, 36, 100);
    const double kickEnergy = renderEnergy(core);
    core.routePadNoteOff(true, 36);
    core.drumPads_[0].wav->allNotesOff();
    rms(*core.drumPads_[0].wav, 8192);
    ok = ok && kickEnergy > 1e-4;
    int kickEntries = 0;
    for (const stag::PadTimbre& entry : core.preset_.drumPads) {
      if (entry.note == 36) {
        ++kickEntries;
        ok = ok && entry.path == kick2.string();
      }
    }
    ok = ok && kickEntries == 1 &&
         core.preset_.drumPads.size() == static_cast<std::size_t>(stag::kDrumPadCount);

    // A7: the saved preset keeps the six timbres and loads in a new core.
    if (ok) stage = "A7";
    {
      stag::PresetRepository repository(core.presets_);
      const stag::PresetLoadResult loaded = repository.load("main");
      ok = ok && loaded.status == stag::LoadStatus::Ok &&
           loaded.preset.drumPadsSpecified &&
           loaded.preset.drumPads.size() == static_cast<std::size_t>(stag::kDrumPadCount);
      const auto sortedPads = [](std::vector<stag::PadTimbre> pads) {
        std::sort(pads.begin(), pads.end(),
                  [](const stag::PadTimbre& a, const stag::PadTimbre& b) {
                    return a.note < b.note;
                  });
        return pads;
      };
      const auto expectedPads = sortedPads(core.preset_.drumPads);
      const auto savedPads = sortedPads(loaded.preset.drumPads);
      bool sameSaved = expectedPads.size() == savedPads.size();
      for (std::size_t i = 0; sameSaved && i < expectedPads.size(); ++i) {
        sameSaved = expectedPads[i].note == savedPads[i].note &&
                    expectedPads[i].path == savedPads[i].path;
      }
      ok = ok && sameSaved;
      AppCore second;
      second.presets_ = core.presets_;
      second.support_ = temp / "second-support";
      std::filesystem::create_directories(second.support_, ec);
      std::string loadError;
      ok = second.loadInitialState(loadError) && ok &&
           second.preset_.drumPads.size() == static_cast<std::size_t>(stag::kDrumPadCount);
      const auto reloadedPads = sortedPads(second.preset_.drumPads);
      bool sameReloaded = reloadedPads.size() == expectedPads.size();
      for (std::size_t i = 0; sameReloaded && i < expectedPads.size(); ++i) {
        sameReloaded = expectedPads[i].note == reloadedPads[i].note &&
                       expectedPads[i].path == reloadedPads[i].path;
      }
      ok = ok && sameReloaded;
    }

    // A9: an invalid file keeps the previous timbre.
    if (ok) stage = "A9";
    const std::string beforeName = core.drumPads_[0].name;
    const auto pdf = temp / "not-a-timbre.pdf";
    {
      std::ofstream out(pdf);
      out << "x";
    }
    ok = !core.installPadTimbreLocked(0, pdf.string(), nullptr, false, false, error) && ok;
    const auto broken = temp / "broken.wav";
    {
      std::ofstream out(broken, std::ios::binary);
      out << "RIFF0000WAVEjunk";
    }
    ok = !core.installPadTimbreLocked(0, broken.string(), nullptr, false, false, error) && ok;
    ok = ok && core.drumPads_[0].name == beforeName;
    rms(*core.drumPads_[0].wav, 8192); // flush the release tail of the refused load

    // A13: a pad with no timbre is silent.
    if (ok) stage = "A13";
    {
      AppCore empty;
      empty.drumPads_[0].note = 36;
      empty.drumPads_[0].channel = AppCore::kPadChannels[0];
      empty.ready_.store(true);
      empty.routePadNoteOn(true, 36, 100);
      ok = ok && empty.drumPads_[0].wav == nullptr && !empty.drumPads_[0].synthLoaded &&
           renderEnergy(empty) < 1e-6;
    }

    // A11: remove mutes the pad, the others still sound.
    if (ok) stage = "A11";
    ok = core.removeDrumPadTimbreLocked(46, error) && ok;
    ok = ok && !core.drumPads_[4].wavLoaded && !core.drumPads_[4].synthLoaded &&
         core.drumPads_[5].wavLoaded;
    renderEnergy(core, 512); // let any master tail decay before the silence check
    core.routePadNoteOn(true, 46, 100);
    const double removedEnergy = renderEnergy(core);
    ok = ok && removedEnergy < 1e-6;
    core.routePadNoteOn(true, 69, 100);
    const double percEnergy = renderEnergy(core);
    core.routePadNoteOff(true, 69);
    core.drumPads_[5].wav->allNotesOff();
    rms(*core.drumPads_[5].wav, 8192);
    ok = ok && percEnergy > 1e-4;

    // A15: one volume for every pad; zero silences all players.
    if (ok) stage = "A15";
    core.drumVolume_.store(0.0f);
    core.applyPadVolume(true);
    for (int i = 0; i < stag::kDrumPadCount && ok; ++i) {
      auto& pad = core.drumPads_[static_cast<std::size_t>(i)];
      if (!pad.wav) {
        continue;
      }
      pad.wav->noteOn(pad.note, 1.0f);
      const double level = rms(*pad.wav, 512);
      if (level >= 1e-6) {
        error = "pad " + std::to_string(i) + " ainda soa com volume 0: " +
                std::to_string(level);
        ok = false;
      }
      pad.wav->allNotesOff();
      rms(*pad.wav, 8192);
    }
    core.drumVolume_.store(1.0f);
    core.applyPadVolume(true);

    // A2: WAV and SF2 in any pad, in both directions.
    if (!soundfont.empty() && ok) {
      if (ok) stage = "A2";
      ok = core.installPadTimbreLocked(0, soundfont.string(), nullptr, false, false,
                                      error) &&
           core.drumPads_[0].synthLoaded && !core.drumPads_[0].wavLoaded;
      ok = core.installPadTimbreLocked(5, wavs[5].string(), nullptr, false, false, error) &&
           ok && core.drumPads_[5].wavLoaded && !core.drumPads_[5].synthLoaded;
      ok = core.installPadTimbreLocked(0, wavs[0].string(), nullptr, false, false, error) &&
           ok && core.drumPads_[0].wavLoaded && !core.drumPads_[0].synthLoaded;
      ok = core.installPadTimbreLocked(5, soundfont.string(), nullptr, false, false,
                                      error) &&
           ok && core.drumPads_[5].synthLoaded && !core.drumPads_[5].wavLoaded;
    }

    // Continuous pad: a looping WAV keeps sounding, the SF2 path stays
    // monophonic.
    if (ok) {
      stage = "continuous";
      const auto continuousPath = temp / "continuous.wav";
      writeSineWav(continuousPath, 440.0f);
      stage = "continuous-load";
      ok = core.loadContinuousTimbreLocked(continuousPath.string(), error) &&
           core.continuousWavLoaded_ && core.continuousTimbreLoaded_;
      core.continuousWav_.noteOn(60, 1.0f);
      stage = "continuous-rms";
      ok = ok && rms(core.continuousWav_, 96000) > 0.01;
      core.continuousWav_.allNotesOff();
      if (!soundfont.empty()) {
        stage = "continuous-sf2";
        ok = core.loadContinuousTimbreLocked(soundfont.string(), error) && ok;
        core.routePadNoteOn(false, 60, 100);
        core.routePadNoteOn(false, 62, 100);
        stage = "continuous-mono";
        ok = ok && core.activeContinuousNote_ == 62;
        core.routePadNoteOff(false, 62);
        core.synth_.allNotesOff();
      }
    }

    // Limits: the per-pad cap refuses early and keeps the old timbre; the
    // total cap rolls the new pad and its refs back.
    if (ok) stage = "limits";
    if (ok) {
      AppCore lim;
      std::string limitError;
      bool limitOk = lim.synth_.prepare(48000.0, limitError);
      lim.configureSynthChannels();
      lim.presets_ = temp / "limit-presets";
      std::filesystem::create_directories(lim.presets_, ec);
      lim.preset_.id = "main";
      // The test WAV decodes to 96000 bytes (12000 frames, two float channels).
      lim.maxPadBytes_ = 50000;
      // The real entry point refuses from the header, before the decode.
      limitOk = limitOk && !lim.loadDrumPadTimbre(36, wavs[0].string(), limitError);
      limitOk = limitOk && lim.drumPads_[0].path.empty() && lim.padWavRefs_.empty() &&
                lim.preset_.drumPads.empty();
      WavPlayer early;
      limitOk = limitOk && !early.load(wavs[0].string(), limitError, 50000) &&
                !early.loaded();
      lim.maxPadBytes_ = AppCore::kMaxPadBytes;

      limitOk = lim.installPadTimbreLocked(0, wavs[0].string(), nullptr, true, true,
                                           limitError) && limitOk;
      // Over the cap: refused, and the previous timbre stays installed.
      lim.maxPadBytes_ = 50000;
      limitOk = limitOk && !lim.loadDrumPadTimbre(36, wavs[1].string(), limitError) &&
                lim.drumPads_[0].path == wavs[0].string() && lim.padWavRefs_.size() == 1;
      lim.maxPadBytes_ = AppCore::kMaxPadBytes;
      limitOk = lim.installPadTimbreLocked(1, wavs[1].string(), nullptr, true, true,
                                           limitError) && limitOk;
      lim.maxPadsBytes_ = 200000; // two pads fit (192000), three do not
      const auto refsBefore = lim.padWavRefs_;
      const auto sfRefsBefore = lim.soundfontRefs_;
      const auto padsBefore = lim.preset_.drumPads;
      limitOk = !lim.installPadTimbreLocked(2, wavs[2].string(), nullptr, true, true,
                                            limitError) && limitOk;
      limitOk = limitOk && lim.drumPads_[2].path.empty() &&
                lim.padWavRefs_ == refsBefore && lim.soundfontRefs_ == sfRefsBefore &&
                samePads(lim.preset_.drumPads, padsBefore);
      lim.maxPadsBytes_ = AppCore::kMaxPadsBytes;
      ok = limitOk && ok;
    }

    // A failed preset save rolls back the runtime pad, its refs and preset_.
    if (ok) stage = "save-rollback";
    if (ok) {
      AppCore saved;
      std::string saveError;
      bool saveOk = saved.synth_.prepare(48000.0, saveError);
      saved.configureSynthChannels();
      saved.presets_ = temp / "rollback-presets";
      std::filesystem::create_directories(saved.presets_, ec);
      saved.preset_.id = "main";
      saveOk = saved.installPadTimbreLocked(0, wavs[0].string(), nullptr, true, false,
                                            saveError) && saveOk;
      // A regular file where the preset folder should be makes every save fail.
      const auto blocked = temp / "blocked-presets";
      {
        std::ofstream out(blocked);
        out << "x";
      }
      saved.presets_ = blocked / "presets";
      const auto refsBefore = saved.padWavRefs_;
      const auto sfRefsBefore = saved.soundfontRefs_;
      const auto padsBefore = saved.preset_.drumPads;
      saveOk = !saved.installPadTimbreLocked(1, wavs[1].string(), nullptr, true, false,
                                             saveError) && saveOk;
      saveOk = saveOk && !saveError.empty() && saved.drumPads_[1].path.empty() &&
               saved.padWavRefs_ == refsBefore && saved.soundfontRefs_ == sfRefsBefore &&
               samePads(saved.preset_.drumPads, padsBefore);
      if (!soundfont.empty()) {
        const auto sfRefs = saved.soundfontRefs_;
        saveOk = !saved.installPadTimbreLocked(2, soundfont.string(), nullptr, true, false,
                                               saveError) && saveOk;
        saveOk = saveOk && saved.soundfontRefs_ == sfRefs &&
                 saved.drumPads_[2].soundfontId < 0;
      }
      ok = saveOk && ok;
    }

    // A read-only preset refuses load and remove, and nothing changes.
    if (ok) stage = "read-only";
    if (ok) {
      AppCore ro;
      std::string roError;
      bool roOk = ro.synth_.prepare(48000.0, roError);
      ro.configureSynthChannels();
      ro.presets_ = temp / "ro-presets";
      std::filesystem::create_directories(ro.presets_, ec);
      ro.preset_.id = "main";
      roOk = ro.installPadTimbreLocked(0, wavs[0].string(), nullptr, true, false, roError) &&
             roOk;
      ro.presetReadOnly_ = true;
      const auto refsBefore = ro.padWavRefs_;
      const auto padsBefore = ro.preset_.drumPads;
      const std::string pathBefore = ro.drumPads_[0].path;
      const WavPlayer* playerBefore = ro.drumPads_[0].wav.get();
      roOk = !ro.loadDrumPadTimbre(36, wavs[1].string(), roError) && roOk;
      roOk = !ro.removeDrumPadTimbre(36, roError) && roOk;
      roOk = roOk && ro.drumPads_[0].path == pathBefore &&
             ro.drumPads_[0].wav.get() == playerBefore && ro.padWavRefs_ == refsBefore &&
             samePads(ro.preset_.drumPads, padsBefore);
      ok = roOk && ok;
    }

    // A8: the legacy global timbre seeds the six pads once, then the preset is
    // the only source.
    if (ok) stage = "migration";
    if (ok) {
      const auto migrationDir = temp / "migration-presets";
      std::filesystem::create_directories(migrationDir, ec);
      {
        std::ofstream out(migrationDir / "main.json");
        out << R"({"version":2,"id":"main"})";
      }
      AppCore migrated;
      migrated.presets_ = migrationDir;
      migrated.support_ = temp / "migration-support";
      std::filesystem::create_directories(migrated.support_, ec);
      migrated.settings_.drumTimbrePath = wavs[0].string();
      std::string migrationError;
      bool migrationOk = migrated.loadInitialState(migrationError) &&
                         migrated.preset_.drumPads.size() ==
                             static_cast<std::size_t>(stag::kDrumPadCount);
      for (int i = 0; i < stag::kDrumPadCount && migrationOk; ++i) {
        migrationOk =
            migrated.preset_.drumPads[static_cast<std::size_t>(i)].note ==
                stag::kDrumPadNotes[static_cast<std::size_t>(i)] &&
            migrated.preset_.drumPads[static_cast<std::size_t>(i)].path == wavs[0].string();
      }
      stag::PresetRepository repository(migrationDir);
      const stag::PresetLoadResult savedMigration = repository.load("main");
      migrationOk = migrationOk && savedMigration.status == stag::LoadStatus::Ok &&
                    savedMigration.preset.drumPadsSpecified &&
                    savedMigration.preset.drumPads.size() ==
                        static_cast<std::size_t>(stag::kDrumPadCount);
      // Once migrated, settings.drumTimbrePath is not consulted again.
      AppCore again;
      again.presets_ = migrationDir;
      again.support_ = temp / "migration-support-2";
      std::filesystem::create_directories(again.support_, ec);
      again.settings_.drumTimbrePath = wavs[1].string();
      migrationOk = again.loadInitialState(migrationError) && migrationOk &&
                    again.preset_.drumPads.size() ==
                        static_cast<std::size_t>(stag::kDrumPadCount) &&
                    again.preset_.drumPads[0].path == wavs[0].string();
      // A v3 preset with an explicit empty list is not seeded.
      const auto emptyDir = temp / "empty-preset";
      std::filesystem::create_directories(emptyDir, ec);
      {
        std::ofstream out(emptyDir / "main.json");
        out << R"({"version":3,"id":"main","drumPads":[]})";
      }
      AppCore emptyPreset;
      emptyPreset.presets_ = emptyDir;
      emptyPreset.support_ = temp / "empty-support";
      std::filesystem::create_directories(emptyPreset.support_, ec);
      emptyPreset.settings_.drumTimbrePath = wavs[0].string();
      migrationOk = emptyPreset.loadInitialState(migrationError) && migrationOk &&
                    emptyPreset.preset_.drumPads.empty();
      ok = migrationOk && ok;
    }

    // Shared WAV: replacing or removing one pad keeps the neighbour sounding.
    if (ok) stage = "shared-wav";
    if (ok) {
      AppCore shared;
      std::string sharedError;
      bool sharedOk = shared.synth_.prepare(48000.0, sharedError);
      shared.configureSynthChannels();
      shared.presets_ = temp / "shared-presets";
      std::filesystem::create_directories(shared.presets_, ec);
      shared.preset_.id = "main";
      shared.ready_.store(true);
      const auto sharedWav = temp / "shared.wav";
      writeSineWav(sharedWav, 300.0f, 48000);
      const auto otherWav = temp / "other.wav";
      writeSineWav(otherWav, 200.0f);
      sharedOk = shared.installPadTimbreLocked(0, sharedWav.string(), nullptr, true, false,
                                              sharedError) && sharedOk;
      sharedOk = shared.installPadTimbreLocked(1, sharedWav.string(), nullptr, true, false,
                                              sharedError) && sharedOk;
      shared.routePadNoteOn(true, 36, 100);
      shared.routePadNoteOn(true, 38, 100);
      sharedOk = shared.installPadTimbreLocked(0, otherWav.string(), nullptr, true, false,
                                              sharedError) && sharedOk;
      renderEnergy(shared, 24); // a wrongly released neighbour would decay here
      sharedOk = renderEnergy(shared) > 1e-4 && sharedOk;
      sharedOk = shared.removeDrumPadTimbreLocked(36, sharedError) && sharedOk;
      renderEnergy(shared, 8);
      sharedOk = renderEnergy(shared) > 1e-4 && sharedOk;
      shared.drumPads_[1].wav->allNotesOff();
      ok = sharedOk && ok;
    }

    // Preset load applies the pad caps: only the oversized pad stays empty.
    if (ok) stage = "preset-limits";
    if (ok) {
      AppCore cap;
      std::string capError;
      bool capOk = cap.synth_.prepare(48000.0, capError);
      cap.configureSynthChannels();
      const auto smallWav = temp / "small.wav";
      writeSineWav(smallWav, 500.0f, 3000); // 24000 decoded bytes
      cap.maxPadBytes_ = 50000;
      cap.preset_.drumPads = {stag::PadTimbre{36, smallWav.string(), {}},
                              stag::PadTimbre{38, wavs[1].string(), {}},
                              stag::PadTimbre{39, smallWav.string(), {}}};
      std::string capLoadError;
      cap.loadPresetPadTimbres(capLoadError);
      capOk = capOk && cap.drumPads_[0].wavLoaded && !cap.drumPads_[1].wavLoaded &&
              cap.drumPads_[2].wavLoaded && !capLoadError.empty();
      ok = capOk && ok;
    }

    if (ok) {
      std::printf("PASS pad timbres\n");
    } else {
      std::printf("FAIL pad timbres [%s]: %s\n", stage, error.c_str());
      ++failures;
    }
  }

  // 7. Preset runtime: whole-preset switch from the setlist, dirty guard and
  // save target.
  {
    AppCore core;
    std::string error;
    const char* stage = "prepare";
    bool ok = core.synth_.prepare(48000.0, error);
    if (ok) {
      core.configureSynthChannels();
      core.presets_ = temp / "runtime-presets";
      core.setlists_ = temp / "runtime-setlists";
      std::filesystem::create_directories(core.presets_, ec);
      std::filesystem::create_directories(core.setlists_, ec);
      core.preset_.id = "main";
      core.preset_.name = "Main";
      ok = core.savePreset(error);
    }

    const auto wavA = temp / "runtime-a.wav";
    const auto wavB = temp / "runtime-b.wav";
    writeSineWav(wavA, 220.0f);
    writeSineWav(wavB, 330.0f);
    const auto makeLayer = [](const std::string& id, const std::string& name,
                              const std::string& path) {
      stag::LayerData layer;
      layer.id = id;
      layer.name = name;
      layer.samplePath = path;
      layer.midiChannel = -1;
      return layer;
    };
    const auto jsonCount = [](const std::filesystem::path& dir) {
      int count = 0;
      for (const auto& entry : std::filesystem::directory_iterator(dir)) {
        if (entry.path().extension() == ".json") {
          ++count;
        }
      }
      return count;
    };

    stag::Preset presetA = core.preset_;
    presetA.id = "song-a";
    presetA.name = "Song A";
    presetA.masterVolume = 0.3f;
    presetA.masterReverb = 0.1f;
    presetA.layers = {makeLayer("layer-a", "A", wavA.string())};
    presetA.drumPads = {{36, wavA.string(), {}}, {38, wavA.string(), {}}};
    presetA.drumPadsSpecified = true;
    stag::Preset presetB = presetA;
    presetB.id = "song-b";
    presetB.name = "Song B";
    presetB.masterVolume = 0.7f;
    presetB.masterReverb = 0.4f;
    presetB.layers.push_back(makeLayer("layer-b", "B", wavB.string()));
    presetB.drumPads = {{39, wavB.string(), {}},
                        {42, wavB.string(), {}},
                        {46, wavB.string(), {}}};

    if (ok) {
      stag::PresetRepository repository(core.presets_);
      ok = repository.save(presetA, error) && repository.save(presetB, error);
    }
    if (ok) {
      stag::Setlist list;
      list.id = "runtime";
      list.name = "Runtime";
      stag::SetlistEntry entryA;
      entryA.presetId = "song-a";
      entryA.name = "Song A";
      stag::SetlistEntry entryB;
      entryB.presetId = "song-b";
      entryB.name = "Song B";
      list.entries = {entryA, entryB};
      ok = core.setlistService_.load(list, error);
    }

    // next/prev apply the whole preset: layers, master and pad timbres.
    if (ok) stage = "switch";
    if (ok) {
      AppCore::SetlistMoveResult result = core.setlistNext();
      ok = result.state == AppCore::SetlistMove::Applied && core.preset_.id == "song-b" &&
           core.layerCount_ == 2 && core.layers_[0].data.id == "layer-a" &&
           core.layers_[1].data.id == "layer-b" &&
           std::abs(core.preset_.masterVolume - 0.7f) < 1e-6f &&
           core.drumPads_[2].path == wavB.string() &&
           core.drumPads_[4].path == wavB.string();
      result = core.setlistPrev();
      ok = ok && result.state == AppCore::SetlistMove::Applied &&
           core.preset_.id == "song-a" && core.layerCount_ == 1 &&
           core.drumPads_[0].path == wavA.string() && core.drumPads_[2].path.empty();
    }

    // The switch leaves no voice playing.
    if (ok) stage = "voices";
    if (ok) {
      core.ready_.store(true);
      core.routePadNoteOn(true, 36, 100);
      ok = renderEnergy(core) > 1e-4;
      core.setlistNext(true);
      renderEnergy(core, 512); // master tail
      ok = ok && renderEnergy(core) < 1e-6;
    }

    // Dirty rule and the decision guard.
    if (ok) stage = "dirty";
    if (ok) {
      core.preset_.masterVolume = 0.123f;
      ok = !core.presetDirty();
      core.preset_.plugins.push_back(stag::PluginState{"extra", "Extra", true, {}, ""});
      ok = ok && !core.presetDirty();
      core.preset_.layers[0].pan = 0.3f;
      ok = ok && core.presetDirty();
      const std::size_t indexBefore = core.setlistService_.index();
      const AppCore::SetlistMoveResult blocked = core.setlistPrev(false);
      ok = ok && blocked.state == AppCore::SetlistMove::NeedsDecision &&
           core.setlistService_.index() == indexBefore;
      const AppCore::SetlistMoveResult forced = core.setlistPrev(true);
      ok = ok && forced.state == AppCore::SetlistMove::Applied &&
           core.preset_.id == "song-a";
    }

    // Saving goes to the active preset, not to main.
    if (ok) stage = "save-target";
    if (ok) {
      core.preset_.layers[0].pan = 0.9f;
      ok = core.savePreset(error);
      stag::PresetRepository repository(core.presets_);
      const stag::PresetLoadResult reloadedA = repository.load("song-a");
      const stag::PresetLoadResult reloadedB = repository.load("song-b");
      ok = ok && reloadedA.status == stag::LoadStatus::Ok &&
           std::abs(reloadedA.preset.layers[0].pan - 0.9f) < 1e-6f &&
           reloadedB.status == stag::LoadStatus::Ok &&
           std::abs(reloadedB.preset.layers[0].pan) < 1e-6f;
    }

    // Missing or corrupt preset keeps the current one and reports.
    if (ok) stage = "missing";
    if (ok) {
      const auto refused = [&core, &error](const std::string& id) {
        stag::Setlist updated = core.setlistService_.list();
        updated.entries[1].presetId = id;
        core.setlistService_.load(updated, error);
        core.setlistService_.goTo(0);
        const std::string idBefore = core.preset_.id;
        const AppCore::SetlistMoveResult failed = core.setlistNext(true);
        return failed.state == AppCore::SetlistMove::Failed && !failed.message.empty() &&
               core.preset_.id == idBefore && core.setlistService_.index() == 0;
      };
      {
        std::ofstream out(core.presets_ / "bad.json");
        out << "not json";
      }
      ok = refused("missing-preset") && refused("bad");
    }

    // Empty entry loads main, then the first save creates one preset and
    // writes its id into the entry.
    if (ok) stage = "empty-entry";
    if (ok) {
      stag::Setlist updated = core.setlistService_.list();
      updated.entries[1].presetId.clear();
      core.setlistService_.load(updated, error);
      core.setlistService_.goTo(0);
      const AppCore::SetlistMoveResult moved = core.setlistNext(true);
      ok = moved.state == AppCore::SetlistMove::Applied && !moved.message.empty() &&
           core.preset_.id == "main";
      const int filesBefore = jsonCount(core.presets_);
      ok = core.saveActivePreset(error);
      const std::string newId = core.setlistService_.list().entries[1].presetId;
      const int filesAfter = jsonCount(core.presets_);
      ok = ok && !newId.empty() && core.preset_.id == newId &&
           filesAfter == filesBefore + 1;
      core.preset_.name = "Changed";
      ok = core.saveActivePreset(error) && jsonCount(core.presets_) == filesAfter;
    }

    // A requested recording stop finishes before the queues are drained.
    if (ok) stage = "recording";
    if (ok) {
      const std::size_t indexBefore = core.setlistService_.index();
      const std::size_t count = core.setlistService_.list().entries.size();
      core.recording_.store(true);
      std::thread stopper([&core] {
        std::this_thread::sleep_for(std::chrono::milliseconds(10));
        core.recording_.store(false);
      });
      const AppCore::SetlistMoveResult moved =
          core.setlistGoTo((indexBefore + 1) % count, true);
      const bool stillRecording = core.recording();
      stopper.join();
      ok = moved.state == AppCore::SetlistMove::Applied && !stillRecording;
    }

    // An AU that cannot load stays in the preset, so a save cannot erase it.
    if (ok) stage = "au-missing";
    if (ok) {
      const std::size_t before = core.preset_.plugins.size();
      core.preset_.plugins.push_back(
          stag::PluginState{"au:missing.plugin", "Missing", true, {}, ""});
      std::string auError;
      core.reloadAuSlotsLocked(auError);
      bool kept = false;
      for (const stag::PluginState& plugin : core.preset_.plugins) {
        kept = kept || plugin.id == "au:missing.plugin";
      }
      ok = !auError.empty() && kept && core.preset_.plugins.size() == before + 1;
    }

    if (ok) {
      std::printf("PASS preset runtime\n");
    } else {
      std::printf("FAIL preset runtime [%s]: %s\n", stage, error.c_str());
      ++failures;
    }
  }

  // 8. Timbre isolation: a layer timbre must not select a drum kit, and loading
  // a soundfont must not reset the program of another channel.
  if (!soundfont.empty()) {
    std::string error;
    AppCore core;
    bool ok = core.synth_.prepare(48000.0, error);
    if (ok) {
      core.layerCount_ = 1;
      core.layers_[0].channel = 0;
      ok = core.loadLayerTimbre(0, soundfont.string(), error) &&
           !core.drumPads_[0].synthLoaded && core.drumPads_[0].soundfontId < 0;
    }

    FluidEngine synth;
    int id = -1;
    int secondId = -1;
    std::string name;
    if (ok && synth.prepare(48000.0, error) &&
        synth.loadSoundfont(soundfont.string(), id, error) &&
        synth.selectProgram(0, id, 0, 0, &name, error) &&
        synth.selectProgram(1, id, 0, 1, &name, error)) {
      int bankBefore = -1;
      int programBefore = -1;
      int bankAfter = -1;
      int programAfter = -1;
      ok = synth.program(1, bankBefore, programBefore) &&
           synth.loadSoundfont(soundfont.string(), secondId, error) &&
           synth.program(1, bankAfter, programAfter) &&
           bankBefore == bankAfter && programBefore == programAfter;
    }
    if (ok) {
      std::printf("PASS timbre isolation\n");
    } else {
      std::printf("FAIL timbre isolation: %s\n", error.c_str());
      ++failures;
    }
  }

  std::printf(failures == 0 ? "selftest: PASS\n" : "selftest: FAIL (%d)\n", failures);
  return failures == 0 ? 0 : 1;
}
