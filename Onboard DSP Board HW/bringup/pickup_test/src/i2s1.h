// i2s1.h — I2S1 master transmitter to the DAC, fed by DMA1 stream 0
//
// Kernel clock PLL3_P (24.576 MHz) ÷ 12 → BCK 2.048 MHz; 64 BCK per frame →
// LRCK 32 kHz. The same PLL clocks the capture side, so the two never drift.
//
// Pins: PA4 = LRCK, PA5 = BCK, PA7 = DIN (all AF5).

#pragma once

#include <stdint.h>

// Plays `words` 32-bit samples (left, right, …) from `buffer`, round and round.
// Requires PLL3 running. The buffer must be somewhere DMA1 can reach: not DTCM.
void i2s1_start_dma(const int32_t *buffer, uint32_t words);

uint32_t i2s1_words_left();   // words DMA has still to fetch in this pass
bool i2s1_take_underrun();    // true if the transmit FIFO ran dry since the last call
bool i2s1_take_dma_error();
