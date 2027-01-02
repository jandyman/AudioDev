// i2s1.cpp — see i2s1.h

#include "i2s1.h"

#include "stm32h725xx.h"
#include "timebase.h"

namespace {

constexpr uint32_t i2s_div         = 6;   // BCK = kernel / (2 × 6)
constexpr uint32_t spi123sel_pll3_p = 2;
constexpr uint32_t dmareq_spi1_tx  = 38;  // DMAMUX1 request line
constexpr uint32_t size_32bit      = 2;

constexpr uint32_t stream0_flags = DMA_LIFCR_CTCIF0 | DMA_LIFCR_CHTIF0 | DMA_LIFCR_CTEIF0 |
                                   DMA_LIFCR_CDMEIF0 | DMA_LIFCR_CFEIF0;

void af5_pin(uint32_t pin) {  // port A, pins 0–7, medium speed, push-pull
  uint32_t shift = pin * 4;
  GPIOA->AFR[0]  = (GPIOA->AFR[0] & ~(0xFUL << shift)) | (5UL << shift);
  GPIOA->OTYPER &= ~(1UL << pin);
  GPIOA->OSPEEDR = (GPIOA->OSPEEDR & ~(3UL << (pin * 2))) | (1UL << (pin * 2));
  GPIOA->PUPDR  &= ~(3UL << (pin * 2));
  GPIOA->MODER   = (GPIOA->MODER & ~(3UL << (pin * 2))) | (2UL << (pin * 2));
}

}  // namespace

void i2s1_start_dma(const int32_t *buffer, uint32_t words) {
  RCC->D2CCIP1R = (RCC->D2CCIP1R & ~RCC_D2CCIP1R_SPI123SEL) |
                  (spi123sel_pll3_p << RCC_D2CCIP1R_SPI123SEL_Pos);
  RCC->APB2ENR |= RCC_APB2ENR_SPI1EN;
  RCC->AHB1ENR |= RCC_AHB1ENR_DMA1EN;
  (void)RCC->AHB1ENR;

  af5_pin(4);
  af5_pin(5);
  af5_pin(7);

  SPI1->CR1     = 0;
  SPI1->I2SCFGR = SPI_I2SCFGR_I2SMOD |
                  (2UL << SPI_I2SCFGR_I2SCFG_Pos) |   // master transmit
                  (0UL << SPI_I2SCFGR_I2SSTD_Pos) |   // Philips I2S
                  (2UL << SPI_I2SCFGR_DATLEN_Pos) |   // 32-bit data
                  SPI_I2SCFGR_CHLEN |                 // 32-bit channel
                  (i2s_div << SPI_I2SCFGR_I2SDIV_Pos);
  SPI1->CFG2 = SPI_CFG2_AFCNTR;  // keep the pins driven while disabled

  DMA1_Stream0->CR = 0;
  while (DMA1_Stream0->CR & DMA_SxCR_EN) {
  }
  DMA1->LIFCR           = stream0_flags;
  DMAMUX1_Channel0->CCR = dmareq_spi1_tx;
  DMA1_Stream0->PAR     = (uint32_t)&SPI1->TXDR;
  DMA1_Stream0->M0AR    = (uint32_t)buffer;
  DMA1_Stream0->NDTR    = words;
  DMA1_Stream0->FCR     = 0;  // direct mode
  DMA1_Stream0->CR      = (1UL << DMA_SxCR_DIR_Pos) |   // memory to peripheral
                          (size_32bit << DMA_SxCR_PSIZE_Pos) |
                          (size_32bit << DMA_SxCR_MSIZE_Pos) |
                          DMA_SxCR_MINC | DMA_SxCR_CIRC |
                          (2UL << DMA_SxCR_PL_Pos);     // high priority
  DMA1_Stream0->CR |= DMA_SxCR_EN;

  SPI1->CFG1 |= SPI_CFG1_TXDMAEN;
  SPI1->CR1   = SPI_CR1_SPE;
  delay_us(5);                      // DMA fills the FIFO before the clocks start
  SPI1->CR1 = SPI_CR1_SPE | SPI_CR1_CSTART;
}

uint32_t i2s1_words_left() {
  return DMA1_Stream0->NDTR;
}

bool i2s1_take_underrun() {
  if (SPI1->SR & SPI_SR_UDR) {
    SPI1->IFCR = SPI_IFCR_UDRC;
    return true;
  }
  return false;
}

bool i2s1_take_dma_error() {
  if (DMA1->LISR & DMA_LISR_TEIF0) {
    DMA1->LIFCR = DMA_LIFCR_CTEIF0;
    return true;
  }
  return false;
}
