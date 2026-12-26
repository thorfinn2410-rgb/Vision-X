#include "TouchGesture.h"
#include "Util.h"

namespace visionx {

constexpr size_t TouchGesture::kEventQueueCapacity;
constexpr uint32_t TouchGesture::kDefaultMaxTapMs;
constexpr uint32_t TouchGesture::kDefaultTapGapMs;
constexpr uint32_t TouchGesture::kDefaultLongPressMs;
constexpr uint8_t TouchGesture::kMaxTaps;
constexpr uint32_t TouchGesture::kDefaultSettleMs;
constexpr uint32_t TouchGesture::kMinSettleMs;
constexpr uint32_t TouchGesture::kMaxTimingMs;

namespace {

// Wrap-safe elapsed time from `from` to `to`, 0 if `to` is before `from`
// (signed difference of millis() values; valid while below 2^31).
uint32_t elapsed(uint32_t from, uint32_t to) {
  const int32_t d = static_cast<int32_t>(to - from);
  return d > 0 ? static_cast<uint32_t>(d) : 0;
}

static_assert(TouchGesture::kMaxTaps == 3,
              "flushPendingTaps() maps 1, 2 and 3 taps to Tap, DoubleTap and TripleTap");

bool inRange(uint32_t value, uint32_t min) {
  return value >= min && value <= TouchGesture::kMaxTimingMs;
}

}  // namespace

GestureTiming TouchGesture::defaultTiming() {
  GestureTiming t;
  t.maxTapMs = kDefaultMaxTapMs;
  t.tapGapMs = kDefaultTapGapMs;
  t.longPressMs = kDefaultLongPressMs;
  t.settleMs = kDefaultSettleMs;
  return t;
}

TouchGesture::TouchGesture(TouchManager* touch, const GestureTiming& timing)
    : touch_(touch),
      timing_(timing),
      state_(GestureState::NotInitialized),
      lastError_(GestureError::None),
      pressActive_(false),
      pressStartMs_(0),
      longPressEmitted_(false),
      pendingTaps_(0),
      lastTapUpMs_(0),
      queueHead_(0),
      queueCount_(0),
      droppedEvents_(0),
      ignoredTouchEvents_(0),
      discardedSequences_(0),
      cancelledSequences_(0),
      touchDiscontinuities_(0),
      seenTouchDropped_(0),
      seenEdgeOverflows_(0) {
  for (size_t i = 0; i < kEventQueueCapacity; ++i) {
    queue_[i].type = GestureType::Tap;
    queue_[i].timestampMs = 0;
  }
}

GestureError TouchGesture::begin() {
  state_ = GestureState::InitFailed;
  pressActive_ = false;
  pressStartMs_ = 0;
  longPressEmitted_ = false;
  pendingTaps_ = 0;
  lastTapUpMs_ = 0;
  queueHead_ = 0;
  queueCount_ = 0;

  if (touch_ == nullptr) {
    lastError_ = GestureError::NoTouchManager;
    return lastError_;
  }
  const TouchStatus touchStatus = touch_->status();
  seenTouchDropped_ = touchStatus.droppedEvents;
  seenEdgeOverflows_ = touchStatus.edgeOverflows;
  if (!inRange(timing_.maxTapMs, 1) || !inRange(timing_.tapGapMs, 1) ||
      !inRange(timing_.longPressMs, 1) || !inRange(timing_.settleMs, kMinSettleMs) ||
      timing_.maxTapMs >= timing_.longPressMs) {
    lastError_ = GestureError::InvalidTiming;
    return lastError_;
  }

  lastError_ = GestureError::None;
  state_ = GestureState::Ready;
  return lastError_;
}

void TouchGesture::update(uint32_t nowMs) {
  if (state_ != GestureState::Ready) {
    return;
  }

  if (touch_->status().state == TouchState::Ready) {
    // 1. Every queued touch event, in order; decisions use their timestamps.
    //    Bounded: TouchManager holds at most kEventQueueCapacity events.
    TouchEvent event;
    while (touch_->popEvent(event)) {
      handleTouchEvent(event);
    }
    // Events were lost after the ones just handled (the newest are the ones
    // dropped), or the edge log overflowed and TouchManager resynchronized:
    // the press in progress and the waiting sequence are no longer complete.
    if (touchLossSeen()) {
      saturatingIncrement(touchDiscontinuities_);
      pressActive_ = false;
      longPressEmitted_ = false;
      cancelPendingTaps();
    }
    // TouchManager changes its stable state only in its update(), queueing an
    // event for every change it accepts (or counting it as dropped). So a press
    // still open here while the stable state is released means its TouchUp was
    // dropped: abandon it and the sequence it belonged to.
    if (pressActive_ && !touch_->isTouched()) {
      pressActive_ = false;
      longPressEmitted_ = false;
      saturatingIncrement(ignoredTouchEvents_);
      cancelPendingTaps();
    }
  } else {
    // Without a ready TouchManager neither the press nor a sequence can finish
    // normally.
    pressActive_ = false;
    longPressEmitted_ = false;
    cancelPendingTaps();
  }

  // 2. Long press while still held, exactly once per press. The extra
  //    settleMs lets a release that happened before the threshold, but is
  //    still being debounced, arrive (and be handled above) first. Waiting
  //    taps are cancelled, not reported.
  if (pressActive_ && !longPressEmitted_ && touch_->isTouched() &&
      elapsed(pressStartMs_, nowMs) >= timing_.longPressMs + timing_.settleMs) {
    cancelPendingTaps();
    pushEvent(GestureType::LongPress, pressStartMs_ + timing_.longPressMs);
    longPressEmitted_ = true;
  }

  // 3. End of the multi-tap wait, if no further press has started. The extra
  //    settleMs lets a press that started in time, but is still being
  //    debounced, arrive first.
  if (pendingTaps_ != 0 && !pressActive_ &&
      elapsed(lastTapUpMs_, nowMs) > timing_.tapGapMs + timing_.settleMs) {
    flushPendingTaps();
  }
}

bool TouchGesture::popEvent(GestureEvent& event) {
  if (queueCount_ == 0) {
    return false;
  }
  event = queue_[queueHead_];
  queueHead_ = (queueHead_ + 1) % kEventQueueCapacity;
  --queueCount_;
  return true;
}

size_t TouchGesture::discardQueued() {
  const size_t n = queueCount_;
  queueHead_ = 0;
  queueCount_ = 0;
  return n;
}

GestureStatus TouchGesture::status() const {
  GestureStatus s;
  s.state = state_;
  s.lastError = lastError_;
  s.droppedEvents = droppedEvents_;
  s.ignoredTouchEvents = ignoredTouchEvents_;
  s.discardedSequences = discardedSequences_;
  s.cancelledSequences = cancelledSequences_;
  s.touchDiscontinuities = touchDiscontinuities_;
  return s;
}

bool TouchGesture::idle() const {
  return !pressActive_ && pendingTaps_ == 0;
}

bool TouchGesture::pressPending() const {
  return pressActive_ && !longPressEmitted_;
}

void TouchGesture::handleTouchEvent(const TouchEvent& event) {
  const uint32_t t = event.timestampMs;

  if (event.type == TouchEventType::TouchDown) {
    if (pressActive_) {
      // A second TouchDown without a TouchUp (e.g. an event lost upstream):
      // the unfinished press and its sequence are abandoned; this one starts
      // fresh.
      saturatingIncrement(ignoredTouchEvents_);
      cancelPendingTaps();
    }
    // A waiting tap sequence whose gap had already passed is complete.
    if (pendingTaps_ != 0 && elapsed(lastTapUpMs_, t) > timing_.tapGapMs) {
      flushPendingTaps();
    }
    pressActive_ = true;
    pressStartMs_ = t;
    longPressEmitted_ = false;
    return;
  }

  // TouchUp.
  if (!pressActive_) {
    // No TouchDown was received for it (e.g. the press began before this
    // module started, or an event was lost upstream): no gesture.
    saturatingIncrement(ignoredTouchEvents_);
    return;
  }
  pressActive_ = false;

  if (longPressEmitted_) {
    longPressEmitted_ = false;
    return;  // already reported while held; the release adds nothing
  }

  const uint32_t duration = elapsed(pressStartMs_, t);
  if (duration >= timing_.longPressMs) {
    // Held past the threshold, but both events were processed only now.
    cancelPendingTaps();
    pushEvent(GestureType::LongPress, pressStartMs_ + timing_.longPressMs);
    return;
  }

  if (duration <= timing_.maxTapMs) {
    // Any waiting taps were continued in time (checked at this press's
    // TouchDown). The sequence is decided only when the gap after this tap
    // has passed. Counting stops at kMaxTaps + 1 ("too many").
    if (pendingTaps_ <= kMaxTaps) {
      ++pendingTaps_;
    }
    lastTapUpMs_ = t;
    return;
  }

  // Longer than a tap, shorter than a long press: no command, and the
  // sequence it interrupted ends without a gesture.
  cancelPendingTaps();
  pushEvent(GestureType::IncompleteHold, t);
}

void TouchGesture::flushPendingTaps() {
  const uint8_t taps = pendingTaps_;
  pendingTaps_ = 0;
  if (taps == 1) {
    pushEvent(GestureType::Tap, lastTapUpMs_);
  } else if (taps == 2) {
    pushEvent(GestureType::DoubleTap, lastTapUpMs_);
  } else if (taps == kMaxTaps) {
    pushEvent(GestureType::TripleTap, lastTapUpMs_);
  } else if (taps > kMaxTaps) {
    saturatingIncrement(discardedSequences_);  // more taps than any gesture: none
  }
}

void TouchGesture::cancelPendingTaps() {
  if (pendingTaps_ != 0) {
    pendingTaps_ = 0;
    saturatingIncrement(cancelledSequences_);
  }
}

bool TouchGesture::touchLossSeen() {
  const TouchStatus touchStatus = touch_->status();
  const bool changed = touchStatus.droppedEvents != seenTouchDropped_ ||
                       touchStatus.edgeOverflows != seenEdgeOverflows_;
  seenTouchDropped_ = touchStatus.droppedEvents;
  seenEdgeOverflows_ = touchStatus.edgeOverflows;
  return changed;
}

void TouchGesture::pushEvent(GestureType type, uint32_t timestampMs) {
  if (queueCount_ == kEventQueueCapacity) {
    saturatingIncrement(droppedEvents_);  // full: keep the queued gestures
    return;
  }
  const size_t tail = (queueHead_ + queueCount_) % kEventQueueCapacity;
  queue_[tail].type = type;
  queue_[tail].timestampMs = timestampMs;
  ++queueCount_;
}

}  // namespace visionx
