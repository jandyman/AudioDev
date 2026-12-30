// resonant_lowpass.h — two-pole low-pass with a fixed resonant peak: a pickup's voice
//
// State-variable form (trapezoidal integrators), because its cutoff can be moved every
// sample without clicks or instability. A plain biquad cannot promise that.
//
// "Cutoff" is the resonant frequency f0 of the equivalent analog filter. The top of the
// peak sits at 0.93 × f0, the response crosses 0 dB at 1.31 × f0, and above that it
// falls at 12 dB per octave (faster close to half the sample rate, where the digital
// filter must reach zero).
//
// No hardware access, no maths library.

#pragma once

// Peak height M relative to DC sets Q:  Q² = (M² + √(M⁴ − M²)) / 2.
// For 6 dB, M = 1.9953 and Q = 1.927.
constexpr float resonance_q = 1.927f;

// Cutoff in Hz to the filter's internal coefficient, tan(π f / fs). Rational
// approximation, good to 0.01 % up to 6 kHz at 32 kHz.
inline float lowpass_coefficient(float cutoff_hz, float sample_rate) {
  float x  = 3.14159265f * cutoff_hz / sample_rate;
  float x2 = x * x;
  return x * (15.0f - x2) / (15.0f - 6.0f * x2);
}

class resonant_lowpass {
 public:
  float process(float x, float g) {
    constexpr float k = 1.0f / resonance_q;
    float a1 = 1.0f / (1.0f + g * (g + k));
    float a2 = g * a1;
    float a3 = g * a2;

    float v3 = x - s2_;
    float v1 = a1 * s1_ + a2 * v3;
    float v2 = s2_ + a2 * s1_ + a3 * v3;
    s1_ = 2.0f * v1 - s1_;
    s2_ = 2.0f * v2 - s2_;
    return v2;
  }

 private:
  float s1_ = 0.0f;
  float s2_ = 0.0f;
};
