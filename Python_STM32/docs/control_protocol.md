# Control Protocol

How an app talks to the firmware. The framing and the rules are shared by every project;
the messages belong to one project and are identified by a UUID. The same frames are
meant to run over Bluetooth and over RTT (the debugger link). Only Bluetooth is
implemented so far.

**Status:** first version, 2026-12-30. In `Python_STM32/firmware/bass`, and in
`Onboard DSP Board HW/bringup/pickup_test`, where it was first used.

## Rules

1. **The app speaks first.** The firmware sends nothing until asked.
2. **Continuous data is asked for by the second.** The app says how long to send for and
   renews the request before it runs out. If the app disappears, the data stops. This
   matters with the radio module: with nobody connected, it treats what the firmware
   sends as commands.
3. **A UUID names the interface**, meaning every message ID and layout below. The app asks
   for it on connecting and goes no further on a mismatch.
4. **Any change gets a new UUID** (`uuidgen` in Terminal). Versions are not compatible
   with each other. A self-describing registry may come later.
5. A receiver ignores damaged frames and unknown IDs. Nothing is acknowledged or resent;
   the app repeats a request that goes unanswered.

## Framing

```
0x00   COBS( id, payload…, CRC low, CRC high )   0x00
```

- **COBS** rewrites the content so that it holds no zero byte: each zero is replaced by
  the distance to the next one. A zero on the wire is therefore always a frame boundary,
  and a receiver that joins midway or loses bytes recovers at the next one.
- **The leading zero** separates the frame from anything before it, such as the radio
  module's own status text.
- **CRC** is CRC-16/CCITT-FALSE (polynomial 0x1021, start 0xFFFF) over the ID and payload.
  `123456789` gives 0x29B1.
- Payload is at most 64 bytes. Numbers are little-endian.
- Bluetooth may split a frame over several packets or join several in one. Treat what
  arrives as a stream of bytes.

## Bluetooth

| | |
|---|---|
| Service | `FFF0`, listed in the scan response, so an app can search for it |
| Board to app | `FFF1`, notify |
| App to board | `FFF2`, write |

These are the module's factory settings. `FFF3` is its configuration channel; leave it
alone.

## Interface: bass

UUID `4C79F503-420A-479D-84FA-46E208599572`. Defined in `firmware/bass/src/interface.h`
(`pickup_test` uses the same one).

| ID | Name | Direction | Payload |
|---|---|---|---|
| 0x01 | identify | App → board | None |
| 0x02 | send_report | App → board | u16 seconds to send reports for; 0 stops |
| 0x81 | identity | Board → app | The UUID, 16 bytes, in the order it is written |
| 0x90 | report | Board → app | 29 bytes, below; about 15 a second |

**report**

| Offset | Type | Field | Meaning |
|---|---|---|---|
| 0 | u8 | sequence | +1 each report; a gap is a loss |
| 1 | u16 | blend | 0 bridge alone, 65535 neck alone |
| 3 | u16 | tone | 0 anticlockwise, 65535 clockwise |
| 5 | u16 | cutoff_hz | Low-pass cutoff |
| 7 | u16 × 8 | level | Peak since the last report; 65535 is the converter's full scale. Neck slots 0–3, then bridge 4–7. Measured before blend and gain, so every string shows whatever the blend |
| 23 | u16 | output | Output peak, same scale; stops at 65535 |
| 25 | u16 | clipped | Samples clipped since the last report |
| 27 | u16 | battery_mv | Cell voltage (not valid below about 3.4 V, AUD-27) |

A report is 35 bytes on the wire: about 520 bytes a second, 5 % of the UART.

**Examples** (bytes as sent, for testing by hand and for checking an implementation)

| | |
|---|---|
| identify | `00 04 01 D1 F1 00` |
| send_report, 600 s | `00 06 02 58 02 A8 05 00` |
| send_report, stop | `00 02 02 01 03 FC A2 00` |
| identity | `00 14 81 4C 79 F5 03 42 0A 47 9D 84 FA 46 E2 08 59 95 72 D4 6B 00` |
| report: sequence 7, blend 65535, tone 32768, cutoff 3000, levels 0, 1, 256, 1000, 2000, 30000, 65535, 5, output 12345, clipped 0, battery 3890 | `00 05 90 07 FF FF 04 80 B8 0B 01 02 01 01 01 0B 01 E8 03 D0 07 30 75 FF FF 05 03 39 30 01 05 32 0F 3F 57 00` |
