# adc_capture

Capture-path bring-up for the onboard DSP board (STM32H725RGV6). It is built up
one step at a time; each step is added once the one before it passes.

| Step | What it proves | Status |
|---|---|---|
| 1. I2C | Bus lines idle high, both codecs answer, register reads and writes work | **passed 2026-12-22** |
| 2. SAI4_B clocks | 8.192 MHz bit clock and 32 kHz frame sync on the codec-bus test points | **passed 2026-12-22** |
| 3. Configure + status | Every setting reads back; both codecs report channels powered and clocks accepted | **passed 2026-12-22** |
| 4. Capture, one codec | Polled reads of codec A's four slots into a buffer, summarised per channel | **passed 2026-12-23** |
| 5. Both codecs | Both codecs share the data line; all eight slots captured | **passed 2026-12-23** |
| 6. BDMA | Continuous capture into SRAM4 | — |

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

## Step 3: configure and power up

This step runs after steps 1 and 2, which are unchanged. It configures both
codecs from `adc-firmware-init.md` §3 (`src/codec.cpp` holds the values) and reads
back every write:

- TDM with 32-bit words, and unused cycles Hi-Z on the shared data line.
- Bus keeper on during the LSB only (`ASI_CFG1` = 0x40). This gets revisited when both codecs share the line.
- Slots 0–3 for codec A (0x4E) and slots 4–7 for codec B (0x4D).
- Differential, DC-coupled inputs at 10 kΩ, with DRE and AGC off.
- **Two bring-up choices that differ from operation:**
  - Channel gain is 0 dB; operation will use 9–12 dB.
  - The digital high-pass is flat, so step 4 can measure offsets.
- Then channels 1–4 are enabled, outputs are enabled on **codec A only** (one device on the data line first), and both codecs power up.

After 50 ms it reads each codec's status.

**`g_codec_test` (Live Expressions):**

| Field | Expect |
|---|---|
| `a.config`, `b.config` | `writes` 18, `mismatches` 0, `errors` 0. On a mismatch, `bad_reg` and `bad_read` give the first register that differed and what it read |
| `dev_sts0` | 0xF0: channels 1–4 powered up |
| `dev_sts1` | 0xE0: active, with at least one channel on |
| `asi_sts` | 0x38: clocks still accepted after power-up |
| `pass` | 1 for each codec, and overall |

**Status LED:** steady on while the test runs (about 1.5 s). Then 1 Hz means steps 1–3 all passed, and 5 Hz means something failed. Step 4 does not change the LED: its results are measurements, not pass/fail.

First run (2026-12-22): both codecs `dev_sts0` 0xF0, `dev_sts1` 0xE0, `asi_sts` 0x38, every write read back.

**On the bench:**
- The codecs' VREF pins should sit at 2.75 V once they are powered.
- The data test via should now show activity during the first half of each frame (codec A's slots 0–3). The second half should be idle, because codec B's outputs are still off.
- With nothing connected to the inputs, the data values are meaningless.

## Step 4: capture codec A

This step runs after steps 1–3, which are unchanged (`src/capture.cpp`). It:

1. Restarts SAI4_B, so that the first word read is slot 0.
2. Lets the codecs settle for 100 ms while draining the FIFO.
3. Stores 4096 frames (128 ms) of slots 0–3 in `g_capture`.
4. Summarises each channel in `g_capture_test`, in microvolts at the converter input.

Slots 4–7 belong to codec B, whose outputs are off, so they should read zero. Their largest value is kept as a check that the slot count is aligned.

**To capture again after changing the setup,** set `g_capture_request` to 1 in Live
Expressions. It returns to 0 when the new capture is done, and `count` goes up by 1.

**`g_capture_test`:**

| Field | Expect |
|---|---|
| `frames` | 4096 |
| `overruns` | 0 |
| `idle_max` | Small, or 67108864 (0x04000000). No driver owns slots 4–7, so after channel 4's last bit the line drifts down slowly through PA0's weak pull-down: a 1 in channel 4's LSB reads as ones in the first ~6 bits of slot 4 (0xFC000000). A large, irregular value, or a shorted input showing up at the wrong index, means misaligned slots |
| `mean_uv[4]` | Offset per channel; index 0–3 = channels 1–4 (see the pin table below) |
| `min_uv`, `max_uv` | Signal extremes |
| `rms_uv[4]` | AC level about the mean: noise when nothing is applied |

Scaling: digital full scale is 2.828 V peak at 0 dB gain (`codec_gain_db` in
`src/codec.h`), so 1 mV at the input reads as 1000.

**Which input is which.** Codec A (0x4E) is the one on the **"Pickup 1"** header. Its
channels run in the opposite order to the header pins (traced from the board file):

| Pickup 1 header pin | Connection | `g_capture_test` index | TDM slot |
|---|---|---|---|
| 1 | Ground | — | — |
| 2 | Reference (bias), through 100 Ω | — | — |
| 3 | Analog rail, 3.3 V (preamp supply) | — | — |
| 4 | Channel 4 hot input | 3 | 3 |
| 5 | Channel 3 hot input | 2 | 2 |
| 6 | Channel 2 hot input | 1 | 1 |
| 7 | Channel 1 hot input | 0 | 0 |

"Pickup 2" is wired the same way into codec B (0x4D, slots 4–7), which this step
does not capture. Which string each pin carries depends on the preamp board's
wiring.

**First run, 2026-12-23** (gain 0 dB, pin 7 tied to pin 2, pins 4–6 open):

| | ch 1 (pin 7, shorted) | ch 2 (open) | ch 3 (open) | ch 4 (open) |
|---|---|---|---|---|
| `mean_uv` | −270 | 154120 | 150221 | 151524 |
| `rms_uv` | 14 | 77 | 69 | 77 |

The shorted input appears at index 0 and nowhere else, so the slots are aligned.
`idle_max` read 67108864, the slow-decay pattern described above.

**Sine, 2026-12-23** (gain 0 dB, SeeSil DDS generator on pin 7, ground on pin 1, about
1 Vpp at 1 kHz with ≈1.34 V offset; data dumped with GDB and plotted with
`tools/plot_capture.py`): ch 1 mean −9.4 mV, min −491 mV, max +472 mV, RMS 341 mV
(0.97 Vpp). Peak ÷ RMS ≈ 1.41, a clean sine's crest factor: no clipping or compression
at attack level. Channels 2–4 (open) unchanged.

The step 5 capture of the same generator shows tones it should not contain: 734 Hz at
−64 dB and 266 Hz at −73 dB, on the driven channel only. The 734 Hz tone is audible
straight from the generator, so it is the generator's, not the board's.

**What the input setup should give:**

| Setup at the pickup connector | Expect |
|---|---|
| Nothing connected | Hot pins float. The numbers mean little; a channel may sit near a rail |
| Hot pin tied to the reference (pin 2) | `mean_uv` small (the converter's own offset); `rms_uv` near the converter's input noise, ≈9 µV at 0 dB. This is the offset half of PG-A5 |
| Generator on a hot pin, DC offset ≈1.34 V | `rms_uv` ≈ the generator's RMS level; the sine shows in the plot. **Never use the generator's default 0 V offset**: the pin would swing below −0.3 V |

**Looking at the samples:** with the debugger halted, run this in CubeIDE's
Debugger Console (the GDB console), using the full path to this folder:

```
dump binary value <this folder>/captures/capture.bin g_capture
```

Then run `tools/plot_capture.py` in PyCharm. Its settings are the variables at the
bottom of the file. It prints the same statistics as `g_capture_test` and plots each
channel's waveform and spectrum.

## Step 5: both codecs

Codec B now drives its slots (4–7) on the shared data line alongside codec A. The
capture stores all eight slots: 2048 frames (64 ms), to stay within DTCM.
`g_capture_test` arrays now have eight entries, and `idle_max` is gone because every
slot has an owner.

**`g_capture_test`, index → input:**

| Index | 0 | 1 | 2 | 3 | 4 | 5 | 6 | 7 |
|---|---|---|---|---|---|---|---|---|
| Header, pin | Pickup 1, 7 | P1, 6 | P1, 5 | P1, 4 | Pickup 2, 7 | P2, 6 | P2, 5 | P2, 4 |
| Codec, channel | A, 1 | A, 2 | A, 3 | A, 4 | B, 1 | B, 2 | B, 3 | B, 4 |

**The checks:**

1. Steps 1–3 still pass (LED at 1 Hz). Codec B's `config` now writes 0xF0 to its output-enable register.
2. With the sine on Pickup 1 pin 7, index 0 looks as it did in step 4.
3. Move the generator to **Pickup 2 pin 7** (ground on Pickup 2 pin 1). The sine should appear at **index 4** and nowhere else, at the same level. That proves codec B's capture and its slot mapping.
4. The open inputs should look like step 4's open inputs (about 150 mV high, 70–80 µV RMS) on both codecs. Corruption from two devices contending on the line would show up as large, erratic `min_uv`/`max_uv` values.

**Rebuild before dumping.** A step-4 build (4 channels × 4096 frames) dumps a file of
the same size, and the plot script then reads it as 8 slots: codec A's next frame lands
in slots 4–7 and a 1 kHz tone shows as 2 kHz. That happened once, on 2026-12-23.

The dump command is unchanged; the file is now 65,536 bytes again (2048 × 8 × 4).
`tools/plot_capture.py` reads all eight slots.

The bus keeper setting (`ASI_CFG1` = 0x40) is kept for two codecs. The reason is in
`src/codec.cpp`.

## Build and debug

`make` (arm-none-eabi-gcc). In STM32CubeIDE: File → Import → Existing Projects into
Workspace → this folder, then run the `adc_capture Default` debug configuration.
CMSIS headers are vendored in `cmsis/`.
