// VisionX V1 - Module 4: TouchManager.
//
// Turns the TTP223 touch sensor output into a stable touched/released state and
// a queue of TouchDown / TouchUp events. Gestures (taps, 1 s hold) are
// TouchGesture's job (Module 5), which consumes this interface.
//
//   TTP223 SIG -> ITouchInput (GpioTouchInput on the ESP32: edge interrupt
//              -> TouchEdgeRing) -> TouchManager -> isTouched(), popEvent()
//              -> TouchGesture
//
// update() first replays the input's edge log (level changes timestamped by
// the interrupt), debouncing from those timestamps, then samples the level
// once as a fallback and safety net (inputs without a log, an edge the log
// missed). So a stalled main loop no longer stretches taps or gaps. If the log
// overflowed, the logged edges are discarded and the state resynchronizes to
// the sampled level without an event (counted in edgeOverflows, which makes
// TouchGesture cancel a waiting tap sequence). No delay, no heap, no Serial
// output. Pure C++11 with no Arduino dependency, so it can be tested on the
// host with a fake ITouchInput. Call every method from the main loop.
#pragma once

#include <stddef.h>
#include <stdint.h>

#include "TouchInput.h"
#include "config.h"

namespace visionx {

enum class TouchEventType : uint8_t {
  TouchDown,  // stable transition to touched
  TouchUp,    // stable transition to released
};

struct TouchEvent {
  TouchEventType type;
  // When the new level began: its edge time from the input's edge log, else
  // the nowMs of the update() that first sampled it (never later than that
  // update's nowMs). The event is queued only once that level has stayed
  // unchanged for the stability time.
  uint32_t timestampMs;
};

enum class TouchState : uint8_t {
  NotInitialized,  // begin() not called yet
  Ready,           // input configured; update() samples it
  InitFailed,      // the last begin() failed; update() does nothing
};

enum class TouchError : uint8_t {
  None,
  NoInput,                // constructed without an ITouchInput
  InputConfigFailed,      // ITouchInput::configure() returned false
  UnsupportedOutputMode,  // config says the sensor is in toggle mode
  InvalidConfiguration,   // out-of-range polarity or mode value in config.h
};

struct TouchStatus {
  TouchState state;
  TouchError lastError;  // cause of the last failed begin(); None after a success
  // True while config.h leaves the value Unverified and the module's
  // provisional default (TTP223 factory setting) is in use.
  bool polarityProvisional;
  bool outputModeProvisional;
  uint32_t droppedEvents;     // events dropped because the queue was full
  uint32_t rejectedGlitches;  // level changes that reverted before becoming stable
  // Times the input's edge log was found to have overflowed (edges lost). Each
  // time, the logged edges were discarded and the state resynchronized to the
  // sampled level without an event; TouchGesture cancels a waiting tap
  // sequence when this grows.
  uint32_t edgeOverflows;
  uint32_t edgesReplayed;  // logged edges processed (diagnostics; saturating)
};

class TouchManager {
 public:
  // Large enough for every event one update() can produce from a full edge
  // log (one per logged edge, plus one from the sample), so a full log never
  // overflows the queue while TouchGesture drains it every loop.
  static constexpr size_t kEventQueueCapacity = config::kTouchEdgeRing + 2;
  // Logged edges processed per update() at most (the log's capacity).
  static constexpr uint32_t kMaxEdgesPerUpdate = config::kTouchEdgeRing;
  // Default stability time: a new level must stay unchanged this long before it
  // is accepted. A software starting value, not a measured property.
  static constexpr uint32_t kDefaultStableMs = 20;

  // `input` may be null (begin() then fails with NoInput). It is not owned and
  // must outlive this object. stableMs = 0 accepts a new level in the update()
  // that first sees it.
  explicit TouchManager(ITouchInput* input, uint32_t stableMs = kDefaultStableMs);

  // (Re)initializes: resolves polarity and output mode from config.h,
  // configures the input, takes the current level as the stable state without
  // an event, and empties the queue. Returns None on success, otherwise the
  // cause (also in status().lastError); after a failure the state is
  // InitFailed and update() does nothing. May be called again at any time.
  // Edges logged before the call are discarded. The counters are kept.
  TouchError begin();

  // Replays the input's logged edges (oldest first, each at its own time,
  // at most kMaxEdgesPerUpdate), then samples the input once; whenever a new
  // level has been stable for the stability time, updates isTouched() and
  // queues one event. After an edge-log overflow it resynchronizes instead
  // (see the file comment). Does nothing unless the state is Ready. Never
  // blocks.
  void update(uint32_t nowMs);

  // Current stable state (true = touched). False unless Ready.
  bool isTouched() const;

  // Moves the oldest event into `event` and returns true, or returns false and
  // leaves `event` unchanged if the queue is empty. Drain it every loop: when
  // it is full, new events are dropped.
  bool popEvent(TouchEvent& event);

  TouchStatus status() const;

 private:
  void pushEvent(TouchEventType type, uint32_t timestampMs);
  // A logged edge: the level `touched` began at time t (clamped into
  // [time of the pending change, nowMs]).
  void observeEdge(bool touched, uint32_t t, uint32_t nowMs);
  // The raw level changed to `touched` at time t.
  void applyChange(bool touched, uint32_t t);
  // Accepts a pending change that has stayed unchanged until time t.
  void settle(uint32_t t);
  // After an edge-log overflow: drop the log, take the sampled level as the
  // stable state without an event.
  void resynchronize();
  void discardEdges();

  ITouchInput* input_;
  uint32_t stableMs_;

  TouchState state_;
  TouchError lastError_;
  bool activeHigh_;  // resolved polarity: true = HIGH means touched
  bool polarityProvisional_;
  bool outputModeProvisional_;

  bool stableTouched_;    // accepted state
  bool rawTouched_;       // last sampled state
  bool changePending_;    // rawTouched_ differs from stableTouched_
  uint32_t rawChangeMs_;  // update() time at which rawTouched_ was first seen
  bool eventsArmed_;      // false while a touch held since begin() lasts

  TouchEvent queue_[kEventQueueCapacity];
  size_t queueHead_;   // index of the oldest event, < kEventQueueCapacity
  size_t queueCount_;  // number of queued events, <= kEventQueueCapacity
  uint32_t droppedEvents_;
  uint32_t rejectedGlitches_;
  uint32_t edgeOverflows_;
  uint32_t edgesReplayed_;
  uint32_t lastInputOverflows_;  // the input's overflow count at the last check
};

}  // namespace visionx
