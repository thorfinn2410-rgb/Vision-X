#pragma once
// VisionX V1 - wall-clock validity (header only, pure C++11).
//
// The ESP32 has no battery-backed clock: after power-on the system time
// starts near 1970 and becomes real only once SNTP has set it
// (NetworkSupervisor starts SNTP when station Wi-Fi is up). A time is
// treated as valid only from 2024-01-01T00:00:00Z on; anything earlier is
// "unknown", never reported as a capture time (capturedAt is then null).

#include <stdint.h>

namespace visionx {

constexpr int64_t kValidEpochFromSeconds = 1704067200;  // 2024-01-01T00:00:00Z

inline bool epochSecondsValid(int64_t epochSeconds) {
  return epochSeconds >= kValidEpochFromSeconds;
}

// Epoch milliseconds from a timeval-like pair; 0 when the time is not valid
// (0 is never a valid capture time, so it doubles as "unknown").
inline uint64_t validEpochMs(int64_t seconds, int64_t micros) {
  if (!epochSecondsValid(seconds) || micros < 0) {
    return 0;
  }
  return static_cast<uint64_t>(seconds) * 1000u + static_cast<uint64_t>(micros / 1000);
}

}  // namespace visionx
