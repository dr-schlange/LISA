/*
  LISA (v0.3.0)

  Copyright (c) 2026 Dr Schlange
  Licensed under GNU GPLv3
*/
#pragma once
// clang-format off
#include <cstddef>
#include <cstdint>
#include <pico/stdlib.h>
#include "constants_config.h"
#include "encoder.h"
// clang-format on

enum DisplayMode {
  ENGINE_SELECT_MODE,
  ENGINE_SETTINGS_CONFIG,
  OSCILLOSCOPE_MODE,
  ALL_PARAMS_MODE,
  GLOBAL_SETTINGS
};

enum ResolutionMode {
  RES_RAW,
  RES_CATCHUP,
  RES_NUM,
  RES_UNKNOWN,
};

enum PotMode {
  POT_NORMAL,
  POT_KINETIC,
  POT_MODE_NUM,
  POT_ATTENUATOR,
  POT_UNKNOWN,
};

enum PotsRow {
  ROW_ENGINE_SELECT,
  ROW_MAIN,
  ROW_GENERAL,
  ROW_TIMBRE,
  ROW_FM,
  ROW_FILTER,
  ROW_ENVELOPE,
  ROW_SPREAD,
  ROW_B1_4,
  ROW_B5_8,
  ROW_NUM,
  ROW_EDIT_ENGINE, // hidden state edit engine
  ROW_PAGE_SELECT, // hidden state set all parameters page
};

enum PotParam : uint8_t {
  PP_NONE,
  PP_TIMBRE,
  PP_COLOR,
  PP_CUTOFF,
  PP_RESONANCE,
  PP_TIMBRE_MOD,
  PP_COLOR_MOD,
  PP_FM_MOD,
  PP_VOLUME,
  PP_ATTACK,
  PP_RELEASE,
  PP_DETUNE,
  PP_PAN,
  PP_GAIN,
  PP_FILTER_TYPE,
  PP_FM_SLEW,
  PP_B1,
  PP_B2,
  PP_B3,
  PP_B4,
  PP_B5,
  PP_B6,
  PP_B7,
  PP_B8,
  PP_SPREAD,
  PP_SPREAD_MODE,
  PP_VOICE_MODE,
  PP_NUM,
};

enum GlobalSettings {
  SETTING_PARAMETER,
  SETTING_GLOB_RES,
  SETTING_GLOB_MODE,
  SETTING_NUM,
  SETTING_EDIT_PARAMETER,
  SETTING_EDIT_RES,
  SETTING_EDIT_MODE,
};

#define BASE_PARAMETER                                                         \
  bool extended;                                                               \
  volatile float value;                                                        \
  uint8_t last_value;                                                          \
  float smoothed;                                                              \
  uint8_t gpio;                                                                \
  bool screen_locked;                                                          \
  ResolutionMode resolution_mode;                                              \
  uint8_t midi_cc;                                                             \
  int8_t catchup_side // which side of the pots is the current value

struct Parameter {
  BASE_PARAMETER;
};

#define ParameterNew(gpio_, midi_cc_, val_)                                    \
  {.extended = false,                                                          \
   .value = val_,                                                              \
   .last_value = (uint8_t)val_,                                                \
   .smoothed = val_,                                                           \
   .gpio = gpio_,                                                              \
   .screen_locked = false,                                                     \
   .resolution_mode = RES_CATCHUP,                                             \
   .midi_cc = midi_cc_}

struct ExtParameter {
  BASE_PARAMETER;
  PotMode mode;
  bool locked;
  union {
    struct {
      Parameter mass;
      Parameter damping;
      Parameter stiffness;
      float last_pos;
      float velocity;
      unsigned long last_update_time;
      unsigned long last_move_time;
      unsigned long last_midi_send;
    } kinetic;
    struct {
      Parameter min;
      Parameter center;
      Parameter max;
    } attenuator;
  };
};

#define ExtParameterNew(gpio_, midi_cc_, val_)                                 \
  {                                                                            \
    .extended = true, .value = val_, .last_value = (uint8_t)val_,              \
    .smoothed = val_, .gpio = gpio_, .screen_locked = false,                   \
    .resolution_mode = RES_CATCHUP, .midi_cc = midi_cc_, .mode = POT_NORMAL,   \
    .locked = false,                                                           \
    .kinetic = {                                                               \
        .mass =                                                                \
            {                                                                  \
                .extended = false,                                             \
                .value = 0.2f,                                                 \
                .last_value = (uint8_t)0.2f,                                   \
                .smoothed = 0.2f,                                              \
                .gpio = gpio_,                                                 \
                .screen_locked = false,                                        \
                .resolution_mode = RES_CATCHUP,                                \
            },                                                                 \
        .damping =                                                             \
            {                                                                  \
                .extended = false,                                             \
                .value = 0.4f,                                                 \
                .last_value = (uint8_t)0.4,                                    \
                .smoothed = 0.4f,                                              \
                .gpio = gpio_,                                                 \
                .screen_locked = false,                                        \
                .resolution_mode = RES_CATCHUP,                                \
            },                                                                 \
        .stiffness =                                                           \
            {                                                                  \
                .extended = false,                                             \
                .value = 0.4f,                                                 \
                .last_value = (uint8_t)0.4f,                                   \
                .smoothed = 0.4f,                                              \
                .gpio = gpio_,                                                 \
                .screen_locked = false,                                        \
                .resolution_mode = RES_CATCHUP,                                \
            },                                                                 \
        .last_pos = 0.f,                                                       \
        .velocity = 0.f,                                                       \
        .last_update_time = 0,                                                 \
        .last_move_time = 0,                                                   \
        .last_midi_send = 0,                                                   \
    }                                                                          \
  }

#define REFRESH_IS_SCHEDULED(runtime) (runtime)->engine_updated
#define SCHEDULE_REFRESH(runtime) (runtime)->engine_updated = true
#define CLEAR_REFRESH(runtime) (runtime)->engine_updated = false

#define SET_SYSTEM_READY(runtime) (runtime)->system_ready = true
#define IS_OSCILLOSCOPE_ON(runtime) (runtime)->oscilloscope_enabled
#define TOGGLE_OSCILLOSCOPE(runtime)                                           \
  ((runtime)->oscilloscope_enabled = !(runtime)->oscilloscope_enabled)
#define IS_OSCILLOSCOPE_OFF(runtime) (!(runtime)->oscilloscope_enabled)
#define IS_OSCILLOSCOPE_MODE(runtime)                                          \
  (runtime)->display_state == OSCILLOSCOPE_MODE
#define IS_ENGINE_SETTINGS_CONFIG(runtime)                                     \
  (runtime)->display_state == ENGINE_SETTINGS_CONFIG
#define IS_ENGINE_SELECT_MODE(runtime)                                         \
  (runtime)->display_state == ENGINE_SELECT_MODE

struct RuntimeState {
  uint8_t midi_ch;
  volatile int engine_idx;
  int last_engine_idx;
  PotsRow pots_row_state;
  uint8_t pot_layer;
  PotsRow layer_row[2];
  GlobalSettings glob_settings_state;
  ExtParameter *glob_settings_edit_param;

  bool engine_updated;
  unsigned long last_param_change;

  volatile bool midi_enabled;
  volatile bool cv_mod1_enabled;
  volatile bool cv_mod2_enabled;

  bool sustain_enabled;
  volatile bool filter_enabled;
  volatile int16_t pitch_bend;

  bool show_saved_flag;
  unsigned long saved_start_time;

  DisplayMode display_state;
  volatile bool oscilloscope_enabled;

  Encoder encoder;
  EncoderStatus encoder_status;

  // ExtParameters
  ExtParameter timbre;
  ExtParameter color;
  ExtParameter cutoff;
  ExtParameter resonance;
  ExtParameter timbre_mod;
  ExtParameter color_mod;
  ExtParameter fm_mod;
  ExtParameter master_volume;
  ExtParameter env_attack;
  ExtParameter env_release;
  ExtParameter unison_detune;
  ExtParameter panning;
  // Extra params, send CC only
  ExtParameter b1;
  ExtParameter b2;
  ExtParameter b3;
  ExtParameter b4;
  ExtParameter b5;
  ExtParameter b6;
  ExtParameter b7;
  ExtParameter b8;

  // Plain parameters
  Parameter filter_type;
  Parameter gain;
  Parameter fm_slew;
  Parameter spread;
  Parameter spread_mode;
  Parameter voice_mode;

  // Mapped pots
  Parameter *A;
  Parameter *B;
  Parameter *C;
  Parameter *D;

  volatile bool system_ready;
};

const char *const all_parameters[] = {"tmbr amt",
                                      "colr amt",
                                      "cutoff",
                                      "resonance",
                                      "tmbr mod",
                                      "colr mod",
                                      "fm mod",
                                      "mast vol",
                                      "envl atk",
                                      "envl rel",
                                      "unison_detune",
                                      "panning",
                                      "b1",
                                      "b2",
                                      "b3",
                                      "b4",
                                      "b5",
                                      "b6",
                                      "b7",
                                      "b8"};
constexpr uint8_t ALL_PARAMETERS_NUM =
    sizeof(all_parameters) / sizeof(all_parameters[0]);

static_assert(
    offsetof(RuntimeState, b8) - offsetof(RuntimeState, timbre) ==
        (ALL_PARAMETERS_NUM - 1) * sizeof(ExtParameter),
    "ExtParameters must be contiguous, in the same order than all_parameters");

// In the order of PotParam!
const char *const POT_PARAM_LABELS[PP_NUM] = {
    "-",   "tmb", "clr", "ctf", "res", "tmd", "cld", "fm",  "vol",
    "atk", "rel", "dtu", "pan", "gai", "typ", "fsl", "b1",  "b2",
    "b3",  "b4",  "b5",  "b6",  "b7",  "b8",  "spr", "spm", "vmd"};

const PotParam POTS_ROWS[][4] = {
    {PP_TIMBRE, PP_COLOR, PP_CUTOFF, PP_RESONANCE},       // ROW_MAIN
    {PP_VOLUME, PP_GAIN, PP_PAN, PP_SPREAD},              // ROW_GENERAL
    {PP_TIMBRE, PP_TIMBRE_MOD, PP_COLOR, PP_COLOR_MOD},   // ROW_TIMBRE
    {PP_FM_MOD, PP_FM_SLEW, PP_DETUNE, PP_VOICE_MODE},    // ROW_FM
    {PP_CUTOFF, PP_RESONANCE, PP_FILTER_TYPE, PP_SPREAD}, // ROW_FILTER
    {PP_ATTACK, PP_RELEASE, PP_CUTOFF, PP_RESONANCE},     // ROW_ENVELOPE
    {PP_SPREAD, PP_CUTOFF, PP_RESONANCE, PP_SPREAD_MODE}, // ROW_SPREAD
    {PP_B1, PP_B2, PP_B3, PP_B4},                         // ROW_B1_4
    {PP_B5, PP_B6, PP_B7, PP_B8},                         // ROW_B5_8
};
static_assert(sizeof(POTS_ROWS) / sizeof(POTS_ROWS[0]) == ROW_NUM - 1,
              "POTS_ROWS must have one entry for each row but the engine row");

static inline Parameter *param_by_id(RuntimeState *gstate, PotParam id) {
  const bool filter = gstate->filter_enabled;
  switch (id) {
  case PP_TIMBRE:
    return (Parameter *)&(gstate->timbre);
  case PP_COLOR:
    return (Parameter *)&(gstate->color);
  case PP_CUTOFF:
    return filter ? (Parameter *)&(gstate->cutoff) : NULL;
  case PP_RESONANCE:
    return filter ? (Parameter *)&(gstate->resonance) : NULL;
  case PP_TIMBRE_MOD:
    return (Parameter *)&(gstate->timbre_mod);
  case PP_COLOR_MOD:
    return (Parameter *)&(gstate->color_mod);
  case PP_FM_MOD:
    return (Parameter *)&(gstate->fm_mod);
  case PP_VOLUME:
    return (Parameter *)&(gstate->master_volume);
  case PP_ATTACK:
    return (Parameter *)&(gstate->env_attack);
  case PP_RELEASE:
    return (Parameter *)&(gstate->env_release);
  case PP_DETUNE:
    return (Parameter *)&(gstate->unison_detune);
  case PP_PAN:
    return (Parameter *)&(gstate->panning);
  case PP_GAIN:
    return &(gstate->gain);
  case PP_FILTER_TYPE:
    return filter ? &(gstate->filter_type) : NULL;
  case PP_FM_SLEW:
    return &(gstate->fm_slew);
  case PP_SPREAD:
    return &(gstate->spread);
  case PP_SPREAD_MODE:
    return &(gstate->spread_mode);
  case PP_VOICE_MODE:
    return &(gstate->voice_mode);
  case PP_B1:
    return (Parameter *)&(gstate->b1);
  case PP_B2:
    return (Parameter *)&(gstate->b2);
  case PP_B3:
    return (Parameter *)&(gstate->b3);
  case PP_B4:
    return (Parameter *)&(gstate->b4);
  case PP_B5:
    return (Parameter *)&(gstate->b5);
  case PP_B6:
    return (Parameter *)&(gstate->b6);
  case PP_B7:
    return (Parameter *)&(gstate->b7);
  case PP_B8:
    return (Parameter *)&(gstate->b8);
  default:
    return NULL;
  }
}

static inline void map_pots(RuntimeState *gstate, Parameter *A, Parameter *B,
                            Parameter *C, Parameter *D = NULL) {
  Parameter *slots[4] = {A, B, C, D};
  Parameter **mapped[4] = {&gstate->A, &gstate->B, &gstate->C, &gstate->D};
  const uint8_t gpios[4] = {POT_A, POT_B, POT_C, POT_D};
  for (int i = 0; i < 4; i++) {
    *mapped[i] = slots[i];
    if (slots[i]) {
      slots[i]->gpio = gpios[i];
      slots[i]->catchup_side = 0;
    }
  }
}

static inline void apply_row_mapping(RuntimeState *gstate, PotsRow row) {
  if (row == ROW_ENGINE_SELECT || row >= ROW_NUM)
    return;
  const PotParam *slots = POTS_ROWS[row - 1];
  map_pots(gstate, param_by_id(gstate, slots[0]), param_by_id(gstate, slots[1]),
           param_by_id(gstate, slots[2]), param_by_id(gstate, slots[3]));
}

static inline void init_global_state(RuntimeState *gstate) {
  gstate->midi_ch = 1;
  gstate->engine_idx = 0;
  gstate->last_engine_idx = -1;
  gstate->pots_row_state = ROW_MAIN;
  gstate->pot_layer = 0;
  gstate->layer_row[0] = ROW_MAIN;
  gstate->layer_row[1] = ROW_B1_4;
  gstate->glob_settings_state = SETTING_PARAMETER;
  gstate->engine_updated = true;
  gstate->last_param_change = 0;
  gstate->midi_enabled = true;
  gstate->cv_mod1_enabled = false;
  gstate->cv_mod2_enabled = false;
  gstate->sustain_enabled = false;
  gstate->filter_enabled = true;
  gstate->pitch_bend = 0;
  gstate->show_saved_flag = false;
  gstate->saved_start_time = 0;
  gstate->display_state = ENGINE_SELECT_MODE;
  gstate->oscilloscope_enabled = true;
  gstate->encoder = EncoderNew(ENCODER_CLK, ENCODER_DT, ENCODER_SW);
  gstate->encoder_status = NO_ACTION;

  gstate->timbre = ExtParameterNew(POT_A, MIDI_TIMBRE, 0.4f);
  gstate->color = ExtParameterNew(POT_B, MIDI_COLOR, 0.3f);
  gstate->cutoff = ExtParameterNew(POT_C, MIDI_CUTOFF, 1.0f);
  gstate->resonance = ExtParameterNew(POT_B, MIDI_RESONANCE, 0.25f);
  gstate->timbre_mod = ExtParameterNew(POT_B, MIDI_TIMBRE_MOD, 0.f);
  gstate->color_mod = ExtParameterNew(POT_B, MIDI_COLOR_MOD, 0.f);
  gstate->fm_mod = ExtParameterNew(POT_C, MIDI_FM_MOD, 0.f);
  gstate->master_volume = ExtParameterNew(POT_A, MIDI_MASTER_VOL, 0.7f);
  gstate->env_attack = ExtParameterNew(POT_A, MIDI_ATTACK, 0.009f);
  gstate->env_release = ExtParameterNew(POT_B, MIDI_RELEASE, 0.01f);

  gstate->b1 = ExtParameterNew(POT_B, MIDI_B1, 0.01f);
  gstate->b2 = ExtParameterNew(POT_C, MIDI_B2, 0.01f);
  gstate->b3 = ExtParameterNew(POT_C, MIDI_B3, 0.01f);
  gstate->b4 = ExtParameterNew(POT_C, MIDI_B4, 0.01f);
  gstate->b5 = ExtParameterNew(POT_C, MIDI_B5, 0.01f);
  gstate->b6 = ExtParameterNew(POT_C, MIDI_B6, 0.01f);
  gstate->b7 = ExtParameterNew(POT_C, MIDI_B7, 0.01f);
  gstate->b8 = ExtParameterNew(POT_C, MIDI_B8, 0.01f);

  gstate->filter_type = ParameterNew(POT_A, MIDI_FILTER_TYPE, 0.f);
  gstate->gain = ParameterNew(POT_B, MIDI_GAIN, 0.25f);
  gstate->fm_slew = ParameterNew(POT_C, MIDI_FM_SLEW, 0.05f);
  gstate->spread = ParameterNew(POT_C, MIDI_SPREAD, 0.f);
  gstate->spread_mode = ParameterNew(POT_C, MIDI_SPREAD_MODE, 0.f);
  gstate->voice_mode = ParameterNew(POT_C, MIDI_VOICE_MODE, 0.f);
  gstate->unison_detune = ExtParameterNew(POT_C, MIDI_UNISON_DETUNE, 0.55f);
  gstate->panning = ExtParameterNew(POT_C, MIDI_PANNING, 0.5f);

  apply_row_mapping(gstate, gstate->layer_row[0]); // not locked at boot
  gstate->glob_settings_edit_param = NULL;
  gstate->system_ready = false;
}

static inline void set_screen_lock(Parameter *param, bool status) {
  param->screen_locked = status;
  param->catchup_side = 0;
}

static inline void lock_mapped_pots(RuntimeState *gstate, bool status) {
  Parameter *mapped[] = {gstate->A, gstate->B, gstate->C, gstate->D};
  for (Parameter *param : mapped)
    if (param)
      set_screen_lock(param, status);
}

static inline bool mapped_pots_locked(RuntimeState *gstate) {
  Parameter *mapped[] = {gstate->A, gstate->B, gstate->C, gstate->D};
  for (Parameter *param : mapped)
    if (param)
      return param->screen_locked;
  return false;
}

static inline void set_pot_layer(RuntimeState *gstate, uint8_t layer) {
  gstate->pot_layer = layer;
  if (gstate->display_state == GLOBAL_SETTINGS)
    return; // the settings page restores the mapping when it exits
  apply_row_mapping(gstate, gstate->layer_row[layer]);
  lock_mapped_pots(gstate, true);
  if (gstate->display_state == ALL_PARAMS_MODE &&
      gstate->pots_row_state != ROW_EDIT_ENGINE)
    gstate->pots_row_state = gstate->layer_row[layer];
  SCHEDULE_REFRESH(gstate);
}

static inline void set_parameter_resolution(Parameter *param,
                                            ResolutionMode mode) {
  param->resolution_mode = mode;
}

static inline void set_ext_param_resolution(ExtParameter *param,
                                            ResolutionMode mode) {
  set_parameter_resolution((Parameter *)param, mode);
  set_parameter_resolution(&(param->kinetic.damping), mode);
  set_parameter_resolution(&(param->kinetic.stiffness), mode);
  set_parameter_resolution(&(param->kinetic.mass), mode);
}

static inline void set_all_resolution(RuntimeState *gstate,
                                      ResolutionMode mode) {
  set_ext_param_resolution(&(gstate->timbre), mode);
  set_ext_param_resolution(&(gstate->color), mode);
  set_ext_param_resolution(&(gstate->cutoff), mode);
  set_ext_param_resolution(&(gstate->resonance), mode);
  set_ext_param_resolution(&(gstate->timbre_mod), mode);
  set_ext_param_resolution(&(gstate->color_mod), mode);
  set_ext_param_resolution(&(gstate->fm_mod), mode);
  set_ext_param_resolution(&(gstate->master_volume), mode);
  set_ext_param_resolution(&(gstate->env_attack), mode);
  set_ext_param_resolution(&(gstate->env_release), mode);
  set_ext_param_resolution(&(gstate->b1), mode);
  set_ext_param_resolution(&(gstate->b2), mode);
  set_ext_param_resolution(&(gstate->b3), mode);
  set_ext_param_resolution(&(gstate->b4), mode);
  set_ext_param_resolution(&(gstate->b5), mode);
  set_ext_param_resolution(&(gstate->b6), mode);
  set_ext_param_resolution(&(gstate->b7), mode);
  set_ext_param_resolution(&(gstate->b8), mode);
  set_ext_param_resolution(&(gstate->unison_detune), mode);
  set_ext_param_resolution(&(gstate->panning), mode);
}

static inline void set_all_mode(RuntimeState *gstate, PotMode mode) {
  gstate->timbre.mode = mode;
  gstate->color.mode = mode;
  gstate->cutoff.mode = mode;
  gstate->resonance.mode = mode;
  gstate->timbre_mod.mode = mode;
  gstate->color_mod.mode = mode;
  gstate->fm_mod.mode = mode;
  gstate->master_volume.mode = mode;
  gstate->env_attack.mode = mode;
  gstate->env_release.mode = mode;
  gstate->b1.mode = mode;
  gstate->b2.mode = mode;
  gstate->b3.mode = mode;
  gstate->b4.mode = mode;
  gstate->b5.mode = mode;
  gstate->b6.mode = mode;
  gstate->b7.mode = mode;
  gstate->b8.mode = mode;
  gstate->unison_detune.mode = mode;
  gstate->panning.mode = mode;
}

static inline void set_pot_mode(RuntimeState *gstate, PotMode mode) {
  if (gstate->glob_settings_edit_param == NULL) {
    set_all_mode(gstate, mode);
    return;
  }
  gstate->glob_settings_edit_param->mode = mode;
}

static inline void set_resolution_mode(RuntimeState *gstate,
                                       ResolutionMode mode) {
  if (gstate->glob_settings_edit_param == NULL) {
    set_all_resolution(gstate, mode);
    return;
  }
  set_ext_param_resolution(gstate->glob_settings_edit_param, mode);
}

static inline PotMode glob_get_pot_mode(RuntimeState *gstate) {
  ExtParameter *p = gstate->glob_settings_edit_param;
  if (p == NULL) {
    uint8_t state = gstate->timbre.mode;
    p = &(gstate->timbre);
    for (uint8_t i = 1; i < ALL_PARAMETERS_NUM; i++) {
      if (state != p[i].mode) {
        return POT_UNKNOWN;
      }
    }
    return (PotMode)state;
  }
  return p->mode;
}

static inline ResolutionMode glob_get_res_mode(RuntimeState *gstate) {
  ExtParameter *p = gstate->glob_settings_edit_param;
  if (p == NULL) {
    uint8_t state = gstate->timbre.resolution_mode;
    p = &(gstate->timbre);
    for (uint8_t i = 1; i < ALL_PARAMETERS_NUM; i++) {
      if (state != p[i].resolution_mode) {
        return RES_UNKNOWN;
      }
    }
    return (ResolutionMode)state;
  }
  return p->resolution_mode;
}

static inline void sync_all_kinetic_values(RuntimeState *gstate) {
  ExtParameter *p = &(gstate->timbre);
  for (uint8_t i = 1; i < ALL_PARAMETERS_NUM; i++) {
    if (!p->kinetic.mass.screen_locked) {
      p[i].kinetic.mass.value = p->kinetic.mass.value;
    }
    if (!p->kinetic.damping.screen_locked) {
      p[i].kinetic.damping.value = p->kinetic.damping.value;
    }
    if (!p->kinetic.stiffness.screen_locked) {
      p[i].kinetic.stiffness.value = p->kinetic.stiffness.value;
    }
  }
}
