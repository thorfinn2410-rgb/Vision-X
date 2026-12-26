// Modules 4 and 5 host tests: TouchManager debouncing and TouchGesture
// recognition, driven through a fake ITouchInput with the default timing
// (stability 20 ms; tap <= 250 ms, tap gap <= 300 ms, long press 1000 ms,
// settle 20 ms). The Rig runs one update per millisecond, so a level set for
// N updates lasts N ms, and an event is timestamped with the first update
// that saw its level.
// config.h leaves polarity Unverified, so the provisional active-high
// default applies: a HIGH level means touched.
#include <unity.h>

#include "TouchEdgeRing.h"
#include "TouchGesture.h"
#include "TouchManager.h"
#include "config.h"

using namespace visionx;

void setUp() {}
void tearDown() {}

namespace {

// Test double only.
class FakeTouchInput : public ITouchInput {
 public:
  FakeTouchInput() : high(false), configureOk(true), configured(0) {}
  bool configure() override {
    ++configured;
    return configureOk;
  }
  bool readLevelHigh() override { return high; }

  bool high;
  bool configureOk;
  int configured;
};

// The real main-loop order: touch.update(now), then gestures.update(now).
struct Rig {
  FakeTouchInput input;
  TouchManager touch;
  TouchGesture gestures;
  uint32_t now;

  Rig() : input(), touch(&input), gestures(&touch), now(1000) {}

  void start() {
    TEST_ASSERT_EQUAL(TouchError::None, touch.begin());
    TEST_ASSERT_EQUAL(GestureError::None, gestures.begin());
  }
  void runTo(uint32_t until) {
    for (; now <= until; ++now) {
      touch.update(now);
      gestures.update(now);
    }
  }
  // Holds `level` from the current time until `until` (inclusive).
  void hold(bool level, uint32_t until) {
    input.high = level;
    runTo(until);
  }
  // Holds `level` for `ms` updates (one per millisecond); wrap-safe.
  void holdFor(bool level, uint32_t ms) {
    input.high = level;
    for (uint32_t i = 0; i < ms; ++i, ++now) {
      touch.update(now);
      gestures.update(now);
    }
  }
  // A short tap: pressed for `pressMs`, then released for `gapMs`.
  void tap(uint32_t pressMs, uint32_t gapMs) {
    holdFor(true, pressMs);
    holdFor(false, gapMs);
  }
};

}  // namespace

// ---------------- TouchManager ----------------

static void test_touch_init_errors() {
  TouchManager none(nullptr);
  TEST_ASSERT_EQUAL(TouchError::NoInput, none.begin());
  TEST_ASSERT_EQUAL(TouchState::InitFailed, none.status().state);
  none.update(0);
  TEST_ASSERT_FALSE(none.isTouched());

  FakeTouchInput input;
  input.configureOk = false;
  TouchManager touch(&input);
  TEST_ASSERT_EQUAL(TouchState::NotInitialized, touch.status().state);
  TEST_ASSERT_EQUAL(TouchError::InputConfigFailed, touch.begin());
  input.configureOk = true;
  TEST_ASSERT_EQUAL(TouchError::None, touch.begin());
  TEST_ASSERT_EQUAL(TouchState::Ready, touch.status().state);
  TEST_ASSERT_TRUE(touch.status().polarityProvisional);
  TEST_ASSERT_TRUE(touch.status().outputModeProvisional);
  TEST_ASSERT_EQUAL_INT(2, input.configured);
}

static void test_touch_debounce_and_event_timestamps() {
  FakeTouchInput input;
  TouchManager touch(&input);
  TEST_ASSERT_EQUAL(TouchError::None, touch.begin());
  TouchEvent e;
  input.high = true;
  for (uint32_t t = 100; t < 120; ++t) touch.update(t);  // 0..19 ms: not stable yet
  TEST_ASSERT_FALSE(touch.isTouched());
  TEST_ASSERT_FALSE(touch.popEvent(e));
  touch.update(120);  // stable for 20 ms
  TEST_ASSERT_TRUE(touch.isTouched());
  TEST_ASSERT_TRUE(touch.popEvent(e));
  TEST_ASSERT_EQUAL(TouchEventType::TouchDown, e.type);
  TEST_ASSERT_EQUAL_UINT32(100, e.timestampMs);  // first time the level was seen
  input.high = false;
  for (uint32_t t = 200; t <= 220; ++t) touch.update(t);
  TEST_ASSERT_TRUE(touch.popEvent(e));
  TEST_ASSERT_EQUAL(TouchEventType::TouchUp, e.type);
  TEST_ASSERT_EQUAL_UINT32(200, e.timestampMs);
  TEST_ASSERT_FALSE(touch.popEvent(e));
}

static void test_touch_glitch_is_rejected() {
  FakeTouchInput input;
  TouchManager touch(&input);
  touch.begin();
  input.high = true;
  for (uint32_t t = 0; t < 10; ++t) touch.update(t);
  input.high = false;
  for (uint32_t t = 10; t < 100; ++t) touch.update(t);
  TouchEvent e;
  TEST_ASSERT_FALSE(touch.popEvent(e));
  TEST_ASSERT_FALSE(touch.isTouched());
  TEST_ASSERT_EQUAL_UINT32(1, touch.status().rejectedGlitches);
}

static void test_touch_held_at_begin_gives_no_events_until_released() {
  FakeTouchInput input;
  input.high = true;
  TouchManager touch(&input);
  touch.begin();
  TEST_ASSERT_TRUE(touch.isTouched());
  TouchEvent e;
  input.high = false;
  for (uint32_t t = 0; t <= 30; ++t) touch.update(t);
  TEST_ASSERT_FALSE(touch.popEvent(e));  // no TouchUp for a press never reported
  input.high = true;
  for (uint32_t t = 31; t <= 60; ++t) touch.update(t);
  TEST_ASSERT_TRUE(touch.popEvent(e));
  TEST_ASSERT_EQUAL(TouchEventType::TouchDown, e.type);
}

static void test_touch_queue_overflow_counts_drops() {
  FakeTouchInput input;
  TouchManager touch(&input);
  touch.begin();
  uint32_t t = 0;
  for (size_t i = 0; i < TouchManager::kEventQueueCapacity + 2; ++i) {
    input.high = (i % 2) == 0;
    for (uint32_t end = t + 25; t < end; ++t) touch.update(t);
  }
  TEST_ASSERT_EQUAL_UINT32(2, touch.status().droppedEvents);
  TouchEvent e;
  size_t n = 0;
  while (touch.popEvent(e)) ++n;
  TEST_ASSERT_EQUAL_UINT(TouchManager::kEventQueueCapacity, n);
}

// ---------------- TouchGesture ----------------

namespace {

// Pops every queued gesture into out[] (at most 16); returns the count.
size_t drain(TouchGesture& g, GestureEvent* out) {
  size_t n = 0;
  GestureEvent e;
  while (n < 16 && g.popEvent(e)) {
    out[n++] = e;
  }
  return n;
}

// Taps of `pressMs`, each followed by `gapMs` released (the last one by
// `tailMs`, long enough for the sequence to be decided).
void taps(Rig& r, int count, uint32_t pressMs, uint32_t gapMs, uint32_t tailMs) {
  for (int i = 0; i < count; ++i) {
    r.tap(pressMs, i + 1 < count ? gapMs : tailMs);
  }
}

}  // namespace

static void test_gesture_init_errors_and_defaults() {
  TouchGesture none(nullptr);
  TEST_ASSERT_EQUAL(GestureError::NoTouchManager, none.begin());
  TEST_ASSERT_EQUAL(GestureState::InitFailed, none.status().state);

  FakeTouchInput input;
  TouchManager touch(&input);
  GestureTiming bad = TouchGesture::defaultTiming();
  bad.maxTapMs = bad.longPressMs;  // a tap may not be as long as a long press
  TouchGesture g1(&touch, bad);
  TEST_ASSERT_EQUAL(GestureError::InvalidTiming, g1.begin());
  bad = TouchGesture::defaultTiming();
  bad.settleMs = TouchGesture::kMinSettleMs - 1;
  TouchGesture g2(&touch, bad);
  TEST_ASSERT_EQUAL(GestureError::InvalidTiming, g2.begin());
  bad = TouchGesture::defaultTiming();
  bad.longPressMs = TouchGesture::kMaxTimingMs + 1;
  TouchGesture g3(&touch, bad);
  TEST_ASSERT_EQUAL(GestureError::InvalidTiming, g3.begin());
  bad = TouchGesture::defaultTiming();
  bad.maxTapMs = 0;
  TouchGesture g4(&touch, bad);
  TEST_ASSERT_EQUAL(GestureError::InvalidTiming, g4.begin());
  bad = TouchGesture::defaultTiming();
  bad.tapGapMs = 0;
  TouchGesture g5(&touch, bad);
  TEST_ASSERT_EQUAL(GestureError::InvalidTiming, g5.begin());

  const GestureTiming d = TouchGesture::defaultTiming();
  TEST_ASSERT_EQUAL_UINT32(250, d.maxTapMs);
  TEST_ASSERT_EQUAL_UINT32(300, d.tapGapMs);
  TEST_ASSERT_EQUAL_UINT32(1000, d.longPressMs);
  TEST_ASSERT_EQUAL_UINT32(20, d.settleMs);
  TEST_ASSERT_EQUAL_UINT8(3, TouchGesture::kMaxTaps);
}

static void test_single_tap_is_reported_only_after_the_gap() {
  Rig r;
  r.start();
  r.hold(true, 1099);   // press 1000..1099 (100 ms)
  r.hold(false, 1420);  // released at 1100; the wait ends after 300 + 20 ms
  GestureEvent g;
  TEST_ASSERT_FALSE(r.gestures.popEvent(g));  // could still become a double tap
  TEST_ASSERT_FALSE(r.gestures.idle());
  TEST_ASSERT_FALSE(r.gestures.pressPending());
  r.runTo(1421);
  TEST_ASSERT_TRUE(r.gestures.popEvent(g));
  TEST_ASSERT_EQUAL(GestureType::Tap, g.type);
  TEST_ASSERT_EQUAL_UINT32(1100, g.timestampMs);
  r.runTo(5000);
  TEST_ASSERT_FALSE(r.gestures.popEvent(g));  // exactly one gesture
  TEST_ASSERT_TRUE(r.gestures.idle());
}

static void test_double_tap_is_one_gesture_after_the_gap() {
  Rig r;
  r.start();
  r.tap(100, 150);  // up at 1100, next press at 1250
  r.tap(100, 0);    // up at 1350
  r.runTo(1670);    // 1350 + 320: still waiting for a possible third tap
  GestureEvent out[16];
  TEST_ASSERT_EQUAL_UINT(0, drain(r.gestures, out));
  r.runTo(1671);
  TEST_ASSERT_EQUAL_UINT(1, drain(r.gestures, out));
  TEST_ASSERT_EQUAL(GestureType::DoubleTap, out[0].type);
  TEST_ASSERT_EQUAL_UINT32(1350, out[0].timestampMs);
  r.runTo(6000);
  TEST_ASSERT_EQUAL_UINT(0, drain(r.gestures, out));  // no Tap, no second DoubleTap
}

static void test_triple_tap_never_produces_a_double_tap() {
  Rig r;
  r.start();
  GestureEvent out[16];
  r.tap(80, 200);
  TEST_ASSERT_EQUAL_UINT(0, drain(r.gestures, out));
  r.tap(80, 200);  // two taps so far: must not be reported yet
  TEST_ASSERT_EQUAL_UINT(0, drain(r.gestures, out));
  r.tap(80, 1000);
  TEST_ASSERT_EQUAL_UINT(1, drain(r.gestures, out));
  TEST_ASSERT_EQUAL(GestureType::TripleTap, out[0].type);
  TEST_ASSERT_EQUAL_UINT32(1000 + 3 * 80 + 2 * 200, out[0].timestampMs);
}

static void test_four_or_more_taps_are_discarded() {
  {
    Rig r;
    r.start();
    taps(r, 4, 80, 150, 1000);
    GestureEvent out[16];
    TEST_ASSERT_EQUAL_UINT(0, drain(r.gestures, out));
    TEST_ASSERT_EQUAL_UINT32(1, r.gestures.status().discardedSequences);
    TEST_ASSERT_TRUE(r.gestures.idle());
  }
  {
    Rig r;
    r.start();
    taps(r, 7, 60, 100, 1000);
    GestureEvent out[16];
    TEST_ASSERT_EQUAL_UINT(0, drain(r.gestures, out));
    TEST_ASSERT_EQUAL_UINT32(1, r.gestures.status().discardedSequences);
  }
}

static void test_tap_length_boundary() {
  {  // 250 ms: still a tap (two of them make a double tap)
    Rig r;
    r.start();
    taps(r, 2, 250, 150, 1000);
    GestureEvent out[16];
    TEST_ASSERT_EQUAL_UINT(1, drain(r.gestures, out));
    TEST_ASSERT_EQUAL(GestureType::DoubleTap, out[0].type);
  }
  {  // 251 ms: no tap, only the "incomplete hold" hint
    Rig r;
    r.start();
    r.holdFor(true, 251);
    r.holdFor(false, 1000);
    GestureEvent out[16];
    TEST_ASSERT_EQUAL_UINT(1, drain(r.gestures, out));
    TEST_ASSERT_EQUAL(GestureType::IncompleteHold, out[0].type);
  }
  {  // a 251 ms second press ends the sequence: no photo, no Tap
    Rig r;
    r.start();
    r.tap(100, 150);
    r.holdFor(true, 251);
    r.holdFor(false, 1000);
    GestureEvent out[16];
    TEST_ASSERT_EQUAL_UINT(1, drain(r.gestures, out));
    TEST_ASSERT_EQUAL(GestureType::IncompleteHold, out[0].type);
    TEST_ASSERT_EQUAL_UINT32(1, r.gestures.status().cancelledSequences);
  }
}

static void test_tap_gap_boundary() {
  {  // next press 300 ms after the release: the same sequence
    Rig r;
    r.start();
    taps(r, 2, 100, 300, 1000);
    GestureEvent out[16];
    TEST_ASSERT_EQUAL_UINT(1, drain(r.gestures, out));
    TEST_ASSERT_EQUAL(GestureType::DoubleTap, out[0].type);
  }
  {  // 301 ms: two separate single taps (no photo)
    Rig r;
    r.start();
    taps(r, 2, 100, 301, 1000);
    GestureEvent out[16];
    TEST_ASSERT_EQUAL_UINT(2, drain(r.gestures, out));
    TEST_ASSERT_EQUAL(GestureType::Tap, out[0].type);
    TEST_ASSERT_EQUAL(GestureType::Tap, out[1].type);
    TEST_ASSERT_EQUAL_UINT32(1100, out[0].timestampMs);
    TEST_ASSERT_EQUAL_UINT32(1100 + 301 + 100, out[1].timestampMs);
  }
  {  // 299 ms: the same sequence
    Rig r;
    r.start();
    taps(r, 3, 100, 299, 1000);
    GestureEvent out[16];
    TEST_ASSERT_EQUAL_UINT(1, drain(r.gestures, out));
    TEST_ASSERT_EQUAL(GestureType::TripleTap, out[0].type);
  }
}

static void test_long_press_fires_once_while_held_at_1000_ms() {
  Rig r;
  r.start();
  r.hold(true, 2019);  // 1000 + 1000 + 20 - 1: not yet
  GestureEvent g;
  TEST_ASSERT_FALSE(r.gestures.popEvent(g));
  TEST_ASSERT_TRUE(r.gestures.pressPending());
  r.runTo(2020);
  TEST_ASSERT_TRUE(r.gestures.popEvent(g));
  TEST_ASSERT_EQUAL(GestureType::LongPress, g.type);
  TEST_ASSERT_EQUAL_UINT32(2000, g.timestampMs);
  TEST_ASSERT_FALSE(r.gestures.pressPending());  // held, but already reported
  TEST_ASSERT_FALSE(r.gestures.idle());
  r.hold(true, 12000);  // ten more seconds held: no repeat
  TEST_ASSERT_FALSE(r.gestures.popEvent(g));
  r.hold(false, 13000);  // the release adds nothing either
  TEST_ASSERT_FALSE(r.gestures.popEvent(g));
  TEST_ASSERT_TRUE(r.gestures.idle());
}

static void test_long_press_length_boundary() {
  {  // released after exactly 1000 ms: one LongPress (decided at the release)
    Rig r;
    r.start();
    r.hold(true, 1999);
    r.hold(false, 4000);
    GestureEvent out[16];
    TEST_ASSERT_EQUAL_UINT(1, drain(r.gestures, out));
    TEST_ASSERT_EQUAL(GestureType::LongPress, out[0].type);
    TEST_ASSERT_EQUAL_UINT32(2000, out[0].timestampMs);
  }
  {  // 999 ms: not a long press (the settle time lets the release arrive first)
    Rig r;
    r.start();
    r.holdFor(true, 999);
    r.holdFor(false, 3000);
    GestureEvent out[16];
    TEST_ASSERT_EQUAL_UINT(1, drain(r.gestures, out));
    TEST_ASSERT_EQUAL(GestureType::IncompleteHold, out[0].type);
  }
}

static void test_release_and_hold_again_gives_a_second_long_press() {
  // Start, release, stop: each 1 s hold is its own gesture.
  Rig r;
  r.start();
  r.holdFor(true, 1500);
  r.holdFor(false, 700);
  GestureEvent out[16];
  TEST_ASSERT_EQUAL_UINT(1, drain(r.gestures, out));
  TEST_ASSERT_EQUAL(GestureType::LongPress, out[0].type);
  r.holdFor(true, 1500);
  TEST_ASSERT_EQUAL_UINT(1, drain(r.gestures, out));
  TEST_ASSERT_EQUAL(GestureType::LongPress, out[0].type);
  TEST_ASSERT_EQUAL_UINT32(1000 + 1500 + 700 + 1000, out[0].timestampMs);
  r.holdFor(false, 1000);
  TEST_ASSERT_EQUAL_UINT(0, drain(r.gestures, out));
}

static void test_long_press_cancels_waiting_taps() {
  {  // tap, tap, hold: LongPress only, the double tap is cancelled
    Rig r;
    r.start();
    r.tap(100, 150);
    r.tap(100, 150);
    r.holdFor(true, 1200);
    r.holdFor(false, 1000);
    GestureEvent out[16];
    TEST_ASSERT_EQUAL_UINT(1, drain(r.gestures, out));
    TEST_ASSERT_EQUAL(GestureType::LongPress, out[0].type);
    TEST_ASSERT_EQUAL_UINT32(1, r.gestures.status().cancelledSequences);
  }
  {  // the same when the hold is only decided at its release (late update)
    FakeTouchInput input;
    TouchManager touch(&input);
    TouchGesture gestures(&touch);
    touch.begin();
    gestures.begin();
    uint32_t t = 0;
    input.high = true;
    for (; t < 100; ++t) touch.update(t);
    input.high = false;
    for (; t < 250; ++t) touch.update(t);
    input.high = true;
    for (; t < 1500; ++t) touch.update(t);  // 1250 ms press
    input.high = false;
    for (; t < 1600; ++t) touch.update(t);
    gestures.update(t);
    GestureEvent out[16];
    TEST_ASSERT_EQUAL_UINT(1, drain(gestures, out));
    TEST_ASSERT_EQUAL(GestureType::LongPress, out[0].type);
    TEST_ASSERT_EQUAL_UINT32(250 + 1000, out[0].timestampMs);
    TEST_ASSERT_EQUAL_UINT32(1, gestures.status().cancelledSequences);
  }
}

static void test_completed_tap_before_a_long_press_is_kept() {
  // A tap whose gap had passed before the next press is a finished single
  // tap (no action), not a waiting one: it is reported, then the LongPress.
  Rig r;
  r.start();
  r.tap(100, 400);
  r.holdFor(true, 1100);
  r.holdFor(false, 500);
  GestureEvent out[16];
  TEST_ASSERT_EQUAL_UINT(2, drain(r.gestures, out));
  TEST_ASSERT_EQUAL(GestureType::Tap, out[0].type);
  TEST_ASSERT_EQUAL(GestureType::LongPress, out[1].type);
  TEST_ASSERT_EQUAL_UINT32(0, r.gestures.status().cancelledSequences);
}

static void test_bounce_inside_a_press_is_ignored() {
  // A 5 ms dropout in the middle of a hold is a glitch (debounce 20 ms): the
  // press stays one press and becomes one LongPress, not two taps.
  Rig r;
  r.start();
  r.holdFor(true, 600);
  r.holdFor(false, 5);
  r.holdFor(true, 600);
  r.holdFor(false, 500);
  GestureEvent out[16];
  TEST_ASSERT_EQUAL_UINT(1, drain(r.gestures, out));
  TEST_ASSERT_EQUAL(GestureType::LongPress, out[0].type);
  TEST_ASSERT_EQUAL_UINT32(1000 + 1000, out[0].timestampMs);
}

static void test_gestures_across_millis_wrap() {
  Rig r;
  r.now = 0xFFFFFF00u;  // the double tap and the long press both cross 2^32
  r.start();
  r.tap(100, 100);
  r.tap(100, 400);
  r.holdFor(true, 1100);
  r.holdFor(false, 100);
  GestureEvent out[16];
  TEST_ASSERT_EQUAL_UINT(2, drain(r.gestures, out));
  TEST_ASSERT_EQUAL(GestureType::DoubleTap, out[0].type);
  TEST_ASSERT_EQUAL_UINT32(static_cast<uint32_t>(0xFFFFFF00u + 300u), out[0].timestampMs);
  TEST_ASSERT_EQUAL(GestureType::LongPress, out[1].type);
  TEST_ASSERT_EQUAL_UINT32(static_cast<uint32_t>(0xFFFFFF00u + 700u + 1000u), out[1].timestampMs);
}

static void test_short_press_across_millis_wrap_is_not_a_long_press() {
  // A wrap must never make a short press look like a long one.
  Rig r;
  r.now = 0xFFFFFFF0u;
  r.start();
  r.holdFor(true, 600);
  r.holdFor(false, 1000);
  GestureEvent out[16];
  TEST_ASSERT_EQUAL_UINT(1, drain(r.gestures, out));
  TEST_ASSERT_EQUAL(GestureType::IncompleteHold, out[0].type);
}

static void test_update_time_before_an_event_never_fires_early() {
  // TouchGesture may be given a `now` older than an event's timestamp (the
  // caller read the clock before the event was stamped). Elapsed time is then
  // 0, never a wrapped ~2^32 ms: no instant LongPress, no early tap decision.
  FakeTouchInput input;
  TouchManager touch(&input);
  TouchGesture gestures(&touch);
  touch.begin();
  gestures.begin();
  uint32_t t = 0;
  for (; t < 100; ++t) touch.update(t);
  input.high = true;
  for (; t < 150; ++t) touch.update(t);  // press stamped at 100
  gestures.update(90);
  GestureEvent g;
  TEST_ASSERT_FALSE(gestures.popEvent(g));
  TEST_ASSERT_TRUE(gestures.pressPending());
  input.high = false;
  for (; t < 300; ++t) touch.update(t);  // released at 150: one tap
  gestures.update(120);
  TEST_ASSERT_FALSE(gestures.popEvent(g));
  TEST_ASSERT_FALSE(gestures.idle());  // still waiting for a second tap
  gestures.update(150 + 321);
  TEST_ASSERT_TRUE(gestures.popEvent(g));
  TEST_ASSERT_EQUAL(GestureType::Tap, g.type);
}

static void test_touch_manager_restart_cancels_waiting_taps() {
  Rig r;
  r.start();
  r.tap(100, 50);  // one tap, still waiting
  r.input.configureOk = false;
  TEST_ASSERT_EQUAL(TouchError::InputConfigFailed, r.touch.begin());
  r.holdFor(false, 1000);
  GestureEvent out[16];
  TEST_ASSERT_EQUAL_UINT(0, drain(r.gestures, out));
  TEST_ASSERT_EQUAL_UINT32(1, r.gestures.status().cancelledSequences);
  TEST_ASSERT_TRUE(r.gestures.idle());
}

static void test_gesture_queue_overflow_keeps_oldest() {
  Rig r;
  r.start();
  for (size_t i = 0; i < TouchGesture::kEventQueueCapacity + 2; ++i) {
    r.holdFor(true, 1100);  // one long press each, never popped
    r.holdFor(false, 100);
  }
  TEST_ASSERT_EQUAL_UINT32(2, r.gestures.status().droppedEvents);
  GestureEvent out[16];
  TEST_ASSERT_EQUAL_UINT(TouchGesture::kEventQueueCapacity, drain(r.gestures, out));
  TEST_ASSERT_EQUAL_UINT32(1000 + 1000, out[0].timestampMs);  // the first one is kept
}

static void test_discard_queued_keeps_press_in_progress() {
  Rig r;
  r.start();
  r.tap(100, 400);
  r.tap(100, 400);
  r.holdFor(true, 200);  // a press in progress
  TEST_ASSERT_EQUAL_UINT(2, r.gestures.discardQueued());
  r.holdFor(false, 400);
  GestureEvent out[16];
  TEST_ASSERT_EQUAL_UINT(1, drain(r.gestures, out));
  TEST_ASSERT_EQUAL(GestureType::Tap, out[0].type);
}

static void test_late_gesture_update_gives_same_result() {
  // TouchManager runs every millisecond, TouchGesture only once at the end:
  // decisions use the events' timestamps, so the result is the same.
  FakeTouchInput input;
  TouchManager touch(&input);
  TouchGesture gestures(&touch);
  touch.begin();
  gestures.begin();
  uint32_t t = 0;
  input.high = true;
  for (; t < 100; ++t) touch.update(t);  // tap 1: 0..99
  input.high = false;
  for (; t < 250; ++t) touch.update(t);
  input.high = true;
  for (; t < 350; ++t) touch.update(t);  // tap 2: 250..349
  input.high = false;
  for (; t < 750; ++t) touch.update(t);  // 400 ms gap: the double tap is complete
  input.high = true;
  for (; t < 1900; ++t) touch.update(t);  // 1150 ms press
  input.high = false;
  for (; t < 2000; ++t) touch.update(t);
  gestures.update(t);
  GestureEvent out[16];
  TEST_ASSERT_EQUAL_UINT(2, drain(gestures, out));
  TEST_ASSERT_EQUAL(GestureType::DoubleTap, out[0].type);
  TEST_ASSERT_EQUAL_UINT32(350, out[0].timestampMs);
  TEST_ASSERT_EQUAL(GestureType::LongPress, out[1].type);
  TEST_ASSERT_EQUAL_UINT32(750 + 1000, out[1].timestampMs);
}


// ---------------- Edge log (interrupt path) ----------------

namespace {

// Test double: an input with an edge log, as GpioTouchInput's interrupt
// fills it. edge() logs a level change at time t and moves the pin there.
class EdgeTouchInput : public ITouchInput {
 public:
  EdgeTouchInput() : high(false) {}
  bool configure() override { return true; }
  bool readLevelHigh() override { return high; }
  bool popEdge(bool& levelHigh, uint32_t& timestampMs) override {
    return ring.pop(levelHigh, timestampMs);
  }
  uint32_t edgeOverflows() const override { return ring.overflows(); }
  void edge(bool level, uint32_t t) {
    high = level;
    ring.push(level, t);
  }
  TouchEdgeRing<config::kTouchEdgeRing> ring;
  bool high;
};

struct EdgeRig {
  EdgeTouchInput input;
  TouchManager touch;
  TouchGesture gestures;
  EdgeRig() : input(), touch(&input), gestures(&touch) {
    TEST_ASSERT_EQUAL(TouchError::None, touch.begin());
    TEST_ASSERT_EQUAL(GestureError::None, gestures.begin());
  }
  // One main-loop iteration at `now` (after a stall of any length).
  void loopAt(uint32_t now) {
    touch.update(now);
    gestures.update(now);
  }
  // Main-loop iterations every millisecond from `from` to `to` inclusive.
  void loopEveryMs(uint32_t from, uint32_t to) {
    for (uint32_t t = from; t <= to; ++t) loopAt(t);
  }
};

size_t drainTouch(TouchManager& touch, TouchEvent* out, size_t capacity) {
  size_t n = 0;
  TouchEvent e;
  while (n < capacity && touch.popEvent(e)) out[n++] = e;
  return n;
}

}  // namespace

static void test_edge_ring_is_fifo_and_counts_overflow() {
  TouchEdgeRing<8> ring;
  bool level = false;
  uint32_t t = 0;
  TEST_ASSERT_FALSE(ring.pop(level, t));
  for (uint32_t round = 0; round < 3; ++round) {  // the counters wrap the slots
    for (uint32_t i = 0; i < 8; ++i) TEST_ASSERT_TRUE(ring.push((i % 2) == 0, round * 100 + i));
    TEST_ASSERT_EQUAL_UINT32(8, ring.size());
    TEST_ASSERT_FALSE(ring.push(true, 999));  // full: dropped and counted
    TEST_ASSERT_EQUAL_UINT32(round + 1, ring.overflows());
    for (uint32_t i = 0; i < 8; ++i) {
      TEST_ASSERT_TRUE(ring.pop(level, t));
      TEST_ASSERT_EQUAL((i % 2) == 0, level);
      TEST_ASSERT_EQUAL_UINT32(round * 100 + i, t);  // oldest first, in order
    }
    TEST_ASSERT_FALSE(ring.pop(level, t));
  }
  ring.push(true, 1);
  ring.push(false, 2);
  ring.discardAll();
  TEST_ASSERT_EQUAL_UINT32(0, ring.size());
  TEST_ASSERT_TRUE(ring.push(true, 3));  // kept after the discard
  TEST_ASSERT_TRUE(ring.pop(level, t));
  TEST_ASSERT_EQUAL_UINT32(3, t);
}

static void test_edges_are_replayed_in_order_with_their_own_times() {
  EdgeRig r;
  r.loopEveryMs(1000, 1050);
  r.input.edge(true, 1100);
  r.input.edge(false, 1180);
  r.input.edge(true, 1300);
  r.input.edge(false, 1390);
  r.touch.update(2000);  // one update after a 950 ms stall
  TouchEvent e[8];
  TEST_ASSERT_EQUAL_UINT(4, drainTouch(r.touch, e, 8));
  TEST_ASSERT_EQUAL(TouchEventType::TouchDown, e[0].type);
  TEST_ASSERT_EQUAL_UINT32(1100, e[0].timestampMs);
  TEST_ASSERT_EQUAL(TouchEventType::TouchUp, e[1].type);
  TEST_ASSERT_EQUAL_UINT32(1180, e[1].timestampMs);
  TEST_ASSERT_EQUAL(TouchEventType::TouchDown, e[2].type);
  TEST_ASSERT_EQUAL_UINT32(1300, e[2].timestampMs);
  TEST_ASSERT_EQUAL(TouchEventType::TouchUp, e[3].type);
  TEST_ASSERT_EQUAL_UINT32(1390, e[3].timestampMs);
  TEST_ASSERT_EQUAL_UINT32(4, r.touch.status().edgesReplayed);
}

static void test_stall_does_not_stretch_taps_or_gaps() {
  // A double tap made entirely while the main loop is blocked (a photo save
  // or a video finalize): with the edge log it is still a double tap.
  EdgeRig r;
  r.loopEveryMs(1000, 1050);
  r.input.edge(true, 1100);
  r.input.edge(false, 1180);
  r.input.edge(true, 1300);
  r.input.edge(false, 1390);
  r.loopAt(2000);
  GestureEvent out[16];
  TEST_ASSERT_EQUAL_UINT(1, drain(r.gestures, out));
  TEST_ASSERT_EQUAL(GestureType::DoubleTap, out[0].type);
  TEST_ASSERT_EQUAL_UINT32(1390, out[0].timestampMs);

  // A 600 ms press inside a stall stays a 600 ms press (no hold, no tap),
  // and a short tap whose release falls in a stall stays short.
  r.input.edge(true, 2100);
  r.input.edge(false, 2700);
  r.loopAt(3500);
  TEST_ASSERT_EQUAL_UINT(1, drain(r.gestures, out));
  TEST_ASSERT_EQUAL(GestureType::IncompleteHold, out[0].type);
  TEST_ASSERT_EQUAL_UINT32(2700, out[0].timestampMs);
  r.input.edge(true, 3600);
  r.loopEveryMs(3600, 3650);
  r.input.edge(false, 3700);  // released 100 ms after the press...
  r.loopAt(4600);             // ...but the loop only runs again 900 ms later
  TEST_ASSERT_EQUAL_UINT(1, drain(r.gestures, out));
  TEST_ASSERT_EQUAL(GestureType::Tap, out[0].type);
  TEST_ASSERT_EQUAL_UINT32(3700, out[0].timestampMs);

  // A hold that starts in a stall still fires after 1 s of real time.
  r.input.edge(true, 5000);
  r.loopAt(5900);
  TEST_ASSERT_EQUAL_UINT(0, drain(r.gestures, out));
  r.loopAt(6100);
  TEST_ASSERT_EQUAL_UINT(1, drain(r.gestures, out));
  TEST_ASSERT_EQUAL(GestureType::LongPress, out[0].type);
  TEST_ASSERT_EQUAL_UINT32(6000, out[0].timestampMs);
}

static void test_glitch_is_rejected_from_edge_times() {
  EdgeRig r;
  for (uint32_t t = 1000; t <= 1050; ++t) r.touch.update(t);
  r.input.edge(true, 1100);
  r.input.edge(false, 1110);  // 10 ms: below the 20 ms stability time
  r.touch.update(1500);
  TouchEvent e[4];
  TEST_ASSERT_EQUAL_UINT(0, drainTouch(r.touch, e, 4));
  TEST_ASSERT_EQUAL_UINT32(1, r.touch.status().rejectedGlitches);
  r.input.edge(true, 1600);
  r.input.edge(false, 1620);  // exactly 20 ms: accepted
  r.touch.update(1700);
  TEST_ASSERT_EQUAL_UINT(2, drainTouch(r.touch, e, 4));
  TEST_ASSERT_EQUAL_UINT32(1600, e[0].timestampMs);
  TEST_ASSERT_EQUAL_UINT32(1620, e[1].timestampMs);
}

static void test_edge_overflow_resyncs_and_never_takes_a_photo() {
  EdgeRig r;
  r.loopEveryMs(1000, 1050);
  // First tap processed normally: a tap sequence is waiting.
  r.input.edge(true, 1100);
  r.loopEveryMs(1051, 1179);
  r.input.edge(false, 1180);
  r.loopEveryMs(1180, 1250);
  TEST_ASSERT_FALSE(r.gestures.idle());
  // During a stall: the second tap and then a burst that overflows the log.
  uint32_t t = 1300;
  for (uint32_t i = 0; i < config::kTouchEdgeRing + 4; ++i, t += 3) r.input.edge((i % 2) == 0, t);
  TEST_ASSERT_TRUE(r.input.ring.overflows() > 0);
  r.input.high = false;  // the pad is released when the loop runs again
  r.loopAt(2000);
  r.loopEveryMs(2001, 2600);
  GestureEvent out[16];
  TEST_ASSERT_EQUAL_UINT(0, drain(r.gestures, out));  // no double tap, no photo
  TEST_ASSERT_EQUAL_UINT32(1, r.touch.status().edgeOverflows);
  TEST_ASSERT_EQUAL_UINT32(1, r.gestures.status().touchDiscontinuities);
  TEST_ASSERT_EQUAL_UINT32(1, r.gestures.status().cancelledSequences);
  TEST_ASSERT_TRUE(r.gestures.idle());
  TEST_ASSERT_EQUAL_UINT32(0, r.input.ring.size());  // the damaged log was discarded

  // Normal operation afterwards.
  r.input.edge(true, 3000);
  r.input.edge(false, 3100);
  r.input.edge(true, 3250);
  r.input.edge(false, 3350);
  r.loopAt(4000);
  TEST_ASSERT_EQUAL_UINT(1, drain(r.gestures, out));
  TEST_ASSERT_EQUAL(GestureType::DoubleTap, out[0].type);
}

static void test_edge_overflow_while_touched_gives_no_events_for_that_touch() {
  EdgeRig r;
  r.loopEveryMs(1000, 1050);
  uint32_t t = 1100;
  for (uint32_t i = 0; i < config::kTouchEdgeRing + 2; ++i, t += 3) r.input.edge((i % 2) == 0, t);
  r.input.high = true;  // held when the loop runs again
  r.loopAt(1500);
  TEST_ASSERT_TRUE(r.touch.isTouched());
  r.loopEveryMs(1501, 3000);  // held 1.5 s more: not a long press (no TouchDown)
  r.input.edge(false, 3001);
  r.loopEveryMs(3001, 3500);
  GestureEvent out[16];
  TEST_ASSERT_EQUAL_UINT(0, drain(r.gestures, out));
  TouchEvent e[4];
  TEST_ASSERT_EQUAL_UINT(0, drainTouch(r.touch, e, 4));
}

static void test_sampling_is_the_fallback_when_no_edge_is_logged() {
  EdgeRig r;
  uint32_t t = 1000;
  for (; t <= 1050; ++t) r.touch.update(t);
  r.input.high = true;  // the pin changed, but no edge was logged
  for (; t <= 1100; ++t) r.touch.update(t);
  r.input.high = false;
  for (; t <= 1150; ++t) r.touch.update(t);
  TouchEvent e[4];
  TEST_ASSERT_EQUAL_UINT(2, drainTouch(r.touch, e, 4));
  TEST_ASSERT_EQUAL_UINT32(1051, e[0].timestampMs);  // dated by the first sample
  TEST_ASSERT_EQUAL_UINT32(1101, e[1].timestampMs);
  TEST_ASSERT_EQUAL_UINT32(0, r.touch.status().edgesReplayed);
}

static void test_lost_touch_events_cancel_the_waiting_sequence() {
  FakeTouchInput input;
  TouchManager touch(&input);
  TouchGesture gestures(&touch);
  touch.begin();
  gestures.begin();
  uint32_t t = 0;
  input.high = true;
  for (; t < 100; ++t) { touch.update(t); gestures.update(t); }
  input.high = false;
  for (; t < 150; ++t) { touch.update(t); gestures.update(t); }  // one tap waiting
  // TouchGesture does not run while TouchManager fills and overflows its queue.
  for (size_t i = 0; i < TouchManager::kEventQueueCapacity + 2; ++i) {
    input.high = (i % 2) == 0;
    for (uint32_t end = t + 25; t < end; ++t) touch.update(t);
  }
  TEST_ASSERT_TRUE(touch.status().droppedEvents > 0);
  input.high = false;
  for (uint32_t end = t + 600; t < end; ++t) { touch.update(t); gestures.update(t); }
  GestureEvent out[16];
  TEST_ASSERT_EQUAL_UINT(0, drain(gestures, out));
  TEST_ASSERT_EQUAL_UINT32(1, gestures.status().touchDiscontinuities);
}

int main(int, char**) {
  UNITY_BEGIN();
  RUN_TEST(test_touch_init_errors);
  RUN_TEST(test_touch_debounce_and_event_timestamps);
  RUN_TEST(test_touch_glitch_is_rejected);
  RUN_TEST(test_touch_held_at_begin_gives_no_events_until_released);
  RUN_TEST(test_touch_queue_overflow_counts_drops);
  RUN_TEST(test_gesture_init_errors_and_defaults);
  RUN_TEST(test_single_tap_is_reported_only_after_the_gap);
  RUN_TEST(test_double_tap_is_one_gesture_after_the_gap);
  RUN_TEST(test_triple_tap_never_produces_a_double_tap);
  RUN_TEST(test_four_or_more_taps_are_discarded);
  RUN_TEST(test_tap_length_boundary);
  RUN_TEST(test_tap_gap_boundary);
  RUN_TEST(test_long_press_fires_once_while_held_at_1000_ms);
  RUN_TEST(test_long_press_length_boundary);
  RUN_TEST(test_release_and_hold_again_gives_a_second_long_press);
  RUN_TEST(test_long_press_cancels_waiting_taps);
  RUN_TEST(test_completed_tap_before_a_long_press_is_kept);
  RUN_TEST(test_bounce_inside_a_press_is_ignored);
  RUN_TEST(test_gestures_across_millis_wrap);
  RUN_TEST(test_short_press_across_millis_wrap_is_not_a_long_press);
  RUN_TEST(test_update_time_before_an_event_never_fires_early);
  RUN_TEST(test_touch_manager_restart_cancels_waiting_taps);
  RUN_TEST(test_gesture_queue_overflow_keeps_oldest);
  RUN_TEST(test_discard_queued_keeps_press_in_progress);
  RUN_TEST(test_late_gesture_update_gives_same_result);
  RUN_TEST(test_edge_ring_is_fifo_and_counts_overflow);
  RUN_TEST(test_edges_are_replayed_in_order_with_their_own_times);
  RUN_TEST(test_stall_does_not_stretch_taps_or_gaps);
  RUN_TEST(test_glitch_is_rejected_from_edge_times);
  RUN_TEST(test_edge_overflow_resyncs_and_never_takes_a_photo);
  RUN_TEST(test_edge_overflow_while_touched_gives_no_events_for_that_touch);
  RUN_TEST(test_sampling_is_the_fallback_when_no_edge_is_logged);
  RUN_TEST(test_lost_touch_events_cancel_the_waiting_sequence);
  return UNITY_END();
}
