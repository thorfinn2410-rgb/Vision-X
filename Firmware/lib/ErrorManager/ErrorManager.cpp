// VisionX V1 - Module 14: ErrorManager. Pure C++11 fixed ring of error records.
#include "ErrorManager.h"
#include "Util.h"

namespace visionx {

constexpr size_t ErrorManager::kCapacity;

namespace {

static_assert(static_cast<uint8_t>(ErrorSource::StateMachine) + 1 == kErrorSourceCount,
              "kErrorSourceCount must match ErrorSource");
static_assert(static_cast<uint8_t>(ErrorSeverity::Critical) + 1 == kErrorSeverityCount,
              "kErrorSeverityCount must match ErrorSeverity");
static_assert(static_cast<uint8_t>(ErrorEvent::ResponseDropped) + 1 == kErrorEventCount,
              "kErrorEventCount must match ErrorEvent");
static_assert(ErrorManager::kCapacity > 0, "the ring needs at least one record");

const char* const kSourceNames[kErrorSourceCount] = {
    "Controller", "Display", "Touch", "Gesture", "Camera", "Storage", "Communication", "StateMachine",
};
const char* const kSeverityNames[kErrorSeverityCount] = {"Warning", "Error", "Critical"};
const char* const kEventNames[kErrorEventCount] = {
    "InitFailed", "CaptureFailed", "SaveFailed", "TransitionRefused", "ResponseDropped",
};

ErrorStats emptyStats() {
  ErrorStats s;
  s.recorded = 0;
  s.overwritten = 0;
  s.rejected = 0;
  s.warnings = 0;
  s.errors = 0;
  s.criticals = 0;
  return s;
}

}  // namespace

ErrorManager::ErrorManager() : records_(), head_(0), count_(0), stats_(emptyStats()) {}

bool ErrorManager::record(ErrorSource source, ErrorSeverity severity, ErrorEvent event,
                          uint16_t code, uint16_t detail, uint32_t timeMs) {
  // Validate everything before changing anything.
  if (static_cast<uint8_t>(source) >= kErrorSourceCount ||
      static_cast<uint8_t>(severity) >= kErrorSeverityCount ||
      static_cast<uint8_t>(event) >= kErrorEventCount) {
    saturatingIncrement(stats_.rejected);
    return false;
  }

  size_t slot;
  if (count_ < kCapacity) {
    slot = (head_ + count_) % kCapacity;
    ++count_;
  } else {
    slot = head_;  // full: replace the oldest
    head_ = (head_ + 1) % kCapacity;
    saturatingIncrement(stats_.overwritten);
  }

  saturatingIncrement(stats_.recorded);
  ErrorRecord& r = records_[slot];
  r.sequence = stats_.recorded;
  r.timeMs = timeMs;
  r.source = source;
  r.severity = severity;
  r.event = event;
  r.code = code;
  r.detail = detail;

  if (severity == ErrorSeverity::Warning) {
    saturatingIncrement(stats_.warnings);
  } else if (severity == ErrorSeverity::Error) {
    saturatingIncrement(stats_.errors);
  } else {
    saturatingIncrement(stats_.criticals);
  }
  return true;
}

size_t ErrorManager::count() const {
  return count_;
}

bool ErrorManager::get(size_t index, ErrorRecord& out) const {
  if (index >= count_) {
    return false;  // never exposes a slot that was not written
  }
  out = records_[(head_ + index) % kCapacity];
  return true;
}

bool ErrorManager::latest(ErrorRecord& out) const {
  if (count_ == 0) {
    return false;
  }
  return get(count_ - 1, out);
}

ErrorStats ErrorManager::stats() const {
  return stats_;
}

const char* ErrorManager::sourceName(ErrorSource source) {
  const uint8_t index = static_cast<uint8_t>(source);
  return (index < kErrorSourceCount) ? kSourceNames[index] : "Invalid";
}

const char* ErrorManager::severityName(ErrorSeverity severity) {
  const uint8_t index = static_cast<uint8_t>(severity);
  return (index < kErrorSeverityCount) ? kSeverityNames[index] : "Invalid";
}

const char* ErrorManager::eventName(ErrorEvent event) {
  const uint8_t index = static_cast<uint8_t>(event);
  return (index < kErrorEventCount) ? kEventNames[index] : "Invalid";
}

}  // namespace visionx
