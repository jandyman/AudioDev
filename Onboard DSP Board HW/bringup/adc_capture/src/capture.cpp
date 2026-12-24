// capture.cpp — polled capture of all eight TDM slots; see capture.h

#include "capture.h"

#include "codec.h"
#include "sai4b.h"
#include "timebase.h"

int32_t g_capture[capture_frames][capture_channels];

namespace {

constexpr uint32_t slots = capture_channels;

float sqrt_f(float x) {
  float r;
  __asm volatile("vsqrt.f32 %0, %1" : "=t"(r) : "t"(x));
  return r;
}

// Microvolts per count of the 32-bit word at the converter input.
float uv_per_count() {
  float uv = 2828427.0f / 2147483648.0f;  // 2.828 V peak = full scale at 0 dB
  for (uint8_t db = 0; db < codec_gain_db; db++) {
    uv /= 1.12201845f;                    // 1 dB
  }
  return uv;
}

int32_t to_uv(float counts, float scale) {
  float uv = counts * scale;
  return (int32_t)(uv < 0.0f ? uv - 0.5f : uv + 0.5f);
}

}  // namespace

capture_result capture_run() {
  capture_result r = {};

  sai4b_restart();
  uint32_t word = 0;
  uint32_t slot = 0;
  uint32_t frame = 0;

  // Settle while keeping count of slots, so alignment survives the wait.
  uint32_t start = millis();
  while ((millis() - start) < capture_settle_ms) {
    if (sai4b_read(word)) {
      slot = (slot + 1) % slots;
    }
  }
  sai4b_take_overrun();
  if (slot != 0) {               // finish the partial frame
    while (slot != 0) {
      if (sai4b_read(word)) {
        slot = (slot + 1) % slots;
      }
    }
  }

  while (frame < capture_frames) {
    if (!sai4b_read(word)) {
      continue;
    }
    g_capture[frame][slot] = (int32_t)word;
    if (++slot == slots) {
      slot = 0;
      frame++;
    }
  }
  if (sai4b_take_overrun()) {
    r.overruns = 1;
  }
  r.frames = frame;

  // Statistics, after the capture so the loop above stays tight.
  float scale = uv_per_count();
  for (uint32_t ch = 0; ch < capture_channels; ch++) {
    int64_t sum = 0;
    int32_t lo  = g_capture[0][ch];
    int32_t hi  = lo;
    for (uint32_t f = 0; f < capture_frames; f++) {
      int32_t v = g_capture[f][ch];
      sum += v;
      lo = (v < lo) ? v : lo;
      hi = (v > hi) ? v : hi;
    }
    float mean = (float)sum / (float)capture_frames;
    float acc  = 0.0f;
    for (uint32_t f = 0; f < capture_frames; f++) {
      float d = (float)g_capture[f][ch] - mean;
      acc += d * d;
    }
    r.ch[ch].mean_uv = to_uv(mean, scale);
    r.ch[ch].min_uv  = to_uv((float)lo, scale);
    r.ch[ch].max_uv  = to_uv((float)hi, scale);
    r.ch[ch].rms_uv  = to_uv(sqrt_f(acc / (float)capture_frames), scale);
  }

  return r;
}
