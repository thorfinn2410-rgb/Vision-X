// VisionX V1 - Module 16: NVS storage for NetworkStore, ESP32 implementation.
//
// Built for the ESP32 target only, so that host tests of NetworkStore do not
// compile Arduino code (PlatformIO builds every source of a library once any
// of its headers is included).
#if defined(ARDUINO_ARCH_ESP32)

#include "PreferencesNetworkPersistence.h"

#include <Preferences.h>

namespace visionx {

namespace {
const char kNamespace[] = "vx_net";
const char kKey[] = "table";
}  // namespace

bool PreferencesNetworkPersistence::load(void* blob, size_t size) {
  Preferences prefs;
  // Read-only begin() fails when the namespace does not exist yet (first boot).
  if (!prefs.begin(kNamespace, true)) {
    return false;
  }
  const bool ok = prefs.getBytesLength(kKey) == size && prefs.getBytes(kKey, blob, size) == size;
  prefs.end();
  return ok;
}

bool PreferencesNetworkPersistence::save(const void* blob, size_t size) {
  Preferences prefs;
  if (!prefs.begin(kNamespace, false)) {
    return false;
  }
  const bool ok = prefs.putBytes(kKey, blob, size) == size;
  prefs.end();
  return ok;
}

}  // namespace visionx

#endif  // ARDUINO_ARCH_ESP32
