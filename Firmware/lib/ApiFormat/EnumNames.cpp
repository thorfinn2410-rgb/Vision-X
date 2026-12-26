// VisionX V1 - Module 20: enum names. Pure C++11.
//
// Every switch lists all enumerators without a default, so -Wall reports a
// new enumerator that has no name yet; values outside the enum fall through
// to "Unknown".
#include "EnumNames.h"

#include <string.h>

namespace visionx {

namespace {
const char kUnknown[] = "Unknown";
}  // namespace

const char* cameraStateName(CameraState v) {
  switch (v) {
    case CameraState::NotInitialized: return "NotInitialized";
    case CameraState::Ready: return "Ready";
    case CameraState::InitFailed: return "InitFailed";
    case CameraState::ModeError: return "ModeError";
  }
  return kUnknown;
}

const char* cameraErrorName(CameraError v) {
  switch (v) {
    case CameraError::None: return "None";
    case CameraError::NotReady: return "NotReady";
    case CameraError::PsramUnavailable: return "PsramUnavailable";
    case CameraError::DriverInitFailed: return "DriverInitFailed";
    case CameraError::DriverDeinitFailed: return "DriverDeinitFailed";
    case CameraError::FrameHeld: return "FrameHeld";
    case CameraError::CaptureFailed: return "CaptureFailed";
    case CameraError::InvalidFrame: return "InvalidFrame";
    case CameraError::NoFrame: return "NoFrame";
    case CameraError::ResolutionFailed: return "ResolutionFailed";
  }
  return kUnknown;
}

const char* storageStateName(StorageState v) {
  switch (v) {
    case StorageState::NotMounted: return "NotMounted";
    case StorageState::Ready: return "Ready";
    case StorageState::MediaError: return "MediaError";
  }
  return kUnknown;
}

const char* storageResultName(StorageResult v) {
  switch (v) {
    case StorageResult::Ok: return "Ok";
    case StorageResult::NotReady: return "NotReady";
    case StorageResult::InvalidArgument: return "InvalidArgument";
    case StorageResult::NotJpeg: return "NotJpeg";
    case StorageResult::InvalidName: return "InvalidName";
    case StorageResult::NotFound: return "NotFound";
    case StorageResult::InsufficientSpace: return "InsufficientSpace";
    case StorageResult::SequenceExhausted: return "SequenceExhausted";
    case StorageResult::BusInitFailed: return "BusInitFailed";
    case StorageResult::InUse: return "InUse";
    case StorageResult::MountFailed: return "MountFailed";
    case StorageResult::DirectoryError: return "DirectoryError";
    case StorageResult::MediaError: return "MediaError";
    case StorageResult::VerifyFailed: return "VerifyFailed";
    case StorageResult::IoError: return "IoError";
    case StorageResult::LimitReached: return "LimitReached";
  }
  return kUnknown;
}

const char* storageCardTypeName(StorageCardType v) {
  switch (v) {
    case StorageCardType::None: return "None";
    case StorageCardType::Mmc: return "Mmc";
    case StorageCardType::Sd: return "Sd";
    case StorageCardType::Sdhc: return "Sdhc";
    case StorageCardType::Unknown: return "Unknown";
  }
  return kUnknown;
}

const char* displayStateName(DisplayState v) {
  switch (v) {
    case DisplayState::NotInitialized: return "NotInitialized";
    case DisplayState::Ready: return "Ready";
    case DisplayState::InitFailed: return "InitFailed";
    case DisplayState::RenderFailed: return "RenderFailed";
  }
  return kUnknown;
}

const char* displayErrorName(DisplayError v) {
  switch (v) {
    case DisplayError::None: return "None";
    case DisplayError::NoBackend: return "NoBackend";
    case DisplayError::DeviceNotResponding: return "DeviceNotResponding";
    case DisplayError::InitFailed: return "InitFailed";
    case DisplayError::RenderFailed: return "RenderFailed";
  }
  return kUnknown;
}

const char* touchStateName(TouchState v) {
  switch (v) {
    case TouchState::NotInitialized: return "NotInitialized";
    case TouchState::Ready: return "Ready";
    case TouchState::InitFailed: return "InitFailed";
  }
  return kUnknown;
}

const char* touchErrorName(TouchError v) {
  switch (v) {
    case TouchError::None: return "None";
    case TouchError::NoInput: return "NoInput";
    case TouchError::InputConfigFailed: return "InputConfigFailed";
    case TouchError::UnsupportedOutputMode: return "UnsupportedOutputMode";
    case TouchError::InvalidConfiguration: return "InvalidConfiguration";
  }
  return kUnknown;
}

const char* gestureStateName(GestureState v) {
  switch (v) {
    case GestureState::NotInitialized: return "NotInitialized";
    case GestureState::Ready: return "Ready";
    case GestureState::InitFailed: return "InitFailed";
  }
  return kUnknown;
}

const char* gestureErrorName(GestureError v) {
  switch (v) {
    case GestureError::None: return "None";
    case GestureError::NoTouchManager: return "NoTouchManager";
    case GestureError::InvalidTiming: return "InvalidTiming";
  }
  return kUnknown;
}

const char* commResultName(CommResult v) {
  switch (v) {
    case CommResult::Ok: return "Ok";
    case CommResult::MessageComplete: return "MessageComplete";
    case CommResult::DuplicateIgnored: return "DuplicateIgnored";
    case CommResult::NotInitialized: return "NotInitialized";
    case CommResult::InvalidArgument: return "InvalidArgument";
    case CommResult::NoTransport: return "NoTransport";
    case CommResult::TransportNotReady: return "TransportNotReady";
    case CommResult::Busy: return "Busy";
    case CommResult::MessageTooLarge: return "MessageTooLarge";
    case CommResult::FrameTooLarge: return "FrameTooLarge";
    case CommResult::FrameTooShort: return "FrameTooShort";
    case CommResult::BadMagic: return "BadMagic";
    case CommResult::UnsupportedVersion: return "UnsupportedVersion";
    case CommResult::InvalidType: return "InvalidType";
    case CommResult::InvalidTransferId: return "InvalidTransferId";
    case CommResult::LengthMismatch: return "LengthMismatch";
    case CommResult::CrcMismatch: return "CrcMismatch";
    case CommResult::InvalidChunk: return "InvalidChunk";
    case CommResult::InconsistentTransfer: return "InconsistentTransfer";
    case CommResult::ReceiverBusy: return "ReceiverBusy";
    case CommResult::OutOfOrder: return "OutOfOrder";
    case CommResult::Timeout: return "Timeout";
    case CommResult::TransportFailed: return "TransportFailed";
    case CommResult::TransportLost: return "TransportLost";
    case CommResult::Cancelled: return "Cancelled";
  }
  return kUnknown;
}

const char* transitionResultName(TransitionResult v) {
  switch (v) {
    case TransitionResult::Accepted: return "Accepted";
    case TransitionResult::Ignored: return "Ignored";
    case TransitionResult::Rejected: return "Rejected";
    case TransitionResult::InvalidEvent: return "InvalidEvent";
  }
  return kUnknown;
}

const char* wifiStateName(WiFiState v) {
  switch (v) {
    case WiFiState::Stopped: return "Stopped";
    case WiFiState::StationIdle: return "StationIdle";
    case WiFiState::StationConnecting: return "StationConnecting";
    case WiFiState::StationConnected: return "StationConnected";
    case WiFiState::AccessPointStarting: return "AccessPointStarting";
    case WiFiState::AccessPointActive: return "AccessPointActive";
    case WiFiState::Failed: return "Failed";
  }
  return kUnknown;
}

const char* wifiErrorName(WiFiError v) {
  switch (v) {
    case WiFiError::None: return "None";
    case WiFiError::InvalidSsid: return "InvalidSsid";
    case WiFiError::InvalidPassphrase: return "InvalidPassphrase";
    case WiFiError::DriverInUse: return "DriverInUse";
    case WiFiError::ResourceInitFailed: return "ResourceInitFailed";
    case WiFiError::RadioStartFailed: return "RadioStartFailed";
    case WiFiError::ConfigRejected: return "ConfigRejected";
    case WiFiError::StationStartFailed: return "StationStartFailed";
    case WiFiError::AccessPointStartTimeout: return "AccessPointStartTimeout";
    case WiFiError::AccessPointStopped: return "AccessPointStopped";
    case WiFiError::ShutdownFailed: return "ShutdownFailed";
    case WiFiError::ScanFailed: return "ScanFailed";
  }
  return kUnknown;
}

const char* networkPolicyStateName(NetworkPolicyState v) {
  switch (v) {
    case NetworkPolicyState::NoNetworks: return "NoNetworks";
    case NetworkPolicyState::Waiting: return "Waiting";
    case NetworkPolicyState::Scanning: return "Scanning";
    case NetworkPolicyState::Connecting: return "Connecting";
    case NetworkPolicyState::Connected: return "Connected";
  }
  return kUnknown;
}

const char* internetStateName(InternetState v) {
  switch (v) {
    case InternetState::Unknown: return "Unknown";
    case InternetState::Testing: return "Testing";
    case InternetState::Reachable: return "Reachable";
    case InternetState::Unreachable: return "Unreachable";
  }
  return kUnknown;
}

const char* setupPhaseName(SetupPhase v) {
  switch (v) {
    case SetupPhase::Off: return "Off";
    case SetupPhase::Scanning: return "Scanning";
    case SetupPhase::Starting: return "Starting";
    case SetupPhase::Active: return "Active";
    case SetupPhase::Failed: return "Failed";
  }
  return kUnknown;
}

const char* networkModeName(NetworkMode v) {
  switch (v) {
    case NetworkMode::Automatic: return "automatic";
    case NetworkMode::PhonePriority: return "phonePriority";
    case NetworkMode::Manual: return "manual";
  }
  return kUnknown;
}

bool parseNetworkMode(const char* text, NetworkMode& out) {
  if (text == nullptr) {
    return false;
  }
  if (strcmp(text, "automatic") == 0 || strcmp(text, "auto") == 0) {
    out = NetworkMode::Automatic;
    return true;
  }
  if (strcmp(text, "phonePriority") == 0 || strcmp(text, "phone") == 0) {
    out = NetworkMode::PhonePriority;
    return true;
  }
  if (strcmp(text, "manual") == 0) {
    out = NetworkMode::Manual;
    return true;
  }
  return false;
}

const char* errorCodeName(ErrorSource source, uint16_t code) {
  // Codes come from uint8_t enums; anything larger is not one of their values.
  if (code > 0xFF) {
    return kUnknown;
  }
  const uint8_t c = static_cast<uint8_t>(code);
  switch (source) {
    case ErrorSource::Controller: return "";
    case ErrorSource::Display: return displayErrorName(static_cast<DisplayError>(c));
    case ErrorSource::Touch: return touchErrorName(static_cast<TouchError>(c));
    case ErrorSource::Gesture: return gestureErrorName(static_cast<GestureError>(c));
    case ErrorSource::Camera: return cameraErrorName(static_cast<CameraError>(c));
    case ErrorSource::Storage: return storageResultName(static_cast<StorageResult>(c));
    case ErrorSource::Communication: return commResultName(static_cast<CommResult>(c));
    case ErrorSource::StateMachine: return transitionResultName(static_cast<TransitionResult>(c));
  }
  return kUnknown;
}

const char* apiEventName(ApiEventType v) {
  switch (v) {
    case ApiEventType::WifiConnected: return "WIFI_CONNECTED";
    case ApiEventType::WifiDisconnected: return "WIFI_DISCONNECTED";
    case ApiEventType::CaptureComplete: return "CAPTURE_COMPLETE";
    case ApiEventType::CaptureFailed: return "CAPTURE_FAILED";
    case ApiEventType::AnalyzeMedia: return "ANALYZE_MEDIA";
    case ApiEventType::DisplayUpdate: return "DISPLAY_UPDATE";
    case ApiEventType::StorageError: return "STORAGE_ERROR";
    case ApiEventType::EncoderRotation: return "ENCODER_ROTATION";
    case ApiEventType::EncoderClick: return "ENCODER_CLICK";
    case ApiEventType::EncoderLongPress: return "ENCODER_LONG_PRESS";
    case ApiEventType::VideoStarted: return "VIDEO_STARTED";
    case ApiEventType::VideoComplete: return "VIDEO_COMPLETE";
    case ApiEventType::VideoFailed: return "VIDEO_FAILED";
    case ApiEventType::DisplayPageRequest: return "DISPLAY_PAGE_REQUEST";
    case ApiEventType::VideoStopping: return "VIDEO_STOPPING";
  }
  return kUnknown;
}

const char* apiEventSourceName(ApiEventSource v) {
  switch (v) {
    case ApiEventSource::Device: return "device";
    case ApiEventSource::Touch: return "touch";
    case ApiEventSource::Encoder: return "encoder";
    case ApiEventSource::Dashboard: return "dashboard";
    case ApiEventSource::Phone: return "phone";
  }
  return kUnknown;
}

ApiStatusError apiStatusError(ApiStatus v) {
  switch (v) {
    case ApiStatus::Busy:
      return {"409 Conflict", "Busy", "Device is busy"};
    case ApiStatus::Fault:
      return {"503 Service Unavailable", "Fault",
              "Device is in Fault; recover it with a 1 s touch hold or an encoder long press"};
    case ApiStatus::NotReady:
      return {"503 Service Unavailable", "StorageNotReady", "The microSD card is not ready"};
    case ApiStatus::NotFound:
      return {"404 Not Found", "NotFound", "Not found"};
    case ApiStatus::InvalidArgument:
      return {"400 Bad Request", "InvalidArgument", "Invalid argument"};
    case ApiStatus::CaptureFailed:
      return {"500 Internal Server Error", "CaptureFailed", "The camera returned no usable JPEG"};
    case ApiStatus::SaveFailed:
      return {"500 Internal Server Error", "SaveFailed",
              "The photo could not be saved; no new image exists"};
    case ApiStatus::StorageFull:
      return {"507 Insufficient Storage", "StorageFull", "The microSD card is full"};
    case ApiStatus::MediaError:
      return {"500 Internal Server Error", "MediaError", "The microSD card reported an I/O error"};
    case ApiStatus::NotAllowed:
      return {"409 Conflict", "NotAllowed", "Not possible in the device's current state"};
    case ApiStatus::Timeout:
      return {"504 Gateway Timeout", "Timeout", "The device did not finish the request in time"};
    case ApiStatus::Unavailable:
      return {"503 Service Unavailable", "Unavailable", "Not available"};
    case ApiStatus::RateLimited:
      return {"429 Too Many Requests", "TooManyRequests", "Asked again too soon; try later"};
    case ApiStatus::Ok:
      break;
  }
  return {"500 Internal Server Error", "Internal", "Unexpected result"};
}

}  // namespace visionx
