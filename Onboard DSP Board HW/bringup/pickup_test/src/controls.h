// controls.h — what the two control pots do
//
// No hardware access, no maths library. Positions run 0 (anticlockwise) to 1
// (clockwise).

#pragma once

constexpr float cutoff_min_hz = 1500.0f;
constexpr float cutoff_max_hz = 6000.0f;

// A pot rarely reads exactly 0 or 1 at its stops. Treat the last 1 % at each end as the
// end, so full rotation really is full rotation.
inline float pot_travel(float raw) {
  float p = (raw - 0.01f) * (1.0f / 0.98f);
  return p < 0.0f ? 0.0f : (p > 1.0f ? 1.0f : p);
}

// 1500 × 4^p Hz: equal turns are equal musical intervals, two octaves in all, with
// 3 kHz in the middle.
inline float cutoff_from_position(float p) {
  float octaves = 2.0f * p;
  float whole   = octaves >= 1.0f ? 1.0f : 0.0f;
  float f       = octaves - whole;            // 0–1
  float power   = 1.0f + f * (0.693147f + f * (0.240227f + f * (0.0555041f +
                  f * (0.00961813f + f * 0.0015037f))));
  return cutoff_min_hz * (1.0f + whole) * power;
}

// Bridge pickup alone at 0, neck pickup alone at 1. (The neck pickup is on the board's
// "Pickup 1" header, the bridge on "Pickup 2".) What the two pickups have in common keeps
// the same level all the way across, as it does when two pickups share a passive blend
// control. Scaled so the middle is 1.0 for both: the plain sum.
struct blend_gains {
  float neck;
  float bridge;
};

inline blend_gains blend_from_position(float p) {
  return {2.0f * p, 2.0f * (1.0f - p)};
}
