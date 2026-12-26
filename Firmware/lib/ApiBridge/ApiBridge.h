#pragma once
// VisionX V1 - Module 19: ApiBridge.
//
// The only meeting point between the HTTP server task (HttpApi) and the main
// loop (VisionXController). Every manager stays single-task:
//
//   HTTP task                         main loop
//   readSnapshot()    <-- copy --     publishSnapshot() (every 250 ms)
//   call(request) --> one slot -->    takeRequest() ... complete(response)
//   takeEvent()       <-- ring --     postEvent() (WebSocket events)
//
// call() blocks the HTTP task (never the main loop) until the controller has
// served the request or the timeout passes. A request's `buffer` belongs to
// the HTTP task and is lent to the main loop only while the request is held;
// after a timeout the slot is not reused until the main loop has finished
// with it, so a late completion can never write into a buffer that is in use
// again.
//
// The header is pure C++11 (no FreeRTOS types); the implementation
// (ApiBridge.cpp, FreeRTOS spinlock and semaphore) is built for the ESP32
// target only. One ApiBridge exists (main.cpp).

#include <stddef.h>
#include <stdint.h>

#include "CameraManager.h"
#include "DisplayManager.h"
#include "ErrorManager.h"
#include "NetworkPolicy.h"
#include "NetworkStore.h"
#include "NetworkSupervisor.h"
#include "StateMachine.h"
#include "StorageManager.h"
#include "TouchGesture.h"
#include "TouchManager.h"
#include "WiFiManager.h"

namespace visionx {

constexpr size_t kApiMaxTextLength = 480;  // POST /api/display text, bytes after JSON decoding
constexpr int64_t kApiMaxAnswerPages = 2000;  // POST /api/display totalPages
constexpr uint32_t kApiMaxDisplayDurationMs = 600000;  // POST /api/display durationMs
constexpr size_t kApiRecentErrors = 8;
constexpr size_t kApiEventTextLength = 47;
constexpr size_t kApiEventQueueCapacity = 16;
constexpr size_t kApiBleEventQueueCapacity = 8;  // BleLink's own queue
constexpr size_t kApiSetupPassOffset = 64;  // SetupAdd: passphrase position in ApiRequest::text

// GET /api/info "displayWindowPages" (protocol v2): the most answer-window
// pages one POST /api/display may carry. A page is kTextPageLines (3) lines
// of kDisplayLineLength (21) characters, each line ended by '\n' except the
// very last one, so P pages need P * 3 * 22 - 1 bytes of text. Limited by
// the request's text buffer (kApiMaxTextLength bytes after JSON decoding)
// and by the pages DisplayManager keeps (kMaxTextPages). Counted in
// single-byte characters: UTF-8 text with multi-byte characters needs more
// bytes per line, and kApiMaxTextLength still applies to it.
constexpr size_t kApiDisplayPageBytes = DisplayManager::kTextPageLines * (kDisplayLineLength + 1);
constexpr size_t kApiDisplayWindowPagesByText = (kApiMaxTextLength + 1) / kApiDisplayPageBytes;
constexpr size_t kApiDisplayWindowPages =
    (kApiDisplayWindowPagesByText < DisplayManager::kMaxTextPages) ? kApiDisplayWindowPagesByText
                                                                   : DisplayManager::kMaxTextPages;
static_assert(kApiDisplayWindowPages >= 1, "one answer page must fit the display text buffer");

// Runtime health for GET /api/status ("diagnostics"). The memory and stack
// values are read on the ESP32 (main.cpp's diagnostics source, at most once
// a second); the loop values are the controller's own measurements.
struct SystemDiagnostics {
  bool memoryValid;                        // the memory / stack values were read
  uint32_t internalHeapFreeBytes;          // internal RAM free now
  uint32_t internalHeapMinFreeBytes;       // lowest internal free RAM since boot
  uint32_t internalLargestFreeBlockBytes;  // largest internal block (fragmentation)
  uint32_t psramFreeBytes;                 // external PSRAM free now
  int32_t loopStackFreeBytes;              // stack high-water marks: never-used
  int32_t httpStackFreeBytes;              // bytes of each task's stack, -1 when
  int32_t bleStackFreeBytes;               // unknown (task not running)
  uint32_t loopMaxMs;                      // longest main-loop iteration since boot
  uint32_t loopStalls;                     // iterations longer than loopStallThresholdMs
  uint32_t loopStallThresholdMs;
};

// Everything GET /api/status (and the serial console) reports, copied
// whole. Values only; no pointers except static strings.
struct DeviceSnapshot {
  bool valid;
  uint32_t uptimeMs;
  OperatingState state;
  const char* faultText;  // static string; "" when not in Fault
  CameraStatus camera;
  StorageStatus storage;
  DisplayStatus display;
  // Protocol v2 identity and time. deviceId "" = unknown; the time is the
  // wall clock at uptimeMs (epochMs 0 / timeValid false: not set by SNTP yet).
  char deviceId[16];
  uint32_t bootId;
  bool timeValid;
  uint64_t epochMs;
  bool displayPanelFound;
  uint8_t displayAddress;  // I2C address of the panel; 0 = none
  bool displayTextPaged;
  bool displayBitmapShown;
  TouchStatus touch;
  GestureState gestureState;
  int32_t encoderPosition;
  bool encoderPressed;
  ErrorStats errorStats;
  uint8_t recentErrorCount;
  ErrorRecord recentErrors[kApiRecentErrors];  // newest first
  NetworkStatus network;
  uint32_t photosSaved;
  uint32_t captureFailures;
  uint32_t saveFailures;
  uint32_t requestsRejected;
  uint32_t lastPhotoSequence;  // last photo saved in this boot; 0 = none
  uint32_t lastVideoSequence;  // last video saved in this boot; 0 = none
  uint32_t recordingElapsedMs;   // while state == Recording
  uint32_t recordingDurationMs;  // longest length of that recording
  bool recordingStopping;        // Recording, stop requested: the file is being finalized
  TextPaging displayWindow;      // the AI answer window on the OLED (answerId 0 = none)
  uint16_t displayWindowPage;    // its visible page (whole-answer index)
  SystemDiagnostics diagnostics;
  bool analyzeInFlight;          // an ANALYZE_MEDIA request awaits its answer
  uint32_t analyzeRequests;      // requests sent this boot
  uint32_t analyzeIgnored;       // long presses ignored while one was in flight
};

// GET /api/network. Never contains a passphrase.
struct NetworkInfo {
  NetworkMode mode;
  int8_t manualSlot;
  uint8_t savedCount;
  SavedNetwork saved[NetworkStore::kMaxNetworks];
  NetworkQuality savedQuality[NetworkStore::kMaxNetworks];  // smoothed gateway probes
  bool savedScored[NetworkStore::kMaxNetworks];             // ranked in the last scan
  int16_t savedScore[NetworkStore::kMaxNetworks];
  uint8_t scanCount;
  NetworkScanEntry scan[NetworkSupervisor::kMaxScanEntries];
  uint32_t scanId;
};

enum class ApiRequestType : uint8_t {
  None,
  // arg0: before sequence (0 = newest), arg1: limit; buffer: StorageImageInfo[].
  // option = true (protocol v2 "after"): arg2 = after sequence, oldest first.
  ListPhotos,
  ReadPhotoChunk,  // arg0: sequence, arg1: offset; buffer: bytes
  Capture,
  ShowText,        // text; arg0: duration ms (0 = until replaced or cleared); paging
  ClearText,
  ShowBitmap,      // buffer: arg1 pages x kDisplayBitmapBytes; arg0: duration ms
  SetNetworkMode,  // arg0: NetworkMode, arg1: slot (Manual)
  StartScan,
  InternetCheck,
  GetNetwork,      // buffer: NetworkInfo
  StartVideo,      // arg0: duration ms
  StopVideo,
  ListVideos,      // as ListPhotos; buffer: StorageVideoInfo[]
  ReadVideoChunk,  // arg0: sequence, arg1: offset; buffer: bytes
  StartSetup,      // open the setup access point (dashboard request)
  SetupState,      // buffer: NetworkInfo (setup page; no passphrases)
  SetupAdd,        // text: SSID at [0], passphrase at [kApiSetupPassOffset]; arg0: phone hotspot
  SetupDelete,     // arg0: slot
  SetupRescan,
  SetupFinish,
  ShowPairingCode,  // POST /api/pair/show: the pairing code on the OLED (never in the reply)
};

struct ApiRequest {
  ApiRequestType type;
  uint32_t arg0;
  uint32_t arg1;
  uint32_t arg2;
  bool option;      // per type (ListPhotos / ListVideos: "after" paging)
  void* buffer;     // owned by the HTTP task; lent while the request is held
  size_t capacity;  // bytes at buffer
  TextPaging paging;  // ShowText: answer window (answerId 0 = ordinary text)
  // ShowText / ClearText: the ANALYZE_MEDIA requestId this text answers
  // (0 = none); a match ends that request's in-flight guard.
  uint32_t requestId;
  char text[kApiMaxTextLength + 1];
};

enum class ApiStatus : uint8_t {
  Ok,
  Busy,             // another operation is running
  Fault,            // the device is in Fault
  NotReady,         // storage (or camera) not ready
  NotFound,
  InvalidArgument,
  CaptureFailed,
  SaveFailed,
  StorageFull,
  MediaError,
  NotAllowed,       // e.g. text refused while the error screen is shown
  Timeout,          // the main loop did not serve the request in time
  Unavailable,      // ApiBridge not started, or the feature is not available
  RateLimited,      // asked again too soon (value0: ms until allowed)
};

struct ApiResponse {
  ApiStatus status;
  // ListPhotos: count, total (images on the card), more (0/1)
  // ReadPhotoChunk: bytes read, file size
  // Capture: sequence, size in bytes
  // ShowText: pages (0 = not paged)
  uint32_t value0;
  uint32_t value1;
  uint32_t value2;
  uint8_t code;   // the module's own result value (CameraError / StorageResult / ...)
  char name[16];  // Capture: "IMG_nnnnnn.jpg"
  StorageMediaMeta media;  // Capture: CRC-32 and capture time of the saved photo
};

enum class ApiEventType : uint8_t {
  WifiConnected,     // text: SSID
  WifiDisconnected,  // text: SSID
  CaptureComplete,   // value0: sequence, value1: size, text: name, media, source
  CaptureFailed,     // code: CameraError or StorageResult (value0: 0 camera, 1 save), source
  // value0: newest photo (0 = none), value1: newest video of this boot (0 =
  // none), value2: request number (1, 2, ... per boot), value3: bootId (bit
  // pattern; random per boot), source
  AnalyzeMedia,
  DisplayUpdate,     // value0: pages (0 = not paged), value1: 1 = cleared, text: start of the text
  StorageError,      // code: StorageResult
  EncoderRotation,   // value0: detents, value1: position
  EncoderClick,
  EncoderLongPress,
  VideoStarted,      // value0: planned duration ms
  VideoComplete,     // value0: sequence, value1: size, value2: duration ms, value3: frames, text: name, media
  VideoFailed,       // value0: 0 camera, 1 storage; code: CameraError or StorageResult
  // The wearer scrolled past the answer window on the OLED: value0 answer id,
  // value1 the whole-answer page wanted, value2 +1 (down) or -1 (up)
  DisplayPageRequest,
  // Recording: a stop was requested (value0: elapsed ms); VIDEO_COMPLETE or
  // VIDEO_FAILED follows once the file is finalized
  VideoStopping,
};

enum class ApiEventSource : uint8_t { Device, Touch, Encoder, Dashboard, Phone };

struct ApiEvent {
  ApiEventType type;
  ApiEventSource source;
  uint8_t code;
  uint32_t timeMs;
  int32_t value0;
  int32_t value1;
  int32_t value2;
  int32_t value3;
  char text[kApiEventTextLength + 1];
  StorageMediaMeta media;  // CaptureComplete / VideoComplete (protocol v2 item fields)
};

struct ApiClientActivity {
  uint8_t webSocketClients;
  uint8_t bleClients;      // authenticated Bluetooth clients (BleLink: 0 or 1)
  bool requestSeen;        // any HTTP request since boot
  uint32_t lastRequestMs;  // valid when requestSeen
};

class ApiBridge {
 public:
  typedef void (*WakeFunction)(void* context);

  ApiBridge();
  ~ApiBridge();

  ApiBridge(const ApiBridge&) = delete;
  ApiBridge& operator=(const ApiBridge&) = delete;

  // Creates the semaphore. False if that failed (every call() then returns
  // Unavailable).
  bool begin();

  // ---- HTTP task ----
  // Hands `request` to the main loop and waits up to timeoutMs (including
  // the wait for another caller and for a busy slot). Returns
  // response.status, or Timeout / Unavailable (response then unspecified).
  // Callers on several tasks (HttpApi, BleLink) are served one at a time.
  ApiStatus call(const ApiRequest& request, ApiResponse& response, uint32_t timeoutMs);
  // Waits up to timeoutMs until no timed-out request still lends its buffer
  // to the main loop. A caller that writes a buffer BEFORE call() (HttpApi's
  // image upload) uses this first, so it never writes a buffer the main loop
  // is still filling for an abandoned request. False on timeout.
  bool waitForLentBuffer(uint32_t timeoutMs);
  bool readSnapshot(DeviceSnapshot& out) const;  // false until the first publish
  bool takeEvent(ApiEvent& out);
  // Called after each postEvent() (from the main loop) so the HTTP side can
  // schedule sending. The function must not block.
  void setEventWake(WakeFunction function, void* context);
  void noteRequest(uint32_t nowMs);
  void setWebSocketClients(uint8_t count);

  // ---- BleLink task ----
  // While a Bluetooth client is authenticated, every event is also queued
  // for it (its own ring, independent of the WebSocket ring).
  void setBleClient(bool connected);
  bool takeBleEvent(ApiEvent& out);

  // ---- main loop ----
  // The pending request, or null. A Capture request is left pending unless
  // allowCapture. The pointer stays valid until complete().
  ApiRequest* takeRequest(bool allowCapture);
  void complete(const ApiResponse& response);
  void publishSnapshot(const DeviceSnapshot& snapshot);
  // Queued for the WebSocket clients and for an authenticated Bluetooth
  // client; discarded when none is connected. When a ring is full its oldest
  // event is dropped (droppedEvents() counts both rings).
  void postEvent(const ApiEvent& event);

  // ---- either task ----
  ApiClientActivity clientActivity() const;
  uint32_t droppedEvents() const;

 private:
  enum class SlotState : uint8_t { Free, Pending, Taken, Done, Abandoned };

  ApiStatus callExclusive(const ApiRequest& request, ApiResponse& response, uint32_t start,
                          uint32_t limit);

  void* done_;     // SemaphoreHandle_t (binary): the slot owner's completion signal
  void* callers_;  // SemaphoreHandle_t (mutex): held by the one caller using the slot
  SlotState slotState_;
  ApiRequest slot_;
  ApiResponse response_;
  DeviceSnapshot snapshot_;
  ApiEvent events_[kApiEventQueueCapacity];
  size_t eventHead_;
  size_t eventCount_;
  uint32_t droppedEvents_;
  ApiEvent bleEvents_[kApiBleEventQueueCapacity];
  size_t bleHead_;
  size_t bleCount_;
  WakeFunction wake_;
  void* wakeContext_;
  ApiClientActivity activity_;
};

}  // namespace visionx
