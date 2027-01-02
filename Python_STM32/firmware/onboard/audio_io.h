// audio_io.h — the audio interrupt: capture in, processing, playback out
//
// Capture DMA (BDMA) interrupts once per block of 32 frames, 1 ms. Each interrupt
// processes the half of the capture buffer that just filled into the same half of the
// playback buffer, which playback finished reading a moment earlier.

#pragma once

#include <stdint.h>

constexpr uint32_t audio_block_frames = 32;
constexpr uint32_t audio_in_channels  = 8;   // TDM slots 0–7

// Runs in the audio interrupt, once per block.
typedef void (*audio_callback)(const int32_t *in, int32_t *out, uint32_t frames);

// All counts except `blocks` and `cycles_max` should stay 0.
struct audio_counters {
  uint32_t blocks;
  uint32_t cycles_max;        // longest interrupt so far, in core cycles
  uint32_t overruns;          // the next block was already waiting when one finished
  uint32_t phase_errors;      // playback was inside the half being written
  uint32_t capture_lost;      // capture FIFO overflowed
  uint32_t playback_starved;  // playback FIFO ran dry
  uint32_t dma_errors;
};

extern volatile audio_counters g_audio;

// Requires PLL3, both codecs running and SAI4_B clocking. Playback starts with silence.
void audio_start(audio_callback callback);
