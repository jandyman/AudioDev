// Interface.swift — the messages exchanged with the pickup_test firmware
//
// Must match pickup_test/src/interface.h exactly. Any change there or here needs a new
// UUID in both (run `uuidgen` in Terminal).

import Foundation

enum Interface {
  static let uuid = UUID(uuidString: "4C79F503-420A-479D-84FA-46E208599572")!

  // App to board
  static let identify = Message(id: 0x01, payload: [])
  static func sendReports(seconds: UInt16) -> Message {
    Message(id: 0x02, payload: [UInt8(seconds & 0xFF), UInt8(seconds >> 8)])
  }

  // Board to app
  static let identityID: UInt8 = 0x81
  static let reportID: UInt8   = 0x90

  static func identity(_ payload: [UInt8]) -> UUID? {
    guard payload.count == 16 else {
      return nil
    }
    return payload.withUnsafeBytes { UUID(uuid: $0.loadUnaligned(as: uuid_t.self)) }
  }
}

struct Report: Equatable {
  var sequence: UInt8
  var blend: Double         // 0 bridge alone – 1 neck alone
  var tone: Double          // 0 anticlockwise – 1 clockwise
  var cutoffHz: Int
  var neck: [Double]        // peak level by string, 1 = converter full scale,
  var bridge: [Double]      // before blend and gain
  var output: Double
  var clippedSamples: Int
  var batteryVolts: Double

  init?(payload: [UInt8]) {
    guard payload.count == 29 else {
      return nil
    }
    func word(_ offset: Int) -> Int {
      Int(payload[offset]) | Int(payload[offset + 1]) << 8
    }
    func fraction(_ offset: Int) -> Double {
      Double(word(offset)) / 65535
    }
    sequence       = payload[0]
    blend          = fraction(1)
    tone           = fraction(3)
    cutoffHz       = word(5)
    neck           = (0..<4).map { fraction(7 + 2 * $0) }
    bridge         = (4..<8).map { fraction(7 + 2 * $0) }
    output         = fraction(23)
    clippedSamples = word(25)
    batteryVolts   = Double(word(27)) / 1000
  }
}
