// capture.h — polled capture of all eight TDM slots (steps 4 and 5)
//
// Each capture restarts SAI4_B (so word 0 is slot 0), lets the codecs settle
// for 100 ms while draining the FIFO, then stores capture_frames frames of all
// eight slots in g_capture.
//
// Slot → input. Each codec's channels run in the opposite order to its header
// pins:
//   slots 0–3: codec A (0x4E), "Pickup 1" header pins 7, 6, 5, 4
//   slots 4–7: codec B (0x4D), "Pickup 2" header pins 7, 6, 5, 4
//
// Statistics are referred to the converter input in microvolts: digital full
// scale is 2 VRMS differential (2.828 V peak) at 0 dB gain, divided by the
// channel gain.

#pragma once

#include <stdint.h>

constexpr uint32_t capture_channels  = 8;
constexpr uint32_t capture_frames    = 2048;  // 64 ms at 32 kHz; 64 KB in DTCM
constexpr uint32_t capture_settle_ms = 100;

// Raw samples, [frame][slot], 32-bit words exactly as received (MSB-first
// two's complement, the converter's 24 bits in the top of the word).
extern int32_t g_capture[capture_frames][capture_channels];

struct channel_stats {
  int32_t mean_uv;   // DC offset
  int32_t min_uv;
  int32_t max_uv;
  int32_t rms_uv;    // AC only: standard deviation about the mean
};

struct capture_result {
  uint32_t frames;     // frames stored (capture_frames when complete)
  uint32_t overruns;   // FIFO overflows during the capture (expect 0)
  channel_stats ch[capture_channels];
};

capture_result capture_run();
