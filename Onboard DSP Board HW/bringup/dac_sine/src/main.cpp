// main.cpp — DAC bring-up for the onboard DSP board (STM32H725RGV6)
//
// Plays a 1 kHz sine at −6 dBFS through I2S1 into the PCM5102A. The core stays
// on the 64 MHz HSI; only the audio clock chain is built:
//
//   HSE 24.000 MHz → ÷5 → 4.8 MHz → ×128 → VCO 614.4 MHz → ÷25 → PLL3_P 24.576 MHz
//   PLL3_P → I2S1 kernel clock → ÷12 → BCK 2.048 MHz → ÷64 → LRCK 32 kHz
//
// The tone is 32 samples per cycle, so it is exactly 1.000 kHz only if every
// divider above is what it should be. Measuring the frequency on a scope is the
// check: had the PLL rounded the odd ÷25 to ÷24 or ÷26, the tone would come
// out at 1.042 kHz or 0.962 kHz.
//
// Order:
//   1. SMPS-direct supply, 1 ms SysTick (as in h725_blinky).
//   2. Hold the DAC muted (XSMT, PC9, low).
//   3. HSE on; HSE to MCO1 on PA8 as before.
//   4. PLL3 configured and locked.
//   5. I2S1 master transmit, 32-bit data in 32-bit channels, Philips I2S.
//   6. Feed samples by polling the transmit FIFO; 20 ms after the bit clock
//      starts, release XSMT.
//
// Status LED (PB10), toggled from SysTick:
//   1 Hz — everything above succeeded and samples are flowing
//   5 Hz — something failed; g_bringup says what
//
// The output is mono: only the DAC's left channel is fitted, so the same
// sample goes to both channels and left/right order cannot matter.

#include <stdint.h>

#include "stm32h725xx.h"

namespace {

constexpr uint32_t hsi_hz          = 64000000;
constexpr uint32_t hse_timeout_ms  = 100;
constexpr uint32_t pll_timeout_ms  = 10;
constexpr uint32_t unmute_delay_ms = 20;

// PLL3: HSE / M * N / P. The register fields hold N-1 and P-1.
constexpr uint32_t pll3_m          = 5;
constexpr uint32_t pll3_n          = 128;
constexpr uint32_t pll3_p          = 25;
constexpr uint32_t pll3_rge_4_8mhz = 2;  // 4.8 MHz reference is in the 4–8 MHz range

// I2S1: BCK = kernel / (2 * I2SDIV + ODD) = 24.576 MHz / 12.
constexpr uint32_t i2s_div = 6;
constexpr uint32_t i2s_odd = 0;

constexpr uint32_t spi123sel_pll3_p = 2;
constexpr uint32_t mco1_src_hsi     = 0x0;
constexpr uint32_t mco1_src_hse     = 0x2;

constexpr uint32_t pwr_supply_mask = PWR_CR3_SMPSLEVEL | PWR_CR3_SMPSEXTHP |
                                     PWR_CR3_SMPSEN | PWR_CR3_LDOEN | PWR_CR3_BYPASS;
constexpr uint32_t pwr_supply_reset  = PWR_CR3_SMPSEN | PWR_CR3_LDOEN;
constexpr uint32_t pwr_supply_direct = PWR_CR3_SMPSEN;

// One cycle of a sine at half full scale (−6 dBFS), 32-bit.
constexpr int32_t sine_table[32] = {
            0,   209476638,   410903206,   596538995,
    759250125,   892783698,   992008094,  1053110175,
   1073741824,  1053110175,   992008094,   892783698,
    759250125,   596538995,   410903206,   209476638,
            0,  -209476638,  -410903206,  -596538995,
   -759250125,  -892783698,  -992008094, -1053110175,
  -1073741824, -1053110175,  -992008094,  -892783698,
   -759250125,  -596538995,  -410903206,  -209476638,
};

volatile uint32_t g_ms = 0;
volatile uint32_t g_led_half_period_ms = 100;  // fast until everything works

}  // namespace

// Bring-up results, for inspection over SWD (Live Expressions).
struct bringup_status {
  uint32_t supply_ok;
  uint32_t supply_cr3;
  uint32_t hse_ok;
  uint32_t hse_start_ms;
  uint32_t pll3_ok;      // 1 = PLL3RDY seen
  uint32_t pll3_p_read;  // DIVP3 read back as a divide ratio (expect 25)
  uint32_t unmuted;      // 1 = XSMT released
  uint32_t underruns;    // times the transmit FIFO ran dry (expect 0)
  uint32_t frames_sent;  // frames written (one sample per channel), wraps
};

volatile bringup_status g_bringup = {};

extern "C" void SysTick_Handler(void) {
  g_ms++;
  if ((g_ms % g_led_half_period_ms) == 0) {
    GPIOB->ODR ^= (1UL << 10);
  }
}

static bool wait_flag(volatile uint32_t &reg, uint32_t mask, uint32_t timeout_ms) {
  uint32_t start = g_ms;
  while ((g_ms - start) < timeout_ms) {
    if (reg & mask) {
      return true;
    }
  }
  return false;
}

// Write-once per power-on reset; see h725_blinky.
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

// One pin: mode (0 in, 1 out, 2 AF), speed (0 low … 3 very high), AF number.
// Push-pull, no pull resistor.
static void pin_setup(GPIO_TypeDef *port, uint32_t pin, uint32_t mode, uint32_t speed,
                      uint32_t af) {
  uint32_t idx   = pin / 8;
  uint32_t shift = (pin % 8) * 4;
  port->AFR[idx] = (port->AFR[idx] & ~(0xFUL << shift)) | (af << shift);
  port->OTYPER  &= ~(1UL << pin);
  port->OSPEEDR  = (port->OSPEEDR & ~(3UL << (pin * 2))) | (speed << (pin * 2));
  port->PUPDR   &= ~(3UL << (pin * 2));
  port->MODER    = (port->MODER & ~(3UL << (pin * 2))) | (mode << (pin * 2));
}

static bool start_hse() {
  RCC->CR &= ~RCC_CR_HSEBYP;
  RCC->CR |= RCC_CR_HSEON;

  uint32_t start = g_ms;
  bool ok = wait_flag(RCC->CR, RCC_CR_HSERDY, hse_timeout_ms);
  g_bringup.hse_start_ms = g_ms - start;
  return ok;
}

static void route_mco1(uint32_t source, uint32_t divide) {
  RCC->CFGR = (RCC->CFGR & ~(RCC_CFGR_MCO1 | RCC_CFGR_MCO1PRE)) |
              (source << RCC_CFGR_MCO1_Pos) | (divide << RCC_CFGR_MCO1PRE_Pos);
  pin_setup(GPIOA, 8, 2, 3, 0);
}

// PLLSRC is shared by all three PLLs; PLL1 and PLL2 stay off, so selecting HSE
// here affects nothing else.
static bool start_pll3() {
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
  g_bringup.pll3_p_read = ((RCC->PLL3DIVR & RCC_PLL3DIVR_P3) >> RCC_PLL3DIVR_P3_Pos) + 1;

  RCC->CR |= RCC_CR_PLL3ON;
  return wait_flag(RCC->CR, RCC_CR_PLL3RDY, pll_timeout_ms);
}

static void start_i2s1() {
  RCC->D2CCIP1R = (RCC->D2CCIP1R & ~RCC_D2CCIP1R_SPI123SEL) |
                  (spi123sel_pll3_p << RCC_D2CCIP1R_SPI123SEL_Pos);
  RCC->APB2ENR |= RCC_APB2ENR_SPI1EN;
  (void)RCC->APB2ENR;

  pin_setup(GPIOA, 4, 2, 1, 5);  // I2S1_WS  → LRCK
  pin_setup(GPIOA, 5, 2, 1, 5);  // I2S1_CK  → BCK
  pin_setup(GPIOA, 7, 2, 1, 5);  // I2S1_SDO → DIN

  SPI1->CR1 = 0;
  SPI1->I2SCFGR = SPI_I2SCFGR_I2SMOD |
                  (2UL << SPI_I2SCFGR_I2SCFG_Pos) |   // master transmit
                  (0UL << SPI_I2SCFGR_I2SSTD_Pos) |   // Philips I2S
                  (2UL << SPI_I2SCFGR_DATLEN_Pos) |   // 32-bit data
                  SPI_I2SCFGR_CHLEN |                 // 32-bit channel
                  (i2s_div << SPI_I2SCFGR_I2SDIV_Pos) |
                  (i2s_odd << SPI_I2SCFGR_ODD_Pos);   // MCKOE = 0: no master clock
  SPI1->CFG2 = SPI_CFG2_AFCNTR;  // keep the pins driven while disabled

  SPI1->CR1  = SPI_CR1_SPE;
  SPI1->TXDR = 0;                // preload one frame of silence
  SPI1->TXDR = 0;
  SPI1->CR1  = SPI_CR1_SPE | SPI_CR1_CSTART;
}

// TXP means room for one more 32-bit word, so write one word per check and
// alternate channels. XSMT is released from inside the loop so the FIFO never
// starves during the un-mute delay.
static void feed_forever() {
  uint32_t index = 0;
  bool right     = false;
  uint32_t start = g_ms;

  while (true) {
    if (SPI1->SR & SPI_SR_UDR) {
      g_bringup.underruns++;
      SPI1->IFCR = SPI_IFCR_UDRC;
    }
    if (SPI1->SR & SPI_SR_TXP) {
      SPI1->TXDR = (uint32_t)sine_table[index];
      if (right) {
        index = (index + 1) & 31;
        g_bringup.frames_sent++;
      }
      right = !right;
    }
    if (!g_bringup.unmuted && (g_ms - start) >= unmute_delay_ms) {
      GPIOC->BSRR = (1UL << 9);  // XSMT high: un-mute
      g_bringup.unmuted    = 1;
      g_led_half_period_ms = 500;
    }
  }
}

int main() {
  g_bringup.supply_ok = configure_supply();
  start_systick();

  RCC->AHB4ENR |= RCC_AHB4ENR_GPIOAEN | RCC_AHB4ENR_GPIOBEN | RCC_AHB4ENR_GPIOCEN;
  (void)RCC->AHB4ENR;

  GPIOB->BSRR = (1UL << (10 + 16));  // LED off
  pin_setup(GPIOB, 10, 1, 0, 0);
  GPIOC->BSRR = (1UL << (9 + 16));   // XSMT low: DAC muted
  pin_setup(GPIOC, 9, 1, 0, 0);

  g_bringup.hse_ok = start_hse();
  if (!g_bringup.hse_ok) {
    route_mco1(mco1_src_hsi, 4);     // 16 MHz on MCO1, LED keeps blinking fast
    while (true) {
    }
  }
  route_mco1(mco1_src_hse, 1);

  g_bringup.pll3_ok = start_pll3();
  if (!g_bringup.pll3_ok) {
    while (true) {
    }
  }

  start_i2s1();
  feed_forever();
}
