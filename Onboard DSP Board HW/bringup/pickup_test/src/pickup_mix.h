// pickup_mix.h — the audio processing: a gain per pickup signal, summed to one output
//
// No hardware access, so it also builds natively (tools/host_check.cpp).

#pragma once

#include <stdint.h>

constexpr uint32_t mix_inputs = 8;

// What the background sends to audio.
struct mix_gains {
  float gain[mix_inputs];
};

// What audio sends to the background: the highest level since the last report,
// where 1.0 is full scale.
struct mix_levels {
  float in_peak[mix_inputs];
  float out_peak;           // before the output limit, so it can exceed 1.0
  uint32_t clipped;         // samples that hit the output limit, or an input in use
                            // at the converter's full scale
};

class pickup_mix {
 public:
  void set_target(const mix_gains &g) { target_ = g; }

  // in: `frames` frames of mix_inputs interleaved 32-bit samples.
  // out: `frames` stereo frames, the same sample on both sides.
  void process(const int32_t *in, int32_t *out, uint32_t frames);

  const mix_levels &levels() const { return levels_; }
  void clear_levels() { levels_ = {}; }

 private:
  mix_gains target_{};
  float gain_[mix_inputs] = {};  // moves smoothly toward target_: no clicks
  mix_levels levels_{};
};
