// VisionX V1 - Module 24c: BleLink start order. See BleStartup.h.
#include "BleStartup.h"

namespace visionx {

BleStartupResult runBleStartup(IBleStartupSteps& steps) {
  if (!steps.createWorker()) {
    return BleStartupResult::WorkerFailed;
  }
  if (!steps.startStack()) {
    steps.deleteWorker();
    return BleStartupResult::StackFailed;
  }
  if (!steps.buildService()) {
    steps.deleteWorker();
    return BleStartupResult::ServiceFailed;
  }
  steps.startAdvertising();
  return BleStartupResult::Started;
}

const char* bleStartupFailureText(BleStartupResult result) {
  switch (result) {
    case BleStartupResult::Started: return "";
    case BleStartupResult::WorkerFailed: return "worker task not created";
    case BleStartupResult::StackFailed: return "Bluetooth stack did not start";
    case BleStartupResult::ServiceFailed: return "GATT service not created";
  }
  return "unknown";
}

}  // namespace visionx
