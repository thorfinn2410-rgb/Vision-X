// VisionXController host tests: the V1 physical input mapping (touch double
// tap = photo, 1 s touch hold = start / stop video, single and triple tap =
// no action; encoder long press = AI request, rotation = answer pages),
// storage failures, answer windows, millis() rollover and Fault recovery.
//
// The controller and the pure modules it drives are the real ones:
// VisionXController, StateMachine, DisplayManager, TouchManager (on a fake
// ITouchInput), TouchGesture, ErrorManager, PhoneLink, CommunicationManager,
// NetworkStore, DeviceAuth, ApiFormat. The ESP32-only managers compile to
// nothing on the host (their .cpp files are guarded by ARDUINO_ARCH_ESP32),
// so this file supplies their member functions as test doubles (a link
// seam): camera, card, encoder, OLED backend, network supervisor, HTTP
// server, API bridge and console. The encoder double debounces its button
// like EncoderManager (kButtonDebounceMs), so the controller's own
// click / long-press timing is what is tested. Nothing here runs on, or
// says anything about, the real hardware.
#include <stdarg.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <unity.h>

#include "VisionXController.h"

using namespace visionx;

void setUp() {}
void tearDown() {}

// ============================ Test doubles ==================================

namespace {

struct FakeCamera {
  bool initialized;
  int begins;
  int ends;
  int failBegins;  // the next n begin() calls fail with DriverInitFailed
  CameraResolution resolution;
  bool held;
  uint32_t captures;
  CameraError lastError;
};

struct FakeStorage {
  uint32_t nextSequence;
  uint32_t photos;
  bool recording;
  uint32_t frames;
  int videoBegins;
  int videoFinishes;
  int videoAborts;
  uint32_t lastVideoDurationMs;
  StorageResult saveResult;    // returned by saveJpeg() (Ok by default)
  StorageResult finishResult;  // returned by finishVideo() (Ok by default)
  uint64_t freeBytes;          // reported free space
  uint32_t bootId;             // setBootId()
  uint64_t photoCapturedAtMs;  // last saveJpeg() capturedAtMs
  uint64_t videoCapturedAtMs;  // last beginVideo() capturedAtMs
  int listBefore;              // listImagesBefore / listVideosBefore calls
  int listAfter;               // listImages / listVideosAfter calls
  uint32_t listArg;            // their sequence argument
};

// Wall clock: valid when ms != 0.
struct FakeClock : public IWallClock {
  uint64_t ms;
  int reads;
  bool epochMs(uint64_t& out) override {
    ++reads;
    out = ms;
    return ms != 0;
  }
};

struct FakeEncoder {
  bool started;
  bool level;  // physical button: true = pressed
  bool raw;
  bool stable;
  uint32_t rawChangeMs;
  int32_t detents;  // turned since the last update(); + = clockwise
  int32_t position;
  EncoderEvent queue[16];
  size_t head;
  size_t count;
};

struct FakeOled {
  int begins;
  bool panelOn;
  int panelCommands;
  uint32_t presents;
  DisplayFrame last;
};

struct FakeBridge {
  ApiRequest request;
  bool pending;
  ApiResponse response;
  bool completed;
  ApiEvent events[64];
  size_t eventCount;
  DeviceSnapshot snapshot;
  ApiClientActivity activity;
};

FakeCamera gCamera;
FakeStorage gStorage;
FakeEncoder gEncoder;
FakeOled gOled;
FakeBridge gBridge;
const char* gPairingCode = nullptr;  // HttpApi::pairingCode(): none until set
const uint8_t kJpeg[] = {0xFF, 0xD8, 0xFF, 0xD9};

void resetFakes() {
  memset(&gCamera, 0, sizeof(gCamera));
  memset(&gStorage, 0, sizeof(gStorage));
  gStorage.nextSequence = 1;
  gStorage.saveResult = StorageResult::Ok;
  gStorage.finishResult = StorageResult::Ok;
  gStorage.freeBytes = 1u << 30;
  memset(&gEncoder, 0, sizeof(gEncoder));
  memset(&gOled, 0, sizeof(gOled));
  memset(&gBridge, 0, sizeof(gBridge));
  gBridge.activity.webSocketClients = 1;  // a dashboard is connected
  gPairingCode = nullptr;
}

}  // namespace

namespace visionx {

// ---- CameraManager ----
CameraManager::CameraManager() {}
CameraManager::~CameraManager() {}
CameraError CameraManager::begin() {
  ++gCamera.begins;
  if (gCamera.failBegins > 0) {
    --gCamera.failBegins;
    gCamera.initialized = false;
    return gCamera.lastError = CameraError::DriverInitFailed;
  }
  gCamera.initialized = true;
  gCamera.resolution = CameraResolution::Vga;
  return gCamera.lastError = CameraError::None;
}
CameraError CameraManager::captureJpeg() {
  if (!gCamera.initialized) return CameraError::NotReady;
  if (gCamera.held) return CameraError::FrameHeld;
  gCamera.held = true;
  ++gCamera.captures;
  return CameraError::None;
}
CameraFrame CameraManager::frame() const {
  CameraFrame f = {nullptr, 0, 0, 0};
  if (gCamera.held) {
    const bool qvga = gCamera.resolution == CameraResolution::Qvga;
    f.data = kJpeg;
    f.length = sizeof(kJpeg);
    f.width = qvga ? 320 : 640;
    f.height = qvga ? 240 : 480;
  }
  return f;
}
CameraError CameraManager::releaseFrame() {
  if (!gCamera.held) return CameraError::NoFrame;
  gCamera.held = false;
  return CameraError::None;
}
CameraError CameraManager::end() {
  if (gCamera.held) return CameraError::FrameHeld;
  if (gCamera.initialized) ++gCamera.ends;
  gCamera.initialized = false;
  return CameraError::None;
}
CameraError CameraManager::setResolution(CameraResolution r) {
  if (!gCamera.initialized) return CameraError::NotReady;
  gCamera.resolution = r;
  return CameraError::None;
}
CameraStatus CameraManager::status() const {
  CameraStatus s;
  memset(&s, 0, sizeof(s));
  s.state = gCamera.initialized ? CameraState::Ready : CameraState::NotInitialized;
  s.lastError = gCamera.lastError;
  s.frameHeld = gCamera.held;
  return s;
}

// ---- StorageManager ----
StorageManager::StorageManager() {}
StorageManager::~StorageManager() {}
StorageResult StorageManager::begin() { return StorageResult::Ok; }
bool StorageManager::isReady() const { return true; }
void StorageManager::setBootId(uint32_t bootId) { gStorage.bootId = bootId; }
StorageResult StorageManager::saveJpeg(const uint8_t*, size_t length, StorageImageInfo* saved,
                                       uint64_t capturedAtMs) {
  gStorage.photoCapturedAtMs = capturedAtMs;
  if (gStorage.saveResult != StorageResult::Ok) return gStorage.saveResult;  // nothing written
  const uint32_t sequence = gStorage.nextSequence++;
  ++gStorage.photos;
  if (saved != nullptr) {
    memset(saved, 0, sizeof(*saved));
    snprintf(saved->name, sizeof(saved->name), "IMG_%06u.jpg", static_cast<unsigned>(sequence));
    saved->sequence = sequence;
    saved->sizeBytes = static_cast<uint32_t>(length);
    saved->meta.crcKnown = true;
    saved->meta.crc32 = 0x1234ABCDu;
    saved->meta.capturedAtMs = capturedAtMs;
  }
  return StorageResult::Ok;
}
StorageResult StorageManager::getImageInfo(const char*, StorageImageInfo&) {
  return gStorage.photos != 0 ? StorageResult::Ok : StorageResult::NotFound;
}
StorageResult StorageManager::listImagesBefore(uint32_t before, StorageImageInfo*, size_t,
                                               size_t& count, bool& more) {
  ++gStorage.listBefore;
  gStorage.listArg = before;
  count = 0;
  more = false;
  return StorageResult::Ok;
}
StorageResult StorageManager::listImages(uint32_t after, StorageImageInfo*, size_t, size_t& count,
                                         bool& more) {
  ++gStorage.listAfter;
  gStorage.listArg = after;
  count = 0;
  more = false;
  return StorageResult::Ok;
}
StorageResult StorageManager::listVideosBefore(uint32_t before, StorageVideoInfo*, size_t,
                                               size_t& count, bool& more) {
  ++gStorage.listBefore;
  gStorage.listArg = before;
  count = 0;
  more = false;
  return StorageResult::Ok;
}
StorageResult StorageManager::listVideosAfter(uint32_t after, StorageVideoInfo*, size_t,
                                              size_t& count, bool& more) {
  ++gStorage.listAfter;
  gStorage.listArg = after;
  count = 0;
  more = false;
  return StorageResult::Ok;
}
StorageResult StorageManager::readImageChunk(uint32_t, uint32_t, uint8_t*, size_t, size_t& n,
                                             uint32_t& size) {
  n = 0;
  size = 0;
  return StorageResult::NotFound;
}
StorageResult StorageManager::readVideoChunk(uint32_t, uint32_t, uint8_t*, size_t, size_t& n,
                                             uint32_t& size) {
  n = 0;
  size = 0;
  return StorageResult::NotFound;
}
StorageResult StorageManager::beginVideo(uint16_t, uint16_t, uint64_t capturedAtMs) {
  gStorage.videoCapturedAtMs = capturedAtMs;
  ++gStorage.videoBegins;
  gStorage.recording = true;
  gStorage.frames = 0;
  return StorageResult::Ok;
}
StorageResult StorageManager::appendVideoFrame(const uint8_t*, size_t) {
  ++gStorage.frames;
  return StorageResult::Ok;
}
StorageResult StorageManager::finishVideo(uint32_t durationMs, StorageVideoInfo* saved) {
  if (!gStorage.recording) return StorageResult::NotReady;
  gStorage.recording = false;
  if (gStorage.frames == 0) return StorageResult::InvalidArgument;
  if (gStorage.finishResult != StorageResult::Ok) return gStorage.finishResult;  // file removed
  ++gStorage.videoFinishes;
  gStorage.lastVideoDurationMs = durationMs;
  if (saved != nullptr) {
    memset(saved, 0, sizeof(*saved));
    snprintf(saved->name, sizeof(saved->name), "VID_%06d.avi", gStorage.videoFinishes);
    saved->sequence = static_cast<uint32_t>(gStorage.videoFinishes);
    saved->frames = gStorage.frames;
    saved->durationMs = durationMs;
    saved->meta.crcKnown = true;
    saved->meta.crc32 = 0xCAFEF00Du;
    saved->meta.crcOffset = StorageManager::kVideoCrcOffset;
    saved->meta.capturedAtMs = gStorage.videoCapturedAtMs;
  }
  return StorageResult::Ok;
}
void StorageManager::abortVideo() {
  if (gStorage.recording) ++gStorage.videoAborts;
  gStorage.recording = false;
}
StorageStatus StorageManager::status() const {
  StorageStatus s;
  memset(&s, 0, sizeof(s));
  s.state = StorageState::Ready;
  s.capacityKnown = true;
  s.freeBytes = gStorage.freeBytes;
  s.totalBytes = 1u << 30;
  s.imageCountKnown = true;
  s.imageCount = gStorage.photos;
  s.nextSequence = gStorage.nextSequence;
  s.recording = gStorage.recording;
  s.recordingFrames = gStorage.frames;
  return s;
}

// ---- EncoderManager (debounce as in EncoderManager.cpp) ----
EncoderManager::EncoderManager() {}
EncoderManager::~EncoderManager() {}
void EncoderManager::begin() {
  gEncoder.started = true;
  gEncoder.raw = gEncoder.stable = gEncoder.level;
  gEncoder.head = gEncoder.count = 0;
  gEncoder.position = 0;
}
void EncoderManager::update(uint32_t nowMs) {
  if (!gEncoder.started) return;
  auto push = [&](EncoderEventType type, int32_t delta) {
    if (gEncoder.count == 16) return;
    EncoderEvent& e = gEncoder.queue[(gEncoder.head + gEncoder.count) % 16];
    e.type = type;
    e.delta = delta;
    e.timestampMs = nowMs;
    ++gEncoder.count;
  };
  if (gEncoder.detents != 0) {
    gEncoder.position += gEncoder.detents;
    push(EncoderEventType::Rotation, gEncoder.detents);
    gEncoder.detents = 0;
  }
  if (gEncoder.level != gEncoder.raw) {
    gEncoder.raw = gEncoder.level;
    gEncoder.rawChangeMs = nowMs;
  } else if (gEncoder.raw != gEncoder.stable &&
             nowMs - gEncoder.rawChangeMs >= EncoderManager::kButtonDebounceMs) {
    gEncoder.stable = gEncoder.raw;
    push(gEncoder.stable ? EncoderEventType::ButtonPressed : EncoderEventType::ButtonReleased, 0);
  }
}
bool EncoderManager::popEvent(EncoderEvent& event) {
  if (gEncoder.count == 0) return false;
  event = gEncoder.queue[gEncoder.head];
  gEncoder.head = (gEncoder.head + 1) % 16;
  --gEncoder.count;
  return true;
}
bool EncoderManager::buttonPressed() const { return gEncoder.stable; }
bool EncoderManager::buttonRawPressed() const { return gEncoder.raw; }
int32_t EncoderManager::position() const { return gEncoder.position; }

// ---- OledBackend ----
OledBackend::OledBackend() : wireStarted_(false), address_(0) {}
DisplayBackendResult OledBackend::begin() {
  ++gOled.begins;
  address_ = 0x3C;
  gOled.panelOn = true;
  return DisplayBackendResult::Ok;
}
DisplayBackendResult OledBackend::present(const DisplayFrame& frame) {
  gOled.last = frame;
  ++gOled.presents;
  return DisplayBackendResult::Ok;
}
DisplayBackendResult OledBackend::presentBitmap(const uint8_t*, size_t) {
  ++gOled.presents;
  return DisplayBackendResult::Ok;
}
uint8_t OledBackend::address() const { return address_; }
DisplayBackendResult OledBackend::setPanelOn(bool on) {
  if (address_ == 0) return DisplayBackendResult::Failed;
  gOled.panelOn = on;
  ++gOled.panelCommands;
  return DisplayBackendResult::Ok;
}

// ---- Wi-Fi side: nothing connects in these tests ----
WiFiManager::WiFiManager() {}
WiFiManager::~WiFiManager() {}
LinkProbe::LinkProbe() {}
LinkProbe::~LinkProbe() {}
NetworkSupervisor::NetworkSupervisor(WiFiManager& wifi, NetworkStore& store, LinkProbe& probe)
    : wifi_(wifi), store_(store), probe_(probe) {}
NetworkStoreResult NetworkSupervisor::begin() { return store_.begin(); }
NetworkEvent NetworkSupervisor::update(uint32_t) {
  NetworkEvent e;
  memset(&e, 0, sizeof(e));
  e.type = NetworkEventType::None;
  return e;
}
NetworkStatus NetworkSupervisor::status(uint32_t) const {
  NetworkStatus s;
  memset(&s, 0, sizeof(s));
  s.storeLoaded = true;
  s.manualSlot = -1;
  s.currentSlot = -1;
  return s;
}
bool NetworkSupervisor::setMode(NetworkMode, int) { return true; }
void NetworkSupervisor::requestScan() {}
bool NetworkSupervisor::requestInternetCheck() { return false; }
size_t NetworkSupervisor::lastScan(NetworkScanEntry*, size_t) const { return 0; }
uint32_t NetworkSupervisor::lastScanId() const { return 0; }
NetworkQuality NetworkSupervisor::quality(uint8_t) const {
  NetworkQuality q = {false, 0, 0};
  return q;
}
bool NetworkSupervisor::lastScore(uint8_t, int16_t&) const { return false; }
NetworkStore& NetworkSupervisor::store() { return store_; }
const NetworkStore& NetworkSupervisor::store() const { return store_; }
bool NetworkSupervisor::startSetup(bool, uint32_t) { return false; }
void NetworkSupervisor::stopSetup(uint32_t) {}
void NetworkSupervisor::requestSetupRescan() {}
void NetworkSupervisor::noteSetupActivity(uint32_t) {}
SetupInfo NetworkSupervisor::setupInfo(uint32_t) const {
  SetupInfo i;
  memset(&i, 0, sizeof(i));
  return i;
}

// ---- HTTP side ----
HttpApi::HttpApi(ApiBridge& bridge, DeviceAuth& auth)
    : bridge_(bridge), auth_(auth), server_(nullptr), workQueued_(false), closeAllPending_(false) {}
HttpApi::~HttpApi() {}
void HttpApi::prepare() {}
bool HttpApi::begin(uint16_t) { return true; }
bool HttpApi::running() const { return false; }
bool HttpApi::pairingCode(char (&out)[DeviceAuth::kFormattedLength + 1]) {
  if (gPairingCode == nullptr) return false;
  strncpy(out, gPairingCode, sizeof(out) - 1);
  out[sizeof(out) - 1] = '\0';
  return true;
}

ApiBridge::ApiBridge() {}
ApiBridge::~ApiBridge() {}
bool ApiBridge::begin() { return true; }
ApiRequest* ApiBridge::takeRequest(bool allowCapture) {
  if (!gBridge.pending || (!allowCapture && gBridge.request.type == ApiRequestType::Capture)) {
    return nullptr;
  }
  gBridge.pending = false;
  return &gBridge.request;
}
void ApiBridge::complete(const ApiResponse& response) {
  gBridge.response = response;
  gBridge.completed = true;
}
void ApiBridge::publishSnapshot(const DeviceSnapshot& snapshot) { gBridge.snapshot = snapshot; }
void ApiBridge::postEvent(const ApiEvent& event) {
  if (gBridge.eventCount < 64) gBridge.events[gBridge.eventCount++] = event;
}
ApiClientActivity ApiBridge::clientActivity() const { return gBridge.activity; }

DeviceConsole::DeviceConsole(NetworkSupervisor& network, ApiBridge& api, HttpApi& http)
    : network_(network), api_(api), http_(http) {}
void DeviceConsole::begin() {}
void DeviceConsole::update(uint32_t) {}
void DeviceConsole::log(const char* format, ...) {
  if (getenv("VX_TEST_LOG") == nullptr) return;
  va_list args;
  va_start(args, format);
  vprintf(format, args);
  va_end(args);
  printf("\n");
}

}  // namespace visionx

// ============================ Rig ===========================================

namespace {

class FakeTouchInput : public ITouchInput {
 public:
  FakeTouchInput() : high(false) {}
  bool configure() override { return true; }
  bool readLevelHigh() override { return high; }  // provisional active-high polarity
  bool high;
};

// main.cpp's composition, with the touch input faked.
struct Rig {
  FakeTouchInput touchInput;
  OledBackend oled;
  DisplayManager display;
  EncoderManager encoder;
  TouchManager touch;
  TouchGesture gestures;
  CameraManager camera;
  StorageManager storage;
  CommunicationManager comm;
  StateMachine states;
  PhoneLink phone;
  ErrorManager errors;
  WiFiManager wifi;
  NetworkStore networkStore;
  LinkProbe probe;
  NetworkSupervisor network;
  ApiBridge api;
  DeviceAuth auth;
  HttpApi http;
  DeviceConsole console;
  ControllerModules modules;
  VisionXController controller;
  uint32_t now;

  explicit Rig(uint32_t start)
      : display(&oled),
        touch(&touchInput),
        gestures(&touch),
        networkStore(nullptr),
        network(wifi, networkStore, probe),
        auth(nullptr, nullptr),
        http(api, auth),
        console(network, api, http),
        modules{display, encoder, touch,  gestures, camera,  storage, comm, states,
                phone,   errors,  oled,   network,  api,     http,    console},
        controller(modules),
        now(start) {}

  OperatingState state() const { return states.state(); }
  void begin() { controller.begin(now); }
  // One controller.update() per millisecond.
  void step(uint32_t ms) {
    for (uint32_t i = 0; i < ms; ++i, ++now) controller.update(now);
  }
  void touchFor(bool level, uint32_t ms) {
    touchInput.high = level;
    step(ms);
  }
  // One short tap (100 ms), then the pad stays released for `after` ms. With
  // the default the tap sequence is decided (300 ms gap + 20 ms settle).
  void tap(uint32_t after = 500) {
    touchFor(true, 100);
    touchFor(false, after);
  }
  // Two 100 ms taps 150 ms apart, then released for `after` ms (by default
  // long enough for the double tap to be decided and handled).
  void doubleTap(uint32_t after = 500) {
    tap(150);
    tap(after);
  }
  // A press held `holdMs` (default: past the 1 s threshold), then released.
  void hold(uint32_t holdMs = 1200, uint32_t after = 300) {
    touchFor(true, holdMs);
    touchFor(false, after);
  }
  void encoderPress(uint32_t holdMs, uint32_t after = 300) {
    gEncoder.level = true;
    step(holdMs);
    gEncoder.level = false;
    step(after);
  }
  void rotate(int32_t detents) {
    gEncoder.detents = detents;
    step(50);
  }
};

Rig* makeRig(uint32_t start = 1000) {
  resetFakes();
  Rig* r = new Rig(start);
  r->begin();
  r->step(50);
  TEST_ASSERT_EQUAL(OperatingState::Idle, r->state());
  return r;
}

size_t countEvents(ApiEventType type) {
  size_t n = 0;
  for (size_t i = 0; i < gBridge.eventCount; ++i) n += gBridge.events[i].type == type ? 1 : 0;
  return n;
}

const ApiEvent* lastEvent(ApiEventType type) {
  for (size_t i = gBridge.eventCount; i > 0; --i) {
    if (gBridge.events[i - 1].type == type) return &gBridge.events[i - 1];
  }
  return nullptr;
}

// "Nothing happened": no photo, no video, still Idle.
void assertNoCommand(Rig& r, uint32_t photosBefore) {
  TEST_ASSERT_EQUAL_UINT32(photosBefore, gStorage.photos);
  TEST_ASSERT_EQUAL_INT(0, gStorage.videoBegins);
  TEST_ASSERT_EQUAL(OperatingState::Idle, r.state());
}


// Sends a dashboard ShowText request (an answer window when answerId != 0).
// `requestId` != 0: the reply to that ANALYZE_MEDIA request.
void sendText(Rig& r, const char* text, uint32_t answerId, uint16_t firstPage, uint16_t totalPages,
              uint16_t page, uint32_t requestId = 0) {
  memset(&gBridge.request, 0, sizeof(gBridge.request));
  gBridge.request.type = ApiRequestType::ShowText;
  gBridge.request.requestId = requestId;
  strncpy(gBridge.request.text, text, sizeof(gBridge.request.text) - 1);
  gBridge.request.paging.answerId = answerId;
  gBridge.request.paging.firstPage = firstPage;
  gBridge.request.paging.totalPages = totalPages;
  gBridge.request.paging.initialPage = page;
  gBridge.request.paging.manual = true;
  gBridge.completed = false;
  gBridge.pending = true;
  r.step(5);
  TEST_ASSERT_TRUE(gBridge.completed);
}

// A request without arguments (ClearText, ShowPairingCode, ...); returns the reply.
ApiResponse sendRequest(Rig& r, ApiRequestType type, uint32_t requestId = 0) {
  memset(&gBridge.request, 0, sizeof(gBridge.request));
  gBridge.request.type = type;
  gBridge.request.requestId = requestId;
  gBridge.completed = false;
  gBridge.pending = true;
  r.step(5);
  TEST_ASSERT_TRUE(gBridge.completed);
  return gBridge.response;
}

// `lines` pre-wrapped lines "line N" joined with '\n' (no trailing '\n').
void numberedLines(char* out, size_t capacity, int first, int lines) {
  out[0] = '\0';
  for (int i = 0; i < lines; ++i) {
    char line[24];
    snprintf(line, sizeof(line), "%sline %d", i == 0 ? "" : "\n", first + i);
    strncat(out, line, capacity - strlen(out) - 1);
  }
}

}  // namespace

// ============================ Touch: photo ==================================

static void test_double_tap_takes_exactly_one_photo() {
  Rig* r = makeRig();
  r->doubleTap();
  TEST_ASSERT_EQUAL_UINT32(1, gStorage.photos);
  TEST_ASSERT_EQUAL_size_t(1, countEvents(ApiEventType::CaptureComplete));
  TEST_ASSERT_EQUAL(ApiEventSource::Touch, lastEvent(ApiEventType::CaptureComplete)->source);
  TEST_ASSERT_EQUAL_STRING("IMG_000001.jpg", lastEvent(ApiEventType::CaptureComplete)->text);
  TEST_ASSERT_EQUAL_STRING("Photo saved", gOled.last.lines[0]);
  TEST_ASSERT_EQUAL_STRING("IMG_000001.jpg", gOled.last.lines[1]);
  TEST_ASSERT_EQUAL(OperatingState::Idle, r->state());
  TEST_ASSERT_EQUAL_INT(0, gStorage.videoBegins);
  r->step(5000);
  TEST_ASSERT_EQUAL_UINT32(1, gStorage.photos);  // never repeated
  delete r;
}

static void test_photo_waits_for_the_tap_gap() {
  // The photo is taken only once the 300 ms gap (+ 20 ms settle) after the
  // second release has passed with no third press: a triple tap never photographs.
  Rig* r = makeRig();
  r->tap(150);
  r->touchFor(true, 100);
  r->touchFor(false, 320);  // released 320 ms: a third tap could still follow
  TEST_ASSERT_EQUAL_UINT32(0, gStorage.photos);
  r->step(20);
  TEST_ASSERT_EQUAL_UINT32(1, gStorage.photos);
  delete r;
}

static void test_each_double_tap_is_one_photo() {
  Rig* r = makeRig();
  r->doubleTap();
  r->doubleTap();
  r->doubleTap();
  TEST_ASSERT_EQUAL_UINT32(3, gStorage.photos);
  TEST_ASSERT_EQUAL_size_t(3, countEvents(ApiEventType::CaptureComplete));
  TEST_ASSERT_EQUAL_INT(0, gStorage.videoBegins);
  delete r;
}

static void test_single_tap_does_nothing() {
  // Reserved for a future wake-up: no photo, no video, and not a refusal.
  Rig* r = makeRig();
  r->tap(1000);
  r->tap(1000);  // two single taps more than the gap apart: still nothing
  assertNoCommand(*r, 0);
  TEST_ASSERT_EQUAL_size_t(0, countEvents(ApiEventType::CaptureComplete));
  TEST_ASSERT_EQUAL_UINT32(0, r->controller.status().requestsRejected);
  delete r;
}

static void test_triple_and_longer_tap_sequences_do_nothing() {
  // Triple tap is reserved for a future sleep; four or more taps are
  // discarded. Neither takes a photo, switches the panel or stops the camera.
  Rig* r = makeRig();
  const int panelCommands = gOled.panelCommands;
  r->tap(150);
  r->tap(150);
  r->tap(1000);
  assertNoCommand(*r, 0);
  r->tap(150);
  r->tap(150);
  r->tap(150);
  r->tap(1000);
  assertNoCommand(*r, 0);
  TEST_ASSERT_EQUAL_size_t(0, countEvents(ApiEventType::CaptureComplete));
  TEST_ASSERT_EQUAL_UINT32(0, r->controller.status().requestsRejected);
  TEST_ASSERT_TRUE(gOled.panelOn);
  TEST_ASSERT_EQUAL_INT(panelCommands, gOled.panelCommands);
  TEST_ASSERT_TRUE(gCamera.initialized);
  TEST_ASSERT_EQUAL_INT(0, gCamera.ends);
  delete r;
}

static void test_photo_save_failure_is_reported_not_saved() {
  Rig* r = makeRig();
  gStorage.saveResult = StorageResult::VerifyFailed;
  r->doubleTap();
  TEST_ASSERT_EQUAL_UINT32(0, gStorage.photos);
  TEST_ASSERT_EQUAL_size_t(0, countEvents(ApiEventType::CaptureComplete));
  TEST_ASSERT_EQUAL_size_t(1, countEvents(ApiEventType::CaptureFailed));
  TEST_ASSERT_EQUAL_STRING("Save failed", gOled.last.lines[0]);
  TEST_ASSERT_EQUAL(OperatingState::Idle, r->state());
  TEST_ASSERT_EQUAL_UINT32(1, r->controller.status().saveFailures);
  gStorage.saveResult = StorageResult::Ok;  // the next double tap works again
  r->doubleTap();
  TEST_ASSERT_EQUAL_UINT32(1, gStorage.photos);
  delete r;
}

// ============================ Touch: video ==================================

static void test_press_of_999_ms_starts_no_recording() {
  Rig* r = makeRig();
  r->hold(999);
  assertNoCommand(*r, 0);
  TEST_ASSERT_EQUAL_STRING("Double tap: photo", gOled.last.lines[0]);  // a hint only
  TEST_ASSERT_EQUAL_STRING("Hold 1 s: video", gOled.last.lines[1]);
  delete r;
}

static void test_hold_of_1_s_starts_recording_once_while_held() {
  Rig* r = makeRig();
  r->touchFor(true, 1010);
  TEST_ASSERT_EQUAL(OperatingState::Idle, r->state());
  r->touchFor(true, 30);  // past 1000 ms + settle, still held
  TEST_ASSERT_EQUAL(OperatingState::Recording, r->state());
  TEST_ASSERT_EQUAL_INT(1, gStorage.videoBegins);
  TEST_ASSERT_EQUAL(ApiEventSource::Touch, lastEvent(ApiEventType::VideoStarted)->source);
  TEST_ASSERT_EQUAL_INT32(VisionXController::kTouchRecordingMaxMs,
                          lastEvent(ApiEventType::VideoStarted)->value0);
  TEST_ASSERT_EQUAL_STRING("Recording video", gOled.last.lines[1]);
  TEST_ASSERT_EQUAL_STRING("Hold 1 s to stop", gOled.last.lines[2]);
  r->touchFor(true, 6000);  // keeps holding: neither restarted nor stopped
  TEST_ASSERT_EQUAL_INT(1, gStorage.videoBegins);
  TEST_ASSERT_EQUAL_INT(0, gStorage.videoFinishes);
  r->touchFor(false, 300);
  TEST_ASSERT_EQUAL(OperatingState::Recording, r->state());
  TEST_ASSERT_EQUAL_UINT32(0, gStorage.photos);
  delete r;
}

static void test_taps_then_hold_record_without_a_photo() {
  // A long press cancels the taps still waiting for their gap: tap, tap,
  // hold starts a video and takes no photo.
  Rig* r = makeRig();
  r->tap(150);
  r->tap(150);
  r->hold();
  TEST_ASSERT_EQUAL(OperatingState::Recording, r->state());
  TEST_ASSERT_EQUAL_INT(1, gStorage.videoBegins);
  r->step(2000);
  TEST_ASSERT_EQUAL_UINT32(0, gStorage.photos);
  TEST_ASSERT_EQUAL_size_t(0, countEvents(ApiEventType::CaptureComplete));
  delete r;
}

static void test_second_hold_stops_and_finalizes_the_video() {
  Rig* r = makeRig();
  r->hold();
  TEST_ASSERT_EQUAL(OperatingState::Recording, r->state());
  r->step(2000);  // frames are written at 8 fps
  TEST_ASSERT_TRUE(gStorage.frames > 10);
  TEST_ASSERT_EQUAL_INT(0, gStorage.videoFinishes);

  r->hold();  // release + a second, separate 1 s hold
  TEST_ASSERT_EQUAL(OperatingState::Idle, r->state());
  TEST_ASSERT_EQUAL_size_t(1, countEvents(ApiEventType::VideoStopping));
  TEST_ASSERT_EQUAL_INT(1, gStorage.videoFinishes);
  TEST_ASSERT_EQUAL_INT(0, gStorage.videoAborts);
  TEST_ASSERT_EQUAL_size_t(1, countEvents(ApiEventType::VideoComplete));
  TEST_ASSERT_EQUAL_STRING("VID_000001.avi", lastEvent(ApiEventType::VideoComplete)->text);
  TEST_ASSERT_EQUAL_STRING("Video saved", gOled.last.lines[0]);
  TEST_ASSERT_EQUAL_STRING("VID_000001.avi", gOled.last.lines[1]);
  TEST_ASSERT_EQUAL(CameraResolution::Vga, gCamera.resolution);  // back to photo mode
  TEST_ASSERT_EQUAL_UINT32(1, gBridge.snapshot.lastVideoSequence);
  TEST_ASSERT_FALSE(gBridge.snapshot.recordingStopping);
  TEST_ASSERT_EQUAL_UINT32(0, gStorage.photos);

  r->hold();  // a third hold is a new recording
  TEST_ASSERT_EQUAL(OperatingState::Recording, r->state());
  TEST_ASSERT_EQUAL_INT(2, gStorage.videoBegins);
  r->hold();
  TEST_ASSERT_EQUAL_INT(2, gStorage.videoFinishes);
  delete r;
}

static void test_short_presses_while_recording_do_not_stop_it() {
  Rig* r = makeRig();
  r->hold();
  r->doubleTap();  // refused: no photo during a video, and not queued for later
  r->tap();        // single tap: nothing
  r->tap(150);
  r->tap(150);
  r->tap();        // triple tap: nothing
  r->hold(999);    // not long enough to stop
  r->encoderPress(100);  // an encoder click does not stop it either
  TEST_ASSERT_EQUAL(OperatingState::Recording, r->state());
  TEST_ASSERT_EQUAL_INT(0, gStorage.videoFinishes);
  TEST_ASSERT_EQUAL_UINT32(1, r->controller.status().requestsRejected);  // the double tap only
  r->hold();
  TEST_ASSERT_EQUAL(OperatingState::Idle, r->state());
  r->step(2000);
  TEST_ASSERT_EQUAL_UINT32(0, gStorage.photos);  // the refused double tap never became a photo
  delete r;
}

static void test_recording_stops_at_its_bound_without_a_second_hold() {
  Rig* r = makeRig();
  r->hold();
  r->step(VisionXController::kTouchRecordingMaxMs + 200);
  TEST_ASSERT_EQUAL(OperatingState::Idle, r->state());
  TEST_ASSERT_EQUAL_INT(1, gStorage.videoFinishes);
  TEST_ASSERT_TRUE(gStorage.lastVideoDurationMs >= VisionXController::kTouchRecordingMaxMs);
  delete r;
}

static void test_no_recording_when_the_card_is_nearly_full() {
  Rig* r = makeRig();
  gStorage.freeBytes = StorageManager::kMinFreeForVideo - 1;
  r->hold();
  TEST_ASSERT_EQUAL(OperatingState::Idle, r->state());
  TEST_ASSERT_EQUAL_INT(0, gStorage.videoBegins);
  TEST_ASSERT_EQUAL(CameraResolution::Vga, gCamera.resolution);  // never switched
  TEST_ASSERT_EQUAL_STRING("No video:", gOled.last.lines[0]);
  TEST_ASSERT_EQUAL_STRING("SD card full", gOled.last.lines[1]);
  delete r;
}

static void test_failed_finalize_reports_no_video() {
  Rig* r = makeRig();
  r->hold();
  r->step(1000);
  gStorage.finishResult = StorageResult::VerifyFailed;
  r->hold();
  TEST_ASSERT_EQUAL(OperatingState::Idle, r->state());
  TEST_ASSERT_EQUAL_size_t(0, countEvents(ApiEventType::VideoComplete));
  TEST_ASSERT_EQUAL_size_t(1, countEvents(ApiEventType::VideoFailed));
  TEST_ASSERT_EQUAL_STRING("Recording failed", gOled.last.lines[0]);
  TEST_ASSERT_EQUAL(CameraResolution::Vga, gCamera.resolution);
  TEST_ASSERT_EQUAL_UINT32(0, gBridge.snapshot.lastVideoSequence);
  delete r;
}

static void test_controls_across_millis_rollover() {
  // TouchGesture's own tests cover each gesture across the wrap; here the
  // whole controller runs across it.
  Rig* r = makeRig(0xFFFFFE00u);  // about 0.5 s before millis() wraps
  r->doubleTap();  // the second release is before the wrap, the decision after it
  TEST_ASSERT_TRUE(r->now < 0x1000u);
  TEST_ASSERT_EQUAL_UINT32(1, gStorage.photos);
  delete r;

  r = makeRig(0xFFFFF800u);  // about 2 s before the wrap
  r->hold(2200);  // recording starts before the wrap; the press is released after it
  TEST_ASSERT_TRUE(r->now < 0x1000u);
  TEST_ASSERT_EQUAL(OperatingState::Recording, r->state());
  r->step(1500);
  r->hold(999);  // still too short after the wrap
  TEST_ASSERT_EQUAL(OperatingState::Recording, r->state());
  r->hold();
  TEST_ASSERT_EQUAL(OperatingState::Idle, r->state());
  TEST_ASSERT_EQUAL_INT(1, gStorage.videoFinishes);
  TEST_ASSERT_TRUE(gStorage.lastVideoDurationMs < 20000);  // not a wrapped huge value
  TEST_ASSERT_EQUAL_UINT32(0, gStorage.photos);
  delete r;
}

// ============================ Encoder =======================================

static void test_encoder_short_press_does_nothing() {
  Rig* r = makeRig();
  r->encoderPress(150);
  assertNoCommand(*r, 0);
  TEST_ASSERT_EQUAL_size_t(0, countEvents(ApiEventType::AnalyzeMedia));
  TEST_ASSERT_EQUAL_size_t(1, countEvents(ApiEventType::EncoderClick));  // informational only
  delete r;
}

static void test_encoder_double_press_does_nothing() {
  Rig* r = makeRig();
  r->encoderPress(100, 120);
  r->encoderPress(100);
  assertNoCommand(*r, 0);
  TEST_ASSERT_EQUAL_size_t(0, countEvents(ApiEventType::AnalyzeMedia));
  delete r;
}

static void test_encoder_long_press_sends_one_analyze_request() {
  Rig* r = makeRig();
  r->doubleTap();
  r->doubleTap();  // photos 1 and 2
  r->hold();
  r->step(1000);
  r->hold();  // video 1
  r->encoderPress(3000);  // held well past the threshold: still one request
  TEST_ASSERT_EQUAL_size_t(1, countEvents(ApiEventType::AnalyzeMedia));
  const ApiEvent* e = lastEvent(ApiEventType::AnalyzeMedia);
  TEST_ASSERT_EQUAL_INT32(2, e->value0);  // newest photo
  TEST_ASSERT_EQUAL_INT32(1, e->value1);  // newest video
  TEST_ASSERT_EQUAL_INT32(1, e->value2);  // request number
  TEST_ASSERT_EQUAL(ApiEventSource::Encoder, e->source);
  TEST_ASSERT_EQUAL_STRING("AI request sent", gOled.last.lines[0]);
  TEST_ASSERT_EQUAL_UINT32(2, gStorage.photos);  // no capture
  TEST_ASSERT_EQUAL_INT(1, gStorage.videoBegins);  // no recording
  TEST_ASSERT_EQUAL(OperatingState::Idle, r->state());
  sendText(*r, "Two photos of a desk", 0, 0, 0, 0, 1);  // the companion's answer
  r->encoderPress(1000);  // a new press is a new request with a new number
  TEST_ASSERT_EQUAL_size_t(2, countEvents(ApiEventType::AnalyzeMedia));
  TEST_ASSERT_EQUAL_INT32(2, lastEvent(ApiEventType::AnalyzeMedia)->value2);
  TEST_ASSERT_EQUAL_UINT32(2, r->controller.status().analyzeRequests);
  delete r;
}

// ---- In-flight guard: one analysis at a time ----

// ============================ Protocol v2 ===================================

static void test_capture_time_and_media_metadata_reach_events_and_responses() {
  Rig* r = makeRig();
  FakeClock clock;
  clock.ms = 0;  // not synchronised yet
  clock.reads = 0;
  r->controller.setWallClock(&clock);
  r->doubleTap();
  TEST_ASSERT_EQUAL_UINT64(0, gStorage.photoCapturedAtMs);  // never invented
  const ApiEvent* e = lastEvent(ApiEventType::CaptureComplete);
  TEST_ASSERT_NOT_NULL(e);
  TEST_ASSERT_TRUE(e->media.crcKnown);
  TEST_ASSERT_EQUAL_HEX32(0x1234ABCDu, e->media.crc32);
  TEST_ASSERT_EQUAL_UINT64(0, e->media.capturedAtMs);

  clock.ms = 1767225600123ull;  // 2026-01-01T00:00:00.123Z
  ApiResponse capture = sendRequest(*r, ApiRequestType::Capture);
  TEST_ASSERT_EQUAL(ApiStatus::Ok, capture.status);
  TEST_ASSERT_EQUAL_UINT64(1767225600123ull, gStorage.photoCapturedAtMs);
  TEST_ASSERT_EQUAL_UINT64(1767225600123ull, capture.media.capturedAtMs);
  TEST_ASSERT_EQUAL_HEX32(0x1234ABCDu, capture.media.crc32);
  TEST_ASSERT_EQUAL_UINT64(1767225600123ull,
                           lastEvent(ApiEventType::CaptureComplete)->media.capturedAtMs);

  r->hold();  // video
  TEST_ASSERT_EQUAL(OperatingState::Recording, r->state());
  TEST_ASSERT_EQUAL_UINT64(1767225600123ull, gStorage.videoCapturedAtMs);
  r->step(1000);
  r->hold();
  e = lastEvent(ApiEventType::VideoComplete);
  TEST_ASSERT_NOT_NULL(e);
  TEST_ASSERT_EQUAL_HEX32(0xCAFEF00Du, e->media.crc32);
  TEST_ASSERT_EQUAL_UINT32(224, e->media.crcOffset);
  TEST_ASSERT_EQUAL_UINT64(1767225600123ull, e->media.capturedAtMs);
  r->controller.setWallClock(nullptr);
  delete r;
}

static void test_snapshot_carries_device_id_boot_id_and_time() {
  Rig* r = makeRig();
  r->controller.setBootId(0x0BADF00Du);
  r->controller.setDeviceId("vx-0123456789ab");
  FakeClock clock;
  clock.ms = 0;
  clock.reads = 0;
  r->controller.setWallClock(&clock);
  r->step(1100);  // next snapshot
  TEST_ASSERT_EQUAL_STRING("vx-0123456789ab", gBridge.snapshot.deviceId);
  TEST_ASSERT_EQUAL_HEX32(0x0BADF00Du, gBridge.snapshot.bootId);
  TEST_ASSERT_EQUAL_HEX32(0x0BADF00Du, gStorage.bootId);  // MEDIA.IDX lines carry it
  TEST_ASSERT_FALSE(gBridge.snapshot.timeValid);
  TEST_ASSERT_EQUAL_UINT64(0, gBridge.snapshot.epochMs);
  clock.ms = 1767225600000ull;
  r->step(1100);
  TEST_ASSERT_TRUE(gBridge.snapshot.timeValid);
  TEST_ASSERT_EQUAL_UINT64(1767225600000ull, gBridge.snapshot.epochMs);
  r->controller.setWallClock(nullptr);
  delete r;
}

static void test_list_requests_choose_before_or_after_paging() {
  Rig* r = makeRig();
  const ApiRequestType types[2] = {ApiRequestType::ListPhotos, ApiRequestType::ListVideos};
  for (int i = 0; i < 2; ++i) {
    gStorage.listBefore = 0;
    gStorage.listAfter = 0;
    memset(&gBridge.request, 0, sizeof(gBridge.request));
    gBridge.request.type = types[i];
    gBridge.request.arg0 = 40;  // before
    gBridge.request.arg1 = 10;  // limit
    gBridge.completed = false;
    gBridge.pending = true;
    r->step(5);
    TEST_ASSERT_TRUE(gBridge.completed);
    TEST_ASSERT_EQUAL_INT(1, gStorage.listBefore);
    TEST_ASSERT_EQUAL_INT(0, gStorage.listAfter);
    TEST_ASSERT_EQUAL_UINT32(40, gStorage.listArg);

    memset(&gBridge.request, 0, sizeof(gBridge.request));
    gBridge.request.type = types[i];
    gBridge.request.arg1 = 10;
    gBridge.request.arg2 = 7;  // after
    gBridge.request.option = true;
    gBridge.completed = false;
    gBridge.pending = true;
    r->step(5);
    TEST_ASSERT_TRUE(gBridge.completed);
    TEST_ASSERT_EQUAL(ApiStatus::Ok, gBridge.response.status);
    TEST_ASSERT_EQUAL_INT(1, gStorage.listBefore);
    TEST_ASSERT_EQUAL_INT(1, gStorage.listAfter);
    TEST_ASSERT_EQUAL_UINT32(7, gStorage.listArg);
  }
  delete r;
}

static void test_analyze_request_carries_the_boot_id() {
  Rig* r = makeRig();
  r->controller.setBootId(0xDEADBEEFu);
  r->encoderPress(1000);
  TEST_ASSERT_EQUAL_size_t(1, countEvents(ApiEventType::AnalyzeMedia));
  TEST_ASSERT_EQUAL_UINT32(0xDEADBEEFu,
                           static_cast<uint32_t>(lastEvent(ApiEventType::AnalyzeMedia)->value3));
  TEST_ASSERT_EQUAL_UINT32(0xDEADBEEFu, r->controller.status().bootId);
  delete r;
}

static void test_long_press_is_ignored_while_analysis_is_in_flight() {
  Rig* r = makeRig();
  r->encoderPress(1000);
  TEST_ASSERT_TRUE(r->controller.status().analyzeInFlight);
  TEST_ASSERT_EQUAL_UINT32(1, r->controller.status().analyzeInFlightId);
  r->encoderPress(1000);
  r->encoderPress(2500);
  TEST_ASSERT_EQUAL_size_t(1, countEvents(ApiEventType::AnalyzeMedia));
  TEST_ASSERT_EQUAL_STRING("Already analysing", gOled.last.lines[0]);
  TEST_ASSERT_EQUAL_UINT32(2, r->controller.status().analyzeIgnored);
  TEST_ASSERT_EQUAL_UINT32(1, r->controller.status().analyzeRequests);
  r->rotate(2);  // rotation never asks for an analysis
  r->rotate(-1);
  TEST_ASSERT_EQUAL_size_t(1, countEvents(ApiEventType::AnalyzeMedia));
  r->step(300);  // snapshot refresh
  TEST_ASSERT_TRUE(gBridge.snapshot.analyzeInFlight);
  TEST_ASSERT_EQUAL_UINT32(2, gBridge.snapshot.analyzeIgnored);
  assertNoCommand(*r, 0);
  delete r;
}

static void test_guard_clears_on_the_matching_request_id_only() {
  Rig* r = makeRig();
  r->encoderPress(1000);  // request 1
  sendText(*r, "Old answer", 0, 0, 0, 0, 7);  // another request's reply
  TEST_ASSERT_TRUE(r->controller.status().analyzeInFlight);
  sendText(*r, "Plain note", 0, 0, 0, 0);  // no requestId: not a reply
  TEST_ASSERT_TRUE(r->controller.status().analyzeInFlight);
  sendText(*r, "A red bicycle", 0, 0, 0, 0, 1);
  TEST_ASSERT_FALSE(r->controller.status().analyzeInFlight);
  r->encoderPress(1000);  // request 2
  TEST_ASSERT_EQUAL_size_t(2, countEvents(ApiEventType::AnalyzeMedia));
  TEST_ASSERT_EQUAL(ApiStatus::Ok, sendRequest(*r, ApiRequestType::ClearText, 2).status);
  TEST_ASSERT_FALSE(r->controller.status().analyzeInFlight);  // a clear with the id ends it too
  TEST_ASSERT_EQUAL_UINT32(0, r->controller.status().analyzeIgnored);
  delete r;
}

static void test_guard_clears_on_any_answer_window() {
  Rig* r = makeRig();
  r->encoderPress(1000);
  char text[480];
  numberedLines(text, sizeof(text), 1, 6);
  sendText(*r, text, 9, 0, 2, 0);  // answer window, no requestId
  TEST_ASSERT_FALSE(r->controller.status().analyzeInFlight);
  r->encoderPress(1000);
  TEST_ASSERT_EQUAL_size_t(2, countEvents(ApiEventType::AnalyzeMedia));
  delete r;
}

static void test_guard_clears_when_the_companion_disconnects() {
  Rig* r = makeRig();
  r->encoderPress(1000);
  gBridge.activity.webSocketClients = 0;
  gBridge.activity.bleClients = 1;  // still reachable over Bluetooth: keep waiting
  r->step(50);
  TEST_ASSERT_TRUE(r->controller.status().analyzeInFlight);
  gBridge.activity.bleClients = 0;
  r->step(50);
  TEST_ASSERT_FALSE(r->controller.status().analyzeInFlight);
  TEST_ASSERT_EQUAL_STRING("AI: companion", gOled.last.lines[0]);
  TEST_ASSERT_EQUAL_STRING("disconnected", gOled.last.lines[1]);
  gBridge.activity.webSocketClients = 1;  // reconnected
  r->encoderPress(1000);
  TEST_ASSERT_EQUAL_size_t(2, countEvents(ApiEventType::AnalyzeMedia));
  delete r;
}

static void test_guard_expires_after_120_s() {
  Rig* r = makeRig();
  r->encoderPress(1000);  // sent 800 ms into the press; 500 ms of it remain
  r->step(config::kAnalyzeTimeoutMs - 3000);
  TEST_ASSERT_TRUE(r->controller.status().analyzeInFlight);
  r->encoderPress(1000);  // decided before the limit: ignored
  TEST_ASSERT_EQUAL_UINT32(1, r->controller.status().analyzeIgnored);
  r->step(3000);
  TEST_ASSERT_FALSE(r->controller.status().analyzeInFlight);
  r->encoderPress(1000);
  TEST_ASSERT_EQUAL_size_t(2, countEvents(ApiEventType::AnalyzeMedia));
  TEST_ASSERT_EQUAL_INT32(2, lastEvent(ApiEventType::AnalyzeMedia)->value2);
  delete r;
}

// ============================ Pairing code on the display ===================

const char kCode[] = "ABCD-EFGH-JKLM-NPQR-STUV-WXYZ";

// No event or reply field may carry the code (it is shown on the OLED only).
void assertCodeNotSent() {
  for (size_t i = 0; i < gBridge.eventCount; ++i) {
    TEST_ASSERT_NULL(strstr(gBridge.events[i].text, "ABCD"));
  }
  TEST_ASSERT_NULL(strstr(gBridge.response.name, "ABCD"));
}

static void test_pair_show_puts_the_code_on_the_display_only() {
  Rig* r = makeRig();
  gPairingCode = kCode;
  const ApiResponse a = sendRequest(*r, ApiRequestType::ShowPairingCode);
  TEST_ASSERT_EQUAL(ApiStatus::Ok, a.status);
  TEST_ASSERT_EQUAL_UINT32(VisionXController::kPairingCodeMs, a.value0);
  TEST_ASSERT_EQUAL_UINT32(60000, a.value0);
  TEST_ASSERT_EQUAL_STRING("Pairing code", gOled.last.lines[0]);
  TEST_ASSERT_EQUAL_STRING("ABCD-EFGH-JKLM", gOled.last.lines[1]);
  TEST_ASSERT_EQUAL_STRING("NPQR-STUV-WXYZ", gOled.last.lines[2]);
  assertCodeNotSent();
  r->step(VisionXController::kPairingCodeMs - 1000);
  TEST_ASSERT_EQUAL_STRING("Pairing code", gOled.last.lines[0]);  // still up
  r->step(2000);
  TEST_ASSERT_NOT_EQUAL(0, strcmp("Pairing code", gOled.last.lines[0]));
  delete r;
}

static void test_pair_show_is_rate_limited_to_once_per_15_s() {
  Rig* r = makeRig();
  gPairingCode = kCode;
  TEST_ASSERT_EQUAL(ApiStatus::Ok, sendRequest(*r, ApiRequestType::ShowPairingCode).status);
  r->step(4000);
  const ApiResponse again = sendRequest(*r, ApiRequestType::ShowPairingCode);
  TEST_ASSERT_EQUAL(ApiStatus::RateLimited, again.status);
  TEST_ASSERT_TRUE(again.value0 > 10000 && again.value0 <= 11000);  // ms until allowed
  r->step(again.value0);
  TEST_ASSERT_EQUAL(ApiStatus::Ok, sendRequest(*r, ApiRequestType::ShowPairingCode).status);
  assertCodeNotSent();
  delete r;
}

static void test_pair_show_without_a_code_is_unavailable() {
  Rig* r = makeRig();
  TEST_ASSERT_EQUAL(ApiStatus::Unavailable,
                    sendRequest(*r, ApiRequestType::ShowPairingCode).status);
  gPairingCode = kCode;  // a failed call does not start the 15 s limit
  TEST_ASSERT_EQUAL(ApiStatus::Ok, sendRequest(*r, ApiRequestType::ShowPairingCode).status);
  delete r;
}

static void test_pair_show_is_busy_while_recording() {
  Rig* r = makeRig();
  gPairingCode = kCode;
  r->touchFor(true, 1200);  // recording starts at 1 s while held
  r->touchFor(false, 300);
  TEST_ASSERT_EQUAL(OperatingState::Recording, r->state());
  TEST_ASSERT_EQUAL(ApiStatus::Busy, sendRequest(*r, ApiRequestType::ShowPairingCode).status);
  TEST_ASSERT_NOT_EQUAL(0, strcmp("Pairing code", gOled.last.lines[0]));
  delete r;
}

// ============================ Loop diagnostics ==============================

class FakeDiagnostics : public IDiagnosticsSource {
 public:
  FakeDiagnostics() : reads(0) {}
  void read(SystemDiagnostics& d) override {
    ++reads;
    d.memoryValid = true;
    d.internalHeapFreeBytes = 200000;
    d.psramFreeBytes = 7000000;
    d.loopStackFreeBytes = 3000;
    // http and ble left unknown (-1)
  }
  int reads;
};

static void test_loop_stalls_and_diagnostics_reach_the_snapshot() {
  Rig* r = makeRig();
  r->step(300);
  TEST_ASSERT_FALSE(gBridge.snapshot.diagnostics.memoryValid);  // no source: unknown
  TEST_ASSERT_EQUAL_INT32(-1, gBridge.snapshot.diagnostics.loopStackFreeBytes);
  TEST_ASSERT_EQUAL_UINT32(0, r->controller.status().loopStalls);
  TEST_ASSERT_EQUAL_UINT32(1, r->controller.status().loopMaxMs);  // one update per ms

  FakeDiagnostics diag;
  r->controller.setDiagnosticsSource(&diag);
  r->now += 450;  // one 451 ms iteration (blocking work elsewhere in loop())
  r->step(3000);
  TEST_ASSERT_EQUAL_UINT32(1, r->controller.status().loopStalls);
  TEST_ASSERT_EQUAL_UINT32(451, r->controller.status().loopMaxMs);
  TEST_ASSERT_TRUE(diag.reads >= 3 && diag.reads <= 4);  // at most once a second
  const SystemDiagnostics& d = gBridge.snapshot.diagnostics;
  TEST_ASSERT_TRUE(d.memoryValid);
  TEST_ASSERT_EQUAL_UINT32(200000, d.internalHeapFreeBytes);
  TEST_ASSERT_EQUAL_INT32(3000, d.loopStackFreeBytes);
  TEST_ASSERT_EQUAL_INT32(-1, d.httpStackFreeBytes);
  TEST_ASSERT_EQUAL_INT32(-1, d.bleStackFreeBytes);
  TEST_ASSERT_EQUAL_UINT32(451, d.loopMaxMs);
  TEST_ASSERT_EQUAL_UINT32(1, d.loopStalls);
  TEST_ASSERT_EQUAL_UINT32(VisionXController::kLoopStallMs, d.loopStallThresholdMs);
  r->controller.setDiagnosticsSource(nullptr);
  delete r;
}

static void test_encoder_long_press_without_media_names_none() {
  Rig* r = makeRig();
  r->encoderPress(1000);
  TEST_ASSERT_EQUAL_size_t(1, countEvents(ApiEventType::AnalyzeMedia));
  TEST_ASSERT_EQUAL_INT32(0, lastEvent(ApiEventType::AnalyzeMedia)->value0);
  TEST_ASSERT_EQUAL_INT32(0, lastEvent(ApiEventType::AnalyzeMedia)->value1);
  delete r;
}

static void test_encoder_long_press_without_companion_says_so() {
  Rig* r = makeRig();
  gBridge.activity.webSocketClients = 0;
  r->encoderPress(1000);
  TEST_ASSERT_EQUAL_size_t(0, countEvents(ApiEventType::AnalyzeMedia));
  TEST_ASSERT_EQUAL_STRING("AI: companion", gOled.last.lines[0]);
  TEST_ASSERT_EQUAL_STRING("not connected", gOled.last.lines[1]);
  TEST_ASSERT_EQUAL_UINT32(0, r->controller.status().analyzeRequests);
  delete r;
}

static void test_analyze_note_clears_if_no_answer_comes() {
  Rig* r = makeRig();
  r->encoderPress(1000);
  TEST_ASSERT_EQUAL_STRING("AI request sent", gOled.last.lines[0]);
  r->step(VisionXController::kAnalyzeNoteMs + 100);
  TEST_ASSERT_NOT_EQUAL(0, strcmp("AI request sent", gOled.last.lines[0]));
  delete r;
}

static void test_dashboard_answer_is_shown_on_the_oled() {
  Rig* r = makeRig();
  sendText(*r, "A red bicycle", 0, 0, 0, 0);
  TEST_ASSERT_EQUAL(ApiStatus::Ok, gBridge.response.status);
  TEST_ASSERT_EQUAL_STRING("A red bicycle", gOled.last.lines[0]);
  delete r;
}

static void test_rotation_scrolls_clockwise_down_anticlockwise_up() {
  Rig* r = makeRig();
  r->display.showText(
      "one two three four five six seven eight nine ten eleven twelve thirteen fourteen "
      "fifteen sixteen seventeen eighteen nineteen twenty",
      0);
  r->step(5);
  TEST_ASSERT_TRUE(r->display.textPageCount() > 2);
  TEST_ASSERT_NOT_NULL(strstr(gOled.last.lines[3], "-- 1/"));
  r->rotate(1);  // clockwise: + delta
  TEST_ASSERT_NOT_NULL(strstr(gOled.last.lines[3], "-- 2/"));
  r->rotate(1);
  TEST_ASSERT_NOT_NULL(strstr(gOled.last.lines[3], "-- 3/"));
  r->rotate(-1);  // anticlockwise
  TEST_ASSERT_NOT_NULL(strstr(gOled.last.lines[3], "-- 2/"));
  r->rotate(-5);  // clamped at the first page
  TEST_ASSERT_NOT_NULL(strstr(gOled.last.lines[3], "-- 1/"));
  assertNoCommand(*r, 0);
  delete r;
}

static void test_answer_window_pages_and_requests_the_next_window() {
  Rig* r = makeRig();
  char text[480];
  numberedLines(text, sizeof(text), 1, 18);  // whole-answer pages 1..6 of 10
  sendText(*r, text, 7, 0, 10, 0);
  TEST_ASSERT_EQUAL(ApiStatus::Ok, gBridge.response.status);
  TEST_ASSERT_EQUAL_STRING("line 1", gOled.last.lines[0]);
  TEST_ASSERT_NOT_NULL(strstr(gOled.last.lines[3], "1/10"));
  r->rotate(-1);  // the first page of the whole answer: nothing to ask for
  TEST_ASSERT_EQUAL_size_t(0, countEvents(ApiEventType::DisplayPageRequest));
  r->rotate(5);
  TEST_ASSERT_EQUAL_STRING("line 16", gOled.last.lines[0]);
  TEST_ASSERT_NOT_NULL(strstr(gOled.last.lines[3], "6/10"));
  TEST_ASSERT_EQUAL_size_t(0, countEvents(ApiEventType::DisplayPageRequest));

  r->rotate(1);  // past the window: ask the companion for page 7 (index 6)
  TEST_ASSERT_EQUAL_size_t(1, countEvents(ApiEventType::DisplayPageRequest));
  const ApiEvent* e = lastEvent(ApiEventType::DisplayPageRequest);
  TEST_ASSERT_EQUAL_INT32(7, e->value0);
  TEST_ASSERT_EQUAL_INT32(6, e->value1);
  TEST_ASSERT_EQUAL_INT32(1, e->value2);
  r->rotate(1);  // asked moments ago: no request storm
  TEST_ASSERT_EQUAL_size_t(1, countEvents(ApiEventType::DisplayPageRequest));
  r->step(VisionXController::kPageRequestRetryMs);
  r->rotate(1);  // no answer yet: asked again
  TEST_ASSERT_EQUAL_size_t(2, countEvents(ApiEventType::DisplayPageRequest));

  numberedLines(text, sizeof(text), 19, 12);  // the next window: pages 7..10
  sendText(*r, text, 7, 6, 10, 6);
  TEST_ASSERT_EQUAL_STRING("line 19", gOled.last.lines[0]);
  TEST_ASSERT_NOT_NULL(strstr(gOled.last.lines[3], "7/10"));
  r->rotate(10);
  TEST_ASSERT_NOT_NULL(strstr(gOled.last.lines[3], "10/10"));
  r->rotate(1);  // the last page of the whole answer: nothing more
  TEST_ASSERT_EQUAL_size_t(2, countEvents(ApiEventType::DisplayPageRequest));
  r->rotate(-3);  // back to the window's first page (7/10): no request yet
  TEST_ASSERT_NOT_NULL(strstr(gOled.last.lines[3], "7/10"));
  TEST_ASSERT_EQUAL_size_t(2, countEvents(ApiEventType::DisplayPageRequest));
  r->rotate(-1);  // past it: ask for page 6 (index 5)
  TEST_ASSERT_EQUAL_size_t(3, countEvents(ApiEventType::DisplayPageRequest));
  TEST_ASSERT_EQUAL_INT32(5, lastEvent(ApiEventType::DisplayPageRequest)->value1);
  TEST_ASSERT_EQUAL_INT32(-1, lastEvent(ApiEventType::DisplayPageRequest)->value2);
  TEST_ASSERT_EQUAL_UINT32(3, r->controller.status().answerPageRequests);
  assertNoCommand(*r, 0);
  delete r;
}

static void test_manual_answer_window_does_not_auto_cycle() {
  Rig* r = makeRig();
  char text[480];
  numberedLines(text, sizeof(text), 1, 9);
  sendText(*r, text, 3, 0, 3, 0);
  r->step(10000);  // the automatic page cycle would have moved by now
  TEST_ASSERT_EQUAL_STRING("line 1", gOled.last.lines[0]);
  delete r;
}

// ============================ Fault recovery ================================

static Rig* makeFaultedRig() {
  resetFakes();
  gCamera.failBegins = 1;
  Rig* r = new Rig(1000);
  r->begin();
  r->step(50);
  TEST_ASSERT_EQUAL(OperatingState::Fault, r->state());
  return r;
}

static void test_fault_touch_hold_recovers() {
  Rig* r = makeFaultedRig();
  r->doubleTap();  // no photo in Fault
  r->tap();        // single tap: nothing
  TEST_ASSERT_EQUAL(OperatingState::Fault, r->state());
  r->hold();
  TEST_ASSERT_EQUAL(OperatingState::Idle, r->state());
  TEST_ASSERT_EQUAL_UINT32(0, gStorage.photos);
  TEST_ASSERT_EQUAL_INT(0, gStorage.videoBegins);  // the recovering hold is not a video
  delete r;
}

static void test_fault_encoder_short_press_does_nothing() {
  Rig* r = makeFaultedRig();
  const int beginsBefore = gCamera.begins;
  r->encoderPress(150);
  r->encoderPress(100, 120);
  r->encoderPress(100);
  TEST_ASSERT_EQUAL(OperatingState::Fault, r->state());
  TEST_ASSERT_EQUAL_INT(beginsBefore, gCamera.begins);  // no recovery attempt
  TEST_ASSERT_EQUAL_size_t(3, countEvents(ApiEventType::EncoderClick));  // informational only
  TEST_ASSERT_EQUAL_size_t(0, countEvents(ApiEventType::AnalyzeMedia));
  r->encoderPress(1000);  // the long press is the encoder's recovery control
  TEST_ASSERT_EQUAL(OperatingState::Idle, r->state());
  delete r;
}

static void test_pair_show_is_refused_on_the_error_screen() {
  Rig* r = makeFaultedRig();
  gPairingCode = kCode;
  TEST_ASSERT_EQUAL(ApiStatus::NotAllowed,
                    sendRequest(*r, ApiRequestType::ShowPairingCode).status);
  TEST_ASSERT_EQUAL(OperatingState::Fault, r->state());
  assertCodeNotSent();
  delete r;
}

static void test_fault_encoder_long_press_recovers_without_analysis() {
  Rig* r = makeFaultedRig();
  r->encoderPress(1500);
  TEST_ASSERT_EQUAL(OperatingState::Idle, r->state());
  TEST_ASSERT_EQUAL_size_t(0, countEvents(ApiEventType::AnalyzeMedia));
  delete r;
}

int main(int, char**) {
  UNITY_BEGIN();
  RUN_TEST(test_double_tap_takes_exactly_one_photo);
  RUN_TEST(test_photo_waits_for_the_tap_gap);
  RUN_TEST(test_each_double_tap_is_one_photo);
  RUN_TEST(test_single_tap_does_nothing);
  RUN_TEST(test_triple_and_longer_tap_sequences_do_nothing);
  RUN_TEST(test_photo_save_failure_is_reported_not_saved);
  RUN_TEST(test_press_of_999_ms_starts_no_recording);
  RUN_TEST(test_hold_of_1_s_starts_recording_once_while_held);
  RUN_TEST(test_taps_then_hold_record_without_a_photo);
  RUN_TEST(test_second_hold_stops_and_finalizes_the_video);
  RUN_TEST(test_short_presses_while_recording_do_not_stop_it);
  RUN_TEST(test_recording_stops_at_its_bound_without_a_second_hold);
  RUN_TEST(test_no_recording_when_the_card_is_nearly_full);
  RUN_TEST(test_failed_finalize_reports_no_video);
  RUN_TEST(test_controls_across_millis_rollover);
  RUN_TEST(test_encoder_short_press_does_nothing);
  RUN_TEST(test_encoder_double_press_does_nothing);
  RUN_TEST(test_encoder_long_press_sends_one_analyze_request);
  RUN_TEST(test_analyze_request_carries_the_boot_id);
  RUN_TEST(test_long_press_is_ignored_while_analysis_is_in_flight);
  RUN_TEST(test_guard_clears_on_the_matching_request_id_only);
  RUN_TEST(test_guard_clears_on_any_answer_window);
  RUN_TEST(test_guard_clears_when_the_companion_disconnects);
  RUN_TEST(test_guard_expires_after_120_s);
  RUN_TEST(test_encoder_long_press_without_media_names_none);
  RUN_TEST(test_encoder_long_press_without_companion_says_so);
  RUN_TEST(test_analyze_note_clears_if_no_answer_comes);
  RUN_TEST(test_dashboard_answer_is_shown_on_the_oled);
  RUN_TEST(test_rotation_scrolls_clockwise_down_anticlockwise_up);
  RUN_TEST(test_answer_window_pages_and_requests_the_next_window);
  RUN_TEST(test_manual_answer_window_does_not_auto_cycle);
  RUN_TEST(test_fault_touch_hold_recovers);
  RUN_TEST(test_fault_encoder_short_press_does_nothing);
  RUN_TEST(test_fault_encoder_long_press_recovers_without_analysis);
  RUN_TEST(test_pair_show_puts_the_code_on_the_display_only);
  RUN_TEST(test_pair_show_is_rate_limited_to_once_per_15_s);
  RUN_TEST(test_pair_show_without_a_code_is_unavailable);
  RUN_TEST(test_pair_show_is_busy_while_recording);
  RUN_TEST(test_pair_show_is_refused_on_the_error_screen);
  RUN_TEST(test_loop_stalls_and_diagnostics_reach_the_snapshot);
  RUN_TEST(test_capture_time_and_media_metadata_reach_events_and_responses);
  RUN_TEST(test_snapshot_carries_device_id_boot_id_and_time);
  RUN_TEST(test_list_requests_choose_before_or_after_paging);
  return UNITY_END();
}
