# BleLink (Module 24, firmware 1.3.0-dev)

A Bluetooth LE GATT service next to Wi-Fi. It serves the website's Bluetooth
transport (`~/Documents/VisionX_V1_Companion`, `src/transport/BLETransport.ts`)
with a subset of the HTTP API:
- status
- live events
- capture
- OLED text
- video start/stop
- the photo list

Media files, OLED image pages, Wi-Fi settings and setup stay on Wi-Fi.

| Part | File | State |
|---|---|---|
| Framing (VXB2) | `BleFraming.h/.cpp` | Implemented; host-tested (`test_ble_link`) |
| Frame transfer (outbound retries/abort, inbound drops) | `BleTransfer.h/.cpp` | Implemented; host-tested (`test_ble_link`) |
| Request protocol | `BleSession.h/.cpp` | Implemented; host-tested against a fake backend |
| GATT server, worker task, passkey display | `BleLink.h/.cpp` | Implemented; **compiled only**, not run on the board |

## Feasibility (audit, 2026-11-01)

- **Stack:** the pinned framework (Arduino-ESP32 2.0.17, `espressif32@6.9.0`) ships a precompiled ESP-IDF configuration for the S3 with these enabled:
  - Bluedroid BLE: `CONFIG_BT_ENABLED`, `CONFIG_BT_BLUEDROID_ENABLED`, `CONFIG_BT_BLE_ENABLED`
  - the GATT server: `CONFIG_BT_GATTS_ENABLE`
  - the Security Manager: `CONFIG_BT_BLE_SMP_ENABLE`
  - Wi-Fi/BLE software coexistence: `CONFIG_SW_COEXIST_ENABLE`

  The bundled Arduino `BLE` library is used. No build flag, board setting, partition or framework version changed.
- **Memory (measured at build time):**
  - Static RAM: 92,548 B → 123,540 B (+31 KB).
  - Flash: 926,489 B → 1,523,381 B (+597 KB) of a 3,342,336 B app partition.
  - Bluedroid also allocates heap at `BLEDevice::init()`, mostly internal RAM. Typically that is several tens of KB, but **it has not been measured on this board**.
  - `begin()` starts BLE only if at least `config::kBleMinFreeInternalHeap` (80 KB) of internal heap is free. It logs the free heap before and after: `Bluetooth LE on ...: internal heap A -> B bytes`, or `Bluetooth LE off: <reason>`.
  - **Startup order:** `main.cpp` calls `begin()` once, from `loop()`, in the first loop pass in which `HttpApi::running()` is true. The heap check therefore runs after the Wi-Fi driver and the HTTP server have taken their memory.
  - **When that is:** the controller starts the HTTP server on the first Wi-Fi connection, or when the setup network opens. That is 10 s after boot with no saved network, or after 5 min without a connection (recovery).
  - **If the HTTP server never starts** (`httpd_start` fails; the controller retries it on the next connection): Bluetooth waits for it and is not started without that check. If `begin()` fails (heap too low, allocation failure), Bluetooth stays off until the next boot: no retries.
  - **Start order inside `begin()`** (`BleStartup`, host-tested): worker task, then the Bluetooth stack (checked with `esp_bluedroid_get_status()`, because `BLEDevice::init()` returns nothing and marks itself initialized before starting), then the GATT service, then advertising, last. A failed step deletes the worker and frees the queue and session, so nothing is advertised that cannot answer; `status().notStartedReason` names the step ("worker task not created", "Bluetooth stack did not start", "GATT service not created"). After a stack or service failure the Bluetooth stack itself is not torn down (the Arduino BLE library cannot start again in the same boot); it stays idle without advertising.
- **Camera and PSRAM:** camera frame buffers stay in PSRAM. BLE does not use PSRAM in this configuration (`CONFIG_BT_ALLOCATION_FROM_SPIRAM_FIRST` is off).
- **Coexistence:** Wi-Fi and BLE share the 2.4 GHz radio by time slicing. Expect lower Wi-Fi throughput while a BLE link is active; the effect on video frame rate is **unmeasured**.
- **MTU and payload:** the firmware requests ATT MTU 517 (`config::kBleMtu`); the central decides.
  - One frame (header included) is at most `ble::maxFrameForMtu(mtu)` = min(MTU − 3, 512) bytes in **both** directions; 512 is the largest ATT attribute value. Inbound writes up to 512 bytes are accepted; the website writes at most min(512, MTU − 3). With MTU 517 a frame is 512 bytes (508 payload).
  - With the minimum MTU (23) a frame has 16 payload bytes. A full status (about 2 KB) is then about 130 notifications.
  - Media transfer over BLE was rejected: tens of KB/s at best, shared with Wi-Fi.

## GATT layout (stable UUIDs)

| Characteristic | UUID | Properties | Access |
|---|---|---|---|
| Service | `06dacb59-9c74-4e1e-b56a-25455179ed5a` | primary | — |
| Info | `12eeae5a-9ed6-46d0-8c43-e27e7eb1910b` | read | open: `{"service":"VisionX","name","firmware","protocol":1,"framing":2,"mtu"}`, no secrets |
| Request | `d49d89fc-1f3e-4322-8cdc-8bd157ad8102` | write, write without response | encrypted + MITM |
| Response | `01e1018a-01f9-42dd-815a-d7e837ef3c17` | notify (CCCD write encrypted + MITM) | encrypted + MITM |

The service UUID is advertised with the name `VisionX` (`config::kBleDeviceName`). One central at a time; advertising restarts 200 ms after a disconnect.

## Security

- **Link layer:** LE Secure Connections with bonding and MITM protection.
  - IO capability is DisplayOnly: the stack generates a 6-digit passkey, and the main loop shows it on the OLED for 60 s ("Bluetooth pairing code: nnnnnn"). The user enters it in the phone's or computer's pairing prompt.
  - The firmware asks for encryption on connect (`setEncryptionLevel`), and the Request/Response characteristics refuse unencrypted access.
  - `config::kBleRequireMitm = false` switches to encrypted "Just Works" pairing. That has no MITM protection, and is only for operating systems whose pairing prompt cannot take a passkey.
- **Application layer:** the HTTP API's pairing code (`DeviceAuth`), through the same spinlock as HttpApi (`authLockEnter/Exit`, now in `EspAuthStorage`).
  - It has the same per-client lockout; Bluetooth counts as one client.
  - The code is kept for the session and checked again before every command and before events are forwarded (each worker pass), so `auth new` also ends the session of a client that only listens; it then gets a 401 message (id 0) and no more events.
  - It is wiped (`secureZero`) on disconnect and never logged.
- **Validation:** every frame and request is checked (version, flags, counters, sizes, JSON fields, value ranges as in HttpApi) before anything runs.

## Framing: VXB2 (framing version 2)

One GATT write or notification carries one frame:

| Byte | Meaning |
|---|---|
| 0 | `(2 << 4) \| flags`: bit 0 START, bit 1 END, bits 2–3 reserved (0) |
| 1 | message counter (the same in every frame of one message) |
| 2–3 | fragment index, big-endian: 0 in the START frame, then +1 per frame (at most 65,536 frames) |
| 4… | payload, at least 1 byte |

**Message rules:**
- A message is the payloads from START (index 0) to END, with consecutive indices.
- Any of these drops a partial message: a continuation without its START or with another counter, an index ahead of the next one (a **missing** or late fragment), an index behind it or the START again (a **duplicate**), a START with index ≠ 0, a reserved bit, another version, or overflow (requests: 1 KB). The device answers one `FramingError` response; the rest of that message is discarded quietly until the next START.
- A partial message older than 3 s is dropped.
- **Version change (2026-11-02):** version 1 (2-byte header, no index) could complete a message with a lost middle frame. It is no longer accepted, in either direction. The Info characteristic reports `"framing":2`; the website refuses glasses without it ("FramingMismatch"). Firmware and website must be updated together.

**Shared vector:** `{"v":1,"id":1,"op":"ping"}` (26 bytes) at a 20-byte frame limit gives the frames `21 07 00 00 <16 bytes>` and `22 07 00 01 <10 bytes>`. Both the firmware test and the website test check this, plus the same missing / duplicate / out-of-order cases.

**Cross-check with the website:** `tools/ble_crosscheck/run_crosscheck.py <companion repo>` builds this BleFraming on the host and runs the website's `framing.ts` under Node, then checks both directions: byte-identical frames for 272 message / frame-size / counter cases and the shared vector, each side's frames reassembled by the other, 15 error scenarios (missing, duplicate, out-of-order, lost final, orphan continuation, other versions, reserved bits, too large) with the expected result on both sides, and a seeded differential fuzz of damaged frame streams. Software only: no Bluetooth radio is involved.

**Transfer (`BleTransfer`, host-tested):**
- **Outbound:** each notification is tried up to 5 times (20 ms apart when the stack reports congestion). If a frame still fails, the rest of that message is **not** sent. The next message has a new counter and starts with a START frame; the website drops the unfinished one when it arrives. Counted as `txMessagesAborted` (with `txLastFailedFrame`).
- **Inbound:** the Bluetooth task never waits. A written frame that does not fit the 6-deep queue (or has an invalid length) is dropped and counted (`rxFramesDropped`). Each queued frame carries the drop count at the time it was queued, so the worker abandons the message at exactly the point where frames went missing, answers `FramingError` ("Frames were lost …"), and never completes it from the frames around the gap. A lost last frame is found as soon as the queue is empty.
- Messages refused by the reassembler are counted as `rxFramingErrors`. The main loop prints the three counts to the serial log whenever one changes.
- **Counters across tasks:** `rxFramesDropped` is a lock-free `std::atomic<uint32_t>` (written by the Bluetooth callback, which therefore never waits on a lock; a `static_assert` requires it to be lock-free). `rxFramingErrors`, `txMessagesAborted` and `txLastFailedFrame` are written by the worker task and copied by `status()` under one `portMUX` spinlock, so a snapshot never pairs an abort count with another abort's frame index. No Bluetooth callback takes that lock.

## Protocol v1

Request `{"v":1,"id":<1-65535>,"op":"…", …}`.

**Responses:**
- Success: `{"id":…,"ok":true,"result":…}`.
- Error: `{"id":…,"ok":false,"status":<HTTP status>,"error":{"code","message"}[,"retryAfterS"]}`. Codes and messages come from `apiStatusError()`, the table HttpApi uses.

**Events:** `{"event":…}`, exactly the WebSocket event JSON (`writeEventJson`). After a successful `auth` the device sends `DEVICE_CONNECTED`.

| op | Before auth | Fields | Result (same JSON as HTTP) |
|---|---|---|---|
| `info` | yes | — | `/api/info` + `"transport":"ble","protocol":1,"framing":2` (the two versions as on Info, from the same `writeBleVersionFields()`) |
| `ping` | yes | — | `{"pong":true}` |
| `auth` | yes | `token` | `{"authenticated":true}`; 401 Unauthorized, 429 TooManyAttempts (+`retryAfterS`), 503 NotPaired |
| `status` | no | — | `/api/status` |
| `capture` | no | — | `{"photo":{id,name,sizeBytes}}`; 409 Busy "(state)" |
| `display` | no | `text` (≤ 480 bytes; "" clears), `durationMs` 0–600000 | `{"ok","cleared","pages","truncatedOnDisplay"}`; 413 TextTooLong; 409 ErrorScreenActive |
| `videoStart` | no | `durationMs` 1000–30000 | `{"recording":true,"durationMs"}` |
| `videoStop` | no | — | `{"ok":true}` |
| `photos` | no | `before` or `after` (v2), `limit` 1–10 | `/api/photos` list (metadata only) |

Anything else: 400 `UnknownOperation`. A wrong `v`: 400 `UnsupportedVersion`.

## Threads

| Context | Does |
|---|---|
| Bluedroid callbacks (BT task) | copy written frames into a 6-deep queue (never waiting; a frame that does not fit is dropped and counted); set connect/MTU/passkey flags; build the Info value when a client reads it (`onRead`), so only this task ever writes it |
| `vx_ble` worker (core 0, priority 1, 8 KB stack) | reassembles, calls `BleSession` (which blocks on `ApiBridge::call` like the HTTP task), sends notifications (paced, retried when the stack reports congestion; a frame that fails every retry ends its message), forwards events from ApiBridge's Bluetooth ring |
| main loop (`main.cpp`) | `begin()` once after the HTTP server runs; then `update()`: shows the passkey and the pairing result on the OLED |

**ApiBridge (additive):**
- It gains `setBleClient()` and `takeBleEvent()`, an 8-event ring filled only while a Bluetooth client is authenticated.
- `ApiClientActivity.bleClients` is reported as `network.clients.bluetooth` in `/api/status`.
- An authenticated Bluetooth client counts as a dashboard for analysis requests: the controller shows "No dashboard connected" only when there is neither a WebSocket nor a Bluetooth client.

## Changes in 1.5.0 (2026-12-16)

- `display`: optional `requestId` (1-2147483647), as in `POST /api/display`; a matching one ends the encoder's analysis in-flight guard. `ANALYZE_MEDIA` events carry `bootId`, and `DEVICE_CONNECTED` (sent after authentication) carries `deviceId`.
- No BLE mirror of `POST /api/pair/show`: a Bluetooth client must first bond at the link layer with the passkey shown on the OLED, so it never needs the API code shown separately.
- `GET status` over BLE returns the same document as HTTP, including the new `diagnostics` (where `stackFreeBytes.ble` is this module's worker task, `vx_ble`).
- Compiled; not run on the board.

## Protocol v2 (1.5.0, 2026-12-16)

- `info` now writes the same members as `GET /api/info` (`writeInfoFields`: `apiVersion` 2, `deviceId`, `cardId`, `bootId`, `displayWindowPages`, `displayTextMaxBytes`, `time`, `features`), from the controller's snapshot, plus `transport`, `protocol`, `framing`. Before the first snapshot `deviceId`/`cardId`/`bootId` are `null`.
- `capture` returns the photo with `crc32`, `crcOffset`, `capturedAt`, `timeValid`; `CAPTURE_COMPLETE` / `VIDEO_COMPLETE` events carry them (the same `writeEventJson`).
- `photos` accepts `after` (0-999999, oldest first) through the shared `checkListPaging()`; `before` together with `after` gives 400 `InvalidArgument` "before and after cannot be combined".
- `DEVICE_CONNECTED` after `auth` adds `cardId` and `bootId` (`gHelloSnapshot`, a static, read on the worker task).
- `protocol` (1) and `framing` (2) are unchanged: the request format did not change, only documents gained fields.
- Host-tested (`test_ble_link` 29/29); compiled; not run on the board.

## Contract fixtures (Part 5, 2026-12-16)

- **Shared writers.** `capture`, `display` and `videoStart` results now come from the shared writers `writeCaptureJson`, `writeDisplayResultJson` and `writeVideoStartJson`. They are the same functions `HttpApi` uses, and the bytes are identical to before.
- **Display parsing is unchanged.** It keeps its own messages.
- **Pinned outputs.** `test_contract` drives `BleSession` with a fake backend and pins `info`, the error envelope, `auth`, `capture`, `photos` with `after`, the before+after 400, `display` and `status` in `test/contract/device/ble_*.json`.
