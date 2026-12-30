// uart3.h — polled USART3 access for the Bluetooth module
//
// 115200 8N1 from the 64 MHz HSI. Nothing here blocks forever: a write that
// cannot finish (the module holding CTS off) times out. Reception has a
// 16-byte hardware FIFO, about 1.4 ms of data, so whoever is expecting bytes
// must keep calling uart3_read().
//
// Pins, all AF7, named from the MCU's side:
//   PC10 TX  → module RXD      PC11 RX  ← module TXD
//   PB14 RTS → module CTS      PB13 CTS ← module RTS
// RTS is driven as a plain output so a test can hold the module off on purpose.

#pragma once

#include <stdint.h>

// Levels of the module's two outputs, read as plain inputs against each pull.
// Driven high: 1 and 1. Driven low: 0 and 0. Not driven: 0 and 1.
struct uart3_line {
  uint8_t with_pulldown;
  uint8_t with_pullup;
};

struct uart3_errors {
  uint32_t framing;
  uint32_t noise;
  uint32_t overrun;  // the FIFO filled before it was read
};

uart3_line uart3_probe_rx();   // PC11; call before uart3_init()
uart3_line uart3_probe_cts();  // PB13; call with CTS disabled

void uart3_init();                    // CTS ignored, RTS low (module may send)
void uart3_enable_cts(bool on);       // on: hardware sends only while PB13 is low
void uart3_hold_module(bool hold);    // true: RTS high, asking the module not to send

bool uart3_write(const uint8_t *data, uint32_t len);  // false: timed out, output discarded
bool uart3_read(uint8_t &byte);                       // false: nothing waiting
void uart3_flush_rx();
uart3_errors uart3_take_errors();     // counts since the last call
