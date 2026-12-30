// e104.h — AT-command exchange with the Ebyte E104-BT5032A
//
// The module takes commands with no CR or LF and answers "+OK…" or "+ERR=n",
// normally ending in CR LF. It only parses commands while nothing is connected
// over Bluetooth: MOD is strapped high, so once connected every byte goes over
// the air. Replies are ended here by a silent gap, not by CR LF, because the
// manual says binary (HEX) replies may not carry one.

#pragma once

#include <stdint.h>

constexpr uint32_t e104_reply_max  = 64;
constexpr uint32_t e104_reply_gap_ms = 20;  // silence that ends a reply; also spaces commands
constexpr uint32_t e104_boot_ms    = 1000;  // allowance after power-up or reset (not in the manual)

struct e104_reply {
  uint8_t  data[e104_reply_max];
  uint32_t len;         // trailing CR LF removed
  uint32_t raw_len;     // as received; use for binary replies, which may end in 0D 0A
  uint32_t latency_us;  // last command bit out to first reply byte in
  bool     sent;        // false: CTS held the command off
};

// Send one command and collect the reply. len = 0 means no answer.
void e104_command(const char *command, e104_reply &reply, uint32_t timeout_ms = 500);

// Collect whatever arrives until a silent gap. 0 if nothing arrives in time.
uint32_t e104_collect(uint8_t *data, uint32_t max, uint32_t first_ms, uint32_t gap_ms);

bool e104_starts_with(const uint8_t *data, uint32_t len, const char *text);
