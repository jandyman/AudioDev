# bt_uart

UART shakedown between the MCU and the Bluetooth module (Ebyte E104-BT5032A) on the
onboard DSP board (STM32H725RGV6). Bare metal, no HAL, 64 MHz HSI. USART3 at
115200 8N1, polled.

**Status: passed on hardware 2026-12-27.** The module answers AT commands, and text
written from a phone is echoed back over the air. The result of the flow-control test
(request 2) has not been recorded.

**Before running: disconnect any phone or tablet from the module.** While one is
connected, the module sends the MCU's bytes over the air instead of answering them,
which looks exactly like a dead UART.

## What it does at reset

It takes about 7 seconds, with the status LED steady:

1. Mutes the DAC and holds the codecs in shutdown; neither is used.
2. Probes the module's TXD and RTS lines as plain inputs.
3. Waits 1 s for the module to boot, then sends `AT` until it answers (up to five tries).
4. Queries version, name, MAC, baud, role, advertising, flow control and link count.
5. Sends one query 200 times. Every reply must match the first byte for byte.
6. Sends `AT+LOGMSG=1`, so the module reports connects and disconnects on the UART.
   **The module saves this setting.** Undo it with `AT+LOGMSG=0`.

**Status LED (PB10):** 1 Hz means the most recent test passed, 5 Hz means it failed.

## Results (Live Expressions)

| Variable | Expect |
|---|---|
| `g_line_test` | `supply_ok` 1. `txd_pulldown`, `txd_pullup` 1, 1: the module's TXD idles high. 0, 1 means nothing drives the line. The `rts_` pair is informational here |
| `g_at_test` | `alive` 1, `tries` 1, `pass` 1. Each entry of `query[]` shows the command, reply, latency and `pass` |
| `g_stress_test` | `rounds` 200, `good` 200, `silent` 0, `wrong` 0, all three error counts 0, `pass` 1. `first_wrong` shows the first bad reply |
| `g_link` | `logmsg_on` 1; the rest is for the over-the-air test below |
| `g_bt_done` | 1 when the reset tests finish, then +1 per request |

`query[]` checks for factory settings: baud index 10 (115200), role 0 (slave),
advertising 1 (on), flow control 0 (off), links 0. A reply with `pass` 0 there means a
changed setting, not a bad link.

## On-demand tests

Set `g_bt_request` in Live Expressions. It returns to 0 when the test is done. A
request made while a phone is connected waits until it disconnects.

| Value | Test | Expect |
|---|---|---|
| 1 | Repeat the reset tests | As above |
| 2 | Flow control, all four wires | `g_flow_test`: `enabled` 1, `rts_pulldown` 0, `rts_pullup` 0, `cts_send_ok` 1, `bytes_while_held` 0, `reply_after_release` 1, `restored` 1, `pass` 1 |
| 3 | Rename to `E104-UART-OK` for now | `g_rename.pass` 1, and the new name in a BLE scan. The scanner may show a cached name; rescan |
| 4 | Reset the module | The saved name comes back |

Test 2 turns the module's flow control on (`AT+HWFC=1`, which is saved), resets it,
raises the MCU's RTS and checks that the module holds its reply until RTS drops. It
then turns flow control off again. If it is interrupted, run it again; the link works
either way because RTS otherwise stays low.

## Over the air (nRF Connect)

After the reset tests pass:

1. Connect to the module. `g_link.linked` goes to 1 and `last_message` shows the module's
   connect message. The match is loose because the first version, which required exactly
   `STA:connect`, did not recognise what this module sends.
2. Open service `FFF0` and subscribe to `FFF1`.
3. Write text to `FFF2`. The MCU echoes it, so the same text should arrive on `FFF1`.
   `last_data` and `bytes_echoed` follow along.
4. Disconnect. `linked` returns to 0.

If the MCU is reset while connected, it cannot know about the link: disconnect, then
set `g_bt_request` to 1.

## If it fails

Put a logic analyzer on the module's RXD (pad 18) and TXD (pad 19), async serial,
115200 8N1.

| What you see | Likely cause |
|---|---|
| Nothing on pad 18 | MCU pin joint, or an open trace |
| `AT` on pad 18, nothing on pad 19 | A phone is still connected, the module's RXD joint, or a changed baud rate |
| `+OK` on pad 19, `alive` 0 | The MCU's RX pin joint |
| `alive` 1, `framing_errors` or `noise_errors` above 0 | Baud mismatch or signal quality. The HSI runs ≈0.58 % fast on this board, which alone is well inside tolerance |
| `overruns` above 0 | The debugger halted the core during a reply; run request 1 without breakpoints |

## Source

| File | Role |
|---|---|
| `src/uart3.*` | USART3 pins, polled read and write, error counts, manual RTS |
| `src/e104.*` | One AT command and its reply |
| `src/main.cpp` | The tests and the echo loop |

Commands and defaults are from the E104-BT5032A user manual v1.5; the 1 s boot
allowance and 20 ms gap between commands are guesses, since the manual gives neither.

## Build and debug

`make` (arm-none-eabi-gcc). In STM32CubeIDE: File → Import → Existing Projects into
Workspace → this folder, then run the `bt_uart Default` debug configuration.
CMSIS headers are vendored in `cmsis/`.
