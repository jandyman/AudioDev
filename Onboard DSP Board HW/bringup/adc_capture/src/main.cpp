// main.cpp — capture-path bring-up for the onboard DSP board (STM32H725RGV6)
//
// The capture test, built up a step at a time (README.md has the plan):
//   step 1 — talk to the two TLV320ADC5140s over I2C1      (passed 2026-12-22)
//   step 2 — SAI4_B generates the TDM bit clock and frame sync
//
// The core stays on the 64 MHz HSI. Step 1:
//
//   1. SMPS-direct supply, 1 ms SysTick, DWT cycle counter.
//   2. Hold the codecs' shared shutdown line (CODEC_SHDNZ, PC6) low for 30 ms.
//      A codec that was active takes up to 25 ms to reach shutdown and then
//      needs 1 ms there, so this guarantees a hardware reset to defaults even
//      when the MCU is reset by the debugger without the board power-cycling.
//   3. Check the bus lines as plain inputs: both should be high (pull-ups).
//      If SDA is held low, clock it free.
//   4. Release shutdown and wait 5 ms (SBAS892A: at least 1 ms).
//   5. Scan every 7-bit address. Expect exactly 0x4D and 0x4E.
//   6. On each codec: read four registers whose reset values are known, wake
//      it (P0_R2 = 0x81: internal analog regulator + sleep off), read that back,
//      then write ASI_CFG0 = 0x31 (unused TDM cycles Hi-Z, a setting the real
//      configuration needs anyway) and read that back.
//
// Step 2:
//
//   7. HSE and PLL3 (24.576 MHz), as proven by dac_sine.
//   8. SAI4_B as master receiver: SCK 8.192 MHz, FS 32 kHz, 8 × 32-bit slots.
//      The codecs' outputs stay disabled, so nothing drives the data line yet;
//      what arrives is meaningless and is thrown away.
//   9. After 10 ms of clocks, read ASI_STS on both codecs. 0x38 means the codec
//      detected 32 kHz at a 256× ratio. Informational at this step: the clock
//      monitor may not report until the channels are powered (step 3).
//  10. Drain the FIFO for one second and count words. 8 words per frame at
//      32 kHz is 256,000 words a second. The words arrive on the crystal clock
//      but the second is timed by SysTick on the HSI, so this compares the two
//      oscillators: it proves the frame is the right size, within the HSI's
//      accuracy, not that the rate is exact. The scope (and dac_sine's exact
//      1 kHz) is the frequency check.
//
// Status LED (PB10): 1 Hz = every check passed; 5 Hz = something failed, and
// g_i2c_test / g_sai_test say what.

#include <stdint.h>

#include "audio_clock.h"
#include "i2c1.h"
#include "sai4b.h"
#include "stm32h725xx.h"
#include "timebase.h"

namespace {

constexpr uint32_t hsi_hz = 64000000;

constexpr uint32_t shdnz_pin      = 6;  // PC6
constexpr uint32_t shdnz_low_ms   = 30;
constexpr uint32_t shdnz_settle_ms = 5;

constexpr uint8_t addr_codec_a = 0x4E;  // neck pickup, "Pickup 1"
constexpr uint8_t addr_codec_b = 0x4D;  // bridge pickup, "Pickup 2"

// Page 0 registers (SBAS892A §8.6.1.1).
constexpr uint8_t reg_page_cfg  = 0x00;
constexpr uint8_t reg_sleep_cfg = 0x02;
constexpr uint8_t reg_asi_cfg0  = 0x07;
constexpr uint8_t reg_asi_sts   = 0x15;
constexpr uint8_t reg_in_ch_en  = 0x73;

struct known_reset {
  uint8_t reg;
  uint8_t value;
};

constexpr known_reset reset_checks[4] = {
  {reg_sleep_cfg, 0x00},  // asleep, external-AREG setting
  {reg_asi_cfg0,  0x30},  // TDM, 32-bit words
  {reg_asi_sts,   0xFF},  // no clocks seen
  {reg_in_ch_en,  0xF0},  // channels 1–4 enabled
};

constexpr uint8_t sleep_cfg_wake = 0x81;  // AREG_SELECT | SLEEP_ENZ
constexpr uint8_t asi_cfg0_test  = 0x31;  // TDM, 32-bit, TX_FILL = Hi-Z

volatile uint32_t g_ms = 0;
volatile uint32_t g_led_half_period_ms = 100;

constexpr uint32_t pwr_supply_mask = PWR_CR3_SMPSLEVEL | PWR_CR3_SMPSEXTHP |
                                     PWR_CR3_SMPSEN | PWR_CR3_LDOEN | PWR_CR3_BYPASS;
constexpr uint32_t pwr_supply_reset  = PWR_CR3_SMPSEN | PWR_CR3_LDOEN;
constexpr uint32_t pwr_supply_direct = PWR_CR3_SMPSEN;

}  // namespace

// Results, for inspection over SWD (Live Expressions). i2c_result codes:
// 0 ok, 1 nack, 2 timeout, 3 bus_error.
struct codec_result {
  uint8_t addr;
  uint8_t probe;          // i2c_result of the address probe
  uint8_t reads[4];       // the four reset_checks registers as read
  uint8_t resets_ok;      // 1 = all four matched their datasheet reset values
  uint8_t wake_read;      // SLEEP_CFG after writing 0x81 (expect 0x81)
  uint8_t write_read;     // ASI_CFG0 after writing 0x31 (expect 0x31)
  uint8_t errors;         // transactions that did not return ok
  uint8_t last_error;     // i2c_result of the most recent failure
  uint8_t pass;
};

struct i2c_test {
  uint32_t supply_ok;
  uint8_t  scl_before;    // line levels with shutdown still held, before recovery
  uint8_t  sda_before;
  uint8_t  ack_count;     // devices that answered the scan
  uint8_t  acks[8];       // their addresses, first eight
  codec_result codec_a;
  codec_result codec_b;
  uint32_t done;
};

volatile i2c_test g_i2c_test = {};

struct sai_test {
  uint32_t hse_ok;
  uint32_t hse_start_ms;
  uint32_t pll3_ok;
  uint8_t  asi_sts_a;      // ASI_STS after clocks start (0x38 = 32 kHz, 256×)
  uint8_t  asi_sts_b;
  uint32_t words_per_s;    // words drained in the one-second window (≈256000)
  int32_t  hsi_fast_ppm;   // how far the HSI-timed window is short: (256000 - words) ppm
  uint32_t overruns;       // FIFO overflows in that window (expect 0)
  uint32_t pass;           // words_per_s within ±2 % and no overruns
  uint32_t words_total;    // keeps counting after the window
};

volatile sai_test g_sai_test = {};

uint32_t millis() {
  return g_ms;
}

void delay_ms(uint32_t ms) {
  uint32_t start = g_ms;
  while ((g_ms - start) < ms) {
  }
}

void delay_us(uint32_t us) {
  uint32_t start = DWT->CYCCNT;
  uint32_t ticks = us * (hsi_hz / 1000000);
  while ((DWT->CYCCNT - start) < ticks) {
  }
}

extern "C" void SysTick_Handler(void) {
  g_ms++;
  if ((g_ms % g_led_half_period_ms) == 0) {
    GPIOB->ODR ^= (1UL << 10);
  }
}

static bool configure_supply() {
  uint32_t cr3 = PWR->CR3 & pwr_supply_mask;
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

static void start_timebase() {
  SysTick->LOAD = hsi_hz / 1000 - 1;
  SysTick->VAL  = 0;
  SysTick->CTRL = SysTick_CTRL_CLKSOURCE_Msk | SysTick_CTRL_TICKINT_Msk |
                  SysTick_CTRL_ENABLE_Msk;

  CoreDebug->DEMCR |= CoreDebug_DEMCR_TRCENA_Msk;
  DWT->LAR    = 0xC5ACCE55;  // unlock (Cortex-M7)
  DWT->CYCCNT = 0;
  DWT->CTRL  |= DWT_CTRL_CYCCNTENA_Msk;
}

static void output_pin(GPIO_TypeDef *port, uint32_t pin, bool high) {
  port->BSRR     = high ? (1UL << pin) : (1UL << (pin + 16));
  port->OTYPER  &= ~(1UL << pin);
  port->OSPEEDR &= ~(3UL << (pin * 2));
  port->PUPDR   &= ~(3UL << (pin * 2));
  port->MODER    = (port->MODER & ~(3UL << (pin * 2))) | (1UL << (pin * 2));
}

static void scan_bus() {
  uint8_t count = 0;
  for (uint8_t addr = 0x08; addr <= 0x77; addr++) {
    if (i2c1_probe(addr) == i2c_result::ok) {
      if (count < 8) {
        g_i2c_test.acks[count] = addr;
      }
      count++;
    }
  }
  g_i2c_test.ack_count = count;
}

// Record a transaction's outcome; returns true if it was ok.
static bool note(volatile codec_result &c, i2c_result r) {
  if (r != i2c_result::ok) {
    c.errors++;
    c.last_error = (uint8_t)r;
    return false;
  }
  return true;
}

static void test_codec(volatile codec_result &c, uint8_t addr) {
  c.addr  = addr;
  c.probe = (uint8_t)i2c1_probe(addr);
  if (c.probe != (uint8_t)i2c_result::ok) {
    return;
  }

  note(c, i2c1_write_reg(addr, reg_page_cfg, 0));

  bool resets_ok = true;
  for (int i = 0; i < 4; i++) {
    uint8_t v = 0;
    if (note(c, i2c1_read_reg(addr, reset_checks[i].reg, v))) {
      c.reads[i] = v;
      resets_ok  = resets_ok && (v == reset_checks[i].value);
    } else {
      resets_ok = false;
    }
  }
  c.resets_ok = resets_ok;

  uint8_t v = 0;
  note(c, i2c1_write_reg(addr, reg_sleep_cfg, sleep_cfg_wake));
  delay_ms(2);  // SBAS892A: at least 1 ms after waking
  if (note(c, i2c1_read_reg(addr, reg_sleep_cfg, v))) {
    c.wake_read = v;
  }

  note(c, i2c1_write_reg(addr, reg_asi_cfg0, asi_cfg0_test));
  if (note(c, i2c1_read_reg(addr, reg_asi_cfg0, v))) {
    c.write_read = v;
  }

  c.pass = (c.errors == 0) && c.resets_ok && (c.wake_read == sleep_cfg_wake) &&
           (c.write_read == asi_cfg0_test);
}

int main() {
  g_i2c_test.supply_ok = configure_supply();
  start_timebase();

  RCC->AHB4ENR |= RCC_AHB4ENR_GPIOAEN | RCC_AHB4ENR_GPIOBEN | RCC_AHB4ENR_GPIOCEN;
  (void)RCC->AHB4ENR;
  output_pin(GPIOB, 10, false);         // status LED off
  output_pin(GPIOC, 9, false);          // DAC muted (XSMT), not used here
  output_pin(GPIOC, shdnz_pin, false);  // codecs held in shutdown
  delay_ms(shdnz_low_ms);

  i2c_line_state lines = i2c1_check_and_recover();
  g_i2c_test.scl_before = lines.scl;
  g_i2c_test.sda_before = lines.sda;

  GPIOC->BSRR = (1UL << shdnz_pin);     // release shutdown
  delay_ms(shdnz_settle_ms);

  i2c1_init();
  scan_bus();
  test_codec(g_i2c_test.codec_a, addr_codec_a);
  test_codec(g_i2c_test.codec_b, addr_codec_b);
  g_i2c_test.done = 1;

  bool i2c_pass = g_i2c_test.supply_ok && g_i2c_test.ack_count == 2 &&
                  g_i2c_test.codec_a.pass && g_i2c_test.codec_b.pass;

  // Step 2.
  uint32_t hse_ms = 0;
  g_sai_test.hse_ok       = hse_start(hse_ms);
  g_sai_test.hse_start_ms = hse_ms;
  g_sai_test.pll3_ok      = g_sai_test.hse_ok && pll3_start();
  if (!g_sai_test.pll3_ok) {
    while (true) {             // LED stays at 5 Hz
    }
  }

  sai4b_start();
  delay_ms(10);
  uint8_t sts = 0;
  if (i2c1_read_reg(addr_codec_a, reg_asi_sts, sts) == i2c_result::ok) {
    g_sai_test.asi_sts_a = sts;
  }
  if (i2c1_read_reg(addr_codec_b, reg_asi_sts, sts) == i2c_result::ok) {
    g_sai_test.asi_sts_b = sts;
  }

  // The I2C reads above let the FIFO overflow; start the window clean.
  uint32_t word = 0;
  while (sai4b_read(word)) {
  }
  sai4b_take_overrun();

  uint32_t words = 0;
  uint32_t overruns = 0;
  uint32_t start = millis();
  while ((millis() - start) < 1000) {
    if (sai4b_read(word)) {
      words++;
    }
    if (sai4b_take_overrun()) {
      overruns++;
    }
  }
  g_sai_test.words_per_s  = words;
  g_sai_test.hsi_fast_ppm = (int32_t)(((int64_t)256000 - (int64_t)words) * 1000000 / 256000);
  g_sai_test.overruns     = overruns;
  g_sai_test.pass = (overruns == 0) && (words > 250880) && (words < 261120);  // ±2 %

  g_led_half_period_ms = (i2c_pass && g_sai_test.pass) ? 500 : 100;

  // Keep the clocks running for the scope and keep the FIFO drained.
  while (true) {
    if (sai4b_read(word)) {
      g_sai_test.words_total++;
    }
  }
}
