// audio_io.cpp — see audio_io.h
//
// The data cache is off in this program. Once it is turned on, both buffers need a
// non-cacheable MPU region.

#include "audio_io.h"

#include "i2s1.h"
#include "interrupts.h"
#include "sai4b.h"
#include "stm32h725xx.h"

volatile audio_counters g_audio = {};

namespace {

constexpr uint32_t capture_half   = audio_block_frames * audio_in_channels;  // words
constexpr uint32_t playback_half  = audio_block_frames * 2;
constexpr uint32_t dmareq_sai4_b  = 16;  // DMAMUX2 request line
constexpr uint32_t size_32bit     = 2;

// BDMA can only reach SRAM4; DMA1 cannot reach DTCM.
__attribute__((section(".dma_capture"), aligned(32)))
int32_t capture_buffer[2 * capture_half];

__attribute__((section(".dma_playback"), aligned(32)))
int32_t playback_buffer[2 * playback_half];

audio_callback g_callback = nullptr;

// Is playback DMA fetching from this half?
bool playing_from(uint32_t half) {
  uint32_t position = 2 * playback_half - i2s1_words_left();
  return (position >= playback_half) == (half == 1);
}

void capture_dma_setup() {
  RCC->AHB4ENR |= RCC_AHB4ENR_BDMAEN;
  (void)RCC->AHB4ENR;

  BDMA_Channel0->CCR = 0;
  BDMA->IFCR            = BDMA_IFCR_CGIF0;
  DMAMUX2_Channel0->CCR = dmareq_sai4_b;
  BDMA_Channel0->CPAR   = (uint32_t)&SAI4_Block_B->DR;
  BDMA_Channel0->CM0AR  = (uint32_t)capture_buffer;
  BDMA_Channel0->CNDTR  = 2 * capture_half;
  BDMA_Channel0->CCR    = (size_32bit << BDMA_CCR_PSIZE_Pos) |
                          (size_32bit << BDMA_CCR_MSIZE_Pos) |
                          BDMA_CCR_MINC | BDMA_CCR_CIRC |
                          (3UL << BDMA_CCR_PL_Pos) |
                          BDMA_CCR_HTIE | BDMA_CCR_TCIE | BDMA_CCR_TEIE;
  BDMA_Channel0->CCR   |= BDMA_CCR_EN;
}

}  // namespace

extern "C" void BDMA_Channel0_IRQHandler(void) {
  uint32_t start = DWT->CYCCNT;
  uint32_t flags = BDMA->ISR & (BDMA_ISR_HTIF0 | BDMA_ISR_TCIF0 | BDMA_ISR_TEIF0);
  BDMA->IFCR = flags;  // same bit positions

  if (flags & BDMA_ISR_TEIF0) {
    g_audio.dma_errors++;
  }
  if (flags & (BDMA_ISR_HTIF0 | BDMA_ISR_TCIF0)) {
    // Half-transfer means the first half just filled, transfer-complete the second.
    // Both at once means we are a block late (counted as an overrun when the previous
    // block finished): take the newer, the one DMA is not filling now.
    uint32_t half = (flags & BDMA_ISR_TCIF0) ? 1 : 0;
    if ((flags & BDMA_ISR_HTIF0) && (flags & BDMA_ISR_TCIF0)) {
      half = (BDMA_Channel0->CNDTR > capture_half) ? 1 : 0;
    }
    bool in_phase = !playing_from(half);
    g_callback(&capture_buffer[half * capture_half], &playback_buffer[half * playback_half],
               audio_block_frames);
    in_phase = in_phase && !playing_from(half);
    if (!in_phase) {
      g_audio.phase_errors++;
    }
    g_audio.blocks++;
  }

  if (sai4b_take_overrun()) {
    g_audio.capture_lost++;
  }
  if (i2s1_take_underrun()) {
    g_audio.playback_starved++;
  }
  if (i2s1_take_dma_error()) {
    g_audio.dma_errors++;
  }
  if (BDMA->ISR & (BDMA_ISR_HTIF0 | BDMA_ISR_TCIF0)) {
    g_audio.overruns++;
  }
  uint32_t cycles = DWT->CYCCNT - start;
  if (cycles > g_audio.cycles_max) {
    g_audio.cycles_max = cycles;
  }
}

// Playback starts just before capture. When the first half of the capture buffer is
// full, playback has then just finished the first half of its own buffer, so there is
// nearly a whole block of time to refill it. The two run from one PLL, so whatever
// offset they start with is kept; phase_errors would show a wrong one.
void audio_start(audio_callback callback) {
  g_callback = callback;
  for (int32_t &sample : capture_buffer) {
    sample = 0;
  }
  for (int32_t &sample : playback_buffer) {
    sample = 0;
  }
  __DSB();

  sai4b_stop();
  capture_dma_setup();
  NVIC_SetPriority(BDMA_Channel0_IRQn, priority_audio);
  NVIC_ClearPendingIRQ(BDMA_Channel0_IRQn);
  NVIC_EnableIRQ(BDMA_Channel0_IRQn);

  i2s1_start_dma(playback_buffer, 2 * playback_half);
  sai4b_start_dma();
}
