// VisionX V1 - Module 3: EncoderManager.
//
// Turns the KY-040 rotary encoder (CLK, DT, SW; pins from include/config.h)
// into debounced application events: rotation by whole detents, button pressed,
// button released. It does not decide what the events mean (that is the
// controller's job) and has no click, long-press or navigation logic.
//
//   KY-040 -> interrupt handler (pin reads) -> QuadratureDecoder (pure logic)
//          -> update(): position, button debounce, event queue -> controller
//
// Rotation: an interrupt on every CLK/DT edge samples both pins and passes the
// sample to the active manager's QuadratureDecoder under a spinlock. update()
// takes the counted detents, updates position() and queues at most one
// Rotation event. Button: polled and debounced in update(); no interrupt, no
// delay.
//
// One manager is active at a time (the device has one encoder): begin() makes
// this object the one the interrupt handler feeds.
//
// Fixed memory, no heap, no String, no Serial output. Call every public method
// from the main loop; only the private interrupt handler runs elsewhere. The
// implementation (EncoderManager.cpp) is built for the ESP32 target only.
#pragma once

#include <stddef.h>
#include <stdint.h>

#include "QuadratureDecoder.h"

namespace visionx {

enum class EncoderEventType : uint8_t {
  Rotation,        // `delta` holds the net number of detents
  ButtonPressed,   // debounced press
  ButtonReleased,  // debounced release
};

struct EncoderEvent {
  EncoderEventType type;
  // Rotation: net detents collected by one update(), never 0.
  // Positive = clockwise as seen from the shaft (assumed; see README).
  // Button events: always 0.
  int32_t delta;
  // The nowMs of the update() that produced the event. For buttons, that is
  // the update() at which the new level had been stable for the debounce
  // interval.
  uint32_t timestampMs;
};

class EncoderManager {
 public:
  static constexpr size_t kEventQueueCapacity = 16;
  // Initial software debounce for the push button, not a measured property of
  // the switch.
  static constexpr uint32_t kButtonDebounceMs = 25;

  // Before begin(): no pins are configured, update() does nothing,
  // buttonPressed() is false, position() is 0 and the queue is empty.
  EncoderManager();
  // Stops the interrupt handler from using this object, then detaches the
  // CLK/DT interrupts if this object attached them.
  ~EncoderManager();

  // The interrupt handler refers to this object: no copies.
  EncoderManager(const EncoderManager&) = delete;
  EncoderManager& operator=(const EncoderManager&) = delete;

  // (Re)initializes: stops the handler from using this object and detaches the
  // interrupts if attached; configures CLK, DT and SW as inputs with pull-ups;
  // resets the decoder to the current CLK/DT levels and makes this object the
  // active manager; takes the current button level as the debounced state (no
  // event); sets position() to 0; empties the queue; attaches CHANGE interrupts
  // on CLK and DT. May be called again; it never attaches twice. Queued events
  // are discarded; droppedEventCount() is kept. A passive encoder cannot be
  // detected, so there is no success result.
  void begin();

  // Main-loop processing: takes the detents counted since the previous call,
  // adds them to position() and queues one Rotation event if their net sum is
  // non-zero; then debounces the button. Does nothing before begin(). Never
  // blocks.
  void update(uint32_t nowMs);

  // Moves the oldest queued event into `event` and returns true, or returns
  // false and leaves `event` unchanged if the queue is empty. Drain the queue
  // every loop: when it is full, new events are dropped (droppedEventCount()).
  bool popEvent(EncoderEvent& event);

  // Current debounced button state (true = pressed). False before begin().
  bool buttonPressed() const;

  // Net detents since begin(), saturating at INT32_MIN / INT32_MAX. Updated
  // even when the Rotation event could not be queued.
  int32_t position() const;

  // Events dropped because the queue was full, since construction; saturates
  // at UINT32_MAX. Not reset by begin().
  uint32_t droppedEventCount() const;

  // Read-only: the raw (undebounced) button level that the latest update()
  // sampled (true = pressed). False before begin(). Changes nothing;
  // debouncing and events are unaffected. Only sampled levels are known: a
  // press and release entirely between two update() calls is not seen.
  bool buttonRawPressed() const;

 private:
  static void handleEdge();  // interrupt handler for CLK and DT edges
  void deactivate();         // stop the handler from using this object
  void pushEvent(EncoderEventType type, int32_t delta, uint32_t timestampMs);
  void detachInterrupts();

  // Shared with the interrupt handler; every access is inside the spinlock in
  // EncoderManager.cpp.
  QuadratureDecoder decoder_;

  // Main-loop state.
  bool initialized_;
  bool interruptsAttached_;
  int32_t position_;
  bool buttonStable_;           // debounced level: true = pressed
  bool buttonRaw_;              // last raw level: true = pressed
  uint32_t buttonRawChangeMs_;  // update() time of the last raw change
  bool buttonEventsArmed_;      // false while a press held since begin() lasts

  // Event queue: fixed FIFO ring, main loop only.
  EncoderEvent queue_[kEventQueueCapacity];
  size_t queueHead_;   // index of the oldest event, < kEventQueueCapacity
  size_t queueCount_;  // number of queued events, <= kEventQueueCapacity
  uint32_t droppedEvents_;
};

}  // namespace visionx
