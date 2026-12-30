// codec.h — TLV320ADC5140 configuration for the pickup listening test
//
// Settings from documentation/adc-firmware-init.md §3: channel gain 9 dB (the low
// end of the operating range) and, unlike the instrument, the built-in 8 Hz
// high-pass rather than a 0.5 Hz one.
//
// Assumes page 0 is selected and the device is already awake (P0_R2 = 0x81,
// done in main.cpp).

#pragma once

#include <stdint.h>

struct codec_config_result {
  uint8_t writes;        // registers written
  uint8_t mismatches;    // read-backs that differed from what was written
  uint8_t bad_reg;       // first register that mismatched (0 if none)
  uint8_t bad_read;      // what it read back
  uint8_t errors;        // I2C transactions that failed
};

// first_slot: 0 for codec A (slots 0–3), 4 for codec B (slots 4–7).
// outputs_on: enable the four slot outputs on the shared data line.
// Leaves the channels powered up.
codec_config_result codec_configure(uint8_t addr7, uint8_t first_slot, bool outputs_on);

// Channel gain used by codec_configure, in dB (1 dB steps, 0–42).
constexpr uint8_t codec_gain_db = 9;

// Page 0 status registers.
constexpr uint8_t codec_reg_asi_sts  = 0x15;  // 0x38 = 32 kHz at 256×
constexpr uint8_t codec_reg_dev_sts0 = 0x76;  // bits 7–4: channels 1–4 powered
constexpr uint8_t codec_reg_dev_sts1 = 0x77;  // bits 7–5: mode, 7 = active, a channel on
