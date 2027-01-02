// pickup_mix.h — the audio processing: a gain per pickup signal, summed, then the
// resonant low-pass
//
// No hardware access, so it also builds natively (tools/host_check.cpp).

#pragma once

#include <stdint.h>

#include "resonant_lowpass.h"

constexpr uint32_t mix_inputs = 8;

// What the background sends to audio.
struct mix_settings {
  float gain[mix_inputs];
  float lowpass_g;          // from lowpass_coefficient()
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
  void set_target(const mix_settings &s) { target_ = s; }

  // in: `frames` frames of mix_inputs interleaved 32-bit samples.
  // out: `frames` stereo frames, the same sample on both sides.
  void process(const int32_t *in, int32_t *out, uint32_t frames);

  const mix_levels &levels() const { return levels_; }
  void clear_levels() { levels_ = {}; }

 private:
  mix_settings target_{};
  float gain_[mix_inputs] = {};  // these two move smoothly toward target_: no clicks
  float lowpass_g_ = 0.0f;
  resonant_lowpass lowpass_;
  mix_levels levels_{};
};
