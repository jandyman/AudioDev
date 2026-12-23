# Codec (ADC) — Firmware Initialization & Bring-Up

**Status:** Specification for the driver to be written. Not yet implemented.
Revised 2026-12-21 for the DC-coupled differential input committed on spin 1
(`adc-netlist.md` §2.1, `dc-coupling-conversion.md`); register fields re-checked
against SBAS892A.

**Scope:** the register configuration, SAI setup, and bring-up order for the two
TLV320ADC5140 capture converters. This document owns all register-level content;
`adc-netlist.md` §8 carries only the handful of settings that are load-bearing
on hardware values, and points here.

**Architecture assumed** (from `multichannel-audio-board-plan.md` and
`pin-allocation.md`): discrete STM32H725RGV6, bare-metal in-house ecosystem
(libDaisy already replaced). **SAI4_B is the TDM master receiver** — it is the
only sub-block with clock pins on the VFQFPN68 package. System sample rate
**32 kHz**, 8 slots × 32 bit → **BCLK 8.192 MHz** (256 × fs), kernel-clocked
from PLL3_P at 24.576 MHz. Both converters are ASI slaves deriving internal
clocks from BCLK via their on-chip PLLs; **no MCLK is distributed**.

**Input topology assumed:** each channel is **DC-coupled differential**. The hot
pin (`INxP`) takes the preamp output directly; the cold pin (`INxM`) takes the
buffered reference carried on the pickup cable's added conductor, nominally
1.336 V as built (100 kΩ / 68 kΩ from the analog rail). No coupling capacitors,
clamp diodes or matching capacitors exist on the board, and MICBIAS is unused.

**Datasheet:** TI SBAS892A. Register references use the Py_Rz_D[k] notation.

**Analog goal that drives several settings below:** preserve sub-audio string
deflection — the DSP should see the player pulling on the string *before*
release, not just the vibration after. The analog chain is now **flat to DC**:
no capacitor anywhere sets a low-frequency corner. The only thing left that can
remove that energy is the converter's own digital high-pass filter, which is on
by default (§3.2). Bass low E is 41.2 Hz, so everything of interest to the
feature extractor sits below the note fundamental.

---

## 1. Reference material worth mining

| Document | Relevance |
|---|---|
| SBAA383 — multiple devices, shared TDM and I²C | The authority for the two-device bus; carries worked I²C configuration scripts |
| SBAA381 — sample rates and processing blocks | Confirms the 32 kHz / 256× combination and the processing-block choice |
| SBAA378 — biquads | If any in-device filtering is ever wanted |
| SBAC290 — C register headers | Saves transcribing the register map |
| Linux ASoC driver `tlv320adcx140.c` | Independent working implementation — good for reset/power-up sequencing and bit-field interpretation where the datasheet is terse |

Full links and sourcing are in `adc-selection.md` §7.

Note SBAA382 covers operating the device *as bus master* — the opposite of this
design. Useful only as background on the ASI clocking model.

---

## 2. I²C control

Bus is I2C1 (`pin-allocation.md` §4), the two converters only — the playback DAC
is strap-configured and not on the bus.

- Device A (neck pickup, "Pickup 1") and device B (bridge pickup, "Pickup 2")
  differ only in their address straps and slot maps. One driver, one
  configuration table, called twice.
- **Addresses, settled against SBAS892A Table 50** (`adc-netlist.md` §6,
  `bring-up-risk-register.md` BU-A1): device A **0x4E**, device B **0x4D**,
  broadcast **0x4C**.
- Registers are **paged**: write the page-select register (P0_R0) first, then
  the register within the page. Everything in this document is on page 0.
- **I²C broadcast write** (`I2C_BRDCAST_EN`, P0_R2 D2) allows simultaneous
  configuration or triggering of both devices (SBAA383) — the clean way to get a
  synchronized channel start. ⚠ SBAS892A describes the enabled state as *"the
  I2C slave address is fixed at 1001 100"*, which reads as the individual
  addresses not answering while it is set. Confirm on the bench before relying
  on it, and note that the bit lives in the same register as `AREG_SELECT` and
  `SLEEP_ENZ`, so every write to P0_R2 must carry all three.
- Start the bus at 100 kHz for bring-up and raise it later; the parts support
  fast-mode and fast-mode plus.

---

## 3. Register configuration

Both devices unless noted. All channel settings apply to channels 1–4
(`CH1_CFG0`…`CH4_CFG0` at P0_R60/65/70/75, `CH1_CFG1`…`CH4_CFG1` at
P0_R61/66/71/76); channels 5–8 are PDM-only and stay disabled.

### 3.0 Power and wake — must come first

1. **Exit sleep with the internal analog regulator selected: P0_R2 = 0x81**
   (`AREG_SELECT = 1`, `SLEEP_ENZ = 1`; add `I2C_BRDCAST_EN` only if broadcast is
   wanted, §2). `AREG_SELECT` **resets to 0, the external 1.8 V AREG setting**,
   which is for boards that short AREG to a 1.8 V AVDD. This board runs AVDD at
   3.3 V with no external 1.8 V supply, so leaving the default leaves the analog
   section with no regulator behind it. SBAS892A §8.4.2 says to set it *while
   exiting sleep mode*, i.e. in the same write as `SLEEP_ENZ`.
   (`bring-up-risk-register.md` BU-A1.)
2. Wait **≥ 1 ms** after that write before any other transaction (§8.4.3).

### 3.1 Analog input — the settings the analog design depends on

These are the values from the `adc-netlist.md` §2.1 table. Keep the four
`CHx_CFG0` fields together in one table in the source: if open check 1 in
§2.1 fails and the fallback rework (cold pins grounded) is applied, only the
input source and possibly the impedance change.

3. **Input source: differential.** `CHx_INSRC = 0` → `CHx_CFG0` D[6:5]. The
   cold pin carries the reference, so the reference-borne rail spur is
   common-mode and rejected (`adc-netlist.md` §2.1). The pins' GPI/GPO functions
   must be disabled for analog input; they are disabled by default
   (`GPI_CFG0`, `GPO_CFG0` reset to 0) — leave them so.
4. **Coupling: DC-coupled.** `CHx_DC = 1` → `CHx_CFG0` D4.
5. **Input impedance: 10 kΩ.** `CHx_IMP = 1` → `CHx_CFG0` D[3:2]. 2.5 kΩ (the
   reset default) **is not supported for DC-coupled inputs** (SBAS892A §8.3.3),
   and 20 kΩ was only ever chosen to lower an AC-coupling corner that no longer
   exists; it is slightly noisier. 10 kΩ is both the floor and the choice.
6. **Input type:** leave `CHx_INTYP = 0` (D7, microphone — the default).
   SBAS892A names the line-input setting without saying what it changes; try it
   only if bench results suggest it matters.
7. **No input-capacitor quick-charge setting.** `INCAP_QCHG` (P0_R5 D[5:4])
   applies to AC-coupling capacitors, and there are none. Leave it at default.
8. **Full scale / VREF:** default `ADC_FSCALE = 0` → P0_R59 D[1:0] → VREF
   2.75 V. Requires AVDD ≥ 3.0 V, satisfied by the analog rail. Each VREF pin
   has 1 µF, which matches the default `VREF_QCHG = 0` (3.5 ms, P0_R2 D[4:3]);
   if that capacitor is ever raised, raise `VREF_QCHG` with it. Headroom is
   planned against the **single-ended** full scale (1 VRMS), because only the
   hot pin swings (§3.3).

### 3.2 Processing that must be off

This is a far-field voice capture device being used as an instrumentation front
end. One of its convenience features is on by default and must be turned off;
two others are off by default and must stay off.

9. **Digital HPF: on by default at 8 Hz — replace it.** `HPF_SEL` → `DSP_CFG0`
   (P0_R107) D[1:0], reset value 1: a first-order high-pass at 0.00025 × fS,
   which is **8 Hz at 32 kHz**. With the analog chain flat to DC, this filter is
   now the only thing in the whole path that would remove the pre-pluck
   string-deflection energy the design exists to capture, and it would do so
   without any error indication. Set **`HPF_SEL = 0`**, which hands the filter to
   a programmable first-order IIR (coefficients at P4_R72–R83):
   - **Operating setting: a 0.5 Hz corner**, as specified in `adc-netlist.md` §8
     (coefficients and the sign-convention check are there). It bounds the
     converter's residual offset while staying below the analysis band.
   - **Bring-up setting: flat** — the default coefficients are all-pass, so
     `HPF_SEL = 0` with no coefficient writes is a true bypass. Use it for the
     offset measurement in §6, which a high-pass would hide.

   It is one filter per device, not per channel, and the coefficients must be
   written before any channel powers up (item 22).
10. **AGC and DRE: off — the default.** Both are governed per channel by
    `CHx_DREEN` (`CHx_CFG0` D0), which resets to 0 (DRE and AGC disabled). The
    driver writes 0 explicitly rather than relying on the reset value.
    Deterministic gain is required for feature extraction; with DRE off the
    device still gives roughly 108 dB dynamic range. The DRE is also limited by
    DC difference between the pins (`adc-netlist.md` §2.1), another reason to
    leave it off on a DC-coupled input.
11. **In-device biquads:** `BIQUAD_CFG` (`DSP_CFG1`, P0_R108 D[6:5]) resets to two
    biquads per channel with all-pass default coefficients. Leave them flat
    (`adc-netlist.md` §8); set `BIQUAD_CFG = 0` if the processing latency they
    add is ever worth removing.

### 3.3 Gain and calibration

12. **Channel gain: start at about 9–12 dB.** `CHx_GAIN` → `CHx_CFG1` D[7:2],
    0–42 dB in 1 dB steps; digital volume (−100 to +27 dB in 0.5 dB steps) is
    available if more is needed. The ≈313 mVpp preamp output (≈111 mVRMS) sits
    ≈19 dB below the 1 VRMS single-ended ceiling at 0 dB gain. Gain costs no
    headroom until it passes 6 dB; above that the ceiling becomes 2 VRMS ÷ gain —
    ≈16 dB of headroom at 9 dB, ≈13 dB at 12 dB. What gain buys is noise: the
    converter's input-referred noise falls from ≈8.9 µV to ≈4 µV between 0 and
    12 dB, against ≈9 µV from the preamp. Set the final value from the measured
    attack transient. Full derivation: `adc-netlist.md` §2.1.
13. **Gain calibration:** 0.1 dB per-channel trim, to match channels after
    measurement. The requirement is small: front-end gain is a resistor ratio
    matched to component tolerance, so what remains is coil-to-coil variation —
    a trim rather than a semiconductor-spread correction (`preamp-board.md` §1).
14. **Phase calibration:** available at 163 ns resolution per channel. File
    under later — this is for aligning neck against bridge channels for
    cross-pickup feature extraction (pluck position, string velocity). Apply
    only if bench measurement shows it is needed.

Neck and bridge levels will differ, and may differ per string.

### 3.4 MICBIAS

15. **MICBIAS is not used and stays powered down.** The preamp boards take the
    3.3 V analog rail (`adc-netlist.md` §1, `analog-front-end.md` §4), and the
    bias pins are deliberately unconnected (`bring-up-risk-register.md` BU-A1).
    `MICBIAS_PDZ` (`PWR_CFG`, P0_R117 D7) resets to 0; every write to `PWR_CFG`
    must keep it 0. There is no longer any ordering constraint between MICBIAS
    and channel power-up — that constraint protected polarised coupling
    capacitors that are no longer fitted.

### 3.5 Serial audio interface

16. **Format:** TDM (`ASI_FORMAT = 0`, default), word length 32-bit
    (`ASI_WLEN = 3`, default) → `ASI_CFG0` (P0_R7). Leave FSYNC and BCLK polarity
    at defaults unless bring-up shows otherwise (§4).
17. **Unused cycles Hi-Z: `TX_FILL = 1`** → `ASI_CFG0` D0. **It resets to 0,
    drive zero**, which on a shared data line guarantees contention. Set it on
    **both** devices before enabling either's outputs
    (`bring-up-risk-register.md` BU-A3).
18. **Slot assignment:** device A channels 1–4 → slots 0–3, device B channels
    1–4 → slots 4–7. `CHx_SLOT` → `ASI_CH1`…`ASI_CH4` (P0_R11–R14) D[5:0], with
    `CHx_OUTPUT = 0` (D6, primary SDOUT). **The slot map doubles as the string
    map** — slots 0–3 are neck E/A/D/G, slots 4–7 bridge E/A/D/G.
19. **Output channel enable:** `ASI_OUT_CH_EN` (P0_R116) resets to 0, every slot
    tri-stated. Each device enables only its own four channels (0xF0). Write this
    after the slot map, never before.
20. **Bus keeper** (`TX_KEEPER`, `ASI_CFG1` D[6:5]) — settings 2 or 3 restrict
    it to the LSB window so the host latches the final bit cleanly without two
    devices contending at a slot boundary. This is what holds the line on
    spin 1; the 10 kΩ pull-down on the data net is a footprint only, not
    populated (`adc-netlist.md` §5).
21. **`TX_OFFSET`** (`ASI_CFG1` D[4:0]): default 0. TI recommends a non-zero
    offset at higher bit-clock rates; at 8.192 MHz the default should be fine,
    but this is the first converter-side knob to reach for if MSB corruption
    appears (§4).
22. **Channel enable and power-up last**, after clocks are running and verified:
    `IN_CH_EN` (P0_R115, reset 0xF0 = channels 1–4 enabled — correct as is),
    then `ASI_OUT_CH_EN` (item 19), then **`PWR_CFG` (P0_R117) = 0x60**
    (`ADC_PDZ = 1`, `PLL_PDZ = 1`, `MICBIAS_PDZ = 0`). SBAS892A §8.4.3 requires
    this order, and requires every programmable coefficient to be written before
    the channel that uses it powers up.

---

## 4. SAI4_B driver configuration

**Master receiver.** SAI4_B generates BCLK and FSYNC and receives data on the
shared data line from both converters.

- **Domain note:** SAI4 is in the D3 domain, so capture DMA is via **BDMA** with
  buffers in **SRAM4** (`pin-allocation.md` §1). At 8 channels × 32 samples ×
  4 bytes double-buffered this is a few KB against SRAM4's 16 KB — comfortable.
  D-cache coherency for that region is handled in the platform layer; either
  place the buffer in an MPU non-cacheable region or invalidate explicitly on
  the RX half before reading.
- **Frame:** 8 slots × 32 bits = 256 BCLK per frame, FSYNC at 32 kHz →
  BCLK 8.192 MHz. This ratio is explicitly in the converter's supported
  auto-detect table.
- **Kernel clock:** PLL3_P at 24.576 MHz, divided by 3 in the SAI
  (`pin-allocation.md` §1). Capture and playback are frequency-locked by
  construction because both peripherals' kernel muxes select PLL3_P.
- **Slots:** all eight enabled, 32-bit slots, data size 32 (or 24-in-32 —
  decide alignment once and document it).
- **Frame geometry.** The converter transmits slot-0 MSB aligned to the FSYNC
  rising edge with `TX_OFFSET = 0`, and data transitions on the BCLK rising
  edge, so the SAI should sample on the falling edge. Configure FS as a pulse —
  one BCLK wide is supported, multiples also work — with the frame-offset and
  polarity settings placing the FS rising edge at the start of slot 0.
- **The classic bring-up bug is a one-bit or one-slot rotation.** Fix it from
  the SAI frame-offset and slot configuration *first*, and from the converter's
  `TX_OFFSET` only second. **Do not adjust both ends at once** — that turns a
  one-variable problem into a two-variable one.
- **Data format:** samples are MSB-first two's complement, arriving interleaved
  as one frame of eight channels per sample period.

⚠ Verify SAI4_B master-receiver TDM configuration and BDMA request routing
against RM0468 at bring-up (`pin-allocation.md` §1).

---

## 5. Bring-up sequence

1. Hold the shutdown line low — the hardware pull-down does this at power-on.
   Bring the rails up. The line is shared by both devices
   (`bring-up-risk-register.md` BU-A1).
2. Release shutdown via GPIO and wait **≥ 2 ms** before any I²C transaction
   (SBAS892A: the device loads register defaults and enters sleep mode).
3. **I²C only.** Probe 0x4E and 0x4D; both must acknowledge. Nothing else is
   worth attempting until this passes.
4. **Wake each device with P0_R2 = 0x81** (§3.0 item 1) and wait ≥ 1 ms.
5. Write the rest of the configuration (§3.1–§3.5 items 3–21) to both devices,
   `TX_FILL` before anything that enables outputs. For the operating HPF
   setting this includes the page-4 coefficient writes (item 9); return to
   page 0 afterwards. Clocks may be stopped during
   configuration — the auto-clock detector runs when clocks appear.
6. Start the SAI4_B master clocks.
7. **Read `ASI_STS` (P0_R21) on both devices. Expect 0x38:** `FS_RATE_STS = 3`
   (29.4 or 32 kHz) in D[7:4] and `FS_RATIO_STS = 8` (ratio 256) in D[3:0]; it
   reads 0xFF (invalid / invalid) until clocks are seen. An unsupported
   combination raises a clock-error interrupt and mutes the channels. **This read
   is what cleanly separates "converter misconfigured" from "SAI misconfigured" —
   both otherwise present as silence**, and it is the single highest-value
   diagnostic in the sequence.
8. Enable channels and power up (§3.5 item 22) — broadcast write if a
   simultaneous start matters.
9. **Prove slot steering with one device before enabling the second**
   (`multichannel-audio-board-plan.md` risk register): leave the second device's
   `ASI_OUT_CH_EN` at 0 until the first device's four slots decode correctly.
   Then inject a known signal into one neck and one bridge channel and confirm,
   in order: slot positions, channel order, polarity.

---

## 6. Bench verification

- **The DC-coupled input check (`bring-up-risk-register.md` PG-A5,
  `adc-netlist.md` §2.1 open check 1) — this decides whether spin 1 needs the
  fallback rework.** Per channel, at 10 kΩ:
  1. Hot pin tied to the cold pin's reference at the pickup connector: read the
     offset. Expect it near zero.
  2. A signal on the hot pin alone, biased at the reference: a generator with
     its DC offset set to ≈1.34 V and a few hundred mVpp. **Do not use the
     generator's default 0 V offset** — the pin would swing below ground, past
     the −0.3 V absolute limit. Measure clip level, then THD at nominal and attack
     levels, because one-sided drive swings the common mode by half the signal.
  3. Repeat once in single-ended input mode (`CHx_INSRC = 1`) with the cold pin
     still on the reference, and confirm that mode still uses the cold pin rather
     than an internal level.
- **Noise floor per channel at operating gain, radio on versus off.** This is
  what validates the preamp boards' input RC filters (`preamp-board.md` §7),
  and it is the identified risk to the front-end design.
- **Check inter-device sample alignment** using the same physical event on the
  neck and bridge coils of one string. Apply phase calibration only if a
  measurable offset exists.

---

## 7. DSP-side notes

Downstream of the driver, but recorded here because they are the other half of
the low-frequency decision:

- **DC removal in the digital domain is required, not optional.** With no
  coupling capacitors the preamp's offset (≈50 µV) and the converter's own
  offset both reach the converter, multiplied by the channel gain. The
  converter's 0.5 Hz high-pass (§3.2 item 9) bounds it; the DSP's own
  first-order high-pass at roughly 0.2–0.5 Hz does the final trim, where it can
  be changed without touching the converter configuration. If the feature
  extractor ever wants the raw signal including DC, the converter filter can be
  set flat and the DSP filter alone used.
- **Per-channel DC offsets are small** — tens of microvolts before gain — and
  can be treated as per-channel calibration constants estimated at idle.
- ⚠ **No low-frequency correction is required for the preamp, and none should be
  written.** An earlier revision of `analog-front-end.md` specified a 17.9 dB
  shelf inversion on the analysis branch to undo a gain-network shelf. **That
  shelf no longer exists** — the front end is DC-coupled and flat to DC
  (`analog-front-end.md` §6). Writing the correction anyway would boost 18 dB of
  nothing, and the converter's residual offset with it.

---

## 8. Where the rest lives

| Topic | Document |
|---|---|
| Why this converter, and its documentation links | `adc-selection.md` |
| Per-pin connections, addresses, BOM | `adc-netlist.md` |
| The DC-coupled differential input: analysis, register table, gain plan, open check 1 and its fallback | `adc-netlist.md` §2.1 |
| History of the DC-coupling change | `dc-coupling-conversion.md` |
| Preamp reference architecture and distribution | `../OPA376 String Preamp/reference-architecture.md` |
| The per-string preamp boards feeding it | `preamp-board.md` |
| Why that front end amplifies rather than buffers | `analog-front-end.md` |
| SAI/I²C/GPIO assignment and the PLL3 clock tree | `pin-allocation.md` |
| Bring-up risks for the capture path (BU-A1–A3, PG-A5) | `bring-up-risk-register.md` |
| Firmware effort estimate | `multichannel-audio-board-plan.md` |
| Probe points on the capture bus | `test-points.md` |
