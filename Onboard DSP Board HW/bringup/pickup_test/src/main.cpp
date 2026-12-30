// main.cpp — pickup listening test for the onboard DSP board (STM32H725RGV6)
//
// Plays the two pickups through the DAC, with no computer attached. Control pot 1 blends
// between them; control pot 2 moves the cutoff of a resonant low-pass (controls.h). It is
// the first program built on Python_STM32/docs/firmware_execution_architecture.md:
//
//   Audio interrupt  — on_audio_block(): mix eight inputs to one output
//   Byte mover       — the Bluetooth module's UART
//   Background loop  — pots, gains, meters, app link, LED; never waits
//   Between them     — two mailboxes, exchanged only at block boundaries
//
// The core stays on the 64 MHz HSI, as in the other bring-up programs.

#include <stdint.h>

#include "analog_in.h"
#include "audio_clock.h"
#include "audio_io.h"
#include "codec.h"
#include "controls.h"
#include "i2c1.h"
#include "link.h"
#include "mailbox.h"
#include "pickup_mix.h"
#include "sai4b.h"
#include "stm32h725xx.h"
#include "timebase.h"
#include "uart3.h"

// ---- For inspection over SWD (Live Expressions) -------------------------------

// What start-up got to. Anything but `running` with a fast LED is where it failed.
enum class stage : uint32_t {
  supply, codec_wake, crystal, pll, codec_a_config, codec_b_config, codec_a_status,
  codec_b_status, pots, running, audio_stopped,
};

struct test_status {
  stage at;
  float pot_1;           // 0 anticlockwise – 1 clockwise
  float pot_2;
  float blend;           // 0 bridge alone – 1 neck alone
  float cutoff_hz;
  float battery_sense;   // fraction of the analog rail
  float in_peak[8];      // latest 1/15 s, by TDM slot; 1.0 = converter full scale
  float out_peak;
  uint32_t clipped;      // samples clipped since start
};

volatile test_status g_status = {};

// Gain of each input, by TDM slot, on top of the blend; 1.0 = unity. Can be changed
// while running.
volatile float g_gain[mix_inputs] = {1.0f, 1.0f, 1.0f, 1.0f, 1.0f, 1.0f, 1.0f, 1.0f};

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

// ---- Audio interrupt ------------------------------------------------------------

constexpr float sample_rate_hz       = 32000.0f;
constexpr uint32_t blocks_per_report = 67;  // 1 ms each: about 15 reports a second

mailbox<mix_settings> g_settings_box;  // background → audio
mailbox<mix_levels> g_levels_box;      // audio → background
pickup_mix g_mix;

void on_audio_block(const int32_t *in, int32_t *out, uint32_t frames) {
  static mix_settings settings;
  static uint32_t blocks = 0;

  if (g_settings_box.take(settings)) {
    g_mix.set_target(settings);
  }
  g_mix.process(in, out, frames);

  // If the last report has not been read yet, keep accumulating: no peak is lost.
  if (++blocks >= blocks_per_report && g_levels_box.post(g_mix.levels())) {
    g_mix.clear_levels();
    blocks = 0;
  }
}

// ---- Start-up -------------------------------------------------------------------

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

// Record where we are and carry on, or stay here blinking fast with the DAC muted.
void require(bool ok, stage at) {
  g_status.at = at;
  if (ok) {
    return;
  }
  set_pin(GPIOC, xsmt_pin, false);
  while (true) {
    GPIOB->ODR ^= 1UL << led_pin;
    delay_ms(100);
  }
}

void start_up() {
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

// ---- Background -----------------------------------------------------------------

// Silent until the pots have been read once: audio starts with every gain at 0.
void update_controls() {
  static float pot_1 = -1.0f;
  static float pot_2 = 0.0f;

  if (!analog_in_ready()) {
    return;
  }
  constexpr float smoothing = 0.2f;  // per 10 ms: about 50 ms time constant
  float raw_1 = analog_in_read(analog_pot_1);
  float raw_2 = analog_in_read(analog_pot_2);
  if (pot_1 < 0.0f) {                // first time
    pot_1 = raw_1;
    pot_2 = raw_2;
  }
  pot_1 += (raw_1 - pot_1) * smoothing;
  pot_2 += (raw_2 - pot_2) * smoothing;

  float blend       = pot_travel(pot_1);
  float cutoff_hz   = cutoff_from_position(pot_travel(pot_2));
  blend_gains sides = blend_from_position(blend);

  mix_settings settings;
  for (uint32_t ch = 0; ch < mix_inputs; ch++) {
    settings.gain[ch] = g_gain[ch] * (ch < 4 ? sides.neck : sides.bridge);
  }
  settings.lowpass_g = lowpass_coefficient(cutoff_hz, sample_rate_hz);
  g_settings_box.post(settings);     // if full, the next pass sends it

  g_status.pot_1         = pot_1;
  g_status.pot_2         = pot_2;
  g_status.blend         = blend;
  g_status.cutoff_hz     = cutoff_hz;
  g_status.battery_sense = analog_in_read(analog_battery);
}

constexpr float battery_mv_full = 6600.0f;  // 1:1 divider, 3.3 V reference

// 0–1 to 0–65535.
uint16_t to_u16(float x) {
  return x >= 1.0f ? 65535 : (uint16_t)(x * 65535.0f + 0.5f);
}

void send_report(const mix_levels &levels) {
  report r = {};
  r.blend     = to_u16(g_status.blend);
  r.tone      = to_u16(pot_travel(g_status.pot_2));
  r.cutoff_hz = (uint16_t)(g_status.cutoff_hz + 0.5f);
  for (uint32_t ch = 0; ch < mix_inputs; ch++) {
    r.level[ch] = to_u16(levels.in_peak[ch]);
  }
  r.output     = to_u16(levels.out_peak);
  r.clipped    = levels.clipped > 65535 ? 65535 : (uint16_t)levels.clipped;
  r.battery_mv = (uint16_t)(g_status.battery_sense * battery_mv_full);
  link_send_report(r);
}

// Returns true if anything clipped since the last report.
bool update_meters() {
  mix_levels levels;
  if (!g_levels_box.take(levels)) {
    return false;
  }
  for (uint32_t ch = 0; ch < mix_inputs; ch++) {
    g_status.in_peak[ch] = levels.in_peak[ch];
  }
  g_status.out_peak = levels.out_peak;
  g_status.clipped  = g_status.clipped + levels.clipped;
  if (link_reporting()) {
    send_report(levels);
  }
  return levels.clipped != 0;
}

}  // namespace

int main() {
  start_up();
  uart3_start();
  audio_start(on_audio_block);
  g_status.at = stage::running;

  interval_timer control_timer(10);
  interval_timer led_timer(500);
  interval_timer watch_timer(100);
  uint32_t started_ms   = millis();
  uint32_t clip_ms      = 0;
  uint32_t blocks_seen  = 0;
  bool unmuted  = false;
  bool clipping = false;

  while (true) {
    analog_in_poll();
    link_poll();
    if (control_timer.expired()) {
      update_controls();
    }
    if (update_meters()) {
      clipping = true;
      clip_ms  = millis();
      set_pin(GPIOB, led_pin, true);
    }
    if (clipping && (millis() - clip_ms) >= 1000) {
      clipping = false;
    }
    if (led_timer.expired() && !clipping) {
      GPIOB->ODR ^= 1UL << led_pin;
    }
    if (!unmuted && (millis() - started_ms) >= 100) {
      set_pin(GPIOC, xsmt_pin, true);
      unmuted = true;
    }
    if (watch_timer.expired()) {
      uint32_t blocks = g_audio.blocks;
      require(blocks != blocks_seen, blocks != blocks_seen ? stage::running
                                                           : stage::audio_stopped);
      blocks_seen = blocks;
    }
  }
}
