// VisionX V1 - Module 10: StateMachine. Pure C++11, no hardware access.
#include "StateMachine.h"

#include <stddef.h>

namespace visionx {

namespace {

struct Rule {
  OperatingState from;
  SystemEvent event;
  OperatingState to;
  bool ignore;  // allowed, but no change (its effect already holds)
};

// The complete transition table. Each (from, event) pair appears at most once;
// every pair not listed is Rejected.
const Rule kRules[] = {
    {OperatingState::Booting, SystemEvent::StartupCompleted, OperatingState::Idle, false},
    {OperatingState::Booting, SystemEvent::FatalError, OperatingState::Fault, false},

    {OperatingState::Idle, SystemEvent::CaptureRequested, OperatingState::Capturing, false},
    {OperatingState::Idle, SystemEvent::TransferRequested, OperatingState::Transferring, false},
    {OperatingState::Idle, SystemEvent::RecordRequested, OperatingState::Recording, false},
    {OperatingState::Idle, SystemEvent::FatalError, OperatingState::Fault, false},

    {OperatingState::Capturing, SystemEvent::CaptureCompleted, OperatingState::Saving, false},
    {OperatingState::Capturing, SystemEvent::CaptureFailed, OperatingState::Idle, false},
    {OperatingState::Capturing, SystemEvent::FatalError, OperatingState::Fault, false},

    {OperatingState::Saving, SystemEvent::SaveCompleted, OperatingState::Idle, false},
    {OperatingState::Saving, SystemEvent::SaveFailed, OperatingState::Idle, false},
    {OperatingState::Saving, SystemEvent::FatalError, OperatingState::Fault, false},

    {OperatingState::Transferring, SystemEvent::TransferCompleted, OperatingState::Idle, false},
    {OperatingState::Transferring, SystemEvent::TransferFailed, OperatingState::Idle, false},
    {OperatingState::Transferring, SystemEvent::FatalError, OperatingState::Fault, false},

    {OperatingState::Recording, SystemEvent::RecordCompleted, OperatingState::Idle, false},
    {OperatingState::Recording, SystemEvent::RecordFailed, OperatingState::Idle, false},
    {OperatingState::Recording, SystemEvent::FatalError, OperatingState::Fault, false},

    {OperatingState::Fault, SystemEvent::FatalError, OperatingState::Fault, true},
    {OperatingState::Fault, SystemEvent::RecoveryRequested, OperatingState::Booting, false},
};

// Names in enum order; the static_asserts catch a missing or extra entry.
const char* const kStateNames[] = {
    "Booting", "Idle", "Capturing", "Saving", "Transferring", "Recording", "Fault",
};
static_assert(sizeof(kStateNames) / sizeof(kStateNames[0]) == kOperatingStateCount,
              "one name per OperatingState");

const char* const kEventNames[] = {
    "StartupCompleted", "CaptureRequested", "CaptureCompleted", "CaptureFailed",
    "SaveCompleted",    "SaveFailed",       "TransferRequested", "TransferCompleted",
    "TransferFailed",   "FatalError",       "RecoveryRequested", "RecordRequested",
    "RecordCompleted",  "RecordFailed",
};
static_assert(sizeof(kEventNames) / sizeof(kEventNames[0]) == kSystemEventCount,
              "one name per SystemEvent");

bool isValidEvent(SystemEvent event) {
  return static_cast<uint8_t>(event) < kSystemEventCount;
}

const Rule* findRule(OperatingState from, SystemEvent event) {
  for (size_t i = 0; i < sizeof(kRules) / sizeof(kRules[0]); ++i) {
    if (kRules[i].from == from && kRules[i].event == event) {
      return &kRules[i];
    }
  }
  return nullptr;
}

}  // namespace

StateMachine::StateMachine() : state_(OperatingState::Booting) {}

OperatingState StateMachine::state() const {
  return state_;
}

TransitionResult StateMachine::handleEvent(SystemEvent event) {
  OperatingState next = state_;
  const TransitionResult result = check(event, &next);
  if (result == TransitionResult::Accepted) {
    state_ = next;
  }
  return result;
}

TransitionResult StateMachine::check(SystemEvent event, OperatingState* next) const {
  if (next != nullptr) {
    *next = state_;
  }
  if (!isValidEvent(event)) {
    return TransitionResult::InvalidEvent;
  }
  const Rule* rule = findRule(state_, event);
  if (rule == nullptr) {
    return TransitionResult::Rejected;
  }
  if (rule->ignore) {
    return TransitionResult::Ignored;
  }
  if (next != nullptr) {
    *next = rule->to;
  }
  return TransitionResult::Accepted;
}

const char* StateMachine::stateName(OperatingState state) {
  const uint8_t index = static_cast<uint8_t>(state);
  return (index < kOperatingStateCount) ? kStateNames[index] : "Invalid";
}

const char* StateMachine::eventName(SystemEvent event) {
  const uint8_t index = static_cast<uint8_t>(event);
  return (index < kSystemEventCount) ? kEventNames[index] : "Invalid";
}

}  // namespace visionx
