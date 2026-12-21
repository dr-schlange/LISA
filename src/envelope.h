/*
  LISA (v0.3.0)

  Copyright (c) 2026 Dr Schlange
  Licensed under GNU GPLv3

  Envelope algorithm from VIJA by Vadims Maksimovs (ledlaux.github.com)
*/
#pragma once
// clang-format off
#include <math.h>
#include <stdint.h>
#include "constants_config.h"
// clang-format on

#define RETRIGGER_FADE_SECONDS 0.002f

#define ENV_EPSILON_Q15 4 // ~0.0001 * 32767
#define ENV_HIRES_BITS 8  // extra fractional bits so slow decays don't floor

class Envelope {
public:
  int16_t env = 0; // Q15, read by the voice allocator to find free voices

  inline void set_attack_coef(int32_t coef) { attack_coef_ = coef; }
  inline void set_release_coef(int32_t coef) { release_coef_ = coef; }

  inline void retrigger() { retriggering_ = true; }

  inline void reset() {
    env = 0;
    env_hires_ = 0;
    retriggering_ = false;
  }

  inline void set_gate(bool gate) {
    static const int32_t kRetriggerCoef =
        (int32_t)((1.0f -
                   expf(-1.0f / (SAMPLE_RATE * RETRIGGER_FADE_SECONDS))) *
                  1073741824.0f);

    if (retriggering_) {
      target_hires_ = 0;
      coef_ = kRetriggerCoef;
    } else {
      target_hires_ = gate ? (int32_t)Q15_ONE << ENV_HIRES_BITS : 0;
      coef_ = gate ? attack_coef_ : release_coef_;
    }
  }

  inline int16_t Process() {
    const int32_t diff = target_hires_ - env_hires_;
    // coef is Q30, so the multiply needs a 64b intermediate
    env_hires_ += (int32_t)(((int64_t)diff * coef_) >> 30);
    if (target_hires_ == 0 && env_hires_ < (ENV_EPSILON_Q15 << ENV_HIRES_BITS))
      env_hires_ = 0;
    env = (int16_t)(env_hires_ >> ENV_HIRES_BITS);

    if (retriggering_ && env <= ENV_EPSILON_Q15)
      retriggering_ = false;
    return env;
  }

private:
  int32_t env_hires_ = 0;
  int32_t target_hires_ = 0;
  int32_t coef_ = 0;
  int32_t attack_coef_ = 0;
  int32_t release_coef_ = 0;
  bool retriggering_ = false;
};
