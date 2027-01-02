// host_check.cpp — runs the hardware-independent code on the computer
//
// From firmware/bass:
//
//   c++ -std=c++17 -Isrc -I../onboard -o /tmp/host_check
//       tools/host_check.cpp src/pickup_mix.cpp ../onboard/link.cpp     (one line)
//   /tmp/host_check

#include <cmath>
#include <cstdio>
#include <cstring>
#include <initializer_list>
#include <string>
#include <vector>

#include "controls.h"
#include "framing.h"
#include "link.h"
#include "mailbox.h"
#include "pickup_mix.h"

static int failures = 0;

// Stand-ins for the UART and the clock.
static std::string to_board, from_board;
static uint32_t now_ms = 0;
uint32_t millis() { return now_ms; }
bool uart3_read(uint8_t &byte) {
  if (to_board.empty()) return false;
  byte = (uint8_t)to_board[0];
  to_board.erase(0, 1);
  return true;
}
bool uart3_write(const uint8_t *data, uint32_t len) {
  from_board.append((const char *)data, len);
  return true;
}
static std::string frame(uint8_t id, std::string payload) {
  uint8_t f[message_frame_max];
  uint32_t n = message_encode(id, (const uint8_t *)payload.data(), payload.size(), f);
  return std::string((char *)f, n);
}
static std::string hex(const std::string &s) {
  std::string h;
  char b[4];
  for (unsigned char c : s) { snprintf(b, 4, "%02X", c); h += b; }
  return h;
}

static void check(bool ok, const char *what) {
  printf("%s  %s\n", ok ? "ok  " : "FAIL", what);
  failures += !ok;
}

static mix_settings same_gain(float g) {
  mix_settings m;
  for (float &x : m.gain) x = g;
  m.lowpass_g = 1e6f;  // cutoff at half the sample rate: the filter passes everything
  return m;
}

// One second of a different sine on each input; returns the RMS of the second half of
// the output, after the gains have settled.
static double run(const mix_settings &gains, float amplitude, mix_levels &levels) {
  pickup_mix mix;
  mix.set_target(gains);
  double acc = 0;
  int32_t in[32 * 8], out[64];
  for (int b = 0; b < 1000; b++) {
    for (int f = 0; f < 32; f++) {
      for (int ch = 0; ch < 8; ch++) {
        double t = (b * 32 + f) / 32000.0;
        in[f * 8 + ch] = (int32_t)(amplitude * 2147483647.0 *
                                   sin(2 * M_PI * 100 * (ch + 1) * t));
      }
    }
    mix.process(in, out, 32);
    for (int f = 0; b >= 500 && f < 32; f++) {
      double v = out[2 * f] / 2147483648.0;
      acc += v * v;
      if (out[2 * f] != out[2 * f + 1]) failures++;
    }
  }
  levels = mix.levels();
  return sqrt(acc / 16000);
}

int main() {
  mix_levels lv;
  double one = 0.05 / sqrt(2.0);
  check(fabs(run(same_gain(1), 0.05f, lv) / (one * sqrt(8.0)) - 1) < 1e-3, "all eight sum at unity");
  bool alone = true;
  for (int ch = 0; ch < 8; ch++) {
    mix_settings g = same_gain(0);
    g.gain[ch] = 2;
    alone = alone && fabs(run(g, 0.05f, lv) / (2 * one) - 1) < 1e-3;
  }
  check(alone, "each input alone, at x2");
  check(run(same_gain(0), 0.05f, lv) == 0, "gain 0 is silent");
  check(fabs(lv.in_peak[7] - 0.05) < 1e-4, "input peaks reported even when silent");
  run(same_gain(4), 0.5f, lv);
  check(lv.clipped > 0 && lv.out_peak > 1, "overload limits and is counted");

  // A step in gain must not step the output.
  pickup_mix mix;
  int32_t in[256], out[64], last = 0;
  double jump = 0;
  for (int i = 0; i < 256; i++) in[i] = 1 << 28;
  mix.set_target(same_gain(1));
  for (int b = 0; b < 100; b++) {
    if (b == 50) mix.set_target(same_gain(0));
    mix.process(in, out, 32);
    for (int f = 0; f < 32; f++) { jump = fmax(jump, fabs((double)out[2 * f] - last)); last = out[2 * f]; }
  }
  check(jump / 2147483648.0 < 0.01, "a gain change is smooth");

  // Filter response, measured with sines, against the analog formula it imitates.
  auto gain_db = [](float cutoff, double freq) {
    resonant_lowpass lp;
    float g = lowpass_coefficient(cutoff, 32000);
    double re = 0, im = 0;
    for (int n = 0; n < 64000; n++) {
      double ph = 2 * M_PI * freq * n / 32000, y = lp.process((float)sin(ph), g);
      if (n >= 32000) { re += y * sin(ph); im += y * cos(ph); }
    }
    return 20 * log10(sqrt(re * re + im * im) / 16000);
  };
  bool shape = true;
  for (float fc : {1500.0f, 3000.0f, 6000.0f}) {
    double top = -99, at = 0;
    for (double f = fc * 0.6; f < fc * 1.3; f += 20) { double d = gain_db(fc, f); if (d > top) { top = d; at = f; } }
    printf("      cutoff %4.0f: peak %.2f dB at %.0f Hz; 50 Hz %.2f dB, at 1.31 fc %.2f dB, at 2 fc %.1f dB\n",
           fc, top, at, gain_db(fc, 50), gain_db(fc, 1.31 * fc), gain_db(fc, 2 * fc));
    shape = shape && fabs(top - 6) < 0.05 && fabs(gain_db(fc, 50)) < 0.05;
  }
  check(shape, "peak is 6 dB at every cutoff, lows untouched");
  bool coef = true;
  for (float fc = 1500; fc <= 6000; fc += 50) coef = coef && fabs(lowpass_coefficient(fc, 32000) / tan(M_PI * fc / 32000) - 1) < 1e-4;
  check(coef, "filter coefficient");

  // Slam the cutoff end to end every 5 ms on a 200 Hz tone: it must stay bounded.
  pickup_mix sweep;
  float biggest = 0;
  for (int b = 0; b < 4000; b++) {
    mix_settings st = same_gain(0);
    st.gain[0] = 1;
    st.lowpass_g = lowpass_coefficient((b / 5) & 1 ? 6000 : 1500, 32000);
    sweep.set_target(st);
    for (int f = 0; f < 32; f++) in[f * 8] = (int32_t)(0.25 * 2147483647.0 * sin(2 * M_PI * 200 * (b * 32 + f) / 32000.0));
    sweep.process(in, out, 32);
    for (int f = 0; f < 32; f++) biggest = fmaxf(biggest, fabsf(out[2 * f] / 2147483648.0f));
  }
  check(biggest < 0.27f, "sweeping the cutoff adds nothing audible-sized");

  check(fabs(cutoff_from_position(0) - 1500) < 0.5 && fabs(cutoff_from_position(0.5f) - 3000) < 0.5 &&
        fabs(cutoff_from_position(1) - 6000) < 0.5, "cutoff pot: 1500, 3000, 6000 Hz");
  bool law = true;
  for (float p = 0; p <= 1; p += 0.01f) law = law && fabs(cutoff_from_position(p) / (1500 * pow(4, p)) - 1) < 1e-4;
  check(law, "cutoff pot is exponential");
  blend_gains a = blend_from_position(pot_travel(0.005f)), c = blend_from_position(pot_travel(0.5f)), z = blend_from_position(pot_travel(0.995f));
  check(a.bridge == 2 && a.neck == 0 && fabs(c.neck - 1) < 1e-5 && fabs(c.bridge - 1) < 1e-5 && z.bridge == 0 && z.neck == 2, "blend pot ends and middle");

  mailbox<int> box;
  int v = 0;
  check(!box.take(v) && box.post(1) && !box.post(2) && box.take(v) && v == 1 && !box.take(v), "mailbox");
  // ---- Framing and the app link
  check(message_crc((const uint8_t *)"123456789", 9) == 0x29B1, "CRC check value");
  bool round_trip = true;
  unsigned seed = 1;
  for (int n = 0; n < 20000; n++) {
    uint8_t p[message_payload_max], f[message_frame_max];
    uint32_t len = n % (message_payload_max + 1);
    for (uint32_t i = 0; i < len; i++) { seed = seed * 1103515245 + 12345; p[i] = (n & 1) ? (seed >> 16) : ((seed >> 16) & 3 ? 0 : 255); }
    uint32_t size = message_encode((uint8_t)n, p, len, f);
    message_decoder d;
    int got = 0;
    for (uint32_t i = 0; i < size; i++) {
      got += d.feed(f[i]);
      if (i > 0 && i + 1 < size && f[i] == 0) round_trip = false;
    }
    round_trip = round_trip && got == 1 && d.id == (uint8_t)n && d.length == len && !memcmp(d.payload, p, len);
    f[1 + seed % (size - 2)] ^= 1 + (seed >> 8) % 255;   // damage one byte
    message_decoder e;
    for (uint32_t i = 0; i < size; i++) round_trip = round_trip && !(e.feed(f[i]) && e.length == len && !memcmp(e.payload, p, len) && e.id == (uint8_t)n);
  }
  check(round_trip, "20,000 frames survive the round trip; damaged ones do not pass as good");
  message_decoder junk;
  bool any = false;
  for (int i = 0; i < 100000; i++) { seed = seed * 1103515245 + 12345; any = junk.feed(seed >> 16) && junk.length > message_payload_max; }
  check(!any, "random bytes are harmless");

  to_board = "STA:connected\r\n" + frame(msg_identify, "");
  link_poll();
  check(from_board == frame(msg_identity, std::string((const char *)interface_uuid, 16)), "identify is answered, straight after the module's own text");
  report r = {};
  check(!link_reporting(), "no reports unless asked");
  to_board = frame(msg_send_report, std::string("\x05\x00", 2));
  link_poll();
  now_ms = 4999; link_poll();
  bool on = link_reporting();
  now_ms = 5000; link_poll();
  check(on && !link_reporting(), "reports stop when the time is up");
  to_board = frame(msg_send_report, std::string("\x58\x02", 2)); link_poll();
  on = link_reporting();
  to_board = "STA:disconnect\r\n"; link_poll();
  check(on && !link_reporting() && g_link.disconnects == 1, "and when the module reports a disconnect");
  from_board.clear();
  link_send_report(r); link_send_report(r);
  check(from_board.size() <= 72 && from_board.size() >= 68, "report size on the wire");
  printf("      for nRF Connect, written to FFF2:\n      identify             %s\n      reports for 600 s    %s\n      stop                 %s\n",
         hex(frame(msg_identify, "")).c_str(), hex(frame(msg_send_report, std::string("\x58\x02", 2))).c_str(), hex(frame(msg_send_report, std::string(2, 0))).c_str());
  printf("      answer to identify   %s\n", hex(frame(msg_identity, std::string((const char *)interface_uuid, 16))).c_str());
  report ex = {7, 65535, 32768, 3000, {0, 1, 256, 1000, 2000, 30000, 65535, 5}, 12345, 0, 3890};
  printf("      example report       %s\n", hex(frame(msg_report, std::string((const char *)&ex, sizeof(ex)))).c_str());

  printf("%d failure(s)\n", failures);
  return failures != 0;
}
