// interface.h — the messages this program exchanges with an app
//
// Any change to this file, however small, needs a new interface_uuid (`uuidgen` in
// Terminal) here and in the app. Old and new versions are simply not compatible.
// Described in Python_STM32/docs/control_protocol.md. All numbers are little-endian.

#pragma once

#include <stdint.h>

// 4C79F503-420A-479D-84FA-46E208599572, in the order it is written
constexpr uint8_t interface_uuid[16] = {0x4C, 0x79, 0xF5, 0x03, 0x42, 0x0A, 0x47, 0x9D,
                                        0x84, 0xFA, 0x46, 0xE2, 0x08, 0x59, 0x95, 0x72};

// App to board.
constexpr uint8_t msg_identify    = 0x01;  // no payload; answered by msg_identity
constexpr uint8_t msg_send_report = 0x02;  // u16 seconds: send reports for this long; 0 stops

// Board to app.
constexpr uint8_t msg_identity = 0x81;     // the 16 bytes of interface_uuid
constexpr uint8_t msg_report   = 0x90;     // struct report, about 15 times a second

struct report {
  uint8_t  sequence;      // +1 each time, so the app can count losses
  uint16_t blend;         // 0 bridge alone – 65535 neck alone
  uint16_t tone;          // 0 anticlockwise – 65535 clockwise
  uint16_t cutoff_hz;
  uint16_t level[8];      // peak since the last report, 65535 = converter full scale,
                          // before blend and gain. Neck slots 0–3, bridge 4–7
  uint16_t output;        // peak of the output, same scale, stops at 65535
  uint16_t clipped;       // samples clipped since the last report
  uint16_t battery_mv;
} __attribute__((packed));

static_assert(sizeof(report) == 29, "report layout");
