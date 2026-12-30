# pickup_test

Plays the pickups through the DAC so they can be heard in the instrument, with no
computer attached. It is also the first program built on
`Python_STM32/docs/firmware_execution_architecture.md`, and the first to use continuous
capture and playback by DMA and to read the control pots.

**Status: not yet run on hardware.** The mixing logic passes
`tools/host_check.cpp`. The compiled program has been run in an ARM emulator against
simulated converters, DMA and pots, which checks logic, addresses and settings but not
real timing.

It plays the sum of all eight pickup signals at unity. The control pots are read into
memory but control nothing. The volume pot is analog and works as usual.

**Status LED**

| LED | Meaning |
|---|---|
| 1 Hz | Running |
| Steady for 1 s | Something clipped: the output, or an input at the converter. `out_peak` and `in_peak` say which |
| 5 Hz | Start-up failed, or audio stopped. The DAC is muted; `g_status.at` says where |

## On the bench first

1. Run it from CubeIDE. The LED should settle at 1 Hz within about half a second.
2. Watch `g_audio` in Live Expressions. `blocks` climbs by 1000 a second (by the
   crystal) and `cycles_max` stays well under 64,000, one block at 64 MHz. **Every other
   count should stay 0.** `phase_errors` is the one to look at first: it says capture and
   playback started in the wrong relationship.
3. Turn each pot fully both ways and watch `g_status.pot_1` and `pot_2`. They should run
   from about 0 to about 1, **rising clockwise**. If one falls, the wiring differs from
   what AUD-8 describes.
4. With a generator on one hot pin (DC offset ≈1.34 V, never 0 V), the tone should be
   heard, and only that input's `in_peak` should rise. Repeat for each pin.

⚠ **Turn the volume down before pausing the program in the debugger.** Playback DMA keeps
running while the core is stopped, so the last 2 ms of sound repeat as a loud buzz. Live
Expressions update while it runs, so pausing is not needed to read anything here.

The program stays in flash, so after that it runs from the battery with the debugger
unplugged.

To hear one input alone, set the other entries of `g_gain` to 0 in Live Expressions.

## `g_status`

| Field | Meaning |
|---|---|
| `at` | Start-up stage reached; `running` is normal |
| `pot_1`, `pot_2` | Pot positions, 0 anticlockwise to 1 clockwise |
| `in_peak[8]` | Highest level in the last 1/15 s, by slot; 1.0 is the converter's full scale. Measured before `g_gain` |
| `out_peak` | Same for the output, before limiting |
| `clipped` | Samples clipped since start |
| `battery_sense` | Sense voltage as a fraction of the analog rail (see AUD-27 before trusting it at low battery) |

## Differences from the instrument

- Core at 64 MHz, caches off. Turning the data cache on needs a non-cacheable region for
  the two DMA buffers.
- Converter gain 9 dB, and the converter's built-in 8 Hz high-pass instead of 0.5 Hz.

## Code

| File | Level | Role |
|---|---|---|
| `audio_io` | Audio | Capture and playback DMA, the audio interrupt |
| `pickup_mix` | Audio | The processing; no hardware access |
| `mailbox.h` | Between | One-item handoff at block boundaries |
| `analog_in` | Background | Pots and battery sense |
| `main` | Background | Start-up, gains, meters, LED |
| `interrupts.h` | — | Every interrupt priority |

`i2c1`, `codec`, `audio_clock` and `sai4b` come from `adc_capture`; `i2s1` from `dac_sine`.

## Build and debug

`make` (arm-none-eabi-gcc). In STM32CubeIDE: File → Import → Existing Projects into
Workspace → this folder, then run the `pickup_test Default` debug configuration.
