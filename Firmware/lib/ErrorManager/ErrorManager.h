// VisionX V1 - Module 14: ErrorManager.
//
// A small diagnostic recorder: a fixed ring of the most recent error records,
// in chronological order, plus saturating counters. VisionXController reports
// failures at the point where their outcome is known; ErrorManager only
// stores them. It never decides anything: no StateMachine events, no Fault,
// no restarts, no manager calls, and it does not change any operation result.
// A record is not a Fault: StateMachine stays the only source of the
// operating state.
//
// Each record keeps the reporting module's own error value (`code`), not a
// new universal code space; `event` says what kind of failure it was.
//
// Pure C++11: no Arduino/ESP-IDF headers, no heap, no strings, no Serial
// output, no time source (the caller passes its timestamp). Not thread-safe:
// one task (the main loop / controller).
#pragma once

#include <stddef.h>
#include <stdint.h>

namespace visionx {

// The module whose failure is recorded. Values at or above kErrorSourceCount
// (e.g. from a bad cast) are invalid.
enum class ErrorSource : uint8_t {
  Controller,     // VisionXController itself (no native code)
  Display,        // code: DisplayError
  Touch,          // code: TouchError
  Gesture,        // code: GestureError
  Camera,         // code: CameraError
  Storage,        // code: StorageResult
  Communication,  // code: CommResult
  StateMachine,   // code: TransitionResult, detail: SystemEvent
};
constexpr uint8_t kErrorSourceCount = 8;

enum class ErrorSeverity : uint8_t {
  Warning,   // an optional part is missing or a single response was lost; the device keeps working
  Error,     // an operation failed; the device returns to a working state
  Critical,  // the controller enters (or tried to enter) Fault, or its state flow broke
};
constexpr uint8_t kErrorSeverityCount = 3;

enum class ErrorEvent : uint8_t {
  InitFailed,         // begin() of the source module failed
  CaptureFailed,      // captureJpeg() failed
  SaveFailed,         // saveJpeg() failed (Critical when the card is in MediaError)
  TransitionRefused,  // StateMachine refused an event the controller's flow requires
  ResponseDropped,    // CommunicationManager permanently refused a phone response (detail: message type)
};
constexpr uint8_t kErrorEventCount = 5;

struct ErrorRecord {
  uint32_t sequence;       // 1, 2, 3, ... in recording order (saturates); gaps show overwritten records
  uint32_t timeMs;         // caller-supplied timestamp (VisionXController: its nowMs)
  ErrorSource source;
  ErrorSeverity severity;
  ErrorEvent event;
  uint16_t code;           // the source module's own enum value (0 for Controller)
  uint16_t detail;         // extra context defined per event (see the enum comments), else 0
};

struct ErrorStats {
  uint32_t recorded;     // records accepted since construction (saturates)
  uint32_t overwritten;  // oldest records replaced because the ring was full (saturates)
  uint32_t rejected;     // record() calls refused for invalid enum values (saturates)
  uint32_t warnings;     // accepted records per severity (saturate)
  uint32_t errors;
  uint32_t criticals;
};

class ErrorManager {
 public:
  // Ring size: 32 records x 16 bytes = 512 bytes.
  static constexpr size_t kCapacity = 32;

  // Empty history, all counters zero.
  ErrorManager();

  // One history and one set of counters per object: no copies.
  ErrorManager(const ErrorManager&) = delete;
  ErrorManager& operator=(const ErrorManager&) = delete;

  // Appends one record. When the ring is full, the oldest record is replaced
  // and counted in `overwritten`. Returns false (nothing stored, `rejected`
  // counted) if source, severity or event is not a defined value. Constant
  // time; never calls another module.
  bool record(ErrorSource source, ErrorSeverity severity, ErrorEvent event, uint16_t code,
              uint16_t detail, uint32_t timeMs);

  // Number of retained records (0 ... kCapacity).
  size_t count() const;

  // Retained record by age: index 0 is the oldest, count() - 1 the newest.
  // Returns false and leaves `out` unchanged when index >= count().
  bool get(size_t index, ErrorRecord& out) const;

  // The newest record; false (out unchanged) when there is none.
  bool latest(ErrorRecord& out) const;

  ErrorStats stats() const;

  // Short fixed names for diagnostics output (e.g. by main.cpp); "Invalid" for
  // undefined values.
  static const char* sourceName(ErrorSource source);
  static const char* severityName(ErrorSeverity severity);
  static const char* eventName(ErrorEvent event);

 private:
  ErrorRecord records_[kCapacity];
  size_t head_;   // index of the oldest retained record
  size_t count_;  // retained records
  ErrorStats stats_;
};

}  // namespace visionx
