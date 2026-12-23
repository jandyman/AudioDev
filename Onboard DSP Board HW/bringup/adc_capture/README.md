# adc_capture

Capture-path bring-up for the onboard DSP board (STM32H725RGV6). It is built up
one step at a time; each step is added once the one before it passes.

| Step | What it proves | Status |
|---|---|---|
| 1. I2C | Bus lines idle high, both codecs answer, register reads and writes work | **passed 2026-12-22** |
| 2. SAI4_B clocks | 8.192 MHz bit clock and 32 kHz frame sync on the codec-bus test points | **passed 2026-12-22** |
| 3. Configure + `ASI_STS` | Both codecs accept the clocks (status reads 0x38) | — |
| 4. Capture, one codec | Polled reads of ADC-A's four slots into a buffer | — |
| 5. Both codecs, then BDMA | All eight slots, continuous capture | — |

Register settings and the bring-up order come from
`../../documentation/adc-firmware-init.md`.

## Step 1: I2C

Runs on the 64 MHz HSI with I2C1 at 100 kHz. In order, it:

1. Holds the codecs' shared shutdown line (PC6) low for 30 ms. This hardware-resets the codecs even after a debugger-only reset.
2. Reads SCL and SDA as plain inputs and records their levels. If a device is holding SDA low, it clocks SDA free.
3. Releases shutdown and waits 5 ms.
4. Scans every address from 0x08 to 0x77.
5. On each codec:
   - reads four registers whose datasheet reset values are known;
   - wakes the codec with P0_R2 = 0x81 (internal analog regulator on, sleep off) and reads that back;
   - writes ASI_CFG0 = 0x31 (TDM, 32-bit, unused cycles Hi-Z) and reads that back.

**Status LED (PB10):** 1 Hz means everything passed. 5 Hz means something failed; check `g_i2c_test`.

**`g_i2c_test` (Live Expressions):**

| Field | Expect |
|---|---|
| `scl_before`, `sda_before` | 1, 1. A 0 means a line is held low or a pull-up is missing |
| `ack_count`, `acks[]` | 2: 0x4D and 0x4E. 0x4C, the broadcast address, should not answer |
| `codec_a` (0x4E), `codec_b` (0x4D) | `probe` 0. `reads` = {0x00, 0x30, 0xFF, 0xF0}. `wake_read` 0x81. `write_read` 0x31. `errors` 0. `pass` 1 |

`i2c_result` codes: 0 ok, 1 no acknowledge, 2 timeout, 3 bus error.

How to read the results:

| Result | Likely cause |
|---|---|
| Nothing answers, lines high | Shutdown line not released, codec not powered, or wrong pin alternate function |
| Nothing answers, a line low | Pull-up or wiring fault, or a device holding the bus |
| One codec missing | That codec's address straps, supply or soldering |
| Answers but reads are wrong | Read sequence (repeated START), or the device is not in its reset state |

The codecs are left awake with nothing else configured. That is harmless: their
outputs and channels stay disabled.

## Step 2: SAI4_B clocks

This step runs after step 1, which is unchanged. It brings up the HSE and PLL3
(24.576 MHz), the same chain proven by `dac_sine`, then starts SAI4_B as a master
receiver: kernel clock ÷3 gives an 8.192 MHz SCK, and a 256-bit frame (8 slots ×
32 bits) gives a 32 kHz FS. FS is a one-bit-wide, active-high pulse on the first
bit of slot 0. No master clock is output.

The codecs' outputs are still disabled, so nothing drives the data line (PA0 has
its internal pull-down on). Received words are meaningless and are thrown away.

**On the scope**, at the codec-bus test vias:

| Signal | Expect |
|---|---|
| Bit clock (PA2) | 8.192 MHz square wave |
| Frame sync (PC0) | 32 kHz (31.25 µs period); pulses one bit clock wide (≈122 ns), high |
| Data (PA0) | Static, normally low: nothing drives it yet |

**`g_sai_test` (Live Expressions):**

| Field | Expect |
|---|---|
| `hse_ok`, `pll3_ok` | 1, 1 |
| `words_per_s` | ≈256000: 8 words per frame at 32 kHz. Pass is within ±2 %, because the one-second window is timed by the internal HSI oscillator, not the crystal. First run: 254515 |
| `hsi_fast_ppm` | How far the HSI runs fast, from that count. First run ≈ +5800 ppm (0.58 %) |
| `overruns` | 0 |
| `asi_sts_a`, `asi_sts_b` | 0x38 (shown as 56): the codec detected 32 kHz at a 256× ratio. Both read 0x38 on the first run, before any channel was powered |
| `pass` | 1 |
| `words_total` | Keeps climbing while the clocks run |

**Status LED:** 1 Hz now means steps 1 and 2 both passed.

## Build and debug

`make` (arm-none-eabi-gcc). In STM32CubeIDE: File → Import → Existing Projects into
Workspace → this folder, then run the `adc_capture Default` debug configuration.
CMSIS headers are vendored in `cmsis/`.
