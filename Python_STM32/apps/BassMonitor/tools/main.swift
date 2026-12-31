// main.swift — checks the app's half of the protocol against the firmware's examples
//
// In Terminal, from the BassMonitor project folder (one line):
//   swiftc -o /tmp/protocol_check tools/main.swift BassMonitor/Framing.swift
//     BassMonitor/Interface.swift BassMonitor/Meter.swift && /tmp/protocol_check

import Foundation

var failures = 0

func check(_ ok: Bool, _ what: String) {
  print(ok ? "ok    " + what : "FAIL  " + what)
  failures += ok ? 0 : 1
}

func hex(_ data: Data) -> String {
  data.map { String(format: "%02X", $0) }.joined()
}

func bytes(_ hex: String) -> [UInt8] {
  stride(from: 0, to: hex.count, by: 2).map { i in
    let start = hex.index(hex.startIndex, offsetBy: i)
    return UInt8(hex[start..<hex.index(start, offsetBy: 2)], radix: 16)!
  }
}

func decode(_ stream: [UInt8]) -> [Message] {
  var decoder = MessageDecoder()
  return stream.compactMap { decoder.feed($0) }
}

// The examples in Python_STM32/docs/control_protocol.md
check(Framing.crc(Array("123456789".utf8)[...]) == 0x29B1, "CRC check value")
check(hex(Framing.encode(Interface.identify)) == "000401D1F100", "identify")
check(hex(Framing.encode(Interface.sendReports(seconds: 600))) == "0006025802A80500", "send_report, 600 s")
check(hex(Framing.encode(Interface.sendReports(seconds: 0))) == "0002020103FCA200", "send_report, stop")

let identity = bytes("0014814C79F503420A479D84FA46E208599572D46B00")
let answer   = decode(Array("STA:connected\r\n".utf8) + identity)
check(answer.count == 1 && answer[0].id == Interface.identityID &&
      Interface.identity(answer[0].payload) == Interface.uuid, "identity, after the module's own text")

let example = bytes("00059007FFFF0480B80B010201010B01E803D0073075FFFF050339300105320F3F5700")
let report  = decode(example).first.flatMap { Report(payload: $0.payload) }
check(report?.sequence == 7 && report?.blend == 1 && report?.cutoffHz == 3000, "report: controls")
check(report?.neck == [0, 1, 256, 1000].map { $0 / 65535 } &&
      report?.bridge == [2000, 30000, 65535, 5].map { $0 / 65535 }, "report: strings")
check(report?.output == 12345 / 65535 && report?.clippedSamples == 0 &&
      report?.batteryVolts == 3.89, "report: output, clipping, battery")

var roundTrip = true
for n in 0..<5000 {
  let payload = (0..<(n % 65)).map { _ in Bool.random() ? 0 : UInt8.random(in: 0...255) }
  let message = Message(id: UInt8(n & 0xFF), payload: payload)
  var frame   = Array(Framing.encode(message))
  roundTrip = roundTrip && decode(frame) == [message] && !frame.dropFirst().dropLast().contains(0)
  frame[Int.random(in: 1..<(frame.count - 1))] ^= UInt8.random(in: 1...255)
  roundTrip = roundTrip && !decode(frame).contains(message)
}
check(roundTrip, "5,000 random messages; damaged ones rejected")
var junk = MessageDecoder()
for _ in 0..<200_000 { _ = junk.feed(UInt8.random(in: 0...255)) }
check(true, "random bytes don't crash it")

let t = Date()
var meter = Meter()
meter.update(amplitude: 1, at: t)
let fall = Meter.fallPerSecond, hold = Meter.holdSeconds
check(meter.level(at: t) == 0 && abs(meter.level(at: t + 1) + fall) < 1e-4 &&
      meter.peak(at: t + hold) == 0 && abs(meter.peak(at: t + hold + 1) + fall) < 1e-4 &&
      meter.level(at: t + 100) == Meter.floor, "meter falls steadily; peak holds, then falls")
meter.update(amplitude: 0.5, at: t + 0.1)
check(abs(meter.level(at: t + 0.1) + 0.1 * fall) < 1e-4, "a lower report doesn't pull the meter down")

print("\(failures) failure(s)")
exit(failures == 0 ? 0 : 1)
