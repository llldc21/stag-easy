#include <thread>
#include <vector>

#include "TestEngine.hpp"
#include "core/CcLearn.hpp"
#include "core/Layer.hpp"
#include "core/Master.hpp"
#include "core/Mixer.hpp"
#include "core/ParamQueue.hpp"
#include "core/SetlistService.hpp"
#include "harness.hpp"

namespace stag::test {

namespace {

double energy(const std::vector<float>& buffer) {
  double sum = 0.0;
  for (float sample : buffer) {
    sum += static_cast<double>(sample) * sample;
  }
  return sum;
}

void testParamQueue() {
  begin("ParamQueue: FIFO and bounds");
  SpscQueue<int, 4> queue; // usable capacity 3
  int value = 0;
  CHECK(queue.empty());
  CHECK(queue.push(1));
  CHECK(queue.push(2));
  CHECK(queue.push(3));
  CHECK(!queue.push(4));
  CHECK(queue.pop(value) && value == 1);
  CHECK(queue.push(4));
  CHECK(queue.pop(value) && value == 2);
  CHECK(queue.pop(value) && value == 3);
  CHECK(queue.pop(value) && value == 4);
  CHECK(!queue.pop(value));

  begin("ParamQueue: single producer, single consumer");
  SpscQueue<int, 1024> shared;
  constexpr int kCount = 100000;
  std::thread producer([&shared] {
    for (int i = 0; i < kCount;) {
      if (shared.push(i)) {
        ++i;
      }
    }
  });
  long long sum = 0;
  int received = 0;
  while (received < kCount) {
    int item = 0;
    if (shared.pop(item)) {
      sum += item;
      ++received;
    }
  }
  producer.join();
  CHECK(received == kCount);
  CHECK(sum == static_cast<long long>(kCount) * (kCount - 1) / 2);
}

void testLayer() {
  begin("Layer: channel, range, transpose and mute/solo");
  TestEngine engine;
  engine.prepare(48000, 64);
  Layer layer(1, &engine);
  layer.prepare(64);
  layer.setChannel(2);
  layer.setNoteRange(40, 80);
  layer.setTranspose(12);
  layer.noteOn(1, 60, 1.0f); // wrong channel
  CHECK(engine.lastNoteOn == -1);
  layer.noteOn(2, 60, 1.0f);
  CHECK(engine.lastNoteOn == 72);
  layer.noteOn(2, 90, 1.0f); // 102 after transpose, out of range
  CHECK(engine.lastNoteOn == 72);

  layer.setMute(true);
  CHECK(!layer.audible(false));
  layer.setSolo(true);
  CHECK(!layer.audible(true)); // mute wins over solo
  layer.setMute(false);
  CHECK(layer.audible(true));
}

void testMixer() {
  begin("Mixer: sums layers and honors solo");
  TestEngine e1;
  TestEngine e2;
  e1.prepare(48000, 64);
  e2.prepare(48000, 64);
  e1.gain = 0.2f;
  e2.gain = 0.2f;
  Layer l1(1, &e1);
  Layer l2(2, &e2);
  Mixer mixer;
  CHECK(mixer.addLayer(&l1));
  CHECK(mixer.addLayer(&l2));
  mixer.prepare(64);
  l1.noteOn(0, 60, 1.0f);
  l2.noteOn(0, 67, 1.0f);

  std::vector<float> bothL(64), bothR(64);
  mixer.render(bothL.data(), bothR.data(), 64);
  CHECK(energy(bothL) > 0.0);

  l1.setSolo(true);
  std::vector<float> soloL(64), soloR(64);
  mixer.render(soloL.data(), soloR.data(), 64);
  CHECK(energy(soloL) > 0.0);
  CHECK(energy(soloL) < energy(bothL));

  l1.setSolo(false);
  l2.setMute(true);
  std::vector<float> mutedL(64), mutedR(64);
  mixer.render(mutedL.data(), mutedR.data(), 64);
  CHECK(energy(mutedL) > 0.0);
  CHECK(energy(mutedL) < energy(bothL));
}

void testMaster() {
  begin("Master: limiter ceiling and reverb tail");
  Master master;
  master.prepare(48000, 64);
  master.setVolume(1.0f);
  master.setReverbSend(0.0f);
  std::vector<float> hotL(512, 2.0f);
  std::vector<float> hotR(512, -2.0f);
  master.render(hotL.data(), hotR.data(), 512);
  float peak = 0.0f;
  for (int i = 0; i < 512; ++i) {
    peak = std::max({peak, std::abs(hotL[i]), std::abs(hotR[i])});
    CHECK(std::isfinite(hotL[i]));
  }
  CHECK(peak <= 1.0f);
  CHECK(master.lastPeakL() <= 1.0f);

  Master reverb;
  reverb.prepare(48000, 64);
  reverb.setVolume(1.0f);
  reverb.setReverbSend(0.8f);
  std::vector<float> impulseL(64, 0.0f);
  std::vector<float> impulseR(64, 0.0f);
  impulseL[0] = 1.0f;
  impulseR[0] = 1.0f;
  reverb.render(impulseL.data(), impulseR.data(), 64);
  std::vector<float> tailL(2048, 0.0f);
  std::vector<float> tailR(2048, 0.0f);
  reverb.render(tailL.data(), tailR.data(), 2048);
  CHECK(energy(tailL) > 0.0);
}

void testMasterFx() {
  begin("Master: EQ, compressor and limiter parameters");
  constexpr int kSize = 4096;
  std::vector<float> tone(kSize);
  for (int i = 0; i < kSize; ++i) {
    tone[static_cast<std::size_t>(i)] =
        0.25f * std::sin(2.0f * 3.14159265f * 100.0f * static_cast<float>(i) / 48000.0f);
  }
  const auto render = [&](Master& master) {
    std::vector<float> left = tone;
    std::vector<float> right = tone;
    master.render(left.data(), right.data(), kSize);
    return energy(left);
  };
  const auto configure = [](Master& master) {
    master.prepare(48000, kSize);
    master.setVolume(1.0f);
    master.setReverbSend(0.0f);
    master.setLimiterEnabled(false);
    master.setCompressorEnabled(false);
  };

  Master flat;
  configure(flat);
  flat.setEqEnabled(false);
  Master boosted;
  configure(boosted);
  boosted.setEqLow(1.0f);
  boosted.setEqMid(0.5f);
  boosted.setEqHigh(0.5f);
  Master cut;
  configure(cut);
  cut.setEqLow(0.0f);
  cut.setEqMid(0.5f);
  cut.setEqHigh(0.5f);
  const double flatEnergy = render(flat);
  CHECK(render(boosted) > flatEnergy * 2.0);
  CHECK(render(cut) < flatEnergy * 0.5);

  std::vector<float> loud(kSize);
  for (int i = 0; i < kSize; ++i) {
    loud[static_cast<std::size_t>(i)] =
        0.6f * std::sin(2.0f * 3.14159265f * 220.0f * static_cast<float>(i) / 48000.0f);
  }
  const auto peak = [](const std::vector<float>& buffer) {
    float value = 0.0f;
    for (float sample : buffer) {
      value = std::max(value, std::abs(sample));
    }
    return value;
  };
  Master compOff;
  configure(compOff);
  compOff.setEqEnabled(false);
  std::vector<float> dry = loud;
  compOff.render(dry.data(), dry.data(), kSize);
  Master compOn;
  configure(compOn);
  compOn.setEqEnabled(false);
  compOn.setCompressorEnabled(true);
  compOn.setCompressorThreshold(0.0f);
  compOn.setCompressorRatio(1.0f);
  compOn.setCompressorMakeup(0.0f);
  std::vector<float> compressed = loud;
  compOn.render(compressed.data(), compressed.data(), kSize);
  CHECK(peak(compressed) < peak(dry) * 0.7f);

  Master limited;
  configure(limited);
  limited.setEqEnabled(false);
  limited.setLimiterEnabled(true);
  limited.setLimiterCeiling(0.0f); // 0.7 linear
  limited.setLimiterRelease(0.5f);
  std::vector<float> hot(kSize, 0.9f);
  limited.render(hot.data(), hot.data(), kSize);
  CHECK(peak(hot) <= 0.71f);
}

void testCcLearn() {
  begin("CcLearn: capture, rebind and apply");
  CcLearn learn;
  learn.start(ParamId::Cutoff, 3);
  CHECK(learn.active());
  CHECK(learn.onCc(74));
  CHECK(!learn.active());
  CHECK(learn.bindings().size() == 1);
  const std::vector<ParamEvent> events = learn.apply(74, 127);
  CHECK(events.size() == 1);
  CHECK(events[0].id == ParamId::Cutoff);
  CHECK(events[0].layerId == 3);
  CHECK_NEAR(events[0].value, 1.0f, 1e-6);

  learn.start(ParamId::Cutoff, 3);
  CHECK(learn.onCc(11)); // last learned wins for the same target
  CHECK(learn.bindings().size() == 1);
  CHECK(learn.bindings()[0].cc == 11);

  learn.start(ParamId::Reverb, 3);
  CHECK(learn.onCc(11)); // one CC may drive several targets
  CHECK(learn.bindings().size() == 2);
  CHECK(learn.apply(11, 0).size() == 2);

  learn.clearFor(3, ParamId::Cutoff);
  CHECK(learn.bindings().size() == 1);
  learn.clearAll();
  CHECK(learn.bindings().empty());

  learn.start(ParamId::Pan, 1);
  learn.cancel();
  CHECK(!learn.onCc(1));
}

void testSetlist() {
  begin("Setlist: circular navigation and limits");
  SetlistService service;
  Setlist list;
  SetlistEntry first;
  first.presetId = "a";
  first.name = "A";
  first.scene = "1";
  first.key = "C";
  SetlistEntry second;
  second.presetId = "b";
  second.name = "B";
  second.scene = "2";
  second.key = "D";
  list.entries = {first, second};
  std::string error;
  CHECK(service.load(list, error));
  CHECK(service.current()->presetId == "a");
  CHECK(service.next()->presetId == "b");
  CHECK(service.next()->presetId == "a");
  CHECK(service.prev()->presetId == "b");
  CHECK(service.goTo(0));
  CHECK(!service.goTo(5));

  Setlist tooMany;
  tooMany.entries.resize(static_cast<std::size_t>(kMaxSongsPerSetlist) + 1);
  CHECK(!service.load(tooMany, error));
  CHECK(!error.empty());

  SetlistService empty;
  Setlist emptyList;
  CHECK(empty.load(emptyList, error));
  CHECK(empty.current() == nullptr);
  CHECK(empty.next() == nullptr);
}

} // namespace

void runCoreTests() {
  testParamQueue();
  testLayer();
  testMixer();
  testMaster();
  testMasterFx();
  testCcLearn();
  testSetlist();
}

} // namespace stag::test
