// sai4b.h — SAI4 block B, master TDM receiver for the two capture converters
//
// 8 slots × 32 bits per frame. Kernel clock PLL3_P (24.576 MHz) ÷ 3 →
// SCK 8.192 MHz; 256 SCK per frame → FS 32 kHz. No master clock is output.
//
// Pins: PA2 = SCK_B (AF8), PC0 = FS_B (AF8), PA0 = SD_B (AF10, input).
// Frame sync is a one-bit-wide active-high pulse asserted on the first bit of
// slot 0; data is sampled on the SCK falling edge (adc-firmware-init.md §4).
//
// Polled for now: the caller drains the FIFO with sai4b_read(). Words come out
// in slot order, so the slot of each word is known only by counting from a
// restart; an overrun (or any pause in reading longer than the 8-word FIFO,
// about 31 µs) breaks that count, so restart before relying on it.

#pragma once

#include <stdint.h>

void sai4b_start();                   // requires PLL3 running
void sai4b_restart();                 // disable, flush, re-enable: the next word read is slot 0
bool sai4b_read(uint32_t &word);      // true if a word was waiting in the FIFO
bool sai4b_take_overrun();            // true if the FIFO overflowed since last call
