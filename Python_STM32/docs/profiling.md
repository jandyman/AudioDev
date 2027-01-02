# Profiling Discipline — STM32 capability assessment

How we establish *measured* (not estimated) cycle costs for the pitch shifter and
future algorithms. The instrument is the telemetry harness (see `telemetry.md`);
this doc is the methodology that uses it.

Status: seeded from the first measurement pass. Steps 1–2 below are pending; the
methodology (steps 3+) is the starting point to flesh out.

## Why measure, not estimate

Analytical cycle estimates have proven unreliable (the first YIN estimate was
~3× low, almost entirely the `-Og` penalty, and was quoted without the
optimization caveat). Cost is governed by optimization level, the FMA pipeline,
cache behaviour, memory layout, and data-dependent paths — none analytically
tractable, and none that compose across changes. So:

- Estimates are for **rough early ballparks only**, always flagged low-confidence.
- The DWT cycle profiler is nearly free (a couple of instructions per block), so
  it stays **wired in permanently** as a budget smoke-detector.
- Capability is a **profile with cliffs** (e.g. the YIN burst), answered on demand
  as the design moves — not a single calibrated number.

## Build configurations

- **Ship / measure:** the whole image at `-O3 -g3`. This is what ships *and* what we
  profile. It is the `OPT` set in `firmware/pitch_shifter/Makefile`; edit it there, not on
  the command line. (`firmware/eq` and the onboard bring-up programs still use other levels.)
- **Debug on the board:** keep the image at `-O3` and drop only the file being debugged to
  `-Og`, so audio is more likely to meet its deadline. Add one line to the Makefile, as is
  already done for `libstubs.cpp`; the last `-O` on the command line wins:

  ```make
  $(BUILDDIR)/ext/blocks/yin_detector.o: CXXFLAGS += -Og
  ```

  Never ship or measure a mixed build; remove the line afterwards.

Each C++ block is its own file, so this works per block. Faust blocks are `#include`d by
the generated header and take the flags of the file that includes it. GCC's per-function
`__attribute__((optimize(...)))` is not used: its manual calls it a debugging aid, not for
production, and Clang ignores it.

Debug algorithms in the native build first. It is the same source.

## Optimization policy

1. **Write the clear version first**, in portable scalar C++.
2. **Optimize only what on-target cycle counts at `-O3` show is too expensive.**
3. **Then work in this order**, stopping when it is fast enough:
   1. A cheaper algorithm.
   2. Loop restructuring (below).
   3. Memory placement: hot data and code in tightly coupled memory or cache.
   4. CPU-specific code, last, behind a shared inline function with a portable fallback.
4. **Keep the clear version as the reference** and test the fast one against it natively,
   within a tolerance, since restructuring changes the rounding.
5. **Put the result in the block library** with its measurements
   (`audio_graph_architecture.md`, "Block library").

For FIRs, biquads and similar standard loops, benchmark ARM's CMSIS-DSP before writing our
own.

**What loop restructuring means here.** The Cortex-M7 can start about one multiply-add per
cycle, but each takes about three to finish. A single running sum waits on itself. Unrolling
the loop with several partial sums avoids the wait. GCC does not do this for float sums,
because it changes the rounding, so it has to be written that way.

- **FIRs and other sums** gain directly.
- **Biquads** gain little from unrolling, because each output depends on the last. Running
  several strings through the same filter together fills the wait instead.
- **Ring buffers:** avoid wrapping the index on every sample in a hot loop. Split the loop
  at the wrap point, or keep the data contiguous.

Neither YIN loop (decimator FIR, difference function) has been restructured yet; both are
single running sums, and the difference function wraps two indices per sample.

## First numbers (baseline, `-Og`, pending clock verification)

- Peak ~44% of the 1 ms / 480k-cycle budget (~211k cyc), every ~5 ms = the YIN
  brute-force search firing.
- Baseline ~20% (~96k cyc) = everything else (decimator FIR + LPF + attack +
  delay + mixer + loop_controller). The decimator FIR is the prime suspect.
- Caveat: the % assumes 480 MHz. Verify empirically — `process_audio` is
  DMA-paced at exactly 1 ms/block, so the CYCCNT delta between two blocks *is*
  core_clock ÷ 1000 (~480k → 480 MHz; ~400k → throttled, free headroom in VOS).

## Per-stage attribution (the breakdown technique)

Faust is **not** an obstacle: it optimizes *within* each block (separate `.dsp` →
separate generated `.cpp`); it does not optimize across our blocks. Boundaries are
erased only if the C++ compiler inlines them — and for our **chunk-based loop
blocks the boundaries survive anyway**, because each block loops over the buffer
and the next block reads its output (a true memory dependency the compiler can't
fuse across). A `volatile` CYCCNT read between blocks is therefore nearly
perturbation-free.

Two methods, used together:

1. **In-place boundary bracketing** (cheap, in-context): `graph_compiler` emits a
   CYCCNT read between each block call in the generated `process_chunk`,
   accumulating per-stage costs into an array exposed as one more telemetry
   symbol. Gives the baseline split under real cache conditions.
2. **Block-isolation micro-benchmark** (clean cross-check): loop one block over a
   buffer N times at `-O3` on-target, read DWT, divide. Observer-effect-free.
   The architecture already supports this — blocks are standalone units
   (`projects/yin/` built this way).

**Validity test:** sum of per-stage ≈ measured whole-pipeline cost. Agreement →
attribution is real; whole > sum → the gap is cross-block cache/interaction cost.

## Burstiness handling (deferred — decide only after `-O3` numbers)

If the burst still matters after `-O3`:

- **Incremental YIN, sliced by sample-position** (preferred): spread the search
  over the next N samples of processing rather than per-48-sample-block. Keyed to
  sample count, native (one big chunk) and STM32 (48/block) run identical slices
  at identical sample indices → results still appear at the same sample in both
  builds, so `rtt_verify` remains usable (agreement is close, not bit-exact); only P-latency shifts a few ms (negligible vs the ~50 ms YIN settle).
  Single-context, no scheduler. Flattens 44% spike → ~25% flat.
- **RTC scheduler / threading** (reserve): fully decouples the search but makes
  P-availability scheduler-latency-dependent, which breaks native parity unless
  that latency is *modelled deterministically* in the native build — the
  generalized hard problem. Justify only when soft-real-time work accumulates.

## Next steps

1. ~~Diagnose & fix the `-O3` whole-image boot fault.~~ Fixed 2026-06-25 (commit
   483f97c9): `-O3` had turned the hand-written `memset` into a call to itself.
2. Re-measure peak + baseline at `-O3`, clock verified; quantify the gain vs `-Og`.
3. Flesh out per-stage attribution (the `graph_compiler` probe), then decide the
   burst question on measured `-O3` numbers.
