/* h725_blinky — STM32H725RGV6 linker script
 *
 * Layout:
 *   FLASH    0x08000000  1 MB     vector table, code, rodata, .data LMA
 *   DTCMRAM  0x20000000  128 KB   .data (VMA) + .bss + stack
 *
 * DTCM is used for everything because it is present and full-size out of
 * reset whatever the TCM/AXI sharing option bytes say. The AXI SRAM at
 * 0x24000000 is left out until something (DMA buffers) actually needs it.
 *
 * No heap. No _end/_sbrk. Any accidental malloc reference fails to link.
 */

ENTRY(reset_handler)

MEMORY
{
    FLASH   (rx)  : ORIGIN = 0x08000000, LENGTH = 1024K
    DTCMRAM (rwx) : ORIGIN = 0x20000000, LENGTH = 128K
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
