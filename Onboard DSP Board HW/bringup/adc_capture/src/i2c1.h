// i2c1.h — blocking I2C1 register access for the capture converters
//
// Every call polls the peripheral and gives up after a timeout, so a stuck bus
// returns an error instead of hanging. The interface is register-level on
// purpose (one register write or read per call): the device code above it does
// not care how a transaction is carried out, so this layer can later be
// replaced by an interrupt-driven state machine without touching that code.
//
// Pins: PB8 = SCL, PB9 = SDA, AF4, open-drain, external 4.7 kΩ pull-ups.
// Kernel clock: APB1 at 64 MHz (HSI). Bus speed: 100 kHz.

#pragma once

#include <stdint.h>

enum class i2c_result : uint8_t {
  ok        = 0,
  nack      = 1,  // no device acknowledged the address or a data byte
  timeout   = 2,  // a flag never arrived; the peripheral was reset
  bus_error = 3,  // misplaced START/STOP or lost arbitration
};

struct i2c_line_state {
  uint8_t scl;  // 1 = high
  uint8_t sda;
};

// Reads SCL/SDA as plain inputs and, if a device is holding SDA low, clocks
// SCL up to nine times and issues a STOP to free it. Call before i2c1_init().
// Returns the levels seen before any recovery.
i2c_line_state i2c1_check_and_recover();

void i2c1_init();

i2c_result i2c1_probe(uint8_t addr7);
i2c_result i2c1_write_reg(uint8_t addr7, uint8_t reg, uint8_t value);
i2c_result i2c1_read_reg(uint8_t addr7, uint8_t reg, uint8_t &value);
