#pragma once

#include <array>
#include <atomic>
#include <filesystem>
#include <map>
#include <memory>
#include <mutex>
#include <string>
#include <vector>

#include "AudioOutput.h"
#include "AuHost.h"
#include "FluidEngine.h"
#include "MidiHub.h"
#include "WavPlayer.h"
#include "core/ChartParser.hpp"
#include "core/DrumPads.hpp"
#include "core/Master.hpp"
#include "core/ParamQueue.hpp"
#include "core/SetlistService.hpp"
#include "core/Types.hpp"
#include "io/Preset.hpp"
#include "io/PresetRepository.hpp"
#include "io/SettingsStore.hpp"

// Layer parameters the UI can change while the engine runs.
enum class LayerParam : std::uint8_t {
  Enabled,
  Mute,
  Solo,
  Volume,
  Pan,
  Cutoff,
  Reverb,
  Attack,
  Velocity,
  Release,
  NoteLow,
  NoteHigh,
  VelLow,
  VelHigh,
  Transpose,
  MidiChannel,
};

bool parseLayerParam(const std::string& name, LayerParam& out);

// Read-only snapshot of one layer for the UI.
struct LayerStatus {
  std::string id;
  std::string name;
  std::string engine;
  std::string source;
  std::string color;
  bool enabled = true;
  bool mute = false;
  bool solo = false;
  float volume = 0.8f;
  float pan = 0.0f;
  float cutoff = 1.0f;
  float reverb = 0.0f;
  float attack = 0.0f;
  float velocity = 1.0f;
  float release = 0.1f;
  int noteLow = 0;
  int noteHigh = 127;
  int velLow = 1;
  int velHigh = 127;
  int transpose = 0;
  int midiChannel = -1;
  std::string reverbAuId;
  std::string reverbAuName;
  bool reverbAuBypassed = false;
};

// Owns the audio graph, MIDI input and the persistent state of the running app.
// render() is the audio thread; every ui*/midiIn method is called from another
// thread and only enqueues work.
class AppCore {
public:
  static constexpr int kMaxAuSlots = 4;

  struct AuStatus {
    std::string id;
    std::string name;
    bool bypassed = false;
  };

  struct PadStatus {
    int note = 0;
    std::string name;
    std::string path;
    bool loaded = false;
  };

  struct Status {
    double latencyMs = 0.0;
    int bufferSize = 256;
    double sampleRate = 48000.0;
    int midiSources = 0;
    std::string midiNames;
    std::string timbre;
    std::string preset;
    std::string presetId;
    std::string engine;
    std::uint64_t xruns = 0;
    float peak = 0.0f;
    bool recording = false;
    std::uint32_t recorded = 0;
    std::string lastRecording;
    std::uint64_t layersRevision = 0;
    std::vector<LayerStatus> layers;
    std::vector<stag::PluginState> plugins;
    std::vector<PadStatus> drumPads;
    std::string continuousTimbre;
    std::vector<AuStatus> auSlots;
    std::uint64_t auRevision = 0;
    float drumVolume = 1.0f;
    float continuousVolume = 1.0f;
    float masterVolume = 0.8f;
    float lowCut = 0.0f;
    bool dirty = false;
  };

  AppCore();
  ~AppCore();
  AppCore(const AppCore&) = delete;
  AppCore& operator=(const AppCore&) = delete;

  bool start(int bufferSize, std::string& error);
  void stop();

  // Audio thread.
  void render(float* outL, float* outR, int numSamples);

  // MIDI thread.
  void midiIn(const stag::MidiEvent& event);

  // UI thread: real-time safe commands.
  void uiNoteOn(int note, int velocity, bool drum, bool continuous = false);
  void uiNoteOff(int note, bool drum, bool continuous = false);
  void uiMasterVolume(float normalized);
  void uiPadVolume(bool drum, float normalized);
  void uiLowCut(float normalized);
  void uiPanic();
  void uiLayerParam(int layer, LayerParam param, float value);
  void uiPluginStates(const std::vector<stag::PluginState>& plugins);
  void uiRecordStart();
  void uiRecordStop();

  // UI thread, non real-time. Stops and reopens the stream around the change.
  bool loadTimbre(int layerIndex, const std::string& path, std::string& error);
  bool loadDrumPadTimbre(int note, const std::string& path, std::string& error);
  bool removeDrumPadTimbre(int note, std::string& error);
  bool loadContinuousTimbre(const std::string& path, std::string& error);
  bool addLayer(std::string& error);
  bool removeLayer(int index, std::string& error);
  bool savePreset(std::string& error);
  // Saves into the active setlist entry's preset. An entry without a presetId
  // gets a new id, written to the entry, before the preset is overwritten.
  bool saveActivePreset(std::string& error);
  bool saveSettings();
  // Hosted AU inserts. Structural changes stop and reopen the audio stream.
  bool addAu(const std::string& id, std::string& error);
  bool removeAu(int index, std::string& error);
  bool moveAu(int index, int delta, std::string& error);
  void setAuBypassed(int index, bool bypassed);
  void openPluginEditor(int index);
  // Per-layer reverb AU. One slot per layer, independent instances even for
  // the same AU id. Structural changes stop and reopen the audio stream.
  bool addLayerReverbAu(int layer, const std::string& id, std::string& error);
  bool removeLayerReverbAu(int layer, std::string& error);
  void setLayerReverbBypassed(int layer, bool bypassed);
  void openLayerReverbEditor(int layer);

  // Chord chart import. Parser is pure; import does file I/O, so call it off the
  // main thread. The capo is stored, never applied to key or transpose.
  struct ChartPreview {
    bool ok = false;
    std::string name;
    std::string key;
    int capo = 0;
    std::string writtenKey;
    std::vector<std::string> labels;
    int line = 0;
    std::string message;
  };

  struct ChartImport {
    bool ok = false;
    std::string name;
    int scenes = 0;
    int line = 0;
    std::string message;
  };

  struct SetlistSnapshot {
    std::size_t index = 0;
    std::uint64_t revision = 0;
    bool readOnly = false;
    std::string message;
    stag::Setlist setlist;
  };

  // Result of a setlist move. NeedsDecision means the current preset has
  // unsaved changes and the caller must ask Salvar/Descartar/Cancelar.
  enum class SetlistMove { Applied, NeedsDecision, Unchanged, Failed };
  struct SetlistMoveResult {
    SetlistMove state = SetlistMove::Unchanged;
    std::string message;
  };

  ChartPreview previewChart(const std::string& text, const std::string& fileName) const;
  ChartImport importChart(const std::string& text, const std::string& fileName);
  SetlistSnapshot setlistSnapshot() const;
  SetlistMoveResult setlistNext(bool discardChanges = false);
  SetlistMoveResult setlistPrev(bool discardChanges = false);
  SetlistMoveResult setlistGoTo(std::size_t index, bool discardChanges = false);
  // True when preset_ has content changes since the last load or save.
  bool presetDirty() const;

  // Main thread: collects a finished take and writes the MIDI file.
  bool takeFinishedRecording(std::string& path, std::string& error);
  bool recording() const { return recording_.load(std::memory_order_relaxed); }
  std::uint32_t recordedEvents() const {
    return liveRecorded_.load(std::memory_order_relaxed);
  }

  struct Levels {
    float peak = 0.0f;
    std::array<float, stag::kMaxLayers> layers{};
  };

  Status status() const;
  // Audio-thread levels, read by the UI without touching the layer snapshot.
  Levels levels() const;
  std::string timbreName() const;
  std::string presetName() const;
  std::filesystem::path supportDirectory() const { return support_; }

  static int runSelfTest();

private:
  struct LayerRuntime {
    stag::LayerData data;
    int channel = 0;
    int soundfontId = -1;
    int bank = 0;
    int program = 0;
    bool synthLoaded = false;
    bool audible = true;
    WavPlayer wav;
    bool wavLoaded = false;
    // One FluidSynth per layer: the AU needs the layer's audio alone, and the
    // shared synth mixes every layer into one stereo bus.
    std::unique_ptr<FluidEngine> synth;
    std::unique_ptr<stag::AuHost> reverbAu;
    bool reverbBypassed = false;
    // Pre-allocated in the control thread, used by render() without allocation.
    std::vector<float> layerL, layerR, wetL, wetR;
  };

  struct PadRuntime {
    int note = -1;
    int channel = -1;
    std::shared_ptr<WavPlayer> wav; // shared by path
    bool wavLoaded = false;
    int soundfontId = -1;
    bool synthLoaded = false;
    std::string path;
    std::string name;
  };

  struct LayerCommand {
    int layer = 0;
    LayerParam param = LayerParam::Volume;
    float value = 0.0f;
  };

  struct UiCommand {
    enum class Type : std::uint8_t { NoteOn, NoteOff, Master, Panic, RecordStart, RecordStop } type = Type::Panic;
    int note = 0;
    int velocity = 0;
    bool drum = false;
    bool continuous = false;
    float value = 0.0f;
    std::uint64_t timestampNanos = 0;
  };

  void routeNoteOn(int channel, int note, int velocity);
  void routeNoteOff(int channel, int note);
  void routePadNoteOn(bool drum, int note, int velocity);
  void routePadNoteOff(bool drum, int note);
  void applyPadVolume(bool drum);
  void routeControlChange(int channel, int controller, int value);
  void applyLayerMix(int index);
  void applyAllLayerMix();
  void applyPluginStates();
  bool reopenAudioLocked(int bufferSize, double oldRate, std::string& error);
  std::vector<std::size_t> auPluginIndices() const;
  void applyLayerCommand(const LayerCommand& command);
  void processMidiEvent(const stag::MidiEvent& event);
  void processUiCommand(const UiCommand& command);
  void drainQueues();
  void panic();
  void refreshStatusStrings();
  void recordEvent(const stag::MidiEvent& event);
  void finishRecording();

  static void applyLayerParam(stag::LayerData& data, LayerParam param, float value);
  static std::uint64_t nowNanos();

  bool loadInitialState(std::string& error);
  bool loadActiveSetlist(std::string& error);
  void createDefaultPreset();
  FluidEngine* ensureLayerSynth(int index, std::string& error);
  bool loadLayerTimbre(int index, const std::string& path, std::string& error);
  // (Re)loads the layer's reverb AU from its preset entry. Audio must be
  // stopped. A missing AU is reported and keeps the preset entry.
  bool reloadLayerReverbAus(std::string& error);
  bool loadContinuousTimbreLocked(const std::string& path, std::string& error);
  // Installs one pad timbre. Audio must be stopped. decoded is a WAV already
  // loaded outside the control lock, or null. persist saves the preset and
  // rolls back on failure. enforceLimits applies the 64/256 MB caps.
  bool installPadTimbreLocked(int index, const std::string& path,
                              std::shared_ptr<WavPlayer> decoded, bool persist,
                              bool enforceLimits, std::string& error);
  void loadPresetPadTimbres(std::string& error);
  // Stops every voice and releases layers, pads and AUs. Audio must be stopped.
  void releaseAllRuntimeLocked();
  // Rebuilds the AU inserts from preset_.plugins. Audio must be stopped.
  bool reloadAuSlotsLocked(std::string& error);
  // Applies a whole preset to the running core. Audio must be stopped.
  bool applyPresetLocked(const stag::Preset& preset, bool readOnly, std::string& error);
  // Loads id from disk and applies it, with a short fade around the switch.
  bool switchPreset(const std::string& id, std::string& error);
  SetlistMoveResult moveSetlist(std::size_t target, bool discardChanges);
  std::string newPresetId(const std::string& name) const;
  bool removeDrumPadTimbreLocked(int note, std::string& error);
  void releasePadResources(PadRuntime& pad);
  bool acquireSoundfont(const std::string& path, int& id, std::string& error);
  void releaseSoundfont(int id);
  std::size_t padMemoryBytesLocked() const;
  void configureSynthChannels();
  void reloadTimbresAfterPrepare();
  // Renders one held note of an SF2 into a crossfaded loop, so a continuous
  // pad keeps sounding after the instrument's one-shot samples end.
  bool buildContinuousLoop(const std::string& soundfont, std::string& error);

  static constexpr std::array<int, stag::kDrumPadCount> kPadChannels = {8, 9, 10, 11, 12, 13};
  // Legacy MIDI recording channel for drumpad hits. The pads themselves use
  // kPadChannels; channel 9 is now the Snare pad.
  static constexpr int kRecordDrumChannel = 9;
  static constexpr int kContinuousChannel = 15;
  // Upper bound of the audio block: the meter buffers already use 2048.
  static constexpr int kMaxBlockSize = 2048;
  static constexpr std::size_t kMaxPadBytes = 64u * 1024u * 1024u;
  static constexpr std::size_t kMaxPadsBytes = 256u * 1024u * 1024u;
  // Limits as members so the selftest can lower them and exercise the caps
  // with small WAVs.
  // shortcut: test-only override; the app never changes the 64/256 MB defaults.
  std::size_t maxPadBytes_ = kMaxPadBytes;
  std::size_t maxPadsBytes_ = kMaxPadsBytes;

  AudioOutput audio_;
  MidiHub midi_;
  FluidEngine synth_;
  stag::Master master_;
  std::vector<std::unique_ptr<stag::AuHost>> auSlots_;
  std::uint64_t auRevision_ = 0;
  stag::MidiQueue midiQueue_;
  stag::SpscQueue<UiCommand, 256> uiQueue_;
  stag::SpscQueue<LayerCommand, 256> layerQueue_;

  std::array<LayerRuntime, stag::kMaxLayers> layers_{};
  int layerCount_ = 0;
  stag::Preset preset_;
  // Last preset loaded from or written to disk, for the unsaved-changes check.
  stag::Preset savedPreset_;
  bool presetReadOnly_ = false;
  std::map<std::string, int> soundfonts_;
  std::map<int, std::size_t> soundfontRefs_;
  std::array<PadRuntime, stag::kDrumPadCount> drumPads_{};
  std::map<std::string, std::shared_ptr<WavPlayer>> padWavPlayers_;
  std::map<std::string, std::size_t> padWavRefs_;
  int continuousSoundfontId_ = -1;
  WavPlayer continuousWav_;
  bool continuousWavLoaded_ = false;
  bool continuousTimbreLoaded_ = false;
  // The continuous pad currently held, so the section stays monophonic even if
  // the UI sends overlapping notes.
  int activeContinuousNote_ = -1;

  std::filesystem::path support_;
  std::filesystem::path samples_;
  std::filesystem::path presets_;
  std::filesystem::path setlists_;
  stag::SetlistService setlistService_;
  bool setlistReadOnly_ = false;
  std::uint64_t setlistRevision_ = 1;
  std::string setlistMessage_;
  stag::Settings settings_;
  int bufferSize_ = 256;
  bool started_ = false;
  std::atomic<bool> ready_{false};
  std::atomic<float> pendingMasterVolume_{-1.0f};
  std::atomic<float> masterVolume_{0.8f};
  std::atomic<float> pendingLowCut_{-1.0f};
  std::atomic<float> drumVolume_{1.0f};
  std::atomic<float> continuousVolume_{1.0f};
  float appliedDrumVolume_ = -1.0f;
  float appliedContinuousVolume_ = -1.0f;
  float lowCut_ = 0.0f;
  float lowCutX1_[2] = {0.0f, 0.0f};
  float lowCutY1_[2] = {0.0f, 0.0f};
  std::atomic<float> peak_{0.0f};
  std::array<std::atomic<float>, stag::kMaxLayers> layerPeak_{};
  // Notes per layer, audio thread only: held by the key, sounding through the
  // key or the sustain pedal. They gate the synth meter so it stays still when
  // nothing is played.
  std::array<std::array<bool, 128>, stag::kMaxLayers> layerHeld_{};
  std::array<std::array<bool, 128>, stag::kMaxLayers> layerSounding_{};
  std::array<float, stag::kMaxLayers> layerEnv_{};
  bool sustainDown_ = false;
  std::array<float, 2048> meterL_{};
  std::array<float, 2048> meterR_{};

  // MIDI recording: the audio thread is the only writer of the event buffer.
  static constexpr std::uint32_t kMaxRecordedEvents = 1u << 18;
  std::array<stag::MidiEvent, kMaxRecordedEvents> recorded_{};
  std::uint32_t recordedCount_ = 0;
  bool recordOverflow_ = false;
  std::atomic<bool> recording_{false};
  std::atomic<std::uint32_t> liveRecorded_{0};
  std::atomic<std::uint32_t> recordReadyCount_{0};
  std::atomic<bool> recordDone_{false};
  std::atomic<std::uint64_t> layersRevision_{1};
  // Short fade around a preset switch: 0 is silent, 1 is full volume.
  std::atomic<float> fadeTarget_{1.0f};
  float fadeGain_ = 1.0f;
  mutable std::mutex recordMutex_;
  std::string lastRecording_;

  mutable std::mutex statusMutex_;
  mutable std::recursive_mutex controlMutex_;
  std::string timbreName_;
  std::string presetName_;
  std::string presetId_;
  std::string continuousTimbreName_;
};
