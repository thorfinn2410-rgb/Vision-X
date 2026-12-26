// VisionX V1 - Module 24b: the BLE request protocol. See BleSession.h.
#include "BleSession.h"

#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#include "ApiJson.h"
#include "BleFraming.h"
#include "EnumNames.h"
#include "Json.h"
#include "Util.h"
#include "config.h"

namespace visionx {

namespace {

struct Reply {
  char* out;
  size_t capacity;
  int64_t id;
};

size_t finish(JsonWriter& w) {
  return w.ok() ? w.length() : 0;
}

size_t sendError(const Reply& r, int status, const char* code, const char* message,
                 uint32_t retryAfterMs = 0) {
  JsonWriter w(r.out, r.capacity);
  w.beginObject();
  w.fieldInt("id", r.id);
  w.fieldBool("ok", false);
  w.fieldInt("status", status);
  w.key("error");
  w.beginObject();
  w.fieldString("code", code);
  w.fieldString("message", message);
  w.endObject();
  if (retryAfterMs != 0) {
    w.fieldUint("retryAfterS", (retryAfterMs + 999) / 1000);
  }
  w.endObject();
  return finish(w);
}

size_t sendStatusError(const Reply& r, ApiStatus status) {
  const ApiStatusError e = apiStatusError(status);
  return sendError(r, atoi(e.httpStatus), e.code, e.message);
}

// {"id":..,"ok":true,"result": then the caller writes the result value.
void beginOk(JsonWriter& w, const Reply& r) {
  w.beginObject();
  w.fieldInt("id", r.id);
  w.fieldBool("ok", true);
  w.key("result");
}

// The same fields as GET /api/info (deviceId, cardId, bootId, time from the
// controller's snapshot; null before the first one), plus the BLE fields.
void writeInfo(JsonWriter& w, bool paired, const DeviceSnapshot* snapshot, uint32_t nowMs) {
  w.beginObject();
  writeInfoFields(w, paired, snapshot != nullptr ? snapshot->deviceId : nullptr, snapshot, nowMs);
  w.fieldString("transport", "ble");
  writeBleVersionFields(w);
  w.endObject();
}

}  // namespace

void writeBleVersionFields(JsonWriter& w) {
  w.fieldUint("protocol", kBleProtocolVersion);
  w.fieldUint("framing", ble::kFrameVersion);
}

BleSession::BleSession(IBleBackend& backend)
    : backend_(backend), authenticated_(false), tokenLength_(0) {
  memset(token_, 0, sizeof(token_));
  memset(&request_, 0, sizeof(request_));
  memset(photos_, 0, sizeof(photos_));
}

void BleSession::reset() {
  if (authenticated_) {
    backend_.setSubscribed(false);
  }
  authenticated_ = false;
  secureZero(token_, sizeof(token_));
  tokenLength_ = 0;
}

bool BleSession::stillAuthorized(uint32_t nowMs) {
  if (!authenticated_) {
    return false;
  }
  if (backend_.checkToken(token_, tokenLength_, nowMs) == AuthCheck::Ok) {
    return true;
  }
  reset();  // the code was replaced (`auth new`)
  return false;
}

size_t BleSession::handle(const char* request, size_t length, uint32_t nowMs, char* out,
                          size_t capacity, bool* justAuthenticated) {
  if (justAuthenticated != nullptr) {
    *justAuthenticated = false;
  }
  Reply r = {out, capacity, 0};
  int64_t id = 0;
  if (JsonReader::getInt(request, length, "id", id) && id >= 0 && id <= 0xFFFF) {
    r.id = id;
  }
  int64_t version = 0;
  if (!JsonReader::getInt(request, length, "v", version)) {
    return sendError(r, 400, "InvalidRequest", "A JSON object with \"v\", \"id\" and \"op\" is expected");
  }
  if (version != kBleProtocolVersion) {
    return sendError(r, 400, "UnsupportedVersion", "This firmware speaks BLE protocol version 1");
  }
  char op[16];
  bool cut = false;
  if (!JsonReader::getString(request, length, "op", op, sizeof(op), &cut) || cut) {
    return sendError(r, 400, "InvalidRequest", "\"op\" is missing");
  }

  // ---- before authentication ----
  if (strcmp(op, "info") == 0) {
    DeviceSnapshot snapshot;
    const bool known = backend_.readSnapshot(snapshot);
    JsonWriter w(out, capacity);
    beginOk(w, r);
    writeInfo(w, backend_.hasToken(), known ? &snapshot : nullptr, nowMs);
    w.endObject();
    return finish(w);
  }
  if (strcmp(op, "ping") == 0) {
    JsonWriter w(out, capacity);
    beginOk(w, r);
    w.beginObject();
    w.fieldBool("pong", true);
    w.endObject();
    w.endObject();
    return finish(w);
  }
  if (strcmp(op, "auth") == 0) {
    char token[DeviceAuth::kMaxPresentedLength + 1];
    bool tooLong = false;
    const bool present = JsonReader::getString(request, length, "token", token, sizeof(token), &tooLong);
    const size_t tokenLength = present && !tooLong ? strlen(token) : 0;
    const AuthCheck check = backend_.checkToken(token, tokenLength, nowMs);
    if (check == AuthCheck::Ok) {
      memcpy(token_, token, tokenLength + 1);
      tokenLength_ = tokenLength;
      secureZero(token, sizeof(token));
      if (!authenticated_) {
        authenticated_ = true;
        backend_.setSubscribed(true);
        if (justAuthenticated != nullptr) {
          *justAuthenticated = true;
        }
      }
      JsonWriter w(out, capacity);
      beginOk(w, r);
      w.beginObject();
      w.fieldBool("authenticated", true);
      w.endObject();
      w.endObject();
      return finish(w);
    }
    secureZero(token, sizeof(token));
    reset();
    switch (check) {
      case AuthCheck::LockedOut:
        return sendError(r, 429, "TooManyAttempts", "Too many wrong pairing codes",
                         backend_.retryAfterMs(nowMs));
      case AuthCheck::NoToken:
        return sendError(r, 503, "NotPaired", "The device has no pairing code yet");
      default:
        return sendError(r, 401, "Unauthorized",
                         "Pair this dashboard: enter the pairing code shown on the glasses");
    }
  }

  // ---- authenticated ----
  if (!stillAuthorized(nowMs)) {
    return sendError(r, 401, "Unauthorized",
                     "Pair this dashboard: enter the pairing code shown on the glasses");
  }

  if (strcmp(op, "status") == 0) {
    DeviceSnapshot snapshot;
    if (!backend_.readSnapshot(snapshot)) {
      return sendError(r, 503, "Starting", "The device is starting");
    }
    JsonWriter w(out, capacity);
    beginOk(w, r);
    writeStatusJson(w, snapshot, backend_.clientActivity(), nowMs);
    w.endObject();
    if (!w.ok()) {
      return sendError(r, 500, "ResponseTooLarge", "The response did not fit the device's buffer");
    }
    return w.length();
  }

  memset(&request_, 0, sizeof(request_));
  ApiResponse response;
  memset(&response, 0, sizeof(response));

  if (strcmp(op, "capture") == 0) {
    request_.type = ApiRequestType::Capture;
    const ApiStatus st = backend_.call(request_, response, kCaptureTimeoutMs);
    if (st == ApiStatus::Busy) {
      char message[64];
      DeviceSnapshot snapshot;
      const bool known = backend_.readSnapshot(snapshot);
      snprintf(message, sizeof(message), "Device is busy (%s)",
               known ? StateMachine::stateName(snapshot.state) : "Unknown");
      return sendError(r, 409, "Busy", message);
    }
    if (st != ApiStatus::Ok) {
      return sendStatusError(r, st);
    }
    response.name[sizeof(response.name) - 1] = '\0';
    JsonWriter w(out, capacity);
    beginOk(w, r);
    writeCaptureJson(w, response.value0, response.name, response.value1, response.media);
    w.endObject();
    return finish(w);
  }

  if (strcmp(op, "display") == 0) {
    bool truncated = false;
    if (!JsonReader::getString(request, length, "text", request_.text, sizeof(request_.text),
                               &truncated)) {
      return sendError(r, 400, "InvalidArgument", "\"text\" is required");
    }
    if (truncated) {
      return sendError(r, 413, "TextTooLong", "text is limited to 480 bytes");
    }
    int64_t duration = 0;
    if (JsonReader::getInt(request, length, "durationMs", duration) &&
        (duration < 0 || duration > static_cast<int64_t>(kApiMaxDisplayDurationMs))) {
      return sendError(r, 400, "InvalidArgument", "durationMs must be 0 (until replaced) to 600000");
    }
    const char* pagingError = readTextPaging(request, length, request_.paging);
    if (pagingError != nullptr) {
      return sendError(r, 400, "InvalidArgument", pagingError);
    }
    const char* requestIdError = readDisplayRequestId(request, length, request_.requestId);
    if (requestIdError != nullptr) {
      return sendError(r, 400, "InvalidArgument", requestIdError);
    }
    request_.type = request_.text[0] == '\0' ? ApiRequestType::ClearText : ApiRequestType::ShowText;
    request_.arg0 = static_cast<uint32_t>(duration);
    const ApiStatus st = backend_.call(request_, response, kRequestTimeoutMs);
    if (st == ApiStatus::NotAllowed) {
      return sendError(r, 409, "ErrorScreenActive",
                       "The OLED shows an error screen; text is shown after recovery");
    }
    if (st != ApiStatus::Ok) {
      return sendStatusError(r, st);
    }
    JsonWriter w(out, capacity);
    beginOk(w, r);
    writeDisplayResultJson(w, request_.type == ApiRequestType::ClearText, response.value0,
                           response.value1 != 0);
    w.endObject();
    return finish(w);
  }

  if (strcmp(op, "videoStart") == 0) {
    int64_t duration = config::kVideoDefaultDurationMs;
    if (JsonReader::getInt(request, length, "durationMs", duration) &&
        (duration < 1000 || duration > static_cast<int64_t>(config::kVideoMaxDurationMs))) {
      return sendError(r, 400, "InvalidArgument", "durationMs must be 1000-30000");
    }
    request_.type = ApiRequestType::StartVideo;
    request_.arg0 = static_cast<uint32_t>(duration);
    const ApiStatus st = backend_.call(request_, response, kRequestTimeoutMs);
    if (st != ApiStatus::Ok) {
      return sendStatusError(r, st);
    }
    JsonWriter w(out, capacity);
    beginOk(w, r);
    writeVideoStartJson(w, response.value0);
    w.endObject();
    return finish(w);
  }

  if (strcmp(op, "videoStop") == 0) {
    request_.type = ApiRequestType::StopVideo;
    const ApiStatus st = backend_.call(request_, response, kRequestTimeoutMs);
    if (st != ApiStatus::Ok) {
      return sendStatusError(r, st);
    }
    JsonWriter w(out, capacity);
    beginOk(w, r);
    w.beginObject();
    w.fieldBool("ok", true);
    w.endObject();
    w.endObject();
    return finish(w);
  }

  if (strcmp(op, "photos") == 0) {
    int64_t before = 0;
    int64_t after = 0;
    int64_t limit = static_cast<int64_t>(kBlePhotoListLimit);
    const bool hasBefore = JsonReader::getInt(request, length, "before", before);
    const bool hasAfter = JsonReader::getInt(request, length, "after", after);
    ListPage page;
    const char* pagingError = checkListPaging(
        MediaKind::Photo, hasBefore,
        before >= 0 && before <= static_cast<int64_t>(StorageManager::kMaxSequence) + 1,
        static_cast<uint32_t>(before), hasAfter,
        after >= 0 && after <= static_cast<int64_t>(StorageManager::kMaxSequence),
        static_cast<uint32_t>(after), page);
    if (pagingError != nullptr) {
      return sendError(r, 400, "InvalidArgument", pagingError);
    }
    if (JsonReader::getInt(request, length, "limit", limit) &&
        (limit < 1 || limit > static_cast<int64_t>(kBlePhotoListLimit))) {
      return sendError(r, 400, "InvalidArgument", "limit must be 1-10 over Bluetooth");
    }
    page.limit = static_cast<uint32_t>(limit);
    request_.type = ApiRequestType::ListPhotos;
    request_.arg0 = page.before;
    request_.arg1 = page.limit;
    request_.arg2 = page.after;
    request_.option = page.afterMode;
    request_.buffer = photos_;
    request_.capacity = sizeof(photos_);
    const ApiStatus st = backend_.call(request_, response, kRequestTimeoutMs);
    if (st != ApiStatus::Ok) {
      return sendStatusError(r, st);
    }
    const size_t count = response.value0 < kBlePhotoListLimit ? response.value0 : kBlePhotoListLimit;
    JsonWriter w(out, capacity);
    beginOk(w, r);
    writePhotoListJson(w, photos_, count, response.value1, page, response.value2 != 0);
    w.endObject();
    return finish(w);
  }

  return sendError(r, 400, "UnknownOperation", "Unknown op");
}

}  // namespace visionx
