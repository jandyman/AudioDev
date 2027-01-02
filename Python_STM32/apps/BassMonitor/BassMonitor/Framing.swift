// Framing.swift — messages over a byte stream (Python_STM32/docs/control_protocol.md)
//
//   0x00  COBS( id, payload…, CRC-16 low, CRC-16 high )  0x00
//
// The firmware's half is firmware/onboard/framing.h.

import Foundation

struct Message: Equatable {
  var id: UInt8
  var payload: [UInt8]
}

enum Framing {
  static let maxPayload = 64

  // CRC-16/CCITT-FALSE. "123456789" gives 0x29B1.
  static func crc(_ bytes: ArraySlice<UInt8>) -> UInt16 {
    var crc: UInt16 = 0xFFFF
    for byte in bytes {
      crc ^= UInt16(byte) << 8
      for _ in 0..<8 {
        crc = (crc & 0x8000) != 0 ? (crc << 1) ^ 0x1021 : crc << 1
      }
    }
    return crc
  }

  static func encode(_ message: Message) -> Data {
    var body = [message.id] + message.payload
    let check = crc(body[...])
    body.append(UInt8(check & 0xFF))
    body.append(UInt8(check >> 8))

    var frame: [UInt8] = [0, 0]  // the leading zero, then the first distance
    var mark = 1                 // where the distance to the next zero goes
    for byte in body {
      if byte == 0 {
        frame[mark] = UInt8(frame.count - mark)
        mark = frame.count
      }
      frame.append(byte)         // for a zero, a placeholder for the next distance
    }
    frame[mark] = UInt8(frame.count - mark)
    frame.append(0)
    return Data(frame)
  }
}

// Bluetooth may split or join frames, so this takes one byte at a time.
struct MessageDecoder {
  private var raw: [UInt8] = []
  private(set) var rejected = 0  // damaged frames and stray text

  mutating func feed(_ byte: UInt8) -> Message? {
    if byte != 0 {
      if raw.count <= Framing.maxPayload + 4 {  // one too many marks an overlong frame
        raw.append(byte)
      }
      return nil
    }
    defer { raw.removeAll(keepingCapacity: true) }
    if raw.isEmpty {
      return nil
    }
    let message = unpack()
    if message == nil {
      rejected += 1
    }
    return message
  }

  private func unpack() -> Message? {
    guard raw.count <= Framing.maxPayload + 4 else {
      return nil
    }
    var body: [UInt8] = []
    var i = 0
    while i < raw.count {
      let next = i + Int(raw[i])
      guard next <= raw.count else {
        return nil
      }
      body += raw[(i + 1)..<next]
      if next < raw.count {
        body.append(0)
      }
      i = next
    }
    guard body.count >= 3 else {
      return nil
    }
    let end      = body.count - 2
    let received = UInt16(body[end]) | UInt16(body[end + 1]) << 8
    guard Framing.crc(body[..<end]) == received else {
      return nil
    }
    return Message(id: body[0], payload: Array(body[1..<end]))
  }
}
