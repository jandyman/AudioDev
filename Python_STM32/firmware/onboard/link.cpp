// link.cpp — see link.h

#include "link.h"

#include "framing.h"
#include "timebase.h"
#include "uart3.h"

volatile link_status g_link = {};

namespace {

message_decoder g_decoder;
uint32_t g_report_start_ms = 0;
uint32_t g_report_ms       = 0;  // 0 = not reporting
uint8_t g_sequence         = 0;

bool send(uint8_t id, const uint8_t *payload, uint32_t len) {
  uint8_t frame[message_frame_max];
  return uart3_write(frame, message_encode(id, payload, len, frame));
}

void handle_message() {
  g_link.requests++;
  if (g_decoder.id == msg_identify) {
    send(msg_identity, interface_uuid, sizeof(interface_uuid));
  } else if (g_decoder.id == msg_send_report && g_decoder.length == 2) {
    uint32_t seconds  = g_decoder.payload[0] | (g_decoder.payload[1] << 8);
    g_report_ms       = seconds * 1000;
    g_report_start_ms = millis();
  }
}

// The module announces a lost connection with text such as "STA:disconnect". Matched
// loosely, because its exact text differs from the manual.
bool ends_disconnect(uint8_t byte) {
  static const char text[] = "disconn";
  static uint32_t matched  = 0;
  if (byte == (uint8_t)text[matched]) {
    matched++;
  } else {
    matched = (byte == (uint8_t)text[0]) ? 1 : 0;
  }
  if (matched < sizeof(text) - 1) {
    return false;
  }
  matched = 0;
  return true;
}

}  // namespace

void link_poll() {
  uint8_t byte;
  while (uart3_read(byte)) {
    if (ends_disconnect(byte)) {
      g_link.disconnects++;
      g_report_ms = 0;
    }
    if (g_decoder.feed(byte)) {
      handle_message();
    }
  }
  if (g_report_ms != 0 && (millis() - g_report_start_ms) >= g_report_ms) {
    g_report_ms = 0;
  }
  g_link.reporting = g_report_ms != 0;
  g_link.rejected  = g_decoder.rejected;
}

bool link_reporting() {
  return g_report_ms != 0;
}

void link_send_report(report &r) {
  r.sequence = g_sequence++;
  if (send(msg_report, (const uint8_t *)&r, sizeof(r))) {
    g_link.reports_sent++;
  } else {
    g_link.reports_dropped++;
  }
}
