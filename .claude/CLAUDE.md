# AudioDev - Claude Context

Cross-project configuration for audio development work.

## C++ Coding Style

- **1TBS braces** — opening brace on the same line for functions, structs, classes, control blocks. No K&R function-definition exception.
- **2-space indent** — no tabs, no 4-space indent.
- **snake_case** — variables, functions, file names. Well-known domain acronyms (`dma`, `sai`, `pll`, `i2s`) stay lowercase as-is.
- **Conserve vertical space** — blank lines between logical steps, not between every line. Tightly related statements stay contiguous.
- **Block-comment spacing** — code should read like paragraphs: a paragraph-style (multi-line) comment heading a function *or* a block of constants gets a blank line under it; single-line labels and in-body comments hug the code.
- **Align trailing `//` comments** vertically when a group of them appears together.

These apply to Faust `.dsp` source as well as C++ — read "function" as a top-level
definition (`name = …;`), and a labeled parameter group as a block of constants;
only the 1TBS brace rule is C++-specific.

Full reference: `Daisy_Claude/docs/coding_standards.md`.

## Python Environment

Python scripts are always run from **PyCharm**, which is configured to use the `scipy` conda environment directly. Do not add conda activation steps to scripts and do not generate CLI arguments — PyCharm runs scripts as-is, and configurable parameters live as named variables at the bottom of the script.

When Claude needs to run a **build** (make) command that requires the conda environment (e.g. pybind11 headers), activate it first:
```bash
source ~/miniforge3/etc/profile.d/conda.sh && conda activate scipy
make -f eq.make
```
The `scipy` environment has numpy, matplotlib, dawdreamer, pybind11, and other audio-dev dependencies.

## Naming Conventions

- **Never name example/demo scripts with a `test_` prefix.** PyCharm collects `test_*.py` files for pytest, which prevents interactive plotting. Use `_demo.py` suffix instead (e.g. `attack_detector_demo.py`, `pitch_shift_demo.py`).
- Actual unit tests use the `test_` prefix and live in a `tests/` folder, separate from demos.

## Project Structure

Live work sits at the top level; older material is swept into two archive folders
(`git mv`'d, full history preserved) to keep the root uncluttered:

- **Python_STM32/** - ACTIVE hub: shared C++/Faust DSP blocks, built native (pybind11) and for the STM32H750; per-algorithm work lives in `projects/<algo>/`. See `Python_STM32/.claude/CLAUDE.md`.
- **Daisy_Claude/** - active EQ-on-STM32 + `DaisyControl` macOS SwiftUI app (app ↔ DSP-on-hardware over RTT).
- **Signal Generator App/** - active macOS sine/sweep generator.
- **Onboard DSP Board HW/** - active custom-PCB hardware design (worked on in the
  Claude app, cowork mode): discrete STM32H725RGV6 + dual TLV320ADC5140 (8-ch TDM),
  DSP onboard the bass/guitar, running the AudioDev ecosystem. KiCad project +
  netlist/pin/power docs; `multichannel-audio-board-plan.md` is the master plan with
  **"Review gate (Claude)"** checkpoints. Read the plan before schematic/layout work.
  For an audit, start from `documentation/dsp-board-audit-risk-list.md` (method,
  decided-not-risks, open items) and run **Check project** first. The spin 1 board works
  in a bass; for its firmware and app, start from
  `Python_STM32/docs/onboard_bass_status.md`.
- **kicad-tools/** - KiCad → JLCPCB workflow tools for any KiCad project: **Check
  project** (read-only: schematic vs board, JLCPCB BOM/CPL) and **Sync schematic**
  (copies the JLCPCB tool's BOM/position exclusions into the schematic before
  Update PCB from Schematic). Toolbar buttons in the PCB editor, symlinked from
  `~/Documents/KiCad/10.0/scripting/plugins`. See its `README.md`.
- **Embedded DSP Subsystem Concept/** - platform-neutral concept/design docs for the
  DSP ecosystem (ancestor of Python_STM32, curated to reflect what was actually
  built). Read its `README.md` for the concept-vs-current reconciliation; holds the
  still-live target-neutral thinking (dev lifecycles, signal-spec propagation,
  buffer-reuse algorithms, visual-designer concept, Python coding standards).
- **test_audio/**, **test_audio_out/** - shared input fixtures and output WAVs.
- **attic/** - kept-for-reference, may return: `DaisyExamples`, `SciPy`,
  `SimpleEQ` (native macOS EQ app + in-process AudioUnit DSP), `dsp_library`
  (shared Faust/C++ modules).
- **deprecated/** - safety store only, not expected to return: `audio-graph-python`,
  `Max Experiments`, `max_externals`, `Old GenericDsp Approach`, `PitchShifter`.

## Implementation Architecture

DSP logic is implemented in **C++ or Faust**. Faust is the implementation language of choice for feedback-dense blocks (resonators, IIRs, delay-modulation effects, coupled envelope followers, multi-channel state machines); plain C++ for fixed-coefficient filters, gain/mix/sum, and straightforward chunk-wise math. The inter-block contract is chunk-based — blocks process buffers of samples, not individual samples; per-sample / feedback techniques live inside blocks. Faust's runtime never ships to the STM32 — only the generated `.cpp` is embedded as first-class firmware code, called in the chunk-by-chunk processing sequence. Python DSP prototyping is acceptable only as a very temporary step before C++/Faust translation. See `Python_STM32/docs/audio_graph_architecture.md` for the full architecture and block source file conventions.

**One C++ source, two build targets.** The same C++ files compile for the embedded target (arm-none-eabi) and natively on macOS via pybind11. There is no separate desktop simulation — the code under test *is* the firmware code. Platform differences are confined to a thin platform header; DSP logic is identical across targets.

**Static graph topology, generated at design time.** Pipelines are expressed as direct C++ function calls, not a runtime graph framework. Claude writes the blocks and the `.graph` file; `Python_STM32/python/graph_compiler.py` generates the connection code. Never hand-write or directly generate the wiring. This makes static graphs practical without the boilerplate cost that would otherwise force a dynamic system.

**Reuse what was expensive to prove; write the rest fresh.** Optimized and measured blocks, and blocks a second project uses, go in the block library (`dsp_cpp/`, `dsp_faust/`). See "Block library" in `Python_STM32/docs/audio_graph_architecture.md`.

**Portable scalar C++, clear version first.** No CPU-specific intrinsics in blocks. Restructure a loop for speed only when an on-target measurement at `-O3` shows it matters. See "Optimization policy" in `Python_STM32/docs/profiling.md`.

**Python is the test harness only.** Python drives pybind11-wrapped C++ blocks, generates input signals, collects outputs, and plots results. Do not implement DSP logic in Python.

**No dynamic memory allocation in the audio render callback.** Allocation during module construction is fine. For embedded targets, pure static allocation (fixed-size class member arrays) is required.

**Signal node probing.** Every block must expose internal state signals as additional outputs (envelopes, flags, computed values). Python taps any node in the pipeline for diagnosis without restructuring the graph. This pattern applies to all new blocks.

## Per-project state

This file is cross-project configuration only. Each project's current state,
structure, and next steps live in its own `CLAUDE.md`. The active project is
**Python_STM32** — see `Python_STM32/.claude/CLAUDE.md` for the pitch-shifter
pipeline state, build workflow, and conventions.
