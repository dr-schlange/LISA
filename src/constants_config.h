/*
  LISA (v0.3.0)

  Copyright (c) 2026 Dr Schlange
  Licensed under GNU GPLv3
*/
#pragma once

#define LISA_VERSION "v0.3.0"
#define SETTINGS_FILE "/lisa_settings.json"

#define Q15_ONE 32767
#define Q15_HALF 16384
#define SQRT2_Q15 46341
#define Q15(x) ((int32_t)((x) * 32767.f))
#define MUL_Q15(a, b) (((int32_t)(a) * (int32_t)(b)) >> 15)

#define SLEW_Q15(state, target, coef)                                          \
  ((state) += MUL_Q15((int32_t)(target) - (int32_t)(state), coef))
#define SLEW_COEF_FAST 1638 // 0.05f * 32767
#define SLEW_COEF_SLOW 327  // 0.01f * 32767
#define SLEW_COEF_GAIN 3277 // 0.1f * 32767
#define SLEW_COEF_PAN 2048  // 0.0625f * 32767 (rounded up to 1/16)

const char *const engine_names[] = {
    "CSAW", "/\\-_", "//-_",  "FOLD", "uuuu", "SUB-", "SUB/", "SYN-", "SYN/",
    "//x3", "-_x3",  "/\\x3", "SIx3", "RING", "////", "//uu", "TOY*", "ZLPF",
    "ZPKF", "ZBPF",  "ZHPF",  "VOSM", "VOWL", "VFOF", "HARM", "-FM-", "FBFM",
    "WTFM", "PLUK",  "BOWD",  "BLOW", "FLUT", "BELL", "DRUM", "KICK", "CYMB",
    "SNAR", "WTBL",  "WMAP",  "WLIN", "WTx4", "NOIS", "TWNQ", "CLKN", "CLOU",
    "PRTC", "QPSK",  "????",  "LIVE"};
constexpr int NUM_ENGINES = sizeof(engine_names) / sizeof(engine_names[0]);

static inline uint8_t midi_get_group(uint8_t value, uint8_t ngroup) {
  uint8_t group_size = 128 / ngroup;
  uint8_t g = value / group_size;

  return (g >= ngroup) ? (ngroup - 1) : g;
}

const char *const modes[] = {
    "normal",
    "kinetic",
    "attenuator",
};

#ifndef DEBUG
#define DEBUG 0
#endif
#define DEBUG_FREEZE true

#define USE_UART_MIDI 0 // 0 = USB MIDI, 1 = UART MIDI
#define MIDI_PACKETS_PER_LOOP 16

#ifndef MAX_VOICES
#define MAX_VOICES 8
#endif
#define AUDIO_BLOCK 32
#ifndef SAMPLE_RATE
#define SAMPLE_RATE 44100
#endif

// Unison mode needs pairs voices
static_assert(MAX_VOICES % 2 == 0, "MAX_VOICES must be even for unison mode");

// Screen
#define SSD1306 1 // ssd1306 display
// #define SH110X 1// sh110x display
#ifndef USE_SCREEN
#define USE_SCREEN 1
#endif
#define OLED_SDA 0
#define OLED_SCL 1
// set to 400000 if screen glitches
#define OLED_I2C_HZ 1000000
#define SCOPE_WIDTH 128
#define SCREEN_REFRESH_TIME 60
#define IDLETIME_BEFORE_ENGINE_SELECT_MS 5000
#define IDLETIME_BEFORE_SCOPE_DISPLAY_MS 10000
#define SAVED_DISPLAY_MS 800

// MIDI CCs
#define MIDI_VOICE_MODE 2
#define MIDI_GAIN 3
#define MIDI_UNISON_DETUNE 4
#define MIDI_MASTER_VOL 7
#define MIDI_ENGINE_SEL 8
#define MIDI_TIMBRE 9
#define MIDI_COLOR 10
#define MIDI_ATTACK 11
#define MIDI_RELEASE 12
#define MIDI_SPREAD 13
#define MIDI_PANNING 14
#define MIDI_FM_MOD 15
#define MIDI_TIMBRE_MOD 16
#define MIDI_COLOR_MOD 17
#define MIDI_FM_SLEW 18
#define MIDI_SPREAD_MODE 19
#define MIDI_POT_SWITCH 20
#define MIDI_B6 21
#define MIDI_B7 22
#define MIDI_B8 23
#define MIDI_RINGMOD_RATIO 24
#define MIDI_RINGMOD_AMOUNT 25
#define MIDI_RINGMOD_SYNC 26
#define MIDI_SUSTAIN 64
#define MIDI_RESONANCE 71
#define MIDI_CUTOFF 74
#define MIDI_FILTER_TYPE 75
#define MIDI_FILTER_AMOUNT 76
#define MIDI_WT_HARD_SYNC 91
#define MIDI_WT_BLEND_DIRECTION 92
#define MIDI_WT_SNAPSHOT_DEPTH 93
#define MIDI_WT_SNAPSHOT_ACTIVATE 94
#define MIDI_FEAT_PEAK 95
#define MIDI_WT_LEVEL_TABLE1 96
#define MIDI_WT_LEVEL_TABLE2 97
#define MIDI_WT_LEVEL_TABLE3 98
#define MIDI_WT_LEVEL_TABLE4 99
#define MIDI_B1 100
#define MIDI_B2 101
#define MIDI_B3 102
#define MIDI_B4 103
#define MIDI_B5 104
#define MIDI_WT_AUTO_BLEND_ACTIVATE 105
#define MIDI_WT_AUTO_BLEND_K 106
#define MIDI_WT_BLEND_LEVEL 107
#define MIDI_WT_INDEX_TABLE1 108
#define MIDI_WT_INDEX_TABLE2 109
#define MIDI_WT_INDEX_TABLE3 110
#define MIDI_WT_INDEX_TABLE4 111
#define MIDI_WT_MODE_TABLE1 112
#define MIDI_WT_MODE_TABLE2 113
#define MIDI_WT_MODE_TABLE3 114
#define MIDI_WT_MODE_TABLE4 115
#define MIDI_WT_RESET_ALL_BUFFERS 117
#define MIDI_WT_RESET_WRITE_IDX 118
#define MIDI_WT_FREEZE_TABLE1 119
#define MIDI_WT_FREEZE_TABLE2 120
#define MIDI_WT_FREEZE_TABLE3 121
#define MIDI_WT_FREEZE_TABLE4 122
#define MIDI_WT_FREEZE_ALL 123
#define MIDI_WT_RETRIGGER 124
#define MIDI_WT_PHASE_OFFSET 125
#define MIDI_WT_PHASE_RESET 126
#define MIDI_DEV 127

#define MIDI_PB_CH_PITCH_BEND 4
#define MIDI_PB_CH_RATIO_FIRST 5
#define MIDI_PB_CH_OFFSET_FIRST 9
#define MIDI_PB_CH_RING_CARRIER 13
#define MIDI_PB_BEND_RANGE_UNITS 256 // 2 semitones * 128 (braids note scale)

// Buttons, Encoders
#define BUTTON_DEBOUNCE_MS 200
#define ENCODER_DEBOUNCE_COUNT 4
#define ENCODER_DEBOUNCE_MS 30
#define ENCODER_LONGPRESS_MS 1000
#define ENCODER_PRESS_MS 100

// I2S Config
#define I2S_DATA_PIN 9
#define I2S_BCLK_PIN 10

// -----------
// GPIO config
// -----------

// Encoder pins
#define ENCODER_CLK 2
#define ENCODER_DT 3
#define ENCODER_SW 4
#define LONG_PRESS_MS 1000

// MIDI pins
#define MIDI_UART_RX 13

#define POT_READ_POLL_MS 4
#define MIDI_SNAP_STEP (0.6f / 127.f) // snap to center for MIDI
#define POT_SNAP_STEP 0.01f           // snap to center for pots
#define CATCHUP_MODAL_HYST 0.01f
#define CATCHUP_MODAL_MS 1000
#define POT_A A0 // GPIO26
#define POT_B A1 // GPIO27
#define POT_C A2 // GPIO28
#define POT_D A3 // GPIO29
#ifndef NUM_POTS
#if defined(ARDUINO_RASPBERRY_PI_PICO) ||                                      \
    defined(ARDUINO_RASPBERRY_PI_PICO_W) ||                                    \
    defined(ARDUINO_RASPBERRY_PI_PICO_2) ||                                    \
    defined(ARDUINO_RASPBERRY_PI_PICO_2W)
#define NUM_POTS 3
#else
#define NUM_POTS 4
#endif
#endif
static_assert(NUM_POTS >= 0 && NUM_POTS <= 4, "NUM_POTS must be 0 to 4");

#if DEBUG
#define DEBUG_PRINTLN(...) Serial.println(__VA_ARGS__)
#define DEBUG_PRINT(...) Serial.print(__VA_ARGS__)
#else
#define DEBUG_PRINTLN(...)
#define DEBUG_PRINT(...)
#endif

static inline uint8_t norm_get_group(float value, uint8_t ngroup) {
  int g = (int)(value * ngroup);
  return (g >= ngroup) ? (ngroup - 1) : g;
}
