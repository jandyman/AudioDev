# dac_sine

DAC bring-up for the onboard DSP board (STM32H725RGV6): a 1 kHz sine at −6 dBFS
through I2S1 into the PCM5102A. Bare metal, no HAL. The core stays on the 64 MHz
HSI; the only clock chain built is the audio one:

```
HSE 24.000 MHz ÷5 ×128 ÷25 → PLL3_P 24.576 MHz → I2S1 ÷12 → BCK 2.048 MHz → LRCK 32 kHz
```

## What to check

| Check | Expect |
|---|---|
| Status LED (PB10) | 1 Hz blink. 5 Hz means a step failed (see `g_bringup`) |
| Tone frequency | **1.000 kHz**. 1.042 kHz means the PLL used ÷24 instead of ÷25; 0.962 kHz means ÷26 |
| Tone level at the DAC's left output pin | ≈1.05 VRMS (≈2.97 Vpp): −6 dBFS of the PCM5102A's 2.1 VRMS full scale. It is lower after the output attenuator and depends on the volume pot |
| MCO1 test point (PA8) | 24 MHz (HSE), as in `h725_blinky` |

An exact 1.000 kHz tone confirms the crystal, PLL3 (including the odd ÷25 the
bring-up was unsure of; confirmed 2026-12-22), the I2S1 clock setup and the DAC. With a
clean tone there is no need to probe the DAC's bus signals.

Over SWD, `g_bringup` holds:

- `supply_ok`, `supply_cr3`, `hse_ok`, `hse_start_ms`: the same as in `h725_blinky`.
- `pll3_ok`: whether PLL3 locked.
- `pll3_p_read`: the P divider read back. Expect 25.
- `unmuted`: whether the DAC's soft-mute line (XSMT, PC9) has been released.
- `underruns`: the number of times the I2S transmit FIFO ran dry. Expect 0.
- `frames_sent`: the number of stereo frames written. It should climb at 32,000 per second.

## Notes

- The output is mono (only the DAC's left channel is fitted), so the same sample
  goes to both channels.
- Samples are fed by polling the I2S FIFO, one 32-bit word at a time. There is no
  DMA yet.
- XSMT is held low through start-up and released 20 ms after the bit clock starts.

## Build and debug

`make` (arm-none-eabi-gcc). In STM32CubeIDE: File → Import → Existing Projects into
Workspace → this folder, then run the `dac_sine Default` debug configuration.
CMSIS headers are vendored in `cmsis/`.
