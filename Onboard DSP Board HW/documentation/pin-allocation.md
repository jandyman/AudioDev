# Pin Allocation — STM32H725RGV6 (VFQFPN68)

**Status:** As-built (schematic entered; netlist review gate items marked ⚠).
**Target MCU:** STM32H725RGV6 — VFQFPN68, 8×8 mm, 0.4 mm pitch, exposed pad = VSS. 46 GPIO. JLCPCB [C5271073](https://jlcpcb.com/partdetail/STMicroelectronics-STM32H725RGV6/C5271073) (~$10–12; low stock — 10 pcs secured; DigiKey/ST eStore fallback). **Sibling:** H735RGV6 (+crypto) if ever needed.

**Package consequences (drive the whole allocation):**

- Bonded GPIO: **all of Port A, Port B minus PB11, Port C = PC0/1/4/5/6/7/9/10/11/12/14/15, PD2, PH0/PH1.** Ports D (except PD2), E, F, G do not exist.
- **SAI1 has no pins on this package** — CubeMX lists only **SAI4** as an available SAI, and SAI4 block A has no SCK/FS pins here, so **SAI4_B is the only peripheral that can master the 8-slot TDM bus**. The DAC therefore rides an SPI-I2S peripheral (I2S1). See §1.
- **SMPS-direct is the only core supply mode** (VDDLDO bonded internally; ST-confirmed) → **400 MHz hard ceiling**, no board-level recovery to 550 MHz. Plan of record was already 400 MHz for power (`power-supply.md` §4); the ceiling makes the DSP-headroom analysis and YIN burst rework load-bearing. Exit if they fail: respin to LQFP-144 H725ZGT6 with SMPS→LDO cascade.
- **No VREF+ pin** (internal to VDDA → `MCU_VDDA` is the ADC reference), no PDR_ON, no VDD33USB/VDD50USB. Simplifies the power section (§7).

**Sources of truth:** pad-by-pad pinout cross-checked between the KiCad `MCU_ST_STM32H7:STM32H725RGVx` symbol and the CubeMX `STM32H725RGVx.xml` (ST open pin data — identical); AFs from the CubeMX-derived stm32duino `H725R(E-G)V_H735RGV` `PeripheralPins.c` and Zephyr `stm32h725rgvx-pinctrl.dtsi` (two independent derivations, agreeing). ⚠ spot-check the six audio-pin AFs against DS13311 Table 8 at the netlist gate.

---

## 1. Audio topology (clocking scheme — resolved)

Capture and playback are **frequency-locked by construction**: both peripherals' kernel-clock muxes select **PLL3_P** (RCC `D3CCIPR.SAI4BSEL`, `D2CCIP1R.SPI123SEL` — both offer pll3_p).

**System sample rate is 32 kHz.** Bass content is negligible above ~10 kHz, so a 15 kHz Nyquist leaves real margin; the reduction cuts YIN's cost by ~56 % (its difference function scales as fs², since both window length and lag range track fs), which is a larger saving than the 27 % clock cut the 400 MHz ceiling imposes. 32 kHz is a standard rate — the PCM5102A groups it with 44.1 and 48 kHz as "single rate", and the ADC5140's programmable range is 7.35–768 kHz — so no codec runs off-book. The board's output is analog, so nothing external constrains the choice.

**HSE = 24.000 MHz**, a stock frequency, chosen for sourcing rather than for arithmetic. It regenerates the audio family exactly:

```
HSE 24.000  /M=5   → 4.800 MHz PLL3 reference
            ×N=128 → 614.4 MHz VCO      (wide range 192–836 MHz)
            /P=25  → PLL3_P = 24.576 MHz
```

The same VCO is reachable from 8, 12 or 16 MHz with M = 5 and N = 384/256/192, so the crystal frequency stays a free sourcing variable. 48 kHz remains available on the same tree (SAI ÷2, I2S ÷8) if it is ever wanted back.

| Bus | Peripheral | Role | Bit clock | Notes |
|---|---|---|---|---|
| Codec capture | **SAI4_B** | Master, TDM **receiver** | 8.192 MHz (8 slots × 32 bit × 32 kHz; PLL3_P ÷ 3) | Generates BCLK + FSYNC to both ADC5140s; single shared serial-data input (both codecs on one bus, per-device slot assignment). No MCLK distributed — codecs derive internal clocks from BCLK via their on-chip PLL. BCLK = 256 × fs, TI's own characterisation ratio. |
| DAC playback | **I2S1** (SPI1, I2S master TX) | Master, I2S **transmitter** | 2.048 MHz (2 ch × 32 bit × 32 kHz; PLL3_P ÷ 12) | Generates BCK + LRCK to the PCM5102A. **No MCLK** — DAC's internal PLL runs from BCK (SCK pin strapped low). Rate detection carries ±4 % tolerance, so the exact chain above spends none of that margin. |

**Why two different peripherals:** SAI4_B is the only sub-block with clock pins on this package, and one sub-block provides one master bit clock — the two streams need different rates (8.192 vs 2.048 MHz), so the DAC uses I2S1. SAI4 block A (SD_A on **PB2**, AF8) remains available as an internal-synchronous slave sharing block B's 8.192 MHz TDM clock — a future TDM-playback option, no clock pins needed.

**Firmware note — SAI4 is D3-domain:** capture DMA via **BDMA**, buffers in **SRAM4** (16 KB; 8 ch × 48 samples × 4 B double-buffered ≈ 3 KB/ms-block — comfortable). D-cache coherency for that region handled in the platform layer. The DAC side (I2S1, D2 domain) uses regular DMA. ⚠ verify SAI4_B master-receiver TDM config + BDMA request routing against RM0468 at firmware bring-up.

---

## 2. Primary peripheral allocation

| Function | Signal / net | Pin | Pad | AF | Direction | Connects to |
|---|---|---|---|---|---|---|
| **SAI4_B (codec TDM RX)** | `SAI4_FS_B` | **PC0** | 13 | AF8 | out | ADC5140 ×2 — FSYNC |
| | `SAI4_SCK_B` | **PA2** | 19 | AF8 | out | ADC5140 ×2 — BCLK |
| | `SAI4_SD_B` | **PA0** | 17 | AF10 | in | ADC5140 ×2 — shared SDOUT bus |
| | SAI4_MCLK_B *(reserve)* | PA1 | 18 | AF10 | out | test point / DNP — no MCLK in the clocking scheme |
| **I2S1 (DAC TX)** | `I2S1_CK` | **PA5** | 24 | AF5 | out | PCM5102A — BCK |
| | `I2S1_WS` | **PA4** | 23 | AF5 | out | PCM5102A — LRCK |
| | `I2S1_SDO` | **PA7** | 26 | AF5 | out | PCM5102A — DIN |
| | *(no MCLK reserve)* | — | — | — | — | I2S1_MCK = PC4 collides with `BATT_SENSE`; DAC needs none |
| **I2C1 (control)** | `I2C1_SCL` | **PB8** | 64 | AF4 | OD | ADC5140 ×2 — pull-up to `3V3_D`, **4.7 kΩ**. DAC not on I2C (strap-configured, `dac-selection.md`) |
| | `I2C1_SDA` | **PB9** | 65 | AF4 | OD | " (pull-up) |
| **USB (reserve)** | `OTG_FS_DM` | **PA11** | 46 | — | bidir | USB data reserved; charge is via jack ring, no USB connector on spin 1 (this part's OTG_HS in FS-PHY mode) |
| | `OTG_FS_DP` | **PA12** | 47 | — | bidir | " |
| **Battery sense** | `BATT_SENSE` = ADC1_INP4 | **PC4** | 27 | analog | in | battery voltage divider |
| **Control pot 1** | `Pot2` = ADC1_INP9 | **PB0** | 29 | analog | in | wiper (pot: `3V3_A` ↔ GND, ratiometric vs VDDA) |
| **Control pot 2** | `Pot3` = ADC1_INP8 | **PC5** | 28 | analog | in | wiper |
| **Clock verify** | MCO1 | **PA8** | 43 | AF0 | out | test point (HSE/PLL health) |
| **USART3 (radio module)** | `UART3_TX` | **PC10** | 54 | AF7 | out | module receive-data pin |
| | `UART3_RX` | **PC11** | 55 | AF7 | in | module transmit-data pin |
| | `UART3_CTS` | **PB13** | 37 | AF7 | in | module RTS |
| | `UART3_RTS` | **PB14** | 38 | AF7 | out | module CTS |

Pots are **PCB-mounted** (they mechanically support the board; knobs go right-angle through the panel), so wiper runs are short traces. Wiper RC filters judged unnecessary — firmware uses a long ADC sampling time (10 k pot ≈ 2.5 kΩ worst-case source) plus normal control-value smoothing; an optional 100 nF at each wiper is the only candidate if bench noise ever suggests it. The third panel pot is **the volume pot** (chassis-style but PCB-mounted, integrated switch = hard battery-line switch `bat+`→`VBAT`) — not an MCU input.

---

## 3. Fixed-function pins

| Function | Pin(s) | Pad | As-built |
|---|---|---|---|
| SWD debug | **PA13** (`SWDIO`), **PA14** (`SWCLK`) | 48, 52 | debug header: 2×5 1.27 mm ARM Cortex Debug — 1 VTref=`3V3_D`, 2 SWDIO, 4 SWCLK, 6 SWO, 10 NRST, 3/5/9 GND, 7 KEY, 8 NC. **Unshrouded header — decided, not an oversight:** there is no room in the corner for a shrouded part, and the prior Daisy-based work used a bare header throughout. **Position 7 carries no pin.** The pad exists but the pin is removed at assembly: that removed pin *is* the key. Reversal on a 2×5 maps position n to 11−n, so 7 lands on 4 (SWCLK, populated), and a socket plugged at 7 cannot seat backwards. Confirm the probe cable's socket is the plugged type rather than the shroud-bump type; if it is the latter, polarization falls to silkscreen. Mark pin 1 on silk and note the pin-7 removal on the assembly drawing — the header is hand-fitted, so it is a step that can be forgotten. | **Sourcing (2026-09-26): not an LCSC/JLCPCB part — buy separately and hand-fit.** Footprint is `PinHeader_2x05_P1.27mm_Vertical`, through-hole, 0.65 mm drill. Samtec **FTSH-105-01-L-D-K** (DigiKey 2649979 / SAM8798-ND) or Harwin **M50-3500542** (DigiKey 952-1383-ND), both 2×5 at 1.27 mm through-hole. ⚠ **Order a `-D`, not a `-DV`** — the `-DV` variants of the same Samtec family are surface-mount and will not fit this footprint. Pull position 7 with pliers before soldering (see above).
| SWO | **PB3** (`SWO`) | 58 | wired to the debug header SWO pin; RTT is the logging baseline, SWO a bonus |
| HSE crystal | **PH0/PH1** | 10, 11 | **24.000 MHz, CL 8 pF, SMD1612-4P — NDK NX1612SA-24MHZ-STD-CIS-1, LCSC C280834** (1.6 × 1.2 × 0.3 mm, ESR 150 Ω max, drive 100 µW max, ~$0.30). Extended at JLC — there is no 24 MHz crystal in the Basic library, so one feeder fee is unavoidable and not worth distorting the design to dodge. 4-pad; pads 2/4 = GND, tied to the can. **Load capacitors: 6.8 pF C0G, 0402.** C = 2 × (CL − C_stray) = 2 × (8 − 4.5) = 7.0 pF. **Err small, not large.** Frequency accuracy is irrelevant on this board — the audio rate is derived internally, the DAC's rate detection tolerates ±4 %, the codecs slave off the bit clock and the output is analog, so tens of ppm is inaudible. What matters is that it *starts*, and the oscillator's negative-resistance margin falls roughly as 1/CL², so over-capping is the direction that costs startup margin. Under-capping costs accuracy that is not needed. C0G is required: Class II would drift the load with temperature and bias. Package size is the governing constraint in this corner — the 1612 body is 1.92 mm² against the 2016's 3.2 mm² and the 3225's 8.0 mm². *Rejected:* the JLC house 2016 part (also CL 8 pF, but a footprint change for no gain) and the YXC 3225 (CL 20 pF, needing ~31 pF load caps, in four times the area). |
| Boot | **BOOT0** | 63 | 10 kΩ pull-down; SWD-only programming |
| Reset | **NRST** | 12 | 100 nF to GND + the debug header NRST pin (one net, verified from the netlist) |
| Analog ref | VDDA | 16 | `MCU_VDDA` = `3V3_A` via the VDDA ferrite; **VREF+ is internal to VDDA on this package** — no pin, no strap |
| Power | see §7 | | |

---

## 4. Control / housekeeping GPIO (as-built)

| Function | Pin | Pad | As-built |
|---|---|---|---|
| Codec SHDNZ (shared) — `CODEC_SHDNZ` | **PC6** | 40 | drives both ADC5140 SHDNZ; 10 kΩ pull-down holds reset until MCU drives |
| Codec spare reset / 2nd line | **PC7** | 41 | reserved (unwired) — split only if bring-up needs it |
| DAC soft-mute — `DAC_XSMT` | **PC9** | 42 | PCM5102A XSMT: hold **low** through power-up until rails + BCK stable (`dac-selection.md` §6) |
| Status LED — `LED` | **PB10** | 32 | PB10 → status-LED anode, cathode → series resistor → GND (active-high, off during reset by Hi-Z default). **Red 0603**, Vf 1.8–2.4 V, 300 mcd at 20 mA. Series resistor **1 kΩ ≈ 1.5 mA** (≈22 mcd, plainly visible); 2.2 kΩ ≈ 0.7 mA if battery life is favoured over brightness. **Red, not green** — a green Vf of ~3.0 V would leave only ~0.35 V across the resistor on this rail, so part-to-part Vf spread would swing the current several-fold; red's ~1.9 V leaves ~1.45 V and a well-defined current. |

ADC5140 I2C addresses are set by hardware ADDR straps through 10 kΩ: the converter on the "Pickup 1" header has ADDR1 high, ADDR0 low = **0x4E**; the converter on "Pickup 2" has ADDR1 low, ADDR0 high = **0x4D** (`adc-netlist.md` §6).

---

## 5. Utilization

**20 pins unconnected, verified against the layout 2026-09-24** (the earlier list here was
stale — PB0 carries a control pot, PB10 the status LED, and **PC10, PC11, PB13 and PB14
carry the radio module's USART3**, so none of those is free; corrected 2026-11-11, an
earlier note here said those four pins do not exist on this package, which was wrong).

Free pins, grouped by which side of the package they leave from:

| Side | Pads | Pins |
|---|---|---|
| **South** | 53, 56, 57, 59, 60, 61, 62 | PA15, PC12, PD2, PB4, PB5, PB6, PB7 |
| North | 25, 30, 31 | PA6, PB1, PB2 |
| East | 2, 3, 14, 18, 20 | PC14, PC15, PC1, PA1, PA3 |
| West | 36, 39, 41, 44, 45 | PB12, PB15, PC7, PA9, PA10 |

**One is allocated: pad 60 as a firmware timing probe** (`test-points.md`) — the only pin in
this area a via can reach. Together with the status LED line that gives two timing markers.
Further pins brought out as surface pads were considered and dropped: at 0.4 mm pitch they
need to fan out before a probe tip lands. The other 19 stay unallocated.

Alternate functions confirmed against the Zephyr `stm32h725rgvx` pin-control source:
PC7 = TIM3_CH2 / TIM8_CH2, PA6 = TIM3_CH1 / TIM13_CH1, PB1 = TIM3_CH4, PB15 = TIM12_CH2,
PA1 = TIM5_CH2 / TIM15_CH1N, PA3 = TIM5_CH4 / TIM15_CH2, PA10 = LPUART1_RX, PC1 = I2S2_SDO.

Reserves that still stand: **PA1** (master-clock reserve and test pad), **PB2** (second SAI
data-lane option), **PC14/PC15** (32 kHz crystal pair, no crystal planned). **PC7 is now
free** — the spare codec-reset reserve was released when the shared reset was confirmed.
PA15 and PB4 carry JTAG alternate functions (JTDI, NJTRST) that need disabling in firmware;
harmless with SWD, but not free of a software step.

---

## 6. Verification items (netlist-gate checklist)

Pin assignment is settled; these are confirmations and value picks to close at the gate.

1. ⚠ **Crystal load caps** — 6.8 pF suits the chosen 24 MHz / CL 8 pF part at ~4.5 pF stray; confirm C_stray against the final routing (6–10 pF covers 3–5 pF). At CL 8 pF, C_stray is a first-order term rather than a correction, so settle it against the routed layout, not before.
2. ⚠ **Crystal drive level** — the 1612's max drive is 100 µW, well under a 3225's. Check it against the H725 HSE drive setting, and leave a series damping-resistor position (0 Ω default) at the oscillator.
3. ~~Load the 1612 footprint into the project~~ **Superseded** — the crystal sits on KiCad's stock `Crystal:Crystal_SMD_WE_IQXC-26-4Pin_1.6x1.2mm` land pattern (pads 0.75 × 0.60 mm on 1.05 × 0.80 mm centres against NDK's 0.75 × 0.65 on 1.05 × 0.75), the drop-in alternative this item named. The project-local NDK footprint is unused.
4. ~~`DIVP3` odd value 25~~ **Resolved on spin 1 (2026-12-22)** — the DAC test tone (`bringup/dac_sine`) measures a 1.000 ms period; ÷24 or ÷26 would give 0.960 or 1.040 ms.
5. ⚠ **DS13311 AF spot-check** for the codec serial-data input, PA0 AF10 (machine-derived; two sources agree) — the only audio pin not yet proven on the bench. The DAC-bus pins (AF5) and the codec bit clock and frame sync (AF8) were proven on 2026-12-22.
6. ~~I2C pull-up values and ADDR strap values~~ **Resolved** — 4.7 kΩ pull-ups, 10 kΩ straps.
7. ~~**LED series-resistor value**~~ **Resolved** — 1 kΩ; see `power-supply-netlist.md` for the LED part and the current-setting rationale.
8. ~~**NRST label**~~ **Resolved** — verified from the netlist 2026-07-24: `NRST` = MCU pin 12 + the 100 nF cap + the debug header NRST pin, one net.
9. **USB routing** — PA11/PA12 reserved; decide whether to route to any pads on spin 1 (near-zero cost; no connector planned). If USB data is ever activated, ⚠ verify how the transceiver is supplied on VFQFPN68 (no VDD33USB/VDD50USB pins — DS13311).
10. ~~SDOUT bus pull-down~~ — **footprint only: 10 kΩ to ground on `SAI4_SD_B`, not populated on spin 1** (decided 2026-11-17; the converters' internal bus keeper holds the line). Populate only if a logic-analyzer capture shows the bus floating (`adc-netlist.md` §5).
11. **Test points** — see `test-points.md` (single source of truth; categorized by access type). Reserve pad on PA1 (`SAI4_MCLK_B`) noted there as Cat 3 / DNP.

---

## 7. Power / ground pin map (as-built)

| Net | Pads | Count | As-built |
|---|---|---|---|
| `3V3_D` (VDD digital) | 9, 22, 35, 51, 68 | 5 | decoupling section: 100 nF one per pin (at layout) + 4.7 µF bulk |
| VBAT (backup domain) | 1 | 1 | tied to `3V3_D` (no coin cell) — **not** the battery `VBAT` net; shares name only |
| VDDSMPS | 6 | 1 | `3V3_D` — **coverage rule, not per-pin caps** (2026-07-24, see `layout-notes.md` §5.1): pin vias into the island; ≥1 100 nF island↔GND cap within ~2 mm of the pin-6 via (on the near side of the VDD cluster — this is the noisy consumer), 4.7 µF within ~5 mm |
| VLXSMPS → VFBSMPS | 5 → 7 | | **2.2 µH inductor** between them; **2 × 10 µF** at the inductor output / VFBSMPS (matches the direct-SMPS reference designs) — keep this hot loop tight; VSSSMPS (pad 4) is two pads away |
| VCAP | 33, 49, 66 | 3 | **All three joined to the core-SMPS output net (the VFBSMPS node), 100 nF at each pin** — the core is supplied through these pins in direct-SMPS mode; no LDO on this package (ST-confirmed) |
| VDDA / VSSA | 16 / 15 | 1/1 | `MCU_VDDA` (VDDA ferrite from `3V3_A`) + 100 nF / 1 µF |
| VSS | 8, 21, 34, 50, 67 + **exposed pad (69)** | 6 | single ground plane; pad soldered, thermal-via stitch at layout |
| NRST / BOOT0 | 12 / 63 | | 100 nF / 10 kΩ pull-down |

Pins that exist on other H725 packages but **not here** (nothing to wire): VDDLDO ×3 (internal — SMPS-only supply mode), VREF+ (internal to VDDA), PDR_ON (internal), VDD33USB/VDD50USB.

---

*Pinout verified pad-by-pad: KiCad `STM32H725RGVx` symbol ↔ CubeMX `STM32H725RGVx.xml` (identical). AF numbers from stm32duino `H725R(E-G)V_H735RGV` `PeripheralPins.c` + Zephyr `stm32h725rgvx-pinctrl.dtsi`. SMPS/VCAP/VDDLDO treatment per AN5419 + ST community confirmation (VFQFPN68 = SMPS-only, VCAP 100 nF). Kernel-clock muxes (`SAI4BSEL`, `SPI123SEL` → pll3_p) confirmed against RM0468-derived ChibiOS/Zephyr clock definitions. ADC channel numbers (PB0=INP9, PC5=INP8, PC4=INP4; PC1=INP11 spare) from the same pin data.*
