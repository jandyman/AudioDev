// main.cpp — the bass application on the onboard DSP board
//
// Plays the two pickups through the DAC. Control pot 1 blends between them; control pot 2
// moves the cutoff of a resonant low-pass (controls.h). Built on
// Python_STM32/docs/firmware_execution_architecture.md:
//
//   Audio interrupt  — on_audio_block(): mix eight inputs to one output
//   Byte mover       — the Bluetooth module's UART
//   Background loop  — pots, gains, meters, app link, LED; never waits
//   Between them     — two mailboxes, exchanged only at block boundaries
//
// Drivers, start-up and the app link's transport are in ../onboard.

#include <stdint.h>

#include "analog_in.h"
#include "audio_io.h"
#include "board.h"
#include "controls.h"
#include "link.h"
#include "mailbox.h"
#include "pickup_mix.h"
#include "timebase.h"
#include "uart3.h"

// ---- For inspection over SWD (Live Expressions) -------------------------------

struct bass_status {
  float pot_1;           // 0 anticlockwise – 1 clockwise
  float pot_2;
  float blend;           // 0 bridge alone – 1 neck alone
  float cutoff_hz;
  float battery_sense;   // fraction of the analog rail
  float in_peak[8];      // latest 1/15 s, by TDM slot; 1.0 = converter full scale
  float out_peak;
  uint32_t clipped;      // samples clipped since start
};

volatile bass_status g_status = {};

// Gain of each input, by TDM slot, on top of the blend; 1.0 = unity. Can be changed
// while running.
volatile float g_gain[mix_inputs] = {1.0f, 1.0f, 1.0f, 1.0f, 1.0f, 1.0f, 1.0f, 1.0f};

namespace {

// ---- Audio interrupt ------------------------------------------------------------

constexpr float sample_rate_hz       = 32000.0f;
constexpr uint32_t blocks_per_report = 67;  // 1 ms each: about 15 reports a second

mailbox<mix_settings> g_settings_box;  // background → audio
mailbox<mix_levels> g_levels_box;      // audio → background
pickup_mix g_mix;

void on_audio_block(const int32_t *in, int32_t *out, uint32_t frames) {
  static mix_settings settings;
  static uint32_t blocks = 0;

  if (g_settings_box.take(settings)) {
    g_mix.set_target(settings);
  }
  g_mix.process(in, out, frames);

  // If the last report has not been read yet, keep accumulating: no peak is lost.
  if (++blocks >= blocks_per_report && g_levels_box.post(g_mix.levels())) {
    g_mix.clear_levels();
    blocks = 0;
  }
}

// ---- Background -----------------------------------------------------------------

// Silent until the pots have been read once: audio starts with every gain at 0.
void update_controls() {
  static float pot_1 = -1.0f;
  static float pot_2 = 0.0f;

  if (!analog_in_ready()) {
    return;
  }
  constexpr float smoothing = 0.2f;  // per 10 ms: about 50 ms time constant
  float raw_1 = analog_in_read(analog_pot_1);
  float raw_2 = analog_in_read(analog_pot_2);
  if (pot_1 < 0.0f) {                // first time
    pot_1 = raw_1;
    pot_2 = raw_2;
  }
  pot_1 += (raw_1 - pot_1) * smoothing;
  pot_2 += (raw_2 - pot_2) * smoothing;

  float blend       = pot_travel(pot_1);
  float cutoff_hz   = cutoff_from_position(pot_travel(pot_2));
  blend_gains sides = blend_from_position(blend);

  mix_settings settings;
  for (uint32_t ch = 0; ch < mix_inputs; ch++) {
    settings.gain[ch] = g_gain[ch] * (ch < 4 ? sides.neck : sides.bridge);
  }
  settings.lowpass_g = lowpass_coefficient(cutoff_hz, sample_rate_hz);
  g_settings_box.post(settings);     // if full, the next pass sends it

  g_status.pot_1         = pot_1;
  g_status.pot_2         = pot_2;
  g_status.blend         = blend;
  g_status.cutoff_hz     = cutoff_hz;
  g_status.battery_sense = analog_in_read(analog_battery);
}

constexpr float battery_mv_full = 6600.0f;  // 1:1 divider, 3.3 V reference

// 0–1 to 0–65535.
uint16_t to_u16(float x) {
  return x >= 1.0f ? 65535 : (uint16_t)(x * 65535.0f + 0.5f);
}

void send_report(const mix_levels &levels) {
  report r = {};
  r.blend     = to_u16(g_status.blend);
  r.tone      = to_u16(pot_travel(g_status.pot_2));
  r.cutoff_hz = (uint16_t)(g_status.cutoff_hz + 0.5f);
  for (uint32_t ch = 0; ch < mix_inputs; ch++) {
    r.level[ch] = to_u16(levels.in_peak[ch]);
  }
  r.output     = to_u16(levels.out_peak);
  r.clipped    = levels.clipped > 65535 ? 65535 : (uint16_t)levels.clipped;
  r.battery_mv = (uint16_t)(g_status.battery_sense * battery_mv_full);
  link_send_report(r);
}

// Returns true if anything clipped since the last report.
bool update_meters() {
  mix_levels levels;
  if (!g_levels_box.take(levels)) {
    return false;
  }
  for (uint32_t ch = 0; ch < mix_inputs; ch++) {
    g_status.in_peak[ch] = levels.in_peak[ch];
  }
  g_status.out_peak = levels.out_peak;
  g_status.clipped  = g_status.clipped + levels.clipped;
  if (link_reporting()) {
    send_report(levels);
  }
  return levels.clipped != 0;
}

}  // namespace

int main() {
  board_start();
  uart3_start();
  audio_start(on_audio_block);
  g_stage = stage::running;

  interval_timer control_timer(10);
  interval_timer led_timer(500);
  interval_timer watch_timer(100);
  uint32_t started_ms   = millis();
  uint32_t clip_ms      = 0;
  uint32_t blocks_seen  = 0;
  bool unmuted  = false;
  bool clipping = false;

  while (true) {
    analog_in_poll();
    link_poll();
    if (control_timer.expired()) {
      update_controls();
    }
    if (update_meters()) {
      clipping = true;
      clip_ms  = millis();
      board_led(true);
    }
    if (clipping && (millis() - clip_ms) >= 1000) {
      clipping = false;
    }
    if (led_timer.expired() && !clipping) {
      board_led_toggle();
    }
    if (!unmuted && (millis() - started_ms) >= 100) {
      board_unmute();
      unmuted = true;
    }
    if (watch_timer.expired()) {
      uint32_t blocks = g_audio.blocks;
      require(blocks != blocks_seen, blocks != blocks_seen ? stage::running
                                                           : stage::audio_stopped);
      blocks_seen = blocks;
    }
  }
}
