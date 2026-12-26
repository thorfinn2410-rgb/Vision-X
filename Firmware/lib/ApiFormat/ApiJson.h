#pragma once
// VisionX V1 - Module 20: JSON documents of the VisionX HTTP API v1 (API.md).
// Builders only: they read the values they are given and write them with
// JsonWriter; check writer.ok() before sending. Pure C++11.

#include <stddef.h>
#include <stdint.h>

#include "ApiBridge.h"
#include "EnumNames.h"
#include "Json.h"
#include "config.h"

namespace visionx {

constexpr uint8_t kApiVersion = config::kApiVersion;
// GET /api/info "features" (protocol v2): what this firmware implements.
constexpr const char* kApiFeatures[] = {"range", "crc32", "mediaIndex", "after", "analysisGuard"};

// The paging of a photo or video listing as requested. v1: before (0 =
// newest), newest first. v2 "after" (afterMode): ids above `after`, oldest
// first.
struct ListPage {
  uint32_t before;
  bool afterMode;
  uint32_t after;
  uint32_t limit;
};

// GET /api/status
void writeStatusJson(JsonWriter& w, const DeviceSnapshot& s, const ApiClientActivity& clients,
                     uint32_t nowMs);
// GET /api/network
void writeNetworkJson(JsonWriter& w, const NetworkInfo& info, const NetworkStatus& status);
// The paging arguments of GET /api/photos and /api/videos (and the BLE
// photos operation): has* = the argument was given, *Valid = it parsed
// (before 0-1000000, after 0-999999). Fills page.before / afterMode / after
// (not limit) and returns null, or returns the 400 InvalidArgument message:
// an invalid value, or before and after together.
const char* checkListPaging(MediaKind kind, bool hasBefore, bool beforeValid, uint32_t before,
                            bool hasAfter, bool afterValid, uint32_t after, ListPage& page);
// GET /api/photos
void writePhotoListJson(JsonWriter& w, const StorageImageInfo* photos, size_t count,
                        uint32_t total, const ListPage& page, bool more);
// GET /api/videos
void writeVideoListJson(JsonWriter& w, const StorageVideoInfo* videos, size_t count,
                        uint32_t total, const ListPage& page, bool more);
// {"id":..,"name":..,"sizeBytes":..,"crc32":..,"crcOffset":..,"capturedAt":..,"timeValid":..}
void writePhotoJson(JsonWriter& w, uint32_t sequence, const char* name, uint32_t sizeBytes,
                    const StorageMediaMeta& meta);
// WebSocket events
void writeEventJson(JsonWriter& w, const ApiEvent& e);
// The optional answer-window fields of POST /api/display (and the BLE display
// operation): answerId, firstPage, totalPages, page, manual (default true).
// Without answerId, `paging` is all zero (ordinary text) and nullptr is
// returned. Returns an error message for out-of-range values.
const char* readTextPaging(const char* json, size_t length, TextPaging& paging);
// The optional "requestId" of POST /api/display (and the BLE display
// operation): the ANALYZE_MEDIA request the text answers. 0 when absent;
// returns an error message when present but not 1-2147483647.
const char* readDisplayRequestId(const char* json, size_t length, uint32_t& requestId);

// DEVICE_CONNECTED. deviceId may be "" (written as null); cardId and bootId
// come from the snapshot (null when it is null or not yet valid).
void writeHelloJson(JsonWriter& w, uint32_t nowMs, const char* deviceId,
                    const DeviceSnapshot* snapshot);
// The members of GET /api/info (and the BLE info operation), without the
// enclosing braces: name, apiVersion, firmware, authRequired,
// pairingCodeExists, deviceId, cardId, bootId, displayWindowPages,
// displayTextMaxBytes, time, features. snapshot may be null (before the
// first one is published: cardId, bootId and time are then null).
void writeInfoFields(JsonWriter& w, bool paired, const char* deviceId,
                     const DeviceSnapshot* snapshot, uint32_t nowMs);
// The 8 lowercase hex digits of a bootId.
void formatBootId(uint32_t bootId, char (&out)[9]);
// {"error":{"code":..,"message":..}}
void writeErrorJson(JsonWriter& w, const char* code, const char* message);

// ---- Small response documents, shared by the HTTP handlers and the
// contract fixtures (test/native/test_contract) ----
// GET /api/info: {writeInfoFields}.
void writeInfoJson(JsonWriter& w, bool paired, const char* deviceId,
                   const DeviceSnapshot* snapshot, uint32_t nowMs);
// GET /: {"name","apiVersion","info":"/api/info"}.
void writeRootJson(JsonWriter& w);
// POST /api/capture (and the BLE capture operation): {"photo":{...}}.
void writeCaptureJson(JsonWriter& w, uint32_t id, const char* name, uint32_t sizeBytes,
                      const StorageMediaMeta& meta);
// POST /api/display: {"ok":true,"cleared","pages","truncatedOnDisplay"}.
void writeDisplayResultJson(JsonWriter& w, bool cleared, uint32_t pages, bool truncatedOnDisplay);
// POST /api/display/bitmap: {"ok":true,"pages"}.
void writeBitmapResultJson(JsonWriter& w, uint32_t pages);
// POST /api/video/start: {"recording":true,"durationMs"}.
void writeVideoStartJson(JsonWriter& w, uint32_t durationMs);
// {"ok":true}: POST /api/video/stop, /api/network/scan, /internet-check, /setup, ...
void writeOkJson(JsonWriter& w);
// POST /api/pair/show, 202: {"shownForMs"}.
void writePairShowJson(JsonWriter& w, uint32_t shownForMs);
// POST /api/network/mode: {"ok":true,"mode","manualSlot"} (slot used only for manual).
void writeNetworkModeJson(JsonWriter& w, NetworkMode mode, int64_t slot);

// Fixed WebSocket frames (string literals, so HttpApi can size arrays with them).
#define VISIONX_WS_AUTH_FAILED_JSON "{\"event\":\"AUTH_FAILED\"}"
#define VISIONX_WS_PONG_JSON "{\"event\":\"PONG\"}"

// Fixed HTTP errors that are not an ApiStatus (apiStatusError() covers
// those): status line, error.code and message, as HttpApi sends them.
extern const ApiStatusError kErrorUnauthorized;        // 401 + WWW-Authenticate
extern const ApiStatusError kErrorTooManyAttempts;     // 429 + Retry-After
extern const ApiStatusError kErrorNotPaired;           // 503
extern const ApiStatusError kErrorPairShownRecently;   // 429 TooManyRequests + Retry-After
extern const ApiStatusError kErrorStarting;            // 503
extern const ApiStatusError kErrorRangeNotSatisfiable; // 416 + Content-Range: bytes */size
extern const ApiStatusError kErrorPayloadTooLarge;     // 413
extern const ApiStatusError kErrorTextTooLong;         // 413
extern const ApiStatusError kErrorTextOnErrorScreen;   // 409 ErrorScreenActive (text)

// The body of POST /api/display, parsed exactly as HttpApi does: "text"
// (required, at most kApiMaxTextLength bytes), "durationMs" (0-600000),
// the answer-window fields (readTextPaging) and "requestId"
// (readDisplayRequestId). `request` must be zeroed by the caller; on success
// it holds type ShowText (ClearText for ""), text, arg0 = durationMs, paging
// and requestId, and true is returned. Otherwise `error` is the 400 / 413
// response to send.
bool parseDisplayRequest(const char* body, size_t length, ApiRequest& request,
                         ApiStatusError& error);

}  // namespace visionx
