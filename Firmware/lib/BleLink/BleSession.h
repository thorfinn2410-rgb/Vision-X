#pragma once
// VisionX V1 - Module 24b: the BLE request protocol (pure C++11).
//
// One authenticated Bluetooth client at a time. Requests and responses are
// UTF-8 JSON messages carried by BleFraming:
//
//   request   {"v":1,"id":7,"op":"display","text":"Hi","durationMs":5000}
//   response  {"id":7,"ok":true,"result":{...}}
//             {"id":7,"ok":false,"status":409,"error":{"code":"Busy","message":"..."}}
//   event     {"event":"CAPTURE_COMPLETE",...}   (the WebSocket event JSON)
//
// Operations: info, auth, ping (allowed before authentication); status,
// capture, display, videoStart, videoStop, photos (after it). Results and
// error codes are those of the HTTP API (same JSON writers, same
// apiStatusError() table), so a client can share its parsing code.
//
// Authentication uses the HTTP API's pairing code (DeviceAuth through the
// backend). The presented code is kept for the session and checked again
// before every command, so `auth new` ends a Bluetooth session too. It is
// wiped when the link ends. Never logged.

#include <stddef.h>
#include <stdint.h>

#include "ApiBridge.h"
#include "DeviceAuth.h"
#include "Json.h"

namespace visionx {

constexpr uint8_t kBleProtocolVersion = 1;
constexpr size_t kBlePhotoListLimit = 10;

// Writes "protocol" (this JSON request protocol, kBleProtocolVersion) and
// "framing" (BleFraming's ble::kFrameVersion), two separate versions. Used by
// both the session's info response and the GATT Info characteristic, so the
// two always report the same values.
void writeBleVersionFields(JsonWriter& w);

// What BleSession needs from the firmware; BleLink implements it with
// ApiBridge and DeviceAuth, tests with a fake.
class IBleBackend {
 public:
  virtual ~IBleBackend() {}
  virtual ApiStatus call(const ApiRequest& request, ApiResponse& response, uint32_t timeoutMs) = 0;
  virtual bool readSnapshot(DeviceSnapshot& out) = 0;
  virtual ApiClientActivity clientActivity() = 0;
  virtual bool hasToken() = 0;
  virtual AuthCheck checkToken(const char* token, size_t length, uint32_t nowMs) = 0;
  virtual uint32_t retryAfterMs(uint32_t nowMs) = 0;
  // An authenticated client exists (events are queued for it) or not.
  virtual void setSubscribed(bool subscribed) = 0;
};

class BleSession {
 public:
  static constexpr uint32_t kRequestTimeoutMs = 5000;   // as HttpApi
  static constexpr uint32_t kCaptureTimeoutMs = 18000;  // as HttpApi

  explicit BleSession(IBleBackend& backend);

  BleSession(const BleSession&) = delete;
  BleSession& operator=(const BleSession&) = delete;

  // Handles one complete request message. Writes the response into out and
  // returns its length (0 only if out is too small for any response).
  // *justAuthenticated (if not null) is set when this request authenticated
  // the session (the caller then sends the DEVICE_CONNECTED event).
  size_t handle(const char* request, size_t length, uint32_t nowMs, char* out, size_t capacity,
                bool* justAuthenticated);

  bool authenticated() const { return authenticated_; }

  // Checks the stored code again (BleLink calls this before forwarding
  // events, so `auth new` also stops the event stream of a client that sends
  // no commands). False, and the session reset, when it is no longer valid.
  bool revalidate(uint32_t nowMs) { return stillAuthorized(nowMs); }

  // The link ended: forget the session and wipe the stored code.
  void reset();

 private:
  bool stillAuthorized(uint32_t nowMs);

  IBleBackend& backend_;
  bool authenticated_;
  char token_[DeviceAuth::kMaxPresentedLength + 1];
  size_t tokenLength_;
  ApiRequest request_;
  StorageImageInfo photos_[kBlePhotoListLimit];
};

}  // namespace visionx
