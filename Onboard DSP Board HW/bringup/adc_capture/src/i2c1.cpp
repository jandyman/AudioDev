// i2c1.cpp — blocking I2C1 register access; see i2c1.h

#include "i2c1.h"

#include "stm32h725xx.h"
#include "timebase.h"

namespace {

constexpr uint32_t scl_pin    = 8;  // PB8
constexpr uint32_t sda_pin    = 9;  // PB9
constexpr uint32_t af_i2c1    = 4;
constexpr uint32_t timeout_ms = 5;

// 100 kHz from a 64 MHz kernel clock: PRESC 1 (31.25 ns), SCLDEL 7 (250 ns
// data setup), SDADEL 0, SCLH 125, SCLL 188 → 3.94 µs high + 5.91 µs low.
constexpr uint32_t timing_100khz_64mhz = 0x10707DBC;

void pins_as_gpio_open_drain() {
  GPIOB->BSRR    = (1UL << scl_pin) | (1UL << sda_pin);  // released (high)
  GPIOB->OTYPER |= (1UL << scl_pin) | (1UL << sda_pin);
  GPIOB->PUPDR  &= ~((3UL << (scl_pin * 2)) | (3UL << (sda_pin * 2)));
  GPIOB->MODER   = (GPIOB->MODER & ~((3UL << (scl_pin * 2)) | (3UL << (sda_pin * 2)))) |
                   (1UL << (scl_pin * 2)) | (1UL << (sda_pin * 2));
}

void pins_as_i2c() {
  GPIOB->AFR[1]  = (GPIOB->AFR[1] & ~((0xFUL << ((scl_pin - 8) * 4)) |
                                      (0xFUL << ((sda_pin - 8) * 4)))) |
                   (af_i2c1 << ((scl_pin - 8) * 4)) | (af_i2c1 << ((sda_pin - 8) * 4));
  GPIOB->OTYPER |= (1UL << scl_pin) | (1UL << sda_pin);
  GPIOB->PUPDR  &= ~((3UL << (scl_pin * 2)) | (3UL << (sda_pin * 2)));
  GPIOB->MODER   = (GPIOB->MODER & ~((3UL << (scl_pin * 2)) | (3UL << (sda_pin * 2)))) |
                   (2UL << (scl_pin * 2)) | (2UL << (sda_pin * 2));
}

uint8_t level(uint32_t pin) {
  return (GPIOB->IDR >> pin) & 1;
}

void set_line(uint32_t pin, bool high) {
  GPIOB->BSRR = high ? (1UL << pin) : (1UL << (pin + 16));
}

// Peripheral reset: clearing PE resets the state machine and the flags.
void reset_peripheral() {
  I2C1->CR1 &= ~I2C_CR1_PE;
  while (I2C1->CR1 & I2C_CR1_PE) {
  }
  I2C1->CR1 |= I2C_CR1_PE;
}

// Wait for `flag` in ISR, bailing out on NACK, bus error or timeout.
i2c_result wait_for(uint32_t flag) {
  uint32_t start = millis();
  while (true) {
    uint32_t isr = I2C1->ISR;
    if (isr & flag) {
      return i2c_result::ok;
    }
    if (isr & I2C_ISR_NACKF) {
      return i2c_result::nack;
    }
    if (isr & (I2C_ISR_BERR | I2C_ISR_ARLO)) {
      return i2c_result::bus_error;
    }
    if ((millis() - start) > timeout_ms) {
      return i2c_result::timeout;
    }
  }
}

// Every transaction ends here: make sure a STOP went out, clear the flags,
// and reset the peripheral if it is wedged.
i2c_result finish(i2c_result result) {
  uint32_t start = millis();
  while (!(I2C1->ISR & I2C_ISR_STOPF)) {
    if ((millis() - start) > timeout_ms) {
      reset_peripheral();
      return (result == i2c_result::ok) ? i2c_result::timeout : result;
    }
    if (!(I2C1->ISR & I2C_ISR_BUSY)) {
      break;
    }
  }
  I2C1->ICR = I2C_ICR_STOPCF | I2C_ICR_NACKCF | I2C_ICR_BERRCF | I2C_ICR_ARLOCF;
  if (result == i2c_result::timeout || result == i2c_result::bus_error) {
    reset_peripheral();
  }
  return result;
}

uint32_t cr2(uint8_t addr7, uint32_t nbytes, uint32_t extra) {
  return ((uint32_t)addr7 << 1) | (nbytes << I2C_CR2_NBYTES_Pos) | extra | I2C_CR2_START;
}

}  // namespace

i2c_line_state i2c1_check_and_recover() {
  RCC->AHB4ENR |= RCC_AHB4ENR_GPIOBEN;
  (void)RCC->AHB4ENR;
  pins_as_gpio_open_drain();
  delay_us(10);

  i2c_line_state seen = {level(scl_pin), level(sda_pin)};
  if (seen.sda == 0 && seen.scl == 1) {
    // A device is mid-byte and holding SDA. Clock it out, then send STOP.
    for (int i = 0; i < 9 && level(sda_pin) == 0; i++) {
      set_line(scl_pin, false);
      delay_us(5);
      set_line(scl_pin, true);
      delay_us(5);
    }
    set_line(sda_pin, false);
    delay_us(5);
    set_line(scl_pin, true);
    delay_us(5);
    set_line(sda_pin, true);
    delay_us(5);
  }
  return seen;
}

void i2c1_init() {
  RCC->D2CCIP2R &= ~RCC_D2CCIP2R_I2C1235SEL;  // kernel clock = APB1 (64 MHz)
  RCC->APB1LENR |= RCC_APB1LENR_I2C1EN;
  (void)RCC->APB1LENR;

  I2C1->CR1     = 0;
  I2C1->TIMINGR = timing_100khz_64mhz;
  I2C1->CR1     = I2C_CR1_PE;  // analog filter on (ANFOFF = 0), no digital filter
  pins_as_i2c();
}

// Address-only write: START, address, STOP. A present device acknowledges.
i2c_result i2c1_probe(uint8_t addr7) {
  I2C1->CR2 = cr2(addr7, 0, I2C_CR2_AUTOEND);
  i2c_result r = wait_for(I2C_ISR_STOPF);
  if (r == i2c_result::ok && (I2C1->ISR & I2C_ISR_NACKF)) {
    r = i2c_result::nack;
  }
  return finish(r);
}

i2c_result i2c1_write_reg(uint8_t addr7, uint8_t reg, uint8_t value) {
  I2C1->CR2 = cr2(addr7, 2, I2C_CR2_AUTOEND);
  i2c_result r = wait_for(I2C_ISR_TXIS);
  if (r == i2c_result::ok) {
    I2C1->TXDR = reg;
    r = wait_for(I2C_ISR_TXIS);
  }
  if (r == i2c_result::ok) {
    I2C1->TXDR = value;
    r = wait_for(I2C_ISR_STOPF);
  }
  if (r == i2c_result::ok && (I2C1->ISR & I2C_ISR_NACKF)) {
    r = i2c_result::nack;
  }
  return finish(r);
}

// Register address as a one-byte write, then a repeated START and a one-byte read.
i2c_result i2c1_read_reg(uint8_t addr7, uint8_t reg, uint8_t &value) {
  I2C1->CR2 = cr2(addr7, 1, 0);
  i2c_result r = wait_for(I2C_ISR_TXIS);
  if (r == i2c_result::ok) {
    I2C1->TXDR = reg;
    r = wait_for(I2C_ISR_TC);
  }
  if (r == i2c_result::ok) {
    I2C1->CR2 = cr2(addr7, 1, I2C_CR2_RD_WRN | I2C_CR2_AUTOEND);
    r = wait_for(I2C_ISR_RXNE);
  }
  if (r == i2c_result::ok) {
    value = (uint8_t)I2C1->RXDR;
    r = wait_for(I2C_ISR_STOPF);
  }
  return finish(r);  // on NACK the hardware sends STOP itself, AUTOEND or not
}
