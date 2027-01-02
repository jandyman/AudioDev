// board.h — start-up, status LED and DAC mute for the onboard DSP board (STM32H725RGV6)
//
// The core stays on the 64 MHz HSI for now.

#pragma once

#include <stdint.h>

// What the program got to. Anything but `running` with a fast LED is where it failed.
enum class stage : uint32_t {
  supply, codec_wake, crystal, pll, codec_a_config, codec_b_config, codec_a_status,
  codec_b_status, pots, running, audio_stopped,
};

extern volatile stage g_stage;  // for Live Expressions

// Everything needed before audio_start(): supply, tick, pins, both codecs, audio clocks,
// pots. Leaves the DAC muted and the LED on. Does not return if something fails.
void board_start();

// Record where we are and carry on, or stay here blinking fast with the DAC muted.
void require(bool ok, stage at);

void board_led(bool on);
void board_led_toggle();
void board_unmute();
