// uart3.cpp — see uart3.h

#include "uart3.h"

#include <initializer_list>

#include "interrupts.h"
#include "ring.h"
#include "stm32h725xx.h"

volatile uart3_counters g_uart3 = {};

namespace {

constexpr uint32_t kernel_hz = 64000000;  // APB1, HSI
constexpr uint32_t baud      = 115200;

constexpr uint32_t tx_pin  = 10;  // PC10
constexpr uint32_t rx_pin  = 11;  // PC11
constexpr uint32_t rts_pin = 14;  // PB14

ring<256> g_rx;
ring<512> g_tx;

void set_field(volatile uint32_t &reg, uint32_t pin, uint32_t value) {
  reg = (reg & ~(3UL << (pin * 2))) | (value << (pin * 2));
}

}  // namespace

extern "C" void USART3_IRQHandler(void) {
  uint32_t start = DWT->CYCCNT;
  uint32_t isr   = USART3->ISR;

  uint32_t errors = isr & (USART_ISR_FE | USART_ISR_NE | USART_ISR_ORE);
  if (errors) {
    USART3->ICR = errors;  // same bit positions
    g_uart3.line_errors++;
  }
  while (USART3->ISR & USART_ISR_RXNE_RXFNE) {
    if (!g_rx.push((uint8_t)USART3->RDR)) {
      g_uart3.rx_lost++;
    }
  }
  // Interrupts only when the 16-byte FIFO has emptied, then refills it.
  if ((USART3->CR1 & USART_CR1_TXFEIE) && (isr & USART_ISR_TXFE)) {
    uint8_t byte;
    while ((USART3->ISR & USART_ISR_TXE_TXFNF) && g_tx.pop(byte)) {
      USART3->TDR = byte;
    }
    if (g_tx.used() == 0) {
      USART3->CR1 &= ~USART_CR1_TXFEIE;
    }
  }

  uint32_t cycles = DWT->CYCCNT - start;
  if (cycles > g_uart3.cycles_max) {
    g_uart3.cycles_max = cycles;
  }
}

void uart3_start() {
  RCC->D2CCIP2R &= ~RCC_D2CCIP2R_USART28SEL;  // kernel clock = APB1
  RCC->APB1LENR |= RCC_APB1LENR_USART3EN;
  (void)RCC->APB1LENR;

  USART3->CR1 = 0;
  USART3->CR2 = 0;
  USART3->CR3 = USART_CR3_EIE;
  USART3->BRR = (kernel_hz + baud / 2) / baud;
  USART3->CR1 = USART_CR1_FIFOEN | USART_CR1_TE | USART_CR1_RE;
  USART3->CR1 |= USART_CR1_UE;

  GPIOB->BSRR = 1UL << (rts_pin + 16);
  set_field(GPIOB->MODER, rts_pin, 1);
  for (uint32_t pin : {tx_pin, rx_pin}) {
    uint32_t shift = (pin - 8) * 4;
    set_field(GPIOC->PUPDR, pin, 1);
    GPIOC->AFR[1] = (GPIOC->AFR[1] & ~(0xFUL << shift)) | (7UL << shift);
    set_field(GPIOC->MODER, pin, 2);
  }

  NVIC_SetPriority(USART3_IRQn, priority_byte_mover);
  NVIC_EnableIRQ(USART3_IRQn);
  USART3->CR1 |= USART_CR1_RXNEIE_RXFNEIE;
}

bool uart3_read(uint8_t &byte) {
  return g_rx.pop(byte);
}

// The background only ever sets TXFEIE and the interrupt only ever clears it, so the
// read-modify-write here is safe: at worst it causes one interrupt with nothing to do.
bool uart3_write(const uint8_t *data, uint32_t len) {
  if (g_tx.space() < len) {
    return false;
  }
  for (uint32_t i = 0; i < len; i++) {
    g_tx.push(data[i]);
  }
  USART3->CR1 |= USART_CR1_TXFEIE;
  return true;
}
