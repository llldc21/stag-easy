#include "AppCore.h"

#include <algorithm>
#include <chrono>
#include <cmath>
#include <cstdio>
#include <cstdlib>
#include <ctime>
#include <fstream>
#include <set>
#include <thread>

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

void writeSineWav(const std::filesystem::path& path) {
  constexpr int kRate = 48000;
  constexpr int kFrames = 12000;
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
    const float value = 0.4f * std::sin(2.0f * 3.14159265f * 440.0f * i / kRate);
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
  if (!settings_.drumTimbrePath.empty()) {
    std::string loadError;
    if (!loadPadTimbreLocked(true, settings_.drumTimbrePath, loadError)) {
      error = loadError; // a missing pad timbre is reported, but the app still runs
    }
  }
  if (!settings_.continuousTimbrePath.empty()) {
    std::string loadError;
    if (!loadPadTimbreLocked(false, settings_.continuousTimbrePath, loadError)) {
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
  if (loaded.status == stag::LoadStatus::Ok) {
    preset_ = loaded.preset;
    preset_.id = "main";
  } else {
    createDefaultPreset();
  }

  layerCount_ = static_cast<int>(std::min<std::size_t>(preset_.layers.size(), stag::kMaxLayers));
  preset_.layers.resize(static_cast<std::size_t>(layerCount_));
  for (int i = 0; i < layerCount_; ++i) {
    auto& layer = layers_[i];
    layer.data = preset_.layers[i];
    layer.channel = i < 9 ? i : i + 1; // channel 9 is reserved for drums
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
  master_.setReverbSend(preset_.masterReverb);
  applyPluginStates();
  auSlots_.clear();
  {
    std::vector<stag::PluginState> kept;
    kept.reserve(preset_.plugins.size());
    for (const stag::PluginState& plugin : preset_.plugins) {
      if (plugin.id.rfind("au:", 0) != 0) {
        kept.push_back(plugin);
        continue;
      }
      if (static_cast<int>(auSlots_.size()) >= kMaxAuSlots) {
        error = "limite de " + std::to_string(kMaxAuSlots) + " AUs";
        continue;
      }
      auto host = std::make_unique<stag::AuHost>();
      std::string auError;
      if (!host->prepare(audio_.sampleRate(), 1024, auError) ||
          !host->load(plugin.id, plugin.state, auError)) {
        error = auError; // a missing plugin is reported, but the app still runs
        continue;
      }
      host->setBypassed(!plugin.enabled);
      auSlots_.push_back(std::move(host));
      kept.push_back(plugin);
    }
    preset_.plugins = std::move(kept);
  }
  auRevision_ = 1;
  refreshStatusStrings();

  if (loaded.status != stag::LoadStatus::Ok) {
    std::string saveError;
    savePreset(saveError);
  }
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
  snapshot.setlist = setlistService_.list();
  return snapshot;
}

bool AppCore::setlistNext() {
  std::lock_guard<std::recursive_mutex> control(controlMutex_);
  if (!setlistService_.next()) {
    return false;
  }
  ++setlistRevision_;
  return true;
}

bool AppCore::setlistPrev() {
  std::lock_guard<std::recursive_mutex> control(controlMutex_);
  if (!setlistService_.prev()) {
    return false;
  }
  ++setlistRevision_;
  return true;
}

bool AppCore::setlistGoTo(std::size_t index) {
  std::lock_guard<std::recursive_mutex> control(controlMutex_);
  if (!setlistService_.goTo(index)) {
    return false;
  }
  ++setlistRevision_;
  return true;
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
  if (!audible && layer.audible) {
    synth_.controlChange(layer.channel, 120, 0); // all sounds off
    layer.wav.allNotesOff();
  }
  layer.audible = audible;

  const int volume =
      audible ? static_cast<int>(std::lround(layer.data.volume * 127.0f)) : 0;
  synth_.controlChange(layer.channel, 7, volume);
  synth_.controlChange(layer.channel, 10,
                       static_cast<int>(std::lround((layer.data.pan * 0.5f + 0.5f) * 127.0f)));
  synth_.controlChange(layer.channel, 74,
                       static_cast<int>(std::lround(layer.data.cutoff * 127.0f)));
  synth_.controlChange(layer.channel, 91,
                       static_cast<int>(std::lround(layer.data.reverb * 127.0f)));
  synth_.controlChange(layer.channel, 73,
                       static_cast<int>(std::lround(layer.data.attack * 127.0f)));
  synth_.controlChange(layer.channel, 72,
                       static_cast<int>(std::lround(layer.data.release * 127.0f)));
  synth_.controlChange(layer.channel, 11, 127);
  layer.wav.setGain(audible ? layer.data.volume : 0.0f);
}

void AppCore::applyAllLayerMix() {
  for (int i = 0; i < layerCount_; ++i) {
    applyLayerMix(i);
  }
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

bool AppCore::loadLayerTimbre(int index, const std::string& path, std::string& error) {
  if (index < 0 || index >= layerCount_) {
    error = "invalid layer";
    return false;
  }
  const std::filesystem::path file(path);
  const std::string ext = lowerExtension(file);
  auto& layer = layers_[index];

  if (ext == ".sf2") {
    int id = -1;
    const auto found = soundfonts_.find(path);
    if (found != soundfonts_.end()) {
      id = found->second;
    } else if (!synth_.loadSoundfont(path, id, error)) {
      return false;
    } else {
      soundfonts_[path] = id;
    }
    if (id < 0) {
      error = "soundfont failed to load";
      return false;
    }
    std::string presetName;
    if (!synth_.selectProgram(layer.channel, id, layer.bank, layer.program, &presetName,
                              error)) {
      return false;
    }
    // The drum pad keeps its own timbre: a layer timbre never selects a kit.
    layer.soundfontId = id;
    layer.synthLoaded = true;
    layer.wavLoaded = false;
    layer.data.name = presetName.empty() ? file.stem().string() : presetName;
  } else if (ext == ".wav") {
    if (!layer.wav.load(path, error)) {
      return false;
    }
    layer.wav.prepare(audio_.sampleRate());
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
    for (int i = 0; i < layerCount_; ++i) {
      if (!layers_[i].data.samplePath.empty()) {
        loadLayerTimbre(i, layers_[i].data.samplePath, reopenError);
      }
    }
    // prepare() recreates the synth, so the pads must be restored too, each
    // from its own timbre.
    if (!settings_.drumTimbrePath.empty()) {
      loadPadTimbreLocked(true, settings_.drumTimbrePath, reopenError);
    }
    if (!settings_.continuousTimbrePath.empty()) {
      loadPadTimbreLocked(false, settings_.continuousTimbrePath, reopenError);
    }
  }
  ready_.store(true);
  return ok;
}

// Audio is stopped by the caller. Loads a timbre for the drumpad or for the
// continuous pads on their own channels, independent of the layer timbres.
bool AppCore::loadPadTimbreLocked(bool drum, const std::string& path, std::string& error) {
  const std::filesystem::path file(path);
  const std::string ext = lowerExtension(file);
  const int channel = drum ? kDrumChannel : kContinuousChannel;
  WavPlayer& wav = drum ? drumWav_ : continuousWav_;
  bool& wavLoaded = drum ? drumWavLoaded_ : continuousWavLoaded_;
  bool& timbreLoaded = drum ? drumTimbreLoaded_ : continuousTimbreLoaded_;

  synth_.controlChange(channel, 120, 0); // all sounds off before switching
  wav.allNotesOff();
  activeContinuousNote_ = -1;

  std::string name;
  if (ext == ".sf2") {
    // Continuous pads must outlast one-shot samples, so they load a copy of
    // the soundfont whose samples loop. The drumpad keeps the original.
    std::string loadPath = path;
    if (!drum) {
      const std::filesystem::path loopDir = support_.empty()
          ? std::filesystem::temp_directory_path() / "StagEasy-loops"
          : support_ / "loops";
      const std::string looped = stag::makeLoopedSoundfont(path, loopDir);
      if (!looped.empty()) {
        loadPath = looped;
      }
    }
    int id = -1;
    const auto found = soundfonts_.find(loadPath);
    if (found != soundfonts_.end()) {
      id = found->second;
    } else if (!synth_.loadSoundfont(loadPath, id, error)) {
      return false;
    } else {
      soundfonts_[loadPath] = id;
    }
    if (drum) {
      if (!synth_.selectDrumKit(channel, id)) {
        error = "kit de bateria não encontrado em " + file.filename().string();
        return false;
      }
      drumSoundfontId_ = id;
      name = file.stem().string();
    } else {
      if (!synth_.selectProgram(channel, id, 0, 0, &name, error)) {
        return false;
      }
      continuousSoundfontId_ = id;
    }
    wavLoaded = false;
    timbreLoaded = true;
  } else if (ext == ".wav") {
    if (!wav.load(path, error)) {
      return false;
    }
    wav.prepare(audio_.sampleRate());
    wav.setLoop(!drum);
    wavLoaded = true;
    timbreLoaded = true;
    name = wav.name();
  } else {
    error = "formato não suportado: " + ext;
    return false;
  }

  {
    std::lock_guard<std::mutex> lock(statusMutex_);
    (drum ? drumTimbreName_ : continuousTimbreName_) = name;
  }
  applyPadVolume(drum);
  return true;
}

bool AppCore::loadPadTimbre(bool drum, const std::string& path, std::string& error) {
  std::lock_guard<std::recursive_mutex> control(controlMutex_);
  const double oldRate = audio_.sampleRate();
  const int oldBuffer = bufferSize_;
  ready_.store(false);
  audio_.close();

  const bool ok = loadPadTimbreLocked(drum, path, error);

  std::string reopenError;
  if (!audio_.open([this](float* l, float* r, int n) { render(l, r, n); }, oldBuffer,
                   reopenError)) {
    error = reopenError;
    return false;
  }
  if (std::abs(audio_.sampleRate() - oldRate) > 0.5) {
    synth_.prepare(audio_.sampleRate(), reopenError);
    for (int i = 0; i < layerCount_; ++i) {
      if (!layers_[i].data.samplePath.empty()) {
        loadLayerTimbre(i, layers_[i].data.samplePath, reopenError);
      }
    }
    // Restore each pad from its own timbre, including the one just loaded.
    const std::string& drumPath = drum ? path : settings_.drumTimbrePath;
    const std::string& continuousPath = drum ? settings_.continuousTimbrePath : path;
    if (!drumPath.empty()) {
      loadPadTimbreLocked(true, drumPath, reopenError);
    }
    if (!continuousPath.empty()) {
      loadPadTimbreLocked(false, continuousPath, reopenError);
    }
  }
  ready_.store(true);

  if (ok) {
    (drum ? settings_.drumTimbrePath : settings_.continuousTimbrePath) = path;
    saveSettings();
  }
  return ok;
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
  layers_[index].channel = index < 9 ? index : index + 1;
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
    for (int i = 0; i < layerCount_; ++i) {
      if (!layers_[i].data.samplePath.empty()) {
        loadLayerTimbre(i, layers_[i].data.samplePath, reopenError);
      }
    }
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

  synth_.controlChange(layers_[index].channel, 120, 0); // all sounds off
  layers_[index].wav.allNotesOff();
  for (int i = index; i < layerCount_ - 1; ++i) {
    layers_[i] = std::move(layers_[i + 1]);
  }
  layers_[layerCount_ - 1] = LayerRuntime{};
  --layerCount_;
  preset_.layers.erase(preset_.layers.begin() + index);
  preset_.layers.resize(static_cast<std::size_t>(layerCount_));

  for (int i = 0; i < layerCount_; ++i) {
    layers_[i].channel = i < 9 ? i : i + 1; // channel 9 is reserved for drums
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
    for (int i = 0; i < layerCount_; ++i) {
      if (!layers_[i].data.samplePath.empty()) {
        loadLayerTimbre(i, layers_[i].data.samplePath, reopenError);
      }
    }
    if (!settings_.drumTimbrePath.empty()) {
      loadPadTimbreLocked(true, settings_.drumTimbrePath, reopenError);
    }
    if (!settings_.continuousTimbrePath.empty()) {
      loadPadTimbreLocked(false, settings_.continuousTimbrePath, reopenError);
    }
  }
  ready_.store(true);
  return true;
}

bool AppCore::savePreset(std::string& error) {
  std::lock_guard<std::recursive_mutex> control(controlMutex_);
  preset_.id = "main";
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
  stag::PresetRepository repository(presets_);
  return repository.save(preset_, error);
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
    for (int i = 0; i < layerCount_; ++i) {
      if (!layers_[i].data.samplePath.empty()) {
        loadLayerTimbre(i, layers_[i].data.samplePath, reopenError);
      }
    }
    if (!settings_.drumTimbrePath.empty()) {
      loadPadTimbreLocked(true, settings_.drumTimbrePath, reopenError);
    }
    if (!settings_.continuousTimbrePath.empty()) {
      loadPadTimbreLocked(false, settings_.continuousTimbrePath, reopenError);
    }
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
  pendingMasterVolume_.store(std::clamp(normalized, 0.0f, 1.0f));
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
  const float synthPeak = std::max(peakOf(outL, numSamples), peakOf(outR, numSamples));
  for (int i = 0; i < layerCount_; ++i) {
    bool sounding = false;
    for (bool note : layerSounding_[static_cast<std::size_t>(i)]) {
      sounding = sounding || note;
    }
    const float target = sounding && layers_[i].audible ? 1.0f : 0.0f;
    float& env = layerEnv_[static_cast<std::size_t>(i)];
    env = target > env ? target : env * 0.9f;
    float level = synthPeak * env;
    if (layers_[i].wavLoaded) {
      if (numSamples <= static_cast<int>(meterL_.size())) {
        std::fill_n(meterL_.begin(), numSamples, 0.0f);
        std::fill_n(meterR_.begin(), numSamples, 0.0f);
        layers_[i].wav.render(meterL_.data(), meterR_.data(), numSamples);
        level = std::max(level, std::max(peakOf(meterL_.data(), numSamples),
                                        peakOf(meterR_.data(), numSamples)));
        for (int s = 0; s < numSamples; ++s) {
          outL[s] += meterL_[static_cast<std::size_t>(s)];
          outR[s] += meterR_[static_cast<std::size_t>(s)];
        }
      } else {
        layers_[i].wav.render(outL, outR, numSamples);
      }
    }
    auto& held = layerPeak_[static_cast<std::size_t>(i)];
    held.store(std::max(level, held.load(std::memory_order_relaxed) * 0.98f),
               std::memory_order_relaxed);
  }
  if (drumWavLoaded_) {
    drumWav_.render(outL, outR, numSamples);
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
      synth_.pitchBend(layers_[i].channel, (event.data2 << 7) | event.data1);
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
    if (layer.synthLoaded) {
      synth_.noteOn(layer.channel, transposed, shaped);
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
    if (layer.synthLoaded) {
      synth_.noteOff(layer.channel, transposed);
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
    if (drumWavLoaded_) {
      drumWav_.noteOn(note, velocity / 127.0f);
    } else {
      synth_.noteOn(kDrumChannel, note, velocity);
    }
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
    if (drumWavLoaded_) {
      drumWav_.noteOff(note);
    } else {
      synth_.noteOff(kDrumChannel, note);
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
  if (synth_.ready()) {
    synth_.controlChange(drum ? kDrumChannel : kContinuousChannel, 7, cc);
  }
  (drum ? drumWav_ : continuousWav_).setGain(volume);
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
      synth_.controlChange(layers_[i].channel, controller, value);
    }
    synth_.controlChange(9, controller, value);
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
        synth_.controlChange(layer.channel, 7, value);
        break;
      case stag::ParamId::Pan:
        synth_.controlChange(layer.channel, 10, value);
        break;
      case stag::ParamId::Cutoff:
        synth_.controlChange(layer.channel, 74, value);
        break;
      case stag::ParamId::Reverb:
        synth_.controlChange(layer.channel, 91, value);
        break;
      case stag::ParamId::Expression:
        synth_.controlChange(layer.channel, 11, value);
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
    if (!mapped) {
      synth_.controlChange(layer.channel, controller, value);
    }
  }
}

void AppCore::processUiCommand(const UiCommand& command) {
  switch (command.type) {
  case UiCommand::Type::NoteOn:
  case UiCommand::Type::NoteOff: {
    const int recordChannel =
        command.drum ? kDrumChannel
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
    layers_[i].wav.allNotesOff();
    layerHeld_[static_cast<std::size_t>(i)].fill(false);
    layerSounding_[static_cast<std::size_t>(i)].fill(false);
    layerEnv_[static_cast<std::size_t>(i)] = 0.0f;
  }
  drumWav_.allNotesOff();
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
  status.layersRevision = layersRevision_.load(std::memory_order_relaxed);
  {
    std::lock_guard<std::mutex> lock(recordMutex_);
    status.lastRecording = lastRecording_;
  }
  // A timbre load runs on a background thread and holds this lock; skip the
  // layer snapshot for that tick instead of blocking the UI thread.
  std::unique_lock<std::recursive_mutex> control(controlMutex_, std::try_to_lock);
  if (control.owns_lock()) {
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
      status.layers.push_back(entry);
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
    status.drumTimbre = drumTimbreName_;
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

  // 6. Pad timbre upload for the drumpad and continuous pads.
  {
    const auto wavPath = temp / "pad.wav";
    writeSineWav(wavPath);
    AppCore core;
    std::string error;
    bool ok = core.loadPadTimbreLocked(true, wavPath.string(), error) &&
              core.drumWavLoaded_ && core.drumTimbreLoaded_;
    ok = core.loadPadTimbreLocked(false, wavPath.string(), error) && ok &&
         core.continuousWavLoaded_ && core.continuousTimbreLoaded_;

    // A looping continuous WAV keeps sounding after the sample end; the
    // drumpad player stays one-shot.
    auto wavRms = [](WavPlayer& player, int seconds) {
      constexpr int kBlock = 512;
      std::array<float, kBlock> left{};
      std::array<float, kBlock> right{};
      double sum = 0.0;
      int count = 0;
      for (int done = 0; done < 48000 * seconds; done += kBlock) {
        left.fill(0.0f);
        right.fill(0.0f);
        player.render(left.data(), right.data(), kBlock);
        if (done >= 48000 * (seconds - 1)) {
          for (float value : left) {
            sum += static_cast<double>(value) * value;
            ++count;
          }
        }
      }
      return count > 0 ? std::sqrt(sum / count) : 0.0;
    };
    core.continuousWav_.noteOn(60, 1.0f);
    ok = ok && wavRms(core.continuousWav_, 2) > 0.01;
    core.continuousWav_.allNotesOff();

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
    if (!soundfont.empty() && core.synth_.prepare(48000.0, error)) {
      ok = core.loadPadTimbreLocked(true, soundfont.string(), error) && ok &&
           core.drumTimbreLoaded_ && !core.drumWavLoaded_;
      ok = core.loadPadTimbreLocked(false, soundfont.string(), error) && ok &&
           core.continuousTimbreLoaded_;

      // Monophonic: a new pad note releases the previous one.
      core.routePadNoteOn(false, 60, 100);
      core.routePadNoteOn(false, 62, 100);
      const bool monophonic = core.activeContinuousNote_ == 62;
      core.routePadNoteOff(false, 62);
      core.synth_.allNotesOff();
      if (!monophonic) {
        ok = false;
        error = "continuous pad is not monophonic";
      }
    }
    if (ok) {
      std::printf("PASS pad timbres\n");
    } else {
      std::printf("FAIL pad timbres: %s\n", error.c_str());
      ++failures;
    }
  }

  // 7. Timbre isolation: a layer timbre must not select a drum kit, and loading
  // a soundfont must not reset the program of another channel.
  if (!soundfont.empty()) {
    std::string error;
    AppCore core;
    bool ok = core.synth_.prepare(48000.0, error);
    if (ok) {
      core.layerCount_ = 1;
      core.layers_[0].channel = 0;
      ok = core.loadLayerTimbre(0, soundfont.string(), error) &&
           !core.drumTimbreLoaded_ && !core.drumWavLoaded_ &&
           core.drumSoundfontId_ < 0;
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
