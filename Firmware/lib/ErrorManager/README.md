# ErrorManager (Module 14)

Status: Implemented and wired into `main.cpp` (Module 15). Compiled into the firmware and host-tested on 2026-10-27; not run on the board.

A small diagnostic recorder. It keeps the most recent error records in a fixed ring, oldest first, plus saturating counters.

It **records only**. It never:
- submits StateMachine events or decides on Fault;
- restarts or calls any manager, or touches hardware;
- changes the result of the operation being reported;
- replaces the modules' own error enums.

A record is **not** a Fault. StateMachine is the only source of the operating state, and VisionXController's `faultReason` is unchanged. For example, a capture failure is recorded while the state returns to Idle.

| Part | State |
|---|---|
| Source (`ErrorManager.h/.cpp`) | Implemented; static source inspection only |
| Compilation | Compiled for `xiao_esp32s3` on 2026-10-27, as part of the firmware: no warnings with `-Wall -Wextra` |
| Host tests | `test/native/test_error_manager`: passed (2026-10-27) |
| Reporter | VisionXController only (see its README for the list of reported events) |
| Reading the history | Nothing reads or prints it yet (`main.cpp` does not) |

## Record

| Field | Type | Meaning |
|---|---|---|
| `sequence` | `uint32_t` | 1, 2, 3, … in recording order. Gaps between retained records show overwritten ones. Saturates at `UINT32_MAX`. |
| `timeMs` | `uint32_t` | Timestamp **supplied by the caller**; ErrorManager has no clock. VisionXController passes the `nowMs` of its current `begin()`/`update()`. Wraps with `millis()` after about 49.7 days. |
| `source` | `ErrorSource` | The module that failed |
| `severity` | `ErrorSeverity` | Warning / Error / Critical |
| `event` | `ErrorEvent` | What kind of failure it was |
| `code` | `uint16_t` | The source module's **own** enum value (see below), not a new code space. Its meaning depends on `source`; `0` is not assumed to mean anything across modules. |
| `detail` | `uint16_t` | Extra context defined per event, else 0 |

The record is 16 bytes, of fixed size, with no strings.

### Sources and their `code`

| `ErrorSource` | `code` is a |
|---|---|
| `Controller` | (reserved; 0) |
| `Display` | `DisplayError` |
| `Touch` | `TouchError` |
| `Gesture` | `GestureError` |
| `Camera` | `CameraError` |
| `Storage` | `StorageResult` |
| `Communication` | `CommResult` |
| `StateMachine` | `TransitionResult`; `detail` = the refused `SystemEvent` |

### Severity

| Severity | Use |
|---|---|
| `Warning` | an optional part is missing (display, touch, gestures), or a single phone response was lost; the device keeps working |
| `Error` | an operation failed and the device returns to a working state (capture, ordinary save failure, communication core init) |
| `Critical` | the controller enters, or tried to enter, Fault (camera/storage init, card `MediaError`), or its state flow broke (refused transition) |

### Events

`InitFailed`, `CaptureFailed`, `SaveFailed`, `TransitionRefused`, `ResponseDropped` (`detail` = phone message type).

There is no separate MediaError or recovery event. A card error is `SaveFailed` with `code` `StorageResult::MediaError` (or another code, while the card is in MediaError) and severity Critical. A refused recovery is `TransitionRefused` with `detail` `RecoveryRequested`.

## API

| Call | Behaviour |
|---|---|
| `record(source, severity, event, code, detail, timeMs)` | Appends one record in constant time. Returns `false` (nothing stored, counted in `rejected`) if source, severity or event is not a defined value. |
| `count()` | Retained records, 0 … `kCapacity` |
| `get(index, out)` | Index 0 is the oldest retained record, `count() - 1` the newest. Returns `false` and leaves `out` unchanged when `index >= count()`, so an unwritten slot is never exposed. |
| `latest(out)` | The newest record; `false` when empty |
| `stats()` | `recorded`, `overwritten`, `rejected`, and accepted records per severity (`warnings`, `errors`, `criticals`); all saturate |
| `sourceName()`, `severityName()`, `eventName()` | Fixed names for diagnostic output; `"Invalid"` for undefined values |

There is no `clear()`, so the history can't be erased by accident. The counters cover the whole run since construction.

## Capacity and overflow

- `kCapacity = 32` records, which is 512 bytes of RAM in the object. That is small next to the ESP32-S3's internal SRAM, and enough for one boot's startup failures plus recent operation failures.
- When the ring is full, the **oldest** record is replaced and `overwritten` is incremented, so the newest failures are always kept.
- Full and empty are unambiguous: `count_` is kept separately from `head_`.

Startup adds at most 7 records (4 optional/communication init, 2 essential init, 1 refused transition) and each recovery attempt at most 3 (2 essential init, 1 refused transition; or 2 refused transitions). Other records come one per failed operation or dropped response. Expected conditions are not recorded (see the VisionXController README), so routine backpressure can't push real failures out of the ring.

## Runtime properties

- Pure C++11: no Arduino or ESP-IDF headers, no heap, no strings, no tasks, no timers, no `Serial`, no blocking I/O, no mutable global state (only constant name tables).
- Calls no other module.
- **Not thread-safe:** for the main loop (VisionXController) only. Recording from an ISR or another task needs separate synchronization, which does not exist.

## Wiring (Module 15)

`main.cpp` constructs one `ErrorManager` next to the other modules and passes it as the **last** member of `ControllerModules`:

```cpp
ErrorManager errors;
ControllerModules modules = {display, encoder, touch, gestures, camera, storage, comm, states, phone, errors};
VisionXController controller(modules);
```

It must outlive the controller; `main.cpp` gives it static storage. A later diagnostics step may read `count()`/`get()`/`stats()` to print the history; `main.cpp` does not.

## Limitations

1. The history is in RAM only and is lost on reset. Nothing is written to the SD card.
2. No reset reason is recorded. That needs ESP-IDF (`esp_reset_reason()`), which this pure module does not use; `main.cpp` could record it later if wanted.
3. There is no serial or display output of the history yet.
4. Only VisionXController reports; the managers themselves only return their codes. Failures the controller never sees, such as CommunicationManager's internal transfer errors, are not recorded.
5. `sequence` saturates after 2³² − 1 records, and `timeMs` wraps with `millis()`.
6. BatteryManager is deferred: there are no battery sources or events.

Done (2026-10-27): compilation; host tests (ring wraparound, overwrite counting, invalid values, chronological `get()`). Pending: a way to print the history.
