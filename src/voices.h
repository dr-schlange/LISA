/*
  LISA (v0.3.0)

  Copyright (c) 2026 Dr Schlange
  Licensed under GNU GPLv3
*/
#pragma once
// clang-format off
#include <pico/stdlib.h>
#include <pico/util/queue.h>
#include <BRAIDS.h>
#include "constants_config.h"
#include "freezedebug.h"
#include "wavetable_streaming.h"
#include "envelope.h"
#include "vca.h"
#include "vco.h"
#include "global_state.h"
// clang-format on

#define CUTOFF_MIN_INDEX 35
#define CUTOFF_MIN (CUTOFF_MIN_INDEX * 128)
#define CUTOFF_SPAN (128 * 128 - 1 - CUTOFF_MIN)

#define VOICE_ACTIVE 0b00000001
#define VOICE_SUSTAINED 0b00000100
#define VOICE_SECONDARY 0b00001000

#define set_active(flags) (flags |= VOICE_ACTIVE)
#define is_active(flags) (flags & VOICE_ACTIVE)
#define reset_active(flags) (flags &= ~VOICE_ACTIVE)

#define set_sustained(flags) (flags |= VOICE_SUSTAINED)
#define is_sustained(flags) (flags & VOICE_SUSTAINED)
#define reset_sustained(flags) (flags &= ~VOICE_SUSTAINED)

#define set_secondary(flags) (flags |= VOICE_SECONDARY)
#define is_secondary(flags) (flags & VOICE_SECONDARY)
#define reset_secondary(flags) (flags &= ~VOICE_SECONDARY)

#define ABS_SLEW_EPSILON_Q15 164     // ~0.005 * 32767
#define ABS_DIFF_EPSILON_Q15 328     // ~0.01 * 32767
#define ABS_DIFF2_EPSILON_Q15 33     // ~0.001 * 32767
#define TIMB_COLOR_SLEW_COEF_Q15 328 // ~0.01 * 32767

enum VoiceMode {
  VOICE_POLY,
  VOICE_UNISON,
  VOICE_MONO,
  NUM_VOICE_MODE,
};

enum VoiceCommandType : uint8_t {
  CMD_NOTE_ON,
  CMD_NOTE_OFF,
  CMD_SET_MODE,
  CMD_RESET_ALL_SUSTAIN,
  CMD_RESET_PHASES,
};

struct VoiceCommand {
  VoiceCommandType type;
  int16_t pitch;        // NOTE_ON / NOTE_OFF
  int16_t velocity;     // NOTE_ON
  bool sustain_enabled; // NOTE_OFF
  VoiceMode mode;       // SET_MODE
};

#define VOICE_CMD_QUEUE_DEPTH 32

static uint32_t global_age = 0;

enum SpreadMode : uint8_t {
  SPREAD_INDEX,    // voice N always at position N
  SPREAD_NOTE,     // low notes left, high notes right
  SPREAD_RANDOM,   // new random position per note
  SPREAD_PINGPONG, // each note on the other side of the previous one
  SPREAD_MODES
};

struct RenderParams {
  int16_t timbre;
  int16_t color;
  int16_t timb_slew;
  int16_t color_slew;
  int16_t fm_slew;
  int16_t pitch_bend;
  float unison_detune;
  int32_t attack_coef;
  int32_t release_coef;
  int32_t block_gain;
  int32_t cut_slew;
  int32_t res_slew;
  braids::SvfMode filter_type;
  int32_t dry_scale;
  int32_t wet_scale;
  int32_t ringmod_ratio;  // Q16
  int16_t ringmod_amount; // Q15
  bool ringmod_sync;
};

class Carrier {
public:
  static inline int16_t buffer[257];

  static inline void Init() {
    for (int i = 0; i < 257; i++)
      buffer[i] = Q15_ONE;
    write_idx_ = 0;
  }

  static inline void stream_carrier(int16_t sample) {
    buffer[write_idx_] = sample;
    if (write_idx_ == 0)
      buffer[256] = sample;
    write_idx_ = (write_idx_ + 1) & 255;
  }

private:
  static inline uint16_t write_idx_ = 0;
};

class RingMod {
public:
  // Q16, WT_RATIO_ONE == 1.0
  inline void set_ratio(int32_t ratio) { ratio_ = ratio; }
  // Q15 dry/wet
  inline void set_amount(int16_t amount) { amount_ = amount; }
  inline void set_sync(bool sync) { sync_ = sync; }

  inline void reset() { phase_ = 0; }

  inline void set_increment(uint32_t note_inc) {
    carrier_inc_ = (uint32_t)(((int64_t)note_inc * ratio_) >> 16);
  }

  inline int32_t Process(int32_t in, uint32_t next, bool wrapped) {
    if (sync_ && wrapped)
      phase_ = (uint32_t)(((uint64_t)next * (uint32_t)ratio_) >> 16); // Q16 mul
    else
      phase_ += carrier_inc_;
    const int32_t ringed = MUL_Q15(in, Interpolate824(Carrier::buffer, phase_));
    return in + MUL_Q15(ringed - in, amount_);
  }

private:
  int32_t ratio_ = WT_RATIO_ONE;
  int16_t amount_ = 0;
  bool sync_ = false;
  uint32_t phase_ = 0;
  uint32_t carrier_inc_ = 0;
};

class Voice {
public:
  Vco vco;
  uint8_t flags;
  int16_t pitch;
  int16_t velocity;
  uint32_t age;
  int32_t pos = 0;

  Voice() {
    flags = 0b00000000;
    vco.Init();
    filter_.Init();
  }

  inline void setup(int16_t pitch_, int16_t velocity_) {
    if (pitch_ == pitch && env() > ENV_EPSILON_Q15) {
      envelope_.retrigger();
    }
    // Only on a silent voice: on a sounding one the carrier jump would click
    if (env() < ENV_EPSILON_Q15) {
      ringmod_.reset();
    }
    pitch = pitch_;
    velocity = velocity_;
    set_active(flags);
    reset_secondary(flags);
    vco.rearm();
    age = global_age++;
  }

  inline void render(int32_t mix_l[AUDIO_BLOCK], int32_t mix_r[AUDIO_BLOCK],
                     const RenderParams &p, int32_t gain_l, int32_t gain_r) {
    if (!is_active(flags) && !is_sustained(flags) && env() < ENV_EPSILON_Q15)
      return;

    // Compute pitch
    int16_t oscpitch =
        pitch + (int16_t)MUL_Q15(p.fm_slew, 12 * 128) + p.pitch_bend;
    if (is_secondary(flags)) {
      oscpitch += (int16_t)((p.unison_detune - 0.5f) * 128.0f);
    }
    // Set VCO parameters
    vco.set_pitch(oscpitch);
    vco.set_shape((int32_t)p.timbre + (int32_t)p.timb_slew,
                  (int32_t)p.color + (int32_t)p.color_slew);
    vco.set_gate(is_active(flags));

    // Set ringmod parameters
    uint32_t master = vco.osc.master_phase();
    const uint32_t note_inc = vco.osc.phase_increment();
    ringmod_.set_ratio(p.ringmod_ratio);
    ringmod_.set_amount(p.ringmod_amount);
    ringmod_.set_sync(p.ringmod_sync);
    ringmod_.set_increment(note_inc);

    // Render VCO
    const int16_t *audio = vco.Render();

    // Set filter parameters
    filter_.set_frequency(
        (int16_t)(CUTOFF_MIN + MUL_Q15(p.cut_slew, CUTOFF_SPAN)));
    filter_.set_resonance((int16_t)p.res_slew);
    filter_.set_mode(p.filter_type);

    // Set envelope parameters
    envelope_.set_attack_coef(p.attack_coef);
    envelope_.set_release_coef(p.release_coef);
    envelope_.set_gate(is_active(flags) || is_sustained(flags));

    // Set VCA parameters
    vca_.set_velocity(velocity);
    vca_.set_gain(p.block_gain);

    // VCO -> ringmod -> filter -> VCA -> pan
    for (int i = 0; i < AUDIO_BLOCK; i++) {
      // ringmod
      const uint32_t next = master + note_inc;
      const int32_t dry_sample =
          ringmod_.Process(audio[i], next, next < master);
      master = next;

      // filter
      const int32_t wet_sample =
          constrain(filter_.Process(dry_sample), -Q15_ONE, Q15_ONE);
      const int32_t filtered =
          MUL_Q15(dry_sample, p.dry_scale) + MUL_Q15(wet_sample, p.wet_scale);

      // vca
      const int32_t v = vca_.Process(filtered, envelope_.Process());

      // panning
      mix_l[i] += MUL_Q15(v, gain_l);
      mix_r[i] += MUL_Q15(v, gain_r);
    }
  }

  inline void resetPhase() { vco.reset_phase(); }

  inline int16_t env() const { return envelope_.env; }
  inline void resetEnvelope() { envelope_.reset(); }

private:
  braids::Svf filter_;
  Envelope envelope_;
  Vca vca_;
  RingMod ringmod_;
};

class VoiceAllocator {
public:
  VoiceAllocator(const RuntimeState *gstate) : gstate_(gstate) {
    mode_ = VOICE_POLY;
    Carrier::Init();
    for (int v = 0; v < MAX_VOICES; v++) {
      voices_[v].vco.Init();
      reset_active(voices_[v].flags);
      gain_l_[v] = gain_r_[v] = Q15_ONE;
    }
    queue_init(&cmd_queue_, sizeof(VoiceCommand), VOICE_CMD_QUEUE_DEPTH);
  }

  inline void enqueueNoteOn(int16_t pitch, int16_t velocity) {
    VoiceCommand cmd{CMD_NOTE_ON, pitch, velocity, false, VOICE_POLY};
    FREEZE_STAGE(FZ_QUEUE_ADD);
    queue_try_add(&cmd_queue_, &cmd);
  }

  inline void enqueueNoteOff(int16_t pitch, bool sustain_enabled) {
    VoiceCommand cmd{CMD_NOTE_OFF, pitch, 0, sustain_enabled, VOICE_POLY};
    FREEZE_STAGE(FZ_QUEUE_ADD);
    queue_try_add(&cmd_queue_, &cmd);
  }

  inline void enqueueSetMode(VoiceMode mode) {
    VoiceCommand cmd{CMD_SET_MODE, 0, 0, false, mode};
    FREEZE_STAGE(FZ_QUEUE_ADD);
    queue_try_add(&cmd_queue_, &cmd);
  }

  inline void enqueueResetAllSustain() {
    VoiceCommand cmd{CMD_RESET_ALL_SUSTAIN, 0, 0, false, VOICE_POLY};
    FREEZE_STAGE(FZ_QUEUE_ADD);
    queue_try_add(&cmd_queue_, &cmd);
  }

  inline void enqueueResetPhases() {
    VoiceCommand cmd{CMD_RESET_PHASES, 0, 0, false, VOICE_POLY};
    FREEZE_STAGE(FZ_QUEUE_ADD);
    queue_try_add(&cmd_queue_, &cmd);
  }

  inline void renderAllVoices(int32_t mix_l[AUDIO_BLOCK],
                              int32_t mix_r[AUDIO_BLOCK]) {
    spread_mode_ = midi_get_group((uint8_t)(gstate_->spread_mode.value * 127.f),
                                  SPREAD_MODES);
    VoiceCommand cmd;
    while (queue_try_remove(&cmd_queue_, &cmd)) {
      applyCommand(cmd);
    }

    const RuntimeState *gstate = gstate_;
    const int32_t block_gain =
        Q15(gstate->master_volume.value * gstate->gain.value / MAX_VOICES);
    float atk_knob = gstate->env_attack.value;
    float rel_knob = gstate->env_release.value;
    if (atk_knob != last_atk_) {
      float atk = 0.001f * powf(2000.f, atk_knob);
      // We pass at q30 instead of q15 :'), for the range of 1ms to 5s, we need
      // more than 15b resolution
      attackCoef_ =
          (int32_t)((1.0f - expf(-1.0f / (SAMPLE_RATE * atk))) * 1073741824.0f);
      if (attackCoef_ < 1)
        attackCoef_ = 1; // never let a slow attack truncate to a frozen 0
      last_atk_ = atk_knob;
    }
    if (rel_knob != last_rel_) {
      float rel = 0.005f * powf(4000.f, rel_knob);
      releaseCoef_ =
          (int32_t)((1.0f - expf(-1.0f / (SAMPLE_RATE * rel))) * 1073741824.0f);
      if (releaseCoef_ < 1)
        releaseCoef_ = 1; // never let a slow release truncate to a frozen 0
      last_rel_ = rel_knob;
    }
    int16_t fm_mod = (gstate->midi_enabled || !gstate->cv_mod1_enabled)
                         ? (int16_t)Q15(gstate->fm_mod.value)
                         : 0;
    int16_t fm_slew_coef = (int16_t)Q15(gstate->fm_slew.value * 0.06f);
    if (fm_slew_coef < 1)
      fm_slew_coef = 1; // never let a low fm_slew setting freeze tracking
    applyStableSlew(fm_slew_, fm_mod, fm_slew_coef);
    applyStableSlew(timb_slew_, (int16_t)Q15(gstate->timbre_mod.value),
                    TIMB_COLOR_SLEW_COEF_Q15);
    applyStableSlew(color_slew_, (int16_t)Q15(gstate->color_mod.value),
                    TIMB_COLOR_SLEW_COEF_Q15);
    int16_t timb_q15 = (int16_t)Q15(gstate->timbre.value);
    int16_t col_q15 = (int16_t)Q15(gstate->color.value);

    const int32_t cut_t = Q15(gstate->cutoff.value);
    const int32_t res_t = Q15(gstate->resonance.value);
    const int32_t mix_t = gstate->filter_enabled ? Q15_ONE : 0;

    SLEW_Q15(cut_slew_, cut_t, SLEW_COEF_FAST);
    SLEW_Q15(res_slew_, res_t, SLEW_COEF_FAST);
    SLEW_Q15(mix_slew_, mix_t, SLEW_COEF_SLOW);

    if (gstate->filter_type.value != last_filter_type_knob_) {
      filter_type_ =
          (braids::SvfMode)midi_get_group(gstate->filter_type.value * 127.f, 3);
      last_filter_type_knob_ = gstate->filter_type.value;
    }

    const int32_t dry_scale = Q15_ONE - mix_slew_;
    const int32_t wet_scale = mix_slew_;

    // ratio: 0..127/16 (MIDI 16 = 1, 32 = 2, ...), exact integers from MIDI
    const int32_t ringmod_ratio =
        (int32_t)(gstate->ringmod_ratio.value * (127.f / 16.f) * WT_RATIO_ONE);
    SLEW_Q15(ringmod_amount_slew_, Q15(gstate->ringmod_amount.value),
             SLEW_COEF_FAST);
    // Only the LIVE engine tracks the master phase the sync follows
    const bool ringmod_sync =
        WavetableStreamingOscillator::isLiveMode() &&
        midi_get_group((uint8_t)(gstate->ringmod_sync.value * 127.f), 2);

    render_params_ = {timb_q15,
                      col_q15,
                      timb_slew_,
                      color_slew_,
                      fm_slew_,
                      gstate->pitch_bend,
                      gstate->unison_detune.value,
                      attackCoef_,
                      releaseCoef_,
                      block_gain,
                      cut_slew_,
                      res_slew_,
                      filter_type_,
                      dry_scale,
                      wet_scale,
                      ringmod_ratio,
                      (int16_t)ringmod_amount_slew_,
                      ringmod_sync};

    SLEW_Q15(spread_slew_, Q15(gstate->spread.value), SLEW_COEF_FAST);
    for (int v = 0; v < MAX_VOICES; v++) {
      const int32_t base =
          spread_mode_ == SPREAD_INDEX
              ? ((2 * v - (MAX_VOICES - 1)) * Q15_ONE) / (MAX_VOICES - 1)
              : voices_[v].pos;
      const int32_t pos = MUL_Q15(base, spread_slew_);
      const int32_t idx = 32 + ((pos * 32 + 16384) >> 15); // 0..64
      SLEW_Q15(gain_l_[v], MUL_Q15(braids::wav_sine[64 - idx], SQRT2_Q15),
               SLEW_COEF_GAIN);
      SLEW_Q15(gain_r_[v], MUL_Q15(braids::wav_sine[idx], SQRT2_Q15),
               SLEW_COEF_GAIN);
      voices_[v].render(mix_l, mix_r, render_params_, gain_l_[v], gain_r_[v]);
    }
  }

  inline void setLiveMode(bool activate) {
    for (int v = 0; v < MAX_VOICES; v++) {
      voices_[v].vco.osc.setLiveMode(activate);
    }
  }

  inline void setEngine(braids::MacroOscillatorShape shape) {
    for (int v = 0; v < MAX_VOICES; v++) {
      voices_[v].vco.osc.set_shape(shape);
    }
  }

private:
  const RuntimeState *gstate_;
  Voice voices_[MAX_VOICES];
  VoiceMode mode_;
  queue_t cmd_queue_;
  int16_t fm_slew_ = 0;
  int16_t timb_slew_ = 0;
  int16_t color_slew_ = 0;
  int32_t attackCoef_ = 0;
  int32_t releaseCoef_ = 0;
  float last_atk_ = -1.f;
  float last_rel_ = -1.f;
  int32_t cut_slew_ = 0;
  int32_t res_slew_ = 0;
  int32_t mix_slew_ = 0;
  int32_t spread_slew_ = 0;
  RenderParams render_params_;
  int32_t gain_l_[MAX_VOICES];
  int32_t gain_r_[MAX_VOICES];
  uint8_t spread_mode_ = SPREAD_INDEX;
  uint32_t rng_ = 1;
  int32_t pingpong_ = Q15_ONE;
  braids::SvfMode filter_type_ = braids::SVF_MODE_LP;
  int32_t ringmod_amount_slew_ = 0;

  float last_filter_type_knob_ = -1.f;

  inline void applyCommand(const VoiceCommand &cmd) {
    switch (cmd.type) {
    case CMD_NOTE_ON:
      allocateVoice(cmd.pitch, cmd.velocity);
      break;
    case CMD_NOTE_OFF:
      freeVoice(cmd.pitch, cmd.sustain_enabled);
      break;
    case CMD_SET_MODE:
      setMode(cmd.mode);
      break;
    case CMD_RESET_ALL_SUSTAIN:
      resetAllSustain();
      break;
    case CMD_RESET_PHASES:
      resetPhases();
      break;
    }
  }

  inline void setMode(VoiceMode mode) {
    if (mode_ != mode) {
      mode_ = mode;
      resetAllVoices();
    }
  }

  inline void resetAllSustain() {
    for (int i = 0; i < MAX_VOICES; i++) {
      if (is_sustained(voices_[i].flags)) {
        reset_active(voices_[i].flags);
        reset_sustained(voices_[i].flags);
      }
    }
  }

  inline void freeVoice(int16_t pitch, bool sustain_enabled) {
    switch (mode_) {
    case VOICE_POLY:
      freeVoiceByPitch(pitch, sustain_enabled);
      break;
    case VOICE_UNISON:
      freeVoiceUnison(pitch, sustain_enabled);
      break;
    case VOICE_MONO:
      freeVoiceMono(sustain_enabled);
      break;
    }
  }

  inline void allocateVoice(int16_t pitch, int16_t velocity) {
    switch (mode_) {
    case VOICE_POLY:
      allocateOldestVoice(pitch, velocity);
      break;
    case VOICE_UNISON:
      allocateVoiceUnison(pitch, velocity);
      break;
    case VOICE_MONO:
      allocateVoiceMono(pitch, velocity);
      break;
    }
  }

  inline void resetPhases() {
    for (uint8_t i = 0; i < MAX_VOICES; i++) {
      voices_[i].resetPhase();
    }
  }

  static inline void applyStableSlew(int16_t &current, int16_t target,
                                     int16_t coefficient) {
    int16_t diff = (int16_t)((int32_t)target - (int32_t)current);
    int16_t abs_diff = abs(diff);
    if (abs_diff < ABS_SLEW_EPSILON_Q15) {
      if (target == 0 && abs_diff < ABS_DIFF_EPSILON_Q15)
        current = 0;
      return;
    }
    if (abs_diff < ABS_DIFF2_EPSILON_Q15)
      current = target;
    else
      current += (int16_t)MUL_Q15(diff, coefficient);
  }

  inline int findFreeVoice(int16_t pitch) {
    int oldest = 0;
    uint32_t old_age = voices_[0].age;
    for (int i = 0; i < MAX_VOICES; i++) {
      const Voice *voice = voices_ + i;
      if (!is_active(voice->flags) && voice->pitch == pitch) {
        return i;
      }
      if (!is_active(voice->flags) && voice->env() == 0) {
        return i;
      }
      if (voice->age < old_age) {
        old_age = voice->age;
        oldest = i;
      }
    }
    return oldest;
  }

  inline void placeVoice(Voice *voice, int16_t pitch) {
    switch (spread_mode_) {
    case SPREAD_NOTE: // pitch is note * 128, +-24 semitones around note 60
      voice->pos =
          constrain((((pitch >> 7) - 60) * Q15_ONE) / 24, -Q15_ONE, Q15_ONE);
      break;
    case SPREAD_RANDOM:
      rng_ = rng_ * 1664525u + 1013904223u;
      voice->pos = constrain((int32_t)(rng_ >> 16) - 32768, -Q15_ONE, Q15_ONE);
      break;
    case SPREAD_PINGPONG:
      pingpong_ = -pingpong_;
      voice->pos = pingpong_;
      break;
    default:
      break;
    }
  }

  inline Voice *allocateOldestVoice(int16_t pitch, int16_t velocity) {
    int i = findFreeVoice(pitch);
    Voice *voice = voices_ + i;
    voice->setup(pitch, velocity);
    placeVoice(voice, pitch);
    return voice;
  }

  inline void freeVoiceByPitch(int16_t pitch, int sustain_enabled) {
    int i = findVoiceByPitch(pitch);
    if (i >= 0) {
      if (sustain_enabled) {
        set_sustained(voices_[i].flags);
        reset_active(voices_[i].flags);
      } else {
        reset_active(voices_[i].flags);
        reset_sustained(voices_[i].flags);
      }
    }
  }

  inline int findFreeVoicePair(int16_t pitch) {
    int oldest = 0;
    uint32_t old_age = voices_[0].age;
    for (int i = 0; i < MAX_VOICES; i += 2) {
      const Voice *voice = voices_ + i;
      if (!is_active(voice->flags) && voice->pitch == pitch) {
        return i;
      }
      if (!is_active(voice->flags) && voice->env() == 0) {
        return i;
      }
      if (voice->age < old_age) {
        old_age = voice->age;
        oldest = i;
      }
    }
    return oldest;
  }

  inline int findVoicePairByPitch(int16_t pitch) {
    for (int i = 0; i < MAX_VOICES; i += 2)
      if (is_active(voices_[i].flags) && voices_[i].pitch == pitch)
        return i;
    return -1;
  }

  inline Voice *allocateVoiceUnison(int16_t pitch, int16_t velocity) {
    int i = findFreeVoicePair(pitch);
    Voice *primary = voices_ + i;
    Voice *secondary = primary + 1;
    primary->setup(pitch, velocity);
    secondary->setup(pitch, velocity);
    placeVoice(primary, pitch);
    secondary->pos = primary->pos;
    set_secondary(secondary->flags);
    return primary;
  }

  inline void freeVoiceUnison(int16_t pitch, int sustain_enabled) {
    int i = findVoicePairByPitch(pitch);
    if (i >= 0) {
      Voice *primary = voices_ + i;
      Voice *secondary = primary + 1;
      if (sustain_enabled) {
        set_sustained(primary->flags);
        set_sustained(secondary->flags);
        reset_active(primary->flags);
        reset_active(secondary->flags);
      } else {
        reset_sustained(primary->flags);
        reset_sustained(secondary->flags);
        reset_active(primary->flags);
        reset_active(secondary->flags);
        reset_secondary(secondary->flags);
      }
    }
  }

  inline void allocateVoiceMono(int16_t pitch, int16_t velocity) {
    static Voice *last = voices_ + (MAX_VOICES - 1);
    static Voice *head = last;
    reset_sustained(head->flags);
    reset_active(head->flags);

    if (head == last) {
      head = voices_; // circle to first voice
    } else {
      head++;
    }

    head->setup(pitch, velocity);
    placeVoice(head, pitch);
  }

  inline void freeVoiceMono(bool sustained) {
    for (uint8_t i = 0; i < MAX_VOICES; i++) {
      if (is_active(voices_[i].flags)) {
        if (sustained) {
          set_sustained(voices_[i].flags);
          reset_active(voices_[i].flags);
        } else {
          reset_active(voices_[i].flags);
          reset_sustained(voices_[i].flags);
        }
        break;
      }
    }
  }

  inline void resetAllVoices() {
    for (uint8_t i = 0; i < MAX_VOICES; i++) {
      Voice &voice = voices_[i];
      reset_active(voice.flags);
      reset_sustained(voice.flags);
      voice.vco.rearm();
      reset_secondary(voice.flags);
      voice.resetEnvelope();
    }
  }

  inline int findVoiceByPitch(int16_t pitch) {
    for (int i = 0; i < MAX_VOICES; i++)
      if (is_active(voices_[i].flags) && voices_[i].pitch == pitch)
        return i;
    return -1;
  }
};
