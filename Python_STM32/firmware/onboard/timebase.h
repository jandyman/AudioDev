// timebase.h — millisecond tick, short busy-waits, and the cycle counter

#pragma once

#include <stdint.h>

constexpr uint32_t core_hz = 64000000;  // HSI

void timebase_start();
uint32_t millis();
void delay_ms(uint32_t ms);  // start-up only: the background loop never waits
void delay_us(uint32_t us);

// "Has my period elapsed?" for the background loop.
class interval_timer {
 public:
  explicit interval_timer(uint32_t period_ms) : period_(period_ms), last_(millis()) {}

  bool expired() {
    if ((millis() - last_) < period_) {
      return false;
    }
    last_ += period_;
    return true;
  }

 private:
  uint32_t period_;
  uint32_t last_;
};
