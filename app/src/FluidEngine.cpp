#include "FluidEngine.h"

#include <fluidsynth.h>

FluidEngine::~FluidEngine() { shutdown(); }

bool FluidEngine::prepare(double sampleRate, std::string& error) {
  shutdown();
  settings_ = new_fluid_settings();
  if (settings_ == nullptr) {
    error = "cannot create FluidSynth settings";
    return false;
  }
  fluid_settings_setnum(settings_, "synth.sample-rate", sampleRate);
  fluid_settings_setint(settings_, "synth.audio-channels", 1);
  // Reverb stays on: each layer's Reverb knob is the per-channel send (CC91),
  // so disabling it here made that knob silent. Chorus stays off.
  fluid_settings_setint(settings_, "synth.reverb.active", 1);
  fluid_settings_setnum(settings_, "synth.reverb.room-size", 0.7);
  fluid_settings_setnum(settings_, "synth.reverb.damp", 0.3);
  fluid_settings_setnum(settings_, "synth.reverb.width", 1.0);
  fluid_settings_setnum(settings_, "synth.reverb.level", 0.7);
  fluid_settings_setint(settings_, "synth.chorus.active", 0);
  fluid_settings_setint(settings_, "synth.polyphony", 128);
  synth_ = new_fluid_synth(settings_);
  if (synth_ == nullptr) {
    error = "cannot create FluidSynth synth";
    shutdown();
    return false;
  }
  fluid_synth_set_gain(synth_, 0.5f);
  return true;
}

void FluidEngine::shutdown() {
  if (synth_ != nullptr) {
    delete_fluid_synth(synth_);
    synth_ = nullptr;
  }
  if (settings_ != nullptr) {
    delete_fluid_settings(settings_);
    settings_ = nullptr;
  }
}

bool FluidEngine::loadSoundfont(const std::string& path, int& soundfontId, std::string& error) {
  if (synth_ == nullptr) {
    error = "engine not ready";
    return false;
  }
  // reset_presets must stay 0: passing 1 refreshes the bank/program of every
  // MIDI channel, which would overwrite the timbre of other layers and pads.
  soundfontId = fluid_synth_sfload(synth_, path.c_str(), 0);
  if (soundfontId == FLUID_FAILED) {
    error = "cannot load soundfont " + path;
    return false;
  }
  return true;
}

bool FluidEngine::unloadSoundfont(int soundfontId, std::string& error) {
  if (synth_ == nullptr || soundfontId < 0) {
    error = "no soundfont loaded";
    return false;
  }
  if (fluid_synth_sfunload(synth_, soundfontId, 0) != FLUID_OK) {
    error = "cannot unload soundfont " + std::to_string(soundfontId);
    return false;
  }
  return true;
}

bool FluidEngine::setChannelType(int channel, bool drum) {
  if (synth_ == nullptr) {
    return false;
  }
  return fluid_synth_set_channel_type(
             synth_, channel, drum ? CHANNEL_TYPE_DRUM : CHANNEL_TYPE_MELODIC) ==
         FLUID_OK;
}

bool FluidEngine::selectProgram(int channel, int soundfontId, int bank, int program,
                                std::string* presetName, std::string& error) {
  if (synth_ == nullptr || soundfontId < 0) {
    error = "no soundfont loaded";
    return false;
  }
  if (fluid_synth_program_select(synth_, channel, soundfontId, bank, program) != FLUID_OK) {
    error = "preset " + std::to_string(bank) + ":" + std::to_string(program) + " not found";
    return false;
  }
  if (presetName != nullptr) {
    fluid_sfont_t* soundfont = fluid_synth_get_sfont_by_id(synth_, soundfontId);
    fluid_preset_t* preset =
        soundfont ? fluid_sfont_get_preset(soundfont, bank, program) : nullptr;
    *presetName = preset ? fluid_preset_get_name(preset) : "";
  }
  return true;
}

bool FluidEngine::selectDrumKit(int channel, int soundfontId) {
  if (synth_ == nullptr || soundfontId < 0) {
    return false;
  }
  // Prefer any preset of the GM drum bank (128), whatever its program number.
  fluid_sfont_t* soundfont = fluid_synth_get_sfont_by_id(synth_, soundfontId);
  if (soundfont != nullptr) {
    fluid_sfont_iteration_start(soundfont);
    while (fluid_preset_t* preset = fluid_sfont_iteration_next(soundfont)) {
      if (fluid_preset_get_banknum(preset) == 128 &&
          fluid_synth_program_select(synth_, channel, soundfontId, 128,
                                     fluid_preset_get_num(preset)) == FLUID_OK) {
        return true;
      }
    }
  }
  return fluid_synth_program_select(synth_, channel, soundfontId, 0, 0) == FLUID_OK;
}

bool FluidEngine::program(int channel, int& bank, int& program) const {
  if (synth_ == nullptr) {
    return false;
  }
  int soundfontId = -1;
  return fluid_synth_get_program(synth_, channel, &soundfontId, &bank, &program) ==
         FLUID_OK;
}

void FluidEngine::noteOn(int channel, int note, int velocity) {
  if (synth_) {
    fluid_synth_noteon(synth_, channel, note, velocity);
  }
}

void FluidEngine::noteOff(int channel, int note) {
  if (synth_) {
    fluid_synth_noteoff(synth_, channel, note);
  }
}

void FluidEngine::controlChange(int channel, int controller, int value) {
  if (synth_) {
    fluid_synth_cc(synth_, channel, controller, value);
  }
}

void FluidEngine::programChange(int channel, int program) {
  if (synth_) {
    fluid_synth_program_change(synth_, channel, program);
  }
}

void FluidEngine::pitchBend(int channel, int value) {
  if (synth_) {
    fluid_synth_pitch_bend(synth_, channel, value);
  }
}

void FluidEngine::allNotesOff() {
  if (synth_) {
    fluid_synth_all_notes_off(synth_, -1);
  }
}

void FluidEngine::allSoundsOff() {
  if (synth_) {
    fluid_synth_all_sounds_off(synth_, -1);
  }
}

void FluidEngine::render(float* outL, float* outR, int numSamples) {
  if (synth_ == nullptr) {
    return;
  }
  fluid_synth_write_float(synth_, numSamples, outL, 0, 1, outR, 0, 1);
}

void FluidEngine::setGain(float gain) {
  if (synth_) {
    fluid_synth_set_gain(synth_, gain);
  }
}
