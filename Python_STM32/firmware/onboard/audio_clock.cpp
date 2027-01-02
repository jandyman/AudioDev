// audio_clock.cpp — HSE and PLL3; see audio_clock.h

#include "audio_clock.h"

#include "stm32h725xx.h"
#include "timebase.h"

namespace {

constexpr uint32_t hse_timeout_ms = 100;
constexpr uint32_t pll_timeout_ms = 10;

// The register fields hold N-1 and P-1.
constexpr uint32_t pll3_m          = 5;
constexpr uint32_t pll3_n          = 128;
constexpr uint32_t pll3_p          = 25;
constexpr uint32_t pll3_rge_4_8mhz = 2;

bool wait_flag(volatile uint32_t &reg, uint32_t mask, uint32_t timeout_ms) {
  uint32_t start = millis();
  while ((millis() - start) < timeout_ms) {
    if (reg & mask) {
      return true;
    }
  }
  return false;
}

}  // namespace

bool hse_start(uint32_t &start_ms) {
  RCC->CR &= ~RCC_CR_HSEBYP;
  RCC->CR |= RCC_CR_HSEON;

  uint32_t start = millis();
  bool ok  = wait_flag(RCC->CR, RCC_CR_HSERDY, hse_timeout_ms);
  start_ms = millis() - start;
  return ok;
}

// PLLSRC is shared by all three PLLs; PLL1 and PLL2 stay off.
bool pll3_start() {
  RCC->PLLCKSELR = (RCC->PLLCKSELR & ~(RCC_PLLCKSELR_PLLSRC | RCC_PLLCKSELR_DIVM3)) |
                   RCC_PLLCKSELR_PLLSRC_HSE | (pll3_m << RCC_PLLCKSELR_DIVM3_Pos);

  // Integer mode, wide VCO range (VCOSEL = 0), only the P output enabled.
  RCC->PLLCFGR = (RCC->PLLCFGR & ~(RCC_PLLCFGR_PLL3FRACEN | RCC_PLLCFGR_PLL3VCOSEL |
                                   RCC_PLLCFGR_PLL3RGE | RCC_PLLCFGR_DIVQ3EN |
                                   RCC_PLLCFGR_DIVR3EN)) |
                 (pll3_rge_4_8mhz << RCC_PLLCFGR_PLL3RGE_Pos) | RCC_PLLCFGR_DIVP3EN;

  RCC->PLL3DIVR = ((pll3_n - 1) << RCC_PLL3DIVR_N3_Pos) |
                  ((pll3_p - 1) << RCC_PLL3DIVR_P3_Pos) |
                  (1UL << RCC_PLL3DIVR_Q3_Pos) | (1UL << RCC_PLL3DIVR_R3_Pos);

  RCC->CR |= RCC_CR_PLL3ON;
  return wait_flag(RCC->CR, RCC_CR_PLL3RDY, pll_timeout_ms);
}
