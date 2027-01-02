// uart3.h — USART3 to the Bluetooth module, 115200 8N1, by interrupt
//
// The interrupt is a byte mover: it runs above audio, so it only moves bytes between
// the USART and two rings. Nothing here waits.
//
// Pins: PC10 = TX, PC11 = RX (AF7). PB14 (RTS) is held low, "ready". The module's flow
// control is off (its factory setting), so CTS is not used.

#pragma once

#include <stdint.h>

struct uart3_counters {
  uint32_t line_errors;   // framing, noise or overrun
  uint32_t rx_lost;       // bytes dropped because the background fell behind
  uint32_t cycles_max;    // longest interrupt, in core cycles
};

extern volatile uart3_counters g_uart3;

void uart3_start();
bool uart3_read(uint8_t &byte);                        // false if nothing is waiting
bool uart3_write(const uint8_t *data, uint32_t len);   // all of it, or false and none
