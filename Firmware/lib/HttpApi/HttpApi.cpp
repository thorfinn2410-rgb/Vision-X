// VisionX V1 - Module 21: HttpApi, ESP32 implementation (esp_http_server).
#if defined(ARDUINO_ARCH_ESP32)

#include "HttpApi.h"

#include <stdio.h>
#include <string.h>
#include <unistd.h>

#include "ApiJson.h"
#include "DeviceId.h"
#include "HttpRange.h"
#include "EnumNames.h"
#include "EspAuthStorage.h"
#include "Json.h"
#include "SetupPage.h"
#include "Util.h"
#include "config.h"
#include "esp_http_server.h"
#include "esp_netif.h"
#include "esp_timer.h"
#include "freertos/FreeRTOS.h"
#include "lwip/sockets.h"

namespace visionx {

constexpr uint8_t HttpApi::kMaxWebSocketClients;
constexpr uint32_t HttpApi::kRequestTimeoutMs;
constexpr uint32_t HttpApi::kCaptureTimeoutMs;
constexpr uint32_t HttpApi::kAuthTimeoutMs;

namespace {

const size_t kChunkSize = 8192;
const size_t kJsonSize = 8192;  // a full 50-photo v2 listing is about 7 KB
const size_t kEventJsonSize = 512;
const size_t kBodySize = 1536;
const uint32_t kMaxListLimit = 50;
const uint32_t kDefaultListLimit = 12;
const char kPhotoUriPrefix[] = "/api/photos/";
const char kVideoUriPrefix[] = "/api/videos/";
const uint32_t kMaxVideoLimit = 20;
const uint32_t kDefaultVideoLimit = 10;

// Buffers of the server task. Handlers and queued work run in that one task,
// one at a time, so each buffer has a single user.
uint8_t gChunk[kChunkSize];
char gJson[kJsonSize];
char gEventJson[kEventJsonSize];
char gBody[kBodySize];
StorageImageInfo gPhotos[kMaxListLimit];
StorageVideoInfo gVideos[kMaxVideoLimit];
NetworkInfo gNetworkInfo;
DeviceSnapshot gSnapshot;
ApiRequest gRequest;
char gEtag[32];
char gDisposition[64];
char gContentRange[48];  // "bytes 4294967294-4294967294/4294967295"

char gRetryAfter[12];

HttpApi* gInstance = nullptr;  // for the server's close callback
portMUX_TYPE gWorkLock = portMUX_INITIALIZER_UNLOCKED;

uint32_t uptimeMs() {
  return static_cast<uint32_t>(esp_timer_get_time() / 1000);
}

bool parseUint(const char* s, uint32_t maxValue, uint32_t& out) {
  if (s == nullptr || *s == '\0') {
    return false;
  }
  uint64_t v = 0;
  for (const char* p = s; *p != '\0'; ++p) {
    if (*p < '0' || *p > '9') {
      return false;
    }
    v = v * 10 + static_cast<uint64_t>(*p - '0');
    if (v > maxValue) {
      return false;
    }
  }
  out = static_cast<uint32_t>(v);
  return true;
}

// The configured origin string matching the request's Origin header, or null.
const char* allowedOrigin(httpd_req_t* r) {
  char origin[96];
  if (httpd_req_get_hdr_value_str(r, "Origin", origin, sizeof(origin)) != ESP_OK) {
    return nullptr;
  }
  for (size_t i = 0; i < sizeof(config::kDashboardOrigins) / sizeof(config::kDashboardOrigins[0]);
       ++i) {
    if (strcmp(origin, config::kDashboardOrigins[i]) == 0) {
      return config::kDashboardOrigins[i];  // static string: safe for set_hdr
    }
  }
  return nullptr;
}

// No Origin (a non-browser client), a configured origin, or the device's own
// origin (Origin == "http://" + Host).
bool originAcceptable(httpd_req_t* r) {
  char origin[96];
  if (httpd_req_get_hdr_value_str(r, "Origin", origin, sizeof(origin)) != ESP_OK) {
    return httpd_req_get_hdr_value_len(r, "Origin") == 0;
  }
  if (allowedOrigin(r) != nullptr) {
    return true;
  }
  char host[64];
  if (httpd_req_get_hdr_value_str(r, "Host", host, sizeof(host)) != ESP_OK) {
    return false;
  }
  return strncmp(origin, "http://", 7) == 0 && strcmp(origin + 7, host) == 0;
}

void allowCors(httpd_req_t* r) {
  const char* origin = allowedOrigin(r);
  if (origin != nullptr) {
    httpd_resp_set_hdr(r, "Access-Control-Allow-Origin", origin);
  }
  httpd_resp_set_hdr(r, "Vary", "Origin");
}

// IPv4 address (lwIP byte order) of a socket address, IPv4-mapped IPv6
// included; 0 if it has none.
uint32_t ipv4Of(const struct sockaddr_storage& address) {
  uint32_t ip = 0;
  if (address.ss_family == AF_INET) {
    ip = reinterpret_cast<const struct sockaddr_in*>(&address)->sin_addr.s_addr;
  } else if (address.ss_family == AF_INET6) {
    memcpy(&ip, &reinterpret_cast<const struct sockaddr_in6*>(&address)->sin6_addr.s6_addr[12], 4);
  }
  return ip;
}

// The client's address: used only as the rate-limit key.
uint32_t peerIpv4(int fd) {
  struct sockaddr_storage address;
  socklen_t length = sizeof(address);
  if (getpeername(fd, reinterpret_cast<struct sockaddr*>(&address), &length) != 0) {
    return 0;
  }
  return ipv4Of(address);
}

// True only for a request that reached the device through the setup access
// point (the socket's local address is the AP interface's address). Joining
// that WPA2 network needs the passphrase shown on the glasses, which is what
// authorizes website provisioning.
bool viaSetupNetwork(httpd_req_t* r) {
  struct sockaddr_storage address;
  socklen_t length = sizeof(address);
  if (getsockname(httpd_req_to_sockfd(r), reinterpret_cast<struct sockaddr*>(&address),
                  &length) != 0) {
    return false;
  }
  const uint32_t local = ipv4Of(address);
  esp_netif_t* ap = esp_netif_get_handle_from_ifkey("WIFI_AP_DEF");
  esp_netif_ip_info_t info;
  return local != 0 && ap != nullptr && esp_netif_get_ip_info(ap, &info) == ESP_OK &&
         info.ip.addr == local;
}

esp_err_t sendError(httpd_req_t* r, const char* status, const char* code, const char* message) {
  char buffer[320];
  JsonWriter w(buffer, sizeof(buffer));
  writeErrorJson(w, code, message);
  allowCors(r);
  httpd_resp_set_status(r, status);
  httpd_resp_set_type(r, "application/json; charset=utf-8");
  httpd_resp_set_hdr(r, "Cache-Control", "no-store");
  const char* body = w.ok() ? w.c_str() : "{\"error\":{\"code\":\"Internal\",\"message\":\"\"}}";
  return httpd_resp_send(r, body, HTTPD_RESP_USE_STRLEN);
}

esp_err_t sendError(httpd_req_t* r, const ApiStatusError& e) {
  return sendError(r, e.httpStatus, e.code, e.message);
}

esp_err_t sendJson(httpd_req_t* r, const JsonWriter& w, const char* status = "200 OK") {
  if (!w.ok()) {
    return sendError(r, "500 Internal Server Error", "ResponseTooLarge",
                     "The response did not fit the device's buffer");
  }
  allowCors(r);
  httpd_resp_set_status(r, status);
  httpd_resp_set_type(r, "application/json; charset=utf-8");
  httpd_resp_set_hdr(r, "Cache-Control", "no-store");
  return httpd_resp_send(r, w.c_str(), static_cast<ssize_t>(w.length()));
}

// The error response for a bridge result that is not Ok.
esp_err_t sendStatusError(httpd_req_t* r, ApiStatus status) {
  const ApiStatusError e = apiStatusError(status);
  return sendError(r, e.httpStatus, e.code, e.message);
}

// Reads the whole request body into gBody (terminated). On failure the
// response has already been sent (or the connection is to be closed).
bool readBody(httpd_req_t* r, size_t& length, esp_err_t& result) {
  if (r->content_len >= kBodySize) {
    result = sendError(r, kErrorPayloadTooLarge);
    return false;
  }
  size_t got = 0;
  int timeouts = 0;
  while (got < r->content_len) {
    const int n = httpd_req_recv(r, gBody + got, r->content_len - got);
    if (n == HTTPD_SOCK_ERR_TIMEOUT && ++timeouts < 3) {
      continue;
    }
    if (n <= 0) {
      result = ESP_FAIL;  // the connection is closed
      return false;
    }
    got += static_cast<size_t>(n);
  }
  gBody[got] = '\0';
  length = got;
  return true;
}

void newRequest(ApiRequestType type) {
  memset(&gRequest, 0, sizeof(gRequest));
  gRequest.type = type;
}

}  // namespace

// Handlers (static members of a friend, so they can reach HttpApi's privates).
struct HttpApiAccess {
  static HttpApi* self(httpd_req_t* r) { return static_cast<HttpApi*>(r->user_ctx); }

  // True if the request carries the pairing code. Otherwise the 401 / 429 /
  // 503 response has been sent and the handler must return ESP_OK.
  static bool authorized(httpd_req_t* r) {
    HttpApi* api = self(r);
    char header[DeviceAuth::kMaxPresentedLength + 16];
    const char* token = nullptr;
    size_t length = 0;
    const esp_err_t got = httpd_req_get_hdr_value_str(r, "Authorization", header, sizeof(header));
    if (got == ESP_OK && strncmp(header, "Bearer ", 7) == 0) {
      token = header + 7;
      length = strlen(token);
    } else if (got == ESP_ERR_HTTPD_RESULT_TRUNC) {
      token = header;  // too long to be a pairing code: counted as wrong
      length = DeviceAuth::kMaxPresentedLength + 1;
    }
    const uint32_t client = peerIpv4(httpd_req_to_sockfd(r));
    const uint32_t now = uptimeMs();
    authLockEnter();
    const AuthCheck result = api->auth_.check(token, length, client, now);
    const uint32_t retryMs = api->auth_.retryAfterMs(client, now);
    authLockExit();
    secureZero(header, sizeof(header));

    switch (result) {
      case AuthCheck::Ok:
        api->bridge_.noteRequest(now);
        return true;
      case AuthCheck::LockedOut:
        snprintf(gRetryAfter, sizeof(gRetryAfter), "%lu",
                 static_cast<unsigned long>((retryMs + 999) / 1000));
        httpd_resp_set_hdr(r, "Retry-After", gRetryAfter);
        sendError(r, kErrorTooManyAttempts);
        return false;
      case AuthCheck::NoToken:
        sendError(r, kErrorNotPaired);
        return false;
      case AuthCheck::Missing:
      case AuthCheck::Invalid:
        break;
    }
    httpd_resp_set_hdr(r, "WWW-Authenticate", "Bearer realm=\"VisionX\"");
    sendError(r, kErrorUnauthorized);
    return false;
  }

  // Public: what a client needs before pairing (identity, versions, time,
  // features). No media, network or status data.
  static esp_err_t info(httpd_req_t* r) {
    HttpApi* api = self(r);
    authLockEnter();
    const bool paired = api->auth_.hasToken();
    authLockExit();
    char deviceId[kDeviceIdLength + 1];
    readDeviceId(deviceId);  // "" (null) if the eFuse MAC cannot be read
    const bool known = api->bridge_.readSnapshot(gSnapshot);
    JsonWriter w(gJson, sizeof(gJson));
    writeInfoJson(w, paired, deviceId, known ? &gSnapshot : nullptr, uptimeMs());
    return sendJson(r, w);
  }

  // Public (no pairing code needed): shows the EXISTING pairing code on the
  // OLED for VisionXController::kPairingCodeMs, so the wearer can type it
  // into the companion. The code itself is never part of any reply. The
  // main loop decides (Busy while recording; RateLimited within
  // kPairShowIntervalMs of the last time it was shown).
  static esp_err_t pairShow(httpd_req_t* r) {
    HttpApi* api = self(r);
    authLockEnter();
    const bool paired = api->auth_.hasToken();
    authLockExit();
    if (!paired) {
      return sendError(r, kErrorNotPaired);
    }
    newRequest(ApiRequestType::ShowPairingCode);
    ApiResponse response;
    const ApiStatus st = api->bridge_.call(gRequest, response, HttpApi::kRequestTimeoutMs);
    if (st == ApiStatus::RateLimited) {
      snprintf(gRetryAfter, sizeof(gRetryAfter), "%lu",
               static_cast<unsigned long>((response.value0 + 999) / 1000));
      httpd_resp_set_hdr(r, "Retry-After", gRetryAfter);
      return sendError(r, kErrorPairShownRecently);
    }
    if (st == ApiStatus::Unavailable) {
      return sendError(r, kErrorNotPaired);
    }
    if (st != ApiStatus::Ok) {
      return sendStatusError(r, st);  // Busy (recording), NotAllowed (error screen), Timeout
    }
    JsonWriter w(gJson, sizeof(gJson));
    writePairShowJson(w, response.value0);
    return sendJson(r, w, "202 Accepted");
  }

  static esp_err_t root(httpd_req_t* r) {
    JsonWriter w(gJson, sizeof(gJson));
    writeRootJson(w);
    return sendJson(r, w);
  }

  static esp_err_t status(httpd_req_t* r) {
    HttpApi* api = self(r);
    if (!authorized(r)) {
      return ESP_OK;
    }
    const uint32_t now = uptimeMs();
    if (!api->bridge_.readSnapshot(gSnapshot)) {
      return sendError(r, kErrorStarting);
    }
    JsonWriter w(gJson, sizeof(gJson));
    writeStatusJson(w, gSnapshot, api->bridge_.clientActivity(), now);
    return sendJson(r, w);
  }

  static esp_err_t network(httpd_req_t* r) {
    HttpApi* api = self(r);
    if (!authorized(r)) {
      return ESP_OK;
    }
    newRequest(ApiRequestType::GetNetwork);
    gRequest.buffer = &gNetworkInfo;
    gRequest.capacity = sizeof(gNetworkInfo);
    ApiResponse response;
    const ApiStatus st = api->bridge_.call(gRequest, response, HttpApi::kRequestTimeoutMs);
    if (st != ApiStatus::Ok) {
      return sendStatusError(r, st);
    }
    api->bridge_.readSnapshot(gSnapshot);
    JsonWriter w(gJson, sizeof(gJson));
    writeNetworkJson(w, gNetworkInfo, gSnapshot.network);
    return sendJson(r, w);
  }

  static esp_err_t networkMode(httpd_req_t* r) {
    HttpApi* api = self(r);
    if (!authorized(r)) {
      return ESP_OK;
    }
    size_t length = 0;
    esp_err_t result = ESP_OK;
    if (!readBody(r, length, result)) {
      return result;
    }
    char modeText[24];
    bool truncated = false;
    NetworkMode mode = NetworkMode::Automatic;
    if (!JsonReader::getString(gBody, length, "mode", modeText, sizeof(modeText), &truncated) ||
        truncated || !parseNetworkMode(modeText, mode)) {
      return sendError(r, "400 Bad Request", "InvalidArgument",
                       "mode must be \"automatic\", \"phonePriority\" or \"manual\"");
    }
    int64_t slot = -1;
    if (mode == NetworkMode::Manual &&
        (!JsonReader::getInt(gBody, length, "slot", slot) || slot < 0 ||
         slot >= static_cast<int64_t>(NetworkStore::kMaxNetworks))) {
      return sendError(r, "400 Bad Request", "InvalidArgument",
                       "manual mode needs \"slot\" (a saved network's slot number)");
    }
    newRequest(ApiRequestType::SetNetworkMode);
    gRequest.arg0 = static_cast<uint32_t>(mode);
    gRequest.arg1 = static_cast<uint32_t>(slot < 0 ? 0 : slot);
    ApiResponse response;
    const ApiStatus st = api->bridge_.call(gRequest, response, HttpApi::kRequestTimeoutMs);
    if (st != ApiStatus::Ok) {
      return sendStatusError(r, st);
    }
    JsonWriter w(gJson, sizeof(gJson));
    writeNetworkModeJson(w, mode, slot);
    return sendJson(r, w);
  }

  static esp_err_t simpleCommand(httpd_req_t* r, ApiRequestType type) {
    HttpApi* api = self(r);
    if (!authorized(r)) {
      return ESP_OK;
    }
    newRequest(type);
    ApiResponse response;
    const ApiStatus st = api->bridge_.call(gRequest, response, HttpApi::kRequestTimeoutMs);
    if (st != ApiStatus::Ok) {
      return sendStatusError(r, st);
    }
    JsonWriter w(gJson, sizeof(gJson));
    writeOkJson(w);
    return sendJson(r, w);
  }

  static esp_err_t networkScan(httpd_req_t* r) {
    return simpleCommand(r, ApiRequestType::StartScan);
  }

  static esp_err_t internetCheck(httpd_req_t* r) {
    return simpleCommand(r, ApiRequestType::InternetCheck);
  }

  // "before" and "after" of a listing (checkListPaging(), shared with BLE).
  // False when they are invalid: the 400 response was sent (`result`).
  static bool readPaging(httpd_req_t* r, const char* query, MediaKind kind, ListPage& page,
                         esp_err_t& result) {
    char value[16];
    bool hasBefore = false;
    bool hasAfter = false;
    uint32_t before = 0;
    uint32_t after = 0;
    bool beforeOk = true;
    bool afterOk = true;
    if (httpd_query_key_value(query, "before", value, sizeof(value)) == ESP_OK) {
      hasBefore = true;
      beforeOk = parseUint(value, StorageManager::kMaxSequence + 1, before);
    }
    if (httpd_query_key_value(query, "after", value, sizeof(value)) == ESP_OK) {
      hasAfter = true;
      afterOk = parseUint(value, StorageManager::kMaxSequence, after);
    }
    const char* error =
        checkListPaging(kind, hasBefore, beforeOk, before, hasAfter, afterOk, after, page);
    if (error != nullptr) {
      result = sendError(r, "400 Bad Request", "InvalidArgument", error);
      return false;
    }
    return true;
  }

  static esp_err_t photoList(httpd_req_t* r) {
    HttpApi* api = self(r);
    if (!authorized(r)) {
      return ESP_OK;
    }
    ListPage page = {0, false, 0, kDefaultListLimit};
    char query[96];
    if (httpd_req_get_url_query_str(r, query, sizeof(query)) == ESP_OK) {
      char value[16];
      esp_err_t sent = ESP_OK;
      if (!readPaging(r, query, MediaKind::Photo, page, sent)) {
        return sent;
      }
      uint32_t& limit = page.limit;
      if (httpd_query_key_value(query, "limit", value, sizeof(value)) == ESP_OK &&
          (!parseUint(value, kMaxListLimit, limit) || limit == 0)) {
        return sendError(r, "400 Bad Request", "InvalidArgument", "limit must be 1-50");
      }
      uint32_t offset = 0;
      if (httpd_query_key_value(query, "offset", value, sizeof(value)) == ESP_OK &&
          (!parseUint(value, 0xFFFFFFFFu, offset) || offset != 0)) {
        return sendError(r, "400 Bad Request", "InvalidArgument",
                         "Page with before=<last id>; only offset=0 is supported");
      }
    }
    newRequest(ApiRequestType::ListPhotos);
    gRequest.arg0 = page.before;
    gRequest.arg1 = page.limit;
    gRequest.arg2 = page.after;
    gRequest.option = page.afterMode;
    gRequest.buffer = gPhotos;
    gRequest.capacity = sizeof(gPhotos);
    ApiResponse response;
    const ApiStatus st = api->bridge_.call(gRequest, response, HttpApi::kRequestTimeoutMs);
    if (st != ApiStatus::Ok) {
      return sendStatusError(r, st);
    }
    const size_t count = (response.value0 < kMaxListLimit) ? response.value0 : kMaxListLimit;
    JsonWriter w(gJson, sizeof(gJson));
    writePhotoListJson(w, gPhotos, count, response.value1, page, response.value2 != 0);
    return sendJson(r, w);
  }

  // The numeric id after `prefix` in the URI (before any query); 0 if invalid.
  static uint32_t idFromUri(httpd_req_t* r, size_t prefixLength) {
    char idText[12];
    const char* p = r->uri + prefixLength;
    size_t n = 0;
    while (p[n] != '\0' && p[n] != '?' && n + 1 < sizeof(idText)) {
      idText[n] = p[n];
      ++n;
    }
    idText[n] = '\0';
    uint32_t id = 0;
    if ((p[n] != '\0' && p[n] != '?') || !parseUint(idText, StorageManager::kMaxSequence, id)) {
      return 0;
    }
    return id;
  }

  // Streams one stored file in kChunkSize blocks read by the main loop
  // (readType: ReadPhotoChunk or ReadVideoChunk), so the file is never held
  // in RAM. ETag "id-size" / If-None-Match -> 304. If the file changes or
  // cannot be read mid-way, the connection is closed (never a short body
  // that looks complete).
  //
  // Protocol v2: "Accept-Ranges: bytes"; one "Range: bytes=N-" or
  // "bytes=N-M" -> 206 with Content-Range, only those bytes, read with the
  // same chunk requests starting at N; a range that cannot be served -> 416
  // with "Content-Range: bytes */<size>"; anything else in Range is ignored
  // (200, whole file), and so is a Range whose If-Range is not the current
  // ETag. The body is sent with chunked transfer encoding
  // (esp_http_server's httpd_resp_send_chunk), never with Content-Length;
  // clients check sizeBytes, Content-Range and crc32 instead.
  static esp_err_t streamMedia(httpd_req_t* r, ApiRequestType readType, uint32_t id,
                               const char* contentType, const char* filePrefix,
                               const char* fileExt) {
    HttpApi* api = self(r);
    // A header that does not fit (e.g. many ranges) is treated as malformed.
    char rangeHeader[64];
    ByteRangeRequest range = {false, 0, false, 0};
    if (httpd_req_get_hdr_value_str(r, "Range", rangeHeader, sizeof(rangeHeader)) == ESP_OK) {
      range = parseRangeHeader(rangeHeader, sizeof(rangeHeader));
    }
    // The first read starts where the range does, so the bytes before it are
    // never read. A start past the end is answered InvalidArgument with the
    // file size, which is all a 416 needs.
    const uint32_t firstOffset =
        (range.present && range.first <= 0xFFFFFFFFull) ? static_cast<uint32_t>(range.first) : 0;
    newRequest(readType);
    gRequest.arg0 = id;
    gRequest.arg1 = range.present ? firstOffset : 0;
    gRequest.buffer = gChunk;
    gRequest.capacity = sizeof(gChunk);
    ApiResponse response;
    ApiStatus st = api->bridge_.call(gRequest, response, HttpApi::kRequestTimeoutMs);
    const bool pastEnd = range.present && st == ApiStatus::InvalidArgument &&
                         response.code == static_cast<uint8_t>(StorageResult::InvalidArgument) &&
                         response.value1 != 0 && gRequest.arg1 > response.value1;
    if (st != ApiStatus::Ok && !pastEnd) {
      return sendStatusError(r, st);
    }
    const uint32_t size = response.value1;
    snprintf(gEtag, sizeof(gEtag), "\"%lu-%lu\"", static_cast<unsigned long>(id),
             static_cast<unsigned long>(size));
    // If-Range (RFC 9110 13.1.5): a Range applies only while the file is still
    // the one the client started with; otherwise the whole file is sent.
    char ifRange[32];
    if (range.present &&
        httpd_req_get_hdr_value_str(r, "If-Range", ifRange, sizeof(ifRange)) != ESP_ERR_NOT_FOUND &&
        strcmp(ifRange, gEtag) != 0) {
      range.present = false;
    }
    uint32_t first = 0;
    uint32_t last = 0;
    const ByteRangeResult plan = (pastEnd && range.present)
                                     ? ByteRangeResult::Unsatisfiable
                                     : resolveByteRange(range, size, first, last);
    char ifNoneMatch[32];
    if (httpd_req_get_hdr_value_str(r, "If-None-Match", ifNoneMatch, sizeof(ifNoneMatch)) ==
            ESP_OK &&
        strcmp(ifNoneMatch, gEtag) == 0) {
      allowCors(r);
      httpd_resp_set_status(r, "304 Not Modified");
      httpd_resp_set_hdr(r, "ETag", gEtag);
      httpd_resp_set_hdr(r, "Cache-Control", "no-cache");
      httpd_resp_set_hdr(r, "Accept-Ranges", "bytes");
      return httpd_resp_send(r, nullptr, 0);
    }
    if (plan == ByteRangeResult::Unsatisfiable) {
      snprintf(gContentRange, sizeof(gContentRange), "bytes */%lu",
               static_cast<unsigned long>(size));
      httpd_resp_set_hdr(r, "Content-Range", gContentRange);
      httpd_resp_set_hdr(r, "Accept-Ranges", "bytes");
      httpd_resp_set_hdr(r, "Access-Control-Expose-Headers", "Content-Range, Accept-Ranges");
      return sendError(r, kErrorRangeNotSatisfiable);
    }

    snprintf(gDisposition, sizeof(gDisposition), "inline; filename=\"%s%06lu%s\"", filePrefix,
             static_cast<unsigned long>(id), fileExt);
    allowCors(r);
    httpd_resp_set_type(r, contentType);
    httpd_resp_set_hdr(r, "Cache-Control", "no-cache");
    httpd_resp_set_hdr(r, "ETag", gEtag);
    httpd_resp_set_hdr(r, "Content-Disposition", gDisposition);
    httpd_resp_set_hdr(r, "Accept-Ranges", "bytes");
    httpd_resp_set_hdr(r, "Access-Control-Expose-Headers",
                       "ETag, Content-Disposition, Content-Range, Accept-Ranges");

    // [offset, end): the bytes to send. The first read covered offset
    // gRequest.arg1 (0 for a whole file, N for a range).
    uint32_t offset = gRequest.arg1;
    uint32_t end = size;
    if (plan == ByteRangeResult::Partial) {
      end = last + 1;
      snprintf(gContentRange, sizeof(gContentRange), "bytes %lu-%lu/%lu",
               static_cast<unsigned long>(first), static_cast<unsigned long>(last),
               static_cast<unsigned long>(size));
      httpd_resp_set_status(r, "206 Partial Content");
      httpd_resp_set_hdr(r, "Content-Range", gContentRange);
      if (offset != first) {
        response.value0 = 0;  // cannot happen (the read started at `first`): read again
        offset = first;
      }
    } else if (offset != 0) {
      response.value0 = 0;  // a range that is ignored after all: the whole file from 0
      offset = 0;
    }
    uint32_t chunk = response.value0;
    for (;;) {
      if (chunk > end - offset) {
        chunk = end - offset;  // the read went past the range's last byte
      }
      if (chunk != 0) {
        if (httpd_resp_send_chunk(r, reinterpret_cast<const char*>(gChunk),
                                  static_cast<ssize_t>(chunk)) != ESP_OK) {
          return ESP_FAIL;  // the client went away
        }
        offset += chunk;
      }
      if (offset >= end) {
        break;
      }
      newRequest(readType);
      gRequest.arg0 = id;
      gRequest.arg1 = offset;
      gRequest.buffer = gChunk;
      gRequest.capacity = (end - offset < sizeof(gChunk)) ? end - offset : sizeof(gChunk);
      st = api->bridge_.call(gRequest, response, HttpApi::kRequestTimeoutMs);
      if (st != ApiStatus::Ok || response.value1 != size || response.value0 == 0) {
        return ESP_FAIL;  // the file changed or could not be read: close the connection
      }
      chunk = response.value0;
    }
    return httpd_resp_send_chunk(r, nullptr, 0);
  }

  static esp_err_t photo(httpd_req_t* r) {
    if (!authorized(r)) {
      return ESP_OK;
    }
    const uint32_t id = idFromUri(r, sizeof(kPhotoUriPrefix) - 1);
    if (id == 0) {
      return sendError(r, "400 Bad Request", "InvalidArgument",
                       "The photo id must be an integer 1-999999");
    }
    return streamMedia(r, ApiRequestType::ReadPhotoChunk, id, "image/jpeg", "IMG_", ".jpg");
  }

  // MJPEG in AVI (video/x-msvideo). VLC and ffmpeg play it; browsers do not,
  // so the dashboard decodes the frames itself.
  static esp_err_t video(httpd_req_t* r) {
    if (!authorized(r)) {
      return ESP_OK;
    }
    const uint32_t id = idFromUri(r, sizeof(kVideoUriPrefix) - 1);
    if (id == 0) {
      return sendError(r, "400 Bad Request", "InvalidArgument",
                       "The video id must be an integer 1-999999");
    }
    return streamMedia(r, ApiRequestType::ReadVideoChunk, id, "video/x-msvideo", "VID_", ".avi");
  }

  static esp_err_t videoList(httpd_req_t* r) {
    HttpApi* api = self(r);
    if (!authorized(r)) {
      return ESP_OK;
    }
    ListPage page = {0, false, 0, kDefaultVideoLimit};
    char query[96];
    if (httpd_req_get_url_query_str(r, query, sizeof(query)) == ESP_OK) {
      char value[16];
      esp_err_t sent = ESP_OK;
      if (!readPaging(r, query, MediaKind::Video, page, sent)) {
        return sent;
      }
      uint32_t& limit = page.limit;
      if (httpd_query_key_value(query, "limit", value, sizeof(value)) == ESP_OK &&
          (!parseUint(value, kMaxVideoLimit, limit) || limit == 0)) {
        return sendError(r, "400 Bad Request", "InvalidArgument", "limit must be 1-20");
      }
    }
    newRequest(ApiRequestType::ListVideos);
    gRequest.arg0 = page.before;
    gRequest.arg1 = page.limit;
    gRequest.arg2 = page.after;
    gRequest.option = page.afterMode;
    gRequest.buffer = gVideos;
    gRequest.capacity = sizeof(gVideos);
    ApiResponse response;
    const ApiStatus st = api->bridge_.call(gRequest, response, HttpApi::kRequestTimeoutMs);
    if (st != ApiStatus::Ok) {
      return sendStatusError(r, st);
    }
    const size_t count = (response.value0 < kMaxVideoLimit) ? response.value0 : kMaxVideoLimit;
    JsonWriter w(gJson, sizeof(gJson));
    writeVideoListJson(w, gVideos, count, response.value1, page, response.value2 != 0);
    return sendJson(r, w);
  }

  // {"durationMs": 1000-30000}; responds when recording has started (the
  // file is finalized later: VIDEO_COMPLETE / VIDEO_FAILED events, or poll
  // /api/status device.recording).
  static esp_err_t videoStart(httpd_req_t* r) {
    HttpApi* api = self(r);
    if (!authorized(r)) {
      return ESP_OK;
    }
    size_t length = 0;
    esp_err_t result = ESP_OK;
    if (!readBody(r, length, result)) {
      return result;
    }
    int64_t duration = config::kVideoDefaultDurationMs;
    if (length != 0 && JsonReader::getInt(gBody, length, "durationMs", duration) &&
        (duration < 1000 || duration > static_cast<int64_t>(config::kVideoMaxDurationMs))) {
      return sendError(r, "400 Bad Request", "InvalidArgument",
                       "durationMs must be 1000-30000");
    }
    newRequest(ApiRequestType::StartVideo);
    gRequest.arg0 = static_cast<uint32_t>(duration);
    ApiResponse response;
    const ApiStatus st = api->bridge_.call(gRequest, response, HttpApi::kRequestTimeoutMs);
    if (st != ApiStatus::Ok) {
      return sendStatusError(r, st);
    }
    JsonWriter w(gJson, sizeof(gJson));
    writeVideoStartJson(w, response.value0);
    return sendJson(r, w);
  }

  static esp_err_t videoStop(httpd_req_t* r) {
    return simpleCommand(r, ApiRequestType::StopVideo);
  }

  static esp_err_t capture(httpd_req_t* r) {
    HttpApi* api = self(r);
    if (!authorized(r)) {
      return ESP_OK;
    }
    newRequest(ApiRequestType::Capture);
    ApiResponse response;
    const ApiStatus st = api->bridge_.call(gRequest, response, HttpApi::kCaptureTimeoutMs);
    if (st == ApiStatus::Busy) {
      char message[64];
      const bool known = api->bridge_.readSnapshot(gSnapshot);
      snprintf(message, sizeof(message), "Device is busy (%s)",
               known ? StateMachine::stateName(gSnapshot.state) : "Unknown");
      return sendError(r, "409 Conflict", "Busy", message);
    }
    if (st != ApiStatus::Ok) {
      return sendStatusError(r, st);
    }
    response.name[sizeof(response.name) - 1] = '\0';
    JsonWriter w(gJson, sizeof(gJson));
    writeCaptureJson(w, response.value0, response.name, response.value1, response.media);
    return sendJson(r, w);
  }

  static esp_err_t display(httpd_req_t* r) {
    HttpApi* api = self(r);
    if (!authorized(r)) {
      return ESP_OK;
    }
    size_t length = 0;
    esp_err_t result = ESP_OK;
    if (!readBody(r, length, result)) {
      return result;
    }
    // Parsing is ApiFormat's parseDisplayRequest() (host-tested, also by the
    // Companion's contract fixtures in test_contract).
    newRequest(ApiRequestType::ShowText);
    ApiStatusError parseError;
    if (!parseDisplayRequest(gBody, length, gRequest, parseError)) {
      return sendError(r, parseError);
    }
    ApiResponse response;
    const ApiStatus st = api->bridge_.call(gRequest, response, HttpApi::kRequestTimeoutMs);
    if (st == ApiStatus::NotAllowed) {
      return sendError(r, kErrorTextOnErrorScreen);
    }
    if (st != ApiStatus::Ok) {
      return sendStatusError(r, st);
    }
    JsonWriter w(gJson, sizeof(gJson));
    writeDisplayResultJson(w, gRequest.type == ApiRequestType::ClearText, response.value0,
                           response.value1 != 0);
    return sendJson(r, w);
  }

  // Body: pages x 1024 bytes (128 x 64, page layout; see DisplayBackend.h),
  // Content-Type application/octet-stream. Query: pages=1..8, durationMs.
  static esp_err_t displayBitmap(httpd_req_t* r) {
    HttpApi* api = self(r);
    if (!authorized(r)) {
      return ESP_OK;
    }
    uint32_t pages = 0;
    uint32_t duration = 0;
    char query[64];
    char value[12];
    if (httpd_req_get_url_query_str(r, query, sizeof(query)) != ESP_OK ||
        httpd_query_key_value(query, "pages", value, sizeof(value)) != ESP_OK ||
        !parseUint(value, DisplayManager::kMaxBitmapPages, pages) || pages == 0) {
      return sendError(r, "400 Bad Request", "InvalidArgument", "pages must be 1-8");
    }
    if (httpd_query_key_value(query, "durationMs", value, sizeof(value)) == ESP_OK &&
        !parseUint(value, kApiMaxDisplayDurationMs, duration)) {
      return sendError(r, "400 Bad Request", "InvalidArgument",
                       "durationMs must be 0 (until replaced) to 600000");
    }
    const size_t expected = pages * kDisplayBitmapBytes;
    static_assert(sizeof(gChunk) >= DisplayManager::kMaxBitmapPages * kDisplayBitmapBytes,
                  "the photo chunk buffer also holds the largest image upload");
    if (r->content_len != expected) {
      return sendError(r, "400 Bad Request", "InvalidArgument",
                       "The body must be exactly pages x 1024 bytes");
    }
    // gChunk may still be lent to a photo/video chunk read that timed out;
    // the upload is written into it only once the main loop has let go.
    if (!api->bridge_.waitForLentBuffer(HttpApi::kRequestTimeoutMs)) {
      return sendStatusError(r, ApiStatus::Busy);
    }
    size_t got = 0;
    int timeouts = 0;
    while (got < expected) {
      const int n = httpd_req_recv(r, reinterpret_cast<char*>(gChunk) + got, expected - got);
      if (n == HTTPD_SOCK_ERR_TIMEOUT && ++timeouts < 3) {
        continue;
      }
      if (n <= 0) {
        return ESP_FAIL;
      }
      got += static_cast<size_t>(n);
    }
    newRequest(ApiRequestType::ShowBitmap);
    gRequest.arg0 = duration;
    gRequest.arg1 = pages;
    gRequest.buffer = gChunk;
    gRequest.capacity = sizeof(gChunk);
    ApiResponse response;
    const ApiStatus st = api->bridge_.call(gRequest, response, HttpApi::kRequestTimeoutMs);
    if (st == ApiStatus::NotAllowed) {
      return sendError(r, "409 Conflict", "ErrorScreenActive",
                       "The OLED shows an error screen; images are shown after recovery");
    }
    if (st != ApiStatus::Ok) {
      return sendStatusError(r, st);
    }
    JsonWriter w(gJson, sizeof(gJson));
    writeBitmapResultJson(w, response.value0);
    return sendJson(r, w);
  }

  // ---- Website provisioning (setup access point only) ----

  static bool setupAllowed(httpd_req_t* r) {
    if (viaSetupNetwork(r)) {
      return true;
    }
    sendError(r, "403 Forbidden", "SetupNetworkOnly",
              "Wi-Fi setup works only on the glasses' setup network");
    return false;
  }

  static esp_err_t setupPage(httpd_req_t* r) {
    if (!setupAllowed(r)) {
      return ESP_OK;
    }
    httpd_resp_set_type(r, "text/html; charset=utf-8");
    httpd_resp_set_hdr(r, "Cache-Control", "no-store");
    httpd_resp_set_hdr(r, "Content-Security-Policy",
                       "default-src 'none'; script-src 'unsafe-inline'; style-src 'unsafe-inline'; "
                       "connect-src 'self'; base-uri 'none'; form-action 'none'");
    return httpd_resp_send(r, kSetupPage, HTTPD_RESP_USE_STRLEN);
  }

  static esp_err_t setupState(httpd_req_t* r) {
    HttpApi* api = self(r);
    if (!setupAllowed(r)) {
      return ESP_OK;
    }
    newRequest(ApiRequestType::SetupState);
    gRequest.buffer = &gNetworkInfo;
    gRequest.capacity = sizeof(gNetworkInfo);
    ApiResponse response;
    const ApiStatus st = api->bridge_.call(gRequest, response, HttpApi::kRequestTimeoutMs);
    if (st != ApiStatus::Ok) {
      return sendStatusError(r, st);
    }
    api->bridge_.readSnapshot(gSnapshot);
    JsonWriter w(gJson, sizeof(gJson));
    writeNetworkJson(w, gNetworkInfo, gSnapshot.network);
    return sendJson(r, w);
  }

  // {"ssid": "...", "password": "...", "phoneHotspot": bool}. The body and
  // every copy of the password are wiped after the call.
  static esp_err_t setupAdd(httpd_req_t* r) {
    HttpApi* api = self(r);
    if (!setupAllowed(r)) {
      return ESP_OK;
    }
    size_t length = 0;
    esp_err_t result = ESP_OK;
    if (!readBody(r, length, result)) {
      return result;
    }
    newRequest(ApiRequestType::SetupAdd);
    bool ssidCut = false;
    bool passCut = false;
    const bool ssidOk = JsonReader::getString(gBody, length, "ssid", gRequest.text,
                                              NetworkStore::kMaxSsidLength + 2, &ssidCut);
    bool passOk = JsonReader::getString(gBody, length, "password",
                                        gRequest.text + kApiSetupPassOffset,
                                        NetworkStore::kMaxPassphraseLength + 2, &passCut);
    if (!passOk) {
      gRequest.text[kApiSetupPassOffset] = '\0';  // no password: an open network
      passOk = true;
    }
    bool phone = false;
    JsonReader::getBool(gBody, length, "phoneHotspot", phone);
    secureZero(gBody, sizeof(gBody));
    if (!ssidOk || ssidCut || passCut || !NetworkStore::isValidSsid(gRequest.text) ||
        !NetworkStore::isValidPassphrase(gRequest.text + kApiSetupPassOffset)) {
      secureZero(&gRequest, sizeof(gRequest));
      return sendError(r, "400 Bad Request", "InvalidArgument",
                       "Name: 1-32 characters. Password: empty, or 8-63 printable characters");
    }
    gRequest.arg0 = phone ? 1 : 0;
    ApiResponse response;
    const ApiStatus st = api->bridge_.call(gRequest, response, HttpApi::kRequestTimeoutMs);
    secureZero(&gRequest, sizeof(gRequest));
    if (st == ApiStatus::StorageFull) {
      return sendError(r, "409 Conflict", "Full", "Six networks are saved; forget one first");
    }
    if (st != ApiStatus::Ok) {
      return sendStatusError(r, st);
    }
    JsonWriter w(gJson, sizeof(gJson));
    w.beginObject();
    w.fieldBool("ok", true);
    w.fieldUint("slot", response.value0);
    w.fieldBool("savedForThisBootOnly", response.value1 != 0);
    w.endObject();
    return sendJson(r, w);
  }

  static esp_err_t setupDelete(httpd_req_t* r) {
    HttpApi* api = self(r);
    if (!setupAllowed(r)) {
      return ESP_OK;
    }
    size_t length = 0;
    esp_err_t result = ESP_OK;
    if (!readBody(r, length, result)) {
      return result;
    }
    int64_t slot = -1;
    if (!JsonReader::getInt(gBody, length, "slot", slot) || slot < 0 ||
        slot >= static_cast<int64_t>(NetworkStore::kMaxNetworks)) {
      return sendError(r, "400 Bad Request", "InvalidArgument", "slot must be 0-5");
    }
    newRequest(ApiRequestType::SetupDelete);
    gRequest.arg0 = static_cast<uint32_t>(slot);
    ApiResponse response;
    const ApiStatus st = api->bridge_.call(gRequest, response, HttpApi::kRequestTimeoutMs);
    if (st != ApiStatus::Ok) {
      return sendStatusError(r, st);
    }
    JsonWriter w(gJson, sizeof(gJson));
    w.beginObject();
    w.fieldBool("ok", true);
    w.endObject();
    return sendJson(r, w);
  }

  static esp_err_t setupCommand(httpd_req_t* r, ApiRequestType type) {
    HttpApi* api = self(r);
    if (!setupAllowed(r)) {
      return ESP_OK;
    }
    newRequest(type);
    ApiResponse response;
    const ApiStatus st = api->bridge_.call(gRequest, response, HttpApi::kRequestTimeoutMs);
    if (st != ApiStatus::Ok) {
      return sendStatusError(r, st);
    }
    JsonWriter w(gJson, sizeof(gJson));
    w.beginObject();
    w.fieldBool("ok", true);
    w.endObject();
    return sendJson(r, w);
  }

  static esp_err_t setupRescan(httpd_req_t* r) {
    return setupCommand(r, ApiRequestType::SetupRescan);
  }

  static esp_err_t setupFinish(httpd_req_t* r) {
    return setupCommand(r, ApiRequestType::SetupFinish);
  }

  // Authenticated (dashboard on the normal network): open the setup network.
  static esp_err_t networkSetup(httpd_req_t* r) {
    return simpleCommand(r, ApiRequestType::StartSetup);
  }

  static esp_err_t options(httpd_req_t* r) {
    allowCors(r);
    httpd_resp_set_status(r, "204 No Content");
    httpd_resp_set_hdr(r, "Access-Control-Allow-Methods", "GET, POST, OPTIONS");
    httpd_resp_set_hdr(r, "Access-Control-Allow-Headers",
                       "Authorization, Content-Type, If-None-Match, Range, If-Range");
    httpd_resp_set_hdr(r, "Access-Control-Allow-Private-Network", "true");
    httpd_resp_set_hdr(r, "Access-Control-Max-Age", "600");
    return httpd_resp_send(r, nullptr, 0);
  }

  static esp_err_t webSocket(httpd_req_t* r) {
    HttpApi* api = self(r);
    const int fd = httpd_req_to_sockfd(r);
    if (r->method == HTTP_GET) {
      if (!originAcceptable(r)) {
        httpd_sess_trigger_close(r->handle, fd);  // a page from an unknown origin
        return ESP_OK;
      }
      api->addClient(fd);  // handshake done; unauthenticated until the auth message
      return ESP_OK;
    }
    httpd_ws_frame_t frame;
    memset(&frame, 0, sizeof(frame));
    esp_err_t err = httpd_ws_recv_frame(r, &frame, 0);
    if (err != ESP_OK) {
      return err;
    }
    uint8_t payload[160];
    if (frame.len >= sizeof(payload)) {
      return ESP_FAIL;  // no client message of this API is that long
    }
    if (frame.len != 0) {
      frame.payload = payload;
      err = httpd_ws_recv_frame(r, &frame, frame.len);
      if (err != ESP_OK) {
        return err;
      }
    }
    payload[frame.len] = '\0';
    int slot = -1;
    for (uint8_t i = 0; i < HttpApi::kMaxWebSocketClients; ++i) {
      if (api->clientFds_[i] == fd) {
        slot = i;
      }
    }
    if (slot < 0) {
      return ESP_FAIL;
    }
    if (!api->authed_[slot]) {
      // The first message must be {"type":"auth","token":"<pairing code>"}.
      char token[DeviceAuth::kMaxPresentedLength + 1];
      bool truncated = false;
      const char* text = reinterpret_cast<const char*>(payload);
      const bool parsed = frame.type == HTTPD_WS_TYPE_TEXT &&
                          JsonReader::getString(text, frame.len, "token", token, sizeof(token),
                                                &truncated) &&
                          !truncated;
      const bool ok = parsed && api->authenticateClient(fd, token, strlen(token), peerIpv4(fd));
      secureZero(token, sizeof(token));
      secureZero(payload, sizeof(payload));
      if (!ok) {
        static const char kFailed[] = VISIONX_WS_AUTH_FAILED_JSON;
        httpd_ws_frame_t out;
        memset(&out, 0, sizeof(out));
        out.type = HTTPD_WS_TYPE_TEXT;
        out.payload = reinterpret_cast<uint8_t*>(const_cast<char*>(kFailed));
        out.len = sizeof(kFailed) - 1;
        httpd_ws_send_frame(r, &out);
        api->removeClient(fd);
        httpd_sess_trigger_close(r->handle, fd);
      }
      return ESP_OK;
    }
    if (frame.type == HTTPD_WS_TYPE_TEXT && frame.len == 4 && memcmp(payload, "ping", 4) == 0) {
      static const char kPong[] = VISIONX_WS_PONG_JSON;
      httpd_ws_frame_t out;
      memset(&out, 0, sizeof(out));
      out.type = HTTPD_WS_TYPE_TEXT;
      out.payload = reinterpret_cast<uint8_t*>(const_cast<char*>(kPong));
      out.len = sizeof(kPong) - 1;
      return httpd_ws_send_frame(r, &out);
    }
    return ESP_OK;
  }

  static void onClose(httpd_handle_t, int fd) {
    if (gInstance != nullptr) {
      gInstance->removeClient(fd);
    }
    close(fd);  // with a close callback the server leaves closing to it
  }

  static void wake(void* context) {
    static_cast<HttpApi*>(context)->queueWork();
  }

  static void work(void* context) {
    static_cast<HttpApi*>(context)->sendPending();
  }
};

HttpApi::HttpApi(ApiBridge& bridge, DeviceAuth& auth)
    : bridge_(bridge), auth_(auth), server_(nullptr), workQueued_(false), closeAllPending_(false) {
  for (uint8_t i = 0; i < kMaxWebSocketClients; ++i) {
    clientFds_[i] = -1;
    authed_[i] = false;
    authDeadlineMs_[i] = 0;
    helloPending_[i] = false;
  }
}

void HttpApi::prepare() {
  authLockEnter();
  const bool loaded = auth_.hasToken();
  authLockExit();
  if (!loaded) {
    auth_.begin();  // NVS read; nothing else uses DeviceAuth before the server starts
  }
}

// A pairing code must exist before the first protected request.
bool HttpApi::ensureToken() {
  authLockEnter();
  const bool exists = auth_.hasToken();
  authLockExit();
  if (exists) {
    return true;
  }
  char fresh[DeviceAuth::kTokenLength + 1];
  auth_.createToken(fresh);
  const bool saved = auth_.persist(fresh);  // even unsaved, it protects this boot
  authLockEnter();
  auth_.apply(fresh);
  authLockExit();
  secureZero(fresh, sizeof(fresh));
  return saved;
}

bool HttpApi::pairingCode(char (&out)[DeviceAuth::kFormattedLength + 1]) {
  authLockEnter();
  const bool ok = auth_.formatted(out);
  authLockExit();
  return ok;
}

bool HttpApi::rotateToken() {
  char fresh[DeviceAuth::kTokenLength + 1];
  auth_.createToken(fresh);
  if (!auth_.persist(fresh)) {
    secureZero(fresh, sizeof(fresh));
    return false;
  }
  authLockEnter();
  auth_.apply(fresh);
  authLockExit();
  secureZero(fresh, sizeof(fresh));
  portENTER_CRITICAL(&gWorkLock);
  closeAllPending_ = true;
  portEXIT_CRITICAL(&gWorkLock);
  queueWork();  // ends the WebSocket sessions in the server task
  return true;
}

HttpApi::~HttpApi() {
  end();
}

bool HttpApi::begin(uint16_t port) {
  if (server_ != nullptr) {
    return true;
  }
  httpd_config_t config = HTTPD_DEFAULT_CONFIG();
  config.server_port = port;
  config.core_id = 0;  // keep the Arduino loop (core 1) free
  config.stack_size = 8192;
  config.max_open_sockets = 7;
  config.max_uri_handlers = 32;
  config.max_resp_headers = 12;
  config.lru_purge_enable = true;
  config.recv_wait_timeout = 10;
  config.send_wait_timeout = 10;
  config.uri_match_fn = httpd_uri_match_wildcard;
  config.close_fn = &HttpApiAccess::onClose;

  ensureToken();  // before the first request can arrive
  httpd_handle_t handle = nullptr;
  if (httpd_start(&handle, &config) != ESP_OK) {
    return false;
  }

  struct Route {
    const char* uri;
    httpd_method_t method;
    esp_err_t (*handler)(httpd_req_t*);
    bool webSocket;
  };
  // Exact paths before the wildcard ones: the first match wins.
  const Route routes[] = {
      {"/", HTTP_GET, &HttpApiAccess::root, false},
      {"/api/info", HTTP_GET, &HttpApiAccess::info, false},
      {"/api/status", HTTP_GET, &HttpApiAccess::status, false},
      {"/api/network", HTTP_GET, &HttpApiAccess::network, false},
      {"/api/network/mode", HTTP_POST, &HttpApiAccess::networkMode, false},
      {"/api/network/scan", HTTP_POST, &HttpApiAccess::networkScan, false},
      {"/api/network/internet-check", HTTP_POST, &HttpApiAccess::internetCheck, false},
      {"/api/photos", HTTP_GET, &HttpApiAccess::photoList, false},
      {"/api/photos/*", HTTP_GET, &HttpApiAccess::photo, false},
      {"/api/videos", HTTP_GET, &HttpApiAccess::videoList, false},
      {"/api/videos/*", HTTP_GET, &HttpApiAccess::video, false},
      {"/api/video/start", HTTP_POST, &HttpApiAccess::videoStart, false},
      {"/api/video/stop", HTTP_POST, &HttpApiAccess::videoStop, false},
      {"/api/capture", HTTP_POST, &HttpApiAccess::capture, false},
      {"/api/display", HTTP_POST, &HttpApiAccess::display, false},
      {"/api/display/bitmap", HTTP_POST, &HttpApiAccess::displayBitmap, false},
      {"/api/pair/show", HTTP_POST, &HttpApiAccess::pairShow, false},
      {"/setup", HTTP_GET, &HttpApiAccess::setupPage, false},
      {"/api/setup/state", HTTP_GET, &HttpApiAccess::setupState, false},
      {"/api/setup/networks", HTTP_POST, &HttpApiAccess::setupAdd, false},
      {"/api/setup/delete", HTTP_POST, &HttpApiAccess::setupDelete, false},
      {"/api/setup/rescan", HTTP_POST, &HttpApiAccess::setupRescan, false},
      {"/api/setup/finish", HTTP_POST, &HttpApiAccess::setupFinish, false},
      {"/api/network/setup", HTTP_POST, &HttpApiAccess::networkSetup, false},
      {"/ws", HTTP_GET, &HttpApiAccess::webSocket, true},
      {"/*", HTTP_OPTIONS, &HttpApiAccess::options, false},
  };
  for (size_t i = 0; i < sizeof(routes) / sizeof(routes[0]); ++i) {
    httpd_uri_t uri;
    memset(&uri, 0, sizeof(uri));
    uri.uri = routes[i].uri;
    uri.method = routes[i].method;
    uri.handler = routes[i].handler;
    uri.user_ctx = this;
    uri.is_websocket = routes[i].webSocket;
    if (httpd_register_uri_handler(handle, &uri) != ESP_OK) {
      httpd_stop(handle);
      return false;
    }
  }
  server_ = handle;
  gInstance = this;
  bridge_.setEventWake(&HttpApiAccess::wake, this);
  return true;
}

bool HttpApi::running() const {
  return server_ != nullptr;
}

void HttpApi::end() {
  if (server_ == nullptr) {
    return;
  }
  bridge_.setEventWake(nullptr, nullptr);
  httpd_stop(static_cast<httpd_handle_t>(server_));
  server_ = nullptr;
  if (gInstance == this) {
    gInstance = nullptr;
  }
  for (uint8_t i = 0; i < kMaxWebSocketClients; ++i) {
    clientFds_[i] = -1;
    authed_[i] = false;
    helloPending_[i] = false;
  }
  bridge_.setWebSocketClients(0);
}

// Server task only (handshake handler). The client starts unauthenticated.
void HttpApi::addClient(int fd) {
  closeExpiredClients(uptimeMs());
  int freeSlot = -1;
  for (uint8_t i = 0; i < kMaxWebSocketClients; ++i) {
    if (clientFds_[i] == fd) {
      freeSlot = i;
      break;
    }
    if (clientFds_[i] < 0 && freeSlot < 0) {
      freeSlot = i;
    }
  }
  if (freeSlot < 0) {
    httpd_sess_trigger_close(static_cast<httpd_handle_t>(server_), fd);  // too many clients
    return;
  }
  clientFds_[freeSlot] = fd;
  authed_[freeSlot] = false;
  authDeadlineMs_[freeSlot] = uptimeMs() + kAuthTimeoutMs;
  helloPending_[freeSlot] = false;
}

// Server task only. True if the code is right; the client then gets the
// greeting and every following event.
bool HttpApi::authenticateClient(int fd, const char* token, size_t length, uint32_t clientId) {
  authLockEnter();
  const AuthCheck result = auth_.check(token, length, clientId, uptimeMs());
  authLockExit();
  if (result != AuthCheck::Ok) {
    return false;
  }
  for (uint8_t i = 0; i < kMaxWebSocketClients; ++i) {
    if (clientFds_[i] == fd) {
      authed_[i] = true;
      helloPending_[i] = true;
    }
  }
  bridge_.noteRequest(uptimeMs());
  publishClientCount();
  queueWork();
  return true;
}

// Server task only: unauthenticated clients past their deadline are closed.
void HttpApi::closeExpiredClients(uint32_t nowMs) {
  for (uint8_t i = 0; i < kMaxWebSocketClients; ++i) {
    if (clientFds_[i] >= 0 && !authed_[i] && timeReached(nowMs, authDeadlineMs_[i])) {
      const int fd = clientFds_[i];
      removeClient(fd);
      httpd_sess_trigger_close(static_cast<httpd_handle_t>(server_), fd);
    }
  }
}

// Server task only (close callback, failed sends).
void HttpApi::removeClient(int fd) {
  bool changed = false;
  for (uint8_t i = 0; i < kMaxWebSocketClients; ++i) {
    if (clientFds_[i] == fd) {
      changed = changed || authed_[i];
      clientFds_[i] = -1;
      authed_[i] = false;
      helloPending_[i] = false;
    }
  }
  if (changed) {
    publishClientCount();
  }
}

void HttpApi::publishClientCount() {
  uint8_t count = 0;
  for (uint8_t i = 0; i < kMaxWebSocketClients; ++i) {
    count = static_cast<uint8_t>(count + (clientFds_[i] >= 0 && authed_[i] ? 1 : 0));
  }
  bridge_.setWebSocketClients(count);
}

// Any task. At most one send job is queued at a time.
void HttpApi::queueWork() {
  void* server = server_;
  bool queue = false;
  portENTER_CRITICAL(&gWorkLock);
  if (server != nullptr && !workQueued_) {
    workQueued_ = true;
    queue = true;
  }
  portEXIT_CRITICAL(&gWorkLock);
  if (queue && httpd_queue_work(static_cast<httpd_handle_t>(server), &HttpApiAccess::work,
                                this) != ESP_OK) {
    portENTER_CRITICAL(&gWorkLock);
    workQueued_ = false;
    portEXIT_CRITICAL(&gWorkLock);
  }
}

// Server task (queued work): greetings for new clients, then every queued event.
void HttpApi::sendPending() {
  portENTER_CRITICAL(&gWorkLock);
  workQueued_ = false;  // events posted from now on queue another job
  const bool closeAll = closeAllPending_;
  closeAllPending_ = false;
  portEXIT_CRITICAL(&gWorkLock);
  if (server_ == nullptr) {
    return;
  }
  if (closeAll) {
    // The pairing code changed: every session must authenticate again.
    for (uint8_t i = 0; i < kMaxWebSocketClients; ++i) {
      const int fd = clientFds_[i];
      if (fd >= 0) {
        removeClient(fd);
        httpd_sess_trigger_close(static_cast<httpd_handle_t>(server_), fd);
      }
    }
  }
  closeExpiredClients(uptimeMs());
  for (uint8_t i = 0; i < kMaxWebSocketClients; ++i) {
    if (clientFds_[i] < 0 || !authed_[i] || !helloPending_[i]) {
      continue;
    }
    helloPending_[i] = false;
    JsonWriter w(gEventJson, sizeof(gEventJson));
    char deviceId[kDeviceIdLength + 1];
    readDeviceId(deviceId);
    const bool known = bridge_.readSnapshot(gSnapshot);  // server task: gSnapshot is its own
    writeHelloJson(w, uptimeMs(), deviceId, known ? &gSnapshot : nullptr);
    if (!w.ok()) {
      continue;
    }
    httpd_ws_frame_t frame;
    memset(&frame, 0, sizeof(frame));
    frame.type = HTTPD_WS_TYPE_TEXT;
    frame.payload = reinterpret_cast<uint8_t*>(gEventJson);
    frame.len = w.length();
    const int fd = clientFds_[i];
    if (httpd_ws_send_frame_async(static_cast<httpd_handle_t>(server_), fd, &frame) != ESP_OK) {
      removeClient(fd);
    }
  }
  ApiEvent event;
  while (bridge_.takeEvent(event)) {
    JsonWriter w(gEventJson, sizeof(gEventJson));
    writeEventJson(w, event);
    if (w.ok()) {
      sendToClients(w.c_str(), w.length());
    }
  }
}

void HttpApi::sendToClients(const char* text, size_t length) {
  httpd_handle_t server = static_cast<httpd_handle_t>(server_);
  for (uint8_t i = 0; i < kMaxWebSocketClients; ++i) {
    const int fd = clientFds_[i];
    if (fd < 0 || !authed_[i]) {
      continue;  // never send events before authentication
    }
    if (httpd_ws_get_fd_info(server, fd) != HTTPD_WS_CLIENT_WEBSOCKET) {
      removeClient(fd);
      continue;
    }
    httpd_ws_frame_t frame;
    memset(&frame, 0, sizeof(frame));
    frame.type = HTTPD_WS_TYPE_TEXT;
    frame.payload = reinterpret_cast<uint8_t*>(const_cast<char*>(text));
    frame.len = length;
    if (httpd_ws_send_frame_async(server, fd, &frame) != ESP_OK) {
      removeClient(fd);
      httpd_sess_trigger_close(server, fd);
    }
  }
}

}  // namespace visionx

#endif  // ARDUINO_ARCH_ESP32
