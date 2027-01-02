// sai4b.h — SAI4 block B, master TDM receiver for the two capture converters
//
// 8 slots × 32 bits per frame. Kernel clock PLL3_P (24.576 MHz) ÷ 3 →
// SCK 8.192 MHz; 256 SCK per frame → FS 32 kHz. No master clock is output.
//
// Pins: PA2 = SCK_B (AF8), PC0 = FS_B (AF8), PA0 = SD_B (AF10, input).
// Frame sync is a one-bit-wide active-high pulse asserted on the first bit of
// slot 0; data is sampled on the SCK falling edge (adc-firmware-init.md §4).
//
// Used in two phases: free-running with nobody reading, so the codecs have clocks
// while they are configured; then stopped and restarted feeding DMA.

#pragma once

void sai4b_start();         // clocks only; requires PLL3 running
void sai4b_stop();          // finishes the current frame, then stops
void sai4b_start_dma();     // flush and restart: the first word delivered is slot 0
bool sai4b_take_overrun();  // true if the FIFO overflowed since the last call
