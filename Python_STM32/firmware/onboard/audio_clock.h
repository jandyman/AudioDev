// audio_clock.h — HSE and PLL3, the audio clock source (as proven by dac_sine)
//
//   HSE 24.000 MHz → ÷5 → 4.8 MHz → ×128 → VCO 614.4 MHz → ÷25 → PLL3_P 24.576 MHz
//
// PLL3_P feeds SAI4_B (codec TDM bus) and, later, I2S1 (DAC).

#pragma once

#include <stdint.h>

bool hse_start(uint32_t &start_ms);  // true once HSERDY; start_ms = time taken
bool pll3_start();                   // true once PLL3 locks
