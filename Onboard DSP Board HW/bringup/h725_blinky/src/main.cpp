// main.cpp — first-light firmware for the onboard DSP board (STM32H725RGV6)
//
// Runs entirely on the 64 MHz HSI that the part boots on; the PLLs are not
// touched. What it does, in order:
//
//   1. Locks the supply configuration to SMPS-direct, the only one this
//      package supports (VDDLDO is not bonded out on the VFQFPN68).
//   2. Starts a 1 ms SysTick.
//   3. Turns on the HSE crystal oscillator and waits up to 100 ms for HSERDY.
//   4. Routes a clock to MCO1 on PA8 (the MCO1 test point):
//        HSE started → HSE ÷1  = 24 MHz
//        HSE failed  → HSI ÷4  = 16 MHz  (proves the pin and test point work)
//   5. Blinks the status LED on PB10 (active high):
//        HSE started → 1 Hz
//        HSE failed  → 5 Hz
//
// The result is also left in g_bringup for a debugger (Live Expressions).

#include <stdint.h>

#include "stm32h725xx.h"

namespace {

constexpr uint32_t hsi_hz            = 64000000;
constexpr uint32_t hse_timeout_ms    = 100;
constexpr uint32_t led_period_ok_ms  = 1000;
constexpr uint32_t led_period_bad_ms = 200;

constexpr uint32_t mco1_src_hsi = 0x0;  // RCC_CFGR.MCO1 encodings (RM0468)
constexpr uint32_t mco1_src_hse = 0x2;

constexpr uint32_t pwr_supply_mask = PWR_CR3_SMPSLEVEL | PWR_CR3_SMPSEXTHP |
                                     PWR_CR3_SMPSEN | PWR_CR3_LDOEN | PWR_CR3_BYPASS;
constexpr uint32_t pwr_supply_reset  = PWR_CR3_SMPSEN | PWR_CR3_LDOEN;  // not yet configured
constexpr uint32_t pwr_supply_direct = PWR_CR3_SMPSEN;                  // SMPS supplies VCORE

volatile uint32_t g_ms = 0;

}  // namespace

// Bring-up results, for inspection over SWD.
struct bringup_status {
  uint32_t supply_ok;     // 1 = CR3 is (now) SMPS-direct and VOS is ready
  uint32_t supply_cr3;    // PWR_CR3 supply bits as found at boot
  uint32_t hse_ok;        // 1 = HSERDY seen within hse_timeout_ms
  uint32_t hse_start_ms;  // time from HSEON to HSERDY
  uint32_t idcode;        // DBGMCU_IDCODE: DEV_ID 0x483 in the low 12 bits
};

volatile bringup_status g_bringup = {};

extern "C" void SysTick_Handler(void) {
  g_ms++;
}

static void delay_ms(uint32_t ms) {
  uint32_t start = g_ms;
  while ((g_ms - start) < ms) {
  }
}

// The supply configuration is write-once per power-on reset. At reset it
// reads SMPSEN | LDOEN; the first write locks it. If it was already written
// (a debugger reset does not clear it), only check it matches.
static bool configure_supply() {
  uint32_t cr3 = PWR->CR3 & pwr_supply_mask;
  g_bringup.supply_cr3 = cr3;

  if (cr3 != pwr_supply_reset) {
    return cr3 == pwr_supply_direct;
  }
  PWR->CR3 = (PWR->CR3 & ~pwr_supply_mask) | pwr_supply_direct;

  for (uint32_t i = 0; i < 10000000; i++) {
    if (PWR->CSR1 & PWR_CSR1_ACTVOSRDY) {
      return true;
    }
  }
  return false;
}

static void start_systick() {
  SysTick->LOAD = hsi_hz / 1000 - 1;
  SysTick->VAL  = 0;
  SysTick->CTRL = SysTick_CTRL_CLKSOURCE_Msk | SysTick_CTRL_TICKINT_Msk |
                  SysTick_CTRL_ENABLE_Msk;
}

static bool start_hse() {
  RCC->CR &= ~RCC_CR_HSEBYP;  // crystal, not an external clock
  RCC->CR |= RCC_CR_HSEON;

  uint32_t start = g_ms;
  while ((g_ms - start) < hse_timeout_ms) {
    if (RCC->CR & RCC_CR_HSERDY) {
      g_bringup.hse_start_ms = g_ms - start;
      return true;
    }
  }
  return false;
}

// MCO1 prescaler field: 1..15 divides by that value (0 disables the output).
static void route_mco1(uint32_t source, uint32_t divide) {
  RCC->CFGR = (RCC->CFGR & ~(RCC_CFGR_MCO1 | RCC_CFGR_MCO1PRE)) |
              (source << RCC_CFGR_MCO1_Pos) | (divide << RCC_CFGR_MCO1PRE_Pos);

  // PA8: alternate function 0 (MCO1), push-pull, very high speed.
  GPIOA->MODER   = (GPIOA->MODER & ~(3UL << (8 * 2))) | (2UL << (8 * 2));
  GPIOA->OTYPER &= ~(1UL << 8);
  GPIOA->OSPEEDR |= (3UL << (8 * 2));
  GPIOA->PUPDR  &= ~(3UL << (8 * 2));
  GPIOA->AFR[1] &= ~(0xFUL << ((8 - 8) * 4));
}

static void led_init() {
  GPIOB->BSRR    = (1UL << (10 + 16));  // off before it becomes an output
  GPIOB->MODER   = (GPIOB->MODER & ~(3UL << (10 * 2))) | (1UL << (10 * 2));
  GPIOB->OTYPER &= ~(1UL << 10);
  GPIOB->OSPEEDR &= ~(3UL << (10 * 2));
  GPIOB->PUPDR  &= ~(3UL << (10 * 2));
}

static void led_toggle() {
  GPIOB->ODR ^= (1UL << 10);
}

int main() {
  g_bringup.supply_ok = configure_supply();
  g_bringup.idcode    = DBGMCU->IDCODE;
  start_systick();

  RCC->AHB4ENR |= RCC_AHB4ENR_GPIOAEN | RCC_AHB4ENR_GPIOBEN;
  (void)RCC->AHB4ENR;  // read back so the clock is on before the first GPIO write
  led_init();

  g_bringup.hse_ok = start_hse();
  if (g_bringup.hse_ok) {
    route_mco1(mco1_src_hse, 1);
  } else {
    route_mco1(mco1_src_hsi, 4);
  }

  uint32_t half_period = (g_bringup.hse_ok ? led_period_ok_ms : led_period_bad_ms) / 2;
  while (true) {
    led_toggle();
    delay_ms(half_period);
  }
}
