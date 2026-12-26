// VisionX V1 - Module 5: TouchGesture.
//
// Turns TouchManager's TouchDown / TouchUp events into the touch gestures of
// the V1 control scheme:
//
//   Tap             one short press (at most maxTapMs) not followed by another
//   DoubleTap       two short presses, each starting within tapGapMs of the
//                   previous release
//   TripleTap       three such presses
//   LongPress       one press held for longPressMs, reported once, while held
//   IncompleteHold  released after maxTapMs but before longPressMs
//
// A tap sequence is reported only after the gap following its last tap has
// passed with no new press, so a Tap or DoubleTap is never reported while it
// could still grow: a triple tap can never also produce a DoubleTap. Four or
// more taps are discarded whole (counted, no gesture). Any press longer than
// a tap ends a sequence without reporting it: a LongPress or IncompleteHold
// CANCELS the waiting taps (tap, tap, hold = LongPress only). A LongPress is
// reported once per press; another one needs a release first. A press or
// release lost upstream (TouchManager's queue full, or its edge log
// overflowed: TouchStatus droppedEvents / edgeOverflows grew) abandons the
// press in progress and cancels a waiting sequence, so a damaged sequence
// never becomes a command (never a photo).
//
// What the gestures do is the controller's decision (README): in V1 a
// DoubleTap takes a photo, a LongPress starts / stops a video, and Tap,
// TripleTap and IncompleteHold carry no command.
//
// No hardware access: it only uses TouchManager's public interface
// (popEvent(), isTouched(), status()). Pure C++11, no heap, no delay, no
// Serial output; host-testable with a TouchManager driven by a fake input.
// All timing is wrap-safe (differences of millis() values).
//
// Main-loop order: touch.update(now); gesture.update(now); then drain
// gesture.popEvent(). TouchGesture is the only consumer of TouchManager's
// event queue.
#pragma once

#include <stddef.h>
#include <stdint.h>

#include "TouchManager.h"

namespace visionx {

enum class GestureType : uint8_t {
  Tap,             // one short press, not followed by another within the gap
  DoubleTap,       // two short presses in sequence
  TripleTap,       // three short presses in sequence
  LongPress,       // one press held for at least longPressMs (reported once per press)
  IncompleteHold,  // released after maxTapMs but before longPressMs: no command
};

struct GestureEvent {
  GestureType type;
  // Tap / DoubleTap / TripleTap: release time of the last tap.
  // IncompleteHold: its release time. LongPress: press start + longPressMs
  // (the threshold crossing). All derived from TouchEvent timestamps, not from
  // when update() ran.
  uint32_t timestampMs;
};

// All values in milliseconds. Software starting values (config.h), not
// measured on the hardware.
struct GestureTiming {
  uint32_t maxTapMs;     // a tap's press lasts at most this long
  uint32_t tapGapMs;     // max time from one tap's release to the next tap's press
  uint32_t longPressMs;  // a press held this long is a LongPress (> maxTapMs)
  // Extra wait before deciding from the current time alone (long press while
  // held, end of the multi-tap wait), so that a touch change still inside
  // TouchManager's stability window is processed first. Must be at least
  // TouchManager's stability time; begin() enforces kMinSettleMs (the default
  // stability time) but cannot see a custom one.
  uint32_t settleMs;
};

enum class GestureState : uint8_t {
  NotInitialized,  // begin() not called yet
  Ready,           // recognizing
  InitFailed,      // the last begin() failed; update() does nothing
};

enum class GestureError : uint8_t {
  None,
  NoTouchManager,  // constructed with a null TouchManager
  InvalidTiming,   // timing values out of range (see begin())
};

struct GestureStatus {
  GestureState state;
  GestureError lastError;  // cause of the last failed begin(); None after a success
  uint32_t droppedEvents;  // gestures dropped because the queue was full
  // TouchDown during a press, TouchUp without a press, or a press whose TouchUp
  // was lost upstream (released, but no TouchUp arrived).
  uint32_t ignoredTouchEvents;
  // Tap sequences of more than kMaxTaps taps: discarded whole, no gesture.
  uint32_t discardedSequences;
  // Tap sequences ended by a longer press or a lost touch event: no gesture.
  uint32_t cancelledSequences;
  // Times TouchManager reported lost events or an edge-log overflow (its
  // droppedEvents / edgeOverflows grew): the press in progress was abandoned
  // and a waiting sequence cancelled.
  uint32_t touchDiscontinuities;
};

class TouchGesture {
 public:
  static constexpr size_t kEventQueueCapacity = 8;
  static constexpr uint32_t kDefaultMaxTapMs = 250;
  static constexpr uint32_t kDefaultTapGapMs = 300;
  static constexpr uint32_t kDefaultLongPressMs = 1000;
  // Longest tap sequence that is a gesture (TripleTap); a longer one is discarded.
  static constexpr uint8_t kMaxTaps = 3;
  static constexpr uint32_t kDefaultSettleMs = TouchManager::kDefaultStableMs;
  // Smallest settleMs begin() accepts: TouchManager's default stability time.
  static constexpr uint32_t kMinSettleMs = TouchManager::kDefaultStableMs;
  // Upper bound for every timing value; keeps all sums far below the uint32_t
  // half range used by the wrap-safe comparisons.
  static constexpr uint32_t kMaxTimingMs = 60000;

  static GestureTiming defaultTiming();

  // `touch` may be null (begin() then fails with NoTouchManager). Not owned;
  // it must outlive this object. The timing is copied.
  explicit TouchGesture(TouchManager* touch, const GestureTiming& timing = defaultTiming());

  // Validates the timing (maxTapMs, tapGapMs and longPressMs in
  // 1..kMaxTimingMs; settleMs in kMinSettleMs..kMaxTimingMs; maxTapMs <
  // longPressMs) and clears every pending press, waiting tap and queued
  // gesture, and takes TouchManager's current loss counters as the baseline.
  // Does not touch the TouchManager or its queue; call it again whenever
  // TouchManager::begin() is called again.
  // Returns None and enters Ready, or returns the cause and enters
  // InitFailed. May be called again; the counters are kept.
  GestureError begin();

  // Consumes all queued TouchManager events in order, then applies the
  // time-based decisions for nowMs (same clock as TouchManager). Does nothing
  // unless Ready. While the TouchManager is not Ready, an unfinished press and
  // any waiting taps are abandoned and no touch events are read. Never blocks.
  void update(uint32_t nowMs);

  // Moves the oldest gesture into `event` and returns true, or returns false
  // and leaves `event` unchanged if none is queued.
  bool popEvent(GestureEvent& event);

  // Drops every queued gesture (the press in progress and any waiting taps are
  // kept and can still produce their gesture). Returns how many were dropped.
  size_t discardQueued();

  GestureStatus status() const;

  // True when no press is in progress and no tap sequence is waiting to be
  // decided: every touch seen so far has produced its gesture (if any).
  bool idle() const;

  // A press is in progress and has not (yet) become a LongPress.
  bool pressPending() const;

 private:
  void handleTouchEvent(const TouchEvent& event);
  void flushPendingTaps();   // report a finished tap sequence (Tap / DoubleTap / TripleTap)
  void cancelPendingTaps();  // end a tap sequence without a gesture
  // True (once) when TouchManager's droppedEvents or edgeOverflows changed.
  bool touchLossSeen();
  void pushEvent(GestureType type, uint32_t timestampMs);

  TouchManager* touch_;
  GestureTiming timing_;
  GestureState state_;
  GestureError lastError_;

  // Current press.
  bool pressActive_;        // a TouchDown was received and no TouchUp yet
  uint32_t pressStartMs_;   // its TouchDown timestamp
  bool longPressEmitted_;   // LongPress already emitted for this press

  // Completed short taps not yet reported: 0 = none; kMaxTaps + 1 = too many
  // (the sequence is discarded when it ends).
  uint8_t pendingTaps_;
  uint32_t lastTapUpMs_;  // release timestamp of the last of them

  GestureEvent queue_[kEventQueueCapacity];
  size_t queueHead_;   // index of the oldest gesture, < kEventQueueCapacity
  size_t queueCount_;  // number of queued gestures, <= kEventQueueCapacity
  uint32_t droppedEvents_;
  uint32_t ignoredTouchEvents_;
  uint32_t discardedSequences_;
  uint32_t cancelledSequences_;
  uint32_t touchDiscontinuities_;
  uint32_t seenTouchDropped_;    // TouchStatus::droppedEvents at the last check
  uint32_t seenEdgeOverflows_;   // TouchStatus::edgeOverflows at the last check
};

}  // namespace visionx
