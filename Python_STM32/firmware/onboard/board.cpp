// board.cpp — see board.h

#include "board.h"

#include "analog_in.h"
#include "audio_clock.h"
#include "codec.h"
#include "i2c1.h"
#include "sai4b.h"
#include "stm32h725xx.h"
#include "timebase.h"

volatile stage g_stage = stage::supply;

namespace {

constexpr uint32_t led_pin   = 10;  // PB10
constexpr uint32_t shdnz_pin = 6;   // PC6: both codecs' shutdown, active low
constexpr uint32_t xsmt_pin  = 9;   // PC9: DAC mute, active low

constexpr uint8_t addr_codec_a = 0x4E;  // neck, "Pickup 1" header, slots 0–3
constexpr uint8_t addr_codec_b = 0x4D;  // bridge, "Pickup 2" header, slots 4–7
constexpr uint8_t reg_page_cfg   = 0x00;
constexpr uint8_t reg_sleep_cfg  = 0x02;
constexpr uint8_t sleep_cfg_wake = 0x81;  // AREG_SELECT | SLEEP_ENZ

constexpr uint32_t pwr_supply_mask = PWR_CR3_SMPSLEVEL | PWR_CR3_SMPSEXTHP |
                                     PWR_CR3_SMPSEN | PWR_CR3_LDOEN | PWR_CR3_BYPASS;
constexpr uint32_t pwr_supply_reset  = PWR_CR3_SMPSEN | PWR_CR3_LDOEN;
constexpr uint32_t pwr_supply_direct = PWR_CR3_SMPSEN;

void set_pin(GPIO_TypeDef *port, uint32_t pin, bool high) {
  port->BSRR = high ? (1UL << pin) : (1UL << (pin + 16));
}

void output_pin(GPIO_TypeDef *port, uint32_t pin, bool high) {
  set_pin(port, pin, high);
  port->OTYPER  &= ~(1UL << pin);
  port->OSPEEDR &= ~(3UL << (pin * 2));
  port->PUPDR   &= ~(3UL << (pin * 2));
  port->MODER    = (port->MODER & ~(3UL << (pin * 2))) | (1UL << (pin * 2));
}

// Write-once per power-on reset; see h725_blinky.
bool configure_supply() {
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

bool wake_codec(uint8_t addr) {
  uint8_t back = 0;
  bool ok = i2c1_write_reg(addr, reg_page_cfg, 0) == i2c_result::ok &&
            i2c1_write_reg(addr, reg_sleep_cfg, sleep_cfg_wake) == i2c_result::ok;
  delay_ms(2);  // SBAS892A: at least 1 ms after waking
  return ok && i2c1_read_reg(addr, reg_sleep_cfg, back) == i2c_result::ok &&
         back == sleep_cfg_wake;
}

bool codec_configured(uint8_t addr, uint8_t first_slot) {
  codec_config_result r = codec_configure(addr, first_slot, true);
  return r.errors == 0 && r.mismatches == 0;
}

// Channels powered, device active, 32 kHz clocks recognised.
bool codec_running(uint8_t addr) {
  uint8_t sts0 = 0, sts1 = 0, asi = 0;
  return i2c1_read_reg(addr, codec_reg_dev_sts0, sts0) == i2c_result::ok &&
         i2c1_read_reg(addr, codec_reg_dev_sts1, sts1) == i2c_result::ok &&
         i2c1_read_reg(addr, codec_reg_asi_sts, asi) == i2c_result::ok &&
         sts0 == 0xF0 && (sts1 & 0xE0) == 0xE0 && asi == 0x38;
}

}  // namespace

void require(bool ok, stage at) {
  g_stage = at;
  if (ok) {
    return;
  }
  set_pin(GPIOC, xsmt_pin, false);
  while (true) {
    GPIOB->ODR ^= 1UL << led_pin;
    delay_ms(100);
  }
}

void board_start() {
  bool supply_ok = configure_supply();
  timebase_start();

  RCC->AHB4ENR |= RCC_AHB4ENR_GPIOAEN | RCC_AHB4ENR_GPIOBEN | RCC_AHB4ENR_GPIOCEN;
  (void)RCC->AHB4ENR;
  output_pin(GPIOB, led_pin, true);
  output_pin(GPIOC, xsmt_pin, false);
  output_pin(GPIOC, shdnz_pin, false);
  require(supply_ok, stage::supply);

  delay_ms(30);  // guarantees the codecs a hardware reset even after a debugger reset
  i2c1_check_and_recover();
  set_pin(GPIOC, shdnz_pin, true);
  delay_ms(5);
  i2c1_init();
  bool a_awake = wake_codec(addr_codec_a);
  bool b_awake = wake_codec(addr_codec_b);
  require(a_awake && b_awake, stage::codec_wake);

  uint32_t crystal_ms = 0;
  require(hse_start(crystal_ms), stage::crystal);
  require(pll3_start(), stage::pll);
  sai4b_start();
  delay_ms(10);

  require(codec_configured(addr_codec_a, 0), stage::codec_a_config);
  require(codec_configured(addr_codec_b, 4), stage::codec_b_config);
  delay_ms(50);
  require(codec_running(addr_codec_a), stage::codec_a_status);
  require(codec_running(addr_codec_b), stage::codec_b_status);
  require(analog_in_start(), stage::pots);
}

void board_led(bool on) {
  set_pin(GPIOB, led_pin, on);
}

void board_led_toggle() {
  GPIOB->ODR ^= 1UL << led_pin;
}

void board_unmute() {
  set_pin(GPIOC, xsmt_pin, true);
}
