# Python_STM32 — Claude Context

> **Session start:** Connect the local **AudioDev** folder (`~/Dropbox/Developer/AudioDev`,
> or this `Python_STM32` subfolder) before doing any work. The local working copy is the
> authoritative source; the repo does have remotes (GitHub `jandyman/AudioDev` and a
> Bitbucket mirror), but they may lag local, so don't treat them as the current truth.
> If the folder isn't connected, request it first and don't answer from memory or stale caches.

Active hub for STM32 audio-DSP development. Shared C++/Faust DSP blocks build two
ways from one source: natively via pybind11 (fast iteration) and arm-none-eabi
for the STM32H750. Cross-project C++/Python conventions live in the AudioDev-root
`.claude/CLAUDE.md`; this file holds what's specific to Python_STM32.

## Folder structure

- `projects/<algo>/` — one self-contained folder per algorithm: its Faust `.dsp`,
  hand-written C++ block `.cpp/.h`, the `.graph`, the pybind wrapper (generated
  from a template), demo/lab Python, and a thin `<graph>.make`. Active:
  `pitch_shifter/`, `yin/`.
- `projects/sandbox/` — scratch space for Python experimentation (tracked in git;
  only build artifacts ignored). Keeps the same 2-levels-deep paths so shared
  tooling imports work verbatim. Copy `_template.py` to start. See
  `docs/python_experimentation.md`.
- `python/` — shared host tooling: `graph_compiler.py`, `graph_build.mk`,
  `faust.make`, `bindings/`, `lib/`, and the RTT hardware-test scripts.
- `dsp_faust/`, `dsp_cpp/` — the block library (promote on real reuse, or once
  optimized and measured; rules in `docs/audio_graph_architecture.md`).
- `firmware/` — STM32 firmware, two boards that share no platform files.
  **Active: the onboard DSP board** — `onboard/` (start-up, drivers, services) and
  `bass/` (the application); see their READMEs.
  **Daisy Seed, frozen:** `platform/` is its board-driver +
  audio-graph-runner library layer (flat, no src/include split; host telemetry
  tools in `platform/tools/`); `pitch_shifter/` and `eq/` are peer app projects,
  each with its own hand-written Makefile pulling the platform from `../platform`.
- `docs/audio_graph_architecture.md` — the framework reference (graph format, build, conventions).
- `docs/onboard_bass_status.md` — **start here for the onboard board**: what works, signal
  levels, firmware to-do list.
- `docs/firmware_execution_architecture.md` — interrupt levels, the background loop, and how they exchange data. Read before writing any firmware.
- `docs/control_protocol.md` — how apps talk to the firmware: framing, messages, UUID rule.
- **Hardware lives at the repo root**, not here: `../Onboard DSP Board HW/` — the
  custom PCB (discrete STM32H725RGV6 + dual TLV320ADC5140, 8-ch TDM) that this
  firmware targets. Read its `multichannel-audio-board-plan.md` (the master plan,
  with **"Review gate (Claude)"** checkpoints) before any board bring-up / schematic
  / layout work, and when wiring the firmware to the real SAI4_B TDM capture / I2S1
  DAC out.
- `docs/coding_standards.md` — C++ **and Faust** style (1TBS, 2-space, snake_case,
  vertical rhythm). The vertical-rhythm rules apply to `.dsp` too — multi-line
  paragraph comments heading a definition/constant block get a blank line beneath.

## Build (native, from a project folder)

Under the scipy conda env:
```bash
source ~/miniforge3/etc/profile.d/conda.sh && conda activate scipy
cd projects/pitch_shifter && make -f pitch_shifter.make
```
Self-contained and dependency-correct (generates the Faust cpp + pipeline header,
`-MMD` header tracking, per-TU compile + link — edit any source and the right
things rebuild). The thin `<graph>.make` just declares `MODULE`/`FAUST_BLOCKS`/
`DSP_CPP` and includes `../../python/graph_build.mk`. `faust.make` (run from
`python/`) is a separate tool for standalone single-block pybind modules used by
lab/diagnostic scripts. Full mechanics: `docs/audio_graph_architecture.md`.

## Current state — pitch shifter (native, working; YIN-driven loop)

Output-side pitch shifter; `pitch_ratio` 0.5 = octave-down (runtime param via
`set_param('lc.pitch_ratio', …)` — no recompile). **Validated flawless across all
the troublesome bass files** (descending-into-low-E, 2H-dominant notes). Pipeline
(`projects/pitch_shifter/pitch_shifter.graph`):

```
audio → lpf (input_lpf, Faust)
      → atk (attack_detector, Faust)   → loop_controller (trigger + active_gain)
      → yd  (yin_detector, C++)        → loop_controller (P + aperiodicity)
      → dtd (triple_tap_delay, Faust)
loop_controller → 3 tap delays + 3 gains → dtd → mixer3 (C++ summer) → audio_out_r
audio_out_l = dry input
```

The old peak-clock apparatus (pitch_detector LPF bank, zero_crossing_detector,
target-latency candidate search) was **deleted** — replaced by YIN's precise
period. With an accurate P, a read jump of exactly k·P is phase-matched by
periodicity, so the loop POINT no longer matters, only that the jump length ≈ P.

- **attack_detector** (Faust): boosted-threshold edge detector. `fast` vs `ref`
  envelopes, fire on a rising edge across a LIVE threshold; parallel dive path →
  `active_gain` for note muting. Tuned in `attack_detector_lab.py`, ported to Faust.
- **yin_detector** (C++): decimated brute-force YIN — ÷16 anti-alias FIR decimator
  → power-of-two decimated ring → difference fn / cumulative-mean-normalized diff
  / first-below-threshold pick / parabolic interp. Emits `P` (full-rate samples) +
  `aperiodicity` (low = confident). Robust to weak-fundamental/2H-dominant notes.
  Built standalone first in `projects/yin/`; pitch_shifter pulls it in cross-
  project via the graph_build.mk `BLOCK_DIRS` hook (no file move). ~1–2% of a
  500 MHz M7/voice; chunk-size agnostic.
- **loop_controller** (C++): owns all delay ramps + tap gains across three taps
  (active / loop-incoming / attack roles, dynamic across {0,1,2}); 1 ms attack
  fade-in / 10 ms fade-out; gates non-attack taps by `active_gain` (by ROLE).
  Loop policy: latency past the 50 ms operating point + confident P + lockout
  expired → jump read by DT−P (**k=1**). Lockout is ABSOLUTE (crossfade + settle,
  7 ms), NOT a multiple of P. Latch P while aperiodicity≤0.4, hold through dips,
  invalidate on attack (new note waits ~50 ms for YIN; attack tap covers onset).
  Tuning knobs = single constants in `loop_controller.h`.
- **mixer3** (C++): stateless weighted summer — all muting is upstream in loop_controller.

Demos: `pitch_shifter_demo.py` (full pipeline + probe plots, saves WAV),
`yin_validate.py` (score yd.P vs full-rate YIN truth per note),
`projects/yin/yin_demo.py` (standalone YIN probe plots),
`attack_detector_lab.py` (pure-Python detector experimentation).

## Conventions (Python_STM32-specific)

- A graph project is self-contained in `projects/<algo>/`; a block's default home
  is that folder — promote to `dsp_faust/`/`dsp_cpp/` on genuine reuse, or once it
  has been optimized and measured.
- Every block exposes internal state as extra probe outputs so Python can tap any
  node (root CLAUDE.md "Signal node probing").
- `audio-graph-python/` (a sibling of Python_STM32) is DEPRECATED reference code —
  do not place new work there.

## Output splice — known issues (2026-06-30)

`output_splicer` adds an attack/note-end dry-wet crossfade on the output
(`audio_out_r`); the low-note gain modulation is fixed (latched note-end +
period-mean gate, commit 372ff79). Sustains are clean, attacks crisp.

- **Attack clicks — FIXED** (commit b7c1d22, user confirms all gone). Cause: the
  gate-exempt attack tap, on promotion to the active role, stepped its gain from
  1.0 to the (lagging, too-low) gate in one sample. Fix: per-tap *smoothed* gate
  (`GATE_SMOOTH_MS`) so promotion glides, plus flushing the active_gain running
  mean on attack so the gate tracks the fresh note.
- **`active_gain` dips during sustained low notes — SOLVED IN LAB, port
  pending** (commit 0ca1005, 2026-07-03). The rev-3 dive redesign
  (period-commensurate energy window + log-slope damp evidence + soft
  memberships) holds the gate at ~1.0 through sustained notes in
  `attack_detector_lab.py`; the Faust block still carries the old path until
  ported. Design + port plan (incl. the evidence-vs-policy split — pin and
  gate smoothing move to `loop_controller`; new `yd.P → atk` edge):
  `projects/pitch_shifter/attack_detector_design_notes.md`. NOTE: `active_gain`
  / `dive_strength` feeds BOTH the wet gate AND the splice note-end latch
  (threshold 0.5), so the port must preserve note-end latching semantics.

## Next steps

- **Onboard bass:** see `docs/onboard_bass_status.md`. The board now runs in a bass; its
  to-do list comes before the items below.
- **STM32 firmware port of the YIN-driven pitch shifter** (currently native-only). `CHUNK_SIZE` becomes the real SAI/DMA audio block size
  (a compile-time choice); `lc.pitch_ratio` stays a runtime control. The DSP is
  identical across targets; expect work in the thin platform layer + wiring the
  generated graph into the platform render callback.
- Doc debt: `loop_controller.md` (and `pitch_shifter.md`) still describe the old
  ZC/peak-clock apparatus — rewrite to the k·P policy.
- Optional startup guard for the file-start fire cluster (note 0 at t=0).
- Decimator stopband verification (swept-tone script) + per-block `.md` docs
  assembled by `graph_compiler`.
