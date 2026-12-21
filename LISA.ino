
/*
  LISA (v0.3.0)

  Original work on VIJA:
  Copyright (c) 2025 Vadims Maksimovs

  Modifications:
  Copyright (c) 2026 Dr Schlange

  This file has been modified from the original version VIJA v1.0.2.
  Licensed under GNU GPLv3.

  Raspberry PICO polyphonic synthesizer based on Mutable Instruments Braids
  macro oscillator in semi-modular format.

  Features:
  - 40+ digital oscillator engines
  - Polyphonic, per-sample AR envelopes
  - USB or UART MIDI input
  - Filter (SVF)
  - OLED display with menu system & oscilloscope
  - Synth controls via potentiometers or MIDI CC

  Hardware:
  - RP2040 or RP2350 board, I2S PCM5102 DAC, SSD1306 OLED, rotary encoder with
  button, 2 pots, 2 cv jacks or 2 more pots
  - MIDI via USB or UART

  For this project I use RP2040 Zero model, so adjust GPIO numbers to your
  board.

  Compilation:

  RP2040: - Optimize: Optimize Even More (-O3)
          - CPU Speed: 200-240mhz (Overclock) depending on the sample rate and
  needed voice count
          - Sample rate:
            * 32000 (up to 12 voices in polyphonic mode depending on
  the engine, 6 voices in unison mode)
            * 44100 (up to 10 voices in polyphonic mode
  depending on the engine,5 voices in unison mode)
            * 48000 (up to 8 voices in
  polyphonic mode depending on the engine, 4 voices in unison mode)
            * 96000 (up to
  4 voices in polyphonic mode depending on the engine, 2 voices in unison mode)
  RP2350:  (technically working but not yet tested myself)
         - Optimize: Optimize Even More (-O3)
         - Sample rate: 48000

  Software:
  - BRAIDS and STMLIB libraries ported by Mark Washeim:
    https://github.com/poetaster/arduinoMI
    MIT License

  - stmlib, braids source libs
    Copyright (c) 2020 (emilie.o.gillet@gmail.com)
    MIT License
*/
// clang-format off
#include <Arduino.h>
#include <I2S.h>
#include <STMLIB.h>
#include <BRAIDS.h>
#include <pico/stdlib.h>
#include "src/constants_config.h"
#include "src/freezedebug.h"
#include "src/voices.h"
#include "src/encoder.h"
#include "src/global_state.h"
#include "src/midi.h"
#define USB_AUDIO_SKETCH
#include "src/usb_audio.h"
#include "src/hrprotocol.h"
#include "src/features.h"
#include "src/ui.h"
#include "src/controls.h"
#include "src/settings.h"
// clang-format on

// Synth states & global vars
#if USE_SCREEN
static UIState ui_state = UIStateNew();
#endif

// static RuntimeState runtime_state = GlobalStateNew();
static RuntimeState runtime_state;
static VoiceAllocator voices(&runtime_state);

static I2S i2s_output(OUTPUT);

#if DEBUG
static volatile uint32_t dbg_audio_max_us = 0, dbg_audio_late = 0,
                         dbg_i2s_underflows = 0;
#define AUDIO_BLOCK_BUDGET_US                                                  \
  ((uint32_t)(AUDIO_BLOCK * 1000000ull / SAMPLE_RATE))
#endif

// Audio engine
void __not_in_flash_func(update_audio)() {
  FREEZE_CORE1_TICK();
#if DEBUG
  const uint32_t dbg_t0 = time_us_32();
  if (i2s_output.getUnderflow())
    dbg_i2s_underflows++;
#endif

  if (runtime_state.engine_idx != runtime_state.last_engine_idx) {
    bool use_streaming =
        (runtime_state.engine_idx >= braids::MACRO_OSC_SHAPE_LAST);
    voices.setLiveMode(use_streaming);
    if (!use_streaming) {
      voices.setEngine((braids::MacroOscillatorShape)runtime_state.engine_idx);
    }
    runtime_state.last_engine_idx = runtime_state.engine_idx;
  }

  static int32_t mix_l[AUDIO_BLOCK];
  static int32_t mix_r[AUDIO_BLOCK];
  memset(mix_l, 0, sizeof(mix_l));
  memset(mix_r, 0, sizeof(mix_r));

#if PROF_ENABLED
  const uint32_t prof_block_t0 = PROF_NOW();
  voices.renderAllVoices(mix_l, mix_r);
  prof_block_cycles += PROF_NOW() - prof_block_t0;
  prof_blocks++;
#else
  voices.renderAllVoices(mix_l, mix_r);
#endif

#if USE_SCREEN
  scope_fill(&ui_state, mix_l, runtime_state.oscilloscope_enabled);
#endif
  // features_compute_peak(mix_l, AUDIO_BLOCK);

  static int32_t pan_slew = Q15(runtime_state.panning.value);
  const int32_t pan_t = Q15(runtime_state.panning.value);
  SLEW_Q15(pan_slew, pan_t, SLEW_COEF_PAN);
  const uint8_t idx = (uint8_t)MUL_Q15(pan_slew, 63);

  static uint32_t frames[AUDIO_BLOCK];
  for (int i = 0; i < AUDIO_BLOCK; i++) {
    const int16_t sl = constrain(mix_l[i], -Q15_ONE, Q15_ONE);
    const int16_t sr = constrain(mix_r[i], -Q15_ONE, Q15_ONE);
    int16_t s_left = (int16_t)MUL_Q15(sl, braids::wav_sine[64 - idx]);
    int16_t s_right = (int16_t)MUL_Q15(sr, braids::wav_sine[idx]);
    frames[i] = ((uint32_t)(uint16_t)s_left << 16) | (uint16_t)s_right;
  }
#if DEBUG
  const uint32_t dbg_us = time_us_32() - dbg_t0;
  if (dbg_us > dbg_audio_max_us)
    dbg_audio_max_us = dbg_us;
  if (dbg_us > AUDIO_BLOCK_BUDGET_US)
    dbg_audio_late++;
#endif
  i2s_output.write((const uint8_t *)frames, sizeof(frames));
  usb_audio_push(frames);
}

void handle_menu(RuntimeState *gstate) {
  Encoder *encoder = &(gstate->encoder);

  const int8_t step = encoder_decode_step(encoder);
  if (step) {
    // Encoder rotation reaction depending on display state
    switch (gstate->display_state) {
    case ENGINE_SELECT_MODE:
      gstate->engine_idx =
          (gstate->engine_idx + step + NUM_ENGINES) % NUM_ENGINES;
      send_midi_cc(MIDI_ENGINE_SEL,
                   (uint8_t)((gstate->engine_idx * 127.f) / (NUM_ENGINES - 1)),
                   gstate->midi_ch);
      SCHEDULE_REFRESH(gstate);
      break;

    case ENGINE_SETTINGS_CONFIG:
      switch (encoder->state) {
      case VOLUME_ADJUST:
        gstate->master_volume.value =
            constrain(gstate->master_volume.value + step * 0.01f, 0.f, 1.f);
        break;
      case ATTACK_ADJUST:
        gstate->env_attack.value =
            constrain(gstate->env_attack.value + step * 0.01f, 0.001f, 1.f);
        break;
      case RELEASE_ADJUST:
        gstate->env_release.value =
            constrain(gstate->env_release.value + step * 0.01f, 0.0f, 1.f);
        break;
      case FILTER_TOGGLE:
        gstate->filter_enabled = !gstate->filter_enabled;
        gstate->cv_mod1_enabled = false;
        gstate->cv_mod2_enabled = false;
        break;
      case MIDI_MOD:
        gstate->midi_enabled = !gstate->midi_enabled;
        break;
      case CV_MOD1:
        gstate->cv_mod1_enabled = !gstate->cv_mod1_enabled;
        gstate->filter_enabled = false;
        gstate->cv_mod2_enabled = false;
        break;
      case CV_MOD2:
        gstate->cv_mod2_enabled = !gstate->cv_mod2_enabled;
        gstate->cv_mod1_enabled = false;
        gstate->filter_enabled = false;
        break;
      case MIDI_CH:
        gstate->midi_ch = constrain(gstate->midi_ch + step, 1, 16);
        break;
      case SCOPE_TOGGLE:
        TOGGLE_OSCILLOSCOPE(gstate);
        if (IS_OSCILLOSCOPE_OFF(gstate) && IS_OSCILLOSCOPE_MODE(gstate)) {
          gstate->display_state = ENGINE_SELECT_MODE;
#if USE_SCREEN
          ui_state.scope_ready = false;
#endif
        }
        break;
      default:
        gstate->display_state = ENGINE_SELECT_MODE;
        gstate->midi_enabled = true;
        gstate->cv_mod1_enabled = false;
        gstate->cv_mod2_enabled = false;
        gstate->filter_enabled = false;
        SCHEDULE_REFRESH(gstate);
        break;
      }
      SCHEDULE_REFRESH(gstate);
      break;

    case OSCILLOSCOPE_MODE:
      gstate->display_state = ENGINE_SELECT_MODE;
      SCHEDULE_REFRESH(gstate);
      break;

    case ALL_PARAMS_MODE:
      // lock the already mapped pots
      lock_mapped_pots(gstate, true);
      if (gstate->pots_row_state == ROW_EDIT_ENGINE) {
        gstate->engine_idx =
            (gstate->engine_idx + step + NUM_ENGINES) % NUM_ENGINES;
      } else if (gstate->pots_row_state != ROW_EDIT_CUSTOM) {
        const int next_row = (int)(((uint8_t)gstate->pots_row_state) - step);
        gstate->pots_row_state =
            (PotsRow)(next_row < 0 ? ROW_NUM - 1 : next_row % ROW_NUM);
        if (gstate->pots_row_state != ROW_ENGINE_SELECT) {
          gstate->layer_row[gstate->pot_layer] = gstate->pots_row_state;
          apply_row_mapping(gstate, gstate->pots_row_state);
          lock_mapped_pots(gstate, true);
        }
      }
      SCHEDULE_REFRESH(gstate);
      break;
    case GLOBAL_SETTINGS:
      ExtParameter *main_parameter = gstate->glob_settings_edit_param;
      const PotMode pot_mode = glob_get_pot_mode(gstate);
      const ResolutionMode res_mode = glob_get_res_mode(gstate);
      const int8_t param_offset =
          main_parameter == NULL ? -1 : main_parameter - &(gstate->timbre);
      switch (gstate->glob_settings_state) {
      case SETTING_EDIT_RES:
        if (res_mode == RES_UNKNOWN) {
          set_resolution_mode(gstate, RES_CATCHUP);
        } else {
          set_resolution_mode(
              gstate, (ResolutionMode)((((uint8_t)res_mode) + step + RES_NUM) %
                                       RES_NUM));
        }
        break;
      case SETTING_EDIT_MODE:
        if (pot_mode == POT_UNKNOWN) {
          set_pot_mode(gstate, POT_NORMAL);
        } else {
          set_pot_mode(gstate,
                       (PotMode)((((uint8_t)pot_mode) + step + POT_MODE_NUM) %
                                 POT_MODE_NUM));
        }
        break;
      case SETTING_EDIT_PARAMETER:
        if (param_offset + step >= ALL_PARAMETERS_NUM) {
          gstate->glob_settings_edit_param =
              (&(gstate->timbre)) + (ALL_PARAMETERS_NUM - 1);
        } else if (param_offset + step < 0) {
          gstate->glob_settings_edit_param = NULL;
        } else {
          gstate->glob_settings_edit_param =
              (main_parameter == NULL ? &(gstate->timbre) - 1
                                      : main_parameter) +
              step;
        }
        break;
      default:
        gstate->glob_settings_state =
            (GlobalSettings)((((uint8_t)gstate->glob_settings_state) +
                              SETTING_NUM - step) %
                             SETTING_NUM);
        break;
      }
      if (glob_get_pot_mode(gstate) == POT_KINETIC) {
        if (gstate->glob_settings_edit_param == NULL) {
          map_pots(gstate, &(gstate->timbre.kinetic.mass),
                   &(gstate->timbre.kinetic.damping),
                   &(gstate->timbre.kinetic.stiffness));
          lock_mapped_pots(gstate, true);
        } else {
          map_pots(gstate, &(gstate->glob_settings_edit_param->kinetic.mass),
                   &(gstate->glob_settings_edit_param->kinetic.damping),
                   &(gstate->glob_settings_edit_param->kinetic.stiffness));
          lock_mapped_pots(gstate, true);
        }
      }
      SCHEDULE_REFRESH(gstate);
      break;
    }
  }

  const EncoderStatus status = gstate->encoder_status;
  if (status == DBL_PRESSED) {
    switch (gstate->display_state) {
    case OSCILLOSCOPE_MODE:
      gstate->display_state = ENGINE_SETTINGS_CONFIG;
      gstate->encoder.state =
          (EncoderState)((gstate->encoder.state + 1) % ENCODER_STATE_NUM);
      SCHEDULE_REFRESH(gstate);
      break;
    case ENGINE_SETTINGS_CONFIG:
      gstate->display_state = GLOBAL_SETTINGS;
      if (glob_get_pot_mode(gstate) == POT_KINETIC) {
        if (gstate->glob_settings_edit_param == NULL) {
          map_pots(gstate, &(gstate->timbre.kinetic.mass),
                   &(gstate->timbre.kinetic.damping),
                   &(gstate->timbre.kinetic.stiffness));
          lock_mapped_pots(gstate, true);
        } else {
          map_pots(gstate, &(gstate->glob_settings_edit_param->kinetic.mass),
                   &(gstate->glob_settings_edit_param->kinetic.damping),
                   &(gstate->glob_settings_edit_param->kinetic.stiffness));
          lock_mapped_pots(gstate, true);
        }
      }
      SCHEDULE_REFRESH(gstate);
      break;
    case GLOBAL_SETTINGS:
      gstate->display_state = ENGINE_SETTINGS_CONFIG;
      gstate->glob_settings_state = SETTING_PARAMETER;
      apply_row_mapping(gstate, gstate->layer_row[gstate->pot_layer]);
      lock_mapped_pots(gstate, true);
      SCHEDULE_REFRESH(gstate);
      break;
    case ALL_PARAMS_MODE:
      gstate->display_state = OSCILLOSCOPE_MODE; // the mapping stays
      SCHEDULE_REFRESH(gstate);
      break;
    }
  }

  if (status == PRESSED) {
    // Encoder sw press reaction depending on the mode
    switch (gstate->display_state) {
    case ENGINE_SELECT_MODE:
      gstate->display_state = ENGINE_SETTINGS_CONFIG;
      gstate->encoder.state = VOLUME_ADJUST;
      SCHEDULE_REFRESH(gstate);
      break;

    case ENGINE_SETTINGS_CONFIG:
      gstate->encoder.state =
          (EncoderState)((gstate->encoder.state + 1) % ENCODER_STATE_NUM);
      SCHEDULE_REFRESH(gstate);
      break;

    case OSCILLOSCOPE_MODE:
      gstate->display_state = ALL_PARAMS_MODE;
      gstate->pots_row_state = gstate->layer_row[gstate->pot_layer];
      SCHEDULE_REFRESH(gstate);
      break;

    case ALL_PARAMS_MODE:
      switch (gstate->pots_row_state) {
      case ROW_ENGINE_SELECT:
        gstate->pots_row_state = ROW_EDIT_ENGINE;
        break;
      case ROW_EDIT_ENGINE:
        gstate->pots_row_state = ROW_ENGINE_SELECT;
        break;
      case ROW_CUSTOM:
        gstate->pots_row_state = ROW_EDIT_CUSTOM;
        map_pots(gstate, NULL, NULL, NULL);
        break;
      case ROW_EDIT_CUSTOM:
        gstate->pots_row_state = ROW_CUSTOM;
        apply_row_mapping(gstate, ROW_CUSTOM);
        lock_mapped_pots(gstate, true);
        break;
      default:
        lock_mapped_pots(gstate, !mapped_pots_locked(gstate));
        break;
      }
      SCHEDULE_REFRESH(gstate);
      break;
    case GLOBAL_SETTINGS:
      if (gstate->glob_settings_state > SETTING_NUM) {
        gstate->glob_settings_state =
            (GlobalSettings)(((uint8_t)gstate->glob_settings_state) -
                             (SETTING_NUM + 1));
      } else {
        // switch to the edit hidden state
        gstate->glob_settings_state =
            (GlobalSettings)(((uint8_t)gstate->glob_settings_state) +
                             (SETTING_NUM + 1));
      }
      SCHEDULE_REFRESH(gstate);
      break;
    }
  }
}

// ==============================
// Setup and main loop for Core0
// ==============================
#if DEBUG
static inline void setup_debug_serial() { Serial.begin(115200); }
#endif

static inline void setup_serial() {
  Serial1.setRX(MIDI_UART_RX);
  Serial1.begin(31250);
}

static inline void setup_USB() {
  TinyUSBDevice.setManufacturerDescriptor("dr-schlange");
  TinyUSBDevice.setProductDescriptor("LISA Synth");
#if PICO_RP2350
  TinyUSBDevice.setSerialDescriptor("NLYHW_01");
#else
  TinyUSBDevice.setSerialDescriptor("NLYHW_00");
#endif
}

static inline void setup_pins() {
  pinMode(ENCODER_CLK, INPUT_PULLUP);
  pinMode(ENCODER_DT, INPUT_PULLUP);
  pinMode(ENCODER_SW, INPUT_PULLUP);
#ifdef POT_SWITCH_PIN
  pinMode(POT_SWITCH_PIN, INPUT_PULLUP);
#endif
}

#if DEBUG_FREEZE
// Shows on the screen (and on Serial) where core 0 was when the watchdog fired
static inline void report_freeze() {
  if (!FREEZE_WAS_WATCHDOG()) {
    return;
  }
  const uint32_t word0 = FREEZE_READ_WORD0();
  const uint8_t stage = word0 & 0xFF;
  const uint32_t hr = FREEZE_READ_LAST_HR();
  const uint32_t core1_delta = FREEZE_READ_CORE1_DELTA();
  const char *name = stage < FZ_NUM_STAGES ? freeze_stage_names[stage] : "?";
#if USE_SCREEN
  display.clearDisplay();
  display.setTextSize(1);
  display.setTextColor(SCREEN_WHITE);
  display.setCursor(0, 0);
  display.println("WATCHDOG RESET");
  display.printf("stage:%u %s\n", stage, name);
  display.printf("midi:%02X %u %u\n", (unsigned)((word0 >> 8) & 0xFF),
                 (unsigned)((word0 >> 16) & 0xFF), (unsigned)(word0 >> 24));
  display.printf("hr cc:%u v:%u f:%u\n", (unsigned)(hr & 0xFF),
                 (unsigned)((hr >> 8) & 0xFFFF), (unsigned)(hr >> 24));
  display.printf("core1: %s (%lu)\n", core1_delta > 100 ? "alive" : "STUCK",
                 (unsigned long)core1_delta);
  display.display();
  delay(15000);
#endif
}
#endif

void setup() {
#if DEBUG
  setup_debug_serial();
#endif
  setup_LittleFS();
  setup_USB();
  setup_MIDI();
  setup_usb_audio();
  setup_HR();
  setup_serial();
  setup_pins();
#if USE_SCREEN
  setup_display();
#endif
  load_settings(&runtime_state);
  apply_row_mapping(&runtime_state, runtime_state.layer_row[0]);
#if DEBUG_FREEZE
  report_freeze();
  FREEZE_START();
#endif
  SET_SYSTEM_READY(&runtime_state);
}

void loop() {
  FREEZE_FEED();
  if (!runtime_state.system_ready) {
    yield(); // Wait for Core 1 to finish DSP initialisation & init global state
    return;
  }

  // We need to update first the state for SW
  FREEZE_STAGE(FZ_ENCODER);
  runtime_state.encoder_status = encoder_sw_status(&(runtime_state.encoder));
  FREEZE_STAGE(FZ_SAVE);
  handle_save(&runtime_state);
  FREEZE_STAGE(FZ_CONTROL);
  handle_control(&runtime_state);
  FREEZE_STAGE(FZ_MENU);
  handle_menu(&runtime_state);
  FREEZE_STAGE(FZ_MIDI);
  for (int i = 0;
       i < MIDI_PACKETS_PER_LOOP && voices.hasRoom() && midi_available(); i++) {
    handle_MIDI(&runtime_state, &voices);
  }
  apply_voice_mode(&runtime_state, &voices);
  handle_HR(&runtime_state, &voices);
  if (WavetableStreamingOscillator::isLiveMode()) {
    WavetableStreamingOscillator::flushRenderBuffers();
  } else {
    WavetableStreamingOscillator::discardRenderBuffers();
  }
  // features_send(runtime_state.midi_ch);
#if USE_SCREEN
  FREEZE_STAGE(FZ_UI);
#if DEBUG
  {
    static uint32_t max_us = 0, slow_draws = 0, last_print = 0;
    const uint32_t t0 = micros();
    draw_ui(&runtime_state, &ui_state);
    const uint32_t us = micros() - t0;
    if (us > max_us)
      max_us = us;
    if (us > 1000)
      slow_draws++;
    if (millis() - last_print > 2000) {
      Serial.printf("ui: max %lu us, %lu > 1ms | audio: max %lu/%lu us, %lu "
                    "late | i2s underflows %lu | usb skips %lu\n",
                    max_us, slow_draws, dbg_audio_max_us, AUDIO_BLOCK_BUDGET_US,
                    dbg_audio_late, dbg_i2s_underflows, dbg_usb_audio_skips);
#if PROF_ENABLED
      static const char *const names[PROF_STAGES] = {"params", "vco", "ring",
                                                     "filter", "vca", "pan"};
      const uint32_t cpu_mhz = F_CPU / 1000000;
      const uint32_t vb = prof_voice_blocks ? prof_voice_blocks : 1;
      const uint32_t nb = prof_blocks ? prof_blocks : 1;
      Serial.printf("  per voice:");
      for (int s = 0; s < PROF_STAGES; s++) {
        // 64 bits: up to ~480M cycles in 2s, x10 overflows 32 bits
        const uint32_t us10 =
            (uint32_t)((uint64_t)prof_cycles[s] * 10 / cpu_mhz / vb);
        Serial.printf(" %s %lu.%lu", names[s], us10 / 10, us10 % 10);
      }
      Serial.printf(" us | voices/block %lu.%lu | renderAllVoices %lu us\n",
                    prof_voice_blocks / nb, prof_voice_blocks * 10 / nb % 10,
                    prof_block_cycles / cpu_mhz / nb);
      for (int s = 0; s < PROF_STAGES; s++)
        prof_cycles[s] = 0;
      prof_voice_blocks = prof_block_cycles = prof_blocks = 0;
#endif
      max_us = slow_draws = 0;
      dbg_audio_max_us = dbg_audio_late = dbg_i2s_underflows = 0;
      dbg_usb_audio_skips = 0;
      last_print = millis();
    }
  }
#else
  draw_ui(&runtime_state, &ui_state);
#endif
#if SSD1306
  send_next_strip();
#endif
#endif

  FREEZE_STAGE(FZ_YIELD);
  yield();
}

// ==============================
// Setup and main loop for Core1
// ==============================

static inline void setup_soundcard() {
  i2s_output.setFrequency(SAMPLE_RATE);
  i2s_output.setDATA(I2S_DATA_PIN);
  i2s_output.setBCLK(I2S_BCLK_PIN);
  i2s_output.begin();
}

void setup1() {
  prof_init();
  setup_soundcard();
  init_global_state(&runtime_state);
}

void loop1() {
  if (i2s_output.availableForWrite() >= AUDIO_BLOCK * 4) {
    update_audio();
  }
  SET_SYSTEM_READY(&runtime_state);
}
