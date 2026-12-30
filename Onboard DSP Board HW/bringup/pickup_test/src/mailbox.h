// mailbox.h — one-item handoff between the background and the audio interrupt
//
// The writer fills the item and raises a flag; the reader copies it and lowers the
// flag. Neither side touches the item while the other owns it, so nothing needs
// interrupts disabled. Neither side ever waits: if the mailbox is still full, post()
// returns false and the writer tries again later.
//
// One writer and one reader only. Both run on the same core, so the atomics cost
// nothing at run time; they stop the compiler moving the copy across the flag.

#pragma once

#include <atomic>

template <typename T>
class mailbox {
 public:
  bool post(const T &item) {
    if (full_.load(std::memory_order_acquire)) {
      return false;
    }
    item_ = item;
    full_.store(true, std::memory_order_release);
    return true;
  }

  bool take(T &item) {
    if (!full_.load(std::memory_order_acquire)) {
      return false;
    }
    item = item_;
    full_.store(false, std::memory_order_release);
    return true;
  }

 private:
  T item_{};
  std::atomic<bool> full_{false};
};
