# Bass Monitor

iPhone and iPad app (SwiftUI) that shows what the bass's DSP board reports over
Bluetooth: a level meter for each string of both pickups, the output level with a clip
light, the blend and tone pot positions, the filter cutoff, and battery voltage. Display
only; it cannot change anything yet.

**Status:** works with the bass, 2026-12-30.

Talks to `Python_STM32/firmware/bass` (and to `pickup_test`, its predecessor), interface
`4C79F503-420A-479D-84FA-46E208599572`. The app refuses any other version. Protocol:
`../../docs/control_protocol.md`.

## Build

1. Open `BassMonitor.xcodeproj` (needs Xcode 16 or later; the app needs iOS 17).
2. If Xcode complains about signing: select the project, then the BassMonitor target,
   **Signing & Capabilities**, and choose your team.
3. Choose your iPhone or iPad as the destination and run. The Simulator has no Bluetooth.
   On an Apple silicon Mac, **My Mac (Designed for iPad)** should also work.
4. Allow Bluetooth when asked.

Only one device can be connected to the board at a time. Disconnect nRF Connect first.

## What it shows

- **String meters:** peak level in dB below the converter's full scale, from −60 to 0. The
  number is the recent peak. Measured before the blend, so every string shows whatever
  the blend is set to. Labels assume slots run E, A, D, G.
- **Battery:** turns red below 3.5 V.
- **"n lost":** reports that never arrived, since connecting.

It disconnects in the background, so another device can connect, and reconnects when it
comes back. The screen stays awake while connected.

## Code

| File | Role |
|---|---|
| `Framing.swift` | The message format: COBS, CRC |
| `Interface.swift` | The messages, their IDs and the UUID. Must match the firmware's `interface.h` |
| `BoardLink.swift` | Bluetooth: finds the board, checks the UUID, keeps reports coming |
| `Meter.swift` | How a meter falls and holds its peak |
| `ContentView.swift` | The screen |
| `tools/main.swift` | Checks the protocol code against the documented examples; run in Terminal |
