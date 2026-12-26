# VisionX V1 device protocol (apiVersion 2, firmware 1.5.0)

This is the complete contract between the VisionX V1 glasses and any client: the
web dashboard, the Mac Companion, or a future mobile app. Nothing here assumes a
particular host. It describes what the firmware in this repository does; where
behaviour has not been seen on the board, that is said.

**Status:** implemented, host-tested (`test/native`) and compiled. **Not run on the
board:** no request in this document has been served by real hardware yet.

Sources it replaces: `~/Documents/VisionX_V1_Dashboard/API.md` (v1),
`lib/HttpApi/README.md` (1.2.0 to 1.5.0 additions), `lib/BleLink/README.md`
(Bluetooth) and the protocol v2 design spec.

**Executable examples:** `test/contract/device/*.json` (listed in its `MANIFEST.json`) are
byte-exact documents produced by the firmware's own serializers from fixed inputs, and
`test_contract` fails if the firmware drifts from them (`test/native/test_contract/README.md`).

---

## 1. Versioning

- `apiVersion` is an integer in `GET /`, `GET /api/info`, `GET /api/status` and the
  `DEVICE_CONNECTED` event. This firmware reports **2**.
- **Every change is additive.** A field, route or event is never removed, renamed or
  given a new meaning within a major protocol. Clients must ignore fields and events
  they do not know, and show unknown enum values as text.
- **`apiVersion: 2`** means every item marked *v2* below is implemented. A client that
  sees `1` (firmware up to 1.4.x and the 1.5.0 pre-releases) uses v1 behaviour: no
  `crc32`, no `after`, no `Range`, no `cardId`.
- **`features`** (in `/api/info`, v2) lists optional capabilities by name. A client
  should test a flag rather than compare version numbers.

  | Flag | Meaning |
  |---|---|
  | `range` | `GET /api/photos/{id}` and `/api/videos/{id}` honour a single `Range` (section 8) |
  | `crc32` | media items carry `crc32` / `crcOffset` (section 7) |
  | `mediaIndex` | ids are never reused on a card; `cardId` and `MEDIA.IDX` exist (section 7) |
  | `after` | `after=<id>` paging on `/api/photos` and `/api/videos` |
  | `analysisGuard` | one `ANALYZE_MEDIA` in flight at a time; `requestId` on `POST /api/display` ends it |

- The Bluetooth request protocol has its own version (`"v":1`, `"protocol":1`) and
  framing version (`"framing":2`); see section 10.

## 2. Transports and discovery

| Transport | Where | Carries |
|---|---|---|
| HTTP/1.1 | port 80 of the glasses' Wi-Fi address | every route in section 6 |
| WebSocket | `ws://<device>/ws` | events (section 9) |
| Bluetooth LE GATT | service `06dacb59-9c74-4e1e-b56a-25455179ed5a`, name `VisionX` | a subset: status, events, capture, text, video start/stop, photo list (section 10) |

**mDNS** (started once station Wi-Fi is up, retried with backoff while connected):

- Host name `visionx.local`, instance name `VisionX V1`.
- Service `_http._tcp` on port 80 (no TXT).
- Service **`_visionx._tcp`** on port 80 with TXT records `id=<deviceId>`,
  `api=<apiVersion>`, `fw=<firmware>`. `id` is left out if the factory MAC cannot be
  read.

Several pairs of glasses on one network all claim `visionx.local`, and which one
answers that name is not defined (not tested). Clients should browse `_visionx._tcp`
and use the TXT `id`, not the host name, to tell devices apart.

The glasses also print their address on the USB serial console and show it on the
OLED status line.

## 3. Identity

| Name | Format | Source | Lifetime |
|---|---|---|---|
| `deviceId` | `"vx-"` + 12 lowercase hex digits | the factory base MAC, **read** from eFuse (`esp_efuse_mac_get_default`); nothing is written | the board |
| `cardId` (v2) | 16 lowercase hex digits | created once per microSD card from `esp_random()`, stored in `/VISIONX/VXMETA/CARD.ID` | the card; `null` when no card is mounted or the file is unreadable |
| `bootId` | 8 lowercase hex digits | `esp_random()` once at boot | one boot |
| photo id | 1 to 999999 | `IMG_nnnnnn.jpg` in `/VISIONX` | never reused on a card (v2) |
| video id | 1 to 999999 | `VID_nnnnnn.avi` in `/VISIONX` | never reused on a card (v2) |
| `requestId` | 1 to 2147483647 | counter in `ANALYZE_MEDIA`, from 1 each boot | one boot |

- `(deviceId, cardId, kind, id)` names one original photo or video globally.
- `deviceId:bootId:requestId` names one analysis request, also across reboots.
- `deviceId` is `null` if the eFuse MAC cannot be read (its CRC failed). `cardId`,
  `bootId` and `time` are `null`/invalid in the short window before the main loop
  publishes its first status snapshot after boot.

## 4. Authentication and pairing

### Pairing code

- 24 characters from `23456789ABCDEFGHJKLMNPQRSTUVWXYZ`, shown as
  `XXXX-XXXX-XXXX-XXXX-XXXX-XXXX`. Case and dashes are ignored when it is checked.
- Created from the hardware RNG the first time the HTTP server starts and kept in NVS.
- The wearer can see it in two ways: a client calls `POST /api/pair/show` (below) and
  the OLED shows it for 60 s, or `auth show` on the USB console. (Up to 1.4 a touch
  long press showed it; since 1.5.0 the 1 s touch hold records a video.)
- `auth new` on the USB console replaces it and ends every WebSocket and Bluetooth
  session.

### HTTP

- Every route except `GET /`, `GET /api/info`, `POST /api/pair/show`, `OPTIONS` and
  the setup routes (section 6.7) needs `Authorization: Bearer <code>`. Never put the
  code in a URL.
- Missing or wrong code: `401 Unauthorized` with `WWW-Authenticate: Bearer`.
- After 5 wrong codes from one IP address: `429 TooManyAttempts` with `Retry-After`
  (seconds). The lockout starts at 30 s, doubles each time, and stops at 10 min.
  During it codes are not compared. 8 client addresses are tracked.
- No code exists yet: `503 NotPaired`.

### WebSocket

Browsers cannot set headers on a WebSocket. After the upgrade the client sends
`{"type":"auth","token":"<code>"}` within 5 s. Until then it receives nothing. A
wrong or missing code gets `{"event":"AUTH_FAILED"}` and the socket is closed. The
handshake's `Origin` must be a configured origin (section 5) or the device itself.
After a good code the device sends `DEVICE_CONNECTED`.

### Pairing flow (display-PIN style)

1. Find the glasses (mDNS `_visionx._tcp`, or a typed address).
2. `GET /api/info`. Keep `deviceId`.
3. `POST /api/pair/show` (no auth). The glasses show the code on the OLED for 60 s.
   **The code is never in the response, in any event or in any log line.**
4. The wearer types the code into the client, which checks it with any authenticated
   call (for example `GET /api/status`) and stores it securely (Keychain or the
   platform equivalent).

**Wrong-device check.** A client that already knows a `deviceId` must compare it with
`GET /api/info` → `deviceId` **before** it sends the stored code. If they differ (a
different device answers at the same name or address), it must not send the code.

`POST /api/pair/show` results:

| Status | Body | When |
|---|---|---|
| 202 | `{"shownForMs":60000}` | shown |
| 409 | `Busy` | the glasses are recording |
| 409 | `NotAllowed` | the error screen (Fault) is up |
| 503 | `NotPaired` | no pairing code exists yet |
| 429 | `TooManyRequests`, header `Retry-After: <s>` | shown less than 15 s ago |

There is no Bluetooth mirror: a Bluetooth client must first bond at the link layer
with the 6-digit passkey the OLED shows, then authenticates with the same pairing
code (section 10).

## 5. Conventions

- JSON responses: `Content-Type: application/json; charset=utf-8`,
  `Cache-Control: no-store`. Field names are camelCase. Enum values are the firmware's
  own names (`"Idle"`, `"MountFailed"`, ...).
- `null` means unknown. Byte counts are JSON numbers (64-bit where needed).
- **Two clocks.** `timeMs`, `uptimeMs`, `elapsedMs` and the `*AgeMs` fields are
  milliseconds since boot (`millis()`). `capturedAt` and `time.epochMs` (v2) are Unix
  epoch milliseconds, UTC (section 7.4).
- **CORS:** only origins in `config::kDashboardOrigins` get
  `Access-Control-Allow-Origin` (with `Vary: Origin`). By default these are
  `http://localhost` and `http://127.0.0.1` on ports 8000, 8080 and 5500.
  `OPTIONS /*` answers preflights, allowing `GET, POST, OPTIONS` and the headers
  `Authorization, Content-Type, If-None-Match, Range, If-Range`, plus Private Network
  Access. CORS is not authentication.
- **Capacity:** the server has 7 sockets and the main loop serves **one request at a
  time** (one request slot shared by HTTP and Bluetooth). Clients should run one
  transfer at a time per device and load thumbnails at most two at a time.
- Request bodies: at most 1536 bytes (`413 PayloadTooLarge`), except the bitmap route.
- Timeouts: a request the main loop does not finish within 5 s (18 s for a capture)
  gets `504 Timeout`. The operation may still complete.

### Error envelope

Every non-2xx JSON response:

```json
{ "error": { "code": "Busy", "message": "Device is busy (Saving)" } }
```

| HTTP | `error.code` | Meaning |
|---|---|---|
| 400 | `InvalidArgument` | bad id, query, body or field range (the message says which) |
| 401 | `Unauthorized` | missing or wrong pairing code |
| 403 | `SetupNetworkOnly` | a setup route called from outside the setup network |
| 404 | `NotFound` | no such photo, video or saved network |
| 409 | `Busy` | another operation is running, or the state does not allow it |
| 409 | `NotAllowed` | not possible in the current state |
| 409 | `ErrorScreenActive` | text refused while the Fault screen is up |
| 409 | `Full` | six networks are saved already (setup) |
| 413 | `PayloadTooLarge` / `TextTooLong` | body over 1.5 KB, or text over 480 bytes |
| 416 | `RangeNotSatisfiable` (v2) | the `Range` starts past the end (section 8) |
| 429 | `TooManyAttempts` | locked out after wrong codes; `Retry-After` |
| 429 | `TooManyRequests` | `POST /api/pair/show` again within 15 s; `Retry-After` |
| 500 | `CaptureFailed` / `SaveFailed` / `MediaError` | the operation failed |
| 500 | `ResponseTooLarge` | a document did not fit the response buffer (a firmware bug) |
| 503 | `Fault` / `StorageNotReady` / `Unavailable` / `NotPaired` / `Starting` | not available now |
| 504 | `Timeout` | the main loop did not finish in time |
| 507 | `StorageFull` | not enough free space, or the id sequence is exhausted |

Unknown URIs get esp_http_server's own plain-text 404, not the envelope.

## 6. HTTP routes

| Route | Auth | Purpose |
|---|---|---|
| `GET /` | no | `{"name":"VisionX V1","apiVersion":2,"info":"/api/info"}` |
| `GET /api/info` | no | identity, versions, features |
| `POST /api/pair/show` | no | show the pairing code on the OLED (section 4) |
| `GET /api/status` | yes | device state snapshot |
| `POST /api/capture` | yes | take one photo |
| `GET /api/photos` | yes | photo list |
| `GET /api/photos/{id}` | yes | photo download |
| `GET /api/videos` | yes | video list |
| `GET /api/videos/{id}` | yes | video download |
| `POST /api/video/start` | yes | start a recording |
| `POST /api/video/stop` | yes | end it early |
| `POST /api/display` | yes | text on the OLED |
| `POST /api/display/bitmap` | yes | image pages on the OLED |
| `GET /api/network` | yes | saved networks, scan, link state |
| `POST /api/network/mode` | yes | network selection mode |
| `POST /api/network/scan` | yes | request a scan |
| `POST /api/network/internet-check` | yes | ping 8.8.8.8 |
| `POST /api/network/setup` | yes | open the setup network |
| `GET /setup`, `/api/setup/*` | setup network only | Wi-Fi provisioning (section 6.7) |
| `GET /ws` | message | WebSocket events (section 9) |
| `OPTIONS /*` | no | CORS preflight |

### 6.1 GET /api/info

```json
{ "name": "VisionX V1", "apiVersion": 2, "firmware": "1.5.0",
  "authRequired": true, "pairingCodeExists": true,
  "deviceId": "vx-a1b2c3d4e5f6", "cardId": "0123456789abcdef", "bootId": "9f8e7d6c",
  "displayWindowPages": 7, "displayTextMaxBytes": 480,
  "time": { "valid": true, "epochMs": 1765600000000 },
  "features": ["range", "crc32", "mediaIndex", "after", "analysisGuard"] }
```

- `deviceId` (1.5.0), `cardId`, `bootId`, `displayWindowPages`,
  `displayTextMaxBytes`, `time` and `features` are v2 fields.
- **`displayWindowPages` = 7**: the most pages of 3 lines × 21 characters that one
  `POST /api/display` answer window can carry. It is derived from the real buffers:
  - a page of pre-wrapped text is at most 3 × (21 + 1 for the `\n`) = 66 bytes;
  - the text buffer holds `kApiMaxTextLength` = 480 bytes plus a terminator:
    (480 + 1) / 66 = 7;
  - the display's own page store holds `DisplayManager::kMaxTextPages` = 8, so the
    smaller value, 7, applies.

  A `static_assert` in `ApiBridge.h` keeps this value in step with the buffers.
  Clients must size answer windows to it.
- `displayTextMaxBytes` (480) is the `text` limit of `POST /api/display`.

### 6.2 GET /api/status

A snapshot the main loop refreshes every 250 ms, so it never waits for a capture.
`503 Starting` before the first snapshot exists.

```json
{
  "apiVersion": 2,
  "device": { "state": "Idle", "uptimeMs": 123456, "firmware": "1.5.0", "bootId": "9f8e7d6c",
              "fault": "", "photosSaved": 3, "captureFailures": 0, "saveFailures": 0,
              "requestsRejected": 0, "lastPhotoId": 38, "lastVideoId": null,
              "recording": { "active": false, "stopping": false, "frames": 0,
                             "elapsedMs": 0, "durationMs": 0 } },
  "camera": { "state": "Ready", "lastError": "None", "captureFailures": 0, "sensorPid": 38 },
  "storage": { "state": "Ready", "lastResult": "Ok", "cardType": "Sdhc",
               "totalBytes": 31914983424, "freeBytes": 30700000000, "imageCount": 37,
               "lastSavedName": "IMG_000038.jpg", "videoCount": 2,
               "cardId": "0123456789abcdef", "metadataReady": true, "metadataErrors": 0 },
  "time": { "valid": true, "epochMs": 1765600000000 },
  "display": { "...": "..." },
  "input": { "touch": { "...": "..." }, "encoder": { "position": 4, "pressed": false } },
  "analysis": { "inFlight": false, "requests": 1, "ignoredWhileInFlight": 0 },
  "diagnostics": { "...": "..." },
  "network": { "wifi": {}, "selection": {}, "gateway": {}, "internet": {}, "mdns": {},
               "setup": {}, "clients": { "webSocket": 1, "lastRequestAgeMs": 0, "bluetooth": 0 } },
  "errors": { "warnings": 0, "errors": 1, "criticals": 0, "recent": [] }
}
```

| Field | Meaning |
|---|---|
| `device.state` | `Booting` `Idle` `Capturing` `Saving` `Transferring` `Recording` `Fault` |
| `device.bootId` (v2) | as in `/api/info` |
| `device.fault` | Fault reason text while in `Fault`, else `""` |
| `device.lastPhotoId` / `lastVideoId` | the last saved in this boot, or `null` |
| `device.recording` | progress of a recording; `stopping` after the stop request |
| `camera.state` | `NotInitialized` `Ready` `InitFailed` |
| `storage.state` | `NotMounted` `Ready` `MediaError` |
| `storage.totalBytes` / `freeBytes` / `imageCount` / `videoCount` | number or `null` |
| `storage.cardId` (v2) | as in `/api/info` |
| `storage.metadataReady` (v2) | `VXMETA` is usable this mount (index lines are appended) |
| `storage.metadataErrors` (v2) | metadata problems this boot (unreadable `CARD.ID`, failed index append, ...); media saves are never failed for them |
| `time` (v2) | section 7.4 |
| `display` | `state`, `lastError`, `panelFound`, `address` (60 = 0x3C) or `null`, `framesPresented`, `renderFailures`, `initFailures`, `recoveryAttempts`, `recoveries`, `retryDelayMs`, `textPaged`, `imageShown`, `answer {id, page, pages}` or `null`, `width`, `height` |
| `input.touch` | `state`, `lastError`, `polarityProvisional`, `gestures`, `edgesReplayed`, `edgeOverflows`, `droppedEvents`, `rejectedGlitches` |
| `analysis` | the `ANALYZE_MEDIA` in-flight guard (section 9.2) |
| `diagnostics` | `internalHeapFreeBytes`, `internalHeapMinFreeBytes`, `internalLargestFreeBlockBytes`, `psramFreeBytes` (`null` until first read), `stackFreeBytes {loop, http, ble}` (bytes never used; `null` when the task does not run), `loopMaxMs`, `loopStalls`, `loopStallThresholdMs` (200), `loopWatchdog` (`false`) |
| `network.wifi` | `state` (`Stopped` `StationIdle` `StationConnecting` `StationConnected` `AccessPointStarting` `AccessPointActive` `Failed`), `connected`, `ssid`, `ipv4`, `rssiDbm`, `channel`, `connectedForMs`, `reconnectCount`, `lastError` |
| `network.selection` | `mode` (`automatic` `phonePriority` `manual`), `manualSlot`, `policyState`, `savedCount`, `currentSlot`, `scanCount`, `waitRemainingMs` |
| `network.gateway` / `internet` / `mdns` / `setup` | router probe; internet check result; `{active, hostname}`; setup network `{phase, ssid}` (never the passphrase) |
| `network.clients` | WebSocket clients, age of the last HTTP request, authenticated Bluetooth clients |
| `errors.recent` | newest first, at most 8: `{sequence, timeMs, source, severity, event, code, codeName}` |

The worst-case status document (every number at its maximum, 8 recent errors, 32-byte
escaped SSIDs) measures 4,132 bytes on the host, with out-of-range enum values printed
as `Invalid`/`Unknown`; longer real enum names add at most a few hundred bytes. The
response buffers are 8 KB (HTTP) and 6 KB (Bluetooth). A 50-item photo
page measures 6,990 bytes and a 20-item video page 4,759 bytes at worst, inside the
8 KB HTTP buffer; the Bluetooth photo page (10 items) is 1,470 bytes.

### 6.3 POST /api/capture

No body. Runs the same flow as a touch double tap (`Idle` only). The response comes
after the save has finished or failed. The device's limit is 18 s; wait at least 20 s.

**200:**

```json
{ "photo": { "id": 38, "name": "IMG_000038.jpg", "sizeBytes": 48211,
             "crc32": "1a2b3c4d", "crcOffset": 0, "capturedAt": 1765600000000,
             "timeValid": true } }
```

Errors: 409 `Busy`, 503 `Fault`, 503 `StorageNotReady`, 500 `CaptureFailed`,
500 `SaveFailed` (no new file exists), 500 `MediaError` (the device enters Fault),
507 `StorageFull`, 504 `Timeout` (the photo may still have been saved; reconcile with
the list).

### 6.4 GET /api/photos and GET /api/videos (lists)

| Query | Photos | Videos | Rule |
|---|---|---|---|
| `before` | none | none | newest first: only ids below it (1 to 999999). Pass the last id you have for the next page. |
| `after` (v2) | none | none | **oldest first**: only ids above it (0 to 999999; 0 = from the start). Pass the last id you have for the next page. |
| `limit` | 12, max 50 | 10, max 20 | 1 to max |
| `offset` | `0` only | — | v1 compatibility; paging uses `before` / `after` |

- `before` and `after` together: `400 InvalidArgument`
  ("before and after cannot be combined"). Out of range: 400 with the range in the
  message.
- Without `after` the behaviour is exactly v1 (newest first).
- `more` is true when further items follow in the listing direction.
- `total` is the number of photos (videos) on the card.

```json
{ "total": 37, "offset": 0, "before": null, "after": null, "limit": 12, "more": true,
  "photos": [ { "id": 37, "name": "IMG_000037.jpg", "sizeBytes": 48211,
                "crc32": "1a2b3c4d", "crcOffset": 0, "capturedAt": 1765600000000,
                "timeValid": true } ] }
```

```json
{ "total": 2, "before": null, "after": 0, "limit": 10, "more": false,
  "videos": [ { "id": 1, "name": "VID_000001.avi", "sizeBytes": 812000, "width": 320,
                "height": 240, "frames": 78, "durationMs": 10012, "format": "avi-mjpeg",
                "crc32": "0a0b0c0d", "crcOffset": 224, "capturedAt": null,
                "timeValid": false } ] }
```

The v2 item fields (`crc32`, `crcOffset`, `capturedAt`, `timeValid`) are described
in section 7. The video list has no `offset` field. Each call scans the card's
directory once, and (v2) reads `MEDIA.IDX` once for the items of the page. Video
items with an unreadable AVI header are skipped.

Errors: 400 `InvalidArgument`, 503 `StorageNotReady`, 500 `MediaError`.

### 6.5 GET /api/photos/{id} and GET /api/videos/{id} (downloads)

- Photos: `Content-Type: image/jpeg`, `Content-Disposition: inline; filename="IMG_000037.jpg"`.
- Videos: `Content-Type: video/x-msvideo` (MJPEG in AVI, section 7.3),
  `filename="VID_000001.avi"`.
- `Cache-Control: no-cache`, `ETag: "<id>-<sizeBytes>"`. A matching `If-None-Match`
  gives `304 Not Modified`.
- v2: `Accept-Ranges: bytes` on every download response (200, 206, 304, 416) and
  `Range` support (section 8).
- `Access-Control-Expose-Headers: ETag, Content-Disposition, Content-Range, Accept-Ranges`.
- The body uses **chunked transfer encoding, never `Content-Length`** (section 8.3).
- The file is read in 8 KB blocks by the main loop. If it changes or cannot be read
  part-way, the connection is closed, so a short body never looks complete.

Errors (JSON envelope): 400 `InvalidArgument`, 404 `NotFound`, 503 `StorageNotReady`,
500 `MediaError`, 416 `RangeNotSatisfiable` (v2).

### 6.6 Video, display

**`POST /api/video/start`** `{"durationMs":10000}` (1000 to 30000, default 10000).
Needs `Idle`. Answers once recording has begun: `{"recording":true,"durationMs":10000}`.
The result follows as `VIDEO_COMPLETE` or `VIDEO_FAILED`. Errors: 409 `Busy`,
503 `Fault`, 503 `StorageNotReady`, 507 `StorageFull` (less than 4 MB free).

**`POST /api/video/stop`** ends the recording early: `{"ok":true}`. The file is
finalized by the next loop pass (`VIDEO_STOPPING`, then `VIDEO_COMPLETE`).

**`POST /api/display`**

| Field | Rule |
|---|---|
| `text` | required, at most 480 bytes of UTF-8; `""` clears. ASCII 5×7 font: typographic punctuation and accented Latin letters become ASCII, combining marks are dropped, other characters become `?`. |
| `durationMs` | 0 to 600000; 0 keeps the text until replaced |
| `requestId` | optional, 1 to 2147483647: the `ANALYZE_MEDIA` request this text answers (ends the in-flight guard when it matches) |
| `answerId` | optional, 1 to 2147483647: an answer window (pre-wrapped text) |
| `totalPages` | required with `answerId`, at most 2000 |
| `firstPage` | default 0 |
| `page` | default `firstPage`; `firstPage <= page < totalPages` |
| `manual` | default `true` (no automatic page turning) |

- Plain text that fits 4 lines of 21 characters is shown as is. Longer text is
  word-wrapped into pages of 3 lines plus a page indicator, at most 8 pages; pages turn
  every 4 s and the encoder scrolls.
- An **answer window** carries pre-wrapped lines of at most 21 characters joined with
  `\n`, 3 lines per page, at most `displayWindowPages` (7) pages. Whole-answer page `p`
  starts at line `p * 3`. When the wearer scrolls past the window the device sends
  `DISPLAY_PAGE_REQUEST`.
- **200:** `{"ok":true,"cleared":false,"pages":3,"truncatedOnDisplay":false}`.
  `pages` counts *paged* OLED pages (3 lines plus the page indicator): it is **0** when
  the text fits one screen (up to 4 lines, no indicator) and when it was cleared. A
  client that shows "screens" should count `max(pages, 1)` for non-empty text.
- Errors: 400 `InvalidArgument`, 413 `TextTooLong`, 409 `ErrorScreenActive`.

**`POST /api/display/bitmap?pages=N&durationMs=D`**: the body is exactly N × 1024
bytes (`application/octet-stream`), N 1 to 8. Each page is a 128 × 64 1-bit image in
the OLED's page layout (8 bands of 128 column bytes; band b covers rows 8b to 8b+7;
bit 0 is the top row). For scripts the font cannot shape (Devanagari, Telugu, ...).
**200:** `{"ok":true,"pages":N}`. 409 `Busy` if the transfer buffer is still lent to a
timed-out request after 5 s.

### 6.7 Network and Wi-Fi setup

No route accepts or returns a Wi-Fi password, except the setup route that adds one.

- **`GET /api/network`**: `mode`, `manualSlot`, the status's `wifi`, `selection`,
  `gateway`, `internet`, `mdns` objects, `saved[]`
  (`{slot, ssid, phoneHotspot, open, successes, current, gateway {latencyMs, lossPercent}|null, score|null}`)
  and `scan {id, networks[{ssid, rssiDbm, channel, secured, saved}]}`.
- **`POST /api/network/mode`**: `{"mode":"automatic"}`, `{"mode":"phonePriority"}` or
  `{"mode":"manual","slot":1}`. Not saved across reboots. 400 / 404 (empty slot).
- **`POST /api/network/scan`**: asks for a scan (at least 10 s apart). Read the result
  with `GET /api/network`.
- **`POST /api/network/internet-check`**: a 3-packet ping to 8.8.8.8; the result
  appears in `network.internet`. 503 `Unavailable` when not connected or already
  running.
- **`POST /api/network/setup`**: opens the WPA2 setup network
  `VisionX-Setup-XXXX` (a fresh 12-character password each time, shown on the OLED and
  the console only). The client loses the connection until setup ends.

On the setup network (`http://192.168.4.1/setup`), these routes answer only through
the setup access point (elsewhere `403 SetupNetworkOnly`); joining that WPA2 network
needs the password from the glasses, so physical access authorizes provisioning:

| Route | Body / result |
|---|---|
| `GET /setup` | the setup page (HTML) |
| `GET /api/setup/state` | like `GET /api/network` |
| `POST /api/setup/networks` | `{"ssid","password","phoneHotspot"}` → `{"ok":true,"slot":1}`; empty password = open network; 409 `Full` with six saved |
| `POST /api/setup/delete` | `{"slot":1}` |
| `POST /api/setup/rescan` | the setup network goes off for a few seconds and returns unchanged |
| `POST /api/setup/finish` | closes it; the glasses join the best saved network |

## 7. Media integrity and on-card metadata (v2)

### 7.1 Item fields

Every photo and video item (both lists, `POST /api/capture`, `CAPTURE_COMPLETE.photo`,
`VIDEO_COMPLETE.video`, and the Bluetooth equivalents) carries:

| Field | Value |
|---|---|
| `crc32` | 8 lowercase hex digits, or `null` when the card has no index line for this file |
| `crcOffset` | `0` for photos, `224` for videos, `null` with `crc32: null` |
| `capturedAt` | Unix epoch ms (UTC) at capture, or `null` when the clock was not valid |
| `timeValid` | `true` exactly when `capturedAt` is not `null` |

- **CRC-32** is IEEE 802.3 / zlib `crc32` (reflected polynomial `0xEDB88320`, initial
  value and final XOR `0xFFFFFFFF`): `"123456789"` gives `cbf43926`, the same as
  Node's `zlib.crc32`, Python's `zlib.crc32` and `crc32` in most tools. It covers the
  file bytes from `crcOffset` to the end of the file.
- **Photos** (`crcOffset 0`): the whole file, computed from the camera's frame buffer
  before the write. The write itself is verified by StorageManager (size check after
  `fsync`, then rename); the bytes are not read back for the CRC.
- **Videos** (`crcOffset 224`): the frame chunks and the `idx1` index, computed while
  they are written. Bytes 0 to 223 are the AVI header, which is rewritten when the
  recording stops; a client checks it by parsing the AVI instead (`RIFF`/`AVI `,
  `hdrl`, `movi` at byte 220, frame count, `idx1` entries).
- `crc32: null` is normal for files saved by older firmware, for files whose index
  append failed, and on a card whose `MEDIA.IDX` was deleted. Verify those by size and
  structure only.

### 7.2 Files on the card

```
/VISIONX/IMG_000001.jpg ...           photos
/VISIONX/VID_000001.avi ...           videos
/VISIONX/VXMETA/CARD.ID               cardId: 16 hex digits + "\n"
/VISIONX/VXMETA/MEDIA.IDX             append-only index, one line per saved file
```

- **CARD.ID** is created once (temporary `CARD.TMP`, `fsync`, rename that never
  replaces). An existing but malformed `CARD.ID` is never rewritten; `cardId` is then
  `null` and `storage.metadataErrors` counts it.
- **MEDIA.IDX** line format (version 1), written and synced **after** the file's
  verified rename:

  ```
  1,<p|v>,<id>,<sizeBytes>,<crc32 hex8>,<crcOffset>,<capturedAtEpochMs or 0>,<bootId hex8>\n
  ```

  Example: `1,p,42,48211,cbf43926,0,1767225600123,00c0ffee`. At most 72 bytes.
- Reading is strict: exactly 8 fields, version `1`, lowercase hex, id 1 to 999999,
  size within 32 bits, `crcOffset <= sizeBytes`. Invalid lines anywhere are skipped and
  counted. A **torn last line** (power lost during an append) is never used, even if
  the fragment happens to parse; the next append starts with a `\n` so the fragment
  stays a line of its own.
- A list item gets the **last** line whose kind, id **and** `sizeBytes` match the file.
- The firmware never deletes or rewrites media or index lines, and uses no NVS for
  media. The `VXMETA` directory is skipped by the photo and video scans.
- If `VXMETA` cannot be created or `MEDIA.IDX` cannot be read completely, saving still
  works: `metadataReady` is `false`, no lines are appended this mount, and ids follow
  the files only. A card I/O error while reading it is a card error like any other
  (`MediaError`).

### 7.3 Ids are never reused on a card

The next id of each kind is `max(highest id in MEDIA.IDX, highest existing file) + 1`,
decided when the card is mounted (`nextMediaId()`, host-tested). Deleting the newest
file and rebooting does not give its id out again. After 999999 the kind is exhausted
(`507 StorageFull`).

**Limitation:** if `MEDIA.IDX` itself is deleted, the rule falls back to the highest
existing file, so an id deleted from the top can be reused. `cardId` and the
`ETag "<id>-<size>"` together still make such a reuse detectable in most cases.

**AVI layout** (MJPEG in AVI 1.0, `lib/VideoFormat`): a 224-byte header (`movi`
FOURCC at byte 220), then one `00dc` chunk per JPEG frame (padded to even length),
then `idx1` with offsets relative to byte 220. 320 × 240, about 8 fps; the real frame
interval is measured and written at stop. Limits: 30 s, 300 frames or 32 MB per file.
A failed or interrupted recording leaves no `.avi`.

### 7.4 Time

- The glasses have no battery-backed clock. Once station Wi-Fi is connected the
  firmware starts SNTP once (`configTime(0, 0, "pool.ntp.org", "time.google.com",
  "time.cloudflare.com")`, UTC); lwIP keeps re-synchronising on its own.
- The time is **valid** only when it is at or after 2024-01-01T00:00:00Z. Before that
  (after every power-on until SNTP answers, or without internet) it is unknown.
- `time` in `/api/info` and `/api/status`: `{"valid":true,"epochMs":<now>}` or
  `{"valid":false,"epochMs":null}`. `epochMs` is the snapshot's clock reading plus the
  uptime elapsed since that snapshot (at most about 250 ms old).
- `capturedAt` is the time of the capture (photos) or the start of the recording
  (videos), or `null`. **The device never invents a time.** Clients that need a time
  for an item without one should use their own receipt time and mark it as such.

## 8. Range downloads (v2)

### 8.1 Rules

| Request | Answer |
|---|---|
| no `Range` | `200`, the whole file |
| `Range: bytes=N-` | `206`, bytes N to the end, `Content-Range: bytes N-<size-1>/<size>` |
| `Range: bytes=N-M` | `206`, bytes N to M (M past the end is clamped to the last byte), `Content-Range: bytes N-M/<size>` |
| N >= size, or N > M | `416 RangeNotSatisfiable` (JSON envelope) with `Content-Range: bytes */<size>` |
| several ranges, a suffix range (`bytes=-500`), any other unit, junk, numbers over 18 digits, a header over 63 bytes | ignored: `200` with the whole file |
| `If-Range` that is not the current `ETag` | `Range` ignored: `200` with the whole file |
| `If-None-Match` equal to the `ETag` | `304`, before `Range` is considered |

The unit is case-insensitive and surrounding blanks are allowed. Parsing and the
decision are pure functions (`lib/ApiFormat/HttpRange`, host-tested). The bytes are
read with the same 8 KB chunk requests as a full download, starting at N; the bytes
before N are not read.

### 8.2 Resuming (client recipe)

1. Keep a partial file and the `ETag` of the response it came from.
2. Ask for `Range: bytes=<partial size>-` with `If-Range: <ETag>`.
3. Accept only `206` with `Content-Range: bytes <partial size>-<size-1>/<size>`
   where `<size>` equals `sizeBytes` from the list. Anything else (`200`, another
   range or size): start again from 0.
4. When complete: check the size, then `crc32` over `[crcOffset, end)` when it is not
   `null`, then the JPEG or AVI structure, then rename into place.

### 8.3 Content-Length decision

The body is sent with **chunked transfer encoding** (`httpd_resp_send_chunk`) and no
`Content-Length`, for 200 and 206 alike. Evidence, from `esp_http_server.h` in the
pinned framework (Arduino-ESP32 2.0.17 / ESP-IDF 4.4):

- `httpd_resp_send_chunk()` is the only streaming send that writes the status line and
  the headers set with `httpd_resp_set_hdr()`, and it "will use chunked-encoding".
- `httpd_resp_send()` sets `Content-Length` but needs the whole body in one buffer
  (files are up to 32 MB; RAM per request is one 8 KB chunk).
- `httpd_send()` is a raw socket write: "all essential header, eg. HTTP version,
  Status Code, Content Type and Length, Encoding, etc. will have to be constructed
  manually", and it may send only part of the buffer. Using it would mean rebuilding
  the whole response head (status, CORS, `Vary`, `ETag`, `Content-Disposition`,
  `Content-Range`, `Accept-Ranges`) by hand and a partial-send loop, outside the
  server's own response path, with no board to test it against browsers and URLSession.

That is not safe enough for a release, so chunked encoding stays. **Clients must not
rely on `Content-Length`**; they verify with `sizeBytes`, `Content-Range` and
`crc32`. `304` and `416` responses have no body to stream and carry the server's own
`Content-Length`.

## 9. WebSocket events

`ws://<device>/ws`, at most 4 clients, authenticated as in section 4. The device sends
JSON text frames. The client may send the text `ping`; the device answers
`{"event":"PONG"}`. Events are queued for connected clients only (16 at most; the
oldest are dropped). **A client that was offline must reconcile by listing**
(`after=` for new items, a full listing now and then).

Every queued event has `event`, `timeMs` (uptime) and `source` (`device`, `touch`,
`encoder`, `dashboard` or `phone`). The two direct replies to one socket,
`AUTH_FAILED` and `PONG`, are only `{"event":...}` (fixtures `ws_auth_failed.json`,
`ws_pong.json`).

### 9.1 Event table

| `event` | Extra fields | When |
|---|---|---|
| `DEVICE_CONNECTED` | `apiVersion`, `firmware`, `deviceId`, `cardId` (v2), `bootId` (v2) | right after authentication |
| `AUTH_FAILED` | — | the auth message was missing or wrong; the socket closes |
| `PONG` | — | answer to `ping` |
| `WIFI_CONNECTED` / `WIFI_DISCONNECTED` | `ssid` | the connection changed |
| `CAPTURE_COMPLETE` | `photo {id, name, sizeBytes, crc32, crcOffset, capturedAt, timeValid}` | a photo was saved, from any source |
| `CAPTURE_FAILED` | `stage` (`camera`/`save`), `code` | a capture or save failed |
| `STORAGE_ERROR` | `code` | a save failed on the card |
| `ANALYZE_MEDIA` | `photoId`\|null, `videoId`\|null, `requestId`, `bootId` | encoder long press: the wearer asks for an AI analysis of the newest media |
| `DISPLAY_UPDATE` | `cleared`, `text` (first 47 bytes), `pages` | the OLED text changed |
| `DISPLAY_PAGE_REQUEST` | `answerId`, `page`, `direction` | the wearer scrolled past an answer window |
| `ENCODER_ROTATION` | `delta`, `position` | the encoder turned |
| `ENCODER_CLICK` | — | short press (informational; it triggers nothing in 1.5.0) |
| `ENCODER_LONG_PRESS` | — | 800 ms press; `ANALYZE_MEDIA` follows unless in Fault or guarded |
| `VIDEO_STARTED` | `durationMs` | a recording began |
| `VIDEO_STOPPING` | `elapsedMs` | stop requested; the file is being finalized |
| `VIDEO_COMPLETE` | `video {id, name, sizeBytes, durationMs, frames, crc32, crcOffset, capturedAt, timeValid}` | the AVI was finalized |
| `VIDEO_FAILED` | `stage` (`camera`/`storage`), `code` | the recording failed; no file exists |

`DEVICE_DISCONNECTED` is generated by clients when the socket closes; the device
cannot send it.

### 9.2 Analysis requests

- One analysis at a time. After `ANALYZE_MEDIA`, further long presses send nothing
  (OLED "Already analysing", counted in `analysis.ignoredWhileInFlight`) until the
  first of: a `POST /api/display` (or Bluetooth `display`) with the matching
  `requestId`, or any answer window; no companion connected any more (no WebSocket and
  no authenticated Bluetooth client); 120 s.
- Both WebSocket and Bluetooth clients receive the event. Clients must dedupe by
  `deviceId:bootId:requestId` and answer with `requestId` set.

## 10. Bluetooth LE

Details of the GATT layout, link security and VXB2 framing are in
`lib/BleLink/README.md`. In short:

- LE Secure Connections with bonding and MITM protection; the 6-digit passkey is shown
  on the OLED. Request and Response characteristics need an encrypted link.
- Requests `{"v":1,"id":<1-65535>,"op":"...",...}`; responses
  `{"id":..,"ok":true,"result":..}` or
  `{"id":..,"ok":false,"status":<HTTP status>,"error":{"code","message"}[,"retryAfterS"]}`
  with the same codes as HTTP. Events are the WebSocket event JSON, sent after `auth`.

| op | Before auth | Fields | Result |
|---|---|---|---|
| `info` | yes | — | the `/api/info` document (v2 fields included) + `"transport":"ble","protocol":1,"framing":2` |
| `ping` | yes | — | `{"pong":true}` |
| `auth` | yes | `token` | `{"authenticated":true}`; then `DEVICE_CONNECTED` |
| `status` | no | — | the `/api/status` document |
| `capture` | no | — | `{"photo":{...}}` with the v2 item fields |
| `display` | no | as `POST /api/display` | as HTTP |
| `videoStart` / `videoStop` | no | `durationMs` | as HTTP |
| `photos` | no | `before` **or** `after` (v2), `limit` 1 to 10 | the `/api/photos` document |

Media downloads, videos lists, bitmaps, network settings and setup stay on Wi-Fi.

## 11. Compatibility

### A v1 client against this firmware

Works unchanged:
- every v1 field keeps its name, type and meaning;
- new fields and the `time` object only add to existing documents;
- lists without `after` behave exactly as before;
- downloads without `Range` are byte-identical (with an extra `Accept-Ranges` header).

The only visible differences:
- `apiVersion` is 2. A client that **rejects** anything but 1 must be updated (the v1
  `API.md` listed `apiVersion` "must be 1" among the status fields a dashboard checks);
- media items carry four more fields.

### A v2 client against older firmware (`apiVersion: 1`)

- Use v1 behaviour: newest-first paging with `before`, full downloads, no CRC checks
  (verify by size and structure), keys without `cardId`.
- Do not send `after` or `Range` (older firmware ignores `after` and returns the
  newest page, and ignores `Range` with a full `200`).
- Tell the user that integrity checks and resumable sync need firmware 1.5.0.

### Recommended sync (v2)

- Key each original by `deviceId~cardId~kind~id`.
- Discover new items with `after=<highest id seen>` (oldest first, follow `more`), and
  reconcile with a full newest-first listing from time to time (deleted files, a
  changed card).
- One transfer at a time per device. Resume with `Range` (section 8.2). Verify size,
  then `crc32`, then structure, then rename atomically.
- Never delete on the device; the card stays the authoritative original.

## 12. Security notes

- HTTP is unencrypted (no TLS on the ESP32). Anyone who can capture traffic on the same
  network can read the pairing code from a request. Use trusted networks; rotate with
  `auth new` if needed.
- The pairing code and Wi-Fi passwords are in NVS without flash encryption: anyone
  holding the board can read them.
- `POST /api/pair/show` reveals nothing over the network; it only lights the OLED,
  rate-limited to once per 15 s.
- `deviceId`, `cardId` and `bootId` are identifiers, not secrets; `/api/info` is public.
