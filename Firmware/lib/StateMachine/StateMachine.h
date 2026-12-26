// VisionX V1 - Module 10: StateMachine.
//
// The application's operating state and the rules for changing it: pure
// logic, no hardware, no side effects. VisionXController (Module 13) submits
// high-level events, reads the result and the new state, and performs the
// actual work through the managers. An accepted transition means "the
// application may now do this / considers this phase finished"; it is never
// proof that the camera, card or link succeeded.
//
// Deterministic: the same start state and the same ordered events always give
// the same results. One table (StateMachine.cpp) holds every allowed
// transition; anything not in it is Rejected and leaves the state unchanged.
//
// Pure C++11: no Arduino/ESP-IDF headers, no heap, no mutable global state
// (only immutable internal transition and name tables), no Serial output, no
// time. Not thread-safe: one task (the main loop / controller).
#pragma once

#include <stdint.h>

namespace visionx {

// V1 operating states (proposed minimal model; see README).
enum class OperatingState : uint8_t {
  Booting,       // initial state: the controller is starting the modules
  Idle,          // ready for a new operation
  Capturing,     // a photo is being taken
  Saving,        // the captured photo is being written to storage
  Transferring,  // a stored photo is being sent to the phone
  Recording,     // a video is being recorded (the camera and the card are in use)
  Fault,         // a failure the controller considers fatal; waits for recovery
};

// High-level events from VisionXController. Values at or above kSystemEventCount
// (e.g. from a bad cast) are invalid.
enum class SystemEvent : uint8_t {
  StartupCompleted,   // all modules required for Idle started
  CaptureRequested,   // user (touch/encoder) or phone asked for a photo
  CaptureCompleted,   // a JPEG frame was captured and is held for saving
  CaptureFailed,      // the capture did not produce a usable frame
  SaveCompleted,      // the photo was saved (StorageManager reported Ok)
  SaveFailed,         // the save failed; no new image exists
  TransferRequested,  // the phone asked for a stored photo
  TransferCompleted,  // the photo was handed over completely (per CommunicationManager)
  TransferFailed,     // the transfer failed or was cancelled
  FatalError,         // the controller decided the system cannot continue
  RecoveryRequested,  // the controller starts a recovery attempt from Fault
  RecordRequested,    // the dashboard asked for a video recording
  RecordCompleted,    // the video file was finalized (StorageManager reported Ok)
  RecordFailed,       // the recording failed or was discarded; no new video exists
};

constexpr uint8_t kOperatingStateCount = 7;
constexpr uint8_t kSystemEventCount = 14;
static_assert(static_cast<uint8_t>(OperatingState::Fault) + 1 == kOperatingStateCount,
              "kOperatingStateCount must match OperatingState");
static_assert(static_cast<uint8_t>(SystemEvent::RecordFailed) + 1 == kSystemEventCount,
              "kSystemEventCount must match SystemEvent");

enum class TransitionResult : uint8_t {
  Accepted,      // the state changed to the rule's next state
  Ignored,       // allowed, but its effect already holds (FatalError in Fault); no change
  Rejected,      // not allowed in the current state; no change
  InvalidEvent,  // not a defined SystemEvent value; no change
};

class StateMachine {
 public:
  // Starts in Booting. No initialization call is needed.
  StateMachine();

  OperatingState state() const;

  // Applies the table: Accepted (state changed), Ignored, Rejected or
  // InvalidEvent (state unchanged). Never changes the state otherwise and
  // never processes a follow-up event by itself.
  TransitionResult handleEvent(SystemEvent event);

  // What handleEvent(event) would return now, without changing anything.
  // On Accepted, *next (if not null) receives the state it would move to;
  // otherwise *next receives the current state.
  TransitionResult check(SystemEvent event, OperatingState* next) const;

  // Diagnostic names ("Idle", "CaptureRequested", ...); "Invalid" for values
  // outside the enums. Static strings, never null.
  static const char* stateName(OperatingState state);
  static const char* eventName(SystemEvent event);

 private:
  OperatingState state_;
};

}  // namespace visionx
