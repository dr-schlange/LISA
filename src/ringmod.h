/*
  LISA (v0.3.0)

  Copyright (c) 2026 Dr Schlange
  Licensed under GNU GPLv3
*/
class Carrier {
public:
  static inline int16_t buffer[257];

  static inline void Init() {
    for (int i = 0; i < 257; i++)
      buffer[i] = Q15_ONE;
    write_idx_ = 0;
  }

  static inline void stream_carrier(int16_t sample) {
    buffer[write_idx_] = sample;
    if (write_idx_ == 0)
      buffer[256] = sample;
    write_idx_ = (write_idx_ + 1) & 255;
  }

private:
  static inline uint16_t write_idx_ = 0;
};

class RingMod {
public:
  // Q16, WT_RATIO_ONE == 1.0
  inline void set_ratio(int32_t ratio) { ratio_ = ratio; }
  // Q15 dry/wet
  inline void set_amount(int16_t amount) { amount_ = amount; }
  inline void set_sync(bool sync) { sync_ = sync; }

  inline void reset() { phase_ = 0; }

  inline void set_increment(uint32_t note_inc) {
    carrier_inc_ = (uint32_t)(((int64_t)note_inc * ratio_) >> 16);
  }

  inline int32_t Process(int32_t in, uint32_t next, bool wrapped) {
    if (amount_ == 0) {
      return in;
    }
    if (sync_ && wrapped)
      phase_ = (uint32_t)(((uint64_t)next * (uint32_t)ratio_) >> 16); // Q16 mul
    else
      phase_ += carrier_inc_;
    const int32_t ringed = MUL_Q15(in, Interpolate824(Carrier::buffer, phase_));
    return in + MUL_Q15(ringed - in, amount_);
  }

private:
  int32_t ratio_ = WT_RATIO_ONE;
  int16_t amount_ = 0;
  bool sync_ = false;
  uint32_t phase_ = 0;
  uint32_t carrier_inc_ = 0;
};
