# Main board bring-up firmware

Bare-metal test programs for spin 1 of the onboard DSP board (STM32H725RGV6), one per
bring-up stage. Each is a self-contained STM32CubeIDE project (hand-written Makefile,
vendored CMSIS headers, J-Link debug configuration). Import with File → Import →
Existing Projects into Workspace.

| Project | Proves | Result |
|---|---|---|
| `h725_blinky` | Debug access, startup code, SMPS-direct supply, HSE crystal (MCO1 test point), status LED | Passed 2026-12-22 |
| `dac_sine` | PLL3 audio clock (24.576 MHz, odd ÷25), I2S1, PCM5102A output: a 1 kHz tone | Passed 2026-12-22 |
| `adc_capture` | I2C to both TLV320ADC5140s, SAI4_B TDM clocks, codec configuration, capture of all eight channels by polling | Passed 2026-12-23 (steps 1–5) |
| `bt_uart` | USART3 to the Bluetooth module: AT commands, 200-reply stress test, flow control, over-the-air echo | Passed 2026-12-27 (AT commands and phone-to-MCU echo; flow-control result not recorded) |
| `pickup_test` | Continuous DMA capture to DMA playback, control pots, battery sense; plays the pickups untethered, with blend and tone controls; reports to an app over Bluetooth | Passed 2026-12-30 in a bass. App link added since, not yet run |

Results, open items and anything that needed rework are tracked in
`../documentation/bring-up-risk-register.md` (§1 has the per-gate status).

**Lessons worth keeping**

- Load the stack pointer in the reset handler. A debugger that flashes and starts at the
  ELF entry point without a reset leaves SP at whatever the blank part had.
- The H725's supply configuration (PWR_CR3) is write-once per power-on reset; debugger
  resets do not clear it.
- SysTick runs on the HSI, which on this board measured ≈0.58 % fast against the crystal.
  Don't time crystal-derived rates with it to better than about ±2 %.
- Rebuild before dumping memory: a stale build with a different buffer layout dumps a file
  of the same size and produces convincing nonsense.
