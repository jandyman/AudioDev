# onboard

Everything an application needs from the onboard DSP board (STM32H725RGV6, two
TLV320ADC5140, PCM5102A): start-up, drivers and services. Applications sit beside this
folder; `../bass` is the first. Not a program by itself.

Separate from `../platform`, which is for the Daisy Seed. The two share no files, on
purpose; anything learned on one is carried to the other by hand.

| File | Level | Role |
|---|---|---|
| `board` | Background | Start-up, status LED, DAC mute, `g_stage` |
| `audio_io` | Audio | Capture and playback DMA, the audio interrupt |
| `sai4b`, `i2s1`, `audio_clock` | — | Capture port, playback port, PLL |
| `codec`, `i2c1` | Background | Converter configuration |
| `analog_in` | Background | Pots and battery sense |
| `timebase` | Byte mover | 1 ms tick, delays, interval timers, cycle counter |
| `uart3`, `ring.h` | Byte mover | The Bluetooth module's UART |
| `link`, `framing.h` | Background | Answers the app, sends reports; the message format |
| `mailbox.h` | Between | One-item handoff at block boundaries |
| `interrupts.h` | — | Every interrupt priority |
| `startup.c`, `libc_min.c`, `linker/`, `cmsis/` | — | Reset, memory layout, vendor headers |

**An application supplies** `interface.h`, its messages and UUID, which `link` includes,
and calls `board_start()`, `uart3_start()` and `audio_start()`. See `../bass/src/main.cpp`.

## Differences from the final instrument

- Core at 64 MHz, caches off. Turning the data cache on needs a non-cacheable region for
  the two DMA buffers.
- Converter gain 9 dB, and the converter's built-in 8 Hz high-pass instead of 0.5 Hz.
