// VisionX V1 - Module 4: TouchEdgeRing.
//
// A lock-free single-producer / single-consumer ring of timestamped touch
// edges. On the ESP32 the producer is GpioTouchInput's GPIO interrupt handler
// (one entry per CHANGE interrupt: the level it read and the millis() time)
// and the consumer is TouchManager::update() in the main loop.
//
//   producer (interrupt)           consumer (main loop)
//   push(level, ms)   -- slots --> pop(level, ms)
//   owns tail_, overflows_         owns head_; discardAll()
//
// head_ and tail_ are free-running counters (index = counter & mask): the
// ring holds tail_ - head_ entries. Each side writes only its own counter and
// reads the other's with acquire ordering; a slot is published by the
// release store of tail_ after it is written, and released for reuse by the
// release store of head_ after it is read. No lock, no interrupt masking, no
// heap. A full ring drops the new edge and counts it in overflows(): the
// consumer then knows that the log no longer describes everything that
// happened (TouchManager resynchronizes and the waiting tap sequence is
// cancelled).
//
// push() is forced inline so that an IRAM_ATTR interrupt handler that calls
// it keeps all of its code in IRAM. The std::atomic loads and stores of a
// 32-bit value are single aligned load/store instructions (plus barriers) on
// the ESP32-S3 and on the host: no library call.
//
// Pure C++11 (std::atomic), host-testable. Capacity: a power of two
// (config::kTouchEdgeRing on the device).
#pragma once

#include <stddef.h>
#include <stdint.h>

#include <atomic>

namespace visionx {

template <uint32_t Capacity>
class TouchEdgeRing {
  static_assert(Capacity >= 2 && Capacity <= 0x80000000u && (Capacity & (Capacity - 1)) == 0,
                "TouchEdgeRing capacity must be a power of two");

 public:
  static constexpr uint32_t kCapacity = Capacity;

  TouchEdgeRing() : head_(0), tail_(0), overflows_(0) {
    for (uint32_t i = 0; i < Capacity; ++i) {
      slots_[i].timestampMs = 0;
      slots_[i].levelHigh = false;
    }
  }

  TouchEdgeRing(const TouchEdgeRing&) = delete;
  TouchEdgeRing& operator=(const TouchEdgeRing&) = delete;

  // ---- producer only (the interrupt handler) ----
  // Appends one edge. False (and overflows() + 1, saturating) when full.
  inline __attribute__((always_inline)) bool push(bool levelHigh, uint32_t timestampMs) {
    const uint32_t tail = tail_.load(std::memory_order_relaxed);
    const uint32_t head = head_.load(std::memory_order_acquire);
    if (tail - head >= Capacity) {
      const uint32_t n = overflows_.load(std::memory_order_relaxed);
      if (n != UINT32_MAX) {
        overflows_.store(n + 1, std::memory_order_release);
      }
      return false;
    }
    Slot& slot = slots_[tail & (Capacity - 1)];
    slot.timestampMs = timestampMs;
    slot.levelHigh = levelHigh;
    tail_.store(tail + 1, std::memory_order_release);
    return true;
  }

  // ---- consumer only (the main loop) ----
  // Moves the oldest edge into levelHigh / timestampMs and returns true, or
  // returns false (arguments unchanged) when the ring is empty.
  bool pop(bool& levelHigh, uint32_t& timestampMs) {
    const uint32_t head = head_.load(std::memory_order_relaxed);
    const uint32_t tail = tail_.load(std::memory_order_acquire);
    if (head == tail) {
      return false;
    }
    const Slot& slot = slots_[head & (Capacity - 1)];
    levelHigh = slot.levelHigh;
    timestampMs = slot.timestampMs;
    head_.store(head + 1, std::memory_order_release);
    return true;
  }

  // Drops every edge recorded so far (the consumer's head jumps to the
  // producer's tail). Edges pushed afterwards are kept.
  void discardAll() {
    head_.store(tail_.load(std::memory_order_acquire), std::memory_order_release);
  }

  // ---- either side ----
  uint32_t size() const {
    return tail_.load(std::memory_order_acquire) - head_.load(std::memory_order_acquire);
  }
  // Edges dropped because the ring was full, since construction (saturating).
  uint32_t overflows() const { return overflows_.load(std::memory_order_acquire); }

 private:
  struct Slot {
    uint32_t timestampMs;
    bool levelHigh;
  };

  std::atomic<uint32_t> head_;       // written by the consumer only
  std::atomic<uint32_t> tail_;       // written by the producer only
  std::atomic<uint32_t> overflows_;  // written by the producer only
  Slot slots_[Capacity];
};

template <uint32_t Capacity>
constexpr uint32_t TouchEdgeRing<Capacity>::kCapacity;

}  // namespace visionx
