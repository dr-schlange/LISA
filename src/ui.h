/*
  LISA (v0.3.0)

  Copyright (c) 2026 Dr Schlange
  Licensed under GNU GPLv3

  Based on VIJA by Vadims Maksimovs (ledlaux.github.com)
*/
#pragma once
// clang-format off
#include <pico/stdlib.h>
#include <Wire.h>
#include "global_state.h"
#include "constants_config.h"
#include "wavetable_streaming.h"
#include "braids/settings.h"
// clang-format on

#if SSD1306
#include <Adafruit_SSD1306.h>
#define SCREEN_WHITE SSD1306_WHITE
#define SCREEN_BLACK SSD1306_BLACK
#define SCREEN_INVERSE SSD1306_INVERSE
#endif

#if SH110X
#include <Adafruit_SH110X.h>
#define SCREEN_WHITE SH110X_WHITE
#define SCREEN_BLACK SH110X_BLACK
#define SCREEN_INVERSE SH110X_INVERSE
#endif

// Splash screen
static const uint8_t lisa_logo_bitmap[] PROGMEM = {
    0b00000000, 0b00000000, 0b00000000, 0b00000000, 0b00000111, 0b10000000,
    0b00000011, 0b11000000, 0b00000100, 0b01110000, 0b00011100, 0b01000000,
    0b00000100, 0b00001000, 0b00100000, 0b01000000, 0b00000100, 0b00000000,
    0b00000000, 0b01000000, 0b00000110, 0b00000111, 0b11000000, 0b11000000,
    0b00000011, 0b00010000, 0b00010001, 0b10000000, 0b00000001, 0b11100000,
    0b00001111, 0b00000000, 0b00000000, 0b01111000, 0b00111100, 0b00000000,
    0b00000000, 0b00110000, 0b00011000, 0b00000000, 0b00000000, 0b10000011,
    0b10000010, 0b00000000, 0b00000000, 0b10100001, 0b00001010, 0b00000000,
    0b00000000, 0b00100000, 0b00001000, 0b00000000, 0b00000000, 0b00001010,
    0b10100000, 0b00000000, 0b00000000, 0b00010111, 0b11010000, 0b00000000,
    0b00000000, 0b00001000, 0b00100000, 0b00000000};

// Wavetables modes
static const uint8_t mode_chars[] = {0xE4, 0xE9, 0xEA, 0xE3, 0xE5};

struct UIState {
  int last_engine_draw;
  unsigned long last_draw_time;
  volatile bool scope_ready;
  volatile int16_t scope_buffer_front[SCOPE_WIDTH];
  volatile int16_t scope_buffer_back[SCOPE_WIDTH];
};

#define UIStateNew()                                                           \
  {.last_engine_draw = -1,                                                     \
   .last_draw_time = 0,                                                        \
   .scope_ready = false,                                                       \
   .scope_buffer_front = {0},                                                  \
   .scope_buffer_back = {0}}

#if USE_SCREEN

#if SSD1306
Adafruit_SSD1306 display(128, 64, &Wire, -1, OLED_I2C_HZ, OLED_I2C_HZ);

static uint8_t flush_buf[1024];
static uint8_t next_strip = 8;

static inline void request_flush() {
  memcpy(flush_buf, display.getBuffer(), sizeof(flush_buf));
  next_strip = 0;
}

static inline bool flush_done() { return next_strip >= 8; }

static inline void send_next_strip() {
  if (flush_done()) {
    return;
  }
  Wire.beginTransmission(0x3C);
  Wire.write(0x00); // commands follow
  Wire.write(0x22);
  Wire.write(next_strip);
  Wire.write(7); // strips next_strip to 7
  Wire.write(0x21);
  Wire.write(0);
  Wire.write(127); // columns 0 to 127
  Wire.endTransmission();
  Wire.beginTransmission(0x3C);
  Wire.write(0x40); // pixel data follows
  Wire.write(flush_buf + 128 * next_strip, 128);
  Wire.endTransmission();
  next_strip++;
}

#endif

#if SH110X
Adafruit_SH1106G display = Adafruit_SH1106G(128, 64, &Wire, -1);

static inline bool flush_done() { return true; }
#endif

static inline void flush_now() {
#if SSD1306
  request_flush();
  while (!flush_done())
    send_next_strip();
#else
  display.display();
#endif
}

void draw_splash() {
  int16_t x1, y1;
  uint16_t w, h;

  display.clearDisplay();
  display.drawBitmap((128 - 32) / 2, 0, lisa_logo_bitmap, 32, 16, SCREEN_WHITE);

  const char *title = "LISA";
  display.setTextSize(2);
  display.setTextColor(SCREEN_WHITE);
  display.getTextBounds(title, 0, 0, &x1, &y1, &w, &h);
  display.setCursor((128 - w) / 2, 18);
  display.println(title);

  const char *subtitle = "synthesizer";
  display.setTextSize(1);
  display.getTextBounds(subtitle, 0, 0, &x1, &y1, &w, &h);
  display.setCursor((128 - w) / 2, 40);
  display.println(subtitle);

  const char *version = LISA_VERSION;
  display.getTextBounds(version, 0, 0, &x1, &y1, &w, &h);
  display.setCursor((128 - w) / 2, 54);
  display.println(version);
  flush_now();
}

static inline void setup_display() {
  Wire.setSDA(OLED_SDA);
  Wire.setSCL(OLED_SCL);
  Wire.begin();
  Wire.setClock(OLED_I2C_HZ);

  bool display_ok = false;
#if SSD1306
  display_ok = display.begin(SSD1306_SWITCHCAPVCC, 0x3C);
#endif
#ifdef SH110X
  display_ok = display.begin(0x3C, true);
#endif
  if (!display_ok) {
    DEBUG_PRINTLN("Display init failed (no framebuffer memory or I2C error)");
    return;
  }
  draw_splash();
  delay(4000);
  display.clearDisplay();
  flush_now();
}

static inline void draw_catchup_modal(RuntimeState *gstate) {
  Parameter *mapped[] = {gstate->A, gstate->B, gstate->C, gstate->D};
  uint8_t shown[4], n = 0;
  for (uint8_t i = 0; i < 4; i++)
    if (catchup_pot_moving(gstate, i))
      shown[n++] = i;
  if (n == 0)
    return;

  const int16_t h = n * 10 + 4, x = 4, y = (64 - h) / 2;
  display.fillRect(x, y, 120, h, SCREEN_BLACK);
  display.drawRect(x, y, 120, h, SCREEN_WHITE);
  display.setTextSize(1);
  display.setTextColor(SCREEN_WHITE);
  for (uint8_t k = 0; k < n; k++) {
    const Parameter *p = mapped[shown[k]];
    const int16_t ry = y + 2 + k * 10, bx = x + 68, bw = 46;
    char name[10];
    snprintf(name, sizeof(name), "%.9s", param_name(gstate, p));
    display.setCursor(x + 4, ry + 1);
    display.print(name);
    display.setCursor(x + 58, ry + 1);
    display.print(p->smoothed < p->value ? '>' : '<');
    display.drawRect(bx, ry, bw, 8, SCREEN_WHITE);
    if (p->neutral >= 0.f) {
      display.drawFastVLine(bx + (int16_t)(p->neutral * (bw - 1)), ry + 2, 4,
                            SCREEN_WHITE);
    }
    display.drawFastVLine(bx + (int16_t)(p->value * (bw - 1)), ry - 1, 10,
                          SCREEN_WHITE); // locked value
    display.fillRect(bx + (int16_t)(p->smoothed * (bw - 3)), ry + 2, 3, 4,
                     SCREEN_WHITE); // pot
  }
}

inline void draw_scope(UIState *uistate, RuntimeState *gstate) {
  if (!uistate->scope_ready)
    return;

  display.clearDisplay();

  for (int i = 0; i < SCOPE_WIDTH - 1; i++) {
    int16_t y1 = 40 - ((uistate->scope_buffer_back[i] * 150) >> 15);
    int16_t y2 = 40 - ((uistate->scope_buffer_back[i + 1] * 150) >> 15);
    y1 = constrain(y1, 0, 63);
    y2 = constrain(y2, 0, 63);
    display.drawLine(i, y1, i + 1, y2, SCREEN_WHITE);
  }

  draw_catchup_modal(gstate);
#if SSD1306
  request_flush();
#else
  display.display();
#endif
  uistate->scope_ready = false;
}

inline void draw_live_scope(UIState *uistate, RuntimeState *gstate) {
  if (!uistate->scope_ready)
    return;
  display.clearDisplay();

  // Upper half, wavetables
  int16_t bufs[4][257];
  WavetableStreamingOscillator::CopyBuffers(bufs);

  for (uint8_t b = 0; b < 4; b++) {
    int xoff = b * 32;
    for (int i = 0; i < 31; i++) {
      int16_t s1 = bufs[b][i * 8];
      int16_t s2 = bufs[b][(i + 1) * 8];
      int16_t y1 = 15 - (s1 >> 11);
      int16_t y2 = 15 - (s2 >> 11);
      display.drawLine(xoff + i, y1, xoff + i + 1, y2, SCREEN_WHITE);
    }

    // Level bar: from 0-255 to 0-8 (>>5 == /32)
    int bar_w = WavetableStreamingOscillator::getBufferLevel(b) >> 5;
    if (bar_w > 0) {
      display.fillRect(b * 10 + 52, 64 - bar_w, 5, bar_w, SCREEN_WHITE);
    }

    uint8_t wt_mode = WavetableStreamingOscillator::getTableMode(b);
    display.fillRect(xoff + 2, 1, 6, 8, SCREEN_BLACK);
    display.setTextSize(1);
    display.setTextColor(SCREEN_WHITE);
    display.setCursor(xoff + 2, 2);
    if (wt_mode == 0 && WavetableStreamingOscillator::snapshotModeActive(b)) {
      display.write(mode_chars[4]);
    } else {
      display.write(mode_chars[wt_mode]);
    }
  }

  for (int b = 1; b < 4; b++) {
    display.drawFastVLine(b * 32, 0, 32, SCREEN_BLACK);
  }

  // Lower half, normal scope (original one)
  for (uint8_t i = 0; i < SCOPE_WIDTH - 1; i++) {
    int16_t y1 = 48 - ((uistate->scope_buffer_back[i] * 100) >> 15);
    int16_t y2 = 48 - ((uistate->scope_buffer_back[i + 1] * 100) >> 15);
    y1 = constrain(y1, 32, 63);
    y2 = constrain(y2, 32, 63);
    display.drawLine(i, y1, i + 1, y2, SCREEN_WHITE);
  }

  // XY bilinear mix position (bottom-right, flush to screen edge)
  display.fillRect(116, 52, 11, 11, SCREEN_BLACK);
  display.drawRect(115, 51, 13, 13, SCREEN_WHITE);
  int dot_x = 117 + (int)(gstate->timbre.value * 9.f);
  int dot_y = 60 - (int)(gstate->color.value * 9.f);
  display.drawPixel(dot_x, dot_y, SCREEN_WHITE);

  if (WavetableStreamingOscillator::snapshotModeActive(0) &&
      WavetableStreamingOscillator::getTableMode(0) == 0) {
    display.setCursor(1, 56);
    display.write(
        WavetableStreamingOscillator::getBlendDirection(0) > 0 ? 0xF4 : 0xF3);
  }
  for (uint8_t t = 0, x = 10; t < 4; t++, x += 10) {
    if (WavetableStreamingOscillator::snapshotModeActive(t) &&
        WavetableStreamingOscillator::getTableMode(t) == 0) {
      uint8_t depth = WavetableStreamingOscillator::getSnapshotDepth(t);
      uint8_t read = WavetableStreamingOscillator::getReadFrame(t);
      uint8_t write = WavetableStreamingOscillator::getWriteFrame(t);
      for (uint8_t k = 0; k < depth; k++) {
        display.fillRect(x + (k % 4) * 2, 62 - (k / 4) * 2, 2, 2, SCREEN_WHITE);
      }
      display.fillRect(x + ((read % 4) * 2), 62 - (read / 4) * 2, 2, 2,
                       SCREEN_BLACK);
      display.fillRect(x + ((write % 4) * 2), 62 - (write / 4) * 2, 2, 2,
                       SCREEN_BLACK);
    }
  }
  draw_catchup_modal(gstate);
#if SSD1306
  request_flush();
#else
  display.display();
#endif
  uistate->scope_ready = false;
}

void draw_engine_ui(RuntimeState *gstate, UIState *uistate) {
  if (gstate->show_saved_flag)
    return; // Don't redraw while saving
  display.clearDisplay();
  int16_t x1, y1;
  uint16_t w, h;

  const char *name = engine_names[gstate->engine_idx];
  display.setTextSize(4);
  display.setTextColor(SCREEN_WHITE);

  char idxBuf[8];
  sprintf(idxBuf, "%d", gstate->engine_idx + 1);
  display.setTextSize(2);
  display.setCursor(0, 15);
  display.print(idxBuf);

  display.setTextSize(4);
  display.getTextBounds(name, 0, 0, &x1, &y1, &w, &h);
  display.setCursor(128 - w - 2, 15);
  display.println(name);

  display.setTextSize(1);
  char menuBuf[32] = "";
  switch (gstate->encoder.state) {
  case VOLUME_ADJUST:
    sprintf(menuBuf, "VOL:%3d", int(gstate->master_volume.value * 100));
    break;
  case ATTACK_ADJUST:
    sprintf(menuBuf, "A:%.2f", gstate->env_attack.value);
    break;
  case RELEASE_ADJUST:
    sprintf(menuBuf, "R:%.2f", gstate->env_release.value);
    break;
  case FILTER_TOGGLE:
    sprintf(menuBuf, "FLT:%s", gstate->filter_enabled ? "ON" : "OFF");
    break;
  case CV_MOD1:
    sprintf(menuBuf, "CV1:%s", gstate->cv_mod1_enabled ? "ON" : "OFF");
    break;
  case CV_MOD2:
    sprintf(menuBuf, "CV2:%s", gstate->cv_mod2_enabled ? "ON" : "OFF");
    break;
  case MIDI_MOD:
    sprintf(menuBuf, "MIDI:%s", gstate->midi_enabled ? "ON" : "OFF");
    break;
  case MIDI_CH:
    sprintf(menuBuf, "MIDICH:%d", gstate->midi_ch);
    break;
  case SCOPE_TOGGLE:
    sprintf(menuBuf, "SCOPE:%s", gstate->oscilloscope_enabled ? "ON" : "OFF");
    break;
  default:
    if (gstate->timbre.locked && gstate->color.locked)
      strcpy(menuBuf, "ALL-MIDI");
    else if (gstate->timbre.locked)
      strcpy(menuBuf, "T-MIDI");
    else if (gstate->color.locked)
      strcpy(menuBuf, "C-MIDI");
    else
      strcpy(menuBuf, "");
    break;
  }
  if (menuBuf[0] != '\0') {
    display.setCursor(0, 55);
    display.print(menuBuf);
  }

  if (!gstate->cv_mod1_enabled) {
    char buf[16];
    int tVal = gstate->timbre.value * 127;
    int cVal = gstate->color.value * 127;
    sprintf(buf, "T:%3d C:%3d", tVal, cVal);

    display.getTextBounds(buf, 0, 0, &x1, &y1, &w, &h);
    display.setCursor(128 - w - 2, 55);
    display.print(buf);
  }
  draw_catchup_modal(gstate);
#if SSD1306
  request_flush();
#else
  display.display();
#endif
}

static inline void draw_param(uint8_t x, uint8_t y, const char *name,
                              Parameter *p) {
  display.setCursor(x, y);
  if (p == NULL) {
    display.print(" - ");
    return;
  }
  display.print(name);
  display.drawRect(x - 3, y - 1, 23, 10,
                   p->screen_locked ? SCREEN_BLACK : SCREEN_WHITE);
  const int16_t from = p->neutral >= 0.f ? p->neutral * 21 : 0;
  const int16_t to = p->value * 21;
  display.fillRect(x - 2 + min(from, to), y, abs(to - from), 8, SCREEN_INVERSE);
  if (p->neutral >= 0.f)
    display.drawFastVLine(x - 2 + from, y - 1, 10, SCREEN_INVERSE);
}

static inline void draw_all_parameters(UIState *uistate, RuntimeState *gstate) {
  static const uint8_t COLUMN_X[4] = {12, 40, 68, 96};
  const uint8_t VISIBLE_ROWS = 5;
  const uint8_t rows = ROW_NUM - 1;
  const uint8_t cursor = gstate->pots_row_state;
  const uint8_t shown = (cursor >= 1 && cursor < ROW_NUM)
                            ? cursor
                            : gstate->layer_row[gstate->pot_layer];
  uint8_t top = shown > 3 ? shown - 3 : 0;
  if (top > rows - VISIBLE_ROWS)
    top = rows - VISIBLE_ROWS;

  display.clearDisplay();
  display.setTextSize(1);
  display.setTextColor(SCREEN_WHITE);
  display.setTextWrap(false);

  if (cursor == ROW_ENGINE_SELECT) {
    display.setCursor(1, 0);
    display.print(">");
  } else if (cursor < ROW_NUM) {
    display.setCursor(1, (cursor - top) * 11);
    display.print(">");
  } else if (cursor == ROW_EDIT_CUSTOM) {
    display.setCursor(1, (shown - top) * 11);
    display.print("*");
  }

  display.setCursor(12, 1);
  display.print(engine_names[gstate->engine_idx]);
#ifdef POT_SWITCH_PIN
  display.setCursor(110, 1);
  display.print(gstate->pot_layer ? "L1" : "L0");
#endif

  for (uint8_t line = 0; line < VISIBLE_ROWS; line++) {
    const PotsRow row = (PotsRow)(top + line + 1);
    const PotParam *slots = pots_row_slots(gstate, row);
    if (row == ROW_CUSTOM)
      display.fillRect(124, (line + 1) * 11 + 3, 2, 2, SCREEN_WHITE);
    for (uint8_t pot = 0; pot < NUM_POTS; pot++) {
      draw_param(COLUMN_X[pot], (line + 1) * 11, POT_PARAM_LABELS[slots[pot]],
                 param_by_id(gstate, slots[pot]));
    }
  }
  if (top > 0) {
    display.setCursor(122, 11);
    display.print("^");
  }
  if (top + VISIBLE_ROWS < rows) {
    display.setCursor(122, 55);
    display.print("v");
  }

  draw_catchup_modal(gstate);
#if SSD1306
  request_flush();
#else
  display.display();
#endif
}

static inline void draw_global_settings(UIState *uistate,
                                        RuntimeState *gstate) {
  uint8_t col_offset = gstate->glob_settings_state > SETTING_NUM ? 1 : 0;
  uint8_t row =
      (((uint8_t)gstate->glob_settings_state) - col_offset) % (SETTING_NUM);
  display.clearDisplay();

  display.setTextSize(1);
  display.setTextColor(SCREEN_WHITE);
  display.setTextWrap(false);

  // Pointer
  display.setCursor(1 + (col_offset * 59), (row) * 11);
  display.print(">");

  // Parameter
  display.setCursor(12, 1);
  display.print("param");
  display.setCursor(70, 1);
  if (gstate->glob_settings_edit_param == NULL) {
    display.print("ALL");
  } else {
    // get the parameter offset
    uint8_t offset = (gstate->glob_settings_edit_param) - (&(gstate->timbre));
    display.print(all_parameters[offset]);
  }

  // Resolution mode
  display.setCursor(12, 11);
  display.print("resol");
  display.setCursor(70, 11);
  const ResolutionMode res_mode = glob_get_res_mode(gstate);
  if (res_mode == RES_UNKNOWN) {
    display.print("--");
  } else {
    display.print(res_mode == RES_CATCHUP ? "catchup" : "raw");
  }

  // Mode row
  display.setCursor(12, 22);
  display.print("mode");
  display.setCursor(70, 22);
  const PotMode pot_mode = glob_get_pot_mode(gstate);
  if (pot_mode == POT_UNKNOWN) {
    display.print("--");
  } else {
    display.print(modes[pot_mode]);
  }

  // Kinetic parameters
  if (pot_mode == POT_KINETIC) {
    ExtParameter *param = gstate->glob_settings_edit_param;
    if (param == NULL) {
      draw_param(14 + 10, 44, "mas",
                 (Parameter *)&(gstate->timbre.kinetic.mass));
      display.setCursor(20 + 10, 55);
      display.print("A");
      draw_param(43 + 10, 44, "dmp",
                 (Parameter *)&(gstate->timbre.kinetic.damping));
      display.setCursor(49 + 10, 55);
      display.print("B");
      draw_param(72 + 10, 44, "stf",
                 (Parameter *)&(gstate->timbre.kinetic.stiffness));
      display.setCursor(78 + 10, 55);
      display.print("C");
    } else {
      draw_param(14 + 10, 44, "mas", (Parameter *)&(param->kinetic.mass));
      display.setCursor(20 + 10, 55);
      display.print("A");
      draw_param(43 + 10, 44, "dmp", (Parameter *)&(param->kinetic.damping));
      display.setCursor(49 + 10, 55);
      display.print("B");
      draw_param(72 + 10, 44, "stf", (Parameter *)&(param->kinetic.stiffness));
      display.setCursor(78 + 10, 55);
      display.print("C");
    }
  }

#if SSD1306
  request_flush();
#else
  display.display();
#endif
}

static inline bool some_parameter_changed(RuntimeState *gstate) {
  const ExtParameter *p = &(gstate->timbre);
  for (int i = 0; i < ALL_PARAMETERS_NUM; i++) {
    if (p[i].last_value != p[i].value) {
      return true;
    }
  }
  return false;
}

static inline void draw_ui(RuntimeState *gstate, UIState *uistate) {
  if (!flush_done()) {
    // if there is still some stips to draw
    return;
  }
  if (millis() - uistate->last_draw_time <= SCREEN_REFRESH_TIME) {
    // if we try to refresh the screen too soon
    return;
  }

  uistate->last_draw_time = millis();
  unsigned long idle = millis() - gstate->encoder.last_encoder_activity;

  if (gstate->display_state == ENGINE_SETTINGS_CONFIG &&
      idle > IDLETIME_BEFORE_ENGINE_SELECT_MS) {
    gstate->display_state = ENGINE_SELECT_MODE;
    gstate->encoder.state = ENGINE_SELECT;
    SCHEDULE_REFRESH(gstate);
    uistate->last_engine_draw = -1;
  } else if (gstate->display_state == ENGINE_SELECT_MODE &&
             idle > IDLETIME_BEFORE_SCOPE_DISPLAY_MS &&
             gstate->oscilloscope_enabled) {
    gstate->display_state = OSCILLOSCOPE_MODE;
    SCHEDULE_REFRESH(gstate);
    uistate->last_engine_draw = -1;
  }
  switch (gstate->display_state) {
  case OSCILLOSCOPE_MODE:
    if (gstate->engine_idx >= braids::MACRO_OSC_SHAPE_LAST)
      draw_live_scope(uistate, gstate);
    else
      draw_scope(uistate, gstate);
    break;
  case ENGINE_SELECT_MODE:
  case ENGINE_SETTINGS_CONFIG:
    if (REFRESH_IS_SCHEDULED(gstate) ||
        gstate->engine_idx != uistate->last_engine_draw) {
      draw_engine_ui(gstate, uistate);
      uistate->last_engine_draw = gstate->engine_idx;
      gstate->engine_updated = false;
    }
    break;
  case ALL_PARAMS_MODE:
    if (REFRESH_IS_SCHEDULED(gstate)) {
      draw_all_parameters(uistate, gstate);
      gstate->engine_updated = false;
    }
    break;
  case GLOBAL_SETTINGS:
    if (REFRESH_IS_SCHEDULED(gstate)) {
      draw_global_settings(uistate, gstate);
      gstate->engine_updated = false;
    }
    break;
  }
}

static inline void saved_feedback(RuntimeState *gstate) {
  if (!gstate->show_saved_flag)
    return;

  unsigned long now = millis();
  if (now - gstate->saved_start_time < SAVED_DISPLAY_MS) {
    // we remove the scope the time to draw the message
    gstate->oscilloscope_enabled = false;
    display.clearDisplay();
    display.setTextSize(2);
    display.setTextColor(SCREEN_WHITE);

    const char *msg = "Saved!";
    int16_t x1, y1;
    uint16_t w, h;
    display.getTextBounds(msg, 0, 0, &x1, &y1, &w, &h);
    display.setCursor((128 - w) / 2, (64 - h) / 2);
    display.println(msg);
#if SSD1306
    request_flush();
#else
    display.display();
#endif
  } else {
    gstate->show_saved_flag = false;
    gstate->oscilloscope_enabled = true; // we reactivate the scope
    SCHEDULE_REFRESH(gstate);
  }
}

static inline void scope_fill(UIState *uistate, int32_t *mix, bool enabled) {
  static int scope_idx = 0;
  static int32_t scopeSmooth = 0;
  if (!enabled || uistate->scope_ready)
    return;
  const int32_t factor = Q15(0.25f);
  for (int i = 0; i < AUDIO_BLOCK; i += 4) {
    SLEW_Q15(scopeSmooth, mix[i], factor);
    uistate->scope_buffer_front[scope_idx++] = scopeSmooth;
    if (scope_idx >= SCOPE_WIDTH) {
      memcpy((void *)uistate->scope_buffer_back,
             (const void *)uistate->scope_buffer_front,
             sizeof(uistate->scope_buffer_back));
      uistate->scope_ready = true;
      scope_idx = 0;
      break;
    }
  }
}
#endif
