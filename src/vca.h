/*
  LISA (v0.3.0)

  Copyright (c) 2026 Dr Schlange
  Licensed under GNU GPLv3
*/
#pragma once
// clang-format off
#include <stdint.h>
#include "constants_config.h"
// clang-format on

class Vca {
public:
  inline void set_velocity(int16_t velocity) {
    // >> 2 == * 0.25
    vel_smoothed_ += (int16_t)((int32_t)velocity - (int32_t)vel_smoothed_) >> 2;
  }

  inline void set_gain(int32_t gain) { gain_ = gain; }

  // env is the control input, in Q15
  inline int32_t Process(int32_t in, int32_t env) const {
    const int32_t amp = MUL_Q15(MUL_Q15(env, vel_smoothed_), gain_);
    return MUL_Q15(in, amp);
  }

private:
  int16_t vel_smoothed_ = 0;
  int32_t gain_ = 0;
};
