# ApiBridge (Module 19)

The only meeting point between the HTTP server task and the main loop, so every manager stays single-task:

| Direction | Mechanism |
|---|---|
| status | the controller publishes a `DeviceSnapshot` every 250 ms; handlers copy it |
| requests | one slot: the caller submits and blocks (the HTTP task, and since 1.3 the BleLink worker); the controller takes it in `update()`, serves it with the managers and completes it |
| events | a 16-entry ring for WebSocket events; dropped while no client is connected; oldest dropped when full |

A request's buffer belongs to the HTTP task and is lent to the main loop only while the request is held. After a timeout the slot is not reused until the main loop has completed it, so a late completion never writes into a buffer that is in use again. Captures are taken only when no other capture ran in the same update.

Header pure C++11; implementation FreeRTOS (spinlock + binary semaphore), ESP32 only. Compiled; not run on the board.

## Changes in 1.3.0-dev (2026-11-01)

- `call()` serves its callers one at a time (a FreeRTOS mutex, `callers_`, created in `begin()`). The slot and the completion signal were designed for one caller; with two (HttpApi and BleLink), a caller waiting for the slot could take the owner's completion signal while draining a stale one, and the owner then waited out its whole timeout (up to 18 s for a capture) before reading its response. The wait for the mutex counts against the caller's timeout.
- A completion signal is accepted only while the slot is `Done`; a late signal from an earlier call's deadline is skipped.
- `setBleClient()` / `takeBleEvent()`: an 8-event ring for an authenticated Bluetooth client; `ApiClientActivity.bleClients`.
- `waitForLentBuffer(timeoutMs)`: waits until no timed-out request still lends its buffer to the main loop. HttpApi's image upload writes `gChunk` before calling, and `gChunk` is also the buffer of photo/video chunk reads; it now waits first, so an upload never writes into a buffer the main loop is still filling for an abandoned read (or reading for an abandoned upload).

## Changes in 1.5.0 (2026-12-16)

- `DeviceSnapshot` gains `diagnostics` (`SystemDiagnostics`: heap, PSRAM, task stack high-water marks, loop timing), `analyzeInFlight` and `analyzeIgnored`; `DisplayStatus` and `TouchStatus` inside it carry the new recovery and edge-log counters.
- `ApiRequest::requestId` (the optional `requestId` of `POST /api/display`), `ApiRequestType::ShowPairingCode` (`POST /api/pair/show`) and `ApiStatus::RateLimited` (`value0` = ms until allowed again).
- `ApiEvent.value3` of `ANALYZE_MEDIA` carries the `bootId` bit pattern.

## Protocol v2 (1.5.0, 2026-12-16)

- `DeviceSnapshot` gains `deviceId`, `bootId`, `timeValid` and `epochMs` (the wall clock when the snapshot was taken); `StorageStatus` inside it carries `cardIdKnown`/`cardId`, `metadataReady`, `metadataErrors`, `indexInvalidLines`.
- `ApiRequest` gains `arg2` and `option`: for `ListPhotos`/`ListVideos`, `option = true` is "after" paging with `arg2` the `after` id (oldest first); otherwise `arg0` is `before` as in v1.
- `ApiResponse::media` (capture) and `ApiEvent::media` (`CAPTURE_COMPLETE`, `VIDEO_COMPLETE`) carry `StorageMediaMeta` (crc32, crcOffset, capturedAt).
- `kApiDisplayPageBytes` (66 = 3 × (21 + 1)) and `kApiDisplayWindowPages` (7 = min((480 + 1) / 66, `DisplayManager::kMaxTextPages` 8)) with a `static_assert`, reported as `displayWindowPages`.
