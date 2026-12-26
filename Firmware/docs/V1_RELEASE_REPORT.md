# VisionX V1 release report (2026-12-16)

**Status: software-complete, hardware-unverified.**
- Every V1 feature is implemented in the firmware and the Mac Companion and passes host
  tests, builds and simulated end-to-end runs.
- Nothing has been flashed or run on the glasses.
- The real Gemini API has not been exercised.

The next step is the hardware session in `HARDWARE_ACCEPTANCE.md`. It needs you to flash
the firmware, and it needs your consent for the one billed Gemini check.

## 1. What V1 does

| Requirement | Implementation | Verified by |
|---|---|---|
| Double tap → photo; a triple tap never photographs | Stage 1a touch classifier; a GPIO edge interrupt feeds a lock-free ring of edges | host tests (incl. mutation testing); **not on hardware** |
| Single tap: no action (future wake); triple tap: no action (future sleep); 4+ taps discarded | classifier, logged only | host tests |
| 1 s hold toggles recording, once per hold | classifier + video recorder | host tests |
| Photo saved to microSD with metadata | temp file, fsync, rename; card ID and append-only media index; CRC-32; capture time from SNTP or `null` | host tests |
| Automatic Mac sync with integrity, resume and dedupe | Companion sync v2: persistent queue; `Range` resume; size → CRC → structure; atomic commit; one transfer at a time; pauses while recording | integration + e2e |
| Encoder long press → AI on the selected media | `ANALYZE_MEDIA` with `bootId` + `requestId`; firmware in-flight guard ("Already analysing"); Companion dedupe on `deviceId:bootId:requestId` | host + integration + e2e |
| Default selection: latest 3 photos + latest video, configurable; manual selection wins | global default → prompt override → request keys → one-use manual selection | integration + e2e |
| Video analysis | AVI parse, at most 8 frames in time order | integration |
| One AI provider: Google Gemini | hardened adapter: documented error mapping, at most one retry, 18 MB cap, `thinkingLevel` LOW; key in the macOS Keychain only | fake Gemini only; **real API not tested** |
| OLED: summary first, then the full answer, paged | summary-first window stream sized by `displayWindowPages` (7); `DISPLAY_PAGE_REQUEST` paging; re-send | integration + e2e + cross-repo contract test |
| Encoder: clockwise = down; short press and rotation never send requests | controller rules | host tests |
| Simple discovery, pairing and reconnection | `visionx.local` / `_visionx._tcp`; the code is shown on the OLED (`POST /api/pair/show`) and stored in the Keychain; wrong-device check before the code is sent | integration + e2e |
| Five-section website | Overview, Media Library, Prompt Studio, Connection & AI Settings, AI History | 147 web tests + e2e (Chromium, WebKit) |
| Mac replaceable by a phone without a protocol redesign | host-independent protocol v2 (`PROTOCOL.md`) + conformance fixtures | design + contract tests (`MOBILE_MIGRATION.md`) |

## 2. Commits

All on `feature/v1-complete` in each repository. Each part was verified independently
before it was committed.

| Part | Firmware (`VisionX-ESP32`) | Companion (`VisionX_V1_Companion`) |
|---|---|---|
| Touch foundation (Stage 1a) | `513322c` classifier, `f528dfa` docs | n/a |
| 1. Core firmware and device connectivity | `43cc5fa` (1.5.0) | n/a |
| 2. Device communication and media sync | `afd9391` | `aff626c` |
| 3. AI engine and OLED delivery | (no firmware change needed) | `a1ec781` |
| 4. Companion website | n/a | `305969a` |
| 5. Integration, reliability and release | `9a8e492` (+ this hash record) | `3b26567` |

**Recovery points, unchanged throughout:**
- `release/v1` and the tag `pre-v1-final` in both repos (firmware `3218ce0`, Companion
  `e76978c`);
- `wip/stage1-full` (`7ef4ba4`, firmware);
- the pre-V1 firmware images in `~/Documents/VisionX-builds/`.

**Standalone export:** the generated single-file firmware is at
`~/Documents/PlatformIO/Projects/VisionX-V1-Standalone/src/main.cpp`. It is
regenerated from the final firmware tree and builds with 0 warnings.

## 3. Deliverables

| Deliverable | Where |
|---|---|
| Firmware source | `VisionX-ESP32` (`feature/v1-complete`) |
| Companion source | `VisionX_V1_Companion` (`feature/v1-complete`) |
| Generated standalone firmware | `~/Documents/PlatformIO/Projects/VisionX-V1-Standalone` |
| Build and flash instructions (firmware) | `docs/BUILD_AND_FLASH.md` |
| Install and start instructions (Companion) | Companion `docs/START.md`, `README.md` |
| Device protocol | `docs/PROTOCOL.md` (apiVersion 2) |
| AI provider setup | Companion `docs/GEMINI_SETUP.md` |
| Hardware wiring and properties | `docs/HARDWARE.md` |
| Consolidated hardware acceptance checklist | `docs/HARDWARE_ACCEPTANCE.md` (with HW-1…20 in `HARDWARE.md` and C-1…9 in Companion `docs/HARDWARE_ACCEPTANCE_COMPANION.md`) |
| Read-only hardware check script | Companion `scripts/hw-acceptance.mjs` |
| Test evidence | `docs/TEST_EVIDENCE.md`, `docs/TEST_LOG.md`, Companion `docs/TEST_MATRIX.md` |
| Known limitations | section 6 below |
| Future mobile migration plan | `docs/MOBILE_MIGRATION.md` |
| This report | `docs/V1_RELEASE_REPORT.md` |

## 4. Architecture in one page

- **Glasses** (XIAO ESP32-S3 Sense, firmware 1.5.0):
  - camera, microSD, OLED, TTP223 touch, rotary encoder;
  - HTTP + WebSocket on Wi-Fi, and Bluetooth LE.
  - The main loop owns all hardware. HTTP and Bluetooth requests go through a
    single-slot bridge.
  - The card is the authoritative original: nothing ever deletes on it.
- **Companion** (Mac, Node ≥ 20.19):
  - a gateway process (Express + ws) that holds the only device WebSocket, the media
    library, the AI job queue and the Gemini key (Keychain);
  - a React website served by the gateway, on this computer, or on phones in the LAN
    with the pairing code over HTTPS.
- **One request, end to end:**
  1. The encoder long press sends `ANALYZE_MEDIA`.
  2. The gateway creates a job, which waits for the media to finish syncing.
  3. It sends the selected photos and frames to Gemini.
  4. It parses `SUMMARY:` (or derives a summary).
  5. It sends summary pages, then the answer, in 7-page windows with the `requestId`.
  6. The glasses page locally and ask for the next window.

## 5. Security posture

- **The Gemini key** lives only in the macOS Keychain on the Mac running the gateway.
  - It is never in the firmware, the frontend, browser storage, WebSocket messages,
    logs or git.
  - It is sent only to Google, in the `x-goog-api-key` header, with redirects refused.
- **The pairing code:**
  - It is created on the glasses and shown on the OLED only (`pair/show` never returns
    it).
  - On the Mac it is stored in the Keychain and never sent to glasses whose `deviceId`
    differs.
  - In the browser it is held in tab-only session storage (see limitations).
- **Access:** every gateway route needs this computer or the pairing code. Key, test
  and settings routes are this-computer-only.
- **Device-side limits** (`PROTOCOL.md` §12): HTTP to the glasses is unencrypted, and
  NVS is not flash-encrypted. Use trusted networks.
- **Development incident (disclosed):** during Part 3, one test could have read the
  stored Gemini key and made a free model lookup at Google. It was fixed, and test
  guards now make it impossible. Details are in `TEST_EVIDENCE.md`, "Real API".

## 6. Known limitations

**Hardware and firmware**
- **Nothing has been run on the board.** Unverified, with a configurable constant each:
  - pin wiring;
  - TTP223 polarity and output mode;
  - encoder direction;
  - OLED controller, address and contrast;
  - the SD card.
- **The loop watchdog is not enabled.** The prebuilt task watchdog would panic after
  5 s, and some blocking SD operations have no upper bound. Loop stalls are measured
  and reported in `/api/status` instead.
- **The analysis guard can stay set up to 120 s.** It holds while a Bluetooth client
  stays connected without answering, and then clears after 120 s.
- **`pair/show` is refused while the Fault screen is up.**
- **The media index (`MEDIA.IDX`) is never compacted.** Its growth is small (one line
  per file).
- **The CPU cost of CRC on large videos is unmeasured.**
- **Downloads use chunked encoding with no `Content-Length`.** Clients verify by listed
  size, `Content-Range` and CRC.
- **Several pairs of glasses on one network all claim `visionx.local`.** Clients should
  use the `_visionx._tcp` TXT `id`.
- **No battery reporting.**

**Companion**
- **Unconfirmed Gemini facts:**
  - the split between quota and rate-limit errors relies on detail formats Google does
    not document;
  - image input for the Gemini 3.x models is not stated on Google's model page;
  - the default model's image support is documented.
- **Request limits:** at most 18 images per request (6 photos + 12 frames), and only
  the latest video. The 503/504 retry waits a fixed 1 s.
- **The internet check cannot detect a captive portal.**
- **History keeps only the newest 200 jobs.**
- **Firmware older than 1.5.0** sends no `requestId`, so it gets no dedupe and no guard.
- **Thumbnails need macOS `sips`.** Elsewhere the grid shows placeholders.
- **The pairing code stays in the browser's tab-only session storage** on this
  computer. That computer can already read it from the gateway, so removing it would
  add no protection.
- **Two companions with automatic answers on** would both answer one request. Keep
  automatic answers on one host (`MOBILE_MIGRATION.md` §6).
- **Restarts during a sync or a job** are covered by integration tests, not by e2e
  screen checks.
- **The 1.0 library migration matched entries by name and size.**

## 7. What is needed from you

1. **Flash** the firmware yourself (`BUILD_AND_FLASH.md` section 6). No agent ever
   flashes, erases, touches NVS or eFuses.
2. **Run the hardware session** in `HARDWARE_ACCEPTANCE.md`.
   - Part A checks the TTP223 wiring by meter first; the session stops there if the
     module differs from the firmware's provisional assumption.
   - Part B is your critical path.
3. **Decide on the billed Gemini check** (B5). It uses your own key, already stored in
   the Keychain, or entered under Connection & AI Settings.
4. **Review and merge** `feature/v1-complete` into `release/v1` when satisfied. Until
   then, `release/v1` and `pre-v1-final` stay as they are.
