// Module 3 host tests: QuadratureDecoder (the pure part of EncoderManager).
// EncoderManager itself is ESP32-only (GPIO and interrupts) and is not tested here.
#include <unity.h>

#include "QuadratureDecoder.h"

using namespace visionx;

void setUp() {}
void tearDown() {}

namespace {

typedef QuadratureDecoder Q;

// One full detent in the + direction: 11 -> 01 -> 00 -> 10 -> 11.
void forward(Q& q) {
  q.onState(Q::kState01);
  q.onState(Q::kState00);
  q.onState(Q::kState10);
  q.onState(Q::kState11);
}

// One full detent in the - direction: 11 -> 10 -> 00 -> 01 -> 11.
void backward(Q& q) {
  q.onState(Q::kState10);
  q.onState(Q::kState00);
  q.onState(Q::kState01);
  q.onState(Q::kState11);
}

}  // namespace

static void test_transition_directions() {
  TEST_ASSERT_EQUAL_INT8(1, Q::transitionDirection(Q::kState11, Q::kState01));
  TEST_ASSERT_EQUAL_INT8(1, Q::transitionDirection(Q::kState01, Q::kState00));
  TEST_ASSERT_EQUAL_INT8(1, Q::transitionDirection(Q::kState00, Q::kState10));
  TEST_ASSERT_EQUAL_INT8(1, Q::transitionDirection(Q::kState10, Q::kState11));
  TEST_ASSERT_EQUAL_INT8(-1, Q::transitionDirection(Q::kState01, Q::kState11));
  TEST_ASSERT_EQUAL_INT8(-1, Q::transitionDirection(Q::kState11, Q::kState10));
  TEST_ASSERT_EQUAL_INT8(0, Q::transitionDirection(Q::kState11, Q::kState11));  // unchanged
  TEST_ASSERT_EQUAL_INT8(0, Q::transitionDirection(Q::kState11, Q::kState00));  // both bits
  TEST_ASSERT_EQUAL_INT8(0, Q::transitionDirection(Q::kState01, Q::kState10));  // both bits
}

static void test_full_cycles_count_detents() {
  Q q;
  TEST_ASSERT_EQUAL_UINT8(Q::kRestState, q.state());
  forward(q);
  forward(q);
  TEST_ASSERT_EQUAL_INT32(2, q.takeDetents());
  TEST_ASSERT_EQUAL_INT32(0, q.takeDetents());  // cleared
  backward(q);
  TEST_ASSERT_EQUAL_INT32(-1, q.takeDetents());
  forward(q);
  backward(q);
  TEST_ASSERT_EQUAL_INT32(0, q.takeDetents());  // net zero
}

static void test_bounce_and_partial_turns_count_nothing() {
  Q q;
  // Contact bounce at rest: 11 -> 01 -> 11 -> 01 -> 11.
  q.onState(Q::kState01);
  q.onState(Q::kState11);
  q.onState(Q::kState01);
  q.onState(Q::kState11);
  // A half turn that comes back.
  q.onState(Q::kState01);
  q.onState(Q::kState00);
  q.onState(Q::kState01);
  q.onState(Q::kState11);
  TEST_ASSERT_EQUAL_INT32(0, q.pendingDetents());
}

static void test_cycle_with_missed_transitions_still_counts() {
  Q q;
  // 11 -> 01 -> 00 -> 11: the last step is an invalid jump (both bits), but two
  // net + transitions were seen before reaching rest.
  q.onState(Q::kState01);
  q.onState(Q::kState00);
  q.onState(Q::kState11);
  TEST_ASSERT_EQUAL_INT32(1, q.takeDetents());
  // An invalid jump in the middle (01 -> 10) adds nothing, but 11 -> 01 and
  // 10 -> 11 are still two net + transitions: one detent.
  q.onState(Q::kState01);
  q.onState(Q::kState10);
  q.onState(Q::kState11);
  TEST_ASSERT_EQUAL_INT32(1, q.takeDetents());
  // Only one transition, then straight back to rest: nothing is counted.
  q.onState(Q::kState01);
  q.onState(Q::kState11);
  TEST_ASSERT_EQUAL_INT32(0, q.takeDetents());
}

static void test_reset_and_pending_bound() {
  Q q;
  forward(q);
  q.reset(Q::kState00);
  TEST_ASSERT_EQUAL_UINT8(Q::kState00, q.state());
  TEST_ASSERT_EQUAL_INT32(0, q.pendingDetents());
  q.reset(Q::kRestState);
  for (int i = 0; i < Q::kMaxPendingDetents + 5; ++i) {
    forward(q);
  }
  TEST_ASSERT_EQUAL_INT32(Q::kMaxPendingDetents, q.takeDetents());
  for (int i = 0; i < Q::kMaxPendingDetents + 5; ++i) {
    backward(q);
  }
  TEST_ASSERT_EQUAL_INT32(-Q::kMaxPendingDetents, q.takeDetents());
}

int main(int, char**) {
  UNITY_BEGIN();
  RUN_TEST(test_transition_directions);
  RUN_TEST(test_full_cycles_count_detents);
  RUN_TEST(test_bounce_and_partial_turns_count_nothing);
  RUN_TEST(test_cycle_with_missed_transitions_still_counts);
  RUN_TEST(test_reset_and_pending_bound);
  return UNITY_END();
}
