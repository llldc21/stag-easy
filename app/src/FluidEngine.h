#pragma once

#include <string>

#include <fluidsynth/types.h>

// FluidSynth wrapper. prepare()/loadSoundfont()/selectProgram() run outside the
// audio thread (audio is stopped); note/cc/render are real-time safe.
class FluidEngine {
public:
  FluidEngine() = default;
  ~FluidEngine();
  FluidEngine(const FluidEngine&) = delete;
  FluidEngine& operator=(const FluidEngine&) = delete;

  bool prepare(double sampleRate, std::string& error);
  void shutdown();
  bool ready() const { return synth_ != nullptr; }

  bool loadSoundfont(const std::string& path, int& soundfontId, std::string& error);
  bool unloadSoundfont(int soundfontId, std::string& error);
  bool setChannelType(int channel, bool drum);
  bool selectProgram(int channel, int soundfontId, int bank, int program,
                     std::string* presetName, std::string& error);
  bool selectDrumKit(int channel, int soundfontId);
  bool program(int channel, int& bank, int& program) const;

  void noteOn(int channel, int note, int velocity);
  void noteOff(int channel, int note);
  void controlChange(int channel, int controller, int value);
  void programChange(int channel, int program);
  void pitchBend(int channel, int value);
  void allNotesOff();
  void allSoundsOff();
  void render(float* outL, float* outR, int numSamples);
  void setGain(float gain);

private:
  fluid_settings_t* settings_ = nullptr;
  fluid_synth_t* synth_ = nullptr;
};
