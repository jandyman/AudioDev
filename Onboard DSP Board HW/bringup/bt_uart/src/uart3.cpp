// uart3.cpp — polled USART3 access; see uart3.h

#include "uart3.h"

#include "stm32h725xx.h"
#include "timebase.h"

namespace {

constexpr uint32_t kernel_hz = 64000000;  // APB1, HSI
constexpr uint32_t baud      = 115200;

constexpr uint32_t tx_pin  = 10;  // PC10
constexpr uint32_t rx_pin  = 11;  // PC11
constexpr uint32_t cts_pin = 13;  // PB13
constexpr uint32_t rts_pin = 14;  // PB14
constexpr uint32_t af_usart3 = 7;

constexpr uint32_t write_timeout_ms = 100;  // 256 bytes take 22 ms

constexpr uint32_t mode_input = 0, mode_output = 1, mode_af = 2;
constexpr uint32_t pull_none = 0, pull_up = 1, pull_down = 2;

uart3_errors g_errors = {};

void set_mode(GPIO_TypeDef *port, uint32_t pin, uint32_t mode) {
  port->MODER = (port->MODER & ~(3UL << (pin * 2))) | (mode << (pin * 2));
}

void set_pull(GPIO_TypeDef *port, uint32_t pin, uint32_t pull) {
  port->PUPDR = (port->PUPDR & ~(3UL << (pin * 2))) | (pull << (pin * 2));
}

void set_af(GPIO_TypeDef *port, uint32_t pin, uint32_t af) {  // pins 8–15
  port->AFR[1] = (port->AFR[1] & ~(0xFUL << ((pin - 8) * 4))) | (af << ((pin - 8) * 4));
}

uart3_line probe(GPIO_TypeDef *port, uint32_t pin) {
  uart3_line line = {};
  set_mode(port, pin, mode_input);
  set_pull(port, pin, pull_down);
  delay_us(100);
  line.with_pulldown = (port->IDR >> pin) & 1;
  set_pull(port, pin, pull_up);
  delay_us(100);
  line.with_pullup = (port->IDR >> pin) & 1;
  return line;
}

void count_errors() {
  uint32_t isr = USART3->ISR;
  if (isr & USART_ISR_FE) {
    g_errors.framing++;
  }
  if (isr & USART_ISR_NE) {
    g_errors.noise++;
  }
  if (isr & USART_ISR_ORE) {
    g_errors.overrun++;
  }
  USART3->ICR = isr & (USART_ISR_FE | USART_ISR_NE | USART_ISR_ORE);  // same bit positions
}

}  // namespace

uart3_line uart3_probe_rx() {
  return probe(GPIOC, rx_pin);
}

uart3_line uart3_probe_cts() {
  return probe(GPIOB, cts_pin);  // leaves the pull-up on
}

void uart3_init() {
  RCC->D2CCIP2R &= ~RCC_D2CCIP2R_USART28SEL;  // kernel clock = APB1 (64 MHz)
  RCC->APB1LENR |= RCC_APB1LENR_USART3EN;
  (void)RCC->APB1LENR;

  USART3->CR1 = 0;
  USART3->CR2 = 0;
  USART3->CR3 = 0;
  USART3->BRR = (kernel_hz + baud / 2) / baud;  // 556: −0.08 % before HSI error
  USART3->CR1 = USART_CR1_FIFOEN | USART_CR1_TE | USART_CR1_RE;
  USART3->CR1 |= USART_CR1_UE;

  // RTS low before its pin becomes an output; TX already idles high from the
  // peripheral when its pin is handed over, so the module sees no false start bit.
  uart3_hold_module(false);
  set_mode(GPIOB, rts_pin, mode_output);
  set_pull(GPIOB, cts_pin, pull_up);
  set_af(GPIOB, cts_pin, af_usart3);
  set_mode(GPIOB, cts_pin, mode_af);
  set_pull(GPIOC, tx_pin, pull_up);  // holds TX idle while the USART is briefly off
  set_pull(GPIOC, rx_pin, pull_up);
  set_af(GPIOC, tx_pin, af_usart3);
  set_af(GPIOC, rx_pin, af_usart3);
  set_mode(GPIOC, tx_pin, mode_af);
  set_mode(GPIOC, rx_pin, mode_af);
}

void uart3_enable_cts(bool on) {
  USART3->CR1 &= ~USART_CR1_UE;  // CTSE can only change with the USART off
  if (on) {
    set_mode(GPIOB, cts_pin, mode_af);
    USART3->CR3 |= USART_CR3_CTSE;
  } else {
    USART3->CR3 &= ~USART_CR3_CTSE;
  }
  USART3->CR1 |= USART_CR1_UE;
}

void uart3_hold_module(bool hold) {
  GPIOB->BSRR = hold ? (1UL << rts_pin) : (1UL << (rts_pin + 16));
}

bool uart3_write(const uint8_t *data, uint32_t len) {
  uint32_t start = millis();
  uint32_t sent  = 0;
  while (sent < len || !(USART3->ISR & USART_ISR_TC)) {
    if (sent < len && (USART3->ISR & USART_ISR_TXE_TXFNF)) {
      USART3->TDR = data[sent++];
      continue;
    }
    if ((millis() - start) > write_timeout_ms) {
      USART3->RQR = USART_RQR_TXFRQ;
      return false;
    }
  }
  return true;
}

bool uart3_read(uint8_t &byte) {
  if (USART3->ISR & (USART_ISR_FE | USART_ISR_NE | USART_ISR_ORE)) {
    count_errors();
  }
  if (!(USART3->ISR & USART_ISR_RXNE_RXFNE)) {
    return false;
  }
  byte = (uint8_t)USART3->RDR;
  return true;
}

void uart3_flush_rx() {
  uint8_t discard = 0;
  while (uart3_read(discard)) {
  }
}

uart3_errors uart3_take_errors() {
  uart3_errors e = g_errors;
  g_errors = {};
  return e;
}
