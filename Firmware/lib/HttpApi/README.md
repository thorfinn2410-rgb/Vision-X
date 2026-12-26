# HttpApi (Module 21)

The VisionX HTTP API v1 and the `/ws` WebSocket on ESP-IDF's `esp_http_server` (bundled with the pinned framework, WebSocket support enabled; no new library). The full contract is `API.md` in the dashboard project.

- Server task pinned to core 0, 8 KB stack, 7 sockets, LRU purge; started by the controller after the first Wi-Fi connection and kept across reconnects.
- Every response has `Access-Control-Allow-Origin: *`; `OPTIONS /*` answers preflights (including Private Network Access).
- Handlers never call a manager: they read the ApiBridge snapshot or hand a request to the main loop. A capture uses the same StateMachine flow as a tap.
- Photos are streamed in 8 KB chunks read by the main loop (`StorageManager::readImageChunk`), with `ETag` / `304`. Nothing larger than one chunk is held.
- No endpoint accepts or returns a Wi-Fi passphrase. There is no authentication: anyone on the same network can use the API.

Compiled into the firmware (2026-10-30, 0 warnings). **Not run**: no request has been served on the board.

## Changes in 1.2.0-dev (2026-10-30)

- **Authentication** (DeviceAuth): every endpoint except `/`, `/api/info` and `OPTIONS` needs `Authorization: Bearer <pairing code>`.
  - Wrong codes: 401; when locked out: 429 with `Retry-After`; when the device has no code yet: 503 `NotPaired`.
  - WebSocket: the handshake origin is checked. The client must send `{"type":"auth","token":...}` within 5 s. No event (not even `DEVICE_CONNECTED`) goes to an unauthenticated client.
  - `auth new` closes every session.
- **CORS:** the `*` wildcard is removed. Only `config::kDashboardOrigins` get `Access-Control-Allow-Origin`; same-origin pages need none.
- **New endpoints:**
  - `/api/info`
  - `/api/display/bitmap`
  - `/api/videos` (list), `/api/videos/{id}` (AVI), `/api/video/start|stop`
  - `/api/network/setup`
  - `/setup` and `/api/setup/*`, accepted only when the socket's local address is the setup AP's address
- **Refactor:** photo and video downloads share `streamMedia()` (ETag, chunked, closes on change).
- **Server limits:** `max_uri_handlers` is 32.
- **Status:** compiled; **not run on the board**.

## Changes in 1.3.0-dev, final audit (2026-11-02)

- `POST /api/display/bitmap` waits (up to 5 s, else 409 Busy) until `gChunk` is no longer lent to a timed-out request before receiving the image into it (`ApiBridge::waitForLentBuffer`).
- The ApiStatus error table is `apiStatusError()` (EnumNames), shared with BleLink; DeviceAuth is used under `authLockEnter/Exit` (EspAuthStorage).

## API additions in firmware 1.4.0 (2026-12-06)

- **`POST /api/display`** (and the BLE display operation) accepts optional answer-window fields next to `text` and `durationMs`:
  - `answerId` (1-2147483647)
  - `totalPages` (required with `answerId`, at most 2000)
  - `firstPage` (default 0)
  - `page` (default `firstPage`)
  - `manual` (default `true`: no automatic page cycling)

  The rule is `firstPage <= page < totalPages`; anything else gives 400 `InvalidArgument`. The `text` must be pre-wrapped lines of at most 21 characters, joined with `\n`, three lines per page. Whole-answer page `p` starts at line `p * 3`.
- **New events:**
  - `ANALYZE_MEDIA {photoId|null, videoId|null, requestId}`: an encoder long press.
  - `DISPLAY_PAGE_REQUEST {answerId, page, direction}`: the wearer scrolled past the window.
  - `VIDEO_STOPPING {elapsedMs}`: the second 1 s touch hold (or a dashboard stop); the file is being finalized.
- **`GET /api/status` changes:**
  - New: `device.lastVideoId`, `device.recording.stopping`, `display.answer {id, page, pages}|null`.
  - Removed: `device.sleeping`.
- Events are posted only to connected clients. A companion that was offline must reconcile by listing `/api/photos` and `/api/videos`.

## API additions in firmware 1.5.0, part 1 (2026-12-16; `apiVersion` was still 1, see protocol v2 below)

All additive; nothing was removed or renamed.

- **`deviceId`** in `GET /api/info` and in `DEVICE_CONNECTED` (WebSocket and BLE): `"vx-"` + the 12 lowercase hex digits of the factory base MAC, read from eFuse with `esp_efuse_mac_get_default()` (read-only; nothing is written). `null` if the eFuse MAC cannot be read. It is also the mDNS TXT `id` of `_visionx._tcp` (NetworkSupervisor).
- **`ANALYZE_MEDIA`** gains `bootId`: 8 lowercase hex digits, random per boot. `deviceId + bootId + requestId` names one request.
- **`POST /api/display`** (and the BLE `display` op) accepts an optional **`requestId`** (1-2147483647): the `ANALYZE_MEDIA` request this text answers. When it matches the request in flight, the encoder's in-flight guard ends (VisionXController README). Any answer window (`answerId`) ends it as well. Out of range: 400 `InvalidArgument`.
- **`POST /api/pair/show`** (public: no `Authorization`, like `/api/info`). Asks the glasses to show their pairing code on the OLED for 60 s, so the wearer can read it and type it into the companion. **The code is never in the response** (or in any event or log line).

  | Status | Body | When |
  |---|---|---|
  | 202 Accepted | `{"shownForMs":60000}` | shown |
  | 409 Conflict | `Busy` | the glasses are recording |
  | 409 Conflict | `NotAllowed` | the error screen (Fault) is up |
  | 503 Service Unavailable | `NotPaired` | no pairing code exists yet (it is created when the server first starts) |
  | 429 Too Many Requests | `TooManyRequests`, header `Retry-After: <s>` | shown less than 15 s ago |

  The main loop handles it (`ApiRequestType::ShowPairingCode`). There is no BLE mirror: a Bluetooth client pairs at the link layer with its own passkey before it can send anything, and the companion asks over Wi-Fi.
- **`GET /api/status`** additions:
  - `display`: `initFailures`, `recoveryAttempts`, `recoveries`, `retryDelayMs` (OLED recovery with backoff).
  - `input.touch`: `edgesReplayed`, `edgeOverflows`, `droppedEvents`, `rejectedGlitches`.
  - `analysis`: `{inFlight, requests, ignoredWhileInFlight}`.
  - `diagnostics`: `internalHeapFreeBytes`, `internalHeapMinFreeBytes`, `internalLargestFreeBlockBytes`, `psramFreeBytes` (`null` until first read), `stackFreeBytes {loop, http, ble}` (high-water marks in bytes; `null` when the task is not running), `loopMaxMs`, `loopStalls`, `loopStallThresholdMs` (200), `loopWatchdog` (`false`: not enabled, see VisionXController README).
  - A worst-case status document (every field at its longest) measures about 4.4 KB on the host, inside the 6 KB response buffers of HttpApi and BleLink. (Protocol v2 raised HttpApi's buffer to 8 KB; see below.)

Host-tested (`test_api_format`, `test_controller_inputs`); compiled. **Not run on the board.**

## Protocol v2 (firmware 1.5.0, 2026-12-16; `apiVersion` 2)

The complete contract is now **`docs/PROTOCOL.md`** in this repository. All additive:

- **`GET /api/info`** (`writeInfoFields`): `cardId`, `bootId`, `displayWindowPages` (7), `displayTextMaxBytes` (480), `time {valid, epochMs}`, `features ["range","crc32","mediaIndex","after","analysisGuard"]`.
- **`GET /api/status`**: `device.bootId`, `storage.cardId`, `storage.metadataReady`, `storage.metadataErrors`, `time`. **`DEVICE_CONNECTED`**: `cardId`, `bootId` (from the snapshot).
- **Media items** everywhere carry `crc32`, `crcOffset`, `capturedAt`, `timeValid`.
- **`after=<id>`** on `/api/photos` and `/api/videos` (oldest first, same `limit` rules and `more`); with `before`: 400 `InvalidArgument` (`readPaging` + `checkListPaging`). Without `after`, v1 behaviour exactly. The list query buffer is 96 bytes for both lists.
- **Downloads** (`streamMedia`): `Accept-Ranges: bytes` on 200/206/304/416; one `Range: bytes=N-` or `bytes=N-M` → 206 + `Content-Range`, read with the same 8 KB chunk requests starting at N (the first read starts at N; a start past the end comes back as `InvalidArgument` with the file size and gives the 416); N >= size or N > M → 416 `RangeNotSatisfiable` + `Content-Range: bytes */size`; malformed, multi-range, suffix or over-long headers (the value buffer is 64 bytes) → 200 with the whole file; an `If-Range` that is not the current ETag → whole file. ETag/304 unchanged and checked first. CORS: `Range` and `If-Range` allowed, `Content-Range` and `Accept-Ranges` exposed.
- **Content-Length decision: chunked transfer encoding stays.** In the pinned framework's `esp_http_server.h`, `httpd_resp_send_chunk()` is the only streaming send that emits the status line and the `httpd_resp_set_hdr()` headers, and it always uses chunked encoding; `httpd_resp_send()` needs the whole body in one buffer; `httpd_send()` is a raw socket write that "will have to" carry a hand-built status line and every header and may send partially. Rebuilding the response head (per-request CORS, Vary, ETag, Content-Disposition, Content-Range) outside the server, untested on the board, was judged not safe. Clients verify with `sizeBytes`, `Content-Range` and `crc32`.
- **Buffers:** `kJsonSize` 6144 → **8192** (a worst-case 50-photo v2 page measures 6,990 bytes; worst status 4,132 bytes); `max_resp_headers` 12 (a 206 sets at most 8). `gContentRange[48]` holds the header value until it is sent.

Host-tested (`test_api_format`, `test_media_index`, `test_ble_link`, `test_controller_inputs`); compiled. **Not run on the board.**

## Contract fixtures (Part 5, 2026-12-16)

No behaviour change. The response bodies that were written inline are now built by shared `ApiFormat` functions, so `test_contract` can pin the exact bytes in `test/contract/device/`:
- `writeInfoJson`, `writeRootJson`, `writeCaptureJson`, `writeDisplayResultJson`, `writeBitmapResultJson`, `writeVideoStartJson`, `writeOkJson`, `writePairShowJson`, `writeNetworkModeJson`;
- the fixed error bodies (`kError*`, sent through a new `sendError(r, const ApiStatusError&)` overload);
- the WebSocket `AUTH_FAILED` and `PONG` literals.

`POST /api/display` now calls `parseDisplayRequest()` (the same checks and messages as before).

Two error messages stay inline because they are built per request or per route: the capture `Busy` message with the state name, and the bitmap route's error-screen message ("images" instead of "text").
