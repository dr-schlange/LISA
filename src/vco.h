/*
  LISA (v0.3.0)

  Copyright (c) 2026 Dr Schlange
  Licensed under GNU GPLv3
*/
#pragma once
// clang-format off
#include <stdint.h>
#include "constants_config.h"
#include "wavetable_streaming.h"
// clang-format on

class Vco {
public:
  WavetableStreamingOscillator osc;

  inline void Init() { osc.Init(SAMPLE_RATE); }

  inline void set_pitch(int16_t pitch) { osc.set_pitch(pitch); }

  inline void set_shape(int32_t timbre, int32_t color) {
    const int32_t t = constrain(timbre, 0, Q15_ONE);
    const int32_t m = constrain(color, 0, Q15_ONE);
    osc.set_parameters((int16_t)t, (int16_t)m);
  }

  inline void set_gate(bool gate) {
    if (gate && !last_gate_)
      osc.Strike();
    last_gate_ = gate;
  }

  inline void rearm() { last_gate_ = false; }

  inline void reset_phase() { osc.reset_phase(); }

  inline const int16_t *Render() {
    osc.Render(sync_, buffer_, AUDIO_BLOCK);
    return buffer_;
  }

private:
  bool last_gate_ = false;
  int16_t buffer_[AUDIO_BLOCK];
  uint8_t sync_[AUDIO_BLOCK] = {0};
};
