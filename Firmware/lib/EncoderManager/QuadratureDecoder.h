// VisionX V1 - Module 3: pure quadrature and detent decoder.
//
// Hardware-independent C++11: no Arduino, GPIO, FreeRTOS, ESP32 or interrupt
// code, so it can be driven directly by a host unit test. EncoderManager feeds
// it CLK/DT samples from its interrupt handler and serializes every call with a
// spinlock; this class does no synchronization of its own.
//
// A sample is the 2-bit quadrature state (CLK << 1) | DT. With the pull-ups,
// a KY-040 rests in a detent at 11 (both contacts open). One detent is one full
// quadrature cycle (4 transitions) from rest state to rest state.
#pragma once

#include <stdint.h>

namespace visionx {

class QuadratureDecoder {
 private:
  // Defined before its first use: transitionDirection() needs it in case
  // labels, i.e. in constant expressions.
  static constexpr uint8_t transitionCode(uint8_t from, uint8_t to) {
    return static_cast<uint8_t>(((from & 0x3) << 2) | (to & 0x3));
  }

 public:
  // The four quadrature states, written as (CLK, DT).
  static constexpr uint8_t kState00 = 0x0;
  static constexpr uint8_t kState01 = 0x1;  // CLK low, DT high
  static constexpr uint8_t kState10 = 0x2;  // CLK high, DT low
  static constexpr uint8_t kState11 = 0x3;
  static constexpr uint8_t kRestState = kState11;

  // Net transitions needed, on arrival at the rest state, to count one detent:
  // half of the 4 transitions in a cycle.
  static constexpr int8_t kDetentThreshold = 2;
  // Bound for the transition sum between rest states.
  static constexpr int8_t kMaxTransitionSum = 8;
  // Bound for detents not yet taken. Further detents in the same direction are
  // discarded until takeDetents() is called.
  static constexpr int32_t kMaxPendingDetents = 1000;

  QuadratureDecoder() : state_(kRestState), transitionSum_(0), pendingDetents_(0) {}

  // Starts from `state` (low 2 bits used) with no partial or pending rotation.
  void reset(uint8_t state) {
    state_ = static_cast<uint8_t>(state & 0x3);
    transitionSum_ = 0;
    pendingDetents_ = 0;
  }

  // The direction of one transition between two samples (low 2 bits used):
  //   +1  one step of 11 -> 01 -> 00 -> 10 -> 11 (CLK changes before DT)
  //   -1  one step of the reverse sequence
  //    0  unchanged, or both bits changed at once (invalid; direction unknown)
  static int8_t transitionDirection(uint8_t from, uint8_t to) {
    switch (transitionCode(from, to)) {
      case transitionCode(kState11, kState01):
      case transitionCode(kState01, kState00):
      case transitionCode(kState00, kState10):
      case transitionCode(kState10, kState11):
        return 1;
      case transitionCode(kState01, kState11):
      case transitionCode(kState00, kState01):
      case transitionCode(kState10, kState00):
      case transitionCode(kState11, kState10):
        return -1;
      default:
        return 0;
    }
  }

  // Feeds one sample (low 2 bits used); constant time, no loops.
  // 1. The transition's direction is added to the sum (bounded to
  //    +/-kMaxTransitionSum), and the sample becomes the current state, also
  //    after an invalid jump, so decoding continues from what the pins show.
  // 2. If the sample is the rest state: a sum of +kDetentThreshold or more
  //    counts one detent in the + direction, -kDetentThreshold or less one in
  //    the - direction (each only while pendingDetents() is within its bound),
  //    and the sum is reset to 0.
  // So bounce or a partial turn that returns to the rest state counts nothing,
  // a single transition never counts, and a cycle still counts when up to two
  // of its transitions were missed or were invalid jumps, as long as at least
  // two net transitions in one direction were seen before reaching the rest
  // state. With fewer, that detent is lost.
  void onState(uint8_t sample) {
    const uint8_t state = static_cast<uint8_t>(sample & 0x3);
    int sum = transitionSum_ + transitionDirection(state_, state);
    state_ = state;
    if (sum > kMaxTransitionSum) {
      sum = kMaxTransitionSum;
    } else if (sum < -kMaxTransitionSum) {
      sum = -kMaxTransitionSum;
    }

    if (state == kRestState) {
      if (sum >= kDetentThreshold && pendingDetents_ < kMaxPendingDetents) {
        ++pendingDetents_;
      } else if (sum <= -kDetentThreshold && pendingDetents_ > -kMaxPendingDetents) {
        --pendingDetents_;
      }
      sum = 0;
    }
    transitionSum_ = static_cast<int8_t>(sum);
  }

  // Returns the detents counted since the previous call and clears them.
  // Positive = the + direction above; |result| <= kMaxPendingDetents.
  int32_t takeDetents() {
    const int32_t detents = pendingDetents_;
    pendingDetents_ = 0;
    return detents;
  }

  // For tests and diagnostics.
  uint8_t state() const { return state_; }
  int32_t pendingDetents() const { return pendingDetents_; }

 private:
  uint8_t state_;           // last sample, 0..3
  int8_t transitionSum_;    // within +/-kMaxTransitionSum
  int32_t pendingDetents_;  // within +/-kMaxPendingDetents
};

}  // namespace visionx
