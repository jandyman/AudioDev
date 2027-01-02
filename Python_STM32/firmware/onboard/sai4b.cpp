// sai4b.cpp — SAI4 block B, master TDM receiver; see sai4b.h

#include "sai4b.h"

#include "stm32h725xx.h"

namespace {

constexpr uint32_t sai4bsel_pll3_p = 2;

constexpr uint32_t mode_master_rx = 1;
constexpr uint32_t ds_32bit       = 7;
constexpr uint32_t mckdiv         = 3;    // with NODIV = 1: SCK = kernel / 3
constexpr uint32_t frame_bits     = 256;  // 8 slots × 32 bits
constexpr uint32_t slots          = 8;

// One pin: alternate function, high speed, push-pull, optional pull-down.
void af_pin(GPIO_TypeDef *port, uint32_t pin, uint32_t af, bool pull_down) {
  uint32_t idx   = pin / 8;
  uint32_t shift = (pin % 8) * 4;
  port->AFR[idx] = (port->AFR[idx] & ~(0xFUL << shift)) | (af << shift);
  port->OTYPER  &= ~(1UL << pin);
  port->OSPEEDR  = (port->OSPEEDR & ~(3UL << (pin * 2))) | (2UL << (pin * 2));
  port->PUPDR    = (port->PUPDR & ~(3UL << (pin * 2))) |
                   ((pull_down ? 2UL : 0UL) << (pin * 2));
  port->MODER    = (port->MODER & ~(3UL << (pin * 2))) | (2UL << (pin * 2));
}

}  // namespace

void sai4b_start() {
  RCC->D3CCIPR = (RCC->D3CCIPR & ~RCC_D3CCIPR_SAI4BSEL) |
                 (sai4bsel_pll3_p << RCC_D3CCIPR_SAI4BSEL_Pos);
  RCC->APB4ENR |= RCC_APB4ENR_SAI4EN;
  (void)RCC->APB4ENR;

  af_pin(GPIOA, 2, 8, false);   // SCK_B → both codecs' BCLK
  af_pin(GPIOC, 0, 8, false);   // FS_B  → both codecs' FSYNC
  af_pin(GPIOA, 0, 10, true);   // SD_B  ← shared SDOUT; pulled down while nothing drives it

  SAI_Block_TypeDef *b = SAI4_Block_B;
  b->CR1 = 0;
  while (b->CR1 & SAI_xCR1_SAIEN) {
  }

  b->CR1 = (mode_master_rx << SAI_xCR1_MODE_Pos) |   // free protocol, asynchronous
           (ds_32bit << SAI_xCR1_DS_Pos) |           // MSB first
           (0UL << SAI_xCR1_CKSTR_Pos) |             // drive on rising, sample on falling
           SAI_xCR1_NODIV |                          // SCK = kernel / MCKDIV
           (mckdiv << SAI_xCR1_MCKDIV_Pos);          // MCKEN = 0: no master clock out
  b->CR2 = SAI_xCR2_FFLUSH;

  b->FRCR = ((frame_bits - 1) << SAI_xFRCR_FRL_Pos) |
            (0UL << SAI_xFRCR_FSALL_Pos) |           // FS one bit wide
            (0UL << SAI_xFRCR_FSDEF_Pos) |           // FS = start of frame
            SAI_xFRCR_FSPOL |                        // active high
            (0UL << SAI_xFRCR_FSOFF_Pos);            // on the first bit of slot 0

  b->SLOTR = (0UL << SAI_xSLOTR_FBOFF_Pos) |
             (0UL << SAI_xSLOTR_SLOTSZ_Pos) |        // slot size = data size
             ((slots - 1) << SAI_xSLOTR_NBSLOT_Pos) |
             (((1UL << slots) - 1) << SAI_xSLOTR_SLOTEN_Pos);

  b->CLRFR = 0xFFFFFFFF;
  b->CR1  |= SAI_xCR1_SAIEN;   // master: SCK and FS start here
}

// Restart with DMA requests on, so the first word delivered is slot 0 of a frame.
// SAIEN clears at the end of the current frame. Clocks stop briefly, which the
// codecs ride through (they re-detect the clocks when they reappear).
void sai4b_stop() {
  SAI4_Block_B->CR1 &= ~SAI_xCR1_SAIEN;
  while (SAI4_Block_B->CR1 & SAI_xCR1_SAIEN) {
  }
}

void sai4b_start_dma() {
  SAI_Block_TypeDef *b = SAI4_Block_B;
  b->CR2  |= SAI_xCR2_FFLUSH;   // FIFO threshold 0: request on every word
  b->CLRFR = 0xFFFFFFFF;
  b->CR1  |= SAI_xCR1_DMAEN;
  b->CR1  |= SAI_xCR1_SAIEN;
}

bool sai4b_take_overrun() {
  if (SAI4_Block_B->SR & SAI_xSR_OVRUDR) {
    SAI4_Block_B->CLRFR = SAI_xCLRFR_COVRUDR;
    return true;
  }
  return false;
}
