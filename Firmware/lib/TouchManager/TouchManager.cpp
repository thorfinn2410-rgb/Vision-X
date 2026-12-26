#include "TouchManager.h"
#include "Util.h"

#include "config.h"

namespace visionx {

constexpr size_t TouchManager::kEventQueueCapacity;
constexpr uint32_t TouchManager::kDefaultStableMs;
constexpr uint32_t TouchManager::kMaxEdgesPerUpdate;

namespace {

// Provisional defaults used while config.h leaves a value Unverified: the
// TTP223 datasheet's factory setting (AHLB and TOG option pads open) is an
// active-high, momentary output. Not verified on this module; config.h takes
// precedence once it records the measured values.
const bool kProvisionalActiveHigh = true;

}  // namespace

TouchManager::TouchManager(ITouchInput* input, uint32_t stableMs)
    : input_(input),
      stableMs_(stableMs),
      state_(TouchState::NotInitialized),
      lastError_(TouchError::None),
      activeHigh_(kProvisionalActiveHigh),
      polarityProvisional_(false),
      outputModeProvisional_(false),
      stableTouched_(false),
      rawTouched_(false),
      changePending_(false),
      rawChangeMs_(0),
      eventsArmed_(false),
      queueHead_(0),
      queueCount_(0),
      droppedEvents_(0),
      rejectedGlitches_(0),
      edgeOverflows_(0),
      edgesReplayed_(0),
      lastInputOverflows_(0) {
  for (size_t i = 0; i < kEventQueueCapacity; ++i) {
    queue_[i].type = TouchEventType::TouchDown;
    queue_[i].timestampMs = 0;
  }
}

TouchError TouchManager::begin() {
  // Start from a clean, inactive state; Ready only at the very end.
  state_ = TouchState::InitFailed;
  activeHigh_ = kProvisionalActiveHigh;
  polarityProvisional_ = false;
  outputModeProvisional_ = false;
  stableTouched_ = false;
  rawTouched_ = false;
  changePending_ = false;
  rawChangeMs_ = 0;
  eventsArmed_ = false;
  queueHead_ = 0;
  queueCount_ = 0;

  if (input_ == nullptr) {
    lastError_ = TouchError::NoInput;
    return lastError_;
  }

  switch (config::kTouchOutputMode) {
    case config::TouchOutputMode::Momentary:
      outputModeProvisional_ = false;
      break;
    case config::TouchOutputMode::Unverified:
      outputModeProvisional_ = true;  // provisional: momentary
      break;
    case config::TouchOutputMode::Toggle:
      lastError_ = TouchError::UnsupportedOutputMode;
      return lastError_;
    default:
      lastError_ = TouchError::InvalidConfiguration;
      return lastError_;
  }

  switch (config::kTouchPolarity) {
    case config::TouchPolarity::ActiveHigh:
      activeHigh_ = true;
      polarityProvisional_ = false;
      break;
    case config::TouchPolarity::ActiveLow:
      activeHigh_ = false;
      polarityProvisional_ = false;
      break;
    case config::TouchPolarity::Unverified:
      activeHigh_ = kProvisionalActiveHigh;
      polarityProvisional_ = true;
      break;
    default:
      lastError_ = TouchError::InvalidConfiguration;
      return lastError_;
  }

  if (!input_->configure()) {
    lastError_ = TouchError::InputConfigFailed;
    return lastError_;
  }
  // Edges logged before this point belong to no event.
  lastInputOverflows_ = input_->edgeOverflows();
  discardEdges();

  // The current level becomes the stable state without an event. A touch
  // already held now is reported by isTouched(), but produces no TouchDown and
  // no TouchUp; events start with the next full touch.
  const bool touched = (input_->readLevelHigh() == activeHigh_);
  stableTouched_ = touched;
  rawTouched_ = touched;
  eventsArmed_ = !touched;

  lastError_ = TouchError::None;
  state_ = TouchState::Ready;
  return lastError_;
}

void TouchManager::update(uint32_t nowMs) {
  if (state_ != TouchState::Ready) {
    return;
  }

  // 1. Edges were lost: the log no longer describes what happened.
  const uint32_t overflows = input_->edgeOverflows();
  if (overflows != lastInputOverflows_) {
    lastInputOverflows_ = overflows;
    saturatingIncrement(edgeOverflows_);
    resynchronize();
    return;
  }

  // 2. Logged edges, oldest first, each at its own time.
  bool levelHigh = false;
  uint32_t edgeMs = 0;
  uint32_t replayed = 0;
  while (replayed < kMaxEdgesPerUpdate && input_->popEdge(levelHigh, edgeMs)) {
    ++replayed;
    saturatingIncrement(edgesReplayed_);
    observeEdge(levelHigh == activeHigh_, edgeMs, nowMs);
  }
  if (replayed == kMaxEdgesPerUpdate) {
    // More edges may still be logged: they are older than a sample taken now,
    // so the sample waits for the next update().
    return;
  }

  // 3. The level now. Normally the last edge already reported it; otherwise
  //    (no edge log, or an edge it missed) the change is dated to this update,
  //    exactly as sampling alone always did.
  const bool touched = (input_->readLevelHigh() == activeHigh_);
  if (touched != rawTouched_) {
    applyChange(touched, nowMs);
  }
  settle(nowMs);
}

void TouchManager::observeEdge(bool touched, uint32_t t, uint32_t nowMs) {
  // An edge never moves time past this update (logged after nowMs was read)
  // nor before the pending change (dated by a sample taken before the edge
  // was popped). Wrap-safe signed differences of millis() values.
  if (static_cast<int32_t>(t - nowMs) > 0) {
    t = nowMs;
  }
  if (changePending_ && static_cast<int32_t>(t - rawChangeMs_) < 0) {
    t = rawChangeMs_;
  }
  settle(t);  // the previous level lasted until this edge
  if (touched != rawTouched_) {
    applyChange(touched, t);
  }
}

void TouchManager::applyChange(bool touched, uint32_t t) {
  if (changePending_ && touched == stableTouched_) {
    saturatingIncrement(rejectedGlitches_);  // reverted before it became stable
  }
  rawTouched_ = touched;
  rawChangeMs_ = t;
  changePending_ = (touched != stableTouched_);
}

void TouchManager::settle(uint32_t t) {
  if (!changePending_ ||
      static_cast<int32_t>(t - rawChangeMs_) < static_cast<int32_t>(stableMs_)) {
    return;
  }
  stableTouched_ = rawTouched_;
  changePending_ = false;
  if (eventsArmed_) {
    pushEvent(stableTouched_ ? TouchEventType::TouchDown : TouchEventType::TouchUp,
              rawChangeMs_);
  } else if (!stableTouched_) {
    eventsArmed_ = true;  // the touch held since begin() (or a resync) has ended
  }
}

void TouchManager::resynchronize() {
  discardEdges();
  const bool touched = (input_->readLevelHigh() == activeHigh_);
  stableTouched_ = touched;
  rawTouched_ = touched;
  changePending_ = false;
  // A touch in progress now produces no events (as after begin()); events
  // start with the next full touch.
  eventsArmed_ = !touched;
}

void TouchManager::discardEdges() {
  bool levelHigh = false;
  uint32_t edgeMs = 0;
  for (uint32_t i = 0; i < kMaxEdgesPerUpdate && input_->popEdge(levelHigh, edgeMs); ++i) {
  }
}

bool TouchManager::isTouched() const {
  return state_ == TouchState::Ready && stableTouched_;
}

bool TouchManager::popEvent(TouchEvent& event) {
  if (queueCount_ == 0) {
    return false;
  }
  event = queue_[queueHead_];
  queueHead_ = (queueHead_ + 1) % kEventQueueCapacity;
  --queueCount_;
  return true;
}

TouchStatus TouchManager::status() const {
  TouchStatus s;
  s.state = state_;
  s.lastError = lastError_;
  s.polarityProvisional = polarityProvisional_;
  s.outputModeProvisional = outputModeProvisional_;
  s.droppedEvents = droppedEvents_;
  s.rejectedGlitches = rejectedGlitches_;
  s.edgeOverflows = edgeOverflows_;
  s.edgesReplayed = edgesReplayed_;
  return s;
}

void TouchManager::pushEvent(TouchEventType type, uint32_t timestampMs) {
  if (queueCount_ == kEventQueueCapacity) {
    saturatingIncrement(droppedEvents_);  // full: keep the queued events
    return;
  }
  const size_t tail = (queueHead_ + queueCount_) % kEventQueueCapacity;
  queue_[tail].type = type;
  queue_[tail].timestampMs = timestampMs;
  ++queueCount_;
}

}  // namespace visionx
