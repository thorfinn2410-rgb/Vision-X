#pragma once
// VisionX V1 - Module 24c: the order in which BleLink starts (pure C++11).
//
//   1. the request worker task (idle until frames arrive)
//   2. the Bluetooth stack (controller + Bluedroid), checked to be running
//   3. the GATT server, service and characteristics
//   4. advertising, last
//
// Nothing is advertised unless every earlier step succeeded, so a phone never
// sees a VisionX service that cannot answer. A failure undoes what it can:
// the worker is deleted when the stack or the service could not be set up.
// The Bluetooth stack itself is not torn down after a failed service step
// (the Arduino BLE library cannot be initialized again in the same boot);
// it then runs without a service and without advertising. BleLink is started
// at most once per boot (main.cpp), so there is no retry.

#include <stdint.h>

namespace visionx {

class IBleStartupSteps {
 public:
  virtual ~IBleStartupSteps() {}
  virtual bool createWorker() = 0;
  virtual void deleteWorker() = 0;
  virtual bool startStack() = 0;    // true only if the stack actually runs
  virtual bool buildService() = 0;  // GATT server, service, characteristics, started
  virtual void startAdvertising() = 0;
};

enum class BleStartupResult : uint8_t {
  Started,
  WorkerFailed,   // no task: nothing else was touched
  StackFailed,    // controller or Bluedroid did not start; worker deleted
  ServiceFailed,  // GATT service not created; worker deleted, not advertising
};

BleStartupResult runBleStartup(IBleStartupSteps& steps);

// For the serial log and BleLinkStatus.notStartedReason ("" for Started).
const char* bleStartupFailureText(BleStartupResult result);

}  // namespace visionx
