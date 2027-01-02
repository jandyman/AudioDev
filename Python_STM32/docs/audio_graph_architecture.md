# Audio Graph Architecture

This document describes the design-time audio graph architecture used in this
project. The scope is broader than the folder name suggests: these ideas apply
to any C++ DSP system that needs to run identically on embedded targets and on
a host machine for offline testing.

## Purpose

The goal is to make developing and verifying a DSP algorithm fast. Three ideas work
together:

- **Develop on the Mac.** The algorithm runs natively, driven from Python, where a
  change can be heard and plotted in seconds.
- **Run the same source on the board.** Native and embedded builds compile the same block
  source and the same generated graph, so an algorithm that works natively is very
  likely to work on the board the first time.
- **Have several ways to find the problem when it doesn't.** Any signal can be inspected
  by name, a block can be built and tested on its own, and the same input can be run
  through both builds and compared.

A native run says nothing about cycle cost, memory placement, interrupts or converters.
Those are checked on the board: see `profiling.md` and `firmware_execution_architecture.md`.

## Central Concepts

DSP processing on the STM32 or other embedded targets is far more efficient if
done on blocks of samples as opposed to per-sample processing. This architecture
describes a system of Blocks and Graphs that operate on chunk-based data, passing
data via fixed-size buffers. The buffer size aligns with the DMA half-buffer size
of the codec, trading off efficiency vs. latency. Per-sample techniques and
feedback (IIR filters, etc.) happen within blocks, not across them.

The chunk size is a build-time parameter — set it to the DMA half-buffer size for
embedded realtime, or to a large value for offline file-based processing in
Python. The same C++ source runs at any chunk size; only the buffer dimensions
change.

## Goals

- One C++ source tree compiles to multiple targets (STM32 firmware, host-native
  via pybind11) with no platform-specific logic inside DSP blocks.
- Graph topology is fixed at design time. The "graph" is just a sequence of
  chunk-processing function calls on static state — no node registry, no
  virtual dispatch, no runtime graph traversal.
- Any signal in the graph can be inspected from Python (host) or via RTT
  (target) by name, without restructuring the graph.
- The DSP source for an algorithm is byte-identical across all run modes.
- Blocks that were expensive to prove are kept in a library and reused. Code that is
  cheap to verify is written fresh.

## Portability and numerical equivalence

Blocks are written in portable scalar C++ for GCC or Clang. Speed comes from the compiler
and from how loops are written, not from CPU-specific intrinsics. (`__builtin_sinf` and
similar are compiler builtins, available on any CPU.)

An ARM Mac is a convenient host, not a requirement. Having ARM on both sides does not make
intrinsics shareable: the Mac has NEON, which the Cortex-M7 lacks, and the M7 has packed
integer instructions that 64-bit ARM lacks. The M7 has no floating-point SIMD at all, so
for float audio its limit is a scalar FPU with fused multiply-add, which plain C++ can use
well.

If a block ever needs a CPU-specific instruction, it goes behind a shared inline function
with a portable fallback. The block source stays identical.

**Results agree closely but are not guaranteed bit-identical.** GCC and Clang fuse
multiply-adds differently by default, and the two builds use different math libraries.
Compare accordingly:

| Kind of block | How to compare native with STM32 |
|---|---|
| Filters, gains, mixers, delays | Sample by sample, within a tolerance |
| Blocks that make decisions (detectors, threshold picks, controllers) | By events and their timing. A last-bit difference can flip a comparison, after which the outputs differ although neither is wrong |

## Processing model

The system processes audio as a network of **Blocks** and **Graphs** connected
by their input and output ports.

- A **Block** is a unit of DSP computation. It has zero or more input ports
  and one or more output ports. Each port carries a single signal.
- A **Graph** is a collection of Blocks (or other Graphs) wired together. A
  Graph is itself a Block at the level above — same external interface, same
  instantiation rules. Hierarchy is free.
- **Buffers** are not user-declared. The graph compiler generates one per
  signal in the graph (internal and external) and shares it across all readers.
- **Parameters** come in two flavors: design-time (baked into the generated
  code) and runtime (settable via control after the graph is running).

All buffers are at the build's configured chunk size, and the whole system runs
at a single sample rate.

## Run modes

Three run modes share the same DSP code:

1. **STM32 realtime** — codec ISR drives chunk-by-chunk processing.
2. **STM32 offline** — the host sends audio over RTT one block at a time, the firmware
   runs the graph and returns the output. Slower than realtime, but it is the firmware's
   own compiled code. Used to compare against the native build
   (`firmware/pitch_shifter/tools/rtt_verify.py`).
3. **Native offline (pybind11)** — Python feeds NumPy arrays through, reads
   any buffer by name from the graph. The fast path for algorithm iteration.

**Native realtime is not a target.** The only deployment target is embedded;
the only purpose of host-native execution is fast iteration during development.

## Naming convention

**Everything is snake_case.** Block type names, filenames (`.cpp`, `.dsp`, `.h`),
C++ class names, and Python class names are all identical snake_case strings.
No conversion is needed anywhere — the type name in the graph file is the
filename without extension and is also the C++ class name.

Examples: `pitch_detector`, `loop_controller`, `triple_tap_delay`, `mixer3`.

The generated pipeline class takes the graph's name directly (e.g. a graph
named `pitch_shifter` produces `class pitch_shifter`).

## Blocks

A block is a plain C++ class.

- No virtual functions, no inheritance from a framework base class.
- Chunk-based interface: `process(const float* const* inputs, float* const* outputs, int n)`.
  Each call consumes and produces `n` samples per port. Per-sample / feedback
  techniques (IIRs, Faust-style algorithms) live inside the block; the
  inter-block contract is always chunk-based.
- All state in fixed-size member arrays. No allocation in `process()`.
- Constructor allocates and initializes; `process()` is pure compute.
- No awareness of platform (no `#ifdef STM32`, no calls into a `Platform::*`
  namespace from inside DSP code). The one exception is `#ifndef BARE_METAL` around
  host-only helpers such as parameter-name lists, never around DSP logic.

Port names, types, and parameter declarations live in a `@block` marker comment
at the top of the source file. The graph description references those names but
does not redeclare them.

## Block source files

Each block is a single source file. The `@block` marker and the implementation
live together in that file.

**C++ block** — `pitch_detector.cpp` + `pitch_detector.h`:
```cpp
/* @block
(define-block pitch_detector
 (inputs in)
 (outputs x_filt_0 ... selected_filter P sigma_sel qualified)
 (params (fc_0 :default 60) ...))
*/

#include "pitch_detector.h"
// ... C++ implementation ...
```

**Faust block** — `input_lpf.dsp` only (no sibling `.cpp`):
```faust
/* @block
(define-block input_lpf
 (inputs in)
 (outputs out)
 (params (fc :default 10000)))
*/

import("stdfaust.lib");
fc = hslider("fc", 10000, 100, 20000, 1);
process = fi.lowpass(2, fc);
```

The `@block` marker lives in the `.dsp` file for Faust blocks. The Faust
compiler ignores the `/* */` comment. No sibling `.cpp` stub is needed.

The graph compiler detects Faust vs C++ by file extension: if `type.dsp`
exists, the block is Faust; if only `type.cpp` exists, it is C++. In both
cases the `@block` marker is read from that same file.

**One block per file** is the convention. The type name, filename (without
extension), and C++ class name are always identical.

## Block location

**Private blocks** (used by one project) live in the project folder alongside
the `.graph` file — e.g. `pitch_shifter/pitch_detector.cpp`. The graph
compiler always searches the graph file's own directory first, so no
configuration is needed.

**Shared blocks** live in the block library (`dsp_cpp/`, `dsp_faust/`), described next.

## Block library

Writing a block is cheap; proving one is not. Cycle counts on the board, tests against a
reference and time in a real instrument cost the same however the code was written. So
regenerate what is cheap to verify, and reuse what was expensive to prove.

**What gets in.** A block that a second project actually uses, or one that has been
optimized and measured. Never speculatively.

**What comes with it:**

- Its `@block` marker, so a graph can use it.
- A short `.md` beside it.
- For an optimized block, the clear version it was derived from, and a native test that
  compares the two.
- For an optimized block, its cycle count with the chip, compiler version, flags and
  memory placement it was measured with. Re-measure when any of those change.

**What stays out.** Options that serve only one project. A shared block stays plain:
coefficients in, audio through. When a project needs something unusual, write a fresh
block for it rather than adding a flag to the proven one; a shared dependency that
almost fits both is worse than two blocks.

**The block is the unit of reuse.** It has a name, appears in the graph, can be probed, and
can be tested and timed alone. A proven FIR or biquad chain is a shared block with its
loop written directly inside it.

**Kernels are the exception.** A kernel is a plain inline function holding just an inner
loop. It is needed only where a separate block cannot go:

- Rate changes: the graph runs at one sample rate, so a decimating FIR must sit inside the
  block that decimates.
- Feedback loops: the graph is acyclic, so a filter in a feedback path is inside a block.
- Work that is not a sample stream, such as YIN's difference function.

Pull out a kernel when a second block needs the same loop internally. The shared block then
calls it too, so there is only one optimized copy.

**In the library now:** `yin_detector`, `biquad`, `eq_design`, `input_lpf`,
`attack_detector`. `biquad` and `eq_design` predate these rules and have no `@block` marker,
so a graph cannot use them yet. None has a recorded cycle count at `-O3`.

## Block discovery

The graph compiler finds blocks by name, not by scanning. For each block type
referenced in a graph:

1. Convert the type name to a filename (it already is one — snake_case, no
   conversion needed).
2. Search for `type.dsp` (Faust) or `type.cpp` (C++) in the search path.
3. Read the `@block` marker from the found file.

The search path consists of:
- The graph file's own directory (always first, implicit).
- Any `(include-dir PATH)` directories declared in the graph file.

Nothing is hardcoded in the compiler. A graph that uses only local blocks needs
no path declarations at all.

## Buffers

Buffers are fixed-size sample arrays at the build's configured chunk size.
The user never declares them — the compiler generates one per signal from the
connection structure, shared by all readers.

Default: no buffer reuse. Every buffer in the graph is automatically inspectable
from Python by name. Buffer reuse is a future optimizer pass if memory pinches.

Delay lines and other multi-sample storage internal to a block are block-private
state, not graph buffers.

## Graphs

A graph is a collection of port declarations, block instantiations, and
connections.

- **Acyclic.** No graph-level feedback. Feedback belongs inside blocks.
- **Hierarchical.** A graph is a block at the level above. Instantiating a
  graph uses the same `(block ...)` form.
- **Call order is derived.** Humans describe connections; the compiler
  topologically sorts to derive the call order.
- **Encapsulation.** You cannot reach inside an instantiated subgraph.

## Who writes what

Claude writes the blocks and the `.graph` files, and extends the compiler when it lacks
something. The wiring code comes only from `graph_compiler.py`, never by hand or directly
from Claude. The compiler gives the same output for the same input, rejects unconnected or
doubly connected inputs, unknown blocks and cycles, and runs inside `make`.

## Graph description language

Graphs are described in a small S-expression dialect. All names are snake_case.

```lisp
(graph pitch_shifter
 (include-dir "../shared_blocks")   ; optional: add a directory to the search path
 (port input audio_in lpf.in)       ; external input, routed to lpf.in
 (port output audio_out mixer.out)  ; external output, fed from mixer.out
 (block lpf input_lpf :fc 10000)    ; instance lpf of type input_lpf, fc param = 10000
 (block zc zero_crossing_detector)
 (block mixer mixer2)
 (connect lpf.out zc.in mixer.in1)  ; fan-out: lpf.out feeds two inputs
 (connect zc.zc_out mixer.in2))
```

Keywords:
- `(include-dir PATH)` — add a directory to the block search path. PATH is
  relative to the graph file's location.
- `(graph NAME ...)` — define a graph (snake_case name).
- `(port input NAME dest1 [dest2 ...])` — external input, routed to one or more
  block inputs. Fan-out by listing multiple destinations.
- `(port output NAME source)` — external output fed from one internal source.
- `(block INSTANCE TYPE :param value ...)` — instantiate a block. INSTANCE is
  the local name; TYPE is the block type (= filename = class name).
- `(connect SOURCE dest1 [dest2 ...])` — wire one source to one or more
  destinations. Fan-out by listing multiple destinations.

Formatting: spaces only, no tabs, no column alignment. Single space between
tokens.

## Build outputs and folder layout

A graph project is **self-contained in `projects/<name>/`** (e.g.
`projects/pitch_shifter/`). The build runs from that folder, generates
everything it needs into the project's own `build/`, and tracks header
dependencies automatically. Shared host tooling lives in `python/`.

### Project sources (`projects/<name>/`)

- `<name>.dsp` — Faust block source.
- `<name>.cpp` + `<name>.h` — C++ block source.
- `<graph>.graph` — graph description.
- `pybind_<graph>.cpp` — pybind11 binding wrapping the generated pipeline class.
- `<graph>.make` — thin project makefile: declares `MODULE`, `FAUST_BLOCKS`,
  `DSP_CPP`, then `include ../../python/graph_build.mk`.

### Shared host tooling (`python/`)

- `graph_compiler.py` — reads the `.graph` + each block's `@block` marker and
  emits the generated pipeline header.
- `graph_build.mk` — the build rules every project makefile `include`s; single
  source of truth for build policy (Faust→cpp generation, header generation,
  `clang -MMD` header-dependency tracking, per-TU compile + link).
- `faust.make` — a SEPARATE tool that builds a standalone single-block pybind
  module (`python/build/pybind_<block>.so`) for per-block diagnostic / lab work.
  Not used by the graph build.
- `bindings/` — `faust_processor_wrapper.h`, `audio_support.h`, and
  `pybind_faust_module.cpp.template` (shared support, pulled in by include path).
- `../dsp_faust/`, `../dsp_cpp/` — the block library (see "Block library"; a block's
  default home is the project folder).

### Generated artifacts (per project, in `projects/<name>/build/`, git-ignored)

| Path | Description |
|------|-------------|
| `build/<name>.cpp` | Faust compiler output for each Faust block; `#include`d by the generated header. |
| `build/generated/<graph>.h` | Generated pipeline header (see below). Shared with the STM32 firmware build. |
| `build/<tu>.o` + `build/<tu>.d` | Per-translation-unit objects and their auto-generated header-dependency files. |
| `build/pybind_<graph>.cpython-<py>-<plat>.so` | Compiled pipeline pybind module — `import build.pybind_<graph>` (used by the test harness, e.g. `pitch_shifter_demo.py`). |

### Build commands

From the project folder, under the `scipy` conda env (so `python3 -m pybind11`
resolves):

```bash
make -f pitch_shifter.make                 # build everything (default CHUNK_SIZE)
make -f pitch_shifter.make CHUNK_SIZE=524288
make -f pitch_shifter.make clean
```

The build is self-contained and dependency-correct: editing any `.dsp`,
`.graph`, block `.cpp`, or any header it transitively `#include`s rebuilds
exactly what depends on it, then relinks — no manual Faust step and no forced
relink. Incremental builds recompile only the changed translation unit.

To build a standalone single-block module for diagnostics (separate from the
graph), run `faust.make` from `python/`:

```bash
make -f faust.make DSP=attack_detector DSP_LIB_DIR=../projects/pitch_shifter
```

### Generated pipeline header contents

`build/generated/<graph>.h` is a single `#pragma once` C++ header containing:

- `#include` directives for each block type (the Faust-emitted `.cpp` or the C++ block's `.h`).
- Static buffer arrays for every signal in the graph (`float buf_NAME[CHUNK_SIZE]`).
- Block instances as class members.
- `void process_chunk(const float* in, float* out, int n)` — calls each block's
  `process()` in topological order, passing named intermediate buffers.
- `const float* get_buffer(const char* name)` — returns a pointer to any named
  buffer, for probing from Python or RTT.
- `void set_param(const char* path, float value)` — routes `"inst.param"` paths
  to the appropriate block's `set_param()`.

`CHUNK_SIZE` is a compile-time `#define`. The same source compiles at any chunk
size; buffer dimensions are the only thing that changes.

## Faust's role

Faust is a permanent implementation language for blocks where its declarative
feedback semantics earn their keep.

Reach for Faust when:
- A block has a multi-channel state machine with several feedback signals.
- A block has multiple coupled envelope followers or complex IIR structures.
- A block has delay-modulation logic where Faust's delay-line primitives and
  `~` feedback express the algorithm concisely.

Stick with plain C++ when:
- The block is a fixed-coefficient filter (biquad, one-pole).
- The block is straightforward chunk-wise math (gain, mixer, sum).
- The block is delay-line storage with no feedback path.

Rule of thumb: if you find yourself writing many `prev_*` member variables,
Faust is probably the right tool.

Faust's runtime never ships to the STM32. Faust compiles to plain `.cpp` files
that are called in the chunk-by-chunk processing sequence. Faust blocks expose
the same `process(const float* const*, float* const*, int n)` interface as C++
blocks via `FaustProcessorWrapper` (in `bindings/faust_processor_wrapper.h`).

## Control

Parameters are setters on blocks. Each block declares its control surface once
in its `@block` marker (name, default).

- **Design-time** parameters (sample rate, buffer sizes, fixed filter orders)
  are baked into the generated code at compile time.
- **Runtime** parameters (cutoffs, gains, pitch ratios) are settable via
  `set_param("inst.param", value)` after the graph is running.

## What is still TBD

- Hierarchical graphs (subgraph-as-block) — the description language supports
  it syntactically but the compiler does not yet implement it. Needed for one voice
  repeated per string.
- Buffer reuse optimizer pass — deferred until memory pressure requires it.
- `(probe ...)` form — only needed alongside buffer reuse; deferred.
- How the buffer directory is exposed on STM32 for RTT inspection — likely a
  linker section the RTT bridge can iterate.
