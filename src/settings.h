/*
  LISA (v0.3.0)

  Copyright (c) 2026 Dr Schlange
  Licensed under GNU GPLv3

  Based on VIJA by Vadims Maksimovs (ledlaux.github.com)
*/
#pragma once
// clang-format off
#include <Arduino.h>
#include <pico/stdlib.h>
#include <LittleFS.h>
#include <ArduinoJson.h>
#include "constants_config.h"
#include "global_state.h"
// clang-format on

typedef struct __attribute__((packed)) {
#define X(n, ...) float n;
  EXT_PARAMS(X)
  PLAIN_PARAMS(X)
#undef X
#define X(n, ...) float n##_kin_mass, n##_kin_damping, n##_kin_stiffness;
  EXT_PARAMS(X)
#undef X
  int engine_idx;
  uint8_t midi_ch;
  uint8_t filter_enabled, midi_enabled, cv_mod1_enabled, cv_mod2_enabled;
  uint8_t oscilloscope_enabled;
  uint8_t enc_state;
  uint8_t custom_row[2][4];
} SettingsSnapshot;

static inline SettingsSnapshot snapshot_from(const RuntimeState *s) {
  SettingsSnapshot snap;
#define X(n, ...) snap.n = s->n.value;
  EXT_PARAMS(X)
  PLAIN_PARAMS(X)
#undef X
#define X(n, ...)                                                              \
  snap.n##_kin_mass = s->n.kinetic.mass.value;                                 \
  snap.n##_kin_damping = s->n.kinetic.damping.value;                           \
  snap.n##_kin_stiffness = s->n.kinetic.stiffness.value;
  EXT_PARAMS(X)
#undef X
  snap.engine_idx = s->engine_idx;
  snap.midi_ch = s->midi_ch;
  snap.filter_enabled = s->filter_enabled;
  snap.midi_enabled = s->midi_enabled;
  snap.cv_mod1_enabled = s->cv_mod1_enabled;
  snap.cv_mod2_enabled = s->cv_mod2_enabled;
  snap.oscilloscope_enabled = s->oscilloscope_enabled;
  snap.enc_state = (uint8_t)s->encoder.state;
  memcpy(snap.custom_row, s->custom_row, sizeof(snap.custom_row));
  return snap;
}

static SettingsSnapshot last_snapshot;

inline bool save_settings(const RuntimeState *gstate) {
  SettingsSnapshot current = snapshot_from(gstate);

  if (memcmp(&current, &last_snapshot, sizeof(SettingsSnapshot)) == 0) {
    return false;
  }

  if (!LittleFS.begin())
    return false;

  JsonDocument doc;
  doc["eng"] = gstate->engine_idx;
  doc["filt"] = gstate->filter_enabled;
  doc["mod"] = gstate->midi_enabled;
  doc["cv1"] = gstate->cv_mod1_enabled;
  doc["cv2"] = gstate->cv_mod2_enabled;
  doc["ch"] = gstate->midi_ch;
  doc["enc"] = (int)gstate->encoder.state;
  doc["osc"] = gstate->oscilloscope_enabled;
  JsonArray custom = doc["cust"].to<JsonArray>();
  for (int i = 0; i < 8; i++)
    custom.add((int)gstate->custom_row[i / 4][i % 4]);
#define X(n, ...) doc[#n] = gstate->n.value;
  EXT_PARAMS(X)
  PLAIN_PARAMS(X)
#undef X
#define X(n, ...)                                                              \
  doc[#n "_kin_mass"] = gstate->n.kinetic.mass.value;                          \
  doc[#n "_kin_damping"] = gstate->n.kinetic.damping.value;                    \
  doc[#n "_kin_stiffness"] = gstate->n.kinetic.stiffness.value;
  EXT_PARAMS(X)
#undef X

  File f = LittleFS.open(SETTINGS_FILE, "w");
  if (!f)
    return false;

  if (serializeJson(doc, f) != 0) {
    last_snapshot = current;
  }
  f.close();
  return true;
}

inline void load_settings(RuntimeState *gstate) {
  if (!LittleFS.begin() || !LittleFS.exists(SETTINGS_FILE))
    return;

  File f = LittleFS.open(SETTINGS_FILE, "r");
  if (!f)
    return;

  JsonDocument doc;
  DeserializationError err = deserializeJson(doc, f);
  f.close();
  if (err)
    return;

  gstate->engine_idx = doc["eng"] | 1;
  gstate->filter_enabled = doc["filt"] | true;
  gstate->midi_enabled = doc["mod"] | true;
  gstate->cv_mod1_enabled = doc["cv1"] | false;
  gstate->cv_mod2_enabled = doc["cv2"] | false;
  gstate->midi_ch = doc["ch"] | 1;
  gstate->encoder.state = (EncoderState)(doc["enc"] | 0);
  gstate->oscilloscope_enabled = doc["osc"] | true;
  for (int i = 0; i < 8; i++) {
    const int id = doc["cust"][i] | 0;
    gstate->custom_row[i / 4][i % 4] = (PotParam)(id < PP_NUM ? id : PP_NONE);
  }
#define X(n, pp, sl, lbl, cc, pot, def, ...)                                   \
  gstate->n.value = doc[#n] | (float)(def);
  EXT_PARAMS(X)
  PLAIN_PARAMS(X)
#undef X
#define X(n, ...)                                                              \
  gstate->n.kinetic.mass.value = doc[#n "_kin_mass"] | KINETIC_MASS_DEFAULT;   \
  gstate->n.kinetic.damping.value =                                            \
      doc[#n "_kin_damping"] | KINETIC_DAMPING_DEFAULT;                        \
  gstate->n.kinetic.stiffness.value =                                          \
      doc[#n "_kin_stiffness"] | KINETIC_STIFFNESS_DEFAULT;
  EXT_PARAMS(X)
#undef X

  last_snapshot = snapshot_from(gstate);
  SCHEDULE_REFRESH(gstate);
}

static inline bool setup_LittleFS() {
  bool fs_ready = false;
  // LittleFS.format();
  if (!LittleFS.begin()) {
    DEBUG_PRINTLN("LittleFS Mount Failed. Attempting to format...");
    LittleFS.format();
    if (LittleFS.begin()) {
      DEBUG_PRINTLN("LittleFS Formatted and Mounted successfully.");
      return true;
    } else {
      DEBUG_PRINTLN(
          "LittleFS Critical Error: Hardware issue or Flash size not set!");
      return false;
    }
  }
  DEBUG_PRINTLN("LittleFS Mounted.");
  return true;
}

#include "ui.h"
static inline void handle_save(RuntimeState *gstate) {
  // handle long press at global level (whatever the display mode)
  if (gstate->encoder_status == LONG_PRESSED) {
    if (save_settings(gstate)) {
      gstate->show_saved_flag = true;
      gstate->saved_start_time = millis();
    }
  }
#if USE_SCREEN
  saved_feedback(gstate);
#endif
}
