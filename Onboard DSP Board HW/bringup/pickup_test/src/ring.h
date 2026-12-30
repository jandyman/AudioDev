// ring.h — byte queue between an interrupt and the background, one writer, one reader

#pragma once

#include <atomic>
#include <stdint.h>

template <uint32_t size>    // a power of two
class ring {
  static_assert((size & (size - 1)) == 0, "size must be a power of two");

 public:
  uint32_t used() const {
    return head_.load(std::memory_order_acquire) - tail_.load(std::memory_order_acquire);
  }
  uint32_t space() const { return size - used(); }

  bool push(uint8_t byte) {  // writer only
    uint32_t head = head_.load(std::memory_order_relaxed);
    if (space() == 0) {
      return false;
    }
    data_[head & (size - 1)] = byte;
    head_.store(head + 1, std::memory_order_release);
    return true;
  }

  bool pop(uint8_t &byte) {  // reader only
    uint32_t tail = tail_.load(std::memory_order_relaxed);
    if (used() == 0) {
      return false;
    }
    byte = data_[tail & (size - 1)];
    tail_.store(tail + 1, std::memory_order_release);
    return true;
  }

 private:
  uint8_t data_[size] = {};
  std::atomic<uint32_t> head_{0};  // total written; wraps harmlessly
  std::atomic<uint32_t> tail_{0};  // total read
};
