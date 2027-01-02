# pickup_test

**Development has moved to `Python_STM32/firmware/bass`** (2026-12-31). This copy stays
unchanged as the known-good version.

Plays the pickups through the DAC so they can be heard in the instrument, with no
computer attached. It is also the first program built on
`Python_STM32/docs/firmware_execution_architecture.md`, and the first to use continuous
capture and playback by DMA and to read the control pots.

**Status:** passed in a bass 2026-12-30: capture, playback, pots, battery sense, blend,
tone, and the Bluetooth app link (tried with nRF Connect).

## Controls

**Control pot 1: blend.** Fully anticlockwise is the bridge pickup alone, fully
clockwise the neck pickup alone. (The neck pickup is on the "Pickup 1" header, slots
0–3; the bridge is on "Pickup 2", slots 4–7.) In the middle both are at 1.0, the plain sum. What the two pickups have
in common keeps its level across the whole range.

**Control pot 2: tone.** Moves the cutoff of a two-pole low-pass, the shape of a pickup's
own resonance, from 1.5 kHz fully anticlockwise to 6 kHz fully clockwise. Equal turns are
equal musical intervals, so the middle is 3 kHz. The resonant peak is 6 dB at every
setting.

"Cutoff" is the filter's resonant frequency. The top of the peak sits slightly below it:

| Cutoff | Peak | At twice the cutoff |
|---|---|---|
| 1500 Hz | 1400 Hz | −10.5 dB |
| 3000 Hz | 2800 Hz | −12.1 dB |
| 6000 Hz | 5660 Hz | −21.7 dB (the 32 kHz sample rate steepens it) |

The volume pot is analog and works as usual.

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
4. With a generator on one hot pin (DC offset ≈1.34 V, never 0 V) and the blend in the
   middle, the tone should be heard, and only that input's `in_peak` should rise. Repeat for each pin.

⚠ **Turn the volume down before pausing the program in the debugger.** Playback DMA keeps
running while the core is stopped, so the last 2 ms of sound repeat as a loud buzz. Live
Expressions update while it runs, so pausing is not needed to read anything here.

The program stays in flash, so after that it runs from the battery with the debugger
unplugged.

To hear one input alone, turn the blend to its pickup and set the other entries of
`g_gain` to 0 in Live Expressions.

## `g_status`

| Field | Meaning |
|---|---|
| `at` | Start-up stage reached; `running` is normal |
| `pot_1`, `pot_2` | Pot positions, 0 anticlockwise to 1 clockwise, smoothed |
| `blend` | 0 bridge alone, 1 neck alone |
| `cutoff_hz` | Low-pass cutoff |
| `in_peak[8]` | Highest level in the last 1/15 s, by slot; 1.0 is the converter's full scale. Measured before the blend and `g_gain` |
| `out_peak` | Same for the output, before limiting |
| `clipped` | Samples clipped since start |
| `battery_sense` | Sense voltage as a fraction of the analog rail (see AUD-27 before trusting it at low battery) |

## App link

Over Bluetooth, about 15 times a second while an app asks for it: pot positions, cutoff,
the level of all eight strings, output level, clipping and battery. The messages are in
`Python_STM32/docs/control_protocol.md`.

The app is `Python_STM32/apps/BassMonitor` (iPhone and iPad).

**Trying it with nRF Connect instead:**

1. Connect to `E104-BT5032A`, open service `FFF0` and subscribe to `FFF1`.
2. Write these bytes to `FFF2` (as a byte array, not text): `000401D1F100`.
   `FFF1` should answer once with the interface's identity,
   `0014814C79F503420A479D84FA46E208599572D46B00`.
3. Write `0006025802A80500`. Reports should stream for 10 minutes. The values keep changing;
   nRF Connect cannot decode them.
4. **Listen for the radio** while they stream, then write `0002020103FCA200` to stop and
   compare.

| Live Expression | Expect |
|---|---|
| `g_link` | `requests` goes up with each write; `reporting` 1 and `reports_sent` climbing by 15 a second while streaming; `reports_dropped` 0. `rejected` goes up by one or so when a phone connects, because the module's own status text is not a message |
| `g_uart3` | `line_errors` and `rx_lost` 0. `cycles_max` is the longest UART interrupt, estimated at under 400 cycles in the architecture document |
| `g_audio` | Error counts still 0 |

## Differences from the instrument

- Core at 64 MHz, caches off. Turning the data cache on needs a non-cacheable region for
  the two DMA buffers.
- Converter gain 9 dB, and the converter's built-in 8 Hz high-pass instead of 0.5 Hz.

## Code

| File | Level | Role |
|---|---|---|
| `audio_io` | Audio | Capture and playback DMA, the audio interrupt |
| `pickup_mix` | Audio | The processing; no hardware access |
| `resonant_lowpass.h` | Audio | The tone filter |
| `controls.h` | Background | What the pots do: ranges, tapers, blend law |
| `mailbox.h` | Between | One-item handoff at block boundaries |
| `analog_in` | Background | Pots and battery sense |
| `main` | Background | Start-up, controls, meters, LED |
| `uart3`, `ring.h` | Byte mover | The Bluetooth module's UART |
| `link` | Background | Answers the app, sends reports |
| `framing.h`, `interface.h` | Background | The message format, and the messages |
| `interrupts.h` | — | Every interrupt priority |

`i2c1`, `codec`, `audio_clock` and `sai4b` come from `adc_capture`; `i2s1` from `dac_sine`.

## Build and debug

`make` (arm-none-eabi-gcc). In STM32CubeIDE: File → Import → Existing Projects into
Workspace → this folder, then run the `pickup_test Default` debug configuration.
