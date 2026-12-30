// timebase.h — millisecond tick and short busy-waits, implemented in main.cpp

#pragma once

#include <stdint.h>

uint32_t millis();
void delay_ms(uint32_t ms);
void delay_us(uint32_t us);  // DWT cycle counter; core clock assumed 64 MHz
