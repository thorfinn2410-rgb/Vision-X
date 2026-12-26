// Contract fixtures between the firmware and the Companion (Part 5).
//
// 1. Device -> Companion: the firmware's real serialized documents, built
//    from fixed inputs with the same ApiFormat / BleSession code the HTTP,
//    WebSocket and Bluetooth handlers use, compared byte for byte with
//    test/contract/device/*.json (and MANIFEST.json). Any drift fails.
//    VISIONX_CONTRACT_WRITE=1 rewrites the files instead (see README.md).
// 2. Companion -> device: test/contract/companion/display_requests.json (a
//    verbatim copy of the Companion's fixture) is fed through the parser of
//    POST /api/display (parseDisplayRequest) and DisplayManager, and every
//    OLED page and line is checked against the Companion's expectation.
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <unity.h>

#include <string>
#include <vector>

#include "ApiJson.h"
#include "BleSession.h"
#include "DisplayManager.h"
#include "EnumNames.h"
#include "Json.h"
#include "VisionXController.h"

using namespace visionx;

void setUp() {}
void tearDown() {}

namespace {

// ---------------------------------------------------------------- files ----

std::string projectRoot() {
  const char* env = getenv("VISIONX_CONTRACT_ROOT");
  if (env != nullptr && env[0] != '\0') {
    std::string root(env);
    if (root[root.size() - 1] != '/') root += '/';
    return root;
  }
  const std::string file(__FILE__);
  const std::string tail("test/native/test_contract/test_contract.cpp");
  if (file.size() >= tail.size() &&
      file.compare(file.size() - tail.size(), tail.size(), tail) == 0) {
    return file.substr(0, file.size() - tail.size());
  }
  return std::string();  // relative to the working directory (the project)
}

bool writeMode() {
  const char* env = getenv("VISIONX_CONTRACT_WRITE");
  return env != nullptr && strcmp(env, "1") == 0;
}

bool readFile(const std::string& path, std::string& out) {
  FILE* f = fopen(path.c_str(), "rb");
  if (f == nullptr) return false;
  char buffer[4096];
  size_t n;
  out.clear();
  while ((n = fread(buffer, 1, sizeof(buffer), f)) > 0) out.append(buffer, n);
  fclose(f);
  return true;
}

bool writeFile(const std::string& path, const std::string& data) {
  FILE* f = fopen(path.c_str(), "wb");
  if (f == nullptr) return false;
  const bool ok = fwrite(data.data(), 1, data.size(), f) == data.size();
  return fclose(f) == 0 && ok;
}

// Byte-for-byte check (or rewrite) of one file under test/contract/device/.
void checkFile(const char* file, const std::string& actual) {
  const std::string path = projectRoot() + "test/contract/device/" + file;
  if (writeMode()) {
    TEST_ASSERT_TRUE_MESSAGE(writeFile(path, actual), path.c_str());
    return;
  }
  std::string expected;
  if (!readFile(path, expected)) {
    std::string message = "missing fixture " + path + " (run with VISIONX_CONTRACT_WRITE=1)";
    TEST_FAIL_MESSAGE(message.c_str());
  }
  if (expected != actual) {
    size_t at = 0;
    while (at < expected.size() && at < actual.size() && expected[at] == actual[at]) ++at;
    char message[512];
    snprintf(message, sizeof(message),
             "contract drift in %s at byte %u: committed \"%.60s\" / firmware \"%.60s\"", file,
             static_cast<unsigned>(at), expected.c_str() + (at < expected.size() ? at : 0),
             actual.c_str() + (at < actual.size() ? at : 0));
    TEST_FAIL_MESSAGE(message);
  }
}

struct ManifestEntry {
  std::string file;
  std::string kind;  // http | ws-event | ble
  std::string name;  // route or event name
  std::string notes;
};
std::vector<ManifestEntry> gManifest;

void fixture(const char* file, const char* kind, const char* name, const char* notes,
             const JsonWriter& w) {
  TEST_ASSERT_TRUE_MESSAGE(w.ok(), file);
  ManifestEntry e;
  e.file = file;
  e.kind = kind;
  e.name = name;
  e.notes = notes;
  gManifest.push_back(e);
  checkFile(file, std::string(w.c_str(), w.length()));
}

void fixtureText(const char* file, const char* kind, const char* name, const char* notes,
                 const char* text) {
  ManifestEntry e;
  e.file = file;
  e.kind = kind;
  e.name = name;
  e.notes = notes;
  gManifest.push_back(e);
  checkFile(file, std::string(text));
}

// ---------------------------------------------------------- fixed inputs ----

const char kDeviceId[] = "vx-0123456789ab";
const char kCardId[] = "0011223344556677";
const uint32_t kBootId = 0x9f8e7d6cu;
const uint32_t kSnapshotUptimeMs = 123456;
const uint64_t kSnapshotEpochMs = 1765600000000ull;  // 2025-12-13T04:26:40Z
const uint32_t kNowMs = 123706;                       // 250 ms after the snapshot
const uint64_t kCapturedAtMs = 1765599990000ull;

static char gBuf[16384];

StorageMediaMeta meta(bool crcKnown, uint32_t crc, uint32_t offset, uint64_t capturedAt) {
  StorageMediaMeta m;
  memset(&m, 0, sizeof(m));
  m.crcKnown = crcKnown;
  m.crc32 = crc;
  m.crcOffset = offset;
  m.capturedAtMs = capturedAt;
  return m;
}

StorageImageInfo photo(uint32_t id, uint32_t size, const StorageMediaMeta& m) {
  StorageImageInfo p;
  memset(&p, 0, sizeof(p));
  snprintf(p.name, sizeof(p.name), "IMG_%06u.jpg", static_cast<unsigned>(id));
  p.sequence = id;
  p.sizeBytes = size;
  p.meta = m;
  return p;
}

StorageVideoInfo video(uint32_t id, uint32_t size, uint32_t frames, uint32_t durationMs,
                       const StorageMediaMeta& m) {
  StorageVideoInfo v;
  memset(&v, 0, sizeof(v));
  snprintf(v.name, sizeof(v.name), "VID_%06u.avi", static_cast<unsigned>(id));
  v.sequence = id;
  v.sizeBytes = size;
  v.width = 320;
  v.height = 240;
  v.frames = frames;
  v.durationMs = durationMs;
  v.meta = m;
  return v;
}

// The fixed card: photos 37-40 and videos 4-5, newest first.
// IMG 40: crc + capturedAt; IMG 39: crc, clock not valid (capturedAt null,
// timeValid false); IMG 38 / 37 and VID 4: older firmware (crc32 null).
void mediaSet(StorageImageInfo (&photos)[4], StorageVideoInfo (&videos)[2]) {
  photos[0] = photo(40, 48211, meta(true, 0x1a2b3c4du, 0, kCapturedAtMs));
  photos[1] = photo(39, 51022, meta(true, 0x5e6f7081u, 0, 0));
  photos[2] = photo(38, 47100, meta(false, 0, 0, 0));
  photos[3] = photo(37, 46000, meta(false, 0, 0, 0));
  videos[0] = video(5, 812000, 78, 10012, meta(true, 0x0a0b0c0du, 224, kCapturedAtMs - 60000));
  videos[1] = video(4, 640000, 61, 7800, meta(false, 0, 0, 0));
}

void fullSnapshot(DeviceSnapshot& s) {
  memset(&s, 0, sizeof(s));
  s.valid = true;
  s.uptimeMs = kSnapshotUptimeMs;
  s.state = OperatingState::Idle;
  s.faultText = "";
  strcpy(s.deviceId, kDeviceId);
  s.bootId = kBootId;
  s.timeValid = true;
  s.epochMs = kSnapshotEpochMs;
  s.camera.state = CameraState::Ready;
  s.camera.lastError = CameraError::None;
  s.camera.sensorPid = 0x26;
  s.storage.state = StorageState::Ready;
  s.storage.lastResult = StorageResult::Ok;
  s.storage.cardType = StorageCardType::Sdhc;
  s.storage.capacityKnown = true;
  s.storage.totalBytes = 31914983424ull;
  s.storage.freeBytes = 30700000000ull;
  s.storage.imageCountKnown = true;
  s.storage.imageCount = 4;
  strcpy(s.storage.lastSavedName, "IMG_000040.jpg");
  s.storage.videoCountKnown = true;
  s.storage.videoCount = 2;
  s.storage.metadataReady = true;
  s.storage.cardIdKnown = true;
  strcpy(s.storage.cardId, kCardId);
  s.display.state = DisplayState::Ready;
  s.display.lastError = DisplayError::None;
  s.display.framesPresented = 120;
  s.display.retryDelayMs = 1000;
  s.displayPanelFound = true;
  s.displayAddress = 0x3C;
  s.displayTextPaged = true;
  s.displayWindow.answerId = 3;
  s.displayWindow.firstPage = 7;
  s.displayWindow.totalPages = 35;
  s.displayWindow.initialPage = 7;
  s.displayWindow.manual = true;
  s.displayWindowPage = 9;
  s.touch.state = TouchState::Ready;
  s.touch.lastError = TouchError::None;
  s.touch.polarityProvisional = true;
  s.touch.edgesReplayed = 42;
  s.gestureState = GestureState::Ready;
  s.encoderPosition = 4;
  s.errorStats.recorded = 1;
  s.errorStats.errors = 1;
  s.recentErrorCount = 1;
  s.recentErrors[0].sequence = 1;
  s.recentErrors[0].timeMs = 98000;
  s.recentErrors[0].source = ErrorSource::Camera;
  s.recentErrors[0].severity = ErrorSeverity::Error;
  s.recentErrors[0].event = ErrorEvent::CaptureFailed;
  s.recentErrors[0].code = static_cast<uint16_t>(CameraError::CaptureFailed);
  s.network.storeLoaded = true;
  s.network.savedCount = 2;
  s.network.mode = NetworkMode::Automatic;
  s.network.manualSlot = -1;
  s.network.policyState = NetworkPolicyState::Connected;
  s.network.wifiState = WiFiState::StationConnected;
  s.network.connected = true;
  s.network.currentSlot = 0;
  strcpy(s.network.ssid, "HomeNet");
  strcpy(s.network.ipv4, "192.168.1.23");
  s.network.rssiDbm = -54;
  s.network.channel = 6;
  s.network.connectedForMs = 60000;
  s.network.scanCount = 1;
  s.network.qualityKnown = true;
  s.network.latencyMs = 9;
  s.network.qualityAgeMs = 4000;
  s.network.internet = InternetState::Unknown;
  s.network.mdnsActive = true;
  s.network.timeSyncStarted = true;
  s.network.setupPhase = SetupPhase::Off;
  s.photosSaved = 3;
  s.lastPhotoSequence = 40;
  s.lastVideoSequence = 5;
  s.analyzeRequests = 8;
  s.analyzeIgnored = 1;
  s.diagnostics.memoryValid = true;
  s.diagnostics.internalHeapFreeBytes = 141000;
  s.diagnostics.internalHeapMinFreeBytes = 98000;
  s.diagnostics.internalLargestFreeBlockBytes = 65524;
  s.diagnostics.psramFreeBytes = 7900000;
  s.diagnostics.loopStackFreeBytes = 3500;
  s.diagnostics.httpStackFreeBytes = 2900;
  s.diagnostics.bleStackFreeBytes = 3100;
  s.diagnostics.loopMaxMs = 180;
  s.diagnostics.loopStalls = 0;
  s.diagnostics.loopStallThresholdMs = 200;
}

// Just after boot: no card, clock not set, diagnostics not read yet, Wi-Fi
// still connecting, no answer window.
void unknownSnapshot(DeviceSnapshot& s) {
  memset(&s, 0, sizeof(s));
  s.valid = true;
  s.uptimeMs = 2500;
  s.state = OperatingState::Idle;
  s.faultText = "";
  strcpy(s.deviceId, kDeviceId);
  s.bootId = kBootId;
  s.camera.state = CameraState::Ready;
  s.storage.state = StorageState::NotMounted;
  s.storage.lastResult = StorageResult::MountFailed;
  s.display.state = DisplayState::Ready;
  s.displayPanelFound = true;
  s.displayAddress = 0x3C;
  s.touch.state = TouchState::Ready;
  s.touch.polarityProvisional = true;
  s.gestureState = GestureState::Ready;
  s.network.storeLoaded = true;
  s.network.savedCount = 1;
  s.network.manualSlot = -1;
  s.network.policyState = NetworkPolicyState::Connecting;
  s.network.wifiState = WiFiState::StationConnecting;
  s.network.currentSlot = 0;
  strcpy(s.network.ssid, "HomeNet");
  s.diagnostics.loopStackFreeBytes = -1;
  s.diagnostics.httpStackFreeBytes = -1;
  s.diagnostics.bleStackFreeBytes = -1;
  s.diagnostics.loopStallThresholdMs = 200;
}

ApiClientActivity oneDashboard() {
  ApiClientActivity c;
  memset(&c, 0, sizeof(c));
  c.webSocketClients = 1;
  c.requestSeen = true;
  c.lastRequestMs = kNowMs;
  return c;
}

void errorBody(JsonWriter& w, const ApiStatusError& e) { writeErrorJson(w, e.code, e.message); }

ApiEvent event(ApiEventType type, ApiEventSource source, uint32_t timeMs) {
  ApiEvent e;
  memset(&e, 0, sizeof(e));
  e.type = type;
  e.source = source;
  e.timeMs = timeMs;
  return e;
}

// ------------------------------------------------- display (real path) ----

class RecordingBackend : public IDisplayBackend {
 public:
  RecordingBackend() : last() {}
  DisplayBackendResult begin() override { return DisplayBackendResult::Ok; }
  DisplayBackendResult present(const DisplayFrame& frame) override {
    last = frame;
    return DisplayBackendResult::Ok;
  }
  DisplayFrame last;
};

// What VisionXController does with a parsed ShowText / ClearText request
// (serviceApiRequest): showTextWindow for an answer window, else showText;
// the reply carries textPageCount() and the Truncated flag.
struct DisplayOutcome {
  ViewResult result;
  uint32_t pages;  // the response's "pages" (0 unless paged)
  bool truncated;
};

DisplayOutcome applyDisplayRequest(DisplayManager& display, const ApiRequest& request) {
  DisplayOutcome o;
  memset(&o, 0, sizeof(o));
  if (request.type == ApiRequestType::ClearText) {
    display.clearMessage();
    o.result = ViewResult::Accepted;
    return o;
  }
  o.result = (request.paging.answerId != 0)
                 ? display.showTextWindow(request.text, request.arg0, request.paging)
                 : display.showText(request.text, request.arg0);
  o.pages = display.textPageCount();
  o.truncated = o.result == ViewResult::Truncated;
  return o;
}

// One POST /api/display body through parseDisplayRequest, the controller's
// dispatch and DisplayManager; returns the response document.
DisplayOutcome postDisplay(DisplayManager& display, const char* body, ApiRequest& request) {
  memset(&request, 0, sizeof(request));
  ApiStatusError error;
  const bool parsed = parseDisplayRequest(body, strlen(body), request, error);
  TEST_ASSERT_TRUE_MESSAGE(parsed, error.message);
  return applyDisplayRequest(display, request);
}

// ------------------------------------------- minimal JSON scanning (test) ----
// Only to walk the Companion's fixture file; the values themselves are read
// with the firmware's JsonReader.

const char* skipSpace(const char* p, const char* end) {
  while (p < end && (*p == ' ' || *p == '\n' || *p == '\r' || *p == '\t')) ++p;
  return p;
}

// Returns the end of the JSON value starting at p (string, object, array or
// scalar), or nullptr.
const char* skipValue(const char* p, const char* end) {
  if (p >= end) return nullptr;
  if (*p == '"') {
    for (++p; p < end; ++p) {
      if (*p == '\\') {
        ++p;
      } else if (*p == '"') {
        return p + 1;
      }
    }
    return nullptr;
  }
  if (*p == '{' || *p == '[') {
    int depth = 0;
    while (p < end) {
      if (*p == '"') {
        p = skipValue(p, end);
        if (p == nullptr) return nullptr;
        continue;
      }
      if (*p == '{' || *p == '[') ++depth;
      if (*p == '}' || *p == ']') {
        --depth;
        if (depth == 0) return p + 1;
      }
      ++p;
    }
    return nullptr;
  }
  while (p < end && *p != ',' && *p != '}' && *p != ']' && *p != ' ' && *p != '\n') ++p;
  return p;
}

// The raw text of member `key` of the top-level object [p, end) (key matched
// literally; the fixture keys need no escapes).
bool member(const char* p, const char* end, const char* key, const char*& valueStart,
            const char*& valueEnd) {
  p = skipSpace(p, end);
  if (p >= end || *p != '{') return false;
  ++p;
  const size_t keyLength = strlen(key);
  while (true) {
    p = skipSpace(p, end);
    if (p >= end || *p == '}') return false;
    const char* keyEnd = skipValue(p, end);
    if (keyEnd == nullptr) return false;
    const bool match = static_cast<size_t>(keyEnd - p) == keyLength + 2 &&
                       memcmp(p + 1, key, keyLength) == 0;
    p = skipSpace(keyEnd, end);
    if (p >= end || *p != ':') return false;
    p = skipSpace(p + 1, end);
    const char* vEnd = skipValue(p, end);
    if (vEnd == nullptr) return false;
    if (match) {
      valueStart = p;
      valueEnd = vEnd;
      return true;
    }
    p = skipSpace(vEnd, end);
    if (p < end && *p == ',') ++p;
  }
}

// JSON.stringify form of a value: whitespace outside strings removed.
std::string compact(const char* p, const char* end) {
  std::string out;
  bool inString = false;
  for (; p < end; ++p) {
    const char c = *p;
    if (inString) {
      out += c;
      if (c == '\\' && p + 1 < end) {
        out += *++p;
      } else if (c == '"') {
        inString = false;
      }
    } else if (c == '"') {
      inString = true;
      out += c;
    } else if (c != ' ' && c != '\n' && c != '\r' && c != '\t') {
      out += c;
    }
  }
  return out;
}

// A JSON string token decoded with the firmware's JsonReader.
std::string decodeString(const char* p, const char* end) {
  std::string wrapped = "{\"s\":" + std::string(p, end) + "}";
  char out[1024];
  bool truncated = false;
  TEST_ASSERT_TRUE(JsonReader::getString(wrapped.c_str(), wrapped.size(), "s", out, sizeof(out),
                                         &truncated));
  TEST_ASSERT_FALSE(truncated);
  return std::string(out);
}

}  // namespace

// ============================== device -> Companion ===========================

void test_http_info_and_root() {
  static DeviceSnapshot s;
  fullSnapshot(s);
  JsonWriter w(gBuf, sizeof(gBuf));
  writeInfoJson(w, true, kDeviceId, &s, kNowMs);
  fixture("http_info.json", "http", "GET /api/info",
          "Public. Card mounted, clock valid (time.epochMs = snapshot epoch + 250 ms).", w);
  JsonWriter b(gBuf, sizeof(gBuf));
  writeInfoJson(b, false, kDeviceId, nullptr, 900);
  fixture("http_info_before_snapshot.json", "http", "GET /api/info",
          "Right after boot, before the first status snapshot and before a pairing code exists: "
          "cardId, bootId null, time invalid.",
          b);
  JsonWriter r(gBuf, sizeof(gBuf));
  writeRootJson(r);
  fixture("http_root.json", "http", "GET /", "Public.", r);
}

void test_http_status() {
  static DeviceSnapshot s;
  fullSnapshot(s);
  JsonWriter w(gBuf, sizeof(gBuf));
  writeStatusJson(w, s, oneDashboard(), kNowMs);
  fixture("http_status.json", "http", "GET /api/status",
          "Idle, card and clock known, diagnostics read, an AI answer window on the OLED "
          "(display.answer), one recent error. Same document over BLE (op status).",
          w);
  unknownSnapshot(s);
  ApiClientActivity none;
  memset(&none, 0, sizeof(none));
  JsonWriter u(gBuf, sizeof(gBuf));
  writeStatusJson(u, s, none, 2600);
  fixture("http_status_unknowns.json", "http", "GET /api/status",
          "Just after boot: no card (cardId null, counts null), clock invalid, diagnostics not "
          "read yet (null), Wi-Fi connecting, no request seen.",
          u);
}

void test_http_network() {
  static DeviceSnapshot s;
  fullSnapshot(s);
  static NetworkInfo info;
  memset(&info, 0, sizeof(info));
  info.mode = NetworkMode::Automatic;
  info.manualSlot = -1;
  info.savedCount = 2;
  info.saved[0].slot = 0;
  strcpy(info.saved[0].ssid, "HomeNet");
  info.saved[0].lastSuccessOrder = 2;
  info.saved[0].successes = 12;
  info.savedQuality[0].known = true;
  info.savedQuality[0].latencyMs = 9;
  info.savedScored[0] = true;
  info.savedScore[0] = 81;
  info.saved[1].slot = 1;
  strcpy(info.saved[1].ssid, "Phone hotspot");
  info.saved[1].phoneHotspot = true;
  info.saved[1].successes = 3;
  info.scanCount = 2;
  strcpy(info.scan[0].ssid, "HomeNet");
  info.scan[0].rssi = -54;
  info.scan[0].channel = 6;
  info.scan[0].secured = true;
  strcpy(info.scan[1].ssid, "Cafe WiFi");
  info.scan[1].rssi = -71;
  info.scan[1].channel = 11;
  info.scan[1].secured = false;
  info.scanId = 3;
  JsonWriter w(gBuf, sizeof(gBuf));
  writeNetworkJson(w, info, s.network);
  fixture("http_network.json", "http", "GET /api/network",
          "Two saved networks (no passwords ever), a two-entry scan.", w);
  JsonWriter m(gBuf, sizeof(gBuf));
  writeNetworkModeJson(m, NetworkMode::Manual, 1);
  fixture("http_network_mode.json", "http", "POST /api/network/mode",
          "Body {\"mode\":\"manual\",\"slot\":1}.", m);
}

void test_http_lists() {
  StorageImageInfo photos[4];
  StorageVideoInfo videos[2];
  mediaSet(photos, videos);

  ListPage page = {0, false, 0, 3};
  JsonWriter n(gBuf, sizeof(gBuf));
  writePhotoListJson(n, photos, 3, 4, page, true);
  fixture("http_photos_newest.json", "http", "GET /api/photos?limit=3",
          "Newest first. IMG 40 has crc32 + capturedAt; IMG 39 crc32 but timeValid false; "
          "IMG 38 crc32 null (saved by older firmware). more = older photos follow.",
          n);

  page.before = 38;
  page.limit = 3;
  JsonWriter b(gBuf, sizeof(gBuf));
  writePhotoListJson(b, photos + 3, 1, 4, page, false);
  fixture("http_photos_before.json", "http", "GET /api/photos?before=38&limit=3",
          "The next (last) newest-first page.", b);

  StorageImageInfo oldest[2] = {photos[3], photos[2]};
  ListPage after = {0, true, 0, 2};
  JsonWriter a(gBuf, sizeof(gBuf));
  writePhotoListJson(a, oldest, 2, 4, after, true);
  fixture("http_photos_after.json", "http", "GET /api/photos?after=0&limit=2",
          "v2 after paging: oldest first; more = newer photos follow (next: after=38).", a);

  ListPage vpage = {0, false, 0, 10};
  JsonWriter v(gBuf, sizeof(gBuf));
  writeVideoListJson(v, videos, 2, 2, vpage, false);
  fixture("http_videos_newest.json", "http", "GET /api/videos",
          "Newest first, default limit 10. VID 5 crc32 with crcOffset 224; VID 4 crc32 null.", v);

  ListPage vafter = {0, true, 4, 10};
  JsonWriter va(gBuf, sizeof(gBuf));
  writeVideoListJson(va, videos, 1, 2, vafter, false);
  fixture("http_videos_after.json", "http", "GET /api/videos?after=4",
          "v2 after paging, oldest first.", va);

  // before + after: the 400 the handler sends (checkListPaging -> writeErrorJson).
  ListPage both;
  const char* message =
      checkListPaging(MediaKind::Photo, true, true, 40, true, true, 10, both);
  TEST_ASSERT_NOT_NULL(message);
  JsonWriter e(gBuf, sizeof(gBuf));
  writeErrorJson(e, "InvalidArgument", message);
  fixture("http_error_before_and_after.json", "http", "GET /api/photos?before=40&after=10",
          "400 Bad Request. Same body for /api/videos and the BLE photos op (inside the BLE "
          "error envelope).",
          e);
}

void test_http_commands() {
  JsonWriter c(gBuf, sizeof(gBuf));
  writeCaptureJson(c, 41, "IMG_000041.jpg", 49876, meta(true, 0xcbf43926u, 0, kCapturedAtMs + 5000));
  fixture("http_capture.json", "http", "POST /api/capture", "200 after the photo is saved.", c);

  // POST /api/display through the real parser and DisplayManager.
  RecordingBackend backend;
  DisplayManager display(&backend);
  TEST_ASSERT_TRUE(display.begin() == DisplayError::None);
  ApiRequest request;
  DisplayOutcome o = postDisplay(
      display,
      "{\"text\":\"Summary\\nA cup of coffee.\\n\\nFull answer\\nA white cup of black\\ncoffee "
      "stands on a\\nwooden table.\",\"durationMs\":60000,\"answerId\":1,\"firstPage\":0,"
      "\"totalPages\":3,\"page\":0,\"manual\":true,\"requestId\":7}",
      request);
  TEST_ASSERT_EQUAL_UINT32(3, o.pages);
  JsonWriter d(gBuf, sizeof(gBuf));
  writeDisplayResultJson(d, request.type == ApiRequestType::ClearText, o.pages, o.truncated);
  fixture("http_display_window.json", "http", "POST /api/display",
          "An answer window of 3 pages (answerId 1, requestId 7).", d);

  o = postDisplay(display, "{\"text\":\"Already analysing\",\"durationMs\":8000}", request);
  JsonWriter s(gBuf, sizeof(gBuf));
  writeDisplayResultJson(s, request.type == ApiRequestType::ClearText, o.pages, o.truncated);
  fixture("http_display_short.json", "http", "POST /api/display",
          "Text that fits one screen (up to 4 lines, no page indicator): pages is 0.", s);

  o = postDisplay(display, "{\"text\":\"\"}", request);
  JsonWriter x(gBuf, sizeof(gBuf));
  writeDisplayResultJson(x, request.type == ApiRequestType::ClearText, o.pages, o.truncated);
  fixture("http_display_cleared.json", "http", "POST /api/display", "Empty text clears.", x);

  JsonWriter bm(gBuf, sizeof(gBuf));
  writeBitmapResultJson(bm, 2);
  fixture("http_display_bitmap.json", "http", "POST /api/display/bitmap?pages=2",
          "Two 1024-byte image pages.", bm);

  JsonWriter vs(gBuf, sizeof(gBuf));
  writeVideoStartJson(vs, 10000);
  fixture("http_video_start.json", "http", "POST /api/video/start", "Body {\"durationMs\":10000}.",
          vs);

  JsonWriter ok(gBuf, sizeof(gBuf));
  writeOkJson(ok);
  fixture("http_ok.json", "http",
          "POST /api/video/stop | /api/network/scan | /api/network/internet-check | "
          "/api/network/setup",
          "The same body for every simple command.", ok);

  static_assert(VisionXController::kPairingCodeMs == 60000, "pairing code display time");
  JsonWriter p(gBuf, sizeof(gBuf));
  writePairShowJson(p, VisionXController::kPairingCodeMs);
  fixture("http_pair_show.json", "http", "POST /api/pair/show",
          "202 Accepted. Public. The code itself is never in any response.", p);
}

void test_http_errors() {
  struct Case {
    const char* file;
    const char* route;
    const char* notes;
    ApiStatusError error;
  };
  const Case cases[] = {
      {"http_error_unauthorized.json", "any authenticated route",
       "401, header WWW-Authenticate: Bearer realm=\"VisionX\".", kErrorUnauthorized},
      {"http_error_too_many_attempts.json", "any authenticated route",
       "429, header Retry-After (seconds).", kErrorTooManyAttempts},
      {"http_error_not_paired.json", "any authenticated route, POST /api/pair/show",
       "503: no pairing code exists yet.", kErrorNotPaired},
      {"http_error_pair_shown_recently.json", "POST /api/pair/show",
       "429, header Retry-After (seconds).", kErrorPairShownRecently},
      {"http_error_starting.json", "GET /api/status", "503 before the first snapshot.",
       kErrorStarting},
      {"http_error_range_not_satisfiable.json", "GET /api/photos/{id} | /api/videos/{id}",
       "416, header Content-Range: bytes */<size>.", kErrorRangeNotSatisfiable},
      {"http_error_text_too_long.json", "POST /api/display", "413.", kErrorTextTooLong},
      {"http_error_error_screen_active.json", "POST /api/display", "409.",
       kErrorTextOnErrorScreen},
      {"http_error_payload_too_large.json", "any POST", "413: body of 1536 bytes or more.",
       kErrorPayloadTooLarge},
      {"http_error_busy.json", "POST /api/video/start | /api/pair/show | ...",
       "409 from the shared ApiStatus table (POST /api/capture adds the state: "
       "\"Device is busy (Recording)\").",
       apiStatusError(ApiStatus::Busy)},
      {"http_error_storage_not_ready.json", "media routes", "503 (ApiStatus table).",
       apiStatusError(ApiStatus::NotReady)},
      {"http_error_not_found.json", "GET /api/photos/{id} | /api/videos/{id}",
       "404 (ApiStatus table).", apiStatusError(ApiStatus::NotFound)},
      {"http_error_storage_full.json", "POST /api/capture | /api/video/start",
       "507 (ApiStatus table).", apiStatusError(ApiStatus::StorageFull)},
      {"http_error_timeout.json", "any request served by the main loop",
       "504 (ApiStatus table); the operation may still complete.",
       apiStatusError(ApiStatus::Timeout)},
      {"http_error_fault.json", "commands", "503 (ApiStatus table).",
       apiStatusError(ApiStatus::Fault)},
  };
  for (size_t i = 0; i < sizeof(cases) / sizeof(cases[0]); ++i) {
    JsonWriter w(gBuf, sizeof(gBuf));
    errorBody(w, cases[i].error);
    fixture(cases[i].file, "http", cases[i].route, cases[i].notes, w);
  }
}

void test_ws_events() {
  static DeviceSnapshot s;
  fullSnapshot(s);
  JsonWriter h(gBuf, sizeof(gBuf));
  writeHelloJson(h, kNowMs, kDeviceId, &s);
  fixture("ws_device_connected.json", "ws-event", "DEVICE_CONNECTED",
          "After WebSocket auth (and after BLE auth: same JSON).", h);

  ApiEvent e = event(ApiEventType::CaptureComplete, ApiEventSource::Touch, kNowMs);
  e.value0 = 41;
  e.value1 = 49876;
  strcpy(e.text, "IMG_000041.jpg");
  e.media = meta(true, 0xcbf43926u, 0, kCapturedAtMs + 5000);
  JsonWriter c(gBuf, sizeof(gBuf));
  writeEventJson(c, e);
  fixture("ws_capture_complete.json", "ws-event", "CAPTURE_COMPLETE",
          "Touch double tap; crc32 and capturedAt known.", c);

  e.media = meta(true, 0x77665544u, 0, 0);
  e.source = ApiEventSource::Dashboard;
  JsonWriter cn(gBuf, sizeof(gBuf));
  writeEventJson(cn, e);
  fixture("ws_capture_complete_no_time.json", "ws-event", "CAPTURE_COMPLETE",
          "POST /api/capture before SNTP: capturedAt null, timeValid false.", cn);

  e = event(ApiEventType::VideoComplete, ApiEventSource::Touch, kNowMs);
  e.value0 = 5;
  e.value1 = 812000;
  e.value2 = 10012;
  e.value3 = 78;
  strcpy(e.text, "VID_000005.avi");
  e.media = meta(true, 0x0a0b0c0du, 224, kCapturedAtMs - 60000);
  JsonWriter v(gBuf, sizeof(gBuf));
  writeEventJson(v, e);
  fixture("ws_video_complete.json", "ws-event", "VIDEO_COMPLETE", "crcOffset 224.", v);

  e = event(ApiEventType::AnalyzeMedia, ApiEventSource::Encoder, kNowMs);
  e.value0 = 41;
  e.value1 = 5;
  e.value2 = 8;
  e.value3 = static_cast<int32_t>(kBootId);
  JsonWriter a(gBuf, sizeof(gBuf));
  writeEventJson(a, e);
  fixture("ws_analyze_media.json", "ws-event", "ANALYZE_MEDIA",
          "Encoder long press: newest photo and video, requestId 8, bootId. Dedupe by "
          "deviceId:bootId:requestId.",
          a);

  e.value0 = 0;
  e.value1 = 0;
  e.value2 = 9;
  JsonWriter an(gBuf, sizeof(gBuf));
  writeEventJson(an, e);
  fixture("ws_analyze_media_no_media.json", "ws-event", "ANALYZE_MEDIA",
          "No photo or video on the card: both null.", an);

  e = event(ApiEventType::DisplayPageRequest, ApiEventSource::Encoder, kNowMs);
  e.value0 = 3;
  e.value1 = 14;
  e.value2 = 1;
  JsonWriter p(gBuf, sizeof(gBuf));
  writeEventJson(p, e);
  fixture("ws_display_page_request.json", "ws-event", "DISPLAY_PAGE_REQUEST",
          "Scrolled forward past the window: send the window holding page 14 of answer 3.", p);

  e.value1 = 6;
  e.value2 = -1;
  JsonWriter pb(gBuf, sizeof(gBuf));
  writeEventJson(pb, e);
  fixture("ws_display_page_request_back.json", "ws-event", "DISPLAY_PAGE_REQUEST",
          "Scrolled back (direction -1).", pb);

  e = event(ApiEventType::DisplayUpdate, ApiEventSource::Dashboard, kNowMs);
  e.value0 = 3;
  strcpy(e.text, "Summary\nA cup of coffee.\n\nFull answer\nA whi");
  JsonWriter du(gBuf, sizeof(gBuf));
  writeEventJson(du, e);
  fixture("ws_display_update.json", "ws-event", "DISPLAY_UPDATE",
          "text = the first 47 bytes of the text; pages = paged pages (0 when it fits one screen).", du);

  e = event(ApiEventType::DisplayUpdate, ApiEventSource::Dashboard, kNowMs);
  e.value1 = 1;
  JsonWriter dc(gBuf, sizeof(gBuf));
  writeEventJson(dc, e);
  fixture("ws_display_update_cleared.json", "ws-event", "DISPLAY_UPDATE", "Cleared.", dc);

  e = event(ApiEventType::CaptureFailed, ApiEventSource::Touch, kNowMs);
  e.value0 = 1;
  e.code = static_cast<uint8_t>(StorageResult::InsufficientSpace);
  JsonWriter cf(gBuf, sizeof(gBuf));
  writeEventJson(cf, e);
  fixture("ws_capture_failed.json", "ws-event", "CAPTURE_FAILED", "stage save.", cf);

  e = event(ApiEventType::StorageError, ApiEventSource::Touch, kNowMs);
  e.code = static_cast<uint8_t>(StorageResult::MediaError);
  JsonWriter se(gBuf, sizeof(gBuf));
  writeEventJson(se, e);
  fixture("ws_storage_error.json", "ws-event", "STORAGE_ERROR", "", se);

  e = event(ApiEventType::VideoStarted, ApiEventSource::Touch, kNowMs);
  e.value0 = 30000;
  JsonWriter vst(gBuf, sizeof(gBuf));
  writeEventJson(vst, e);
  fixture("ws_video_started.json", "ws-event", "VIDEO_STARTED", "1 s touch hold: up to 30 s.",
          vst);

  e = event(ApiEventType::VideoStopping, ApiEventSource::Touch, kNowMs);
  e.value0 = 7400;
  JsonWriter vsp(gBuf, sizeof(gBuf));
  writeEventJson(vsp, e);
  fixture("ws_video_stopping.json", "ws-event", "VIDEO_STOPPING", "", vsp);

  e = event(ApiEventType::VideoFailed, ApiEventSource::Dashboard, kNowMs);
  e.value0 = 1;
  e.code = static_cast<uint8_t>(StorageResult::IoError);
  JsonWriter vf(gBuf, sizeof(gBuf));
  writeEventJson(vf, e);
  fixture("ws_video_failed.json", "ws-event", "VIDEO_FAILED", "stage storage; no file exists.",
          vf);

  e = event(ApiEventType::WifiConnected, ApiEventSource::Device, kNowMs);
  strcpy(e.text, "HomeNet");
  JsonWriter wc(gBuf, sizeof(gBuf));
  writeEventJson(wc, e);
  fixture("ws_wifi_connected.json", "ws-event", "WIFI_CONNECTED", "", wc);

  e.type = ApiEventType::WifiDisconnected;
  JsonWriter wd(gBuf, sizeof(gBuf));
  writeEventJson(wd, e);
  fixture("ws_wifi_disconnected.json", "ws-event", "WIFI_DISCONNECTED", "", wd);

  e = event(ApiEventType::EncoderRotation, ApiEventSource::Encoder, kNowMs);
  e.value0 = -2;
  e.value1 = 7;
  JsonWriter er(gBuf, sizeof(gBuf));
  writeEventJson(er, e);
  fixture("ws_encoder_rotation.json", "ws-event", "ENCODER_ROTATION", "", er);

  e = event(ApiEventType::EncoderClick, ApiEventSource::Encoder, kNowMs);
  JsonWriter ec(gBuf, sizeof(gBuf));
  writeEventJson(ec, e);
  fixture("ws_encoder_click.json", "ws-event", "ENCODER_CLICK", "Informational only.", ec);

  e = event(ApiEventType::EncoderLongPress, ApiEventSource::Encoder, kNowMs);
  JsonWriter el(gBuf, sizeof(gBuf));
  writeEventJson(el, e);
  fixture("ws_encoder_long_press.json", "ws-event", "ENCODER_LONG_PRESS",
          "ANALYZE_MEDIA follows unless in Fault or guarded.", el);

  fixtureText("ws_auth_failed.json", "ws-event", "AUTH_FAILED",
              "Wrong or missing auth message; the socket then closes.",
              VISIONX_WS_AUTH_FAILED_JSON);
  fixtureText("ws_pong.json", "ws-event", "PONG", "Answer to the text frame \"ping\".",
              VISIONX_WS_PONG_JSON);
}

namespace {

const char kToken[] = "ABCDEFGHJKLMNPQRSTUVWXYZ";

class ContractBleBackend : public IBleBackend {
 public:
  ContractBleBackend() : next(ApiStatus::Ok), subscribed(false) {
    memset(&reply, 0, sizeof(reply));
    fullSnapshot(snapshot);
  }
  ApiStatus call(const ApiRequest& request, ApiResponse& response, uint32_t) override {
    response = reply;
    if (request.type == ApiRequestType::ListPhotos && request.option) {
      // The fixed card, oldest first above request.arg2, as StorageManager lists it.
      StorageImageInfo photos[4];
      StorageVideoInfo videos[2];
      mediaSet(photos, videos);
      StorageImageInfo* out = static_cast<StorageImageInfo*>(request.buffer);
      const size_t room = request.capacity / sizeof(StorageImageInfo);
      uint32_t count = 0;
      bool more = false;
      for (int i = 3; i >= 0; --i) {
        if (photos[i].sequence <= request.arg2) continue;
        if (count < request.arg1 && count < room) {
          out[count++] = photos[i];
        } else {
          more = true;
        }
      }
      response.value0 = count;
      response.value1 = 4;
      response.value2 = more ? 1 : 0;
    }
    return next;
  }
  bool readSnapshot(DeviceSnapshot& out) override {
    out = snapshot;
    return true;
  }
  ApiClientActivity clientActivity() override {
    ApiClientActivity a = oneDashboard();
    a.bleClients = subscribed ? 1 : 0;
    return a;
  }
  bool hasToken() override { return true; }
  AuthCheck checkToken(const char* token, size_t length, uint32_t) override {
    if (length == 0) return AuthCheck::Missing;
    return (length == strlen(kToken) && memcmp(token, kToken, length) == 0) ? AuthCheck::Ok
                                                                              : AuthCheck::Invalid;
  }
  uint32_t retryAfterMs(uint32_t) override { return 30000; }
  void setSubscribed(bool on) override { subscribed = on; }

  ApiResponse reply;
  ApiStatus next;
  bool subscribed;
  DeviceSnapshot snapshot;
};

std::string bleRun(BleSession& session, const char* request) {
  static char out[8192];
  const size_t n = session.handle(request, strlen(request), kNowMs, out, sizeof(out), nullptr);
  return std::string(out, n);
}

void bleFixture(const char* file, const char* name, const char* notes, const std::string& out) {
  TEST_ASSERT_TRUE_MESSAGE(!out.empty(), file);
  ManifestEntry e;
  e.file = file;
  e.kind = "ble";
  e.name = name;
  e.notes = notes;
  gManifest.push_back(e);
  checkFile(file, out);
}

}  // namespace

void test_ble_responses() {
  static ContractBleBackend backend;
  BleSession session(backend);
  bleFixture("ble_info.json", "op info",
             "Before auth. /api/info fields + transport, protocol, framing.",
             bleRun(session, "{\"v\":1,\"id\":1,\"op\":\"info\"}"));
  bleFixture("ble_error_not_authenticated.json", "op status (before auth)",
             "The BLE error envelope.", bleRun(session, "{\"v\":1,\"id\":2,\"op\":\"status\"}"));
  bleFixture("ble_auth.json", "op auth", "DEVICE_CONNECTED (ws_device_connected.json) follows.",
             bleRun(session, "{\"v\":1,\"id\":3,\"op\":\"auth\",\"token\":\"ABCDEFGHJKLMNPQRSTUVWXYZ\"}"));
  TEST_ASSERT_TRUE(session.authenticated());

  backend.reply.value0 = 41;
  backend.reply.value1 = 49876;
  strcpy(backend.reply.name, "IMG_000041.jpg");
  backend.reply.media = meta(true, 0xcbf43926u, 0, kCapturedAtMs + 5000);
  bleFixture("ble_capture.json", "op capture", "",
             bleRun(session, "{\"v\":1,\"id\":4,\"op\":\"capture\"}"));

  memset(&backend.reply, 0, sizeof(backend.reply));
  bleFixture("ble_photos_after.json", "op photos",
             "{\"after\":38,\"limit\":2}: IMG 39 and 40, oldest first, inside the BLE envelope.",
             bleRun(session, "{\"v\":1,\"id\":5,\"op\":\"photos\",\"after\":38,\"limit\":2}"));
  bleFixture("ble_error_before_and_after.json", "op photos", "before + after: 400.",
             bleRun(session, "{\"v\":1,\"id\":6,\"op\":\"photos\",\"before\":40,\"after\":10}"));

  backend.reply.value0 = 0;  // "Hello" fits one screen: not paged
  backend.reply.value1 = 0;
  bleFixture("ble_display.json", "op display", "Text that fits one screen: pages 0.",
             bleRun(session, "{\"v\":1,\"id\":7,\"op\":\"display\",\"text\":\"Hello\"}"));
  bleFixture("ble_status.json", "op status",
             "The GET /api/status document inside the BLE envelope (clients.bluetooth 1).",
             bleRun(session, "{\"v\":1,\"id\":8,\"op\":\"status\"}"));
}

// ============================== Companion -> device ===========================

void test_companion_display_requests() {
  const std::string path = projectRoot() + "test/contract/companion/display_requests.json";
  std::string file;
  TEST_ASSERT_TRUE_MESSAGE(readFile(path, file), path.c_str());
  const char* p = file.data();
  const char* end = p + file.size();
  p = skipSpace(p, end);
  TEST_ASSERT_TRUE_MESSAGE(p < end && *p == '[', "the fixture must be a JSON array");
  ++p;
  size_t cases = 0;
  while (true) {
    p = skipSpace(p, end);
    TEST_ASSERT_TRUE(p < end);
    if (*p == ']') break;
    const char* caseEnd = skipValue(p, end);
    TEST_ASSERT_NOT_NULL(caseEnd);

    const char* vs;
    const char* ve;
    TEST_ASSERT_TRUE(member(p, caseEnd, "name", vs, ve));
    const std::string name = decodeString(vs, ve);
    TEST_ASSERT_TRUE_MESSAGE(member(p, caseEnd, "body", vs, ve), name.c_str());
    const std::string body = compact(vs, ve);  // what JSON.stringify sends
    const char* es;
    const char* ee;
    TEST_ASSERT_TRUE_MESSAGE(member(p, caseEnd, "expect", es, ee), name.c_str());
    int64_t expectPages = 0;
    TEST_ASSERT_TRUE_MESSAGE(JsonReader::getInt(es, static_cast<size_t>(ee - es), "pages",
                                                expectPages),
                             name.c_str());
    TEST_ASSERT_TRUE_MESSAGE(member(es, ee, "lines", vs, ve), name.c_str());
    std::vector<std::string> expectLines;
    const char* q = skipSpace(vs + 1, ve);
    while (q < ve && *q != ']') {
      const char* qe = skipValue(q, ve);
      TEST_ASSERT_NOT_NULL(qe);
      expectLines.push_back(decodeString(q, qe));
      q = skipSpace(qe, ve);
      if (q < ve && *q == ',') q = skipSpace(q + 1, ve);
    }

    // The HTTP handler's limit and parser, then the controller's dispatch.
    TEST_ASSERT_TRUE_MESSAGE(body.size() < 1536, name.c_str());
    RecordingBackend backend;
    DisplayManager display(&backend);
    TEST_ASSERT_TRUE(display.begin() == DisplayError::None);
    ApiRequest request;
    memset(&request, 0, sizeof(request));
    ApiStatusError error;
    char message[640];
    const bool parsed = parseDisplayRequest(body.c_str(), body.size(), request, error);
    snprintf(message, sizeof(message), "%s: refused: %s %s", name.c_str(),
             parsed ? "" : error.httpStatus, parsed ? "" : error.message);
    TEST_ASSERT_TRUE_MESSAGE(parsed, message);
    TEST_ASSERT_TRUE_MESSAGE(request.type == ApiRequestType::ShowText, name.c_str());
    const DisplayOutcome outcome = applyDisplayRequest(display, request);
    snprintf(message, sizeof(message), "%s: display result %u", name.c_str(),
             static_cast<unsigned>(outcome.result));
    TEST_ASSERT_TRUE_MESSAGE(outcome.result == ViewResult::Accepted, message);
    TEST_ASSERT_FALSE_MESSAGE(outcome.truncated, name.c_str());

    // Render every OLED screen of the window, from its first page.
    uint32_t now = 1000;
    std::vector<std::string> shown;  // text lines, page by page
    size_t screens = 0;
    if (display.textPaged()) {
      screens = display.textPageCount();
      const TextPaging window = display.textWindow();
      // The page shown first is the body's "page" (clamped into the window).
      display.update(now);
      if (window.answerId != 0) {
        char indicator[24];
        snprintf(indicator, sizeof(indicator), "-- %u/%u",
                 static_cast<unsigned>(display.textWindowPage() + 1),
                 static_cast<unsigned>(window.totalPages));
        snprintf(message, sizeof(message), "%s: first screen indicator \"%s\", want \"%s\"",
                 name.c_str(), backend.last.lines[3], indicator);
        TEST_ASSERT_NOT_NULL_MESSAGE(strstr(backend.last.lines[3], indicator), message);
        TEST_ASSERT_EQUAL_UINT16_MESSAGE(request.paging.initialPage, display.textWindowPage(),
                                         name.c_str());
      }
      display.scrollText(-1000);  // back to the window's first page
      for (size_t page = 0; page < screens; ++page) {
        if (page != 0) {
          TEST_ASSERT_TRUE_MESSAGE(display.scrollText(1) == ScrollResult::Moved, name.c_str());
        }
        now += 10;
        display.update(now);
        for (size_t line = 0; line < DisplayManager::kTextPageLines; ++line) {
          shown.push_back(backend.last.lines[line]);
        }
        if (window.answerId != 0) {
          char indicator[24];
          snprintf(indicator, sizeof(indicator), "-- %u/%u",
                   static_cast<unsigned>(window.firstPage + page + 1),
                   static_cast<unsigned>(window.totalPages));
          snprintf(message, sizeof(message), "%s: page %u indicator \"%s\", want \"%s\"",
                   name.c_str(), static_cast<unsigned>(page), backend.last.lines[3], indicator);
          TEST_ASSERT_NOT_NULL_MESSAGE(strstr(backend.last.lines[3], indicator), message);
        }
      }
    } else {
      screens = 1;  // fits one screen: up to 4 lines, no page indicator
      display.update(now);
      for (size_t line = 0; line < kDisplayLineCount; ++line) {
        shown.push_back(backend.last.lines[line]);
      }
      TEST_ASSERT_EQUAL_UINT32_MESSAGE(0, outcome.pages, name.c_str());  // the reply's "pages"
    }

    snprintf(message, sizeof(message), "%s: %u OLED page(s), expected %u", name.c_str(),
             static_cast<unsigned>(screens), static_cast<unsigned>(expectPages));
    TEST_ASSERT_EQUAL_UINT32_MESSAGE(static_cast<uint32_t>(expectPages), screens, message);
    snprintf(message, sizeof(message), "%s: %u expected lines do not fit %u screen line(s)",
             name.c_str(), static_cast<unsigned>(expectLines.size()),
             static_cast<unsigned>(shown.size()));
    TEST_ASSERT_TRUE_MESSAGE(expectLines.size() <= shown.size(), message);
    for (size_t i = 0; i < shown.size(); ++i) {
      const std::string want = i < expectLines.size() ? expectLines[i] : std::string();
      snprintf(message, sizeof(message), "%s: line %u is \"%s\", expected \"%s\"", name.c_str(),
               static_cast<unsigned>(i), shown[i].c_str(), want.c_str());
      TEST_ASSERT_TRUE_MESSAGE(shown[i] == want, message);
    }
    ++cases;
    p = skipSpace(caseEnd, end);
    if (p < end && *p == ',') ++p;
  }
  char count[64];
  snprintf(count, sizeof(count), "%u Companion display cases checked", static_cast<unsigned>(cases));
  TEST_MESSAGE(count);
  TEST_ASSERT_TRUE(cases >= 1);
}

// The manifest last, from every fixture registered above.
void test_manifest() {
  std::string out = "[\n";
  for (size_t i = 0; i < gManifest.size(); ++i) {
    JsonWriter w(gBuf, sizeof(gBuf));
    w.beginObject();
    w.fieldString("file", gManifest[i].file.c_str());
    w.fieldString("kind", gManifest[i].kind.c_str());
    w.fieldString(gManifest[i].kind == "ws-event" ? "event" : "route", gManifest[i].name.c_str());
    w.fieldString("notes", gManifest[i].notes.c_str());
    w.endObject();
    TEST_ASSERT_TRUE(w.ok());
    out += "  ";
    out.append(w.c_str(), w.length());
    out += (i + 1 < gManifest.size()) ? ",\n" : "\n";
  }
  out += "]\n";
  checkFile("MANIFEST.json", out);
}

int main(int, char**) {
  UNITY_BEGIN();
  RUN_TEST(test_http_info_and_root);
  RUN_TEST(test_http_status);
  RUN_TEST(test_http_network);
  RUN_TEST(test_http_lists);
  RUN_TEST(test_http_commands);
  RUN_TEST(test_http_errors);
  RUN_TEST(test_ws_events);
  RUN_TEST(test_ble_responses);
  RUN_TEST(test_companion_display_requests);
  RUN_TEST(test_manifest);
  return UNITY_END();
}
