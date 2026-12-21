#include <json-c/json.h>

#include <fstream>
#include <sstream>

#include "harness.hpp"
#include "core/DrumPads.hpp"
#include "core/ReverbMix.hpp"
#include "core/SetlistService.hpp"
#include "io/Json.hpp"
#include "io/MidiFile.hpp"
#include "io/Migrations.hpp"
#include "io/Preset.hpp"
#include "io/PresetRepository.hpp"
#include "io/Setlist.hpp"
#include "io/SetlistRepository.hpp"
#include "io/SettingsStore.hpp"

namespace stag::test {

namespace {

void writeFile(const std::filesystem::path& path, const std::string& text) {
  std::ofstream file(path, std::ios::binary);
  file << text;
}

std::string readFile(const std::filesystem::path& path) {
  std::ifstream file(path, std::ios::binary);
  std::ostringstream stream;
  stream << file.rdbuf();
  return stream.str();
}

int countPrefix(const std::filesystem::path& dir, const std::string& prefix) {
  int count = 0;
  for (const auto& entry : std::filesystem::directory_iterator(dir)) {
    if (entry.path().filename().string().rfind(prefix, 0) == 0) {
      ++count;
    }
  }
  return count;
}

Preset samplePreset() {
  Preset preset;
  preset.id = "p1";
  preset.name = "Show";
  preset.bank = "A";
  preset.bpm = 90.0;
  preset.masterVolume = 0.7f;
  preset.masterReverb = 0.3f;
  preset.plugins[0].params[0] = 0.9f;
  preset.plugins[1].enabled = true;
  preset.plugins[2].state = "c3RhdGU=";
  for (int i = 0; i < 2; ++i) {
    LayerData layer;
    layer.id = "layer-" + std::to_string(i);
    layer.name = "Layer " + std::to_string(i);
    layer.samplePath = "Samples/piano.sf2";
    layer.volume = 0.5f + 0.1f * static_cast<float>(i);
    layer.pan = -0.5f + static_cast<float>(i);
    layer.ccMap.push_back(CcMapEntry{74 + i, ParamId::Cutoff});
    if (i == 0) {
      layer.reverbAu = PluginState{"au:aaaa:bbbb:cccc", "Valhalla", true, {0.4f}, "c3RhdGU="};
    }
    preset.layers.push_back(layer);
  }
  return preset;
}

void testPresetJson() {
  begin("Preset JSON: 8-layer round-trip and unknown fields");
  Preset preset = samplePreset();
  while (preset.layers.size() < static_cast<std::size_t>(kMaxLayers)) {
    LayerData layer;
    layer.id = "layer-" + std::to_string(preset.layers.size());
    layer.name = "Layer " + std::to_string(preset.layers.size());
    preset.layers.push_back(layer);
  }
  preset.extras.emplace_back("futureField", "{\"x\":1}");
  preset.layers[0].extras.emplace_back("layerFuture", "true");

  json::Owned root(presetToJson(preset));
  std::vector<std::string> warnings;
  Preset loaded;
  CHECK(presetFromJson(root.get(), loaded, warnings));
  CHECK(warnings.empty());
  CHECK(loaded.layers.size() == static_cast<std::size_t>(kMaxLayers));
  CHECK(loaded.name == "Show");
  CHECK_NEAR(loaded.bpm, 90.0, 1e-9);
  CHECK(loaded.layers[0].ccMap.size() == 1);
  CHECK(loaded.layers[0].ccMap[0].cc == 74);
  CHECK(loaded.layers[0].ccMap[0].target == ParamId::Cutoff);
  CHECK_NEAR(loaded.layers[1].pan, 0.5f, 1e-6);
  CHECK(loaded.plugins.size() == 3);
  CHECK(loaded.plugins[0].id == "eq");
  CHECK_NEAR(loaded.plugins[0].params[0], 0.9f, 1e-6);
  CHECK(loaded.plugins[1].enabled);
  CHECK(loaded.plugins[2].state == "c3RhdGU=");
  CHECK(loaded.layers[0].reverbAu.id == "au:aaaa:bbbb:cccc");
  CHECK(loaded.layers[0].reverbAu.name == "Valhalla");
  CHECK(loaded.layers[0].reverbAu.params.size() == 1);
  CHECK(loaded.layers[0].reverbAu.state == "c3RhdGU=");
  CHECK(loaded.layers[1].reverbAu.id.empty());

  json::Owned again(presetToJson(loaded));
  const std::string text = json_object_to_json_string_ext(again.get(), JSON_C_TO_STRING_PLAIN);
  CHECK(text.find("futureField") != std::string::npos);
  CHECK(text.find("layerFuture") != std::string::npos);

  // More than 8 layers: truncate with a warning.
  json_object* ninth = json_object_array_get_idx(json::get(root.get(), "layers"), 0);
  json_object_array_add(json::get(root.get(), "layers"), json_object_get(ninth));
  Preset truncated;
  std::vector<std::string> moreWarnings;
  CHECK(presetFromJson(root.get(), truncated, moreWarnings));
  CHECK(truncated.layers.size() == static_cast<std::size_t>(kMaxLayers));
  CHECK(!moreWarnings.empty());

  // Invalid values fall back to defaults with a warning.
  json::Owned invalidRoot(json_tokener_parse(
      "{\"version\":1,\"masterVolume\":5,\"layers\":[{\"volume\":-2,\"noteLow\":300}]}"));
  Preset invalid;
  std::vector<std::string> invalidWarnings;
  CHECK(presetFromJson(invalidRoot.get(), invalid, invalidWarnings));
  CHECK_NEAR(invalid.masterVolume, 1.0f, 1e-6);
  CHECK_NEAR(invalid.layers[0].volume, 0.0f, 1e-6);
  CHECK(invalid.layers[0].noteLow == 127);
  CHECK(invalidWarnings.size() >= 3);
}

void testMigrations() {
  begin("Migrations: v0 to current, v1 to current and future version");
  json::Owned root(json_tokener_parse("{\"version\":0,\"name\":\"old\"}"));
  std::string error;
  CHECK(migrateToCurrent(root.get(), error));
  CHECK(documentVersion(root.get()) == kPresetVersion);
  CHECK(json::has(root.get(), "layers"));
  CHECK_NEAR(json::getDouble(root.get(), "masterVolume", 0.0), 0.8, 1e-9);

  json::Owned v1(json_tokener_parse("{\"version\":1,\"name\":\"v1\"}"));
  CHECK(migrateToCurrent(v1.get(), error));
  CHECK(documentVersion(v1.get()) == kPresetVersion);

  Preset migrated;
  std::vector<std::string> warnings;
  CHECK(presetFromJson(v1.get(), migrated, warnings));
  CHECK(migrated.plugins.size() == 3);
  CHECK(migrated.plugins[0].id == "eq");

  json::Owned future(json_tokener_parse("{\"version\":99}"));
  CHECK(!migrateToCurrent(future.get(), error));
  CHECK(error.find("future") != std::string::npos);
  CHECK(documentVersion(future.get()) == 99);

  // v2 -> v3 only bumps the version: drumPads stays absent so AppCore can seed
  // it once from the legacy global timbre.
  json::Owned v2(json_tokener_parse("{\"version\":2,\"name\":\"v2\"}"));
  CHECK(migrateToCurrent(v2.get(), error));
  CHECK(documentVersion(v2.get()) == 3);
  CHECK(!json::has(v2.get(), "drumPads"));
  Preset seeded;
  std::vector<std::string> seedWarnings;
  CHECK(presetFromJson(v2.get(), seeded, seedWarnings));
  CHECK(!seeded.drumPadsSpecified);
}

void testDrumPads() {
  begin("DrumPads: fixed notes and preset JSON");
  CHECK(kDrumPadNotes.size() == static_cast<std::size_t>(kDrumPadCount));
  CHECK(drumPadIndex(36) == 0);
  CHECK(drumPadIndex(38) == 1);
  CHECK(drumPadIndex(39) == 2);
  CHECK(drumPadIndex(42) == 3);
  CHECK(drumPadIndex(46) == 4);
  CHECK(drumPadIndex(69) == 5);
  CHECK(drumPadIndex(37) == -1);
  CHECK(std::string(drumPadName(69)) == "Perc");
  CHECK(std::string(drumPadName(37)) == "Pad");

  Preset preset;
  preset.drumPads.push_back(PadTimbre{36, "/tmp/kick.wav", {{"futurePad", "true"}}});
  preset.drumPads.push_back(PadTimbre{38, "/tmp/snare.sf2", {}});
  preset.drumPadsSpecified = true;
  json::Owned root(presetToJson(preset));
  CHECK(json::has(root.get(), "drumPads"));
  std::vector<std::string> warnings;
  Preset loaded;
  CHECK(presetFromJson(root.get(), loaded, warnings));
  CHECK(warnings.empty());
  CHECK(loaded.drumPadsSpecified);
  CHECK(loaded.drumPads.size() == 2);
  CHECK(loaded.drumPads[0].note == 36);
  CHECK(loaded.drumPads[0].path == "/tmp/kick.wav");
  CHECK(loaded.drumPads[0].extras.size() == 1);
  CHECK(loaded.drumPads[1].note == 38);

  // Absent key: unspecified, so the migration may seed. Explicit []: specified.
  json::Owned old(json_tokener_parse("{\"version\":2}"));
  Preset oldPreset;
  CHECK(presetFromJson(old.get(), oldPreset, warnings));
  CHECK(!oldPreset.drumPadsSpecified);
  json::Owned empty(json_tokener_parse("{\"version\":3,\"drumPads\":[]}"));
  Preset emptyPreset;
  CHECK(presetFromJson(empty.get(), emptyPreset, warnings));
  CHECK(emptyPreset.drumPadsSpecified);
  CHECK(emptyPreset.drumPads.empty());

  // Invalid notes and empty paths are dropped; a duplicate keeps the last one.
  json::Owned messy(json_tokener_parse(
      "{\"version\":3,\"drumPads\":[{\"note\":36,\"path\":\"a.wav\"},"
      "{\"note\":36,\"path\":\"b.wav\"},{\"note\":37,\"path\":\"c.wav\"},"
      "{\"note\":38,\"path\":\"\"}]}"));
  Preset messyPreset;
  std::vector<std::string> messyWarnings;
  CHECK(presetFromJson(messy.get(), messyPreset, messyWarnings));
  CHECK(messyPreset.drumPads.size() == 1);
  CHECK(messyPreset.drumPads[0].path == "b.wav");
  CHECK(messyWarnings.size() >= 3);

  // Never more than six pads: a seventh entry can only repeat a note.
  std::string many = "{\"version\":3,\"drumPads\":[";
  const int cycle[kDrumPadCount + 1] = {36, 38, 39, 42, 46, 69, 36};
  for (int i = 0; i < kDrumPadCount + 1; ++i) {
    if (i > 0) {
      many += ",";
    }
    many += "{\"note\":" + std::to_string(cycle[i]) + ",\"path\":\"p" +
            std::to_string(i) + ".wav\"}";
  }
  many += "]}";
  json::Owned manyRoot(json_tokener_parse(many.c_str()));
  Preset manyPreset;
  std::vector<std::string> manyWarnings;
  CHECK(presetFromJson(manyRoot.get(), manyPreset, manyWarnings));
  CHECK(manyPreset.drumPads.size() == static_cast<std::size_t>(kDrumPadCount));
  CHECK(!manyWarnings.empty());
}

void testRepository() {
  begin("PresetRepository: save/load, corrupt and future documents");
  const std::filesystem::path dir = tempDir("repository");
  PresetRepository repository(dir);
  Preset preset = samplePreset();
  std::string error;
  CHECK(repository.save(preset, error));
  CHECK(std::filesystem::exists(repository.pathFor("p1")));

  PresetLoadResult loaded = repository.load("p1");
  CHECK(loaded.status == LoadStatus::Ok);
  CHECK(loaded.preset.name == "Show");
  CHECK(loaded.preset.layers.size() == 2);
  CHECK(repository.listIds().size() == 1);
  int tempFiles = 0;
  for (const auto& entry : std::filesystem::directory_iterator(dir)) {
    if (entry.path().filename().string().find(".tmp-") != std::string::npos) {
      ++tempFiles;
    }
  }
  CHECK(tempFiles == 0);

  // Corrupt JSON: backup, warning, never overwritten.
  writeFile(repository.pathFor("p1"), "{not json");
  const std::string corruptBefore = readFile(repository.pathFor("p1"));
  PresetLoadResult corrupt = repository.load("p1");
  CHECK(corrupt.status == LoadStatus::Corrupt);
  CHECK(!corrupt.message.empty());
  CHECK(countPrefix(dir, "p1.json.corrupt-") == 1);
  CHECK(!repository.save(preset, error));
  CHECK(readFile(repository.pathFor("p1")) == corruptBefore);

  // Future version: read-only, never overwritten.
  writeFile(repository.pathFor("p2"), "{\"version\":99,\"name\":\"future\"}");
  const std::string futureBefore = readFile(repository.pathFor("p2"));
  PresetLoadResult future = repository.load("p2");
  CHECK(future.status == LoadStatus::ReadOnly);
  CHECK(future.preset.version == 99);
  CHECK(future.message.find("read-only") != std::string::npos);
  Preset p2 = preset;
  p2.id = "p2";
  CHECK(!repository.save(p2, error));
  CHECK(readFile(repository.pathFor("p2")) == futureBefore);

  // Missing and invalid ids.
  CHECK(repository.load("nope").status == LoadStatus::Missing);
  CHECK(repository.load("../escape").status == LoadStatus::Corrupt);

  // Old version is migrated in memory on load.
  writeFile(repository.pathFor("p3"), "{\"version\":0,\"id\":\"p3\",\"name\":\"old\"}");
  PresetLoadResult migrated = repository.load("p3");
  CHECK(migrated.status == LoadStatus::Ok);
  CHECK(migrated.preset.version == kPresetVersion);
  CHECK(migrated.message.find("migrated") != std::string::npos);

  std::filesystem::remove_all(dir);
}

Setlist sampleSetlist() {
  Setlist list;
  list.id = "set-1";
  list.name = "Domingo";
  SetlistEntry entry;
  entry.presetId = "main";
  entry.name = "Seja exaltado";
  entry.scene = "Verso 1";
  entry.key = "F";
  entry.capo = 1;
  entry.writtenKey = "E";
  SetlistScene first;
  first.label = "Verso 1";
  first.chart = {"A - E", "A - C#m - B"};
  SetlistScene second;
  second.label = "Refrão";
  second.chart = {"A - E"};
  entry.scenes = {first, second};
  entry.extras.emplace_back("futureEntry", "{\"x\":1}");
  first.extras.emplace_back("futureScene", "true");
  entry.scenes[0] = first;
  list.entries.push_back(entry);
  list.extras.emplace_back("futureRoot", "[1,2]");
  return list;
}

void testSetlistJson() {
  begin("Setlist JSON: scenes, capo, writtenKey and extras round-trip");
  Setlist list = sampleSetlist();
  json::Owned root(setlistToJson(list));
  std::vector<std::string> warnings;
  Setlist loaded;
  CHECK(setlistFromJson(root.get(), loaded, warnings));
  CHECK(warnings.empty());
  CHECK(loaded.entries.size() == 1);
  CHECK(loaded.entries[0].key == "F");
  CHECK(loaded.entries[0].capo == 1);
  CHECK(loaded.entries[0].writtenKey == "E");
  CHECK(loaded.entries[0].scenes.size() == 2);
  CHECK(loaded.entries[0].scenes[0].chart.size() == 2);
  CHECK(loaded.entries[0].scenes[0].chart[1] == "A - C#m - B");

  json::Owned again(setlistToJson(loaded));
  const std::string text = json_object_to_json_string_ext(again.get(), JSON_C_TO_STRING_PLAIN);
  CHECK(text.find("futureRoot") != std::string::npos);
  CHECK(text.find("futureEntry") != std::string::npos);
  CHECK(text.find("futureScene") != std::string::npos);

  // Legacy entry without scenes opens with one synthesized scene.
  json::Owned legacy(json_tokener_parse(
      "{\"version\":1,\"id\":\"legacy\",\"entries\":[{\"scene\":\"Verso 1\",\"name\":\"Old\"}]}"));
  Setlist old;
  CHECK(setlistFromJson(legacy.get(), old, warnings));
  CHECK(old.entries[0].scenes.empty());
  normalizeSetlist(old);
  CHECK(old.entries[0].scenes.size() == 1);
  CHECK(old.entries[0].scenes[0].label == "Verso 1");
}

void testSetlistRepository() {
  begin("SetlistRepository: save/load, corrupt backup and future version");
  const std::filesystem::path dir = tempDir("setlist-repository");
  SetlistRepository repository(dir);
  Setlist list = sampleSetlist();
  std::string error;
  CHECK(repository.save(list, error));
  CHECK(std::filesystem::exists(repository.pathFor("set-1")));
  const SetlistLoadResult loaded = repository.load("set-1");
  CHECK(loaded.status == SetlistLoadStatus::Ok);
  CHECK(loaded.setlist.entries.size() == 1);
  CHECK(loaded.setlist.entries[0].scenes.size() == 2);
  CHECK(repository.listIds().size() == 1);

  writeFile(repository.pathFor("set-1"), "{not json");
  const std::string corruptBefore = readFile(repository.pathFor("set-1"));
  const SetlistLoadResult corrupt = repository.load("set-1");
  CHECK(corrupt.status == SetlistLoadStatus::Corrupt);
  CHECK(!corrupt.setlist.id.empty());
  CHECK(corrupt.setlist.id != "set-1");
  CHECK(countPrefix(dir, "set-1.json.corrupt-") == 1);
  CHECK(!repository.save(list, error));
  CHECK(readFile(repository.pathFor("set-1")) == corruptBefore);

  writeFile(repository.pathFor("future"), "{\"version\":99,\"id\":\"future\",\"entries\":[]}");
  const std::string futureBefore = readFile(repository.pathFor("future"));
  Setlist future = list;
  future.id = "future";
  const SetlistLoadResult readOnly = repository.load("future");
  CHECK(readOnly.status == SetlistLoadStatus::ReadOnly);
  CHECK(readOnly.setlist.version == 99);
  CHECK(!repository.save(future, error));
  CHECK(readFile(repository.pathFor("future")) == futureBefore);

  // A song over 16 scenes opens read-only, never rewritten.
  Setlist tooMany = sampleSetlist();
  tooMany.id = "too-many";
  tooMany.entries[0].scenes.resize(static_cast<std::size_t>(kMaxScenesPerSong) + 1);
  CHECK(repository.save(tooMany, error));
  const SetlistLoadResult scenes = repository.load("too-many");
  CHECK(scenes.status == SetlistLoadStatus::ReadOnly);
  CHECK(!scenes.message.empty());

  std::filesystem::remove_all(dir);
}

void testSettings() {
  begin("SettingsStore: round-trip and validation");
  const std::filesystem::path dir = tempDir("settings");
  const std::filesystem::path file = dir / "settings.json";
  SettingsStore store(file);

  Settings settings;
  settings.audioDeviceId = "dev-1";
  settings.sampleRate = 48000.0;
  settings.bufferSize = 512;
  settings.midiInputId = "midi-1";
  settings.footswitchNext = 80;
  settings.footswitchPrev = 81;
  settings.samplesPath = "/tmp/samples";
  settings.setlistId = "set-42";
  settings.drumTimbrePath = "/tmp/kits/drums.sf2";
  settings.continuousTimbrePath = "/tmp/pads/strings.wav";
  settings.drumVolume = 0.35f;
  settings.continuousVolume = 0.7f;
  std::string error;
  CHECK(store.save(settings, error));

  std::string warning;
  const Settings loaded = store.load(&warning);
  CHECK(warning.empty());
  CHECK(loaded.audioDeviceId == "dev-1");
  CHECK_NEAR(loaded.sampleRate, 48000.0, 1e-9);
  CHECK(loaded.bufferSize == 512);
  CHECK(loaded.footswitchNext == 80);
  CHECK(loaded.setlistId == "set-42");
  CHECK(loaded.drumTimbrePath == "/tmp/kits/drums.sf2");
  CHECK(loaded.continuousTimbrePath == "/tmp/pads/strings.wav");
  CHECK_NEAR(loaded.drumVolume, 0.35f, 1e-6);
  CHECK_NEAR(loaded.continuousVolume, 0.7f, 1e-6);

  writeFile(file, "{\"version\":1,\"audio\":{\"bufferSize\":999,\"sampleRate\":123}}");
  const Settings invalid = store.load(&warning);
  CHECK(!warning.empty());
  CHECK(invalid.bufferSize == 256);
  CHECK_NEAR(invalid.sampleRate, 44100.0, 1e-9);

  writeFile(file, "{\"version\":1,\"pads\":{\"drumVolume\":2,\"continuousVolume\":-1}}");
  const Settings invalidPads = store.load(&warning);
  CHECK(!warning.empty());
  CHECK_NEAR(invalidPads.drumVolume, 1.0f, 1e-6);
  CHECK_NEAR(invalidPads.continuousVolume, 1.0f, 1e-6);

  Settings bad = settings;
  bad.bufferSize = 100;
  CHECK(!store.save(bad, error));

  bad = settings;
  bad.drumVolume = 2.0f;
  CHECK(!store.save(bad, error));

  writeFile(file, "not json");
  const Settings fallback = store.load(&warning);
  CHECK(!warning.empty());
  CHECK(fallback.bufferSize == 256);

  std::filesystem::remove_all(dir);
}

bool containsBytes(const std::string& data, std::initializer_list<unsigned char> needle) {
  std::string bytes;
  for (unsigned char byte : needle) {
    bytes.push_back(static_cast<char>(byte));
  }
  return data.find(bytes) != std::string::npos;
}

void testPresetRuntimeHelpers() {
  begin("Preset runtime: entry preset id, dirty rule and save target");

  SetlistEntry entry;
  CHECK(entryNeedsPresetId(entry));
  CHECK(presetIdFor(entry) == "main");
  entry.presetId = "song-a";
  CHECK(!entryNeedsPresetId(entry));
  CHECK(presetIdFor(entry) == "song-a");

  Preset saved = samplePreset();
  Preset current = saved;
  CHECK(!presetNeedsSave(saved, current));
  current.masterVolume = 0.1f;
  CHECK(!presetNeedsSave(saved, current)); // volume does not count
  current.plugins.push_back(PluginState{"extra", "Extra", true, {}, ""});
  CHECK(!presetNeedsSave(saved, current)); // effect count does not count
  current = saved;
  std::swap(current.plugins[0], current.plugins[2]);
  CHECK(!presetNeedsSave(saved, current)); // order does not count
  current = saved;
  current.plugins.erase(current.plugins.begin() + 1);
  CHECK(!presetNeedsSave(saved, current)); // removing from the middle does not count
  current = saved;
  current.plugins[0].params[0] = 0.1f;
  CHECK(presetNeedsSave(saved, current)); // an effect parameter does
  current = saved;
  current.layers[0].pan = 0.25f;
  CHECK(presetNeedsSave(saved, current));
  current = saved;
  current.drumPads.push_back(PadTimbre{36, "Samples/kick.wav", {}});
  CHECK(presetNeedsSave(saved, current));
  current = saved;
  current.masterReverb = 0.9f;
  CHECK(presetNeedsSave(saved, current));
  current = saved;
  current.layers[0].reverbAu.enabled = false;
  CHECK(presetNeedsSave(saved, current)); // a layer AU change does
  current = saved;
  current.layers[0].reverbAu.state = "b3V0cm8=";
  CHECK(presetNeedsSave(saved, current));

  const std::filesystem::path dir = tempDir("preset-target");
  PresetRepository repository(dir);
  Preset target = samplePreset();
  target.id = "song-a";
  std::string error;
  CHECK(repository.save(target, error));
  CHECK(std::filesystem::exists(repository.pathFor("song-a")));
  CHECK(!std::filesystem::exists(repository.pathFor("main")));
  const PresetLoadResult loaded = repository.load("song-a");
  CHECK(loaded.status == LoadStatus::Ok);
  CHECK(loaded.preset.id == "song-a");
  std::filesystem::remove_all(dir);
}

void testReverbMix() {
  begin("Layer reverb mix: dry/wet is linear");
  CHECK_NEAR(wetDryGain(0.0f).dry, 1.0f, 1e-6);
  CHECK_NEAR(wetDryGain(0.0f).wet, 0.0f, 1e-6);
  CHECK_NEAR(wetDryGain(1.0f).dry, 0.0f, 1e-6);
  CHECK_NEAR(wetDryGain(1.0f).wet, 1.0f, 1e-6);
  CHECK_NEAR(wetDryGain(0.5f).dry, 0.5f, 1e-6);
  CHECK_NEAR(wetDryGain(0.5f).wet, 0.5f, 1e-6);
  CHECK_NEAR(wetDryGain(-1.0f).wet, 0.0f, 1e-6); // clamped
  CHECK_NEAR(wetDryGain(2.0f).wet, 1.0f, 1e-6);
}

void testMidiFile() {  begin("MIDI file: header, tempo and delta ticks");
  const std::filesystem::path dir = tempDir("midi");
  std::vector<MidiEvent> events;
  events.push_back({0, 0x90, 60, 100});
  events.push_back({500'000'000, 0x80, 60, 0});
  events.push_back({1'000'000'000, 0xB0, 7, 64});
  events.push_back({1'500'000'000, 0x90, 64, 90});
  events.push_back({2'000'000'000, 0x80, 64, 0});
  std::string error;
  CHECK(writeMidiFile(dir / "take.mid", events, 120.0, error));
  const std::string bytes = readFile(dir / "take.mid");
  CHECK(bytes.rfind("MThd", 0) == 0);
  CHECK(bytes.find("MTrk") == 14);
  CHECK(containsBytes(bytes, {0xFF, 0x51, 0x03, 0x07, 0xA1, 0x20})); // 120 BPM
  CHECK(containsBytes(bytes, {0x00, 0x90, 0x3C, 0x64}));             // t=0
  CHECK(containsBytes(bytes, {0x83, 0x60, 0x80, 0x3C, 0x00}));       // 480 ticks
  CHECK(containsBytes(bytes, {0x83, 0x60, 0xB0, 0x07, 0x40}));       // 960 ticks
  CHECK(containsBytes(bytes, {0xFF, 0x2F, 0x00}));
  CHECK(bytes.rfind(std::string("\x00\xFF\x2F\x00", 4)) == bytes.size() - 4);

  // A single event still produces a playable file, and bad tempo is rejected.
  CHECK(writeMidiFile(dir / "one.mid", {{0, 0x90, 60, 1}}, 90.0, error));
  CHECK(!writeMidiFile(dir / "bad.mid", events, 0.0, error));
  std::filesystem::remove_all(dir);
}

} // namespace

void runIoTests() {
  testPresetJson();
  testMigrations();
  testDrumPads();
  testRepository();
  testSetlistJson();
  testSetlistRepository();
  testSettings();
  testPresetRuntimeHelpers();
  testReverbMix();
  testMidiFile();
}

} // namespace stag::test
