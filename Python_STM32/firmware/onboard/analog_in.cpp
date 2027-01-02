// analog_in.cpp — see analog_in.h
//
// Kernel clock: per_ck (the 64 MHz HSI) ÷ 16. The ADC may halve that again, so it runs
// at 2–4 MHz, slow enough for the lowest boost setting either way. Sampling for 387.5
// cycles is about 100–200 µs, far more than a 10 kΩ pot needs.

#include "analog_in.h"

#include "stm32h725xx.h"
#include "timebase.h"

namespace {

constexpr uint32_t adcsel_per_ck  = 2;
constexpr uint32_t presc_div16    = 7;
constexpr uint32_t sample_387_5   = 6;
constexpr uint32_t ready_ms       = 100;

constexpr uint8_t channel_of[analog_count] = {9, 8, 4};

// CR bits that act when written as 1: never write back what was read.
constexpr uint32_t cr_action_bits = ADC_CR_ADCAL | ADC_CR_JADSTP | ADC_CR_ADSTP |
                                    ADC_CR_JADSTART | ADC_CR_ADSTART | ADC_CR_ADDIS |
                                    ADC_CR_ADEN;

float g_value[analog_count] = {};
uint32_t g_input = 0;
bool g_converting = false;
bool g_ready      = false;

void cr_action(uint32_t bit) {
  ADC1->CR = (ADC1->CR & ~cr_action_bits) | bit;
}

bool wait_until(volatile uint32_t &reg, uint32_t mask, bool set) {
  uint32_t start = millis();
  while (((reg & mask) != 0) != set) {
    if ((millis() - start) > ready_ms) {
      return false;
    }
  }
  return true;
}

}  // namespace

bool analog_in_start() {
  GPIOB->MODER |= 3UL << (0 * 2);
  GPIOC->MODER |= (3UL << (4 * 2)) | (3UL << (5 * 2));

  RCC->D3CCIPR  = (RCC->D3CCIPR & ~RCC_D3CCIPR_ADCSEL) |
                  (adcsel_per_ck << RCC_D3CCIPR_ADCSEL_Pos);
  RCC->AHB1ENR |= RCC_AHB1ENR_ADC12EN;
  (void)RCC->AHB1ENR;
  ADC12_COMMON->CCR = presc_div16 << ADC_CCR_PRESC_Pos;

  ADC1->CR = 0;                  // out of deep power-down
  ADC1->CR = ADC_CR_ADVREGEN;
  delay_ms(1);                   // regulator start-up: microseconds
  cr_action(ADC_CR_ADCAL);       // offset calibration, single-ended
  if (!wait_until(ADC1->CR, ADC_CR_ADCAL, false)) {
    return false;
  }
  delay_us(10);                  // ADEN must not follow ADCAL immediately

  ADC1->ISR = ADC_ISR_ADRDY;
  cr_action(ADC_CR_ADEN);
  if (!wait_until(ADC1->ISR, ADC_ISR_ADRDY, true)) {
    return false;
  }

  ADC1->CFGR  = ADC_CFGR_OVRMOD;  // 16-bit, single software-started conversions
  ADC1->CFGR2 = 0;
  uint32_t preselect = 0;
  uint32_t sampling  = 0;
  for (uint8_t channel : channel_of) {
    preselect |= 1UL << channel;
    sampling  |= sample_387_5 << (channel * 3);  // channels 0–9 are in SMPR1
  }
  ADC1->PCSEL_RES0 = preselect;
  ADC1->SMPR1      = sampling;
  return true;
}

void analog_in_poll() {
  if (g_converting) {
    if (!(ADC1->ISR & ADC_ISR_EOC)) {
      return;
    }
    float v = (float)(ADC1->DR & 0xFFFF) * (1.0f / 65535.0f);  // reading DR clears EOC
    g_value[g_input] = (g_input == analog_battery) ? v : 1.0f - v;
    if (++g_input == analog_count) {
      g_input = 0;
      g_ready = true;
    }
  }
  ADC1->SQR1 = (uint32_t)channel_of[g_input] << ADC_SQR1_SQ1_Pos;  // one conversion
  cr_action(ADC_CR_ADSTART);
  g_converting = true;
}

bool analog_in_ready() {
  return g_ready;
}

float analog_in_read(analog_input input) {
  return g_value[input];
}
