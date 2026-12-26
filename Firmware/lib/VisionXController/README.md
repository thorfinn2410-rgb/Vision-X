# VisionXController (Module 13)

Status: Source-complete and wired into `main.cpp` (Module 15). Compiled into the firmware on 2026-10-27; not host-tested (see below) and not flashed.

The application orchestration layer:
- turns inputs and phone requests into StateMachine events;
- performs the accepted work through the owning manager;
- reports real outcomes back to StateMachine, PhoneLink and the display.

It contains **no** camera, storage, protocol, input or display logic of its own.

| Part | State |
|---|---|
| Source (`VisionXController.h/.cpp`) | Implemented; static source inspection only |
| Compilation | Compiled for `xiao_esp32s3` on 2026-10-27, as part of the firmware: no warnings with `-Wall -Wextra` |
| Host tests | `test/native/test_controller_inputs`: the real controller linked against test doubles of the ESP32-only managers (touch double tap / 1 s hold / single and triple tap, encoder mapping, video, storage failures, answer windows, millis() rollover, recovery) |
| Hardware | **Not performed** |
| Phone path | Wired to CommunicationManager and PhoneLink, but **inactive**: no transport exists |
| Display | Wired to DisplayManager, which has **no OLED backend yet** (its `begin()` reports `NoBackend`) |

## Ownership and lifecycle

The controller **owns no manager**. `main.cpp` constructs every module (architecture rule) and passes references:

```cpp
ControllerModules modules = {display, encoder, touch, gestures, camera, storage, comm, states, phone, errors};
VisionXController controller(modules);
void setup() { controller.begin(millis()); }
void loop()  { controller.update(millis()); }
```

- The referenced objects must outlive the controller, and nothing else may drive them meanwhile.
- The controller owns only its own bookkeeping and the 64-byte CommunicationManager receive buffer (phone→device messages are at most 7 bytes).
- No heap, no tasks, not copyable, single task.

| Call | Behaviour |
|---|---|
| `begin(nowMs)` | Startup, **once**; later calls only return the state. Blocks as long as the managers' own `begin()` calls take (camera init, SD mount). Returns `Idle` or `Fault`. |
| `update(nowMs)` | Every loop. Bounded: one phone message, one gesture, one encoder event, one outgoing response, and **at most one capture** per call. A capture runs synchronously inside it (`captureJpeg()` blocks in the driver; `saveJpeg()` does card I/O). |
| `status()` | Read-only: state, fault reason, every init result, last capture/save results, counters (including `unexpectedTransitions`) |

## Startup

| Step | Module | Failure |
|---|---|---|
| 1 | `display.begin()`, `showStartup("Starting")` | optional; recorded (`NoBackend` today) |
| 2 | `encoder.begin()` | (no result) |
| 3 | `touch.begin()`, then `gestures.begin()` | optional; recorded |
| 4 | `comm.begin(rxBuffer)`, `phone.resetSession()` | no transport attached; **no radio is started** (WiFiManager is not used) |
| 5 | `camera.begin()` and `storage.begin()` (both attempted) | **essential**: either failure gives `FatalError` → `Fault`, shown with the manager's error code |
| 6 | `StartupCompleted` → `Idle` | if refused: `Fault` (`StateMismatch`) |

**Policy (controller, V1 assumption):** camera and storage are essential, because capture → save is the core flow. Display, touch and encoder are optional: a missing one costs only that input or output.

## StateMachine use

Every `handleEvent()` result is checked:
- `submit()` proceeds only on `Accepted`; `Ignored`, `Rejected` and `InvalidEvent` all mean the state did not change.
- `enterFault()` records the fault only when `FatalError` is `Accepted` (any non-Fault state) or `Ignored` (already Fault). Any other result is counted in `unexpectedTransitions` and leaves `faultReason` unchanged, so the status never claims a fault the state machine did not enter.

The events used are only those in Module 10's table:

| Flow | Events |
|---|---|
| startup | `StartupCompleted`, or `FatalError` (Booting → Fault) |
| capture | `CaptureRequested`, then `CaptureCompleted` / `CaptureFailed`, then `SaveCompleted` / `SaveFailed` |
| card error after a failed save | `SaveFailed` (→ Idle), then `FatalError` (Idle → Fault) |
| recovery | `RecoveryRequested` (Fault → Booting), then startup again |
| unexpected refusal of a required event | counted in `unexpectedTransitions`, then `FatalError` (`FaultReason::StateMismatch`) |

**When a manager succeeds but a required transition is refused:**
- If `SaveCompleted` is refused, the photo **is** saved and is reported as saved: phone `Completed` with its sequence and size. The controller also enters Fault. The "Saved" display message is suppressed by the error screen.
- If `CaptureFailed` or `SaveFailed` is refused, the operation is reported as failed and the controller enters Fault.
- If `CaptureCompleted` is refused, the frame is released unsaved, the capture is reported as failed, and the controller enters Fault.

With Module 10's table, none of these refusals can happen in the normal flow; the paths exist so a mismatch can never look like success.

`TransferRequested`/`TransferCompleted`/`TransferFailed` are never submitted, because no transfer can start (see SendPhoto). There is no controller-side state copy; display and phone status read `StateMachine::state()`.

**Failure policy:**
- A capture failure or an ordinary save failure (full card, I/O error) returns to `Idle` with a short display message.
- Only these enter `Fault`:
  - camera or storage startup failure;
  - a save that leaves StorageManager in `MediaError`;
  - an impossible StateMachine refusal.
- **Recovery:** a 1 s touch **hold** (LongPress) or an **encoder long press** (1.5.0; a click no longer recovers) while in `Fault` submits `RecoveryRequested` (a refusal is counted in `unexpectedTransitions`) and reruns startup. `CameraManager::begin()` and `StorageManager::begin()` return at once when already Ready, and StorageManager remounts after `MediaError`.

## Inputs (V1 controls, 2026-12-13)

Touch timing (TouchGesture, values in `config.h`): a tap is a press of at most 250 ms; taps belong to one sequence while each next press starts within 300 ms of the previous release; a hold is a continuous 1 s press.

| Input | Idle | Recording | Fault |
|---|---|---|---|
| touch **single tap** | nothing (reserved for a future wake-up; console log only) | nothing | nothing |
| touch **double tap** | take **one** photo, about 320 ms after the second release (once no third tap can follow): saved and verified by StorageManager; `CAPTURE_COMPLETE`; OLED "Photo saved / IMG_nnnnnn.jpg" | refused and counted, not queued (the indicator is redrawn) | refused and counted |
| touch **triple tap** | nothing (reserved for a future sleep mode; console log only); never a photo | nothing | nothing |
| touch, 4 or more taps | nothing (discarded by TouchGesture) | nothing | nothing |
| touch **1 s hold** (continuous, once per press, while held) | start a video (limit `kTouchRecordingMaxMs` = 30 s); the free space is checked first | stop: `VIDEO_STOPPING`, OLED "Saving video...", then the AVI is finalized, the camera returns to photo mode, `VIDEO_COMPLETE`, OLED "Video saved / VID_nnnnnn.avi" | recovery attempt |
| touch IncompleteHold (press of 251 to 999 ms) | hint "Double tap: photo / Hold 1 s: video" | nothing (it does not stop) | nothing |
| encoder click / double press | nothing (`ENCODER_CLICK` event only) | nothing | nothing (`ENCODER_CLICK` only; 1.5.0) |
| encoder **long press** (800 ms, once per press) | `ANALYZE_MEDIA {photoId, videoId, requestId, bootId}`; OLED "AI request sent"; while that request is in flight, further long presses send nothing and show "Already analysing" (see "Analysis in-flight guard"); without a connected companion, OLED "AI: companion not connected" and no event | same | recovery attempt |
| encoder **rotation** | clockwise (+) shows later pages, anticlockwise earlier ones; past the edge of an answer window, `DISPLAY_PAGE_REQUEST` | same | same |

The states are IDLE -> RECORDING -> FINALIZING -> IDLE. FINALIZING is `Recording` with a stop requested (`recording.stopping` in `GET /api/status`). It lasts until the next `update()` finalizes the file.

This replaces the 1.4.0 touch mapping (single tap = photo, 3 s hold = video). Single and triple tap are reserved for a future wake-up and sleep mode and do nothing in V1. **There is no standby**: the OLED and the camera stay on.

- **No duplicates.**
  - A double tap is one photo. A refused double tap is never queued for later. A triple tap never takes a photo, because a tap sequence is decided only after the gap that follows its last tap.
  - A long press cancels taps still waiting for their gap: tap, tap, 1 s hold starts a video and takes no photo.
  - A 1 s hold is reported once per press. A held press neither restarts nor stops the recording; only a separate second hold stops it.
  - An encoder long press is one request, and every press gets a new `requestId`.
- **Failures are shown, never hidden.**
  - A failed save gives "Save failed" and `CAPTURE_FAILED`.
  - Less than `StorageManager::kMinFreeForVideo` free gives "No video: SD card full". This is checked before the camera switches to video size.
  - A failed finalize gives "Recording failed / Video not saved" and `VIDEO_FAILED`. The camera is restored, and no file is reported.
- **Reboot during a recording.** StorageManager writes the AVI as a temporary file and renames it only after verification. Stale `.tmp` files are removed at mount, so an interrupted recording never appears as a complete video. The SD photos and videos are never deleted by this.
- **Answer windows.** The companion sends long answers pre-wrapped (21 characters per line), in windows of up to 6 pages, with `answerId`, `firstPage`, `totalPages` and `page`.
  - The OLED shows `^ -- N/T -- v` for the position in the **whole** answer.
  - Scrolling past the window asks for the adjacent page (`DISPLAY_PAGE_REQUEST {answerId, page, direction}`). The same page is not asked for again within `kPageRequestRetryMs` (1.5 s).
  - Manual windows do not auto-cycle.
- **Rotation sign.** `QuadratureDecoder` counts `11 -> 01 -> 00 -> 10 -> 11` as +1, the usual KY-040 clockwise. **The physical direction is not verified**; `kReverseDirection` in `EncoderManager.cpp` flips it.
- **Pairing code.** It is still available with `auth show` on the USB console.

Debouncing and gesture timing stay in their modules. A request outside `Idle` is refused by StateMachine and counted (`requestsRejected`). A `CaptureRequested` refused while the state *is* `Idle` breaks Module 10's table: it is counted in `unexpectedTransitions` instead, and the controller enters Fault (`StateMismatch`).

**At most one capture per `update()`.** The order is phone request first, then touch gesture, then encoder event. Once a capture has started in a call:
- the gesture and encoder handlers do not take their next event, which stays queued in its module (TouchGesture holds 8, EncoderManager 16) and is handled on a later call;
- a phone `CapturePhoto` still awaiting a decision stays pending: nothing is accepted, and its request id is unchanged.

## Capture → save

1. `CaptureRequested` must be Accepted. Outside `Idle`, a refusal is an ordinary rejection. In `Idle` it is a state mismatch, and the controller enters Fault. Either way nothing is captured, and an accepted phone request is completed as `Failed`.
2. `camera.captureJpeg()`. If it fails: `CaptureFailed` → Idle; nothing is saved.
3. `CaptureCompleted` → Saving.
4. `storage.saveJpeg(frame.data, frame.length, &saved)`. The frame is borrowed and not copied.
5. `camera.releaseFrame()`, **exactly once**, after the save returned.
6. `Ok`: `SaveCompleted` → Idle, display "Saved IMG_nnnnnn.jpg". Anything else: `SaveFailed` → Idle, or Fault on `MediaError` as above.

Success is reported only after StorageManager returned `Ok`.

## Phone path (CommunicationManager ↔ controller ↔ PhoneLink)

- **Incoming** (one per update): `comm.hasMessage()`, then `phone.handleMessage(type, data, length)`, then `comm.releaseMessage()`. On `QueueFull` the message is kept and offered again next update.
- **Requests** (PhoneLink has at most one pending):

  | Command | Handling |
  |---|---|
  | `GetStatus` | `reportStatus` with a snapshot of real values only: StateMachine state; StorageManager ready, capacity and image count with their *known* flags. No battery or link fields |
  | `CapturePhoto` | `states.check(CaptureRequested)`. If refused: reject with `Busy` (another operation) or `NotAllowed` (Booting/Fault), counted in `requestsRejected`. A refusal while the state is `Idle` is a state mismatch, not a busy device: reject with `NotAllowed`, and once that reply is queued, count it in `unexpectedTransitions` and enter Fault (`StateMismatch`). If acceptable: `acceptAction` first (only when it fits; otherwise it is decided again next update, and nothing has started), then the capture flow above, then `completeAction(Completed, saved sequence, size)` or `Failed` |
  | `SendPhoto` | **rejected with `Unavailable`**: StorageManager has no file-read API, so no transfer can start. Not `NotFound`, because existence is not checked; no `Transferring` state, no completion |

- **Terminal responses:** every accepted request gets one. If PhoneLink's queue is full, the outcome is kept (`phoneCompletionPending`) and delivered first on later updates; no new request is decided meanwhile.
- **Outgoing:** only when CommunicationManager reports an attached and ready transport, and no outgoing transfer is `Sending`:
  1. `phone.lendOutgoing()`;
  2. `comm.send(type, data, length)`;
  3. on `Ok`, the response stays lent while CommunicationManager borrows it, and is released once its outgoing state leaves `Sending` (Sent means handed over, not delivered);
  4. on `Busy`/`NoTransport`/`TransportNotReady`, `retryOutgoingLater()`;
  5. on any other refusal, it is released and counted in `responsesDropped`.

  Without a transport nothing is lent, so responses stay queued and nothing is ever reported as sent.
- **Link changes:** any change of transport readiness, and any change of `CommStatus::linkChanges` (a link CommunicationManager saw end, including a reconnect between two updates), calls `phone.resetSession()`, so a new link needs a new Hello.

## Display

- **Status screen:** camera (Ready/Failed/Unknown), storage (Ready/Failed/Unavailable/Unknown), link (Off/Connecting/Connected) and the StateMachine state name. `showStatus()` is called only when one of these changes, and `display.update()` runs every loop.
- **Messages:** "Saved …", "Capture failed", "Save failed".
- **Fault:** `showError(reason, manager error code)`. The code is the failing manager's own enum value; there is no new error-code space.
- **Fault priority** comes from DisplayManager itself:
  - The error screen stays up until `clearError()` or `clear()`.
  - `showMessage()` is refused with `ErrorScreenActive` while the error screen is up, so a "Saved …" or "Capture failed" message issued after `enterFault()` is not shown.
  - `showStatus()` only replaces the base screen under the error, because the visible screen is decided in the order error, message, base.
  - The controller calls `clearError()` in one place only: recovery, after `RecoveryRequested` was Accepted.
- **After recovery:** `clearError()` then `showStartup("Restarting")`. The status-view cache is invalidated, so the next refresh redraws the status screen even when nothing shown in it changed. If the restart faults again, a new error screen is shown.

## Error reporting (ErrorManager, Module 14)

The controller reports a failure to ErrorManager where its outcome is known. Reporting never changes what happens next: same transitions, results, counters, frame release, phone replies and display. A record is not a Fault; `status()` and `faultReason` are unchanged. Timestamp: the `nowMs` of the current `begin()`/`update()` call.

| Where | Source / event | Severity | `code` / `detail` |
|---|---|---|---|
| `begin()`: display, touch, gesture `begin()` failed | Display / Touch / Gesture, `InitFailed` | Warning (optional) | their error enum |
| `begin()`: `comm.begin()` not `Ok` | Communication, `InitFailed` | Error | `CommResult` |
| startup and recovery: camera / storage `begin()` failed (both recorded) | Camera / Storage, `InitFailed` | Critical (enters Fault) | `CameraError` / `StorageResult` |
| `captureJpeg()` failed | Camera, `CaptureFailed` | Error | `CameraError` |
| `saveJpeg()` failed | Storage, `SaveFailed` | Critical if StorageManager is in `MediaError`, else Error | `StorageResult` |
| a required event refused (including `FatalError`, `RecoveryRequested`, and `CaptureRequested` in `Idle`) | StateMachine, `TransitionRefused` | Critical | `TransitionResult` / `SystemEvent` |
| a phone response permanently refused by `comm.send()` | Communication, `ResponseDropped` | Warning | `CommResult` / message type |

Not reported, because they are expected and not failures:
- requests refused because the device is busy, booting or in Fault (`requestsRejected`);
- PhoneLink `QueueFull` backpressure;
- temporary send refusals (`Busy`, `NoTransport`, `TransportNotReady`);
- link changes;
- `SendPhoto` refused with `Unavailable` (a known limitation).

## Analysis in-flight guard (1.5.0)

One AI analysis at a time. After `ANALYZE_MEDIA` is posted, `analyzeInFlight` is set and every further encoder long press is ignored: no event, OLED "Already analysing" for 2.5 s, counted in `analyzeIgnored` (`analysis.ignoredWhileInFlight` in `GET /api/status`). The guard ends at the first of:

| Rule | Trigger |
|---|---|
| (a) answer | `POST /api/display` (or the BLE `display` op) whose optional `requestId` equals the request in flight (text or clear), **or** any answer window (`answerId != 0`), whatever its `requestId` |
| (b) disconnect | no companion is connected any more: no WebSocket **and** no authenticated Bluetooth client. Both receive `ANALYZE_MEDIA` and both can answer, so the guard waits while either is connected. OLED "AI: companion disconnected" |
| (c) timeout | `config::kAnalyzeTimeoutMs` (120 s) after the request was sent; the "AI request sent" note expires at the same time |

A `POST /api/display` with a different or no `requestId` and no answer window does not end it. Rotation never sends an analysis request. `bootId` is a 32-bit random value drawn once at boot with `esp_random()` in `main.cpp` (`setBootId()`); `deviceId + bootId + requestId` names one request even across reboots (`requestId` restarts at 1 every boot). Host tests: `test_controller_inputs` (`test_long_press_is_ignored_while_analysis_is_in_flight`, `test_guard_clears_*`, `test_guard_expires_after_120_s`, `test_analyze_request_carries_the_boot_id`).

## Pairing code on request (1.5.0)

`POST /api/pair/show` (public) queues `ApiRequestType::ShowPairingCode`; the controller handles it in the main loop:

- `Recording` → `Busy` (409); the code would hide the recording indicator.
- Shown successfully less than `kPairShowIntervalMs` (15 s) ago → `RateLimited` (429) with the remaining milliseconds in `value0` (HttpApi turns it into `Retry-After`).
- No code exists yet (`HttpApi::pairingCode()` false) → `Unavailable` (503 `NotPaired`); OLED "No pairing code yet".
- Error screen up (Fault) → `NotAllowed`.
- Otherwise the code is drawn on the OLED for `kPairingCodeMs` (60 s), `Ok` with `value0 = 60000`. The code goes to the display only: never into a reply, an event or the log, and the local copy is wiped after drawing.

## Loop diagnostics and the watchdog decision (1.5.0)

- `update()` measures the time since the previous `update()` (one main-loop iteration, everything `loop()` runs): the longest is `loopMaxMs`, and iterations longer than `kLoopStallMs` (200 ms) are counted in `loopStalls`. `begin()`'s blocking startup is not counted.
- `setDiagnosticsSource(IDiagnosticsSource*)`: `main.cpp` passes `EspDiagnostics` (internal heap free / minimum free / largest free block, free PSRAM, stack high-water marks of the loop task, the HTTP server task `httpd` and the BLE worker `vx_ble`, in bytes; `-1` when a task is not running). Read from the main loop at most once a second. All of it appears under `diagnostics` in `GET /api/status`.
- **Task watchdog: not enabled for the loop task.** Arduino-ESP32 2.0.17's `enableLoopWDT()` would subscribe `loopTask` to the ESP-IDF task watchdog, which the prebuilt sdkconfig sets to 5 s with panic-reset (`CONFIG_ESP_TASK_WDT_TIMEOUT_S=5`, `CONFIG_ESP_TASK_WDT_PANIC=y`, idle task of CPU 0 watched). Raising the timeout with `esp_task_wdt_init()` changes it for every watched task, including that idle check. Legitimate blocking in `loop()` has no proven upper bound below 5 s, or any fixed value: the microSD directory scans grow with the number of files (`StorageManager` mount on startup and recovery, every photo or video list request), FAT free-space computation, card write latency on a photo save or a video finalize, and camera / card re-init on Fault recovery. A false trigger would reset the glasses, in the middle of a recording at worst. `loopMaxMs` and `loopStalls` are the measurement to make on the hardware first; a watchdog can be reconsidered once the worst case is known and bounded. `diagnostics.loopWatchdog` reports `false`.

A refused transition that is followed by a refused `FatalError` gives two records, one per refusal, matching `unexpectedTransitions`.

## Limitations and open points

1. **SendPhoto is unavailable** until StorageManager gets a file-read API, which needs a separately approved Module 8 change. The PhoneLink side is ready.
2. **No transport:** BLE vs Wi-Fi is undecided, so the phone path is wired but idle, and WiFiManager is not started.
3. **Reconnects:** the PhoneLink session is reset on any readiness change and whenever `CommStatus::linkChanges` changes, which also catches a reconnect between two updates that leaves readiness looking unchanged. CommunicationManager discards a completed message from the old link at the same moment, so an old Hello or command never reaches the new session. Both depend on the future transport adapter reporting a new `linkGeneration()` for every connection and never delivering old-connection data after that, as `ICommTransport` requires.
4. **No OLED backend** yet: display calls are made, but nothing is drawn.
5. **BatteryManager is deferred**: no battery logic and no battery data.
6. **ErrorManager only records.** Nothing reads or prints its history yet; `main.cpp` does not, so it is left to a later step.
7. The UI mapping and the "camera and storage essential" policy are V1 assumptions.
8. A capture blocks `update()` for its duration (sensor frame time plus SD write); not measured. `loopMaxMs` / `loopStalls` (1.5.0) will show it on the board.

Pending: host tests (need host seams for the camera and storage managers); hardware tests.

## Changes in 1.1.0-dev (2026-10-30)

- `ControllerModules` adds `oled`, `network`, `api`, `http`, `console`.
- Startup: console and ApiBridge first; saved networks loaded (the radio starts in the first `update()`); results logged.
- `update()` order: console, network step, inputs, phone, **one ApiBridge request**, gesture, encoder, outgoing, display, snapshot (every 250 ms, at once after a capture).
- HTTP API started after the first Wi-Fi connection; kept across reconnects.
- Dashboard capture: exactly the same `runCapture()` flow; refused with Busy/Fault outside Idle; one capture per update.
- Events for the dashboard: Wi-Fi up/down, capture complete/failed, storage error, display update, encoder rotation/click/long press, ANALYZE_MEDIA.
- **Input mapping changed:** encoder **click** (release within 800 ms) = photo (Fault: recovery) — the photo is now taken on release, not on press; encoder **long press** (800 ms, while held) = recovery in Fault, otherwise dismisses the text; **rotation** pages long text; touch **DoubleTap** = ANALYZE_MEDIA for the latest photo. The post-recovery press suppression is unchanged, and a suppressed press never becomes a click on release.
- Status screen: link = Wi-Fi (Off when no network is saved); the note shows `Idle <IP>` while connected.
- Still no host tests (camera and storage have no host seam).

## Changes in 1.2.0-dev (2026-10-30)

- **Encoder long press** (outside Fault) requests an analysis: `ANALYZE_MEDIA` for the newest photo that still exists (checked with `getImageInfo`), sent once per press, with OLED feedback when there is no photo or no dashboard. It no longer dismisses text. A click during recording stops the recording.
- **Touch LongPress** outside Fault shows the pairing code on the OLED for 60 s.
- **Recording:**
  - The camera switches to QVGA, then StorageManager writes the AVI.
  - One frame per `kVideoFrameIntervalMs` (125 ms) in `update()`. `captureJpeg()` blocks for about one frame time.
  - Ends at the planned duration, on a stop request, or at the frame limit.
  - Failures abort with no file. A MediaError enters Fault.
  - Events: `VIDEO_*`.
- **Setup mode:** when the setup AP comes up, the HTTP server starts (if needed) and the credentials go to the OLED and the console. Setup requests are served here, and the passphrase is wiped from the request slot after saving.
- **New request types:** StartVideo, StopVideo, ListVideos, ReadVideoChunk, ShowBitmap, StartSetup, Setup*.

## Changes in 1.3.0-dev, final audit (2026-11-02)

- **Inputs during a recording:** `serviceRecording()` marks the camera as taken for the update, and `handleEncoder()`/`handleGesture()` used to return early on that flag, so a click could never stop a recording and every press or tap was queued and turned into photos afterwards. While the state is Recording they now read their queues: a click stops the recording, a tap is refused (Busy, counted), a long press or double tap asks for an analysis as usual.
- **Fresh, full-size photos:** with one frame buffer and `CAMERA_GRAB_WHEN_EMPTY`, the frame waiting at a tap was captured right after the previous frame was returned (possibly minutes earlier), and after a recording it could still be QVGA. `captureFreshPhoto()` discards that frame, takes the next one, and refuses one that is not 640x480 (`CameraManager::kPhotoWidth/kPhotoHeight`). A photo takes one extra frame time (unmeasured on the board).
- **Recording start errors:** a `beginVideo()` failure is mapped with `storageApiStatus()` (e.g. `SequenceExhausted` = 507 StorageFull) instead of reporting every non-space error as `MediaError`.
- **Setup network:** its password is no longer written to the USB log; it is shown on the OLED only.

## V1 touch controls (2026-12-13, after 1.4.0; the firmware still reports version 1.4.0)

- Touch: double tap = one photo; continuous 1 s hold = start / stop video; single tap and triple tap = no action (reserved for a future wake-up and sleep mode). Replaces the 1.4.0 single-tap photo and 3 s hold.
- TouchGesture reports Tap / DoubleTap / TripleTap / LongPress / IncompleteHold; a sequence is decided only after its gap, so a triple tap never photographs, and a long press cancels waiting taps.
- Timing constants in `config.h` (250 / 300 / 1000 / 20 ms) with compile-time range checks.
- Host tests only (`test_touch_gesture`, `test_controller_inputs`); nothing verified on the hardware. Encoder, OLED, storage and API behaviour are unchanged.

## Changes in 1.4.0 (2026-12-06, V1 release controls)

- Touch: Tap = one photo, 3 s Hold = start / stop video (TouchGesture rewritten). Standby, the display-on tap, the double tap and the triple tap are removed (`device.sleeping` is gone from the status).
- Encoder: the long press sends `ANALYZE_MEDIA` with the newest photo, the newest video and a request number. The companion picks the media (by default the latest 3 photos and the latest video). The click does nothing outside Fault.
- Answer windows (`POST /api/display` paging fields) and `DISPLAY_PAGE_REQUEST`, so a long AI answer can be read in full.
- `VIDEO_STOPPING` event and `recording.stopping` (the FINALIZING phase); `lastVideoId` in the status.
- The free space is checked before a video starts; the recording indicator shows "REC m:ss" and how to stop.

## Protocol v2 hooks (1.5.0, 2026-12-16)

- `setWallClock(IWallClock*)` (optional; main.cpp's `EspWallClock` reads `gettimeofday()` through `validEpochMs()`): a photo's `capturedAt` is read just before `saveJpeg()`, a video's when `beginVideo()` opens the file; 0 (reported as `null`) without a valid clock. The snapshot carries `timeValid`/`epochMs`.
- `setDeviceId()` (main.cpp, from `readDeviceId()`) and `setBootId()` (now also passed to `StorageManager::setBootId()` for the index lines) fill `DeviceSnapshot.deviceId` / `bootId`.
- `CAPTURE_COMPLETE`, `VIDEO_COMPLETE` and the `Capture` response carry the saved file's `StorageMediaMeta` (crc32, crcOffset, capturedAt).
- `ListPhotos` / `ListVideos` with `ApiRequest::option` list "after" `arg2`, oldest first (`listImages` / `listVideosAfter`); otherwise `before` as in v1.
- Host-tested: `test_controller_inputs` 43/43 (`test_capture_time_and_media_metadata_reach_events_and_responses`, `test_snapshot_carries_device_id_boot_id_and_time`, `test_list_requests_choose_before_or_after_paging`).
