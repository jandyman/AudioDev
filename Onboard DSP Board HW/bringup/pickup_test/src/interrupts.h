// interrupts.h — every interrupt priority in this program, in one place
//
// Levels are those of Python_STM32/docs/firmware_execution_architecture.md. Lower
// number = more urgent. Priority 0 is left unused: it is what an interrupt gets when
// nobody sets its priority, so anything found there is a mistake.

#pragma once

#include <stdint.h>

constexpr uint32_t priority_byte_mover = 1;   // SysTick (and, later, the radio UART)
constexpr uint32_t priority_audio      = 4;   // capture DMA: runs the audio processing
constexpr uint32_t priority_deferred   = 15;  // PendSV: reserved, not used
