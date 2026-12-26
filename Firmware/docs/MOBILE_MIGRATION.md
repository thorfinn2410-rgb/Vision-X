# VisionX V1: moving the companion from the Mac to a phone

Status: a plan. Nothing in this document is implemented or tested on a phone.

The V1 host is the Mac Companion (`VisionX_V1_Companion`). It is built so that a
mobile companion can replace it **without changing the firmware protocol**. This
document lists:
- what the host does today;
- which parts are fixed by the device protocol and which are host code;
- the order to build a phone host in;
- the two places where running two hosts at once needs care.

The contract is `docs/PROTOCOL.md` (apiVersion 2, firmware 1.5.0). The conformance
fixtures (section 5) are what a new host must pass.

## 1. What the host does in V1

| Responsibility | Mac Companion today | Defined by |
|---|---|---|
| Find the glasses | `visionx.local`, or a typed address; mDNS `_visionx._tcp` with TXT `id`/`api`/`fw` | PROTOCOL §2 |
| Pair | `POST /api/pair/show` → the wearer reads the code on the OLED → the code is checked with `GET /api/status` → stored in the macOS Keychain | PROTOCOL §4 |
| Wrong-device protection | compares `/api/info` `deviceId` before sending the stored code | PROTOCOL §4 |
| Events | one authenticated WebSocket, reconnect with 1–30 s back-off and jitter | PROTOCOL §9 |
| Media sync | `after=` discovery plus periodic reconcile; one transfer at a time; `Range` resume; size → CRC → structure verification; atomic commit; pauses while the glasses record | PROTOCOL §7, §8, §11 |
| Library identity | `deviceId~cardId~kind~id` | PROTOCOL §3 |
| AI requests | `ANALYZE_MEDIA` → job (dedupe on `deviceId:bootId:requestId`) → media selection → Gemini → summary + full answer | PROTOCOL §9.2; host logic |
| OLED delivery | summary pages first, then the answer, in windows of `displayWindowPages` (7) pages; `DISPLAY_PAGE_REQUEST` paging; `requestId` on every display call | PROTOCOL §6.6, §9 |
| API key | the user's own Gemini key in the macOS Keychain, used only by the gateway process | host |
| UI | five-section website (Overview, Media Library, Prompt Studio, Connection & AI Settings, AI History) | host |

Everything in the "Defined by PROTOCOL" rows is already independent of the Mac. A
phone host talks to the same routes, events and fields.

## 2. What a phone host can reuse

- **The protocol, unchanged.** HTTP, the WebSocket, and Bluetooth LE GATT (status,
  events, capture, display, video start/stop, photo list) all already exist in
  firmware 1.5.0.
- **The host-independent logic in the Companion,** as reference implementations
  with tests. These modules are plain JavaScript. A React Native host could adapt
  them; a Swift or Kotlin host re-implements them and proves equality with the
  same fixtures.
  - `server/oled/text.js`: folding, word wrap, the summary-first page stream,
    window sizing.
  - `server/ai/prompt.js`: the prompt with the `SUMMARY:` instruction, the summary
    parser and its fallback.
  - `server/ai/selection.js` and the selection order in `server/ai/jobs.js`:
    manual (used once) → request → prompt override → global default.
  - `server/media/avi.js`: AVI walk and frame extraction (at most 8 frames, 64 MB
    cap).
  - `lib/Common/Crc32.h` in the firmware: CRC-32 (zlib), with `crcOffset` for
    videos.
- **The data.** The microSD card is the authoritative original. A phone host can
  build its own library from the card by listing and syncing. The Mac library does
  not need migrating, because keys are the same on both hosts. AI history can be
  exported from `jobs.json` if wanted.

## 3. What is different on a phone

These are host constraints, not protocol changes. Verify each on the target OS
version before building on it.

- **Background execution.** A WebSocket is not kept alive when the app is in the
  background. Bluetooth LE is the transport meant for that:
  - the glasses send every event (including `ANALYZE_MEDIA` and
    `DISPLAY_PAGE_REQUEST`) to authenticated Bluetooth clients;
  - they accept `display` over Bluetooth, with the same `requestId` rule as HTTP.

  A phone host can therefore answer an AI request from the background over
  Bluetooth. It still needs Wi-Fi to download media (section 4).
- **Downloads need Wi-Fi.** Bluetooth carries the photo list but no media bytes.
  The phone and the glasses must share a network:
  - the same Wi-Fi network; or
  - the phone's hotspot. The firmware has a `phonePriority` network selection mode,
    `network.selection.mode`.

  mDNS can be unreliable on hotspots. The phone can read the glasses' address from
  the Bluetooth `status` op (`network.wifi.ipv4`) and fall back to it.
- **Pairing over Bluetooth.** The phone first bonds at the link layer with the
  6-digit passkey the OLED shows, then authenticates with the same pairing code
  (PROTOCOL §10). `POST /api/pair/show` (Wi-Fi) shows the pairing code; there is no
  Bluetooth mirror of it. A phone that starts on Bluetooth only reads the code from
  the OLED after a Wi-Fi `pair/show`, or from the USB console (`auth show`).
- **Secrets.** Keep the Mac's rule: the user's Gemini key lives in the platform's
  secure storage (iOS Keychain / Android Keystore-backed storage). It must never be
  compiled into the app and never sent to the glasses. The same applies to the
  pairing code.
- **Plain HTTP.** The glasses serve HTTP without TLS (PROTOCOL §12). The phone app
  needs a platform exception for local-network cleartext to the glasses' address,
  plus the local-network permission where the OS requires one.

## 4. Build order for a phone host

Each step is useful on its own and ends with the conformance fixtures passing for
what it covers.

1. **Connect.**
   - Discovery (`_visionx._tcp`, TXT `id`), `GET /api/info`, `pair/show`.
   - Code entry, the wrong-device check, and secure storage.
   - Status over Wi-Fi and Bluetooth.
2. **Events.** The WebSocket in the foreground; Bluetooth bonding, auth and events
   in the background. Reconnect with back-off; reconcile by listing after every
   reconnect.
3. **Sync.** A persistent queue, `after=` discovery, `Range` resume, size → CRC →
   structure checks, atomic commit, pause while recording, one transfer at a time.
4. **AI and OLED delivery.**
   - Dedupe on `deviceId:bootId:requestId`; "Already analysing".
   - Media selection, Gemini, summary.
   - The summary-first window stream, `DISPLAY_PAGE_REQUEST` paging, re-send.
5. **UI.** The five sections, adapted to a phone.
6. **Switch over.** Run the phone as the only answering host (section 6), then
   retire the Mac or keep it as a viewer.

## 5. Conformance fixtures

The two repositories exchange fixtures, so any host can prove it speaks the
protocol the way the firmware does:
- **Firmware → host:** `VisionX-ESP32/test/contract/device/`, the firmware's real
  serialized output, with a `MANIFEST.json`. It covers info, status, list pages
  (including `after=`), error bodies, the `pair/show` 202 body, the display
  response, and the WebSocket events.
- **Host → firmware:** `VisionX_V1_Companion/test/fixtures/contract/display_requests.json`,
  the exact `POST /api/display` bodies of the summary-first stream, with the pages
  and lines each must produce. The firmware's native test feeds them through its
  real parser and display code.

A phone host should:
- parse every device fixture with its own models;
- produce byte-identical `display_requests.json` bodies from its own layout code
  for the same inputs.

## 6. Running two hosts at once

The firmware sends `ANALYZE_MEDIA` to every connected client. It has no notion of a
"primary" host.
- **Rule:** let exactly one host answer. The Mac Companion's auto-answer switch
  (Connection & AI Settings) is that setting; a phone host needs the same switch.
- **What happens otherwise:**
  - two hosts with auto-answer on both run a job and both write to the OLED;
  - the guard clears on the first matching `requestId`;
  - the second answer replaces the first on the display;
  - and both calls are billed.
- **Sync is safe on several hosts.** Each host keeps its own copy, and nothing is
  ever deleted on the glasses.

**A future firmware option, not needed for the switch:** a host "claims" analysis
requests, for example with an `answering` flag on the WebSocket/Bluetooth auth
message, and the firmware sends `ANALYZE_MEDIA` only to the claiming client. It
would be additive (a new optional field), so V1 hosts keep working.

## 7. What does not change

- No firmware change is required for a phone host.
- Routes, events, identifiers, pairing, the analysis guard, and the display window
  size all stay as they are in PROTOCOL.md.
- The card format (`/VISIONX`, `VXMETA/CARD.ID`, `MEDIA.IDX`) stays the same, so a
  card filled while the Mac was the host syncs to a phone with the same keys.
