// VisionX V1 - device identity: deviceId = "vx-" + the 12 lowercase hex
// digits of the factory base MAC (protocol: GET /api/info, DEVICE_CONNECTED,
// mDNS TXT "id"). Stable for the life of the board.
//
// formatDeviceId() is pure C++11 (host-tested). readDeviceId() exists on the
// ESP32 only: it READS the factory MAC from eFuse block 0
// (esp_efuse_mac_get_default, ESP-IDF 4.4); nothing is ever written to
// eFuses. It keeps no state, so any task may call it.
#pragma once

#include <stddef.h>
#include <stdint.h>
#include <stdio.h>

#if defined(ARDUINO_ARCH_ESP32)
#include "esp_mac.h"
#endif

namespace visionx {

constexpr size_t kDeviceIdLength = 15;  // "vx-" + 12 hex digits

inline void formatDeviceId(const uint8_t (&mac)[6], char (&out)[kDeviceIdLength + 1]) {
  snprintf(out, sizeof(out), "vx-%02x%02x%02x%02x%02x%02x", mac[0], mac[1], mac[2], mac[3],
           mac[4], mac[5]);
}

#if defined(ARDUINO_ARCH_ESP32)
// False (out = "") if the eFuse MAC could not be read (its CRC failed).
inline bool readDeviceId(char (&out)[kDeviceIdLength + 1]) {
  uint8_t mac[6] = {0, 0, 0, 0, 0, 0};
  if (esp_efuse_mac_get_default(mac) != ESP_OK) {
    out[0] = '\0';
    return false;
  }
  formatDeviceId(mac, out);
  return true;
}
#endif

}  // namespace visionx
