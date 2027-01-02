// startup.c — vector table and reset handler for STM32H725
//
// Hand-written, no ST startup file. The vector table covers the 16 Cortex-M7
// system entries plus all 163 STM32H725 interrupt lines (IRQn 0..162, from
// stm32h725xx.h). Every interrupt points at default_handler unless a handler
// of the same name is defined elsewhere (weak aliases below).
//
// reset_handler: load SP, enable the FPU, copy .data, zero .bss, run C++ static
// constructors, call main(). The FPU is enabled before any C runs because the build is
// -mfloat-abi=hard and nothing guarantees the compiler won't use an FP
// register for a copy loop.

#include <stdint.h>

#include "stm32h725xx.h"

#define IRQ_COUNT 163

typedef void (*vector_t)(void);

extern uint32_t _estack;
extern uint32_t _sidata, _sdata, _edata, _sbss, _ebss;
extern vector_t _sinit_array[], _einit_array[];

int main(void);
void reset_handler(void);
static void reset_body(void) __attribute__((used, noreturn));

// Unhandled exception or interrupt: mute the DAC, because playback DMA would go on
// repeating its last buffer, then park here so the debugger shows where it landed.
// VECTACTIVE in SCB->ICSR says which one.
void default_handler(void) {
  GPIOC->BSRR = 1UL << (9 + 16);  // XSMT low
  while (1) {
  }
}

void NMI_Handler(void)        __attribute__((weak, alias("default_handler")));
void HardFault_Handler(void)  __attribute__((weak, alias("default_handler")));
void MemManage_Handler(void)  __attribute__((weak, alias("default_handler")));
void BusFault_Handler(void)   __attribute__((weak, alias("default_handler")));
void UsageFault_Handler(void) __attribute__((weak, alias("default_handler")));
void SVC_Handler(void)        __attribute__((weak, alias("default_handler")));
void DebugMon_Handler(void)   __attribute__((weak, alias("default_handler")));
void PendSV_Handler(void)     __attribute__((weak, alias("default_handler")));
void SysTick_Handler(void)    __attribute__((weak, alias("default_handler")));
void USART3_IRQHandler(void)  __attribute__((weak, alias("default_handler")));
void BDMA_Channel0_IRQHandler(void) __attribute__((weak, alias("default_handler")));

__attribute__((section(".isr_vector"), used))
const vector_t g_vectors[16 + IRQ_COUNT] = {
  [0]  = (vector_t)&_estack,
  [1]  = reset_handler,
  [2]  = NMI_Handler,
  [3]  = HardFault_Handler,
  [4]  = MemManage_Handler,
  [5]  = BusFault_Handler,
  [6]  = UsageFault_Handler,
  [11] = SVC_Handler,
  [12] = DebugMon_Handler,
  [14] = PendSV_Handler,
  [15] = SysTick_Handler,
  [16 ... 16 + USART3_IRQn - 1] = default_handler,
  [16 + USART3_IRQn] = USART3_IRQHandler,
  [16 + USART3_IRQn + 1 ... 16 + BDMA_Channel0_IRQn - 1] = default_handler,
  [16 + BDMA_Channel0_IRQn] = BDMA_Channel0_IRQHandler,
  [16 + BDMA_Channel0_IRQn + 1 ... 16 + IRQ_COUNT - 1] = default_handler,
};

// Load MSP from _estack before anything touches the stack. A hardware reset
// already does this from vector[0], but a debugger that flashes the part and
// then starts at the ELF entry point does not: the core keeps whatever SP it
// had, which on a blank part is 0xFFFFFFFC (from erased flash), and the first
// push faults. Naked, so the compiler emits no prologue push ahead of this.
__attribute__((naked)) void reset_handler(void) {
  __asm volatile(
    "ldr r0, =_estack \n"
    "mov sp, r0       \n"
    "b   reset_body   \n"
  );
}

static void reset_body(void) {
  SCB->CPACR |= (3UL << 20U) | (3UL << 22U);  // CP10/CP11 full access
  __DSB();
  __ISB();

  uint32_t *src = &_sidata;
  for (uint32_t *dst = &_sdata; dst < &_edata;) {
    *dst++ = *src++;
  }
  for (uint32_t *dst = &_sbss; dst < &_ebss;) {
    *dst++ = 0;
  }
  for (vector_t *fn = _sinit_array; fn < _einit_array; fn++) {
    (*fn)();
  }

  SCB->VTOR = (uint32_t)g_vectors;
  __DSB();

  main();
  while (1) {
  }
}
