# ApiFormat (Module 20)

Pure C++11 helpers for the HTTP API: `JsonWriter` (bounded, escapes strings, detects overflow), `JsonReader` (top-level object members: strings with full escape and UTF-8 decoding, integers, booleans), enum names (each enum's own enumerator names), and the API documents (`/api/status`, `/api/network`, photo list, WebSocket events, errors) as specified in the dashboard's `API.md`.

Host-tested: `test_api_format` 8/8 (2026-10-30). No heap, no floating point.

1.5.0 (2026-12-16): `bootId` in `ANALYZE_MEDIA` (`formatBootId`, 8 lowercase hex digits), `deviceId` in `DEVICE_CONNECTED` (`writeHelloJson(w, nowMs, deviceId)`; `null` when unknown), `readDisplayRequestId()` (optional `requestId`, 1-2147483647), and the new status fields (`display` recovery counters, `input.touch` edge-log counters, `analysis`, `diagnostics`). `ApiStatus::RateLimited` maps to 429 `TooManyRequests`. `kApiVersion` now comes from `config::kApiVersion` (1 at that point; 2 since protocol v2, below). Host-tested: `test_api_format` 13/13.

## Protocol v2 (firmware 1.5.0, 2026-12-16)

`kApiVersion` (`config::kApiVersion`) is now **2**. All additions are additive; the full contract is `docs/PROTOCOL.md`.

- **Media items** (`writePhotoJson(..., meta)`, the video list, `CAPTURE_COMPLETE.photo`, `VIDEO_COMPLETE.video`): `crc32` (8 lowercase hex digits or `null`), `crcOffset` (or `null`), `capturedAt` (epoch ms or `null`), `timeValid` (= `capturedAt` is not null), from `StorageMediaMeta`.
- **Lists:** `ListPage {before, afterMode, after, limit}`; `checkListPaging()` validates `before`/`after` for HTTP and BLE alike (`before` 1-999999, `after` 0-999999, never both: "before and after cannot be combined"). The documents gain `"after": null|n`.
- **`writeInfoFields()`**: the members of `/api/info` (and the BLE `info` op): `deviceId`, `cardId`, `bootId`, `displayWindowPages` (7), `displayTextMaxBytes` (480), `time`, `features` (`kApiFeatures`).
- **Status:** `device.bootId`, `storage.cardId`, `storage.metadataReady`, `storage.metadataErrors`, and a top-level `time {valid, epochMs}` (the snapshot's epoch plus the uptime since it).
- **`writeHelloJson(w, nowMs, deviceId, snapshot)`**: `DEVICE_CONNECTED` adds `cardId` and `bootId`.
- **`HttpRange.h/.cpp`**: `parseRangeHeader()` (one `bytes=N-` / `bytes=N-M`, case-insensitive unit, at most 18 digits; anything else is "not present") and `resolveByteRange()` (Full / Partial with M clamped / Unsatisfiable when N >= size or N > M).

Host-tested: `test_api_format` 16/16, `test_media_index` (Range cases), `test_ble_link`.

## Contract fixtures (Part 5, 2026-12-16)

Every response body the handlers send is now built here, so `test_contract` can produce the real bytes on the host:

- **New writers:**
  - `writeInfoJson(w, paired, deviceId, snapshot, nowMs)` (the whole `/api/info` document) and `writeRootJson`;
  - `writeCaptureJson` (HTTP and BLE `capture`);
  - `writeDisplayResultJson(w, cleared, pages, truncatedOnDisplay)` (HTTP and BLE `display`);
  - `writeBitmapResultJson`, `writeVideoStartJson` (HTTP and BLE), `writeOkJson`, `writePairShowJson`, `writeNetworkModeJson`;
  - the `VISIONX_WS_AUTH_FAILED_JSON` and `VISIONX_WS_PONG_JSON` literals.
- **Error bodies:** the fixed error bodies `HttpApi` sends are `extern const ApiStatusError kError*` constants: Unauthorized, TooManyAttempts, NotPaired, PairShownRecently, Starting, RangeNotSatisfiable, PayloadTooLarge, TextTooLong, TextOnErrorScreen. They keep the exact messages of the earlier inline literals.
- **Parsing:** `parseDisplayRequest(body, length, request, error)` is the body parsing of `POST /api/display`, moved out of `HttpApi` unchanged:
  - it reads `text` (400 if missing, 413 if over 480 bytes), `durationMs` (0-600000), `readTextPaging` and `readDisplayRequestId`;
  - empty text becomes ClearText.

Output is byte-identical to the inline code it replaces: same literals, same field order. `test/contract/device/*.json` pins it.
