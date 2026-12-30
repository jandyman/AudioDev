// host_check.cpp — runs the hardware-independent code on the computer
//
//   c++ -std=c++17 -Isrc tools/host_check.cpp src/pickup_mix.cpp -o /tmp/host_check
//   /tmp/host_check

#include <cmath>
#include <cstdio>

#include "mailbox.h"
#include "pickup_mix.h"

static int failures = 0;

static void check(bool ok, const char *what) {
  printf("%s  %s\n", ok ? "ok  " : "FAIL", what);
  failures += !ok;
}

static mix_gains same_gain(float g) {
  mix_gains m;
  for (float &x : m.gain) x = g;
  return m;
}

// One second of a different sine on each input; returns the RMS of the second half of
// the output, after the gains have settled.
static double run(const mix_gains &gains, float amplitude, mix_levels &levels) {
  pickup_mix mix;
  mix.set_target(gains);
  double acc = 0;
  int32_t in[32 * 8], out[64];
  for (int b = 0; b < 1000; b++) {
    for (int f = 0; f < 32; f++) {
      for (int ch = 0; ch < 8; ch++) {
        double t = (b * 32 + f) / 32000.0;
        in[f * 8 + ch] = (int32_t)(amplitude * 2147483647.0 *
                                   sin(2 * M_PI * 100 * (ch + 1) * t));
      }
    }
    mix.process(in, out, 32);
    for (int f = 0; b >= 500 && f < 32; f++) {
      double v = out[2 * f] / 2147483648.0;
      acc += v * v;
      if (out[2 * f] != out[2 * f + 1]) failures++;
    }
  }
  levels = mix.levels();
  return sqrt(acc / 16000);
}

int main() {
  mix_levels lv;
  double one = 0.05 / sqrt(2.0);
  check(fabs(run(same_gain(1), 0.05f, lv) / (one * sqrt(8.0)) - 1) < 1e-3, "all eight sum at unity");
  bool alone = true;
  for (int ch = 0; ch < 8; ch++) {
    mix_gains g = same_gain(0);
    g.gain[ch] = 2;
    alone = alone && fabs(run(g, 0.05f, lv) / (2 * one) - 1) < 1e-3;
  }
  check(alone, "each input alone, at x2");
  check(run(same_gain(0), 0.05f, lv) == 0, "gain 0 is silent");
  check(fabs(lv.in_peak[7] - 0.05) < 1e-4, "input peaks reported even when silent");
  run(same_gain(4), 0.5f, lv);
  check(lv.clipped > 0 && lv.out_peak > 1, "overload limits and is counted");

  // A step in gain must not step the output.
  pickup_mix mix;
  int32_t in[256], out[64], last = 0;
  double jump = 0;
  for (int i = 0; i < 256; i++) in[i] = 1 << 28;
  mix.set_target(same_gain(1));
  for (int b = 0; b < 100; b++) {
    if (b == 50) mix.set_target(same_gain(0));
    mix.process(in, out, 32);
    for (int f = 0; f < 32; f++) { jump = fmax(jump, fabs((double)out[2 * f] - last)); last = out[2 * f]; }
  }
  check(jump / 2147483648.0 < 0.01, "a gain change is smooth");

  mailbox<int> box;
  int v = 0;
  check(!box.take(v) && box.post(1) && !box.post(2) && box.take(v) && v == 1 && !box.take(v), "mailbox");
  printf("%d failure(s)\n", failures);
  return failures != 0;
}
