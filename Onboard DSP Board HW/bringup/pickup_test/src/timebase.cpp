// timebase.cpp — see timebase.h

#include "timebase.h"

#include "interrupts.h"
#include "stm32h725xx.h"

namespace {
volatile uint32_t g_ms = 0;
}

extern "C" void SysTick_Handler(void) {
  g_ms = g_ms + 1;
}

void timebase_start() {
  NVIC_SetPriority(SysTick_IRQn, priority_byte_mover);
  SysTick->LOAD = core_hz / 1000 - 1;
  SysTick->VAL  = 0;
  SysTick->CTRL = SysTick_CTRL_CLKSOURCE_Msk | SysTick_CTRL_TICKINT_Msk |
                  SysTick_CTRL_ENABLE_Msk;

  CoreDebug->DEMCR |= CoreDebug_DEMCR_TRCENA_Msk;
  DWT->LAR    = 0xC5ACCE55;  // unlock (Cortex-M7)
  DWT->CYCCNT = 0;
  DWT->CTRL  |= DWT_CTRL_CYCCNTENA_Msk;
}

uint32_t millis() {
  return g_ms;
}

void delay_ms(uint32_t ms) {
  uint32_t start = millis();
  while ((millis() - start) < ms) {
  }
}

void delay_us(uint32_t us) {
  uint32_t start = DWT->CYCCNT;
  uint32_t ticks = us * (core_hz / 1000000);
  while ((DWT->CYCCNT - start) < ticks) {
  }
}
