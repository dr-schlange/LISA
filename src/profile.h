/*
   LISA (v0.3.0)

   Copyright (c) 2026 Dr Schlange
   Licensed under GNU GPLv3
 */
// This file is LLM generated and manually modified
#pragma once
#include <stdint.h>

// Per-stage cycle counts of Voice::render, DEBUG builds on the RP2350 only
// (the M33 cycle counter, the RP2040 M0+ has none). Elsewhere the macros are
// empty.
//
// Core 1 adds each voice's stages to the totals once per voice and per block,
// core 0 prints the averages every 2s and resets them (a race on the reset
// only loses one block). Each lap costs a few cycles, counted in its stage.
enum ProfStage {
  PROF_PARAMS, // setters, once per block
  PROF_VCO,
  PROF_RING,
  PROF_FILTER,
  PROF_VCA, // envelope + VCA
  PROF_PAN,
  PROF_STAGES
};

#if DEBUG && PICO_RP2350 && defined(__arm__)
#define PROF_ENABLED 1

#define PROF_NOW() (*(volatile uint32_t *)0xE0001004) // DWT_CYCCNT

static volatile uint32_t prof_cycles[PROF_STAGES];
static volatile uint32_t prof_voice_blocks = 0; // voices rendered x blocks
static volatile uint32_t prof_block_cycles = 0; // whole renderAllVoices
static volatile uint32_t prof_blocks = 0;

// Core 1, once at startup: each core has its own cycle counter
static inline void prof_init() {
  *(volatile uint32_t *)0xE000EDFC |= 1u << 24; // DEMCR.TRCENA
  *(volatile uint32_t *)0xE0001000 |= 1u;       // DWT_CTRL.CYCCNTENA
}

#define PROF_BEGIN()                                                           \
  uint32_t prof_acc_[PROF_STAGES] = {};                                        \
  uint32_t prof_t_ = PROF_NOW()

#define PROF_LAP(stage)                                                        \
  do {                                                                         \
    const uint32_t prof_n_ = PROF_NOW();                                       \
    prof_acc_[stage] += prof_n_ - prof_t_;                                     \
    prof_t_ = prof_n_;                                                         \
  } while (0)

#define PROF_COMMIT()                                                          \
  do {                                                                         \
    for (int prof_s_ = 0; prof_s_ < PROF_STAGES; prof_s_++)                    \
      prof_cycles[prof_s_] += prof_acc_[prof_s_];                              \
    prof_voice_blocks++;                                                       \
  } while (0)

#else
#define PROF_ENABLED 0
static inline void prof_init() {}
#define PROF_BEGIN()
#define PROF_LAP(stage)
#define PROF_COMMIT()
#endif
