// VisionX V1 - Module 13: VisionXController.
//
// The application orchestration layer. It owns no manager: main.cpp
// constructs every module and passes references in ControllerModules (the
// architecture rule "only main.cpp constructs and wires modules"). The
// controller decides, through StateMachine, what may happen, performs it
// through the responsible manager, and reports real outcomes back
// (StateMachine events, PhoneLink completions, display).
//
// Network side: NetworkSupervisor (Module 18) keeps Wi-Fi connected; the
// controller starts HttpApi (Module 21) after the first connection, serves
// the HTTP/WebSocket requests that ApiBridge (Module 19) hands over (one per
// update), publishes the device snapshot every kSnapshotIntervalMs and posts
// device events for the dashboard. Every request still goes through the
// same StateMachine rules as a touch or encoder request. DeviceConsole
// (Module 22) logs events over USB.
//
// Not here: camera, storage, protocol, radio or input logic (their modules),
// battery (BatteryManager is deferred). Failures are reported to
// ErrorManager (Module 14), which only records them.
//
// Pure C++11 (manager headers only, no Arduino/ESP-IDF calls of its own), no
// heap, no tasks. Not thread-safe: begin() and update() run in the main loop.
#pragma once

#include <stddef.h>
#include <stdint.h>

#include "ApiBridge.h"
#include "CameraManager.h"
#include "CommunicationManager.h"
#include "DeviceConsole.h"
#include "DisplayManager.h"
#include "EncoderManager.h"
#include "ErrorManager.h"
#include "HttpApi.h"
#include "NetworkSupervisor.h"
#include "OledBackend.h"
#include "PhoneLink.h"
#include "StateMachine.h"
#include "StorageManager.h"
#include "TouchGesture.h"
#include "TouchManager.h"
#include "config.h"

namespace visionx {

// References to the modules main.cpp owns. They must outlive the controller;
// nothing else may drive them while the controller is in use.
struct ControllerModules {
  DisplayManager& display;
  EncoderManager& encoder;
  TouchManager& touch;
  TouchGesture& gestures;
  CameraManager& camera;
  StorageManager& storage;
  CommunicationManager& comm;
  StateMachine& states;
  PhoneLink& phone;
  ErrorManager& errors;
  OledBackend& oled;
  NetworkSupervisor& network;
  ApiBridge& api;
  HttpApi& http;
  DeviceConsole& console;
};

// Memory and task-stack readings for GET /api/status (SystemDiagnostics).
// main.cpp supplies the ESP32 implementation; the controller adds its own
// loop measurements. Optional: without one the memory values are "unknown".
class IDiagnosticsSource {
 public:
  // Fills the memory and stack fields of `d` (and sets d.memoryValid). Called
  // from the main loop, at most once per kDiagnosticsIntervalMs.
  virtual void read(SystemDiagnostics& d) = 0;

 protected:
  ~IDiagnosticsSource() {}
};

// UTC wall-clock time for capturedAt and the time fields (protocol v2).
// main.cpp supplies the SNTP-backed ESP32 implementation. Optional: without
// one, capturedAt is null and time.valid is false. The device never invents
// a time.
class IWallClock {
 public:
  // True and `epochMs` set only when the clock is valid (synchronised, past
  // 2024-01-01; see Common/WallClock.h). Called from the main loop.
  virtual bool epochMs(uint64_t& epochMs) = 0;

 protected:
  ~IWallClock() {}
};

// Why the controller entered Fault (its own policy; see README).
enum class FaultReason : uint8_t {
  None,
  CameraInit,     // CameraManager::begin() failed (see cameraInitError)
  StorageInit,    // StorageManager::begin() failed (see storageInitResult)
  StorageMedia,   // a save reported StorageResult::MediaError
  StateMismatch,  // StateMachine refused an event the controller's flow requires
};

struct ControllerStatus {
  bool started;                 // begin() has run
  OperatingState state;         // StateMachine state
  FaultReason faultReason;      // None unless state is Fault
  DisplayError displayInitError;
  TouchError touchInitError;
  GestureError gestureInitError;
  CameraError cameraInitError;
  StorageResult storageInitResult;
  CameraError lastCaptureError;   // last captureJpeg() result
  StorageResult lastSaveResult;   // last saveJpeg() result
  uint32_t photosSaved;           // counters saturate
  uint32_t captureFailures;
  uint32_t saveFailures;
  uint32_t requestsRejected;      // local or phone requests refused by StateMachine
  uint32_t responsesDropped;      // phone responses CommunicationManager refused permanently
  uint32_t unexpectedTransitions; // StateMachine refused an event the flow requires (incl. FatalError)
  bool phoneCompletionPending;    // a phone outcome waits for a free PhoneLink slot
  bool httpRunning;               // HttpApi started (after the first Wi-Fi connection)
  uint32_t analyzeRequests;       // encoder long presses sent to the companion (this boot)
  uint32_t answerPageRequests;    // answer windows requested by scrolling past one
  bool analyzeInFlight;           // an ANALYZE_MEDIA request awaits its answer
  uint32_t analyzeInFlightId;     // its requestId (0 = none)
  uint32_t analyzeIgnored;        // long presses ignored while one was in flight
  uint32_t bootId;                // random per boot (setBootId())
  uint32_t loopMaxMs;             // longest gap between two update() calls since begin()
  uint32_t loopStalls;            // gaps longer than kLoopStallMs
};

class VisionXController {
 public:
  // Receive buffer for incoming phone messages (largest phone->device message
  // in protocol v1 is 7 bytes).
  static constexpr size_t kRxBufferSize = 64;
  static constexpr uint32_t kSavedMessageMs = 2000;  // "Saved ..." message on the display
  static constexpr uint32_t kHintMessageMs = 2500;   // control hints ("Hold 1 s ...")
  // "AI request sent" stays until the companion answers, and the in-flight
  // guard (further long presses ignored) lasts at most this long.
  static constexpr uint32_t kAnalyzeNoteMs = config::kAnalyzeTimeoutMs;
  static constexpr uint32_t kNetworkMessageMs = 3000;  // "WiFi: ..." message on the display
  static constexpr uint32_t kSnapshotIntervalMs = 250;  // ApiBridge snapshot refresh
  // Encoder button: a press released before this is a click (no action in
  // any state); a press held this long is a long press (recovery in Fault,
  // otherwise an AI analysis request for the recent media, ANALYZE_MEDIA).
  // Software starting values, not measured.
  static constexpr uint32_t kEncoderLongPressMs = 800;
  // Scrolling past an answer window asks the companion for the next one; the
  // same page is asked for again only after this long (no request storms).
  static constexpr uint32_t kPageRequestRetryMs = 1500;
  // The recording indicator ("REC 0:12") is redrawn this often.
  static constexpr uint32_t kRecordIndicatorMs = 1000;
  static constexpr uint32_t kPairingCodeMs = 60000;  // pairing code on the display
  // POST /api/pair/show: the code is shown again at most this often.
  static constexpr uint32_t kPairShowIntervalMs = 15000;
  // A main-loop iteration longer than this counts as a stall (diagnostics).
  static constexpr uint32_t kLoopStallMs = 200;
  // The diagnostics source is read at most this often.
  static constexpr uint32_t kDiagnosticsIntervalMs = 1000;
  // Upper bound of a recording started with a 1 s touch hold; a second,
  // separate 1 s hold stops it earlier (the dashboard chooses its own duration).
  static constexpr uint32_t kTouchRecordingMaxMs = config::kVideoMaxDurationMs;

  explicit VisionXController(const ControllerModules& modules);

  VisionXController(const VisionXController&) = delete;
  VisionXController& operator=(const VisionXController&) = delete;

  // Runs startup once (later calls only return the state): starts display,
  // inputs, camera, storage and the communication core, then submits
  // StartupCompleted (camera and storage ready) or FatalError. Blocks for as
  // long as the managers' own begin() calls take (camera init, SD mount).
  // Returns the resulting state (Idle or Fault).
  OperatingState begin(uint32_t nowMs);

  // Call every loop after begin(). Bounded work per call: one console
  // command, one network step, one incoming phone message, one HTTP request,
  // one gesture, one encoder action, one outgoing response, and at most ONE
  // capture (phone first, then dashboard, then touch, then encoder; inputs
  // not handled stay queued for the next call). A capture runs synchronously
  // inside this call (captureJpeg() blocks in the driver, saveJpeg() does
  // card I/O).
  void update(uint32_t nowMs);

  ControllerStatus status() const;

  // The per-boot random id sent in ANALYZE_MEDIA (bootId). main.cpp draws it
  // from esp_random() once at boot, before begin(). With requestId (a
  // counter from 1 in each boot) it names a request uniquely across reboots.
  void setBootId(uint32_t bootId);
  // Optional memory / stack readings for the status snapshot. Not owned.
  void setDiagnosticsSource(IDiagnosticsSource* source);
  // Optional wall clock for capturedAt and the time fields. Not owned.
  void setWallClock(IWallClock* clock);
  // The device id (Common/DeviceId.h) for the status snapshot; copied.
  void setDeviceId(const char* deviceId);

 private:
  enum class CaptureOutcome : uint8_t { Saved, Rejected, CaptureFailed, SaveFailed };

  bool startModules();
  void handleRecovery();
  void enterFault(FaultReason reason);
  bool submit(SystemEvent event);
  CaptureOutcome runCapture(StorageImageInfo& saved, ApiEventSource source);
  CameraError captureFreshPhoto();
  bool restorePhotoResolution();
  void requestLocalCapture(ApiEventSource source);
  void handleGesture();
  void onTouchDoubleTap();
  void onTouchLongPress();
  void handleEncoder();
  void onEncoderRotation(int32_t delta);
  void showRecordingIndicator(uint32_t nowMs, bool force);
  void onEncoderClick();
  void onEncoderLongPress();
  void requestAnalyze(ApiEventSource source);
  void endAnalyzeWait(const char* why);
  void checkAnalyzeWait(uint32_t nowMs);
  ApiStatus showPairingCode();
  void measureLoop(uint32_t nowMs);
  void handleNetwork(uint32_t nowMs);
  void onSetupChanged(uint32_t nowMs);
  ApiStatus startRecording(uint32_t durationMs, ApiEventSource source);
  void serviceRecording(uint32_t nowMs);
  void finishRecording(uint32_t nowMs);
  void failRecording(uint8_t stage, uint8_t code);
  void serviceApiRequest();
  void publishSnapshot(uint32_t nowMs, bool force);
  void postEvent(ApiEventType type, ApiEventSource source, int32_t value0, int32_t value1,
                 uint8_t code, const char* text, const StorageMediaMeta* media = nullptr);
  // capturedAt for a new photo or video: epoch ms, or 0 without a valid clock.
  uint64_t captureTimeMs();
  void checkLink();
  void deliverPendingCompletion();
  void receivePhoneMessage();
  void handlePhoneAction();
  void handlePhoneCapture(const PhoneAction& action);
  void completePhoneRequest(uint16_t requestId, PhoneStatusCode code, uint32_t sequence,
                            uint32_t sizeBytes);
  void pumpOutgoing(uint32_t nowMs);
  void refreshDisplay();
  PhoneStatusSnapshot statusSnapshot() const;
  void report(ErrorSource source, ErrorSeverity severity, ErrorEvent event, uint16_t code,
              uint16_t detail = 0);
  void transitionRefused(SystemEvent event, TransitionResult result);

  ControllerModules m_;
  bool started_;
  FaultReason faultReason_;
  DisplayError displayInitError_;
  TouchError touchInitError_;
  GestureError gestureInitError_;
  CameraError cameraInitError_;
  StorageResult storageInitResult_;
  CameraError lastCaptureError_;
  StorageResult lastSaveResult_;
  uint32_t photosSaved_;
  uint32_t captureFailures_;
  uint32_t saveFailures_;
  uint32_t requestsRejected_;
  uint32_t responsesDropped_;
  uint32_t unexpectedTransitions_;
  bool captureRanThisUpdate_;  // at most one capture per update()
  // Set when a recovery starts: an encoder press made around it (queued, being
  // debounced, held, or begun during the blocking restart) must not become a
  // capture or a second recovery. Cleared only after the controller itself has
  // seen the raw AND debounced button released on every sample for at least
  // kButtonDebounceMs, counted from the first such sample taken after the
  // recovery, with the event queue drained (see handleEncoder()).
  // Encoder click / long press (handleEncoder()).
  bool encoderPressActive_;       // a ButtonPressed was taken and no ButtonReleased yet
  bool encoderLongFired_;         // the long press of that press was handled
  uint32_t encoderPressStartMs_;  // its ButtonPressed timestamp
  bool encoderPressSuppressed_;
  bool encoderSampledSinceRecovery_;  // encoder.update() ran after the last recovery
  bool encoderReleaseTiming_;         // a continuous released interval is being observed
  uint32_t encoderReleaseSinceMs_;    // update() time it began (valid while encoderReleaseTiming_)
  uint32_t nowMs_;             // timestamp of the current begin()/update() call (error records)
  TransitionResult lastTransition_;  // result of the last submit()

  // A phone outcome that could not be queued yet (PhoneLink full).
  bool completionPending_;
  uint16_t completionId_;
  PhoneStatusCode completionCode_;
  uint32_t completionSequence_;
  uint32_t completionSize_;

  bool responseLent_;        // a PhoneLink response is lent to CommunicationManager
  bool linkWasReady_;        // CommunicationManager transport readiness at the last check
  uint32_t lastLinkChanges_; // CommStatus::linkChanges at the last check

  bool viewValid_;           // lastView_ was shown
  StatusView lastView_;
  OperatingState lastViewState_;

  // Video recording (state Recording).
  uint32_t recordStartMs_;
  uint32_t recordDurationMs_;
  uint32_t recordNextFrameMs_;
  bool recordStopRequested_;
  uint8_t recordCameraFailures_;  // consecutive
  ApiEventSource recordSource_;
  uint32_t recordIndicatorMs_;    // last redraw of the recording indicator

  // AI analysis requests and answer windows.
  uint32_t analyzeRequests_;
  uint32_t answerPageRequests_;
  bool pageRequestSent_;
  uint32_t pageRequestAnswer_;
  uint16_t pageRequestPage_;
  uint32_t pageRequestMs_;
  uint32_t bootId_;
  bool analyzeInFlight_;      // waiting for the companion's answer to analyzeRequests_
  uint32_t analyzeSentMs_;    // when that request was sent
  uint32_t analyzeIgnored_;

  // Pairing code display requests (POST /api/pair/show).
  bool pairShown_;
  uint32_t pairShownMs_;

  // Main-loop timing and diagnostics.
  bool loopTimed_;
  uint32_t lastUpdateMs_;
  uint32_t loopMaxMs_;
  uint32_t loopStalls_;
  IDiagnosticsSource* diagnosticsSource_;
  IWallClock* wallClock_;
  char deviceId_[16];
  bool diagnosticsRead_;
  uint32_t diagnosticsMs_;
  SystemDiagnostics diagnostics_;

  // Network / API side.
  bool httpStarted_;
  uint32_t lastSnapshotMs_;
  bool snapshotValid_;
  uint32_t lastPhotoSequence_;  // last photo saved in this boot; 0 = none
  uint32_t lastVideoSequence_;  // last video saved in this boot; 0 = none
  char lastNote_[kDisplayLineLength + 1];  // the status note last shown
  DeviceSnapshot snapshot_;     // built here, copied into ApiBridge

  uint8_t rxBuffer_[kRxBufferSize];
};

}  // namespace visionx
