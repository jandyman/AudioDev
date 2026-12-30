// e104.cpp — AT-command exchange; see e104.h

#include "e104.h"

#include "stm32h725xx.h"
#include "timebase.h"
#include "uart3.h"

namespace {

constexpr uint32_t ticks_per_us = 64;

uint32_t text_length(const char *text) {
  uint32_t n = 0;
  while (text[n] != 0) {
    n++;
  }
  return n;
}

}  // namespace

uint32_t e104_collect(uint8_t *data, uint32_t max, uint32_t first_ms, uint32_t gap_ms) {
  uint32_t len   = 0;
  uint32_t limit = first_ms;
  uint32_t last  = millis();
  while ((millis() - last) <= limit) {
    uint8_t byte = 0;
    if (uart3_read(byte)) {
      if (len < max) {
        data[len++] = byte;
      }
      limit = gap_ms;
      last  = millis();
    }
  }
  return len;
}

void e104_command(const char *command, e104_reply &reply, uint32_t timeout_ms) {
  reply = {};
  uart3_flush_rx();
  reply.sent = uart3_write((const uint8_t *)command, text_length(command));
  if (!reply.sent) {
    return;
  }

  uint32_t start_ms = millis();
  uint32_t start    = DWT->CYCCNT;
  uint8_t first     = 0;
  while (!uart3_read(first)) {
    if ((millis() - start_ms) > timeout_ms) {
      return;
    }
  }
  reply.latency_us = (DWT->CYCCNT - start) / ticks_per_us;
  reply.data[0]    = first;
  reply.len = 1 + e104_collect(&reply.data[1], e104_reply_max - 1, e104_reply_gap_ms,
                               e104_reply_gap_ms);
  reply.raw_len = reply.len;
  if (reply.len >= 2 && reply.data[reply.len - 2] == '\r' && reply.data[reply.len - 1] == '\n') {
    reply.len -= 2;
  }
}

bool e104_starts_with(const uint8_t *data, uint32_t len, const char *text) {
  uint32_t n = text_length(text);
  if (len < n) {
    return false;
  }
  for (uint32_t i = 0; i < n; i++) {
    if (data[i] != (uint8_t)text[i]) {
      return false;
    }
  }
  return true;
}
