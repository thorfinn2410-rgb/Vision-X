// VisionX V1 - Module 13: VisionXController. Pure C++11 orchestration; every
// hardware action goes through the owning manager's public API.
#include "VisionXController.h"
#include "Util.h"

#include <stdio.h>
#include <string.h>

#include "EnumNames.h"
#include "config.h"

namespace visionx {

constexpr size_t VisionXController::kRxBufferSize;
constexpr uint32_t VisionXController::kSavedMessageMs;
constexpr uint32_t VisionXController::kHintMessageMs;
constexpr uint32_t VisionXController::kAnalyzeNoteMs;
constexpr uint32_t VisionXController::kPageRequestRetryMs;
constexpr uint32_t VisionXController::kRecordIndicatorMs;
constexpr uint32_t VisionXController::kNetworkMessageMs;
constexpr uint32_t VisionXController::kSnapshotIntervalMs;
constexpr uint32_t VisionXController::kEncoderLongPressMs;
constexpr uint32_t VisionXController::kPairingCodeMs;
constexpr uint32_t VisionXController::kPairShowIntervalMs;
constexpr uint32_t VisionXController::kLoopStallMs;
constexpr uint32_t VisionXController::kDiagnosticsIntervalMs;

namespace {

PhoneDeviceState toPhoneState(OperatingState state) {
  switch (state) {
    case OperatingState::Booting:
      return PhoneDeviceState::Starting;
    case OperatingState::Idle:
      return PhoneDeviceState::Ready;
    case OperatingState::Capturing:
      return PhoneDeviceState::Capturing;
    case OperatingState::Saving:
      return PhoneDeviceState::Saving;
    case OperatingState::Transferring:
      return PhoneDeviceState::Transferring;
    case OperatingState::Recording:
      return PhoneDeviceState::Capturing;  // phone protocol v1 has no recording state
    case OperatingState::Fault:
      return PhoneDeviceState::Fault;
    default:
      return PhoneDeviceState::Unknown;
  }
}

DisplayAvailability cameraAvailability(CameraState state) {
  switch (state) {
    case CameraState::Ready:
      return DisplayAvailability::Ready;
    case CameraState::InitFailed:
    case CameraState::ModeError:
      return DisplayAvailability::Failed;
    default:
      return DisplayAvailability::Unknown;
  }
}

const char* faultText(FaultReason reason) {
  switch (reason) {
    case FaultReason::CameraInit:
      return "Camera init failed";
    case FaultReason::StorageInit:
      return "Storage init failed";
    case FaultReason::StorageMedia:
      return "Storage card error";
    case FaultReason::StateMismatch:
      return "Internal state error";
    default:
      return "Fault";
  }
}

// HTTP status of a StorageManager result for a read or list request.
ApiStatus storageApiStatus(StorageResult result) {
  switch (result) {
    case StorageResult::Ok:
      return ApiStatus::Ok;
    case StorageResult::NotReady:
      return ApiStatus::NotReady;
    case StorageResult::NotFound:
    case StorageResult::InvalidName:
      return ApiStatus::NotFound;
    case StorageResult::InvalidArgument:
      return ApiStatus::InvalidArgument;
    case StorageResult::InsufficientSpace:
    case StorageResult::SequenceExhausted:
      return ApiStatus::StorageFull;
    default:
      return ApiStatus::MediaError;
  }
}

}  // namespace

VisionXController::VisionXController(const ControllerModules& modules)
    : m_(modules),
      started_(false),
      faultReason_(FaultReason::None),
      displayInitError_(DisplayError::None),
      touchInitError_(TouchError::None),
      gestureInitError_(GestureError::None),
      cameraInitError_(CameraError::None),
      storageInitResult_(StorageResult::Ok),
      lastCaptureError_(CameraError::None),
      lastSaveResult_(StorageResult::Ok),
      photosSaved_(0),
      captureFailures_(0),
      saveFailures_(0),
      requestsRejected_(0),
      responsesDropped_(0),
      unexpectedTransitions_(0),
      captureRanThisUpdate_(false),
      encoderPressActive_(false),
      encoderLongFired_(false),
      encoderPressStartMs_(0),
      encoderPressSuppressed_(false),
      encoderSampledSinceRecovery_(true),
      encoderReleaseTiming_(false),
      encoderReleaseSinceMs_(0),
      nowMs_(0),
      lastTransition_(TransitionResult::Accepted),
      completionPending_(false),
      completionId_(0),
      completionCode_(PhoneStatusCode::Failed),
      completionSequence_(0),
      completionSize_(0),
      responseLent_(false),
      linkWasReady_(false),
      lastLinkChanges_(0),
      viewValid_(false),
      lastView_(),
      lastViewState_(OperatingState::Booting),
      recordStartMs_(0),
      recordDurationMs_(0),
      recordNextFrameMs_(0),
      recordStopRequested_(false),
      recordCameraFailures_(0),
      recordSource_(ApiEventSource::Dashboard),
      recordIndicatorMs_(0),
      analyzeRequests_(0),
      answerPageRequests_(0),
      pageRequestSent_(false),
      pageRequestAnswer_(0),
      pageRequestPage_(0),
      pageRequestMs_(0),
      bootId_(0),
      analyzeInFlight_(false),
      analyzeSentMs_(0),
      analyzeIgnored_(0),
      pairShown_(false),
      pairShownMs_(0),
      loopTimed_(false),
      lastUpdateMs_(0),
      loopMaxMs_(0),
      loopStalls_(0),
      diagnosticsSource_(nullptr),
      wallClock_(nullptr),
      deviceId_(),
      diagnosticsRead_(false),
      diagnosticsMs_(0),
      diagnostics_(),
      httpStarted_(false),
      lastSnapshotMs_(0),
      snapshotValid_(false),
      lastPhotoSequence_(0),
      lastVideoSequence_(0),
      lastNote_(),
      snapshot_(),
      rxBuffer_() {
  diagnostics_.loopStackFreeBytes = -1;
  diagnostics_.httpStackFreeBytes = -1;
  diagnostics_.bleStackFreeBytes = -1;
}

void VisionXController::setBootId(uint32_t bootId) {
  bootId_ = bootId;
  m_.storage.setBootId(bootId);  // recorded in each MEDIA.IDX line
}

void VisionXController::setWallClock(IWallClock* clock) {
  wallClock_ = clock;
}

void VisionXController::setDeviceId(const char* deviceId) {
  memset(deviceId_, 0, sizeof(deviceId_));
  if (deviceId != nullptr) {
    strncpy(deviceId_, deviceId, sizeof(deviceId_) - 1);
  }
}

uint64_t VisionXController::captureTimeMs() {
  uint64_t ms = 0;
  if (wallClock_ == nullptr || !wallClock_->epochMs(ms)) {
    return 0;
  }
  return ms;
}

void VisionXController::setDiagnosticsSource(IDiagnosticsSource* source) {
  diagnosticsSource_ = source;
}

OperatingState VisionXController::begin(uint32_t nowMs) {
  if (started_) {
    return m_.states.state();  // startup runs once; recovery has its own path
  }
  started_ = true;
  nowMs_ = nowMs;  // timestamp for error records only; startup uses no timing of its own

  m_.console.begin();
  m_.http.prepare();  // stored pairing code
  if (!m_.api.begin()) {
    m_.console.log("ApiBridge could not start: the HTTP API will answer 503");
  }

  // Optional modules: their failure is recorded and shown, never fatal. A
  // missing or failed OLED is re-probed by DisplayManager itself (backoff
  // from config.h), and drawn as soon as it answers.
  m_.display.setRecoveryTiming(config::kOledRetryMinMs, config::kOledRetryMaxMs);
  displayInitError_ = m_.display.begin();  // NoBackend until the OLED adapter exists
  if (displayInitError_ != DisplayError::None) {
    report(ErrorSource::Display, ErrorSeverity::Warning, ErrorEvent::InitFailed,
           static_cast<uint16_t>(displayInitError_));
  }
  m_.display.showStartup("Starting");
  m_.encoder.begin();
  touchInitError_ = m_.touch.begin();
  if (touchInitError_ != TouchError::None) {
    report(ErrorSource::Touch, ErrorSeverity::Warning, ErrorEvent::InitFailed,
           static_cast<uint16_t>(touchInitError_));
  }
  gestureInitError_ = m_.gestures.begin();
  if (gestureInitError_ != GestureError::None) {
    report(ErrorSource::Gesture, ErrorSeverity::Warning, ErrorEvent::InitFailed,
           static_cast<uint16_t>(gestureInitError_));
  }
  // Communication core only: no transport exists, so the link stays down and
  // nothing is sent; no radio is started here.
  const CommResult commInit = m_.comm.begin(rxBuffer_, sizeof(rxBuffer_));
  if (commInit != CommResult::Ok) {
    report(ErrorSource::Communication, ErrorSeverity::Error, ErrorEvent::InitFailed,
           static_cast<uint16_t>(commInit));
  }
  m_.phone.resetSession();

  // Saved Wi-Fi networks; the radio starts with the first update().
  const NetworkStoreResult stored = m_.network.begin();
  const size_t savedNetworks = m_.network.store().count();
  m_.console.log("Wi-Fi: %u saved network(s)%s", static_cast<unsigned>(savedNetworks),
                 stored == NetworkStoreResult::Ok ? "" : " (network storage error)");
  if (savedNetworks == 0) {
    m_.console.log("No Wi-Fi network saved: type 'wifi scan', then 'wifi add <number>'");
  }

  startModules();
  m_.console.log("Startup: camera %s, storage %s, display %s (panel %s), touch %s -> %s",
                 cameraErrorName(cameraInitError_), storageResultName(storageInitResult_),
                 displayErrorName(displayInitError_), m_.oled.address() != 0 ? "found" : "none",
                 touchErrorName(touchInitError_), StateMachine::stateName(m_.states.state()));
  publishSnapshot(nowMs, true);
  return m_.states.state();
}

void VisionXController::update(uint32_t nowMs) {
  if (!started_) {
    return;
  }
  captureRanThisUpdate_ = false;
  nowMs_ = nowMs;
  measureLoop(nowMs);
  m_.console.update(nowMs);
  handleNetwork(nowMs);
  serviceRecording(nowMs);
  m_.encoder.update(nowMs);
  encoderSampledSinceRecovery_ = true;  // a recovery later in this update resets it
  m_.touch.update(nowMs);
  m_.gestures.update(nowMs);
  m_.comm.update(nowMs);
  checkLink();

  deliverPendingCompletion();
  receivePhoneMessage();
  handlePhoneAction();
  serviceApiRequest();
  checkAnalyzeWait(nowMs);  // after an answer in this update, before a new long press
  handleGesture();
  handleEncoder();
  pumpOutgoing(nowMs);

  refreshDisplay();
  m_.display.update(nowMs);
  publishSnapshot(nowMs, captureRanThisUpdate_);
}

ControllerStatus VisionXController::status() const {
  ControllerStatus s;
  s.started = started_;
  s.state = m_.states.state();
  s.faultReason = faultReason_;
  s.displayInitError = displayInitError_;
  s.touchInitError = touchInitError_;
  s.gestureInitError = gestureInitError_;
  s.cameraInitError = cameraInitError_;
  s.storageInitResult = storageInitResult_;
  s.lastCaptureError = lastCaptureError_;
  s.lastSaveResult = lastSaveResult_;
  s.photosSaved = photosSaved_;
  s.captureFailures = captureFailures_;
  s.saveFailures = saveFailures_;
  s.requestsRejected = requestsRejected_;
  s.responsesDropped = responsesDropped_;
  s.unexpectedTransitions = unexpectedTransitions_;
  s.phoneCompletionPending = completionPending_;
  s.httpRunning = m_.http.running();
  s.analyzeRequests = analyzeRequests_;
  s.answerPageRequests = answerPageRequests_;
  s.analyzeInFlight = analyzeInFlight_;
  s.analyzeInFlightId = analyzeInFlight_ ? analyzeRequests_ : 0;
  s.analyzeIgnored = analyzeIgnored_;
  s.bootId = bootId_;
  s.loopMaxMs = loopMaxMs_;
  s.loopStalls = loopStalls_;
  return s;
}

// The gap between two update() calls is one main-loop iteration (everything
// loop() runs). The first update() only starts the measurement: begin()'s
// blocking startup is not an iteration.
void VisionXController::measureLoop(uint32_t nowMs) {
  if (loopTimed_) {
    const uint32_t gap = nowMs - lastUpdateMs_;  // wrap-safe
    if (gap > loopMaxMs_) {
      loopMaxMs_ = gap;
    }
    if (gap > kLoopStallMs) {
      saturatingIncrement(loopStalls_);
    }
  }
  loopTimed_ = true;
  lastUpdateMs_ = nowMs;
}

// Essential modules for Idle: camera and storage (capture -> save is the
// product's core flow). Both are attempted so the status shows both results.
// CameraManager::begin() and StorageManager::begin() return at once when
// already Ready, so recovery can call this again safely.
bool VisionXController::startModules() {
  cameraInitError_ = m_.camera.begin();
  storageInitResult_ = m_.storage.begin();
  // Both failures are recorded; the fault reason names the first.
  if (cameraInitError_ != CameraError::None) {
    report(ErrorSource::Camera, ErrorSeverity::Critical, ErrorEvent::InitFailed,
           static_cast<uint16_t>(cameraInitError_));
  }
  if (storageInitResult_ != StorageResult::Ok) {
    report(ErrorSource::Storage, ErrorSeverity::Critical, ErrorEvent::InitFailed,
           static_cast<uint16_t>(storageInitResult_));
  }
  if (cameraInitError_ != CameraError::None) {
    enterFault(FaultReason::CameraInit);
    return false;
  }
  if (storageInitResult_ != StorageResult::Ok) {
    enterFault(FaultReason::StorageInit);
    return false;
  }
  if (!submit(SystemEvent::StartupCompleted)) {
    transitionRefused(SystemEvent::StartupCompleted, lastTransition_);
    enterFault(FaultReason::StateMismatch);
    return false;
  }
  faultReason_ = FaultReason::None;
  return true;
}

// Fault -> Booting -> startup again. Only from Fault and only through
// StateMachine's RecoveryRequested rule.
void VisionXController::handleRecovery() {
  if (m_.states.state() != OperatingState::Fault) {
    return;
  }
  if (!submit(SystemEvent::RecoveryRequested)) {
    // Fault + RecoveryRequested is Accepted in Module 10.
    transitionRefused(SystemEvent::RecoveryRequested, lastTransition_);
    return;
  }
  faultReason_ = FaultReason::None;
  // Whatever triggered this recovery, an encoder press made around it is not
  // a new request: ignore presses until a release is confirmed on a sample
  // taken after this point (the restart below blocks; see handleEncoder()).
  encoderPressSuppressed_ = true;
  encoderSampledSinceRecovery_ = false;
  encoderReleaseTiming_ = false;  // the release interval must begin after this point
  encoderPressActive_ = false;    // the press around the recovery never becomes a click
  encoderLongFired_ = false;
  m_.console.log("Recovery requested: restarting camera and storage");
  m_.display.clearError();
  m_.display.showStartup("Restarting");
  viewValid_ = false;  // the base screen is now Startup: redraw the status view on the next refresh
  startModules();
}

// FatalError is Accepted in every state except Fault, where it is Ignored
// (Module 10 table). Any other result means StateMachine did not enter Fault:
// the fault is then not recorded as active (counted and reported to
// ErrorManager instead), so status never claims a fault the state does not show.
void VisionXController::enterFault(FaultReason reason) {
  const TransitionResult result = m_.states.handleEvent(SystemEvent::FatalError);
  if (result != TransitionResult::Accepted && result != TransitionResult::Ignored) {
    transitionRefused(SystemEvent::FatalError, result);
    return;
  }
  faultReason_ = reason;
  uint16_t code = 0;
  if (reason == FaultReason::CameraInit) {
    code = static_cast<uint16_t>(cameraInitError_);
  } else if (reason == FaultReason::StorageInit) {
    code = static_cast<uint16_t>(storageInitResult_);
  } else if (reason == FaultReason::StorageMedia) {
    code = static_cast<uint16_t>(lastSaveResult_);
  }
  m_.display.showError(faultText(reason), code);  // code: the manager's own enum value
  m_.console.log("FAULT: %s (code %u). Recover with a 1 s touch hold or an encoder long press",
                 faultText(reason), static_cast<unsigned>(code));
}

// True only for Accepted. Ignored, Rejected and InvalidEvent all mean the
// state did not change; every caller treats false as "do not proceed".
bool VisionXController::submit(SystemEvent event) {
  lastTransition_ = m_.states.handleEvent(event);
  return lastTransition_ == TransitionResult::Accepted;
}

// With one frame buffer and CAMERA_GRAB_WHEN_EMPTY (CameraManager), the
// driver refills the buffer right after the previous frame was returned, so
// the frame waiting at a tap shows the scene from then (possibly minutes
// earlier), and after a recording it can still be QVGA. That frame is
// discarded and the next one taken; one of another size is refused
// (CameraManager.h: callers check frame().width after a resolution change).
CameraError VisionXController::captureFreshPhoto() {
  if (m_.camera.status().state == CameraState::ModeError) {
    // A restore after a recording failed: try once more, else refuse.
    const CameraError restored = m_.camera.setResolution(CameraResolution::Vga);
    if (restored != CameraError::None) {
      return restored;
    }
  }
  if (m_.camera.captureJpeg() == CameraError::None) {
    m_.camera.releaseFrame();
  }
  const CameraError error = m_.camera.captureJpeg();
  if (error != CameraError::None) {
    return error;
  }
  const CameraFrame frame = m_.camera.frame();
  if (frame.width != CameraManager::kPhotoWidth || frame.height != CameraManager::kPhotoHeight) {
    m_.camera.releaseFrame();
    return CameraError::InvalidFrame;
  }
  return CameraError::None;
}

// One complete capture -> save, synchronously. The frame is released exactly
// once, after saveJpeg() has returned (StorageManager only borrows it during
// the call). Success is reported only after StorageManager returned Ok.
VisionXController::CaptureOutcome VisionXController::runCapture(StorageImageInfo& saved,
                                                                ApiEventSource source) {
  if (!submit(SystemEvent::CaptureRequested)) {
    // A refusal leaves the state unchanged, so state() is the state the
    // request was made in. Outside Idle the refusal is expected (busy,
    // booting, Fault). Idle + CaptureRequested is Accepted in Module 10, so a
    // refusal there is a state-flow mismatch.
    if (m_.states.state() == OperatingState::Idle) {
      transitionRefused(SystemEvent::CaptureRequested, lastTransition_);
      enterFault(FaultReason::StateMismatch);
    } else {
      saturatingIncrement(requestsRejected_);
      m_.console.log("Capture refused (%s, from %s)", StateMachine::stateName(m_.states.state()),
                     apiEventSourceName(source));
    }
    return CaptureOutcome::Rejected;  // nothing captured; a phone request is completed as Failed
  }
  captureRanThisUpdate_ = true;
  lastCaptureError_ = captureFreshPhoto();
  if (lastCaptureError_ != CameraError::None) {
    saturatingIncrement(captureFailures_);
    report(ErrorSource::Camera, ErrorSeverity::Error, ErrorEvent::CaptureFailed,
           static_cast<uint16_t>(lastCaptureError_));
    if (!submit(SystemEvent::CaptureFailed)) {
      transitionRefused(SystemEvent::CaptureFailed, lastTransition_);
      enterFault(FaultReason::StateMismatch);
    }
    m_.display.showMessage("Capture failed", kSavedMessageMs);
    m_.console.log("Capture failed: %s", cameraErrorName(lastCaptureError_));
    postEvent(ApiEventType::CaptureFailed, source, 0, 0, static_cast<uint8_t>(lastCaptureError_),
              "");
    return CaptureOutcome::CaptureFailed;
  }
  if (!submit(SystemEvent::CaptureCompleted)) {
    m_.camera.releaseFrame();
    transitionRefused(SystemEvent::CaptureCompleted, lastTransition_);
    enterFault(FaultReason::StateMismatch);
    return CaptureOutcome::CaptureFailed;
  }

  const CameraFrame frame = m_.camera.frame();
  lastSaveResult_ = m_.storage.saveJpeg(frame.data, frame.length, &saved, captureTimeMs());
  m_.camera.releaseFrame();

  if (lastSaveResult_ == StorageResult::Ok) {
    saturatingIncrement(photosSaved_);
    if (!submit(SystemEvent::SaveCompleted)) {
      // The photo IS saved (StorageManager Ok) and is reported as saved; only
      // the state flow broke, so the controller also enters Fault.
      transitionRefused(SystemEvent::SaveCompleted, lastTransition_);
      enterFault(FaultReason::StateMismatch);
    }
    char text[kDisplayLineLength * 2 + 2];
    snprintf(text, sizeof(text), "Photo saved\n%s", saved.name);
    m_.display.showMessage(text, kSavedMessageMs);
    lastPhotoSequence_ = saved.sequence;
    m_.console.log("Saved %s (%lu bytes, from %s)", saved.name,
                   static_cast<unsigned long>(saved.sizeBytes), apiEventSourceName(source));
    postEvent(ApiEventType::CaptureComplete, source, static_cast<int32_t>(saved.sequence),
              static_cast<int32_t>(saved.sizeBytes), 0, saved.name, &saved.meta);
    return CaptureOutcome::Saved;
  }
  saturatingIncrement(saveFailures_);
  const bool mediaError = m_.storage.status().state == StorageState::MediaError;
  report(ErrorSource::Storage, mediaError ? ErrorSeverity::Critical : ErrorSeverity::Error,
         ErrorEvent::SaveFailed, static_cast<uint16_t>(lastSaveResult_));
  m_.console.log("Save failed: %s", storageResultName(lastSaveResult_));
  postEvent(ApiEventType::CaptureFailed, source, 1, 0, static_cast<uint8_t>(lastSaveResult_), "");
  postEvent(ApiEventType::StorageError, source, 0, 0, static_cast<uint8_t>(lastSaveResult_), "");
  if (!submit(SystemEvent::SaveFailed)) {
    transitionRefused(SystemEvent::SaveFailed, lastTransition_);
    enterFault(FaultReason::StateMismatch);
    return CaptureOutcome::SaveFailed;
  }
  // An ordinary save failure returns to Idle; a card error is fatal until a
  // recovery remounts the card (StorageManager stays in MediaError).
  if (mediaError) {
    enterFault(FaultReason::StorageMedia);
  } else {
    m_.display.showMessage("Save failed", kSavedMessageMs);
  }
  return CaptureOutcome::SaveFailed;
}

void VisionXController::requestLocalCapture(ApiEventSource source) {
  StorageImageInfo saved;
  runCapture(saved, source);  // a refusal (not Idle) is counted; no phone response for local requests
}

// Touch mapping (V1 controls, see README):
//   DoubleTap        take one photo (Idle); refused while recording or busy
//   LongPress (1 s)  Idle: start a video; Recording: stop and save it;
//                    Fault: recovery attempt
//   Tap, TripleTap   no action (reserved: future wake-up / sleep)
//   IncompleteHold   released between a tap and 1 s: no command, a hint only
// TouchGesture reports a DoubleTap only after the multi-tap gap has passed
// with no further press, so a triple tap never takes a photo. A LongPress is
// reported once per press, while the finger is still down, so the press that
// started a recording can never also stop it: stopping needs a release and a
// second, separate 1 s hold. One gesture per update; a capture that already
// ran in this update leaves the queue for the next one (photos are taken one
// at a time, each double tap exactly once).
void VisionXController::handleGesture() {
  GestureEvent gesture;
  if ((captureRanThisUpdate_ && m_.states.state() != OperatingState::Recording) ||
      !m_.gestures.popEvent(gesture)) {  // left queued for next update
    return;
  }
  switch (gesture.type) {
    case GestureType::DoubleTap:
      onTouchDoubleTap();
      break;
    case GestureType::LongPress:
      onTouchLongPress();
      break;
    case GestureType::Tap:
    case GestureType::TripleTap:
      // Reserved for a future wake-up (single) and sleep (triple): no V1 action.
      m_.console.log("Touch: %s (no action in V1)",
                     gesture.type == GestureType::Tap ? "single tap" : "triple tap");
      break;
    case GestureType::IncompleteHold:
      if (m_.states.state() == OperatingState::Idle) {
        m_.display.showMessage("Double tap: photo\nHold 1 s: video", kHintMessageMs);
      }
      break;
  }
}

void VisionXController::onTouchDoubleTap() {
  const OperatingState state = m_.states.state();
  if (state == OperatingState::Recording) {
    // Not queued for later: a photo after the video would surprise the wearer.
    saturatingIncrement(requestsRejected_);
    m_.console.log("Photo refused: recording (hold 1 s to stop)");
    showRecordingIndicator(nowMs_, true);
    return;
  }
  if (state == OperatingState::Fault) {
    saturatingIncrement(requestsRejected_);
    m_.console.log("Photo refused: Fault (hold the touch pad 1 s to recover)");
    return;  // the error screen stays; it already names the fault
  }
  if (state != OperatingState::Idle) {
    saturatingIncrement(requestsRejected_);
    m_.display.showMessage("Busy: photo\nnot taken", kSavedMessageMs);
    m_.console.log("Photo refused (%s, from touch)", StateMachine::stateName(state));
    return;
  }
  requestLocalCapture(ApiEventSource::Touch);
}

void VisionXController::onTouchLongPress() {
  const OperatingState state = m_.states.state();
  if (state == OperatingState::Fault) {
    handleRecovery();
    return;
  }
  if (state == OperatingState::Recording) {
    if (recordStopRequested_) {
      return;  // already finalizing
    }
    recordStopRequested_ = true;  // finalized by serviceRecording() in the next update
    m_.display.showMessage("Saving video...", 0);
    m_.console.log("Recording stop requested (touch)");
    postEvent(ApiEventType::VideoStopping, ApiEventSource::Touch,
              static_cast<int32_t>(nowMs_ - recordStartMs_), 0, 0, "");
    return;
  }
  if (state != OperatingState::Idle) {
    saturatingIncrement(requestsRejected_);
    m_.console.log("Recording refused (%s, from touch)", StateMachine::stateName(state));
    return;
  }
  const ApiStatus started = startRecording(kTouchRecordingMaxMs, ApiEventSource::Touch);
  if (started == ApiStatus::Ok) {
    return;
  }
  // failRecording() already reported a camera or storage failure on the
  // display; the refusals before it (card not ready, busy) are shown here.
  saturatingIncrement(requestsRejected_);
  if (started == ApiStatus::NotReady) {
    m_.display.showMessage("No video:\nSD card not ready", kSavedMessageMs);
  } else if (started == ApiStatus::Busy) {
    m_.display.showMessage("No video: busy", kSavedMessageMs);
  } else if (started == ApiStatus::StorageFull) {
    m_.display.showMessage("No video:\nSD card full", kSavedMessageMs);
  }
  m_.console.log("Recording from touch not started (%s)", apiStatusError(started).code);
}

// The pairing code on the OLED for kPairingCodeMs (POST /api/pair/show). The
// code goes to the display only: never into a reply, an event or the log.
// Ok, Unavailable (no code exists yet) or NotAllowed (the error screen is up).
ApiStatus VisionXController::showPairingCode() {
  char code[DeviceAuth::kFormattedLength + 1];
  if (!m_.http.pairingCode(code)) {
    m_.display.showMessage("No pairing code\nyet: join Wi-Fi\nfirst", kSavedMessageMs);
    return ApiStatus::Unavailable;
  }
  // "XXXX-XXXX-XXXX-XXXX-XXXX-XXXX": three groups per line.
  char text[64];
  snprintf(text, sizeof(text), "Pairing code\n%.14s\n%.14s", code, code + 15);
  const ViewResult shown = m_.display.showText(text, kPairingCodeMs);
  secureZero(code, sizeof(code));
  secureZero(text, sizeof(text));
  if (shown == ViewResult::ErrorScreenActive) {
    return ApiStatus::NotAllowed;
  }
  m_.console.log("Pairing code shown on the display for %lu s",
                 static_cast<unsigned long>(kPairingCodeMs / 1000));
  return ApiStatus::Ok;
}

// ANALYZE_MEDIA asks the companion to analyze the recent media with the
// active prompt; it chooses the photos and video itself (it keeps the synced
// library) and sends the answer back with POST /api/display. The event names
// the newest photo and video known here, and a request number that is new
// for every long press, so the companion can tell a repeated delivery from a
// new request, plus the per-boot random bootId, so deviceId + bootId +
// requestId names one request even across reboots. Nothing is analyzed on
// the glasses.
//
// In-flight guard: after a request is sent, further long presses send
// nothing ("Already analysing") until (a) POST /api/display carries this
// requestId, or any answer window (answerId != 0) arrives, (b) no companion
// is connected any more (no WebSocket and no Bluetooth client), or (c)
// kAnalyzeNoteMs (config::kAnalyzeTimeoutMs, 120 s) has passed.
void VisionXController::requestAnalyze(ApiEventSource source) {
  if (analyzeInFlight_) {
    saturatingIncrement(analyzeIgnored_);
    m_.display.showMessage("Already analysing", kHintMessageMs);
    m_.console.log("Analyze request not sent: request %lu is still in flight",
                   static_cast<unsigned long>(analyzeRequests_));
    return;
  }
  // The latest photo: the last one saved in this boot, else the highest
  // number found on the card. It must still exist (it may have been deleted).
  uint32_t sequence = lastPhotoSequence_;
  if (sequence == 0) {
    const StorageStatus storage = m_.storage.status();
    if (storage.state == StorageState::Ready && storage.imageCountKnown &&
        storage.imageCount > 0 && storage.nextSequence > 1) {
      sequence = storage.nextSequence - 1;
    }
  }
  if (sequence != 0) {
    char name[16];
    snprintf(name, sizeof(name), "IMG_%06lu.jpg", static_cast<unsigned long>(sequence));
    StorageImageInfo info;
    if (m_.storage.getImageInfo(name, info) != StorageResult::Ok) {
      sequence = 0;  // not on the card (or the card is not readable): no valid photo
    }
  }
  const ApiClientActivity clients = m_.api.clientActivity();
  if (clients.webSocketClients == 0 && clients.bleClients == 0) {
    // Nobody would receive the request: say so instead of waiting for an
    // answer that cannot come. Not counted as a request.
    m_.display.showMessage("AI: companion\nnot connected", kSavedMessageMs);
    m_.console.log("Analyze request not sent: no companion connected");
    return;
  }
  saturatingIncrement(analyzeRequests_);
  ApiEvent e;
  memset(&e, 0, sizeof(e));
  e.type = ApiEventType::AnalyzeMedia;
  e.source = source;
  e.timeMs = nowMs_;
  e.value0 = static_cast<int32_t>(sequence);
  e.value1 = static_cast<int32_t>(lastVideoSequence_);
  e.value2 = static_cast<int32_t>(analyzeRequests_);
  e.value3 = static_cast<int32_t>(bootId_);  // bit pattern; written as 8 hex digits
  m_.api.postEvent(e);
  analyzeInFlight_ = true;
  analyzeSentMs_ = nowMs_;
  // The companion replaces this with its progress and the answer; the limit
  // only clears it if no answer ever comes.
  m_.display.showMessage("AI request sent\nAnalyzing recent\nmedia...", kAnalyzeNoteMs);
  m_.console.log("Analyze request %lu sent (newest photo %lu, video %lu; %u client(s))",
                 static_cast<unsigned long>(analyzeRequests_), static_cast<unsigned long>(sequence),
                 static_cast<unsigned long>(lastVideoSequence_), clients.webSocketClients);
}

void VisionXController::endAnalyzeWait(const char* why) {
  if (!analyzeInFlight_) {
    return;
  }
  analyzeInFlight_ = false;
  m_.console.log("Analyze request %lu: %s", static_cast<unsigned long>(analyzeRequests_), why);
}

// Rules (b) and (c) of the in-flight guard; (a) is in serviceApiRequest().
void VisionXController::checkAnalyzeWait(uint32_t nowMs) {
  if (!analyzeInFlight_) {
    return;
  }
  const ApiClientActivity clients = m_.api.clientActivity();
  if (clients.webSocketClients == 0 && clients.bleClients == 0) {
    endAnalyzeWait("companion disconnected");
    m_.display.showMessage("AI: companion\ndisconnected", kSavedMessageMs);
  } else if (static_cast<uint32_t>(nowMs - analyzeSentMs_) >= kAnalyzeNoteMs) {
    endAnalyzeWait("no answer in time");
  }
}

// Encoder button: a click (released within kEncoderLongPressMs) does nothing
// in any state, Fault included (only the informational ENCODER_CLICK event):
// no photo, no recording, no analysis, no recovery. A double press is two
// clicks: nothing either. A long press (held kEncoderLongPressMs, decided
// once while still held) is a recovery attempt in Fault (so a missing or
// failed touch sensor cannot leave the device stuck there) and otherwise
// asks the companion to analyze the recent media (ANALYZE_MEDIA; the answer
// comes back as POST /api/display), subject to the in-flight guard
// (requestAnalyze()); holding longer never repeats it. Rotation pages through
// long text (onEncoderRotation): a positive delta (clockwise,
// QuadratureDecoder's + direction) scrolls down (later pages), a negative one
// up. Every action is also sent to the companion (ENCODER_* events).
// Everything here runs in the main loop; the encoder interrupt only feeds the
// quadrature decoder.
//
// After a recovery (touch- or encoder-triggered), presses are discarded until
// the controller has seen the button released for a full debounce interval
// that began after the recovery: on every encoder sample from the first one
// taken after the recovery, the raw AND the debounced level are released, for
// at least kButtonDebounceMs (wrap-safe, update() timestamps). Any pressed
// sample, and any press event, restarts that interval. Suppression ends only
// with the queue drained, so a press already reported is discarded, not
// replayed, and a discarded press never turns into a click on its release.
// Release events and fixed timeouts do not end the suppression: a stale
// release may be queued, one may be dropped by a full queue. Only sampled
// levels are known; a press and release entirely between two samples is not
// seen.
void VisionXController::handleEncoder() {
  // Watch every sample while suppressed, also in an update that ran a capture
  // (and therefore leaves the queue for the next update).
  if (encoderPressSuppressed_ &&
      (m_.encoder.buttonRawPressed() || m_.encoder.buttonPressed())) {
    encoderReleaseTiming_ = false;
  }
  // While recording the queue is still read, so a click can end the
  // recording (onEncoderClick) instead of becoming a photo afterwards.
  if (captureRanThisUpdate_ && m_.states.state() != OperatingState::Recording) {
    return;  // left queued for next update
  }
  // A long press is decided while the button is still held.
  if (encoderPressActive_ && !encoderLongFired_ && m_.encoder.buttonPressed() &&
      static_cast<uint32_t>(nowMs_ - encoderPressStartMs_) >= kEncoderLongPressMs) {
    encoderLongFired_ = true;
    onEncoderLongPress();
    return;
  }
  EncoderEvent event;
  while (m_.encoder.popEvent(event)) {
    if (event.type == EncoderEventType::Rotation) {
      onEncoderRotation(event.delta);
      continue;
    }
    if (event.type == EncoderEventType::ButtonPressed) {
      if (encoderPressSuppressed_) {
        encoderReleaseTiming_ = false;  // a press was reported: discard it, restart the interval
        continue;
      }
      encoderPressActive_ = true;
      encoderLongFired_ = false;
      encoderPressStartMs_ = event.timestampMs;
      continue;
    }
    // ButtonReleased: only a press taken above (not suppressed, no long press yet) counts.
    const bool pending = encoderPressActive_ && !encoderLongFired_;
    const uint32_t heldMs = static_cast<uint32_t>(event.timestampMs - encoderPressStartMs_);
    encoderPressActive_ = false;
    encoderLongFired_ = false;
    if (!pending) {
      continue;
    }
    if (heldMs >= kEncoderLongPressMs) {
      onEncoderLongPress();  // held long, but both events were processed only now
    } else {
      onEncoderClick();
    }
    return;  // at most one action per update; later events stay queued
  }
  // Queue drained: every press already reported has been discarded above.
  if (!encoderPressSuppressed_ || !encoderSampledSinceRecovery_) {
    return;  // no suppression, or no sample taken since the recovery yet
  }
  if (m_.encoder.buttonRawPressed() || m_.encoder.buttonPressed()) {
    encoderReleaseTiming_ = false;
  } else if (!encoderReleaseTiming_) {
    encoderReleaseTiming_ = true;  // first released sample after the recovery
    encoderReleaseSinceMs_ = nowMs_;
  } else {
    const uint32_t elapsed = nowMs_ - encoderReleaseSinceMs_;  // wrap-safe
    if (elapsed >= EncoderManager::kButtonDebounceMs) {
      encoderPressSuppressed_ = false;
      encoderReleaseTiming_ = false;
    }
  }
}

// Rotation pages through the text on the OLED: + (clockwise) = down to later
// pages, - = up. An AI answer is sent one window at a time; turning past the
// window's last (or first) page asks the companion for the next (previous)
// window with DISPLAY_PAGE_REQUEST. The same page is asked for at most once
// per kPageRequestRetryMs.
void VisionXController::onEncoderRotation(int32_t delta) {
  const ScrollResult scrolled = m_.display.scrollText(delta);
  postEvent(ApiEventType::EncoderRotation, ApiEventSource::Encoder, delta, m_.encoder.position(),
            0, "");
  if (scrolled != ScrollResult::AtFirst && scrolled != ScrollResult::AtLast) {
    return;
  }
  const TextPaging window = m_.display.textWindow();
  if (window.answerId == 0) {
    return;
  }
  const uint16_t current = m_.display.textWindowPage();
  int32_t wanted = 0;
  if (scrolled == ScrollResult::AtLast) {
    if (static_cast<uint32_t>(current) + 1 >= window.totalPages) {
      return;  // the last page of the whole answer
    }
    wanted = current + 1;
  } else {
    if (current == 0) {
      return;  // the first page of the whole answer
    }
    wanted = current - 1;
  }
  if (pageRequestSent_ && pageRequestAnswer_ == window.answerId &&
      pageRequestPage_ == static_cast<uint16_t>(wanted) &&
      static_cast<uint32_t>(nowMs_ - pageRequestMs_) < kPageRequestRetryMs) {
    return;  // asked for moments ago: wait for the answer
  }
  pageRequestSent_ = true;
  pageRequestAnswer_ = window.answerId;
  pageRequestPage_ = static_cast<uint16_t>(wanted);
  pageRequestMs_ = nowMs_;
  saturatingIncrement(answerPageRequests_);
  ApiEvent e;
  memset(&e, 0, sizeof(e));
  e.type = ApiEventType::DisplayPageRequest;
  e.source = ApiEventSource::Encoder;
  e.timeMs = nowMs_;
  e.value0 = static_cast<int32_t>(window.answerId);
  e.value1 = wanted;
  e.value2 = scrolled == ScrollResult::AtLast ? 1 : -1;
  m_.api.postEvent(e);
}

// No command in any state: the ENCODER_CLICK event is informational only.
// (Recovery from Fault is the encoder long press or the 1 s touch hold; a
// stray click must not start a blocking camera and card restart.)
void VisionXController::onEncoderClick() {
  postEvent(ApiEventType::EncoderClick, ApiEventSource::Encoder, 0, 0, 0, "");
}

void VisionXController::onEncoderLongPress() {
  postEvent(ApiEventType::EncoderLongPress, ApiEventSource::Encoder, 0, 0, 0, "");
  if (m_.states.state() == OperatingState::Fault) {
    handleRecovery();
    return;
  }
  requestAnalyze(ApiEventSource::Encoder);
}

// Any change of transport readiness, and any link CommunicationManager saw end
// (linkChanges: also a reconnect between two checks that leaves readiness
// looking unchanged), ends the logical phone session, so a new link must send
// Hello again.
void VisionXController::checkLink() {
  const CommStatus comm = m_.comm.status();
  const bool ready = comm.transportAttached && comm.transportReady;
  if (ready != linkWasReady_ || comm.linkChanges != lastLinkChanges_) {
    m_.phone.resetSession();
  }
  linkWasReady_ = ready;
  lastLinkChanges_ = comm.linkChanges;
}

void VisionXController::deliverPendingCompletion() {
  if (!completionPending_) {
    return;
  }
  const PhoneResult result = m_.phone.completeAction(completionId_, completionCode_,
                                                     completionSequence_, completionSize_);
  if (result != PhoneResult::QueueFull) {
    completionPending_ = false;  // queued, or the session was reset (WrongRequest)
  }
}

// One complete message per update. A QueueFull message is kept unreleased in
// CommunicationManager and offered again next time.
void VisionXController::receivePhoneMessage() {
  if (!m_.comm.hasMessage()) {
    return;
  }
  const CommMessage message = m_.comm.message();
  const PhoneMessageResult result = m_.phone.handleMessage(message.type, message.data,
                                                           message.length);
  if (result != PhoneMessageResult::QueueFull) {
    m_.comm.releaseMessage();
  }
}

// Decides the pending phone request. A decision that finds PhoneLink's queue
// full is simply retried on the next update (the request stays pending).
void VisionXController::handlePhoneAction() {
  if (completionPending_ || m_.phone.actionPhase() != PhoneActionPhase::AwaitingDecision) {
    return;
  }
  const PhoneAction action = m_.phone.action();
  switch (action.command) {
    case PhoneCommand::GetStatus:
      m_.phone.reportStatus(action.requestId, statusSnapshot());
      break;
    case PhoneCommand::SendPhoto:
      // StorageManager has no API to read a saved photo, so no transfer can
      // start: refuse honestly (not NotFound: existence was not checked).
      m_.phone.rejectAction(action.requestId, PhoneStatusCode::Unavailable);
      break;
    case PhoneCommand::CapturePhoto:
      handlePhoneCapture(action);
      break;
    default:
      m_.phone.rejectAction(action.requestId, PhoneStatusCode::NotAllowed);
      break;
  }
}

// Accepted is queued only when StateMachine would accept the capture; the
// capture then runs at once and its real outcome completes the request.
void VisionXController::handlePhoneCapture(const PhoneAction& action) {
  OperatingState next = m_.states.state();
  const TransitionResult allowed = m_.states.check(SystemEvent::CaptureRequested, &next);
  if (allowed != TransitionResult::Accepted) {
    const OperatingState state = m_.states.state();
    if (state == OperatingState::Idle) {
      // Idle + CaptureRequested is Accepted in Module 10, so this is a
      // state-flow mismatch, not a busy device. It is recorded only once the
      // NotAllowed reply is queued; with PhoneLink full the request stays
      // pending and is decided again, so the refusal is counted once.
      if (m_.phone.rejectAction(action.requestId, PhoneStatusCode::NotAllowed) == PhoneResult::Ok) {
        transitionRefused(SystemEvent::CaptureRequested, allowed);
        enterFault(FaultReason::StateMismatch);
      }
      return;
    }
    const PhoneStatusCode code =
        (state == OperatingState::Booting || state == OperatingState::Fault)
            ? PhoneStatusCode::NotAllowed
            : PhoneStatusCode::Busy;
    if (m_.phone.rejectAction(action.requestId, code) == PhoneResult::Ok) {
      saturatingIncrement(requestsRejected_);
    }
    return;
  }
  if (captureRanThisUpdate_) {
    return;  // one capture per update: stays AwaitingDecision, nothing accepted yet
  }
  if (m_.phone.acceptAction(action.requestId, 0) != PhoneResult::Ok) {
    return;  // no slot for Accepted: nothing started, decide again next update
  }
  StorageImageInfo saved;
  if (runCapture(saved, ApiEventSource::Phone) == CaptureOutcome::Saved) {
    completePhoneRequest(action.requestId, PhoneStatusCode::Completed, saved.sequence,
                         saved.sizeBytes);
  } else {
    completePhoneRequest(action.requestId, PhoneStatusCode::Failed, 0, 0);
  }
}

// Every accepted request gets its terminal response: if PhoneLink is full,
// the outcome is kept and delivered by deliverPendingCompletion().
void VisionXController::completePhoneRequest(uint16_t requestId, PhoneStatusCode code,
                                             uint32_t sequence, uint32_t sizeBytes) {
  if (m_.phone.completeAction(requestId, code, sequence, sizeBytes) != PhoneResult::QueueFull) {
    return;
  }
  completionPending_ = true;
  completionId_ = requestId;
  completionCode_ = code;
  completionSequence_ = sequence;
  completionSize_ = sizeBytes;
}

// PhoneLink lends one response; CommunicationManager borrows it until its
// outgoing state leaves Sending; only then is it released. Without a ready
// transport nothing is lent, so responses stay queued (never faked as sent).
void VisionXController::pumpOutgoing(uint32_t nowMs) {
  const CommStatus comm = m_.comm.status();
  if (responseLent_) {
    if (comm.outgoingState != CommOutgoingState::Sending) {
      m_.phone.releaseOutgoing();  // Sent (handed over, not delivered) or Failed
      responseLent_ = false;
    }
    return;
  }
  if (!comm.transportAttached || !comm.transportReady || !m_.phone.hasOutgoing() ||
      comm.outgoingState == CommOutgoingState::Sending) {
    return;
  }
  PhoneOutgoing out;
  if (m_.phone.lendOutgoing(out) != PhoneResult::Ok) {
    return;
  }
  const CommResult sent = m_.comm.send(out.type, out.data, out.length, nowMs);
  if (sent == CommResult::Ok) {
    responseLent_ = true;
  } else if (sent == CommResult::Busy || sent == CommResult::NoTransport ||
             sent == CommResult::TransportNotReady) {
    m_.phone.retryOutgoingLater();  // temporary: stays at the front
  } else {
    m_.phone.releaseOutgoing();  // permanent refusal for this response (e.g. FrameTooLarge)
    saturatingIncrement(responsesDropped_);
    report(ErrorSource::Communication, ErrorSeverity::Warning, ErrorEvent::ResponseDropped,
           static_cast<uint16_t>(sent), out.type);
  }
}

// Base status screen; showStatus() only when something shown changed.
void VisionXController::refreshDisplay() {
  const OperatingState state = m_.states.state();
  const NetworkStatus network = m_.network.status(nowMs_);
  const StorageState storageState = m_.storage.status().state;

  StatusView view;
  view.camera = cameraAvailability(m_.camera.status().state);
  if (storageState == StorageState::Ready) {
    view.storage = DisplayAvailability::Ready;
  } else if (storageState == StorageState::MediaError) {
    view.storage = DisplayAvailability::Failed;
  } else {
    view.storage = (storageInitResult_ != StorageResult::Ok) ? DisplayAvailability::Unavailable
                                                             : DisplayAvailability::Unknown;
  }
  // Link: the Wi-Fi connection the dashboard uses (Off when nothing is saved).
  if (network.savedCount == 0) {
    view.link = DisplayLinkState::Off;
  } else {
    view.link = network.connected ? DisplayLinkState::Connected : DisplayLinkState::Connecting;
  }
  // Note: the state, and the address to open while Idle and connected.
  char note[kDisplayLineLength + 1];
  if (network.connected && state == OperatingState::Idle) {
    snprintf(note, sizeof(note), "%s %s", StateMachine::stateName(state), network.ipv4);
  } else {
    snprintf(note, sizeof(note), "%s", StateMachine::stateName(state));
  }
  view.note = note;

  if (viewValid_ && state == lastViewState_ && view.camera == lastView_.camera &&
      view.storage == lastView_.storage && view.link == lastView_.link &&
      strcmp(note, lastNote_) == 0) {
    return;
  }
  m_.display.showStatus(view);  // copies the note
  lastView_ = view;
  lastView_.note = nullptr;  // `note` is local; lastNote_ keeps the text
  memcpy(lastNote_, note, sizeof(lastNote_));
  lastViewState_ = state;
  viewValid_ = true;
}

// ---- Video recording ----
// The state machine allows it only from Idle. The camera switches to QVGA,
// StorageManager writes the AVI incrementally, one frame per
// kVideoFrameIntervalMs in update() (captureJpeg() blocks for about one
// frame time), and the camera returns to VGA at the end in every case.
ApiStatus VisionXController::startRecording(uint32_t durationMs, ApiEventSource source) {
  const OperatingState state = m_.states.state();
  if (state == OperatingState::Fault) {
    return ApiStatus::Fault;
  }
  if (state != OperatingState::Idle || captureRanThisUpdate_) {
    return ApiStatus::Busy;
  }
  if (!m_.storage.isReady()) {
    return ApiStatus::NotReady;
  }
  const StorageStatus storage = m_.storage.status();
  if (storage.capacityKnown && storage.freeBytes < StorageManager::kMinFreeForVideo) {
    return ApiStatus::StorageFull;  // checked before the camera is switched
  }
  if (!submit(SystemEvent::RecordRequested)) {
    transitionRefused(SystemEvent::RecordRequested, lastTransition_);
    return ApiStatus::Busy;
  }
  const CameraError camera = m_.camera.setResolution(CameraResolution::Qvga);
  if (camera != CameraError::None) {
    failRecording(0, static_cast<uint8_t>(camera));
    return ApiStatus::CaptureFailed;
  }
  const StorageResult opened = m_.storage.beginVideo(config::kVideoWidth, config::kVideoHeight,
                                                      captureTimeMs());
  if (opened != StorageResult::Ok) {
    failRecording(1, static_cast<uint8_t>(opened));
    return storageApiStatus(opened);  // e.g. SequenceExhausted = StorageFull, as for photos
  }
  recordStartMs_ = nowMs_;
  recordDurationMs_ = durationMs;
  recordNextFrameMs_ = nowMs_;
  recordStopRequested_ = false;
  recordCameraFailures_ = 0;
  recordSource_ = source;
  captureRanThisUpdate_ = true;  // the camera is taken for this update
  showRecordingIndicator(nowMs_, true);
  m_.console.log("Recording started (%lu ms, from %s)", static_cast<unsigned long>(durationMs),
                 apiEventSourceName(source));
  postEvent(ApiEventType::VideoStarted, source, static_cast<int32_t>(durationMs), 0, 0, "");
  return ApiStatus::Ok;
}

void VisionXController::serviceRecording(uint32_t nowMs) {
  if (m_.states.state() != OperatingState::Recording) {
    return;
  }
  captureRanThisUpdate_ = true;  // no photo capture while recording
  const uint32_t elapsed = nowMs - recordStartMs_;
  if (recordStopRequested_ || elapsed >= recordDurationMs_ ||
      m_.storage.status().recordingFrames >= StorageManager::kMaxVideoFrames) {
    finishRecording(nowMs);
    return;
  }
  if (!recordStopRequested_) {
    showRecordingIndicator(nowMs, false);
  }
  if (!timeReached(nowMs, recordNextFrameMs_)) {
    return;
  }
  recordNextFrameMs_ += config::kVideoFrameIntervalMs;
  if (timeReached(nowMs, recordNextFrameMs_)) {
    recordNextFrameMs_ = nowMs + config::kVideoFrameIntervalMs;  // behind: do not catch up
  }
  const CameraError camera = m_.camera.captureJpeg();
  if (camera != CameraError::None) {
    if (++recordCameraFailures_ >= 3) {
      failRecording(0, static_cast<uint8_t>(camera));
    }
    return;
  }
  recordCameraFailures_ = 0;
  const CameraFrame frame = m_.camera.frame();
  StorageResult appended = StorageResult::Ok;
  // The first frame after the size change can still be VGA: skip it.
  if (frame.width == config::kVideoWidth && frame.height == config::kVideoHeight) {
    appended = m_.storage.appendVideoFrame(frame.data, frame.length);
  }
  m_.camera.releaseFrame();
  if (appended == StorageResult::LimitReached) {
    finishRecording(nowMs);
  } else if (appended != StorageResult::Ok && appended != StorageResult::NotJpeg) {
    failRecording(1, static_cast<uint8_t>(appended));
  }
}

void VisionXController::finishRecording(uint32_t nowMs) {
  StorageVideoInfo saved;
  const StorageResult result = m_.storage.finishVideo(nowMs - recordStartMs_, &saved);
  if (result != StorageResult::Ok) {
    failRecording(1, static_cast<uint8_t>(result));
    return;
  }
  // The video is saved whatever happens to the camera now; a failed return
  // to photo size is reported on its own (restorePhotoResolution).
  const bool cameraRestored = restorePhotoResolution();
  lastVideoSequence_ = saved.sequence;
  recordStopRequested_ = false;
  if (!submit(SystemEvent::RecordCompleted)) {
    transitionRefused(SystemEvent::RecordCompleted, lastTransition_);
    enterFault(FaultReason::StateMismatch);
  }
  char text[kDisplayLineLength * 2 + 2];
  snprintf(text, sizeof(text), cameraRestored ? "Video saved\n%s" : "Video saved\n%s\nCamera error",
           saved.name);
  m_.display.showMessage(text, kSavedMessageMs);
  m_.console.log("Saved %s: %lu frames, %lu ms, %lu bytes", saved.name,
                 static_cast<unsigned long>(saved.frames), static_cast<unsigned long>(saved.durationMs),
                 static_cast<unsigned long>(saved.sizeBytes));
  ApiEvent e;
  memset(&e, 0, sizeof(e));
  e.type = ApiEventType::VideoComplete;
  e.source = recordSource_;
  e.timeMs = nowMs_;
  e.value0 = static_cast<int32_t>(saved.sequence);
  e.value1 = static_cast<int32_t>(saved.sizeBytes);
  e.value2 = static_cast<int32_t>(saved.durationMs);
  e.value3 = static_cast<int32_t>(saved.frames);
  memcpy(e.text, saved.name, sizeof(saved.name));
  e.media = saved.meta;
  m_.api.postEvent(e);
}

// Back to photo size after a recording. A failure leaves the camera in
// ModeError (reported as camera.state, refuses captures): it is recorded and
// logged here, and captureFreshPhoto() tries again before the next photo.
bool VisionXController::restorePhotoResolution() {
  const CameraError error = m_.camera.setResolution(CameraResolution::Vga);
  if (error == CameraError::None) {
    return true;
  }
  report(ErrorSource::Camera, ErrorSeverity::Error, ErrorEvent::InitFailed,
         static_cast<uint16_t>(error));
  m_.console.log("Camera could not return to photo size (%s); photos are refused until it does",
                 cameraErrorName(error));
  return false;
}

// stage 0: camera (code CameraError), 1: storage (code StorageResult). No
// video file exists afterwards.
void VisionXController::failRecording(uint8_t stage, uint8_t code) {
  recordStopRequested_ = false;
  m_.storage.abortVideo();
  m_.camera.releaseFrame();  // NoFrame when none is held
  restorePhotoResolution();  // reported separately; photos stay refused while it fails
  if (!submit(SystemEvent::RecordFailed)) {
    transitionRefused(SystemEvent::RecordFailed, lastTransition_);
    enterFault(FaultReason::StateMismatch);
  }
  m_.console.log("Recording failed (%s: %s)", stage == 0 ? "camera" : "storage",
                 stage == 0 ? cameraErrorName(static_cast<CameraError>(code))
                            : storageResultName(static_cast<StorageResult>(code)));
  postEvent(ApiEventType::VideoFailed, recordSource_, stage, 0, code, "");
  if (stage == 1) {
    postEvent(ApiEventType::StorageError, recordSource_, 0, 0, code, "");
  }
  if (m_.storage.status().state == StorageState::MediaError) {
    lastSaveResult_ = StorageResult::MediaError;
    enterFault(FaultReason::StorageMedia);
  } else {
    m_.display.showMessage("Recording failed\nVideo not saved", kSavedMessageMs);
  }
}

// "REC 0:12" and how to stop, redrawn once per kRecordIndicatorMs (an OLED
// redraw takes I2C time from the frame loop, so not more often).
void VisionXController::showRecordingIndicator(uint32_t nowMs, bool force) {
  if (!force && static_cast<uint32_t>(nowMs - recordIndicatorMs_) < kRecordIndicatorMs) {
    return;
  }
  recordIndicatorMs_ = nowMs;
  const uint32_t seconds = (m_.states.state() == OperatingState::Recording)
                               ? static_cast<uint32_t>(nowMs - recordStartMs_) / 1000
                               : 0;
  char text[kDisplayLineLength * 3 + 3];
  snprintf(text, sizeof(text), "REC  %lu:%02lu\nRecording video\nHold 1 s to stop",
           static_cast<unsigned long>(seconds / 60), static_cast<unsigned long>(seconds % 60));
  m_.display.showMessage(text, 0);
}

// One network step; connection changes are logged, shown briefly and sent
// to the dashboard. The HTTP server starts after the first connection and
// keeps running across reconnects (it listens on every address).
void VisionXController::handleNetwork(uint32_t nowMs) {
  const NetworkEvent event = m_.network.update(nowMs);
  if (event.setupChanged) {
    onSetupChanged(nowMs);
  }
  if (event.type == NetworkEventType::None) {
    return;
  }
  if (event.type == NetworkEventType::Connected) {
    const NetworkStatus network = m_.network.status(nowMs);
    m_.console.log("Wi-Fi connected to \"%s\": %s, %d dBm", event.ssid, network.ipv4,
                   network.rssiDbm);
    if (!httpStarted_) {
      httpStarted_ = m_.http.begin(config::kHttpPort);
      if (httpStarted_) {
        m_.console.log("HTTP API: http://%s/ and http://%s.local/", network.ipv4,
                       config::kMdnsHostname);
      } else {
        m_.console.log("HTTP server could not start; retried on the next connection");
        report(ErrorSource::Controller, ErrorSeverity::Warning, ErrorEvent::InitFailed, 0);
      }
    }
    // "WiFi <ssid>" wraps over the first lines; the address follows on its own line.
    char text[64];
    snprintf(text, sizeof(text), "WiFi %s\n%s", event.ssid, network.ipv4);
    m_.display.showMessage(text, kNetworkMessageMs);  // refused while the error screen is up
    postEvent(ApiEventType::WifiConnected, ApiEventSource::Device, 0, 0, 0, event.ssid);
  } else if (event.type == NetworkEventType::Disconnected) {
    m_.console.log("Wi-Fi connection to \"%s\" lost; retrying", event.ssid);
    postEvent(ApiEventType::WifiDisconnected, ApiEventSource::Device, 0, 0, 0, event.ssid);
  } else if (event.type == NetworkEventType::ConnectFailed) {
    m_.console.log("Could not join \"%s\"", event.ssid);
  }
}

// The setup access point came up or went down. Its name and passphrase go
// to the OLED and the USB console only (local, physical access).
void VisionXController::onSetupChanged(uint32_t nowMs) {
  const SetupInfo setup = m_.network.setupInfo(nowMs);
  if (setup.phase == SetupPhase::Active) {
    if (!httpStarted_) {
      httpStarted_ = m_.http.begin(config::kHttpPort);
    }
    char text[96];
    snprintf(text, sizeof(text), "Wi-Fi setup\n%s\nPass %s\n192.168.4.1/setup", setup.ssid,
             setup.passphrase);
    m_.display.showText(text, 0);  // until setup ends
    secureZero(text, sizeof(text));
    // The password is shown on the OLED only: never in the log.
    m_.console.log("Setup network \"%s\" is open (WPA2; password on the display). Join it and "
                   "open http://192.168.4.1/setup",
                   setup.ssid);
    return;
  }
  m_.display.clearMessage();
  m_.console.log("Setup network closed; joining saved networks");
}

// At most one HTTP request per update. A dashboard capture follows exactly
// the same StateMachine flow as a touch or encoder capture, and counts as
// this update's one capture (it waits while another capture ran).
void VisionXController::serviceApiRequest() {
  ApiRequest* request = m_.api.takeRequest(!captureRanThisUpdate_);
  if (request != nullptr && request->type == ApiRequestType::StartVideo && captureRanThisUpdate_) {
    // takeRequest() only holds back photo captures; a recording also needs the camera.
    ApiResponse busy;
    memset(&busy, 0, sizeof(busy));
    busy.status = ApiStatus::Busy;
    m_.api.complete(busy);
    return;
  }
  if (request == nullptr) {
    return;
  }
  ApiResponse r;
  memset(&r, 0, sizeof(r));
  r.status = ApiStatus::Ok;

  switch (request->type) {
    case ApiRequestType::ListPhotos: {
      size_t capacity = (request->buffer != nullptr) ? request->capacity / sizeof(StorageImageInfo)
                                                     : 0;
      if (request->arg1 < capacity) {
        capacity = request->arg1;
      }
      size_t count = 0;
      bool more = false;
      // option = after mode (protocol v2): oldest first above arg2.
      const StorageResult result =
          request->option
              ? m_.storage.listImages(request->arg2, static_cast<StorageImageInfo*>(request->buffer),
                                      capacity, count, more)
              : m_.storage.listImagesBefore(request->arg0,
                                            static_cast<StorageImageInfo*>(request->buffer),
                                            capacity, count, more);
      r.status = storageApiStatus(result);
      r.code = static_cast<uint8_t>(result);
      if (result == StorageResult::Ok) {
        const StorageStatus storage = m_.storage.status();
        r.value0 = static_cast<uint32_t>(count);
        r.value1 = storage.imageCountKnown ? storage.imageCount : static_cast<uint32_t>(count);
        r.value2 = more ? 1 : 0;
      }
      break;
    }

    case ApiRequestType::ReadPhotoChunk: {
      size_t bytesRead = 0;
      uint32_t fileSize = 0;
      const StorageResult result = m_.storage.readImageChunk(
          request->arg0, request->arg1, static_cast<uint8_t*>(request->buffer), request->capacity,
          bytesRead, fileSize);
      r.status = storageApiStatus(result);
      r.code = static_cast<uint8_t>(result);
      r.value0 = static_cast<uint32_t>(bytesRead);
      r.value1 = fileSize;
      break;
    }

    case ApiRequestType::Capture: {
      const OperatingState state = m_.states.state();
      if (state == OperatingState::Fault) {
        r.status = ApiStatus::Fault;
        break;
      }
      if (state != OperatingState::Idle) {
        r.status = ApiStatus::Busy;
        break;
      }
      StorageImageInfo saved;
      switch (runCapture(saved, ApiEventSource::Dashboard)) {
        case CaptureOutcome::Saved:
          r.value0 = saved.sequence;
          r.value1 = saved.sizeBytes;
          memcpy(r.name, saved.name, sizeof(r.name));
          r.media = saved.meta;
          break;
        case CaptureOutcome::Rejected:
          r.status = (m_.states.state() == OperatingState::Fault) ? ApiStatus::Fault
                                                                   : ApiStatus::Busy;
          break;
        case CaptureOutcome::CaptureFailed:
          r.status = ApiStatus::CaptureFailed;
          r.code = static_cast<uint8_t>(lastCaptureError_);
          break;
        case CaptureOutcome::SaveFailed:
          r.code = static_cast<uint8_t>(lastSaveResult_);
          if (lastSaveResult_ == StorageResult::InsufficientSpace ||
              lastSaveResult_ == StorageResult::SequenceExhausted) {
            r.status = ApiStatus::StorageFull;
          } else if (lastSaveResult_ == StorageResult::MediaError) {
            r.status = ApiStatus::MediaError;
          } else if (lastSaveResult_ == StorageResult::NotReady) {
            r.status = ApiStatus::NotReady;
          } else {
            r.status = ApiStatus::SaveFailed;
          }
          break;
      }
      break;
    }

    case ApiRequestType::ShowText: {
      // The companion's answer to the request in flight (its requestId), or
      // any answer window: a new long press may send a request again.
      if (request->paging.answerId != 0) {
        endAnalyzeWait("answer arrived");
      } else if (request->requestId != 0 && request->requestId == analyzeRequests_) {
        endAnalyzeWait("companion replied");
      }
      const ViewResult result =
          (request->paging.answerId != 0)
              ? m_.display.showTextWindow(request->text, request->arg0, request->paging)
              : m_.display.showText(request->text, request->arg0);
      if (request->paging.answerId != 0) {
        pageRequestSent_ = false;  // the window asked for (or a new answer) arrived
      }
      if (result == ViewResult::ErrorScreenActive) {
        r.status = ApiStatus::NotAllowed;
        break;
      }
      if (result == ViewResult::InvalidArgument) {
        r.status = ApiStatus::InvalidArgument;
        break;
      }
      r.value0 = m_.display.textPageCount();
      r.value1 = (result == ViewResult::Truncated) ? 1 : 0;
      m_.console.log("Display text from the dashboard: %u bytes, %lu page(s)",
                     static_cast<unsigned>(strlen(request->text)),
                     static_cast<unsigned long>(r.value0));
      postEvent(ApiEventType::DisplayUpdate, ApiEventSource::Dashboard,
                static_cast<int32_t>(r.value0), 0, 0, request->text);
      break;
    }

    case ApiRequestType::ShowBitmap: {
      if (request->buffer == nullptr || request->arg1 == 0 ||
          request->capacity < request->arg1 * kDisplayBitmapBytes) {
        r.status = ApiStatus::InvalidArgument;
        break;
      }
      const ViewResult result = m_.display.showBitmapPages(
          static_cast<const uint8_t*>(request->buffer), request->arg1, request->arg0);
      if (result == ViewResult::ErrorScreenActive) {
        r.status = ApiStatus::NotAllowed;
        break;
      }
      if (result == ViewResult::InvalidArgument) {
        r.status = ApiStatus::InvalidArgument;
        break;
      }
      r.value0 = m_.display.textPageCount();
      r.value1 = (result == ViewResult::Truncated) ? 1 : 0;
      m_.console.log("Display image from the dashboard: %lu page(s)",
                     static_cast<unsigned long>(r.value0));
      postEvent(ApiEventType::DisplayUpdate, ApiEventSource::Dashboard,
                static_cast<int32_t>(r.value0), 0, 0, "[image]");
      break;
    }

    case ApiRequestType::ClearText:
      if (request->requestId != 0 && request->requestId == analyzeRequests_) {
        endAnalyzeWait("companion replied");
      }
      m_.display.clearMessage();
      postEvent(ApiEventType::DisplayUpdate, ApiEventSource::Dashboard, 0, 1, 0, "");
      break;

    case ApiRequestType::SetNetworkMode: {
      if (request->arg0 >= kNetworkModeCount) {
        r.status = ApiStatus::InvalidArgument;
        break;
      }
      const NetworkMode mode = static_cast<NetworkMode>(request->arg0);
      SavedNetwork saved;
      if (mode == NetworkMode::Manual &&
          (request->arg1 >= NetworkStore::kMaxNetworks ||
           !m_.network.store().get(static_cast<uint8_t>(request->arg1), saved))) {
        r.status = ApiStatus::NotFound;
        break;
      }
      if (!m_.network.setMode(mode, static_cast<int>(request->arg1))) {
        r.status = ApiStatus::InvalidArgument;
        break;
      }
      m_.console.log("Network mode set to %s by the dashboard", networkModeName(mode));
      break;
    }

    case ApiRequestType::StartScan:
      m_.network.requestScan();
      break;

    case ApiRequestType::InternetCheck:
      if (!m_.network.requestInternetCheck()) {
        r.status = ApiStatus::Unavailable;
      }
      break;

    case ApiRequestType::GetNetwork: {
      if (request->buffer == nullptr || request->capacity < sizeof(NetworkInfo)) {
        r.status = ApiStatus::InvalidArgument;
        break;
      }
      NetworkInfo& info = *static_cast<NetworkInfo*>(request->buffer);
      memset(&info, 0, sizeof(info));
      const NetworkStatus network = m_.network.status(nowMs_);
      info.mode = network.mode;
      info.manualSlot = network.manualSlot;
      for (uint8_t slot = 0; slot < NetworkStore::kMaxNetworks; ++slot) {
        if (m_.network.store().get(slot, info.saved[info.savedCount])) {
          info.savedQuality[info.savedCount] = m_.network.quality(slot);
          info.savedScored[info.savedCount] =
              m_.network.lastScore(slot, info.savedScore[info.savedCount]);
          ++info.savedCount;
        }
      }
      info.scanCount = static_cast<uint8_t>(
          m_.network.lastScan(info.scan, NetworkSupervisor::kMaxScanEntries));
      info.scanId = m_.network.lastScanId();
      break;
    }

    case ApiRequestType::StartVideo:
      r.status = startRecording(request->arg0, ApiEventSource::Dashboard);
      r.value0 = request->arg0;
      break;

    case ApiRequestType::StopVideo:
      if (m_.states.state() == OperatingState::Recording) {
        if (!recordStopRequested_) {
          recordStopRequested_ = true;  // finalized by the next update
          m_.display.showMessage("Saving video...", 0);
          postEvent(ApiEventType::VideoStopping, ApiEventSource::Dashboard,
                    static_cast<int32_t>(nowMs_ - recordStartMs_), 0, 0, "");
        }
      } else {
        r.status = ApiStatus::NotAllowed;
      }
      break;

    case ApiRequestType::ListVideos: {
      size_t capacity = (request->buffer != nullptr) ? request->capacity / sizeof(StorageVideoInfo)
                                                     : 0;
      if (request->arg1 < capacity) {
        capacity = request->arg1;
      }
      size_t count = 0;
      bool more = false;
      const StorageResult result =
          request->option
              ? m_.storage.listVideosAfter(request->arg2,
                                           static_cast<StorageVideoInfo*>(request->buffer), capacity,
                                           count, more)
              : m_.storage.listVideosBefore(request->arg0,
                                            static_cast<StorageVideoInfo*>(request->buffer),
                                            capacity, count, more);
      r.status = storageApiStatus(result);
      r.code = static_cast<uint8_t>(result);
      if (result == StorageResult::Ok) {
        const StorageStatus storage = m_.storage.status();
        r.value0 = static_cast<uint32_t>(count);
        r.value1 = storage.videoCountKnown ? storage.videoCount : static_cast<uint32_t>(count);
        r.value2 = more ? 1 : 0;
      }
      break;
    }

    case ApiRequestType::ReadVideoChunk: {
      size_t bytesRead = 0;
      uint32_t fileSize = 0;
      const StorageResult result = m_.storage.readVideoChunk(
          request->arg0, request->arg1, static_cast<uint8_t*>(request->buffer), request->capacity,
          bytesRead, fileSize);
      r.status = storageApiStatus(result);
      r.code = static_cast<uint8_t>(result);
      r.value0 = static_cast<uint32_t>(bytesRead);
      r.value1 = fileSize;
      break;
    }

    case ApiRequestType::StartSetup:
      if (!m_.network.startSetup(false, nowMs_)) {
        r.status = ApiStatus::Busy;  // already running
      } else {
        m_.console.log("Setup network requested from the dashboard");
      }
      break;

    case ApiRequestType::SetupState: {
      if (request->buffer == nullptr || request->capacity < sizeof(NetworkInfo)) {
        r.status = ApiStatus::InvalidArgument;
        break;
      }
      m_.network.noteSetupActivity(nowMs_);
      NetworkInfo& info = *static_cast<NetworkInfo*>(request->buffer);
      memset(&info, 0, sizeof(info));
      const NetworkStatus network = m_.network.status(nowMs_);
      info.mode = network.mode;
      info.manualSlot = network.manualSlot;
      for (uint8_t slot = 0; slot < NetworkStore::kMaxNetworks; ++slot) {
        if (m_.network.store().get(slot, info.saved[info.savedCount])) {
          ++info.savedCount;
        }
      }
      info.scanCount = static_cast<uint8_t>(
          m_.network.lastScan(info.scan, NetworkSupervisor::kMaxScanEntries));
      info.scanId = m_.network.lastScanId();
      break;
    }

    case ApiRequestType::SetupAdd: {
      m_.network.noteSetupActivity(nowMs_);
      uint8_t slot = 0;
      const NetworkStoreResult result = m_.network.store().add(
          request->text, request->text + kApiSetupPassOffset, request->arg0 != 0, &slot);
      secureZero(request->text, sizeof(request->text));  // the passphrase is in NVS now
      if (result == NetworkStoreResult::Ok || result == NetworkStoreResult::PersistFailed) {
        r.value0 = slot;
        r.value1 = (result == NetworkStoreResult::PersistFailed) ? 1 : 0;
        m_.console.log("Network saved from the setup page (slot %u)", slot);
      } else if (result == NetworkStoreResult::Full) {
        r.status = ApiStatus::StorageFull;
      } else {
        r.status = ApiStatus::InvalidArgument;
      }
      break;
    }

    case ApiRequestType::SetupDelete:
      m_.network.noteSetupActivity(nowMs_);
      if (request->arg0 >= NetworkStore::kMaxNetworks ||
          m_.network.store().remove(static_cast<uint8_t>(request->arg0)) ==
              NetworkStoreResult::InvalidSlot) {
        r.status = ApiStatus::NotFound;
      }
      break;

    case ApiRequestType::SetupRescan:
      m_.network.noteSetupActivity(nowMs_);
      m_.network.requestSetupRescan();
      break;

    case ApiRequestType::SetupFinish:
      m_.network.stopSetup(nowMs_);
      break;

    case ApiRequestType::ShowPairingCode: {
      if (m_.states.state() == OperatingState::Recording) {
        r.status = ApiStatus::Busy;
        break;
      }
      const uint32_t sinceShown = nowMs_ - pairShownMs_;  // wrap-safe
      if (pairShown_ && sinceShown < kPairShowIntervalMs) {
        r.status = ApiStatus::RateLimited;
        r.value0 = kPairShowIntervalMs - sinceShown;
        break;
      }
      r.status = showPairingCode();
      if (r.status == ApiStatus::Ok) {
        pairShown_ = true;
        pairShownMs_ = nowMs_;
        r.value0 = kPairingCodeMs;
      }
      break;
    }

    case ApiRequestType::None:
      r.status = ApiStatus::InvalidArgument;
      break;
  }
  m_.api.complete(r);
}

// The values GET /api/status and the console report, copied into ApiBridge
// every kSnapshotIntervalMs (and at once after a capture).
void VisionXController::publishSnapshot(uint32_t nowMs, bool force) {
  if (!force && snapshotValid_ &&
      static_cast<uint32_t>(nowMs - lastSnapshotMs_) < kSnapshotIntervalMs) {
    return;
  }
  DeviceSnapshot& s = snapshot_;
  memset(&s, 0, sizeof(s));
  s.uptimeMs = nowMs;
  memcpy(s.deviceId, deviceId_, sizeof(s.deviceId));
  s.bootId = bootId_;
  s.timeValid = wallClock_ != nullptr && wallClock_->epochMs(s.epochMs);
  if (!s.timeValid) {
    s.epochMs = 0;
  }
  s.state = m_.states.state();
  s.faultText = (s.state == OperatingState::Fault) ? faultText(faultReason_) : "";
  s.camera = m_.camera.status();
  s.storage = m_.storage.status();
  s.display = m_.display.status();
  s.displayAddress = m_.oled.address();
  s.displayPanelFound = s.displayAddress != 0;
  s.displayTextPaged = m_.display.textPaged();
  s.displayBitmapShown = m_.display.bitmapShown();
  s.touch = m_.touch.status();
  s.gestureState = m_.gestures.status().state;
  s.encoderPosition = m_.encoder.position();
  s.encoderPressed = m_.encoder.buttonPressed();
  s.errorStats = m_.errors.stats();
  const size_t count = m_.errors.count();
  const size_t recent = (count < kApiRecentErrors) ? count : kApiRecentErrors;
  for (size_t i = 0; i < recent; ++i) {
    m_.errors.get(count - 1 - i, s.recentErrors[i]);  // newest first
  }
  s.recentErrorCount = static_cast<uint8_t>(recent);
  s.network = m_.network.status(nowMs);
  s.photosSaved = photosSaved_;
  s.captureFailures = captureFailures_;
  s.saveFailures = saveFailures_;
  s.requestsRejected = requestsRejected_;
  s.lastPhotoSequence = lastPhotoSequence_;
  s.lastVideoSequence = lastVideoSequence_;
  if (s.state == OperatingState::Recording) {
    s.recordingElapsedMs = nowMs - recordStartMs_;
    s.recordingDurationMs = recordDurationMs_;
    s.recordingStopping = recordStopRequested_;
  }
  s.displayWindow = m_.display.textWindow();
  s.displayWindowPage = m_.display.textWindowPage();
  s.analyzeInFlight = analyzeInFlight_;
  s.analyzeRequests = analyzeRequests_;
  s.analyzeIgnored = analyzeIgnored_;
  if (diagnosticsSource_ != nullptr &&
      (!diagnosticsRead_ ||
       static_cast<uint32_t>(nowMs - diagnosticsMs_) >= kDiagnosticsIntervalMs)) {
    SystemDiagnostics fresh;
    memset(&fresh, 0, sizeof(fresh));
    fresh.loopStackFreeBytes = -1;
    fresh.httpStackFreeBytes = -1;
    fresh.bleStackFreeBytes = -1;
    diagnosticsSource_->read(fresh);
    diagnostics_ = fresh;
    diagnosticsRead_ = true;
    diagnosticsMs_ = nowMs;
  }
  s.diagnostics = diagnostics_;
  s.diagnostics.loopMaxMs = loopMaxMs_;
  s.diagnostics.loopStalls = loopStalls_;
  s.diagnostics.loopStallThresholdMs = kLoopStallMs;
  m_.api.publishSnapshot(s);
  lastSnapshotMs_ = nowMs;
  snapshotValid_ = true;
}

// Events go to the dashboard's WebSocket (dropped when none is connected).
void VisionXController::postEvent(ApiEventType type, ApiEventSource source, int32_t value0,
                                  int32_t value1, uint8_t code, const char* text,
                                  const StorageMediaMeta* media) {
  ApiEvent e;
  memset(&e, 0, sizeof(e));
  e.type = type;
  e.source = source;
  e.code = code;
  e.timeMs = nowMs_;
  e.value0 = value0;
  e.value1 = value1;
  if (text != nullptr) {
    size_t n = 0;
    while (n < kApiEventTextLength && text[n] != '\0') {
      ++n;
    }
    memcpy(e.text, text, n);
  }
  if (media != nullptr) {
    e.media = *media;
  }
  m_.api.postEvent(e);
}

// Only values the managers actually report; no battery or link data.
PhoneStatusSnapshot VisionXController::statusSnapshot() const {
  const StorageStatus storage = m_.storage.status();
  PhoneStatusSnapshot s;
  s.state = toPhoneState(m_.states.state());
  s.storageReady = storage.state == StorageState::Ready;
  s.capacityKnown = storage.capacityKnown;
  s.freeBytes = storage.freeBytes;
  s.imageCountKnown = storage.imageCountKnown;
  s.imageCount = storage.imageCount;
  return s;
}

// Diagnostics only: ErrorManager stores the record and never changes what the
// caller does next.
void VisionXController::report(ErrorSource source, ErrorSeverity severity, ErrorEvent event,
                               uint16_t code, uint16_t detail) {
  m_.errors.record(source, severity, event, code, detail, nowMs_);
}

// A refused event the controller's flow requires: counted in
// unexpectedTransitions and recorded once (code: the result, detail: the event).
void VisionXController::transitionRefused(SystemEvent event, TransitionResult result) {
  saturatingIncrement(unexpectedTransitions_);
  report(ErrorSource::StateMachine, ErrorSeverity::Critical, ErrorEvent::TransitionRefused,
         static_cast<uint16_t>(result), static_cast<uint16_t>(event));
}

}  // namespace visionx
