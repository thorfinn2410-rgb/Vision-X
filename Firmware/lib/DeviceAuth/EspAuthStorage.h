#pragma once
// VisionX V1 - Module 23: ESP32 storage and randomness for DeviceAuth.
//
// PreferencesTokenStorage keeps the token in the NVS namespace "vx_auth"
// (key "token"). EspRandomSource uses esp_fill_random(), which is a true
// random source while the radio is on (HttpApi creates the token only after
// Wi-Fi has started). Definitions are built for the ESP32 target only.

#include "DeviceAuth.h"

namespace visionx {

class PreferencesTokenStorage : public ITokenStorage {
 public:
  bool load(char* out, size_t capacity) override;
  bool save(const char* token) override;
};

class EspRandomSource : public IRandomSource {
 public:
  void fill(uint8_t* buffer, size_t length) override;
};

// DeviceAuth is single-task. Every caller outside the main loop (HttpApi on
// the server task, BleLink on its worker task) and the main loop's own
// rotation and display calls hold this spinlock around RAM-only DeviceAuth
// operations (never around NVS writes).
void authLockEnter();
void authLockExit();

}  // namespace visionx
