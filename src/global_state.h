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
  ROW_CUSTOM, // chosen by the user, one set per layer
  ROW_NUM,
  ROW_EDIT_ENGINE, // hidden state edit engine
  ROW_EDIT_CUSTOM, // hidden state pick the parameters of the custom row
  ROW_PAGE_SELECT, // hidden state set all parameters page
};

// clang-format off
// (n, pp, sl, lbl, cc, pot, def, needs_filter, recv, hr, neutral)
// neutral is the value that means "no change", basically a kind of snap to center, and -1 is used to say none
#define EXT_PARAMS(X)                                                                                              \
  X(timbre,        PP_TIMBRE,      "tmb", "tmbr amt",      MIDI_TIMBRE,        POT_A, 0.4f,   false, false, true, -1.f)  \
  X(color,         PP_COLOR,       "clr", "colr amt",      MIDI_COLOR,         POT_B, 0.3f,   false, false, true, -1.f)  \
  X(cutoff,        PP_CUTOFF,      "ctf", "cutoff",        MIDI_CUTOFF,        POT_C, 1.0f,   true,  true,  true, -1.f)  \
  X(resonance,     PP_RESONANCE,   "res", "resonance",     MIDI_RESONANCE,     POT_B, 0.25f,  true,  true,  true, -1.f)  \
  X(timbre_mod,    PP_TIMBRE_MOD,  "tmd", "tmbr mod",      MIDI_TIMBRE_MOD,    POT_B, 0.f,    false, true,  true, -1.f)  \
  X(color_mod,     PP_COLOR_MOD,   "cld", "colr mod",      MIDI_COLOR_MOD,     POT_B, 0.f,    false, true,  true, -1.f)  \
  X(fm_mod,        PP_FM_MOD,      "fm",  "fm mod",        MIDI_FM_MOD,        POT_C, 0.f,    false, true,  true, -1.f)  \
  X(master_volume, PP_VOLUME,      "vol", "mast vol",      MIDI_MASTER_VOL,    POT_A, 0.7f,   false, true,  true, -1.f)  \
  X(env_attack,    PP_ATTACK,      "atk", "envl atk",      MIDI_ATTACK,        POT_A, 0.009f, false, true,  true, -1.f)  \
  X(env_release,   PP_RELEASE,     "rel", "envl rel",      MIDI_RELEASE,       POT_B, 0.01f,  false, true,  true, -1.f)  \
  X(unison_detune, PP_DETUNE,      "dtu", "unison detune", MIDI_UNISON_DETUNE, POT_C, 0.55f,  false, true,  true, 0.5f)  \
  X(panning,       PP_PAN,         "pan", "panning",       MIDI_PANNING,       POT_C, 0.5f,   false, true,  true, 0.5f)  \
  X(b1,            PP_B1,          "b1",  "b1",            MIDI_B1,            POT_B, 0.01f,  false, false, false, -1.f) \
  X(b2,            PP_B2,          "b2",  "b2",            MIDI_B2,            POT_C, 0.01f,  false, false, false, -1.f) \
  X(b3,            PP_B3,          "b3",  "b3",            MIDI_B3,            POT_C, 0.01f,  false, false, false, -1.f) \
  X(b4,            PP_B4,          "b4",  "b4",            MIDI_B4,            POT_C, 0.01f,  false, false, false, -1.f) \
  X(b5,            PP_B5,          "b5",  "b5",            MIDI_B5,            POT_C, 0.01f,  false, false, false, -1.f) \
  X(b6,            PP_B6,          "b6",  "b6",            MIDI_B6,            POT_C, 0.01f,  false, false, false, -1.f) \
  X(b7,            PP_B7,          "b7",  "b7",            MIDI_B7,            POT_C, 0.01f,  false, false, false, -1.f) \
  X(b8,            PP_B8,          "b8",  "b8",            MIDI_B8,            POT_C, 0.01f,  false, false, false, -1.f)

// (n, pp, sl, lbl, cc, pot, def, needs_filter, recv, hr, neutral)
// neutral is the value that means "no change", basically a kind of snap to center, and -1 is used to say none
#define PLAIN_PARAMS(X)                                                                                            \
  X(filter_type,    PP_FILTER_TYPE, "typ", "filt type",     MIDI_FILTER_TYPE,   POT_A, 0.f,    true,  true,  false, -1.f) \
  X(filter_amount,   PP_FILTER_AMOUNT, "amt", "filt amount",   MIDI_FILTER_AMOUNT,  POT_C, 0.5f,   true,  true,  true, 0.5f)  \
  X(gain,           PP_GAIN,        "gai", "gain",          MIDI_GAIN,          POT_B, 0.25f,  false, true,  true, -1.f)  \
  X(fm_slew,        PP_FM_SLEW,     "fsl", "fm slew",       MIDI_FM_SLEW,       POT_C, 0.05f,  false, true,  true, -1.f)  \
  X(spread,         PP_SPREAD,      "spr", "spread",        MIDI_SPREAD,        POT_C, 0.f,    false, true,  true, -1.f)  \
  X(spread_mode,    PP_SPREAD_MODE, "spm", "spread mode",   MIDI_SPREAD_MODE,   POT_C, 0.f,    false, true,  false, -1.f) \
  X(voice_mode,     PP_VOICE_MODE,  "vmd", "voice mode",    MIDI_VOICE_MODE,    POT_C, 0.f,    false, true,  false, -1.f) \
  X(ringmod_ratio,  PP_RINGMOD_RATIO, "rto", "rngmd ratio", MIDI_RINGMOD_RATIO, POT_C, 0.126f, false, true, true, (16.f / 127.f)) \
  X(ringmod_amount, PP_RINGMOD_AMOUNT, "rAm", "rngmd amount", MIDI_RINGMOD_AMOUNT, POT_C, 0.f, false, true, true, -1.f) \
  X(ringmod_sync,   PP_RINGMOD_SYNC,  "rSy", "rngmd sync",    MIDI_RINGMOD_SYNC,    POT_C, 0.f,    false, true,  false, -1.f)

// clang-format on

enum PotParam : uint8_t {
  PP_NONE,
// clang-format off
#define X(n, pp, ...) pp,
  EXT_PARAMS(X)
  PLAIN_PARAMS(X)
#undef X
  // clang-format on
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
  int8_t catchup_side; /* which side of the pots is the current value */       \
  float neutral

struct Parameter {
  BASE_PARAMETER;
};

#define ParameterNew(gpio_, midi_cc_, val_, neu_)                              \
  {.extended = false,                                                          \
   .value = val_,                                                              \
   .last_value = (uint8_t)val_,                                                \
   .smoothed = val_,                                                           \
   .gpio = gpio_,                                                              \
   .screen_locked = false,                                                     \
   .resolution_mode = RES_CATCHUP,                                             \
   .midi_cc = midi_cc_,                                                        \
   .neutral = neu_}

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

#define KINETIC_MASS_DEFAULT 0.2f
#define KINETIC_DAMPING_DEFAULT 0.4f
#define KINETIC_STIFFNESS_DEFAULT 0.4f

#define ExtParameterNew(gpio_, midi_cc_, val_, neu_)                           \
  {                                                                            \
    .extended = true, .value = val_, .last_value = (uint8_t)val_,              \
    .smoothed = val_, .gpio = gpio_, .screen_locked = false,                   \
    .resolution_mode = RES_CATCHUP, .midi_cc = midi_cc_, .neutral = neu_,      \
    .mode = POT_NORMAL, .locked = false,                                       \
    .kinetic = {                                                               \
        .mass =                                                                \
            {                                                                  \
                .extended = false,                                             \
                .value = KINETIC_MASS_DEFAULT,                                 \
                .last_value = (uint8_t)KINETIC_MASS_DEFAULT,                   \
                .smoothed = 0.2f,                                              \
                .gpio = gpio_,                                                 \
                .screen_locked = false,                                        \
                .resolution_mode = RES_CATCHUP,                                \
                .neutral = -1.f,                                               \
            },                                                                 \
        .damping =                                                             \
            {                                                                  \
                .extended = false,                                             \
                .value = KINETIC_DAMPING_DEFAULT,                              \
                .last_value = (uint8_t)KINETIC_DAMPING_DEFAULT,                \
                .smoothed = 0.4f,                                              \
                .gpio = gpio_,                                                 \
                .screen_locked = false,                                        \
                .resolution_mode = RES_CATCHUP,                                \
                .neutral = -1.f,                                               \
            },                                                                 \
        .stiffness =                                                           \
            {                                                                  \
                .extended = false,                                             \
                .value = KINETIC_STIFFNESS_DEFAULT,                            \
                .last_value = (uint8_t)KINETIC_STIFFNESS_DEFAULT,              \
                .smoothed = 0.4f,                                              \
                .gpio = gpio_,                                                 \
                .screen_locked = false,                                        \
                .resolution_mode = RES_CATCHUP,                                \
                .neutral = -1.f,                                               \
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
  PotParam custom_row[2][4];
  unsigned long catchup_moved_ms[4];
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

  // Parameters, in the order of the tables
  // the ExtParameter ones must be contiguous! Be careful! /!\ (mind the order)
#define X(n, ...) ExtParameter n;
  EXT_PARAMS(X)
#undef X
#define X(n, ...) Parameter n;
  PLAIN_PARAMS(X)
#undef X

  // Mapped pots
  Parameter *A;
  Parameter *B;
  Parameter *C;
  Parameter *D;

  volatile bool system_ready;
};

const char *const all_parameters[] = {
#define X(n, pp, sl, lbl, ...) lbl,
    EXT_PARAMS(X)
#undef X
};
constexpr uint8_t ALL_PARAMETERS_NUM =
    sizeof(all_parameters) / sizeof(all_parameters[0]);

static_assert(
    offsetof(RuntimeState, b8) - offsetof(RuntimeState, timbre) ==
        (ALL_PARAMETERS_NUM - 1) * sizeof(ExtParameter),
    "ExtParameters must be contiguous, in the same order than all_parameters");

// In the order of PotParam! /!\ (mind the order)
const char *const POT_PARAM_LABELS[PP_NUM] = {
    "-",
// clang-format off
#define X(n, pp, sl, ...) sl,
    EXT_PARAMS(X)
    PLAIN_PARAMS(X)
#undef X
    // clang-format on
};

// In the order of PotParam! /!\ (mind the order)
const char *const POT_PARAM_NAMES[PP_NUM] = {
    "-",
// clang-format off
#define X(n, pp, sl, lbl, ...) lbl,
    EXT_PARAMS(X)
    PLAIN_PARAMS(X)
#undef X
    // clang-format on
};

const PotParam POTS_ROWS[][4] = {
    {PP_TIMBRE, PP_COLOR, PP_CUTOFF, PP_RESONANCE},              // ROW_MAIN
    {PP_VOLUME, PP_GAIN, PP_PAN, PP_SPREAD},                     // ROW_GENERAL
    {PP_TIMBRE, PP_TIMBRE_MOD, PP_COLOR, PP_COLOR_MOD},          // ROW_TIMBRE
    {PP_FM_MOD, PP_FM_SLEW, PP_DETUNE, PP_VOICE_MODE},           // ROW_FM
    {PP_CUTOFF, PP_RESONANCE, PP_FILTER_AMOUNT, PP_FILTER_TYPE}, // ROW_FILTER
    {PP_ATTACK, PP_RELEASE, PP_CUTOFF, PP_RESONANCE},            // ROW_ENVELOPE
    {PP_SPREAD, PP_CUTOFF, PP_RESONANCE, PP_SPREAD_MODE},        // ROW_SPREAD
    {PP_B1, PP_B2, PP_B3, PP_B4},                                // ROW_B1_4
    {PP_B5, PP_B6, PP_B7, PP_B8},                                // ROW_B5_8
};
static_assert(
    sizeof(POTS_ROWS) / sizeof(POTS_ROWS[0]) == ROW_NUM - 2,
    "POTS_ROWS must have one entry for each row but engine and custom");

static inline const PotParam *pots_row_slots(const RuntimeState *gstate,
                                             PotsRow row) {
  return row == ROW_CUSTOM ? gstate->custom_row[gstate->pot_layer]
                           : POTS_ROWS[row - 1];
}

static inline float snap_to_neutral(const Parameter *p, float value,
                                    float step) {
  return (p->neutral >= 0.f && fabsf(value - p->neutral) <= step) ? p->neutral
                                                                  : value;
}

static inline Parameter *param_by_id(RuntimeState *gstate, PotParam id) {
  const bool filter = gstate->filter_enabled;
  switch (id) {
#define X(n, pp, sl, lbl, cc, pot, def, needs_filter, recv, hr, neu)           \
  case pp:                                                                     \
    return (needs_filter && !filter) ? NULL : (Parameter *)&(gstate->n);
    EXT_PARAMS(X)
    PLAIN_PARAMS(X)
#undef X
  default:
    return NULL;
  }
}

static inline const char *param_name(RuntimeState *gstate, const Parameter *p) {
  for (uint8_t id = 1; id < PP_NUM; id++)
    if (param_by_id(gstate, (PotParam)id) == p)
      return POT_PARAM_NAMES[id];
  return "-";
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
  const PotParam *slots = pots_row_slots(gstate, row);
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
  memset(gstate->custom_row, PP_NONE, sizeof(gstate->custom_row));
  memset(gstate->catchup_moved_ms, 0, sizeof(gstate->catchup_moved_ms));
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

  // clang-format off
#define X(n, pp, sl, lbl, cc, pot, def, flt, recv, hr, neu)                \
  gstate->n = ExtParameterNew(pot, cc, def, neu);
  EXT_PARAMS(X)
#undef X
#define X(n, pp, sl, lbl, cc, pot, def, flt, recv, hr, neu)                \
  gstate->n = ParameterNew(pot, cc, def, neu);
  PLAIN_PARAMS(X)
#undef X
  // clang-format on

  apply_row_mapping(gstate, gstate->layer_row[0]); // not locked at boot
  gstate->glob_settings_edit_param = NULL;
  gstate->system_ready = false;
}

static inline void set_screen_lock(Parameter *param, bool status) {
  param->screen_locked = status && param->resolution_mode != RES_RAW;
  param->catchup_side = 0;
}

static inline void lock_mapped_pots(RuntimeState *gstate, bool status) {
  Parameter *mapped[] = {gstate->A, gstate->B, gstate->C, gstate->D};
  for (Parameter *param : mapped)
    if (param)
      set_screen_lock(param, status);
}

static inline bool catchup_pot_moving(const RuntimeState *gstate, uint8_t i) {
  const Parameter *p[] = {gstate->A, gstate->B, gstate->C, gstate->D};
  return p[i] && p[i]->screen_locked && p[i]->resolution_mode == RES_CATCHUP &&
         p[i]->catchup_side != 0 && gstate->catchup_moved_ms[i] != 0 &&
         fabsf(p[i]->smoothed - p[i]->value) > CATCHUP_MODAL_HYST &&
         millis() - gstate->catchup_moved_ms[i] < CATCHUP_MODAL_MS;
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
  if (mode == RES_RAW)
    param->screen_locked = false;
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
#define X(n, ...) set_ext_param_resolution(&(gstate->n), mode);
  EXT_PARAMS(X)
#undef X
}

static inline void set_all_mode(RuntimeState *gstate, PotMode mode) {
#define X(n, ...) gstate->n.mode = mode;
  EXT_PARAMS(X)
#undef X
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
