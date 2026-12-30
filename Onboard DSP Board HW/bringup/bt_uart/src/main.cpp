// main.cpp — Bluetooth-module UART bring-up for the onboard DSP board (STM32H725RGV6)
//
// Shakes down USART3 to the Ebyte E104-BT5032A (README.md has the details).
// Runs by itself at reset, with nothing connected over Bluetooth:
//
//   1. SMPS-direct supply, 1 ms SysTick, DWT cycle counter. DAC muted and codecs
//      held in shutdown; neither is used here.
//   2. Probe the module's TXD and RTS lines as plain inputs.
//   3. Wait for the module to boot, then "AT" until it answers (five tries).
//   4. Query its settings and check the ones this board depends on.
//   5. Repeat one query 200 times; every reply must match the first exactly.
//   6. Turn on the module's connect/disconnect messages (AT+LOGMSG=1, which the
//      module saves).
//
// After that it watches the link: anything a phone or tablet sends is echoed
// back. Set g_bt_request from Live Expressions for the on-demand tests:
//   1 = repeat steps 3–6      2 = flow-control test
//   3 = temporary rename      4 = reset the module (undoes 3)
//
// Status LED (PB10): steady while a test runs, then 1 Hz = the most recent test
// passed, 5 Hz = it failed.

#include <stdint.h>

#include "e104.h"
#include "stm32h725xx.h"
#include "timebase.h"
#include "uart3.h"

namespace {

constexpr uint32_t hsi_hz = 64000000;

constexpr uint32_t at_tries      = 5;
constexpr uint32_t stress_rounds = 200;
constexpr uint32_t hold_ms       = 300;  // how long the flow-control test holds the module off
constexpr uint32_t burst_max     = 256;  // the module passes at most 244 bytes per packet
constexpr uint32_t burst_gap_ms  = 10;

struct query {
  const char *command;
  const char *expect;  // the reply must start with this
};

constexpr query queries[] = {
  {"AT+VER?",     "+OK="},
  {"AT+NAME?",    "+OK="},
  {"AT+MAC?",     "+OK="},   // shown as hex digits
  {"AT+BAUD?",    "+OK=10"}, // 115200
  {"AT+ROLE?",    "+OK=0"},  // slave
  {"AT+ADV?",     "+OK=1"},  // normal advertising
  {"AT+HWFC?",    "+OK=0"},  // flow control off
  {"AT+LINKNUM?", "+OK=0"},  // nothing connected
};
constexpr uint32_t query_count = sizeof(queries) / sizeof(queries[0]);
constexpr uint32_t mac_index   = 2;

volatile uint32_t g_ms = 0;
volatile uint32_t g_led_half_period_ms = 0;  // 0 = hold steady (test running)

constexpr uint32_t pwr_supply_mask = PWR_CR3_SMPSLEVEL | PWR_CR3_SMPSEXTHP |
                                     PWR_CR3_SMPSEN | PWR_CR3_LDOEN | PWR_CR3_BYPASS;
constexpr uint32_t pwr_supply_reset  = PWR_CR3_SMPSEN | PWR_CR3_LDOEN;
constexpr uint32_t pwr_supply_direct = PWR_CR3_SMPSEN;

}  // namespace

// Results, for inspection over SWD (Live Expressions).
struct line_test {
  uint32_t supply_ok;
  uint8_t  txd_pulldown;  // module TXD (PC11): 1, 1 = idling high, as a UART should
  uint8_t  txd_pullup;
  uint8_t  rts_pulldown;  // module RTS (PB13) with its flow control off: informational
  uint8_t  rts_pullup;
};

struct at_result {
  char     command[16];
  char     reply[32];
  uint32_t latency_us;
  uint32_t pass;
};

struct at_test {
  uint32_t  tries;         // "AT"s sent before the first +OK (expect 1)
  uint32_t  alive;
  at_result at;            // the last "AT"
  at_result query[query_count];
  uint32_t  pass;
};

struct stress_test {
  uint32_t rounds;
  uint32_t good;           // identical to the first reply (expect = rounds)
  uint32_t silent;
  uint32_t wrong;
  char     first_wrong[32];
  uint32_t latency_min_us;
  uint32_t latency_max_us;
  uint32_t framing_errors; // from the first "AT" to the end of the stress test
  uint32_t noise_errors;
  uint32_t overruns;
  uint32_t pass;
};

struct flow_test {
  uint32_t enabled;        // module accepted AT+HWFC=1 and reads back 1 after its reset
  uint8_t  rts_pulldown;   // module RTS with flow control on: expect 0, 0 (driven low, ready)
  uint8_t  rts_pullup;
  uint32_t cts_send_ok;    // a command goes out with the MCU's CTS in use, and is answered
  uint32_t bytes_while_held;  // expect 0: the module must stay quiet while RTS is high
  uint32_t reply_after_release;  // expect 1: the held reply arrives once RTS drops
  uint32_t restored;       // module back to AT+HWFC=0
  uint32_t pass;
};

struct link_state {
  uint32_t logmsg_on;
  uint32_t linked;
  uint32_t connects;
  uint32_t disconnects;
  char     last_message[32];  // last STA: message
  uint32_t bursts_echoed;
  uint32_t bytes_echoed;
  uint32_t echo_failures;
  char     last_data[32];     // start of the last burst received over the air
  uint32_t stray_bytes;       // received while not linked and not a message
  char     last_stray[64];    // start of the last such burst; '.' = unprintable
};

volatile line_test   g_line_test   = {};
volatile at_test     g_at_test     = {};
volatile stress_test g_stress_test = {};
volatile flow_test   g_flow_test   = {};
volatile at_result   g_rename      = {};
volatile link_state  g_link        = {};
volatile uint32_t    g_bt_request  = 0;  // waits while a phone is connected
volatile uint32_t    g_bt_done     = 0;  // tests completed

uint32_t millis() {
  return g_ms;
}

void delay_ms(uint32_t ms) {
  uint32_t start = g_ms;
  while ((g_ms - start) < ms) {
  }
}

void delay_us(uint32_t us) {
  uint32_t start = DWT->CYCCNT;
  uint32_t ticks = us * (hsi_hz / 1000000);
  while ((DWT->CYCCNT - start) < ticks) {
  }
}

extern "C" void SysTick_Handler(void) {
  g_ms++;
  if (g_led_half_period_ms != 0 && (g_ms % g_led_half_period_ms) == 0) {
    GPIOB->ODR ^= (1UL << 10);
  }
}

static bool configure_supply() {
  uint32_t cr3 = PWR->CR3 & pwr_supply_mask;
  if (cr3 != pwr_supply_reset) {
    return cr3 == pwr_supply_direct;
  }
  PWR->CR3 = (PWR->CR3 & ~pwr_supply_mask) | pwr_supply_direct;

  for (uint32_t i = 0; i < 10000000; i++) {
    if (PWR->CSR1 & PWR_CSR1_ACTVOSRDY) {
      return true;
    }
  }
  return false;
}

static void start_timebase() {
  SysTick->LOAD = hsi_hz / 1000 - 1;
  SysTick->VAL  = 0;
  SysTick->CTRL = SysTick_CTRL_CLKSOURCE_Msk | SysTick_CTRL_TICKINT_Msk |
                  SysTick_CTRL_ENABLE_Msk;

  CoreDebug->DEMCR |= CoreDebug_DEMCR_TRCENA_Msk;
  DWT->LAR    = 0xC5ACCE55;  // unlock (Cortex-M7)
  DWT->CYCCNT = 0;
  DWT->CTRL  |= DWT_CTRL_CYCCNTENA_Msk;
}

static void output_pin(GPIO_TypeDef *port, uint32_t pin, bool high) {
  port->BSRR     = high ? (1UL << pin) : (1UL << (pin + 16));
  port->OTYPER  &= ~(1UL << pin);
  port->OSPEEDR &= ~(3UL << (pin * 2));
  port->PUPDR   &= ~(3UL << (pin * 2));
  port->MODER    = (port->MODER & ~(3UL << (pin * 2))) | (1UL << (pin * 2));
}

// Copy as text: truncated to fit, always terminated, unprintable bytes as '.'.
static void show(volatile char *dst, uint32_t size, const uint8_t *src, uint32_t len) {
  uint32_t i = 0;
  for (; i < len && i < size - 1; i++) {
    dst[i] = (src[i] >= 0x20 && src[i] < 0x7F) ? (char)src[i] : '.';
  }
  dst[i] = 0;
}

// The MAC may come back as six raw bytes rather than text; show those as digits.
static void show_mac(volatile char *dst, const e104_reply &r) {
  static const char digits[] = "0123456789ABCDEF";
  const uint32_t prefix = 4;  // "+OK="
  for (uint32_t i = 0; i < 6; i++) {
    uint8_t b = r.data[prefix + i];
    dst[prefix + 2 * i]     = digits[b >> 4];
    dst[prefix + 2 * i + 1] = digits[b & 0xF];
  }
  dst[prefix + 12] = 0;
}

static bool run_query(volatile at_result &out, const char *command, const char *expect,
                      uint32_t exact_len = 0) {
  e104_reply r;
  e104_command(command, r);
  uint32_t n = 0;
  while (command[n] != 0) {
    n++;
  }
  show(out.command, sizeof(out.command), (const uint8_t *)command, n);
  show(out.reply, sizeof(out.reply), r.data, r.len);
  out.latency_us = r.latency_us;
  out.pass = e104_starts_with(r.data, r.len, expect) && (exact_len == 0 || r.len == exact_len);
  return out.pass;
}

static void run_at_test() {
  g_at_test.pass  = 0;
  g_at_test.alive = 0;
  for (uint32_t i = 0; i < query_count; i++) {
    g_at_test.query[i].reply[0]   = 0;
    g_at_test.query[i].latency_us = 0;
    g_at_test.query[i].pass       = 0;
  }
  // A stray edge on the module's RXD before our pin was driven can leave a
  // junk byte ahead of the first command, so one failed try means little.
  for (uint32_t i = 1; i <= at_tries && !g_at_test.alive; i++) {
    g_at_test.tries = i;
    g_at_test.alive = run_query(g_at_test.at, "AT", "+OK", 3);
  }
  if (!g_at_test.alive) {
    return;
  }

  bool pass = true;
  for (uint32_t i = 0; i < query_count; i++) {
    if (i == mac_index) {
      e104_reply r;
      volatile at_result &out = g_at_test.query[i];
      e104_command(queries[i].command, r);
      show(out.command, sizeof(out.command), (const uint8_t *)queries[i].command, 7);
      show(out.reply, sizeof(out.reply), r.data, r.len);
      out.latency_us = r.latency_us;
      out.pass = e104_starts_with(r.data, r.len, "+OK=") && r.raw_len >= 10;
      if (out.pass && r.raw_len < 16) {  // shorter than twelve digits: raw bytes
        show_mac(out.reply, r);
      }
      pass = pass && out.pass;
    } else {
      pass = run_query(g_at_test.query[i], queries[i].command, queries[i].expect) && pass;
    }
  }
  g_at_test.pass = pass;
}

static bool same(const e104_reply &a, const e104_reply &b) {
  if (a.len != b.len) {
    return false;
  }
  for (uint32_t i = 0; i < a.len; i++) {
    if (a.data[i] != b.data[i]) {
      return false;
    }
  }
  return true;
}

static void run_stress_test() {
  uint32_t good = 0, silent = 0, wrong = 0;
  uint32_t fastest = 0xFFFFFFFF, slowest = 0;
  g_stress_test.pass           = 0;
  g_stress_test.first_wrong[0] = 0;

  e104_reply reference;
  e104_command("AT+NAME?", reference);
  bool reference_ok = e104_starts_with(reference.data, reference.len, "+OK=");
  for (uint32_t i = 0; i < stress_rounds; i++) {
    e104_reply r;
    e104_command("AT+NAME?", r);
    if (r.len == 0) {
      silent++;
    } else if (!same(r, reference)) {
      if (wrong++ == 0) {
        show(g_stress_test.first_wrong, sizeof(g_stress_test.first_wrong), r.data, r.len);
      }
    } else {
      good++;
      fastest = (r.latency_us < fastest) ? r.latency_us : fastest;
      slowest = (r.latency_us > slowest) ? r.latency_us : slowest;
    }
    g_stress_test.rounds = i + 1;
    g_stress_test.good   = good;
    g_stress_test.silent = silent;
    g_stress_test.wrong  = wrong;
  }
  uart3_errors e = uart3_take_errors();
  g_stress_test.latency_min_us = good ? fastest : 0;
  g_stress_test.latency_max_us = slowest;
  g_stress_test.framing_errors = e.framing;
  g_stress_test.noise_errors   = e.noise;
  g_stress_test.overruns       = e.overrun;
  g_stress_test.pass = reference_ok && good == stress_rounds && e.framing == 0 &&
                       e.noise == 0 && e.overrun == 0;
}

static bool command_ok(const char *command, const char *expect) {
  e104_reply r;
  e104_command(command, r);
  return e104_starts_with(r.data, r.len, expect);
}

static bool reset_module() {
  bool ok = command_ok("AT+RESET", "+OK");
  delay_ms(e104_boot_ms);
  uart3_flush_rx();
  return ok;
}

static bool run_basic_tests() {
  uart3_take_errors();
  g_stress_test.rounds = 0;
  g_stress_test.pass   = 0;
  g_link.logmsg_on     = 0;
  run_at_test();
  if (!g_at_test.alive) {
    return false;
  }
  run_stress_test();
  g_link.logmsg_on = command_ok("AT+LOGMSG=1", "+OK");
  return g_at_test.pass && g_stress_test.pass && g_link.logmsg_on;
}

// Exercises all four wires. RTS stays low except during the hold, so the module
// can always be talked to even if this is interrupted with its setting saved on.
static bool run_flow_test() {
  volatile flow_test &f = g_flow_test;
  f.enabled = f.cts_send_ok = f.reply_after_release = f.restored = f.pass = 0;
  f.bytes_while_held = 0;

  if (command_ok("AT+HWFC=1", "+OK")) {
    reset_module();
    f.enabled = command_ok("AT+HWFC?", "+OK=1");
    uart3_line rts = uart3_probe_cts();
    f.rts_pulldown = rts.with_pulldown;
    f.rts_pullup   = rts.with_pullup;

    uart3_enable_cts(true);
    f.cts_send_ok = command_ok("AT", "+OK");

    uart3_hold_module(true);
    delay_ms(5);
    uart3_flush_rx();
    static const uint8_t at[] = {'A', 'T'};
    bool sent = uart3_write(at, 2);
    uint8_t reply[16];
    f.bytes_while_held = e104_collect(reply, sizeof(reply), hold_ms, e104_reply_gap_ms);
    uart3_hold_module(false);
    uint32_t n = e104_collect(reply, sizeof(reply), hold_ms, e104_reply_gap_ms);
    f.reply_after_release = sent && e104_starts_with(reply, n, "+OK");
    uart3_enable_cts(false);
  }

  // Put the module back whatever happened above.
  if (command_ok("AT+HWFC=0", "+OK")) {
    reset_module();
    f.restored = command_ok("AT+HWFC?", "+OK=0");
  }
  uart3_take_errors();  // the module's resets may glitch its TXD
  f.pass = f.enabled && f.rts_pulldown == 0 && f.rts_pullup == 0 && f.cts_send_ok &&
           f.bytes_while_held == 0 && f.reply_after_release && f.restored;
  return f.pass;
}

static bool run_request(uint32_t request) {
  switch (request) {
    case 1:
      return run_basic_tests();
    case 2:
      return run_flow_test();
    case 3:  // NAME1 is the unsaved form of NAME
      return run_query(g_rename, "AT+NAME1=E104-UART-OK", "+OK");
    case 4:
      return reset_module() && command_ok("AT", "+OK");
    default:
      return false;
  }
}

static uint8_t lower(uint8_t c) {
  return (c >= 'A' && c <= 'Z') ? c + ('a' - 'A') : c;
}

// `word` must be lower case. Matches any case, anywhere in the data.
static bool contains(const uint8_t *data, uint32_t len, const char *word) {
  for (uint32_t start = 0; start < len; start++) {
    uint32_t n = 0;
    while (word[n] != 0 && start + n < len && lower(data[start + n]) == (uint8_t)word[n]) {
      n++;
    }
    if (word[n] == 0) {
      return true;
    }
  }
  return false;
}

// A status message starts with "STA" after any line breaks or spaces. Matched
// loosely: the module's exact text differs from the manual's "STA:connect".
static bool is_status(const uint8_t *data, uint32_t len) {
  while (len > 0 && *data <= ' ') {
    data++;
    len--;
  }
  return len >= 3 && lower(data[0]) == 's' && lower(data[1]) == 't' && lower(data[2]) == 'a';
}

// One burst of bytes from the module: a connect/disconnect message, or data from
// the phone, which goes straight back. Only echo while linked; otherwise the
// module would parse the echo as a command.
static void handle_burst(const uint8_t *data, uint32_t len) {
  if (is_status(data, len)) {
    show(g_link.last_message, sizeof(g_link.last_message), data, len);
    if (contains(data, len, "disconnect")) {  // first: it contains "connect"
      g_link.linked = 0;
      g_link.disconnects++;
    } else if (contains(data, len, "connect")) {
      g_link.linked = 1;
      g_link.connects++;
    }
  } else if (g_link.linked) {
    show(g_link.last_data, sizeof(g_link.last_data), data, len);
    if (uart3_write(data, len)) {
      g_link.bursts_echoed++;
      g_link.bytes_echoed += len;
    } else {
      g_link.echo_failures++;
    }
  } else {
    g_link.stray_bytes += len;
    show(g_link.last_stray, sizeof(g_link.last_stray), data, len);
  }
}

int main() {
  g_line_test.supply_ok = configure_supply();
  start_timebase();

  RCC->AHB4ENR |= RCC_AHB4ENR_GPIOBEN | RCC_AHB4ENR_GPIOCEN;
  (void)RCC->AHB4ENR;
  output_pin(GPIOB, 10, true);  // status LED on, steady, while the test runs
  output_pin(GPIOC, 9, false);  // DAC muted (XSMT), not used here
  output_pin(GPIOC, 6, false);  // codecs held in shutdown, not used here

  uart3_line txd = uart3_probe_rx();
  uart3_line rts = uart3_probe_cts();
  g_line_test.txd_pulldown = txd.with_pulldown;
  g_line_test.txd_pullup   = txd.with_pullup;
  g_line_test.rts_pulldown = rts.with_pulldown;
  g_line_test.rts_pullup   = rts.with_pullup;

  uart3_init();
  delay_ms(e104_boot_ms);
  bool pass = run_basic_tests() && g_line_test.supply_ok;
  g_bt_done++;
  g_led_half_period_ms = pass ? 500 : 100;

  static uint8_t burst[burst_max];
  while (true) {
    uint32_t len = e104_collect(burst, burst_max, burst_gap_ms, burst_gap_ms);
    if (len > 0) {
      handle_burst(burst, len);
    }
    if (g_bt_request != 0 && !g_link.linked) {
      g_led_half_period_ms = 0;
      GPIOB->BSRR = 1UL << 10;
      pass = run_request(g_bt_request);
      g_bt_request = 0;
      g_bt_done++;
      g_led_half_period_ms = pass ? 500 : 100;
    }
  }
}
