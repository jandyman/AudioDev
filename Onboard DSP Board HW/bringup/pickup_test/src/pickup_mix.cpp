// pickup_mix.cpp — see pickup_mix.h

#include "pickup_mix.h"

namespace {

constexpr float to_float   = 1.0f / 2147483648.0f;
constexpr float from_float = 2147483648.0f;
constexpr float out_max    = 0.9999f;   // leaves the float-to-int conversion in range
constexpr float in_clip    = 0.99f;
constexpr float smoothing  = 1.0f / 160.0f;  // per sample: 5 ms time constant at 32 kHz
constexpr float selected   = 1e-4f;     // an input with less gain than this is off

float magnitude(float x) {
  return x < 0.0f ? -x : x;
}

}  // namespace

void pickup_mix::process(const int32_t *in, int32_t *out, uint32_t frames) {
  for (uint32_t f = 0; f < frames; f++) {
    float sum = 0.0f;
    bool clip = false;
    for (uint32_t ch = 0; ch < mix_inputs; ch++) {
      float x = (float)in[ch] * to_float;
      gain_[ch] += (target_.gain[ch] - gain_[ch]) * smoothing;
      sum += x * gain_[ch];

      float level = magnitude(x);
      if (level > levels_.in_peak[ch]) {
        levels_.in_peak[ch] = level;
      }
      clip = clip || (level > in_clip && gain_[ch] > selected);
    }
    in += mix_inputs;

    lowpass_g_ += (target_.lowpass_g - lowpass_g_) * smoothing;
    sum = lowpass_.process(sum, lowpass_g_);

    float level = magnitude(sum);
    if (level > levels_.out_peak) {
      levels_.out_peak = level;
    }
    if (level > out_max) {
      sum  = sum < 0.0f ? -out_max : out_max;
      clip = true;
    }
    levels_.clipped += clip;

    int32_t sample = (int32_t)(sum * from_float);
    *out++ = sample;
    *out++ = sample;
  }
}
