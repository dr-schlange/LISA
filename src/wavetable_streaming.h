/*
  LISA (v0.3.0)

  Copyright (c) 2026 Dr Schlange
  Licensed under GNU GPLv3
*/
#pragma once
// clang-format off
#include <cstring>
#include "braids/macro_oscillator.h"
#include "braids/resources.h"
#include "constants_config.h"
#include "stmlib/utils/dsp.h"
// clang-format on

using namespace stmlib;

#define FIELD_FREEZE 0b1
#define FIELD_MODE 0b1100
#define MODE_CIRCULAR 0b00
#define MODE_SCROLL 0b01
#define MODE_MANUAL 0b10
#define MODE_EXTRA 0b11
#define FIELD_WT_SNAPSHOTS 0b10000
#define MAX_SNAPSHOTS 16
// FLAGS
//       +-------- wavetable snapshots active
//       | +------ writing mode
//       | |  +--- unused (was double buffering)
//       | |  | +- freeze active
//       | +- | |
// 0b000 0 00 0 0
#define FREEZE_ACTIVE(flags) (flags & 0b1)
#define CIRCULAR_ACTIVE(flags) (((flags & 0b1100) >> 2) == 0)
#define SCROLL_ACTIVE(flags) (((flags & 0b1100) >> 2) == 1)
#define MANUAL_IDX_ACTIVE(flags) (((flags & 0b1100) >> 2) == 2)
#define EXTRA_ACTIVE(flags) (((flags & 0b1100) >> 2) == 3)
#define WTABLES_SNAPSHOT_ACTIVE(flags) (flags & 0b10000)
#define WT_RATIO_ONE 65536 // table ratio fixed point Q16, 65536 == 1.0
#define LAP_TO_COMPLETE 2
#define BLEND_K_MIN 10
#define BLEND_K_MAX 1500

class LiveWavetable {
public:
  LiveWavetable() { reset(); }

  inline void freeze(bool f) {
    if (f) {
      flags_ |= FIELD_FREEZE;
    } else {
      flags_ &= ~FIELD_FREEZE;
    }
  }

  inline void resetWriteIndex() { write_pos_ = 0; }

  inline void setMode(uint8_t mode) {
    flags_ = (flags_ & ~FIELD_MODE) | (mode << 2);
  }

  inline void setSnapshotMode(bool on) {
    if (on) {
      flags_ |= FIELD_WT_SNAPSHOTS;
    } else {
      flags_ &= ~FIELD_WT_SNAPSHOTS;
    }
  }

  inline void setSnapshotDepth(uint8_t depth) {
    snapshots_depth_ = constrain(depth, 2, MAX_SNAPSHOTS);
  }

  inline uint8_t getSnapshotDepth() const { return snapshots_depth_; }

  inline bool snapshotModeActive() const {
    return WTABLES_SNAPSHOT_ACTIVE(flags_);
  }

  inline void setWritePos(uint16_t pos) { write_pos_ = pos; }

  inline uint8_t getReadFrame() const { return laps_read_ % snapshots_depth_; }

  inline uint8_t getWriteFrame() const { return writeIdx(); }

  inline uint8_t getMode() const { return (flags_ & FIELD_MODE) >> 2; }

  inline void setBlendDirection(int8_t direction) {
    blend_direction_ = direction;
  }

  inline int8_t getBlendDirection() { return blend_direction_; }

  inline void pushSample(int16_t value) {
    if (FREEZE_ACTIVE(flags_)) {
      return;
    }
    uint8_t widx;
    if (WTABLES_SNAPSHOT_ACTIVE(flags_) && CIRCULAR_ACTIVE(flags_)) {
      widx = writeIdx();
    } else {
      widx = read_idx_;
    }

    if (MANUAL_IDX_ACTIVE(flags_)) {
      // manual
      buffers_[widx][write_pos_] = value;
      buffers_[widx][write_pos_ + 1] = value;
      if (write_pos_ == 0) {
        buffers_[widx][256] = value;
      }
    } else if (EXTRA_ACTIVE(flags_)) {
      // manual interpolated
      const int16_t span = abs((int16_t)write_pos_ - (int16_t)last_write_idx_);
      if (span == 0) {
        buffers_[widx][write_pos_] = value;
      } else {
        const int32_t diff = (value - last_write_value_);
        uint8_t t = last_write_idx_;
        const int8_t direction = write_pos_ > last_write_idx_ ? 1 : -1;
        while (t != write_pos_) {
          buffers_[widx][t] =
              last_write_value_ +
              diff * abs((int16_t)t - (int16_t)last_write_idx_) / span;
          if (t == 0) {
            buffers_[widx][256] = buffers_[widx][t];
          }

          t += direction;
        }
        buffers_[widx][write_pos_] = value;
        if (write_pos_ == 0) {
          buffers_[widx][256] = value;
        }
      }
      last_write_idx_ = write_pos_;
      last_write_value_ = value;
    } else if (SCROLL_ACTIVE(flags_)) {
      // scroll mode
      memmove((int16_t *)&buffers_[widx][0],
              (const int16_t *)&buffers_[widx][1], 255 * sizeof(int16_t));
      buffers_[widx][255] = value;
      buffers_[widx][256] = buffers_[widx][0];
    } else {
      // normal mode
      uint16_t pos = write_pos_;
      buffers_[widx][pos] = value;
      if (pos == 0) {
        buffers_[widx][256] = value;
      }
      if (++pos >= 256) {
        pos = 0;
        ++laps_written_;
      }
      write_pos_ = pos;
    }
    if (WTABLES_SNAPSHOT_ACTIVE(flags_) && CIRCULAR_ACTIVE(flags_)) {
      refreshRenderBuffer();
    }
  }

  inline void reset() {
    for (uint8_t b = 0; b < MAX_SNAPSHOTS; ++b) {
      for (uint16_t i = 0; i < 257; ++i) {
        buffers_[b][i] = 0;
      }
    }
    for (uint16_t i = 0; i < 257; ++i) {
      render_buf_[i] = 0;
    }
    slew_ = 65535; // settled, nothing to fade from
    laps_written_ = 0;
    laps_read_ = 0;
    holding_ = false;
    external_control_ = false;
    render_dirty_ = false;
  }

  inline void setLevel(uint8_t level) { level_ = level; }

  inline uint8_t getLevel() { return level_; }

  // table rate relative to the played pitch, Q16 (WT_RATIO_ONE == 1.0)
  inline void setRatio(int32_t ratio_q16) { ratio_ = ratio_q16; }

  inline int32_t getRatio() { return ratio_; }

  // read position shift, 2^32 == one cycle (wraps)
  inline void setOffset(int32_t phase_offset) { offset_ = phase_offset; }

  inline int32_t getOffset() { return offset_; }

  inline void copyTable(int16_t dst[257]) {
    memcpy(dst, (const int16_t *)renderPointer(), 257 * sizeof(int16_t));
  }

  inline const int16_t *renderPointer() const {
    if (!WTABLES_SNAPSHOT_ACTIVE(flags_) || !CIRCULAR_ACTIVE(flags_)) {
      return (const int16_t *)buffers_[read_idx_];
    }
    return render_buf_;
  }

  inline void flushRenderBuffer() {
    if (render_dirty_) {
      render_dirty_ = false;
      computeRenderBuffer();
    }
  }

  // Drops pending recompute when the LIVE engine is not selected
  inline void discardRenderBuffer() { render_dirty_ = false; }

public:
  inline void setBlendPosition(uint16_t pos16) {
    if (!external_control_) {
      return;
    }
    if (laps_written_ < LAP_TO_COMPLETE) {
      return;
    }
    const uint32_t span = laps_written_ - 1;  // segments between captured laps
    uint32_t scaled = (uint32_t)pos16 * span; // 0 .. 65535*span
    uint32_t seg = scaled >> 16;
    uint16_t frac;
    if (seg >= span) {
      seg = span - 1;
      frac = 65535;
    } else {
      frac = (uint16_t)(scaled & 0xFFFF);
    }
    laps_read_ = LAP_TO_COMPLETE + seg;
    holding_ = false;
    slew_ = frac;
    computeRenderBuffer();
  }

  inline void setAutoBlend(bool on) { external_control_ = !on; }

  static inline void setBlendK(uint16_t value) {
    kStepsPerFade = constrain(value, BLEND_K_MIN, BLEND_K_MAX);
    kLinearStep = 65536 / kStepsPerFade;
  }

  static inline uint16_t getBlendK() { return kStepsPerFade; }

private:
  inline void computeRenderBuffer() {
    const uint8_t curIdx = (uint8_t)(laps_read_ % snapshots_depth_);
    const uint8_t prevIdx =
        (uint8_t)((laps_read_ + blend_direction_) % snapshots_depth_);
    for (uint16_t i = 0; i < 257; ++i) {
      const int32_t prevv = holding_ ? hold_buf_[i] : buffers_[prevIdx][i];
      const int32_t curv = buffers_[curIdx][i];
      render_buf_[i] =
          (int16_t)(prevv + (((curv - prevv) * (int32_t)slew_) >> 16));
    }
  }

  inline uint8_t writeIdx() const {
    return (laps_written_ + 1) % snapshots_depth_;
  }

  inline void jumpTo(uint32_t target) {
    computeRenderBuffer();
    memcpy(hold_buf_, render_buf_, sizeof(hold_buf_));
    holding_ = true;
    laps_read_ = target;
    slew_ = 0;
  }

  inline void refreshRenderBuffer() {
    if (external_control_) {
      if (laps_written_ >= LAP_TO_COMPLETE && laps_read_ >= LAP_TO_COMPLETE) {
        render_dirty_ = true;
      }
      return;
    }
    if (laps_written_ < LAP_TO_COMPLETE) {
      return;
    }
    const bool forward = blend_direction_ < 0;

    if (laps_read_ == 0) {
      laps_read_ = forward ? LAP_TO_COMPLETE : (laps_written_ - 1);
      slew_ = 0;
    }

    const int32_t depth = snapshots_depth_;
    const int32_t oldest =
        forward ? (int32_t)laps_written_ + (holding_ ? 2 : 3) - depth
                : (int32_t)laps_written_ + 2 - depth;
    if ((int32_t)laps_read_ < oldest) {
      jumpTo(forward ? laps_written_ : laps_written_ - 1);
    }

    int32_t s = (int32_t)slew_ + kLinearStep;
    if (s >= 65535) {
      if (forward) {
        if (laps_read_ < laps_written_) {
          ++laps_read_;
          holding_ = false;
          s = 0;
        } else {
          s = 65535; // hold: waiting for new content
        }
      } else {
        uint32_t oldest_safe = 1;
        if (laps_written_ + 2 > snapshots_depth_) {
          uint32_t computed = laps_written_ + 2 - snapshots_depth_;
          if (computed > oldest_safe) {
            oldest_safe = computed;
          }
        }
        if (laps_read_ > oldest_safe) {
          --laps_read_;
          holding_ = false;
        } else {
          jumpTo(laps_written_ - 1);
        }
        s = 0;
      }
    }
    slew_ = (uint16_t)s;
    render_dirty_ = true;
  }

  inline static volatile int32_t kStepsPerFade = 300;
  inline static volatile int32_t kLinearStep = 65536 / kStepsPerFade;
  volatile uint16_t write_pos_ = 0;
  volatile uint8_t flags_ = 0b00010000;
  volatile uint8_t level_ = 255; // fp8
  volatile int32_t ratio_ = WT_RATIO_ONE;
  volatile int32_t offset_ = 0;
  volatile int16_t buffers_[MAX_SNAPSHOTS][257];
  int16_t render_buf_[257];
  int16_t hold_buf_[257]; // previous frame (for circular lap write)
  bool holding_ = false;  // fade starts from hold_buf_ instead of a frame
  uint16_t slew_ = 65535; // 0 = fully laps_read_-1, 65535 = fully laps_read_
  bool external_control_ = false;
  bool render_dirty_ = false; // marks if render_buf_ is outdated
  volatile uint8_t read_idx_ = 0;
  volatile uint8_t snapshots_depth_ = 8;
  uint32_t laps_written_ = 0; // total completed capture laps
  uint32_t laps_read_ = 0;    // lap the crossfade is currently fading into
  uint8_t last_write_idx_ = 0;
  int16_t last_write_value_ = 0;
  volatile int8_t blend_direction_ = -1;
};

// volatile int32_t LiveWavetable::kStepsPerFade = 300;

class WavetableStreamingOscillator : public braids::MacroOscillator {
public:
  inline void Init(float sr) {
    braids::MacroOscillator::Init(sr);
    srFactor_ = 96000.f / sr;
    reset_phase();
    pitch_ = 0;
    p1_ = 0;
    p2_ = 0;
    w1_ = 0;
    w2_ = 0;
    w3_ = 0;
    w4_ = 0;
  }

  inline void set_pitch(int16_t pitch) {
    pitch_ = pitch;
    braids::MacroOscillator::set_pitch(pitch);
  }

  inline void set_parameters(int16_t p1, int16_t p2) {
    p1_ = p1;
    p2_ = p2;

    int32_t t = p1; // already converted to fp
    int32_t m = p2;

    // pull towards the middle
    // strength: >>1 = mild, >>2 = stronger
    t = Q15_HALF + ((t - Q15_HALF) >> 1);
    m = Q15_HALF + ((m - Q15_HALF) >> 1);

    // nonlinear curves the corners
    t = MUL_Q15(t, t);
    m = MUL_Q15(m, m);

    // bilinear mapping
    int32_t inv_t = Q15_ONE - t;
    int32_t inv_m = Q15_ONE - m;

    w1_ = MUL_Q15(inv_t, inv_m);
    w2_ = MUL_Q15(t, inv_m);
    w3_ = MUL_Q15(inv_t, m);
    w4_ = MUL_Q15(t, m);

    braids::MacroOscillator::set_parameters(p1, p2);
  }

  inline void reset_phase() {
    for (uint8_t i = 0; i < 4; ++i) {
      phases_[i] = 0;
    }
    master_phase_ = 0;
  }

  inline void Strike() {
    if (retrigger_) {
      reset_phase();
    }
    braids::MacroOscillator::Strike();
  }

  inline void Render(const uint8_t *sync, int16_t *buffer, size_t size) {
    if (!live_) {
      braids::MacroOscillator::Render(sync, buffer, size);
      return;
    }

    RenderMixing(buffer, size);
  }

  inline int16_t ReadMixedSample(const int16_t *const waves[4],
                                 const uint32_t phases[4], int32_t lw1,
                                 int32_t lw2, int32_t lw3, int32_t lw4) {
    // a + ((b - a) * static_cast<int32_t>(balance) >> 16);

    int32_t mix = Interpolate824(waves[0], phases[0]) * lw1 +
                  Interpolate824(waves[1], phases[1]) * lw2 +
                  Interpolate824(waves[2], phases[2]) * lw3 +
                  Interpolate824(waves[3], phases[3]) * lw4;
    return mix >> 15;
  }

  inline void RenderMixing(int16_t *output, size_t size) {
    const int16_t *waves[4];
    for (uint8_t i = 0; i < 4; ++i) {
      waves[i] = tables_[i].renderPointer();
    }

    // level is fp8
    int32_t lw1 = (w1_ * (int32_t)tables_[0].getLevel()) >> 8;
    int32_t lw2 = (w2_ * (int32_t)tables_[1].getLevel()) >> 8;
    int32_t lw3 = (w3_ * (int32_t)tables_[2].getLevel()) >> 8;
    int32_t lw4 = (w4_ * (int32_t)tables_[3].getLevel()) >> 8;

    // Ratio is Q16. Negative ratio make the table reading backward and 0
    // freezes it
    const uint32_t phase_increment = ComputePhaseIncrement(pitch_);
    int32_t ratio[4];
    uint32_t inc[4], offset[4], phase[4];
    for (uint8_t i = 0; i < 4; ++i) {
      ratio[i] = tables_[i].getRatio();
      inc[i] = (uint32_t)(((int64_t)phase_increment * ratio[i]) >> 16);
      offset[i] = (uint32_t)tables_[i].getOffset() + (uint32_t)phase_offset_;
      phase[i] = phases_[i];
    }
    const bool hard_sync = hard_sync_;
    uint32_t master = master_phase_;
    uint32_t phases[4];

    while (size--) {
      for (uint8_t i = 0; i < 4; ++i) {
        phase[i] += inc[i];
      }
      // Master is the base increment, when it wraps all tables restart
      const uint32_t next_master = master + phase_increment;
      if (hard_sync && next_master < master) {
        for (uint8_t i = 0; i < 4; ++i) {
          phase[i] = (uint32_t)(((int64_t)next_master * ratio[i]) >> 16);
        }
      }
      master = next_master;
      for (uint8_t i = 0; i < 4; ++i) {
        phases[i] = phase[i] + offset[i];
      }
      *output++ = ReadMixedSample(waves, phases, lw1, lw2, lw3, lw4);
    }

    for (uint8_t i = 0; i < 4; ++i) {
      phases_[i] = phase[i];
    }
    master_phase_ = master;
  }

  // Used for UI/display, called from Core 0 only
  inline static void CopyBuffers(int16_t dst[4][257]) {
    for (uint8_t i = 0; i < 4; ++i) {
      tables_[i].copyTable(dst[i]);
    }
  }

  inline static void PushSampleInBuffer(uint8_t idx, int16_t value) {
    tables_[idx].pushSample(value);
  }

  // ===
  // Other public API for the live wavetable mode
  // ===

  inline static void setRetrigger(bool retrigger) { retrigger_ = retrigger; }
  inline static void resetWriteIndex(bool reset) {
    for (uint8_t i = 0; i < 4; ++i) {
      if (reset) {
        tables_[i].resetWriteIndex();
      }
    }
  }
  inline static void resetAllWavetables(bool reset) {
    for (uint8_t i = 0; i < 4; ++i) {
      if (reset) {
        tables_[i].reset();
      }
    }
  }
  inline static void freezeAllBuffers(bool freeze) {
    for (uint8_t i = 0; i < 4; ++i) {
      freezeBuffer(i, freeze);
    }
  }
  inline static void freezeBuffer(uint8_t idx, bool freeze) {
    tables_[idx].freeze(freeze);
  }
  inline static void setBufferLevel(uint8_t idx, uint8_t level) {
    tables_[idx].setLevel(level);
  }
  inline static uint8_t getBufferLevel(uint8_t idx) {
    return tables_[idx].getLevel();
  }
  inline static void setMode(uint8_t idx, uint8_t mode) {
    tables_[idx].setMode(mode);
  }
  inline static uint8_t getTableMode(uint8_t idx) {
    return tables_[idx].getMode();
  }
  inline static void setWriteIndex(uint8_t idx, uint16_t pos) {
    tables_[idx].setWritePos(pos);
  }
  inline static void setSnapshotMode(uint8_t idx, bool on) {
    tables_[idx].setSnapshotMode(on);
  }
  inline static void setSnapshotBlendPosition(uint8_t idx, uint16_t pos16) {
    tables_[idx].setBlendPosition(pos16);
  }
  inline static void setAllSnapshotBlendPosition(uint16_t pos16) {
    for (uint8_t i = 0; i < 4; ++i) {
      tables_[i].setBlendPosition(pos16);
    }
  }
  inline static void setSnapshotAutoBlend(uint8_t idx, bool on) {
    tables_[idx].setAutoBlend(on);
  }
  inline static void setAllSnapshotAutoBlend(bool on) {
    for (uint8_t i = 0; i < 4; ++i) {
      tables_[i].setAutoBlend(on);
    }
  }
  inline static void setBlendK(uint16_t level) {
    LiveWavetable::setBlendK(level);
  }
  inline static void setAllSnapshotDepth(uint8_t depth) {
    for (uint8_t i = 0; i < 4; ++i) {
      tables_[i].setSnapshotDepth(depth);
    }
  }
  inline static void setSnapshotMode(bool activate) {
    for (uint8_t i = 0; i < 4; ++i) {
      tables_[i].setSnapshotMode(activate);
    }
  }
  inline static void setBlendDirection(int8_t direction) {
    for (uint8_t i = 0; i < 4; ++i) {
      tables_[i].setBlendDirection(direction);
    }
  }
  inline static int8_t getBlendDirection(uint8_t idx) {
    return tables_[idx].getBlendDirection();
  }
  inline static int16_t getBlendK() { return LiveWavetable::getBlendK(); }
  inline static uint8_t getSnapshotDepth(uint8_t idx) {
    return tables_[idx].getSnapshotDepth();
  }
  inline static bool snapshotModeActive(uint8_t idx) {
    return tables_[idx].snapshotModeActive();
  }
  inline static uint8_t getWriteFrame(uint8_t idx) {
    return tables_[idx].getWriteFrame();
  }
  inline static uint8_t getReadFrame(uint8_t idx) {
    return tables_[idx].getReadFrame();
  }
  inline static void flushRenderBuffers() {
    for (uint8_t i = 0; i < 4; ++i) {
      tables_[i].flushRenderBuffer();
    }
  }
  inline static void discardRenderBuffers() {
    for (uint8_t i = 0; i < 4; ++i) {
      tables_[i].discardRenderBuffer();
    }
  }
  inline static void setPhaseOffset(int32_t offset) { phase_offset_ = offset; }
  inline static void setTableRatio(uint8_t idx, int32_t ratio_q16) {
    tables_[idx].setRatio(ratio_q16);
  }
  inline static void setTableOffset(uint8_t idx, int32_t phase_offset) {
    tables_[idx].setOffset(phase_offset);
  }
  inline static void setHardSync(bool on) { hard_sync_ = on; }
  inline static void setLiveMode(bool on) { live_ = on; }
  inline static bool isLiveMode() { return live_; }
  inline uint32_t phase_increment() { return ComputePhaseIncrement(pitch_); }
  inline uint32_t master_phase() { return master_phase_; }

private:
  static const uint16_t kPitchTableStart = 128 * 128;
  static const uint16_t kOctave = 12 * 128;

  uint32_t ComputePhaseIncrement(int16_t pitch) {
    int32_t ref = pitch - kPitchTableStart;
    size_t shifts = 0;
    while (ref < 0) {
      ref += kOctave;
      ++shifts;
    }
    uint32_t a = braids::lut_oscillator_increments[ref >> 4];
    uint32_t b = braids::lut_oscillator_increments[(ref >> 4) + 1];
    uint32_t inc = a + (static_cast<int32_t>(b - a) * (ref & 0xf) >> 4);
    return static_cast<uint32_t>(inc * srFactor_ + 0.5f) >> shifts;
  }

  int16_t pitch_ = 0;
  int16_t p1_ = 0;
  int16_t p2_ = 0;
  int16_t w1_ = 0;
  int16_t w2_ = 0;
  int16_t w3_ = 0;
  int16_t w4_ = 0;

  uint32_t phases_[4] = {0, 0, 0, 0};
  uint32_t master_phase_ = 0;
  float srFactor_ = 1.f;

  // Shared across Cores
  inline static volatile bool live_ = false;
  // static volatile CaptureMode capture_mode_;
  inline static volatile uint8_t write_buf_ = 0;
  inline static volatile bool retrigger_ = false;
  inline static LiveWavetable tables_[4] = {};
  inline static volatile int32_t phase_offset_ = 0;
  inline static volatile bool hard_sync_ = false;
};

// volatile uint8_t WavetableStreamingOscillator::write_buf_ = 0;
// volatile bool WavetableStreamingOscillator::retrigger_ = false;
// volatile int32_t WavetableStreamingOscillator::phase_offset_ = 0;
// volatile bool WavetableStreamingOscillator::live_ = false;
// LiveWavetable WavetableStreamingOscillator::tables_[4] = {};
