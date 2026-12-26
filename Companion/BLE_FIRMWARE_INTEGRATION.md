# Bluetooth LE: firmware and website integration

**Status (2026-11-01):** implemented on both sides; **not verified on hardware**.

| Part | Where | State |
|---|---|---|
| GATT service, framing, request protocol | firmware 1.3.0-dev, `~/Documents/VisionX-ESP32/lib/BleLink` | Compiled (0 warnings). Framing (VXB2), transfer and protocol host-tested (`test_ble_link`, 27 tests). Framing cross-checked against this website's `framing.ts` (`tools/ble_crosscheck`, both directions). **Not flashed, not run on the board** |
| Web Bluetooth transport | `src/transport/BLETransport.ts`, `src/transport/ble/framing.ts` | Unit-tested against a **simulated** device (`src/test/fakeBluetooth.ts`); never connected to the real glasses |
| UI | Overview selector **Wi-Fi \| Bluetooth**, Wi-Fi-only notices, Diagnostics (versions, MTU, link counters) | Component-tested |

Until the hardware checks at the end pass, treat Bluetooth as untested.

## What Bluetooth carries (and what needs Wi-Fi)

| Function | Bluetooth | Wi-Fi |
|---|---|---|
| Status (same JSON as `/api/status`) | yes, polled every 6 s | yes, every 3 s |
| Live events (same JSON as the WebSocket) | yes | yes |
| Capture photo | yes | yes |
| OLED text (≤ 480 bytes) and clear | yes | yes |
| Video start / stop | yes | yes |
| Photo list (metadata, ≤ 10 per page) | yes (firmware); the website's Media tab still asks for Wi-Fi | yes |
| Photo and video files, previews, downloads | **no**: too slow (tens of KB/s at best, sharing the radio with Wi-Fi) | yes |
| OLED image pages (Hindi, Telugu, …) | **no** (up to 8 KB) | yes |
| Wi-Fi status, scan, mode, setup network | **no** | yes |
| Background operation (gateway answers the glasses) | **no**: the gateway uses Wi-Fi | yes |
| AI analysis of a glasses photo | **no** (needs the photo file) | yes |

The website shows "… needs the Wi-Fi connection" with a **Switch to Wi-Fi** button wherever this applies.

## Browser and OS support

Checked on 2026-11-01 against the W3C Web Bluetooth CG [implementation status](https://github.com/WebBluetoothCG/web-bluetooth/blob/main/implementation-status.md). Check again before relying on it.

| Browser | Web Bluetooth | Notes |
|---|---|---|
| Chrome / Edge on Android (6+) | yes | needs a secure page: `https://…` from the gateway (`npm run cert`, `VISIONX_HTTPS=1`) |
| Chrome / Edge on macOS, Windows, ChromeOS | yes | `http://localhost:8000` counts as secure |
| Chrome on Linux | partial | not supported by this project; may work |
| Safari (macOS, iOS, iPadOS), every iPhone/iPad browser | **no** | WebKit does not implement Web Bluetooth. Use Wi-Fi |
| Firefox | **no** | Use Wi-Fi |

The website detects support (`navigator.bluetooth`, secure context, `getAvailability()`) and explains why Bluetooth is unavailable instead of offering it.

## GATT service (firmware `lib/BleLink`)

| Attribute | UUID | Properties | Access |
|---|---|---|---|
| VisionX service | `06dacb59-9c74-4e1e-b56a-25455179ed5a` | primary, advertised with the name `VisionX` | — |
| Info | `12eeae5a-9ed6-46d0-8c43-e27e7eb1910b` | read | open; JSON `{"service":"VisionX","name","firmware","protocol":1,"framing":2,"mtu"}`; no secrets |
| Request | `d49d89fc-1f3e-4322-8cdc-8bd157ad8102` | write, write without response | encrypted, MITM-protected |
| Response | `01e1018a-01f9-42dd-815a-d7e837ef3c17` | notify | encrypted, MITM-protected (CCCD write too) |

These UUIDs are fixed: firmware and website use the same constants. They are random version-4 UUIDs, not Bluetooth SIG assignments.

## Pairing and authentication

1. **Link layer:** LE Secure Connections with bonding and MITM protection.
   - When the website enables notifications (the first encrypted access), the operating system starts pairing.
   - The glasses show a **6-digit passkey on the OLED** for 60 s, and you type it into the system prompt.
   - A wrong or cancelled passkey leaves the link unencrypted, and the device refuses requests.
   - Firmware option `config::kBleRequireMitm = false` switches to encrypted "Just Works" pairing (no MITM protection), only for systems that cannot enter a passkey.
2. **Application layer:** the same 24-character pairing code as Wi-Fi.
   - The website sends `{"op":"auth","token":…}` before the first command; the firmware checks it with `DeviceAuth`.
   - The lockout is the same: 5 wrong codes, then 30 s doubling to 10 min.
   - `auth new` ends Bluetooth sessions too.
   - The code is never logged; it is wiped on disconnect.

## Framing (VXB2, framing version 2)

Each GATT write or notification is one frame:

| Byte | Meaning |
|---|---|
| 0 | `0x20 \| flags`: version 2; bit 0 START, bit 1 END; bits 2–3 reserved (0) |
| 1 | message counter |
| 2–3 | fragment index, big-endian: 0 in the START frame, then +1 per frame |
| 4… | payload (≥ 1 byte) |

**Message rules:**
- A message is the payloads from START (index 0) to END with consecutive indices, as UTF-8 JSON.
- These drop a partial message: a missing fragment (index ahead), a duplicate (index behind, or the START again), a continuation without START or with another counter, a START with index ≠ 0, another version, a reserved bit, or one that is too large. The firmware answers one `FramingError`; later frames of that message are discarded quietly.
- A sender that cannot deliver a frame stops that message. A new START (new counter) replaces an unfinished message.
- **Frame size:** min(ATT MTU − 3, 512) bytes, header included, in both directions (`maxFrameForMtu()`). The website reads the negotiated MTU from Info after connecting; 20 bytes until known.
- **Limits:** requests ≤ 1 KB; responses up to the firmware's 6 KB status buffer.
- **Version check:** Info carries `"framing":2`. The website refuses glasses that report another value or none (older firmware) with `FramingMismatch` and disconnects. Version 1 (2-byte header, no index; firmware f7078c1 and earlier) is not compatible: update firmware and website together. The session's `info` response repeats `"protocol"` and `"framing"` (separate fields, written by the same firmware function as Info); a value different from this website's is refused with `ProtocolMismatch` / `FramingMismatch` and the connection closed. Firmware 1813081 sent no `"framing"` there, which is accepted (Info was already checked).

**Shared test vector:** `{"v":1,"id":1,"op":"ping"}` (26 bytes) at a 20-byte frame limit gives `21 07 00 00 ‹16 bytes›` and `22 07 00 01 ‹10 bytes›`. Both the firmware test (`test_ble_link`) and the website test (`src/transport/ble/ble.test.ts`) check it, plus the same missing / duplicate / out-of-order cases.

## Request protocol v1

- **Request:** `{"v":1,"id":1-65535,"op":"…", …fields}`. The website sends one request at a time.
- **Success:** `{"id":…,"ok":true,"result":…}`. The result is the same JSON as the HTTP endpoint.
- **Error:** `{"id":…,"ok":false,"status":409,"error":{"code":"Busy","message":"…"}[,"retryAfterS":n]}`. Status and code come from the firmware's shared `apiStatusError()` table, so the website interprets them with the same function as HTTP errors (`apiErrorFrom`).
- **Event:** `{"event":"CAPTURE_COMPLETE",…}`, exactly the WebSocket event. `DEVICE_CONNECTED` follows a successful `auth`.

| op | Before auth | Fields | HTTP equivalent |
|---|---|---|---|
| `info` | yes | — | `GET /api/info` (+ `transport`, `protocol`, `framing`) |
| `ping` | yes | — | — |
| `auth` | yes | `token` | Bearer header |
| `status` | no | — | `GET /api/status` |
| `capture` | no | — | `POST /api/capture` |
| `display` | no | `text`, `durationMs` | `POST /api/display` |
| `videoStart` | no | `durationMs` | `POST /api/video/start` |
| `videoStop` | no | — | `POST /api/video/stop` |
| `photos` | no | `before`, `limit` (1–10) | `GET /api/photos` |

The firmware runs every command through `ApiBridge`, so the controller handles it exactly like the HTTP request. The Wi-Fi HTTP API is unchanged.

## Reconnection

- **Website:**
  - When the link drops (`gattserverdisconnected`), every pending request fails with "connection lost", and listeners are removed.
  - The website reconnects to the same device without the chooser, with back-off from 1 s doubling to 30 s.
  - After reconnecting it sends `auth` again and reloads status and lists (resync), because the firmware does not queue events.
  - If the code is refused, it asks for pairing again.
- **Firmware:**
  - The session resets and the code is wiped.
  - Advertising restarts 200 ms after a disconnect; the bond is kept.
- **Limit:** a page the browser suspends (screen off, app switched) cannot keep the link. It reconnects when shown again.

## Resources (firmware)

- **Measured at build time:** static RAM +31 KB, flash +597 KB (1.52 MB of a 3.34 MB app partition).
- **Heap at runtime:** not measured.
  - Bluedroid allocates from internal RAM at start. BLE starts only if at least 80 KB of internal heap is free, and the serial log prints the heap before and after.
  - One worker task (8 KB stack), a 6-frame queue, and 7 KB of static buffers.

## Hardware checks required before relying on Bluetooth

See `docs/TEST_LOG.md` in the firmware repository ("Hardware acceptance tests for 1.3.0-dev"):
- discovery, passkey pairing and its refusal, the pairing code and lockout
- status, text, capture and video over BLE, and events over BLE
- reconnecting out of range and after a power cycle
- Wi-Fi and video frame rate with BLE connected
- an hour-long heap stability test
- the full 1.2 Wi-Fi test list with BLE enabled
