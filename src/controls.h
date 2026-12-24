/*
  LISA (v0.3.0)

  Copyright (c) 2026 Dr Schlange
  Licensed under GNU GPLv3

  CV modulation modes from VIJA by Vadims Maksimovs (ledlaux.github.com)
*/
#pragma once
// clang-format off
#include "constants_config.h"
#include "midi.h"
#include "encoder.h"
#include "global_state.h"
#include <cstdint>
// clang-format on

#define CLOSENESS 0.01f
#define SMOOTH_POT 0.10f // was 0.06f

static inline int8_t catchup_side_of(float pot, float value) {
  return pot > value ? 1 : -1;
}

static inline bool catchup_reached(float pot, float value, int8_t side) {
  return (pot - value) * side <= CLOSENESS;
}

static inline uint8_t peek_pot_quantized(Parameter *param, float raw_value,
                                         float smoothing_factor) {
  if (param == NULL) {
    return 0;
  }

  // smoothing the noise
  param->smoothed += (raw_value - param->smoothed) * smoothing_factor;
  if (param->smoothed > 0.999f)
    param->smoothed = 1.0f;
  if (param->smoothed < 0.001f)
    param->smoothed = 0.0f;

  // quantizing for comparison
  return (uint8_t)(param->smoothed * 127.f);
}

static inline void handle_pot_parameter(Parameter *param, RuntimeState *gstate,
                                        float raw_value,
                                        float smoothing_factor) {
  if (param == NULL) {
    return;
  }

  // First poll since the lock
  if (param->screen_locked && param->resolution_mode == RES_CATCHUP &&
      param->catchup_side == 0) {
    param->smoothed = raw_value;
    param->catchup_side = catchup_side_of(raw_value, param->value);
  }

  // quantizing for comparison
  uint8_t quantized = peek_pot_quantized(param, raw_value, smoothing_factor);
  if (quantized != param->last_value) {
    if (param->screen_locked && param->resolution_mode == RES_CATCHUP) {
      // catchup! The pot reached the value, or crossed it since the lock
      if (catchup_reached(param->smoothed, param->value, param->catchup_side)) {
        param->screen_locked = false;
        param->catchup_side = 0;
      }
      return;
    }
    param->last_value = quantized;

    // Kinetic movement
    if (param->extended && ((ExtParameter *)param)->mode == POT_KINETIC) {
      ExtParameter *p = (ExtParameter *)param;
      float diff = (param->smoothed - p->kinetic.last_pos) * 20.f;
      p->kinetic.velocity += diff;
      p->kinetic.last_pos = param->smoothed;
      p->kinetic.last_move_time = millis();
      param->value = param->smoothed;
    }

    param->value = snap_to_neutral(param, param->smoothed, POT_SNAP_STEP);
    if (param->extended) {
      send_midi_cc(((ExtParameter *)param)->midi_cc, quantized,
                   gstate->midi_ch);
    }

    SCHEDULE_REFRESH(gstate);
  }
}

static inline void update_kinetic_physics(RuntimeState *gstate,
                                          ExtParameter *param) {
  if (param->mode != POT_KINETIC)
    return;
  uint32_t now = micros();
  uint32_t dt_us = now - param->kinetic.last_update_time;
  param->kinetic.last_update_time = now;
  if (dt_us == 0)
    return;
  if (dt_us > 20000)
    dt_us = 20000;

  // Reduce dt step
  float dt = dt_us * 1e-6f;

  if (dt <= 0.f)
    return;

  float error = param->smoothed - param->value;
  float velocity = param->kinetic.velocity;

  if (fabsf(error) < 1e-2f && fabsf(velocity) < 1e-4f) {
    param->value = param->smoothed;
    param->kinetic.velocity = 0.f;
    return;
  }
  float k = param->kinetic.stiffness.value * 100.f;
  if (k < 1.0f)
    k = 1.0f; // never let stiffness=0 leave the mass with zero spring force
  float c = param->kinetic.damping.value * 2.5f;
  float inv_m = 1.f / (0.01f + (param->kinetic.mass.value * 0.5f));

  // Compute spring force & damping
  float spring_force = error * k;
  float damping_force = -param->kinetic.velocity * c;

  // Acceleration (a = F / m)
  float acceleration = (spring_force + damping_force) * inv_m;

  // Euler integration
  velocity += acceleration * dt;
  float next_value = param->value + (velocity * dt);

  if (next_value > 1.0f) {
    next_value = 1.0f;
    velocity *= -0.2f; // bounce against the limit
  } else if (next_value < 0.0f) {
    next_value = 0.0f;
    velocity *= -0.2f; // bounce against the limit
  }
  param->value = next_value;
  param->kinetic.velocity = velocity;

  const uint8_t midi_value = (uint8_t)(param->value * 127.f);
  const uint8_t last_midi = param->kinetic.last_midi_send;
  // limit senf freq, seems to block the device otherwise when too much
  // oscillation
  if (midi_value != last_midi) {
    send_midi_cc(param->midi_cc, midi_value, gstate->midi_ch);
    param->kinetic.last_midi_send = midi_value;
  }
}

static inline void track_catchup_motion(RuntimeState *gstate) {
  static const Parameter *tracked[4];
  static float anchor[4];
  static bool was_moving = false;
  Parameter *mapped[] = {gstate->A, gstate->B, gstate->C, gstate->D};
  bool moving = false;
  for (uint8_t i = 0; i < 4; i++) {
    Parameter *p = mapped[i];
    const bool waiting = p && p->screen_locked &&
                         p->resolution_mode == RES_CATCHUP &&
                         p->catchup_side != 0;
    if (!waiting) {
      tracked[i] = NULL;
      continue;
    }
    if (tracked[i] != p) {
      tracked[i] = p;
      anchor[i] = p->smoothed;
      gstate->catchup_moved_ms[i] = 0;
      continue;
    }
    if (fabsf(p->smoothed - anchor[i]) > CATCHUP_MODAL_HYST) {
      anchor[i] = p->smoothed;
      gstate->catchup_moved_ms[i] = millis();
      SCHEDULE_REFRESH(gstate);
    }
    moving |= catchup_pot_moving(gstate, i);
  }
  if (moving != was_moving) {
    was_moving = moving;
    SCHEDULE_REFRESH(gstate);
  }
}

void handle_control(RuntimeState *gstate) {
  static float smoothT = 0.5f;
  static float smoothC = 0.5f;
  static float smoothTMod = 0.0f;
  static float smoothCMod = 0.0f;
  static float smoothCut = 0.5f;
  static float smoothRes = 0.25f;
  static unsigned long last_pot_read = 0;

  if (millis() - last_pot_read <= POT_READ_POLL_MS) {
    return;
  }

  last_pot_read = millis();

  if (NUM_POTS == 0)
    return;

#ifdef POT_SWITCH_PIN
  static uint8_t switch_count = 0;
  static bool switch_on = false;
  if (digitalRead(POT_SWITCH_PIN) == LOW) {
    switch_count = min<uint8_t>(switch_count + 1, 3);
  } else {
    switch_count = switch_count ? switch_count - 1 : 0;
  }
  const bool now_on = switch_on ? switch_count > 0 : switch_count >= 3;
  if (now_on != switch_on) {
    switch_on = now_on;
    send_midi_cc(MIDI_POT_SWITCH, switch_on ? 127 : 0, gstate->midi_ch);
    set_pot_layer(gstate, switch_on ? 1 : 0);
  }
#endif

  static bool editing_custom = false;
  static bool moved[4];
  static float anchor[4];
  if (gstate->display_state == ALL_PARAMS_MODE &&
      gstate->pots_row_state == ROW_EDIT_CUSTOM) {
    const uint8_t gpios[4] = {POT_A, POT_B, POT_C, POT_D};
    for (int i = 0; i < NUM_POTS; i++) {
      const float raw = analogRead(gpios[i]) / 1023.0f;
      if (!editing_custom) {
        anchor[i] = raw;
        moved[i] = false;
      } else if (moved[i] || fabsf(raw - anchor[i]) > 0.03f) {
        moved[i] = true;
        gstate->custom_row[gstate->pot_layer][i] =
            (PotParam)min((int)(raw * (int)PP_NUM), (int)PP_NUM - 1);
        SCHEDULE_REFRESH(gstate);
      }
    }
    editing_custom = true;
    return;
  }
  editing_custom = false;
  track_catchup_motion(gstate);

  float rT = analogRead(POT_A) / 1023.0f;
  float rC = analogRead(POT_B) / 1023.0f;
  float srcT = analogRead(POT_C) / 1023.0f;
#if NUM_POTS >= 4
  float srcC = analogRead(POT_D) / 1023.0f;
#else
  float srcC = 0.5f;
#endif

  if (!gstate->midi_enabled) {
    if (gstate->timbre.locked || gstate->color.locked ||
        gstate->cutoff.locked || gstate->resonance.locked) {
      gstate->timbre.locked = false;
      gstate->color.locked = false;
      gstate->cutoff.locked = false;
      gstate->resonance.locked = false;
      SCHEDULE_REFRESH(gstate);
    }
  }

  if (gstate->display_state == GLOBAL_SETTINGS &&
      gstate->glob_settings_edit_param == NULL &&
      glob_get_pot_mode(gstate) == POT_KINETIC) {
    sync_all_kinetic_values(gstate);
  }

  if (gstate->display_state != GLOBAL_SETTINGS) {
    ExtParameter *p = &(gstate->timbre);
    for (int i = 0; i < ALL_PARAMETERS_NUM; i++) {
      if (p[i].mode == POT_KINETIC) {
        update_kinetic_physics(gstate, &p[i]);
      }
    }
  }

  if (gstate->cv_mod1_enabled) {
    // --- Smooth the potentiometer inputs (depth controls) ---
    smoothT += (rT - smoothT) * 0.15f;
    smoothC += (rC - smoothC) * 0.15f;

    // --- Smooth the modulation sources ---
    smoothTMod += (srcT - smoothTMod) * 0.1f; // slower smoothing
    smoothCMod += (srcC - smoothCMod) * 0.1f;

    // --- Apply modulation depth with soft scaling ---
    gstate->timbre_mod.value +=
        ((smoothT * smoothTMod) - gstate->timbre_mod.value) * 0.05f;
    gstate->color_mod.value +=
        ((smoothC * smoothCMod) - gstate->color_mod.value) * 0.05f;

    // --- Set base values for other modes ---
    gstate->timbre.value = 0.5f;
    gstate->color.value = 0.5f;
    SCHEDULE_REFRESH(gstate);

  } else if (gstate->midi_enabled) {
    if (NUM_POTS >= 1)
      handle_pot_parameter(gstate->A, gstate, rT, SMOOTH_POT);
    if (NUM_POTS >= 2)
      handle_pot_parameter(gstate->B, gstate, rC, SMOOTH_POT);
  }

  if (NUM_POTS >= 3 && gstate->C) {
    handle_pot_parameter(gstate->C, gstate, srcT, SMOOTH_POT);
  }

  // Pot D, unless the 4th input is a CV
  if (!gstate->cv_mod1_enabled && !gstate->cv_mod2_enabled) {
#if NUM_POTS >= 4
    handle_pot_parameter(gstate->D, gstate, srcC, SMOOTH_POT);
#endif
  }

  else if (gstate->cv_mod2_enabled) {
    smoothT += (rT - smoothT) * 0.08f;
    smoothC += (rC - smoothC) * 0.08f;
    gstate->timbre.value = smoothT;
    gstate->color.value = smoothC;

    gstate->color.value = smoothC;

    // --- 2. Rolling Average Filter ---
    static float historyT[16];
    static float historyC[16];
    static int histIdx = 0;

    historyT[histIdx] = srcT;
    historyC[histIdx] = srcC;
    histIdx = (histIdx + 1) % 16;

    float avgT = 0, avgC = 0;
    for (int i = 0; i < 16; i++) {
      avgT += historyT[i];
      avgC += historyC[i];
    }
    avgT /= 16.0f;
    avgC /= 16.0f;

    smoothTMod += (avgT - smoothTMod) * 0.05f;
    smoothCMod += (avgC - smoothCMod) * 0.05f;

    // --- 3. Strict Deadzone ---
    const float CV_DEADZONE = 0.15f;
    bool cvT_active = (smoothTMod > CV_DEADZONE);
    bool cvC_active = (smoothCMod > CV_DEADZONE);

    // --- 4. Large-Band Hysteresis for Engines ---
    static float lockT = -1.0f;
    const float ENG_HYST = 0.10f;

    if (cvT_active) {
      if (fabsf(smoothTMod - lockT) > ENG_HYST) {
        float norm = (smoothTMod - CV_DEADZONE) / (1.0f - CV_DEADZONE);
        int new_idx = (int)(norm * (float)NUM_ENGINES);
        new_idx = constrain(new_idx, 0, NUM_ENGINES - 1);

        if (new_idx != gstate->engine_idx) {
          gstate->engine_idx = new_idx;
          lockT = smoothTMod;
          SCHEDULE_REFRESH(gstate);
        }
      }
    } else {
      lockT = -1.0f;
    }

    // --- 5. Large-Band Hysteresis for FM ---
    static float lockC = 0.0f;
    const float FM_HYST = 0.1f;

    if (cvC_active) {
      if (fabsf(smoothCMod - lockC) > FM_HYST) {
        float target_fm = (smoothCMod - CV_DEADZONE) / (1.0f - CV_DEADZONE);
        gstate->fm_mod.value = constrain(target_fm, 0.0f, 1.0f);
        lockC = smoothCMod;
      }
    } else {
      gstate->fm_mod.value *= 0.5f;
      if (gstate->fm_mod.value < 0.01f) {
        gstate->fm_mod.value = 0.0f;
        lockC = 0.0f;
      }
    }

    gstate->timbre.locked = false;
    gstate->color.locked = false;
  } else if (!gstate->midi_enabled) {
    smoothT += (rT - smoothT) * 0.08f;
    smoothC += (rC - smoothC) * 0.08f;
    gstate->timbre.value = smoothT;
    gstate->color.value = smoothC;
    gstate->color.value = smoothC;

    // Zero out all CV-related variables
    // gstate->timbre.value = 0.0f;
    // gstate->color_mod.value = 0.0f;
    // gstate->fm_mod = 0.0f;

    gstate->timbre.locked = false;
    gstate->color.locked = false;
    gstate->resonance.locked = false;
    gstate->cutoff.locked = false;
    SCHEDULE_REFRESH(gstate);
  }
}
