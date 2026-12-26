#pragma once
// VisionX V1 - Module 16: NVS storage for NetworkStore (ESP32 only).
//
// Stores the table as one binary entry ("table") in the NVS namespace
// "vx_net" through the Arduino Preferences library. The definitions are built
// for the ESP32 target only; on the host, use a fake INetworkPersistence.

#include "NetworkStore.h"

namespace visionx {

class PreferencesNetworkPersistence : public INetworkPersistence {
 public:
  bool load(void* blob, size_t size) override;
  bool save(const void* blob, size_t size) override;
};

}  // namespace visionx
