# h725_blinky

First-light firmware for the onboard DSP board (STM32H725RGV6). Bare metal, no HAL,
runs on the 64 MHz HSI the part boots on; the PLLs are not touched.

## What it shows

| HSE (24 MHz crystal) | Status LED (PB10) | MCO1 test point (PA8) |
|---|---|---|
| Started within 100 ms | 1 Hz blink | 24 MHz (HSE ÷1) |
| Did not start | 5 Hz blink | 16 MHz (HSI ÷4) — proves the pin and pad work |

Nothing blinking at all means the code isn't running. Check the connection with
J-Link Commander first.

Over SWD, `g_bringup` holds:

- `supply_ok`: the supply configuration is SMPS-direct and VOS is ready.
- `supply_cr3`: the PWR_CR3 supply bits as found at boot. `0x6` means it was unconfigured (SMPSEN | LDOEN); `0x4` means it was already SMPS-direct.
- `hse_ok`: whether HSERDY was seen within 100 ms.
- `hse_start_ms`: the time from HSEON to HSERDY.
- `idcode`: DBGMCU_IDCODE. The low 12 bits should be 0x483.

## Supply configuration

PWR_CR3 is write-once per power-on reset. The firmware writes SMPS-direct, the only
mode the VFQFPN68 supports. A debugger reset does not clear the lock, so on later runs
the firmware only checks the value.

## Build and debug

`make` (arm-none-eabi-gcc). In STM32CubeIDE: File → Import → Existing Projects into
Workspace → this folder. Then run the `h725_blinky Default` debug configuration
(SEGGER J-Link, SWD, device STM32H725RG). It builds through the Makefile and stops at
`main`.

CMSIS headers are vendored in `cmsis/` (see `cmsis/README.md`).
