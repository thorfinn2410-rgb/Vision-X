// Module 10 host tests: StateMachine transition table, check() vs
// handleEvent(), invalid values and names.
#include <string.h>
#include <unity.h>

#include "StateMachine.h"

using namespace visionx;

void setUp() {}
void tearDown() {}

namespace {

// Drives a fresh machine into `target` through accepted events only.
void reach(StateMachine& sm, OperatingState target) {
  if (target == OperatingState::Booting) {
    return;
  }
  if (target == OperatingState::Fault) {
    TEST_ASSERT_EQUAL(TransitionResult::Accepted, sm.handleEvent(SystemEvent::FatalError));
    return;
  }
  TEST_ASSERT_EQUAL(TransitionResult::Accepted, sm.handleEvent(SystemEvent::StartupCompleted));
  if (target == OperatingState::Capturing || target == OperatingState::Saving) {
    TEST_ASSERT_EQUAL(TransitionResult::Accepted, sm.handleEvent(SystemEvent::CaptureRequested));
  }
  if (target == OperatingState::Saving) {
    TEST_ASSERT_EQUAL(TransitionResult::Accepted, sm.handleEvent(SystemEvent::CaptureCompleted));
  }
  if (target == OperatingState::Transferring) {
    TEST_ASSERT_EQUAL(TransitionResult::Accepted, sm.handleEvent(SystemEvent::TransferRequested));
  }
  if (target == OperatingState::Recording) {
    TEST_ASSERT_EQUAL(TransitionResult::Accepted, sm.handleEvent(SystemEvent::RecordRequested));
  }
  TEST_ASSERT_EQUAL(target, sm.state());
}

struct Expected {
  OperatingState from;
  SystemEvent event;
  TransitionResult result;
  OperatingState to;
};

// The documented V1 table (lib/StateMachine/README.md), written out
// independently of StateMachine.cpp. Every pair not listed must be Rejected.
const Expected kAllowed[] = {
    {OperatingState::Booting, SystemEvent::StartupCompleted, TransitionResult::Accepted,
     OperatingState::Idle},
    {OperatingState::Booting, SystemEvent::FatalError, TransitionResult::Accepted,
     OperatingState::Fault},
    {OperatingState::Idle, SystemEvent::CaptureRequested, TransitionResult::Accepted,
     OperatingState::Capturing},
    {OperatingState::Idle, SystemEvent::TransferRequested, TransitionResult::Accepted,
     OperatingState::Transferring},
    {OperatingState::Idle, SystemEvent::RecordRequested, TransitionResult::Accepted,
     OperatingState::Recording},
    {OperatingState::Idle, SystemEvent::FatalError, TransitionResult::Accepted,
     OperatingState::Fault},
    {OperatingState::Capturing, SystemEvent::CaptureCompleted, TransitionResult::Accepted,
     OperatingState::Saving},
    {OperatingState::Capturing, SystemEvent::CaptureFailed, TransitionResult::Accepted,
     OperatingState::Idle},
    {OperatingState::Capturing, SystemEvent::FatalError, TransitionResult::Accepted,
     OperatingState::Fault},
    {OperatingState::Saving, SystemEvent::SaveCompleted, TransitionResult::Accepted,
     OperatingState::Idle},
    {OperatingState::Saving, SystemEvent::SaveFailed, TransitionResult::Accepted,
     OperatingState::Idle},
    {OperatingState::Saving, SystemEvent::FatalError, TransitionResult::Accepted,
     OperatingState::Fault},
    {OperatingState::Transferring, SystemEvent::TransferCompleted, TransitionResult::Accepted,
     OperatingState::Idle},
    {OperatingState::Transferring, SystemEvent::TransferFailed, TransitionResult::Accepted,
     OperatingState::Idle},
    {OperatingState::Transferring, SystemEvent::FatalError, TransitionResult::Accepted,
     OperatingState::Fault},
    {OperatingState::Recording, SystemEvent::RecordCompleted, TransitionResult::Accepted,
     OperatingState::Idle},
    {OperatingState::Recording, SystemEvent::RecordFailed, TransitionResult::Accepted,
     OperatingState::Idle},
    {OperatingState::Recording, SystemEvent::FatalError, TransitionResult::Accepted,
     OperatingState::Fault},
    {OperatingState::Fault, SystemEvent::FatalError, TransitionResult::Ignored,
     OperatingState::Fault},
    {OperatingState::Fault, SystemEvent::RecoveryRequested, TransitionResult::Accepted,
     OperatingState::Booting},
};

bool lookup(OperatingState from, SystemEvent event, Expected& out) {
  for (size_t i = 0; i < sizeof(kAllowed) / sizeof(kAllowed[0]); ++i) {
    if (kAllowed[i].from == from && kAllowed[i].event == event) {
      out = kAllowed[i];
      return true;
    }
  }
  return false;
}

}  // namespace

static void test_starts_in_booting() {
  StateMachine sm;
  TEST_ASSERT_EQUAL(OperatingState::Booting, sm.state());
}

// Every (state, event) pair: check() and handleEvent() agree with the table,
// and only Accepted changes the state.
static void test_full_table() {
  for (uint8_t s = 0; s < kOperatingStateCount; ++s) {
    for (uint8_t e = 0; e < kSystemEventCount; ++e) {
      const OperatingState from = static_cast<OperatingState>(s);
      const SystemEvent event = static_cast<SystemEvent>(e);
      Expected want = {from, event, TransitionResult::Rejected, from};
      lookup(from, event, want);

      StateMachine sm;
      reach(sm, from);
      OperatingState next = OperatingState::Booting;
      TEST_ASSERT_EQUAL(want.result, sm.check(event, &next));
      TEST_ASSERT_EQUAL(want.to, next);
      TEST_ASSERT_EQUAL(from, sm.state());  // check() never changes the state

      TEST_ASSERT_EQUAL(want.result, sm.handleEvent(event));
      TEST_ASSERT_EQUAL(want.result == TransitionResult::Accepted ? want.to : from, sm.state());
    }
  }
}

static void test_check_accepts_null_next() {
  StateMachine sm;
  TEST_ASSERT_EQUAL(TransitionResult::Accepted, sm.check(SystemEvent::StartupCompleted, nullptr));
  TEST_ASSERT_EQUAL(TransitionResult::Rejected, sm.check(SystemEvent::SaveCompleted, nullptr));
  TEST_ASSERT_EQUAL(OperatingState::Booting, sm.state());
}

static void test_invalid_event_changes_nothing() {
  StateMachine sm;
  reach(sm, OperatingState::Idle);
  const SystemEvent bad = static_cast<SystemEvent>(kSystemEventCount);
  OperatingState next = OperatingState::Fault;
  TEST_ASSERT_EQUAL(TransitionResult::InvalidEvent, sm.check(bad, &next));
  TEST_ASSERT_EQUAL(OperatingState::Idle, next);
  TEST_ASSERT_EQUAL(TransitionResult::InvalidEvent, sm.handleEvent(bad));
  TEST_ASSERT_EQUAL(TransitionResult::InvalidEvent, sm.handleEvent(static_cast<SystemEvent>(255)));
  TEST_ASSERT_EQUAL(OperatingState::Idle, sm.state());
}

static void test_capture_cycle_and_recovery() {
  StateMachine sm;
  reach(sm, OperatingState::Idle);
  TEST_ASSERT_EQUAL(TransitionResult::Accepted, sm.handleEvent(SystemEvent::CaptureRequested));
  TEST_ASSERT_EQUAL(TransitionResult::Rejected, sm.handleEvent(SystemEvent::CaptureRequested));
  TEST_ASSERT_EQUAL(TransitionResult::Accepted, sm.handleEvent(SystemEvent::CaptureCompleted));
  TEST_ASSERT_EQUAL(TransitionResult::Accepted, sm.handleEvent(SystemEvent::SaveFailed));
  TEST_ASSERT_EQUAL(OperatingState::Idle, sm.state());
  TEST_ASSERT_EQUAL(TransitionResult::Accepted, sm.handleEvent(SystemEvent::FatalError));
  TEST_ASSERT_EQUAL(TransitionResult::Ignored, sm.handleEvent(SystemEvent::FatalError));
  TEST_ASSERT_EQUAL(TransitionResult::Rejected, sm.handleEvent(SystemEvent::CaptureRequested));
  TEST_ASSERT_EQUAL(TransitionResult::Accepted, sm.handleEvent(SystemEvent::RecoveryRequested));
  TEST_ASSERT_EQUAL(OperatingState::Booting, sm.state());
  TEST_ASSERT_EQUAL(TransitionResult::Accepted, sm.handleEvent(SystemEvent::StartupCompleted));
  TEST_ASSERT_EQUAL(OperatingState::Idle, sm.state());
}

static void test_names() {
  TEST_ASSERT_EQUAL_STRING("Booting", StateMachine::stateName(OperatingState::Booting));
  TEST_ASSERT_EQUAL_STRING("Fault", StateMachine::stateName(OperatingState::Fault));
  TEST_ASSERT_EQUAL_STRING("Invalid",
                           StateMachine::stateName(static_cast<OperatingState>(kOperatingStateCount)));
  TEST_ASSERT_EQUAL_STRING("StartupCompleted",
                           StateMachine::eventName(SystemEvent::StartupCompleted));
  TEST_ASSERT_EQUAL_STRING("RecoveryRequested",
                           StateMachine::eventName(SystemEvent::RecoveryRequested));
  TEST_ASSERT_EQUAL_STRING("Invalid",
                           StateMachine::eventName(static_cast<SystemEvent>(kSystemEventCount)));
  for (uint8_t s = 0; s < kOperatingStateCount; ++s) {
    const char* name = StateMachine::stateName(static_cast<OperatingState>(s));
    TEST_ASSERT_NOT_NULL(name);
    TEST_ASSERT_TRUE(strcmp(name, "Invalid") != 0);
  }
  for (uint8_t e = 0; e < kSystemEventCount; ++e) {
    const char* name = StateMachine::eventName(static_cast<SystemEvent>(e));
    TEST_ASSERT_NOT_NULL(name);
    TEST_ASSERT_TRUE(strcmp(name, "Invalid") != 0);
  }
}

int main(int, char**) {
  UNITY_BEGIN();
  RUN_TEST(test_starts_in_booting);
  RUN_TEST(test_full_table);
  RUN_TEST(test_check_accepts_null_next);
  RUN_TEST(test_invalid_event_changes_nothing);
  RUN_TEST(test_capture_cycle_and_recovery);
  RUN_TEST(test_names);
  return UNITY_END();
}
