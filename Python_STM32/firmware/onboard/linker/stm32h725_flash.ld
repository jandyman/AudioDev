/* Onboard DSP board — STM32H725RGV6 linker script
 *
 * Layout:
 *   FLASH    0x08000000  1 MB     vector table, code, rodata, .data LMA
 *   DTCMRAM  0x20000000  128 KB   .data (VMA) + .bss + stack
 *   AXISRAM  0x24000000  128 KB   playback DMA buffer (DMA1 cannot reach DTCM)
 *   SRAM4    0x38000000  16 KB    capture DMA buffer (all that BDMA can reach)
 *
 * Everything but the DMA buffers is in DTCM, which is present and full-size out
 * of reset whatever the TCM/AXI sharing option bytes say. The DMA sections are
 * not zeroed by the reset handler; audio_io.cpp does that.
 *
 * No heap. No _end/_sbrk. Any accidental malloc reference fails to link.
 */

ENTRY(reset_handler)

MEMORY
{
    FLASH   (rx)  : ORIGIN = 0x08000000, LENGTH = 1024K
    DTCMRAM (rwx) : ORIGIN = 0x20000000, LENGTH = 128K
    AXISRAM (rw)  : ORIGIN = 0x24000000, LENGTH = 128K
    SRAM4   (rw)  : ORIGIN = 0x38000000, LENGTH = 16K
}

/* Top of stack = top of DTCMRAM. Stack grows downward. */
_estack = ORIGIN(DTCMRAM) + LENGTH(DTCMRAM);

SECTIONS
{
    /* Must be first in FLASH: the core reads the initial MSP from
     * 0x08000000 and the reset vector from 0x08000004. */
    .isr_vector :
    {
        . = ALIGN(4);
        KEEP(*(.isr_vector))
        . = ALIGN(4);
    } > FLASH

    .text :
    {
        . = ALIGN(4);
        *(.text)
        *(.text*)
        *(.rodata)
        *(.rodata*)
        *(.glue_7)
        *(.glue_7t)
        *(.eh_frame)
        KEEP(*(.init))
        KEEP(*(.fini))
        . = ALIGN(4);
        _etext = .;
    } > FLASH

    /* C++ static constructors. reset_handler walks
     * [_sinit_array, _einit_array) before main(). */
    .init_array :
    {
        . = ALIGN(4);
        _sinit_array = .;
        KEEP(*(SORT(.init_array.*)))
        KEEP(*(.init_array))
        . = ALIGN(4);
        _einit_array = .;
    } > FLASH

    /* Initialized data: LMA in FLASH, VMA in DTCMRAM. */
    .data :
    {
        . = ALIGN(4);
        _sdata = .;
        *(.data)
        *(.data*)
        . = ALIGN(4);
        _edata = .;
    } > DTCMRAM AT > FLASH
    _sidata = LOADADDR(.data);

    .bss (NOLOAD) :
    {
        . = ALIGN(4);
        _sbss = .;
        *(.bss)
        *(.bss*)
        *(COMMON)
        . = ALIGN(4);
        _ebss = .;
    } > DTCMRAM

    .dma_playback (NOLOAD) :
    {
        . = ALIGN(32);
        KEEP(*(.dma_playback))
    } > AXISRAM

    .dma_capture (NOLOAD) :
    {
        . = ALIGN(32);
        KEEP(*(.dma_capture))
    } > SRAM4

    /* Fail the link if .bss leaves less than _min_stack below _estack. */
    _min_stack = 4K;
    ._stack_check (NOLOAD) :
    {
        . = ALIGN(8);
        . = . + _min_stack;
    } > DTCMRAM

    /* No C++ exceptions on this target. */
    /DISCARD/ :
    {
        *(.ARM.exidx*)
        *(.ARM.extab*)
    }
}
