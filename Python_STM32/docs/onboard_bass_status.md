# Onboard Bass — Where Things Stand

Start here for firmware and app work on the onboard DSP board. This page holds the
current state, facts that belong to the whole system, and the firmware to-do list. Edit
it in place; don't append dated sections. Hardware to-dos stay in
`Onboard DSP Board HW/documentation/dsp-board-audit-risk-list.md`.

**As of 2026-12-31:** the spin 1 board is in a bass with both pickups and everything built
so far works. The firmware has been copied out of bring-up unchanged, to `firmware/onboard` and
`firmware/bass`, and still has to be confirmed on the board. After that its processing
becomes a compiled graph.

## What exists

| Piece | Where |
|---|---|
| Firmware: capture, playback, blend, tone filter, pots, battery sense, Bluetooth reports | `Python_STM32/firmware/bass` (application), `Python_STM32/firmware/onboard` (board and services) |
| Known-good version of the same firmware | `Onboard DSP Board HW/bringup/pickup_test` |
| iPhone and iPad app: string meters, output, pots, cutoff, battery | `Python_STM32/apps/BassMonitor` |
| How the firmware divides its time, and services | `firmware_execution_architecture.md` |
| How apps and firmware talk; the UUID rule | `control_protocol.md` |
| DSP graphs and the compiler | `audio_graph_architecture.md` |
| Per-string program plan, written before the board existed | `per_string_roadmap.md` |

The firmware does not use the graph compiler yet. `firmware/platform` is for the Daisy Seed
and stays separate: the two boards share no platform files (decided 2026-12-31).

## Signal levels

| Stage | Gain | Full scale |
|---|---|---|
| Pickup preamp | ×7.45 delivered (`preamp-board.md`), about 0.16 V peak per string nominal | |
| Converter, 9 dB channel gain | | 1.0 V peak at its input |
| Blend | ×1 for each pickup in the middle, ×2 for one alone | |
| Tone filter | ×1, up to ×2 (+6 dB) near the cutoff | |
| DAC | | 2.97 V peak (2.1 V RMS) |
| Output pad, volume full up | ×0.27 (−11.3 dB) | 0.81 V peak |

- From preamp output to jack is about ×0.8 (−2 dB) below the filter's peak, blend in the
  middle.
- **The output clips before the converter does.** Each converter channel has the whole
  1.0 V to itself; the output clips when all eight added together reach it. Four strings
  on both pickups at nominal level already come to about 1.25 V in the worst case, before
  the filter's 6 dB.
- **Take headroom out of the mix, not the converter gain.** The mix is floating point, so
  the output gains just as much. Lowering converter gain instead raises the noise floor,
  and buys only about 3 dB at the converter: with one side of the input driven, the limit
  is about 1.4 V peak however low the gain (`adc-firmware-init.md` §3.3).

## To do

| Item | Notes |
|---|---|
| **Output clips when digging in** | Clip light seen 2026-12-30. Expected from the table above; not yet confirmed that no string meter goes above about −1 dB at the time, which would mean the converter. `g_status.out_peak` says by how much. Suggested: 6–9 dB out of the mix |
| **Confirm `firmware/bass` in the instrument** | Same behavior as `pickup_test`, with the app. Not yet run on the board |
| **Processing as a compiled graph** | In `projects/bass`: build natively, compare with `pickup_mix`, then use it in `firmware/bass`. The mailbox stays; meters move to the graph runner |
| **Core at 400 MHz, caches on** | Everything so far runs at 64 MHz. The two DMA buffers need a non-cacheable region |
| **CPU budget for four voices** | No cycle counts at `-O3` are recorded. The only figures are `-Og`, one voice, 48 kHz, Daisy (`profiling.md`) |
| **Voice as a reusable subgraph** | The graph format allows it; the compiler does not implement it yet |
| Set a gain per string from the app | The firmware already has the gains (`g_gain`). Needs a new message, so a new UUID in both halves |
| Pot and app controlling the same parameter | Which wins, and whether a pot must first pass through the current value |
| High-pass at 0.5 Hz | The firmware uses the converter's built-in 8 Hz |
| Low-battery reading | Wrong below about 3.4 V until the internal reference is read too (AUD-27) |
| Same protocol over RTT | The old RTT parser waits for bytes; it needs the new decoder |
| Bursty algorithms | Direction agreed, deferred until something needs it (`firmware_execution_architecture.md`) |

## Good to know

- **Halting in the debugger is loud.** Playback DMA keeps repeating the last 2 ms. Turn the
  volume down first, or use Live Expressions without halting.
- **No radio noise heard** in the bass with the app connected and reports streaming
  (2026-12-30, by ear; not measured).
- **One Bluetooth connection at a time.** A connected phone or nRF Connect hides the board
  from the app.
- **A plucked string's transient shows briefly on its neighbours' meters.** The meters
  fall fast on purpose so that it doesn't look like steady crosstalk. Actual crosstalk
  has not been measured.
- **The control pots fitted are 100 kΩ, not the 10 kΩ in the design documents.** They
  work without changes. The volume pot is in the audio path and stays 10 kΩ.
- **The bench sine generator is not clean:** at 1 kHz it has a tone at 734 Hz, −64 dB
  (`adc_capture/README.md`). For a clean tone at the output, run `dac_sine`.
