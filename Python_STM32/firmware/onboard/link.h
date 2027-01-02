// link.h — the app link: answers requests, sends reports. Background only.
//
// Nothing is sent unless an app asks. Reports run for as long as the last request said,
// so they stop by themselves if the app disappears. That matters: with nobody
// connected, the Bluetooth module would take them for commands.

#pragma once

#include <stdint.h>

#include "interface.h"  // supplied by the application: its messages and UUID

struct link_status {
  uint32_t requests;         // good messages received
  uint32_t reporting;        // 1 while reports are being sent
  uint32_t reports_sent;
  uint32_t reports_dropped;  // no room in the transmit queue
  uint32_t rejected;         // damaged frames, plus the module's own status text
  uint32_t disconnects;      // announced by the module
};

extern volatile link_status g_link;

void link_poll();
bool link_reporting();
void link_send_report(report &r);  // fills in the sequence number
