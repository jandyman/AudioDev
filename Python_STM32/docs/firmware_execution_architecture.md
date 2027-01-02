# Firmware Execution Architecture

How a bare-metal Cortex-M audio firmware divides its time: what preempts what, what is
cooperative, and how the parts exchange data. It applies to any board in this repo;
board-specific facts are confined to the table at the end. What happens *inside* the
audio interrupt is `audio_graph_architecture.md`.

**Status:** agreed 2026-12-29. Carries forward the Daisy project's decision (no RTOS,
run to completion, cooperative loop) and adds what a board with a radio needs. First
used by the pickup test firmware for the onboard DSP board.

## Terms

This repo uses the standard embedded terms from here on:

- **Foreground**: interrupt level. Audio rendering is foreground.
- **Background**: the endless loop in `main()` that runs whenever no interrupt does.

Older docs and code comments here say "foreground loop" for the loop in `main()`. Read
that as *background*; correct it when a file is next edited. (Frozen Daisy specs stay as
they are.)

## Part 1: the execution model

No RTOS, no heap. Interrupts are the only preemption.

| Level | Priority | Runs | Rule                                                                                   |
|---|---|---|----------------------------------------------------------------------------------------|
| Byte movers | Highest | UART receive and transmit, 1 ms tick | Move bytes or count, then return. No parsing, no floating point, never touch DSP state |
| Audio | Middle | The whole DSP graph, once per block | Must finish within one block                                                           |
| *(reserved)* | Lowest interrupt | PendSV | Unused; see Open items                                                                 |
| Background | None | Protocol, pots, filter design, LED | Never blocks<br/>                                                                           |

**Why byte movers sit above audio.** A UART byte must be collected before the hardware
buffer overflows, but audio may run for most of a block. Letting a very short interrupt
in costs audio almost nothing and removes any dependence on audio load. The alternative,
circular DMA, needs non-cached buffers and a way to notice the end of a short message.

Cost at 115200 baud: a byte takes 86.8 µs, so at most 12 arrive in a 1 ms block. Allow a
deliberately pessimistic 400 cycles (1 µs at 400 MHz) per interrupt:

| Case | Interrupts per block | Share of a 400,000-cycle block |
|---|---|---|
| Receive only, one interrupt per byte | 12 | 1.2 % |
| Receive and transmit both saturated | 24 | 2.4 % |

These are estimates, not measurements. The cost scales with baud rate: at 921600 the
worst case would be about 18 %. Use the UART's FIFO to take several bytes per interrupt,
or DMA, before raising the baud rate substantially.

**Rules**

1. Every interrupt's priority is set explicitly, in one table in the board's code. An
   interrupt left at its reset priority is at 0, the highest.
2. A byte mover's time counts against the audio budget, so the audio cycle count is
   measured with the UART busy.
3. Audio checks on exit whether the next block is already waiting, and counts it as an
   overrun. An overrun is a fault to report, never something to tolerate silently.
4. Background work is a set of functions called in turn. Each does what it can now and
   returns. Anything that has to wait keeps its place in a state machine or a timer.
5. Background work has no deadline. If something has one, it does not belong there.

### Exchanging data

| Between | Mechanism |
|---|---|
| Byte mover ↔ background | Ring buffer, one writer and one reader |
| Background → audio (parameters) | Background fills a staging copy and sets a flag. Audio applies it at the start of the next block and clears the flag. Background does not touch the copy while the flag is set |
| Audio → background (meters, status) | Audio copies to a snapshot at the end of an interval counted in blocks, clears its own accumulators and sets a flag. If the last snapshot has not been read, it keeps accumulating, so no peak is lost |

- The audio side always does the copy, so changes take effect only at block boundaries
  and nothing needs interrupts disabled.
- Expensive preparation, such as filter design, is done in the background; audio only
  copies the result.
- Flags need compiler ordering (`std::atomic` with release/acquire), not just `volatile`.

This replaces two older patterns when that code is next ported: `AtomicParam` /
`FilterChannel` in `param_update.h`, which disable interrupts around the copy, and the
RTT meters that the host clears by writing to memory.

## Part 2: services

Pots, radio and meters are not part of the execution model. They are **services** built
on it. Each one states which level each of its pieces runs at, and follows the rules
above; adding a service must not change Part 1.

| Service | Byte mover | Audio | Background |
|---|---|---|---|
| Serial link (radio) | Bytes to and from ring buffers | — | Framing, parsing, replies |
| RTT link (debugger) | — | — | Same protocol over a different transport |
| Pots, battery sense | — | — | Start a conversion, collect it on a later pass, smooth |
| Parameters | — | Apply staged values | Look up ID, check range, prepare, stage |
| Meters | — | Accumulate, snapshot | Send |
| Status LED | — | — | Timer |

A service has up to three layers:

1. **Driver** (board): registers and pins. Returns neutral values: bytes, or a pot
   position from 0 to 1 that rises clockwise, whatever the wiring does.
2. **Service** (shared by the applications on a board): the protocol, smoothing, the
   parameter table.
3. **Mapping** (application): *pot 1 controls gain*. The only part that knows what the
   program is for.

A pot and a message from a phone end at the same place: set parameter *n* to *x*. The
DSP cannot tell which one it came from.

The messages and framing are in `control_protocol.md`: one protocol over both RTT and
radio, with raw memory access staying RTT-only. Next to add (decided 2026-12-29): setting a
gain per string. The existing RTT parser waits for the rest of a message, up to 2 s, which breaks rule 4. It
needs to become a state machine before it is shared.

### Where the code lives

| | |
|---|---|
| Drivers and services, onboard board | `firmware/onboard` |
| Applications on it | `firmware/bass` |
| Daisy Seed platform, and its applications | `firmware/platform`; `firmware/pitch_shifter`, `firmware/eq` |
| Not tied to a board | Blocks, graphs, the graph compiler, the protocol definition |

The two boards share no platform files (decided 2026-12-31). What is learned on one is
carried to the other by hand.

## Open items

| Item | Notes |
|---|---|
| **Bursty algorithms** | See below |
| Pot and app controlling the same parameter | Which one wins, and whether a pot must first pass through the current value |

### Bursty algorithms

Some algorithms do a lot of work occasionally: the YIN pitch search is the current
example. The execution model only requires that the worst block fits. How a bursty
algorithm achieves that is **unsolved in general**, and the answer should fit the graph
compiler rather than be a separate tasking system bolted on.

- **Staggering** instances over different blocks works when the same algorithm runs once
  per string. It does nothing for a single large burst.
- **Slicing** the work by sample count works for any algorithm that can be cut up by
  hand. It keeps native and STM32 results identical (`profiling.md`).
- **A preemptive run-to-completion kernel** (Samek's QK style) handles any algorithm.
  On its own, the block in which a result appears depends on load, so native and STM32
  results would no longer match.

**Preferred direction (2026-12-29), deferred until something needs it:** a block declares in its `@block` marker that its result is
**deferred by a fixed number of blocks**. The compiler generates the handoff. On the
STM32 the work runs at the reserved PendSV level, preempting the background, Samek
style; natively it runs at once and the result
is held back by the same number of blocks. Results then match by construction, and a
result that is not ready on time is an overrun, as in rule 3.

Requirement for any solution: when a result appears must depend on sample count, never
on processor load.

## Board table

| | Onboard DSP board | Daisy Seed (existing firmware) |
|---|---|---|
| Core clock | 400 MHz (design ceiling) | 480 MHz |
| Sample rate, block | 32 kHz, 32 frames (1 ms) | 48 kHz, 48 frames (1 ms) |
| Audio paced by | Capture: SAI4_B through BDMA, buffers in SRAM4 | Capture: SAI1 through DMA1 |
| Playback | I2S1 through DMA; same PLL as capture, so the two never drift | SAI1 through DMA1 |
| Radio | USART3, 115200 baud | — |
| Pots, battery sense | ADC1, three channels | — |
| Status | First used by `pickup_test`, running in a bass 2026-12-30; now `firmware/bass` (64 MHz core for now) | Predates this document; priorities and parameter handoff differ |
