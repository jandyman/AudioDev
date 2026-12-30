// framing.h — messages over a byte stream (Python_STM32/docs/control_protocol.md)
//
//   0x00  COBS( id, payload…, CRC-16 low, CRC-16 high )  0x00
//
// COBS rewrites the content so that it contains no zero byte. A zero therefore always
// marks a frame boundary, and a receiver that joins midway, loses bytes or sees text
// from the radio module recovers at the next one.
//
// No hardware access. The same format is implemented in Swift in the app.

#pragma once

#include <stdint.h>

constexpr uint32_t message_payload_max = 64;
constexpr uint32_t message_frame_max   = message_payload_max + 6;  // id, CRC, COBS, zeros

// CRC-16/CCITT-FALSE: polynomial 0x1021, start 0xFFFF. "123456789" gives 0x29B1.
inline uint16_t message_crc(const uint8_t *data, uint32_t len) {
  uint16_t crc = 0xFFFF;
  for (uint32_t i = 0; i < len; i++) {
    crc ^= (uint16_t)(data[i] << 8);
    for (int bit = 0; bit < 8; bit++) {
      crc = (uint16_t)((crc & 0x8000) ? (crc << 1) ^ 0x1021 : crc << 1);
    }
  }
  return crc;
}

// Returns the frame length; `frame` needs message_frame_max bytes. 0 if too long.
inline uint32_t message_encode(uint8_t id, const uint8_t *payload, uint32_t len,
                               uint8_t *frame) {
  if (len > message_payload_max) {
    return 0;
  }
  uint8_t body[message_payload_max + 3];
  body[0] = id;
  for (uint32_t i = 0; i < len; i++) {
    body[1 + i] = payload[i];
  }
  uint16_t crc  = message_crc(body, 1 + len);
  body[1 + len] = (uint8_t)crc;
  body[2 + len] = (uint8_t)(crc >> 8);

  uint32_t out  = 0;
  frame[out++]  = 0;
  uint32_t mark = out++;  // where the distance to the next zero goes
  for (uint32_t i = 0; i < len + 3; i++) {
    if (body[i] == 0) {
      frame[mark] = (uint8_t)(out - mark);
      mark = out++;
    } else {
      frame[out++] = body[i];
    }
  }
  frame[mark]  = (uint8_t)(out - mark);
  frame[out++] = 0;
  return out;
}

// Feed it bytes one at a time.
class message_decoder {
 public:
  // True when `byte` completes a good message; read it from id, payload and length.
  bool feed(uint8_t byte) {
    if (byte != 0) {
      if (count_ < sizeof(raw_)) {
        raw_[count_] = byte;
      }
      count_ += count_ <= sizeof(raw_);  // stops one past the end: marks overflow
      return false;
    }
    uint32_t n = count_;
    count_ = 0;
    if (n == 0) {
      return false;                      // back-to-back zeros
    }
    if (n <= sizeof(raw_) && unpack(n)) {
      return true;
    }
    rejected++;
    return false;
  }

  uint8_t id = 0;
  uint8_t payload[message_payload_max] = {};
  uint32_t length   = 0;
  uint32_t rejected = 0;                 // damaged frames and stray text

 private:
  bool unpack(uint32_t n) {
    uint8_t body[message_payload_max + 4];
    uint32_t len = 0;
    uint32_t i   = 0;
    while (i < n) {
      uint32_t next = i + raw_[i];
      if (next > n) {
        return false;
      }
      for (i++; i < next; i++) {
        body[len++] = raw_[i];
      }
      if (i < n) {
        body[len++] = 0;
      }
    }
    if (len < 3 || message_crc(body, len - 2) != (body[len - 2] | (body[len - 1] << 8))) {
      return false;
    }
    id     = body[0];
    length = len - 3;
    for (uint32_t k = 0; k < length; k++) {
      payload[k] = body[1 + k];
    }
    return true;
  }

  uint8_t raw_[message_payload_max + 4] = {};
  uint32_t count_ = 0;
};
