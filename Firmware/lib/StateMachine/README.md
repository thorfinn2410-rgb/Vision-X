# StateMachine (Module 10)

The application-level operating state of VisionX V1 and the rules for changing it. It is pure logic:
- no hardware, managers, time, tasks, heap or Serial output;
- no mutable global state: only immutable internal tables (transition rules, names), so instances never share changing data;
- C++11 only;
- one auditable transition table.

| Part | State |
|---|---|
| Source (`StateMachine.h/.cpp`) | Implemented; static source inspection only |
| Compilation | Compiled for `xiao_esp32s3` on 2026-10-27, as part of the firmware: no warnings with `-Wall -Wextra` |
| Host tests | `test/native/test_state_machine`: every (state, event) pair against the documented table, `check()` vs `handleEvent()`, invalid events, names: passed (2026-10-27) |
| Integration with VisionXController | Done (Module 13); compiled into the firmware |
| State model (product level) | **Proposed V1 model**, not product-approved; the source implements it as documented |

## What it is (and is not)

- **Is:** the answer to "which phase is the application in, and may this event move it on?"
- **Is not:**
  - the camera's, card's, Wi-Fi's or CommunicationManager's own state (each manager keeps that in its `status()`);
  - an executor: it starts nothing;
  - a phone protocol: that is PhoneLink;
  - an error log: that is ErrorManager.
- **An accepted transition is a decision, not a result.** `Idle → Capturing` means the controller may now capture. `Capturing → Saving` happens only because the controller reported `CaptureCompleted` after the camera actually delivered a frame.

## State model: V1 proposal

No operating-state model existed in the repository. The architecture only says "operating states and allowed transitions; pure logic". This minimal model follows the documented product behaviour:
- input events go through VisionXController;
- the phone can ask for a photo ("take photo") and for a file ("which file to send");
- the camera captures a JPEG and StorageManager saves it.

It is a **proposal** and can be revised. Deliberately absent:
- connection/pairing states (PhoneLink and the transport, still undecided);
- preview/streaming;
- sleep;
- low-battery states (BatteryManager is deferred);
- OTA.

| State | Meaning |
|---|---|
| `Booting` | **Initial state** (set by the constructor; no `begin()`). The controller is starting the modules. Also re-entered for a recovery attempt. |
| `Idle` | Ready for a new operation |
| `Capturing` | A photo is being taken |
| `Saving` | The captured photo is being written to storage |
| `Transferring` | A stored photo is being sent to the phone |
| `Fault` | The controller decided the system cannot continue; only a recovery request leaves it |

| Event | Submitted by the controller when … |
|---|---|
| `StartupCompleted` | all modules required for `Idle` have started |
| `CaptureRequested` | the user (touch gesture / encoder, mapping decided in Module 13) or the phone asks for a photo |
| `CaptureCompleted` | the camera delivered a usable JPEG frame (held for saving) |
| `CaptureFailed` | the capture produced no usable frame |
| `SaveCompleted` | StorageManager reported the save as `Ok` |
| `SaveFailed` | the save failed (no new image exists) |
| `TransferRequested` | the phone asks for a stored photo |
| `TransferCompleted` | CommunicationManager reports the photo handed over completely (`Sent`; not delivery-confirmed, see Module 9) |
| `TransferFailed` | the transfer failed or was cancelled |
| `FatalError` | the controller decides the system cannot continue (its own policy) |
| `RecoveryRequested` | the controller starts a recovery attempt from `Fault` |

## Transition table

This is the complete set. It lives once, in `kRules` in `StateMachine.cpp`, and each (state, event) pair appears at most once.

| Current state | Event | Next state | Result |
|---|---|---|---|
| Booting | StartupCompleted | Idle | Accepted |
| Booting | FatalError | Fault | Accepted (startup failed) |
| Idle | CaptureRequested | Capturing | Accepted |
| Idle | TransferRequested | Transferring | Accepted |
| Idle | FatalError | Fault | Accepted |
| Capturing | CaptureCompleted | Saving | Accepted |
| Capturing | CaptureFailed | Idle | Accepted |
| Capturing | FatalError | Fault | Accepted |
| Saving | SaveCompleted | Idle | Accepted |
| Saving | SaveFailed | Idle | Accepted |
| Saving | FatalError | Fault | Accepted |
| Transferring | TransferCompleted | Idle | Accepted |
| Transferring | TransferFailed | Idle | Accepted |
| Transferring | FatalError | Fault | Accepted |
| Fault | FatalError | Fault | **Ignored** (already in Fault; no change) |
| Fault | RecoveryRequested | Booting | Accepted |
| any | any other defined event | unchanged | **Rejected** |
| any | value outside `SystemEvent` | unchanged | **InvalidEvent** |

```
Booting --StartupCompleted--> Idle --CaptureRequested--> Capturing --CaptureCompleted--> Saving
   ^                           ^  \                        |  CaptureFailed -> Idle           | SaveCompleted / SaveFailed -> Idle
   |                           |   \--TransferRequested--> Transferring --TransferCompleted / TransferFailed--> Idle
   |                           |
Fault <--FatalError-- (Booting, Idle, Capturing, Saving, Transferring)
   \--RecoveryRequested--> Booting
```

## Policies

- **Rejected events never change the state.** Examples: `CaptureRequested` while `Capturing`, `Saving` or `Transferring` (one operation at a time); a completion event in the wrong phase; anything except `FatalError`/`RecoveryRequested` in `Fault`. The controller decides what to tell the user or phone; nothing is queued.
- **Repeated events:**
  - A repeated request is `Rejected`. For example a second `CaptureRequested` while capturing is not merged into the first, so a busy device is visible to the caller.
  - A repeated `FatalError` in `Fault` is `Ignored`; that is the only idempotent case.
  - A completion repeated after the state already moved on is `Rejected`. Example: `SaveCompleted` arriving in `Idle`.
- **Invalid values** (an integer cast to `SystemEvent` outside the defined range): `InvalidEvent`, never coerced to a valid event, state unchanged.
- **No automatic chaining.** Each call applies exactly one event. `CaptureCompleted` leads to `Saving`, but `SaveCompleted` must still be submitted by the controller after StorageManager returns.
- **Operation failures are not faults.** `CaptureFailed`, `SaveFailed` and `TransferFailed` return to `Idle`; the managers' `status()` keeps the details. Only `FatalError` enters `Fault`, and **which conditions are fatal is the controller's policy** (Module 13), not decided here.
- **Recovery (conservative).** There is no reset method and no way out of `Fault` except `RecoveryRequested`, which goes to `Booting`. The controller must then re-run startup and report `StartupCompleted`, or `FatalError` again. A reboot creates a new object, starting in `Booting`.
- The state is always one of the six defined values. It is private and changed only by `handleEvent()` to a `to` value from the table.

## API

```cpp
StateMachine();                                    // state Booting
OperatingState state() const;
TransitionResult handleEvent(SystemEvent event);   // Accepted / Ignored / Rejected / InvalidEvent
TransitionResult check(SystemEvent event, OperatingState* next) const;  // same answer, no change
static const char* stateName(OperatingState s);    // "Idle", ... or "Invalid"
static const char* eventName(SystemEvent e);       // "CaptureRequested", ... or "Invalid"
```

`check()` lets the controller ask before committing. Example: is `TransferRequested` acceptable now, so that it can answer the phone? `*next` is the state it would move to, or the current state if nothing would change.

Constants: `kOperatingStateCount` (6), `kSystemEventCount` (11). Compile-time checks tie them, and the name tables, to the enums.

## Intended use by VisionXController (Module 13, not implemented)

1. Turn an input or manager outcome into a `SystemEvent`. Examples: a touch double tap gives `CaptureRequested`; `CameraManager::captureJpeg() == None` gives `CaptureCompleted`.
2. Call `handleEvent()`; on `Accepted`, do the work belonging to the new state through the responsible manager (capture, save, start a transfer). On `Rejected`, do not.
3. When the asynchronous operation actually finishes, submit its completion or failure event.

Ownership: the camera frame is held from `CaptureCompleted` until saving ends; the controller releases it after `SaveCompleted`/`SaveFailed`.

## Assumptions and open decisions

1. The state set is a V1 proposal and the phone flows are minimal. It is not decided whether "take photo" from the phone should also send the photo; that is PhoneLink's flow, and it can be modelled as capture → save → transfer driven by the controller without new states.
2. Which errors are fatal is left to Module 13.
3. There is no cancel event; a cancelled transfer is reported as `TransferFailed`.
4. Battery and connection conditions are not states; they may block requests in the controller.
5. Single task; no synchronization (main loop / controller only).

Pending: product approval of the state model.

## Changes in 1.2.0-dev (2026-10-30)

New state `Recording` (before `Fault`, which stays last) and events `RecordRequested`, `RecordCompleted` and `RecordFailed`:
- Idle + RecordRequested → Recording
- Recording + RecordCompleted or RecordFailed → Idle
- Recording + FatalError → Fault

The exhaustive table test now covers 7 states × 14 events (6/6).
