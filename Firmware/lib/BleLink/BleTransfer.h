#pragma once
// VisionX V1 - Module 24d: moving BleFraming frames through the link (pure C++11).
//
// Outbound (worker task): sendFramedMessage() sends a message frame by frame
// and tries each frame up to `attempts` times. When a frame still fails, the
// rest of the message is not sent: a receiver never gets a continuation after
// a gap. The receiver drops the partial message when the next message's START
// arrives (or, on the firmware side, after a timeout).
//
// Inbound: the Bluetooth task copies each written frame into a queue with
// InboundWriter, without waiting. A frame that does not fit (queue full, or
// an invalid length) is dropped and counted. Every queued frame carries the
// drop count at the time it was queued, so InboundReader (worker task) sees
// exactly where frames went missing and abandons the partial message there,
// before it could be completed from the frames around the gap. The fragment
// index (BleFraming) catches the same gaps; the drop count also catches a
// lost last frame and lets the worker answer at once.

#include <stddef.h>
#include <stdint.h>

#include <atomic>

#include "BleFraming.h"

namespace visionx {
namespace ble {

// ---- Outbound ----

class IFrameSink {
 public:
  virtual ~IFrameSink() {}
  virtual bool linkUp() = 0;
  // One attempt; true when the Bluetooth stack accepted the frame.
  virtual bool sendFrame(const uint8_t* frame, size_t length) = 0;
  virtual void afterFailedAttempt() = 0;  // e.g. wait for the stack to drain
  virtual void betweenFrames() = 0;
};

enum class SendResult : uint8_t {
  Sent,         // every frame accepted
  FrameFailed,  // frame `failedFrame` failed every attempt; later frames not sent
  LinkDown,     // the link ended; later frames not sent
  Invalid,      // empty message, or no frame could be built
};

struct SendReport {
  SendResult result;
  size_t frames;        // frames in the message
  size_t framesSent;    // frames accepted (0..frames)
  size_t failedFrame;   // index of the frame that failed (FrameFailed only)
};

// frame/frameCapacity: scratch for one frame (at least maxFrame bytes).
SendReport sendFramedMessage(const uint8_t* message, size_t length, size_t maxFrame,
                             uint8_t counter, int attempts, uint8_t* frame, size_t frameCapacity,
                             IFrameSink& sink);

// ---- Inbound ----

struct InboundFrame {
  uint16_t length;
  uint32_t dropsBefore;  // frames dropped before this one was queued
  uint8_t data[kMaxFrame];
};

class IInboundQueue {
 public:
  virtual ~IInboundQueue() {}
  virtual bool tryPush(const InboundFrame& frame) = 0;  // must not block
};

// Bluetooth task. One writer, one task. dropped() may be read from any task:
// the count is a lock-free atomic (never torn, never blocks the callback).
class InboundWriter {
 public:
  InboundWriter();
  // Queues a copy of the frame (the scratch copy is wiped afterwards: frames
  // can hold the pairing code). False, and the drop counted, if it was not
  // queued.
  bool write(const uint8_t* data, size_t length, IInboundQueue& queue);
  uint32_t dropped() const { return dropped_.load(std::memory_order_relaxed); }

 private:
  InboundFrame scratch_;
  std::atomic<uint32_t> dropped_;  // read by other tasks
};

struct InboundResult {
  bool framesLost;  // frames were dropped just before this one (partial abandoned)
  FeedResult fed;   // this frame's result, after that
};

// Worker task.
class InboundReader {
 public:
  InboundReader(uint8_t* buffer, size_t capacity);
  InboundResult take(const InboundFrame& frame);
  // The queue is empty: true (and the partial abandoned) when frames were
  // dropped after the last frame taken.
  bool checkIdle(uint32_t droppedNow);
  // Link ended: forget the message; drops so far are not reported later.
  void reset(uint32_t droppedNow);
  Reassembler& reassembler() { return reassembler_; }

 private:
  bool newDrops(uint32_t dropped);

  Reassembler reassembler_;
  uint32_t seenDrops_;
};

// The Bluetooth callback must not wait on a lock: a 32-bit atomic has to be
// lock-free on every target (it is on the ESP32-S3 and on the host).
static_assert(ATOMIC_INT_LOCK_FREE == 2 && sizeof(unsigned int) == sizeof(uint32_t),
              "InboundWriter needs a lock-free 32-bit atomic");

}  // namespace ble
}  // namespace visionx
