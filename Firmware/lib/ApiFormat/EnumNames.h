#pragma once
// VisionX V1 - Module 20: the firmware's enum values as the strings the HTTP
// API and the serial console use. Each name is the enumerator's own name
// (API.md: "enum values are sent as strings that use the firmware's own enum
// names"); a value outside the enum gives "Unknown". Static strings, never
// null. Pure C++11.

#include <stdint.h>

#include "ApiBridge.h"
#include "CommProtocol.h"

namespace visionx {

const char* cameraStateName(CameraState v);
const char* cameraErrorName(CameraError v);
const char* storageStateName(StorageState v);
const char* storageResultName(StorageResult v);
const char* storageCardTypeName(StorageCardType v);
const char* displayStateName(DisplayState v);
const char* displayErrorName(DisplayError v);
const char* touchStateName(TouchState v);
const char* touchErrorName(TouchError v);
const char* gestureStateName(GestureState v);
const char* gestureErrorName(GestureError v);
const char* commResultName(CommResult v);
const char* transitionResultName(TransitionResult v);
const char* wifiStateName(WiFiState v);
const char* wifiErrorName(WiFiError v);
const char* networkPolicyStateName(NetworkPolicyState v);
const char* internetStateName(InternetState v);
const char* setupPhaseName(SetupPhase v);

// "automatic", "phonePriority", "manual" (the API's spelling).
const char* networkModeName(NetworkMode v);
bool parseNetworkMode(const char* text, NetworkMode& out);

// The name of an ErrorRecord's code, interpreted by its source ("" for
// Controller, which has no code space of its own).
const char* errorCodeName(ErrorSource source, uint16_t code);

// "CAPTURE_COMPLETE", ... and "touch", "encoder", ...
const char* apiEventName(ApiEventType v);
const char* apiEventSourceName(ApiEventSource v);

// How a bridge result that is not Ok is reported, shared by HttpApi and
// BleLink: the HTTP status line, the error code and a message.
struct ApiStatusError {
  const char* httpStatus;  // "409 Conflict"
  const char* code;        // "Busy"
  const char* message;
};
ApiStatusError apiStatusError(ApiStatus v);

}  // namespace visionx
