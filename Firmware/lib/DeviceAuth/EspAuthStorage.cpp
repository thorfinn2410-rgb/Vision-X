// VisionX V1 - Module 23: NVS token storage and hardware randomness (ESP32 only).
#if defined(ARDUINO_ARCH_ESP32)

#include "EspAuthStorage.h"

#include <Preferences.h>

#include "freertos/FreeRTOS.h"

#include "esp_random.h"

namespace visionx {

namespace {
const char kAuthNamespace[] = "vx_auth";
const char kAuthKey[] = "token";
portMUX_TYPE gAuthLock = portMUX_INITIALIZER_UNLOCKED;
}  // namespace

void authLockEnter() {
  portENTER_CRITICAL(&gAuthLock);
}

void authLockExit() {
  portEXIT_CRITICAL(&gAuthLock);
}

bool PreferencesTokenStorage::load(char* out, size_t capacity) {
  Preferences prefs;
  if (!prefs.begin(kAuthNamespace, true)) {
    return false;  // namespace not created yet
  }
  const size_t n = prefs.getString(kAuthKey, out, capacity);
  prefs.end();
  return n > 0;
}

bool PreferencesTokenStorage::save(const char* token) {
  Preferences prefs;
  if (!prefs.begin(kAuthNamespace, false)) {
    return false;
  }
  const bool ok = prefs.putString(kAuthKey, token) > 0;
  prefs.end();
  return ok;
}

void EspRandomSource::fill(uint8_t* buffer, size_t length) {
  esp_fill_random(buffer, length);
}

}  // namespace visionx

#endif  // ARDUINO_ARCH_ESP32
