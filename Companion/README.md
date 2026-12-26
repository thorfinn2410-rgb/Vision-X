# VisionX V1 Companion

The companion website for the VisionX V1 smart glasses (XIAO ESP32-S3 Sense,
OV2640, 0.96" I2C OLED, microSD, rotary encoder, TTP223 touch). It talks to
the glasses' firmware (`~/Documents/VisionX-ESP32`, HTTP API v1) in two ways:
- **over Wi-Fi**, through a local Node.js gateway that also works with the
  browser closed;
- **over Bluetooth LE**, directly from the browser (firmware **1.3.0-dev** or
  newer; **1.4.0** for the V1 controls and answer paging).

For image analysis it calls **Google Gemini** (the only AI provider since
1.1; the model is chosen in Settings) through the local gateway, with an API
key that stays on this computer. Setup: [docs/GEMINI_SETUP.md](docs/GEMINI_SETUP.md).

Five sections (a sidebar on wide screens, a tab strip on phones). Links to
the 1.0 sections still work: `#camera` opens Overview (quick capture),
`#display` and `#diagnostics` open Connection & AI Settings at the OLED test
and the diagnostics, `#device`, `#library`, `#studio` and `#jobs` open their
new sections.

| Section | What it does |
|---|---|
| **Overview** | **Status rows**, each from its own source with its own state and age, never merged into one "OK": glasses (including **wrong glasses** at the paired address), media sync, internet, Google Gemini reachable, API key accepted, current job. **Alerts** (the glasses' problems, the gateway's AI notices with **Dismiss**). The **glasses**: name, address, device ID, firmware, API version, state, microSD, battery only if reported (it is not yet). The **sync queue** (waiting, downloading, verifying, failed, damaged) with the file being copied and its progress. The **current AI job** with its elapsed time and **Cancel**. **Quick capture**: photo, video start/stop. |
| **Media Library** | The **Mac copy** of the glasses' photos and videos (see [Media library](#media-library)): small lazy-loaded thumbnails (never the full file in the grid), newest or oldest first, search, kind and sync-status filters, **damaged** badge and filter. Item view with metadata (size, CRC-32, capture time and whether the glasses' clock was set, card ID, source, SHA-256), download, retry, video preview as evenly spaced frames, and **Remove Mac copy** after a confirmation (the microSD original stays). **Multi-select** → **Analyze now** (a job with exactly those items) or **Use for the next request** (the one-use manual selection, also used by the next long press). |
| **Prompt Studio** | The Gemini model in use and its last test. **Prompts:** 7 built-in profiles plus your own; create, rename, edit, duplicate, reset, delete (a deleted built-in stays deleted until **Restore**); choose the **active** prompt (the encoder long press uses it) and the default. Each prompt either uses the global media default ("Default") or overrides it (latest 0–6 photos, the latest video, 1–12 frames). **Preview** shows the exact instructions, text and the media the selection rules pick now (read fresh before every run); **Run** creates a job, shown step by step. |
| **Connection & AI Settings** | **Pairing** (address, `visionx.local` by default; **Show code on glasses**; the code; **Remember on this computer**; wrong-glasses notice; **Unpair**), the **glasses' Wi-Fi**, **Open on your phone**, **AI provider** (Google Gemini: model, API key: save, replace, test, remove; last test and notices), **AI defaults** (the global media selection, analysis and media-wait timeouts), **Answers on the glasses** (automatic answers on/off, the gateway's connection and processor), the **OLED test** (text editor with the device's own line breaks and pages; Hindi, Telugu and other scripts as 128×64 image pages over Wi-Fi), and **Diagnostics** from the glasses' own status (heap, PSRAM, task stacks, main-loop stalls, OLED recovery, touch edge overflows, counters, recent errors, the Wi-Fi link, inputs; over Bluetooth the link counters, MTU and framing). "Unavailable" while not connected, never zeros. |
| **AI History** | Every job: encoder long presses, Prompt Studio runs and Media Library requests. Filters by state, source (glasses or website) and date. The summary first, then the full answer with copy, the exact prompt snapshot, model, the media used (links to the Media Library) and frame times, duration, the glasses delivery and error details, cancel while running, **Send to glasses again** (for a completed answer or one that was not shown), and **Rerun** after a confirmation that it calls Google Gemini again (optionally with another model). |

Only the visible section reads its data (plus a light status poll every
15 s, 3 s on Overview); polling stops while the browser tab is hidden.

Only what the firmware reports is shown: no battery level (not measured
yet), no camera preview, no settings the firmware does not have. The
firmware's Bluetooth transfer counters (dropped frames, aborted
notifications) go to its USB serial log only, so the website shows its own
link counters and says so.

> **Status (2026-12-06, V1 release audit; AI engine updated 2026-12-16 for 1.1: Gemini only):**
> - **Software checks pass:**
>   - type checks and the production build
>   - 220 automated tests (119 frontend; 101 gateway: AI jobs, media library, Prompt Studio, OLED paging, AVI frames, AI providers, HTTPS)
>   - 128 browser checks in Chromium and WebKit, desktop and phone size
>   - the firmware/website VXB2 framing cross-check (308 checks, both directions; last run 2026-11-04, Bluetooth code unchanged since)
>   - 1.1 AI engine: job lifecycle, media selection, summary-first OLED delivery and Gemini error handling (see [Testing](#testing) for the current counts)
> - **Against stand-ins only:** these ran against a **mock device**, a
>   **simulated** Bluetooth device and a **fake Gemini API**
>   (`scripts/fake-gemini.mjs`, a local server answering in the documented
>   formats).
> - **Not done yet:**
>   - testing against the real glasses, Wi-Fi or Bluetooth
>   - a real Gemini API call (planned with the user's key, with consent)
>   - a real phone
>
>   See [Testing](#testing).

## Features and the firmware API

Every control maps to a firmware endpoint (`lib/HttpApi/HttpApi.cpp`) or a
Bluetooth operation (`lib/BleLink/BleSession.cpp`). Both need the pairing
code, except `info` (and `ping` over Bluetooth).

| Feature | Wi-Fi (HTTP through the gateway) | Bluetooth (op) | Section |
|---|---|---|---|
| Device information | `GET /api/info` (no code) | `info` (+ `protocol`, `framing`) | Overview, Diagnostics |
| Status, counters, recent errors | `GET /api/status` (every 3 s) | `status` | all |
| Live events | `WS /ws` (one gateway connection) | notifications | Overview, Camera, Media |
| Capture a photo | `POST /api/capture` | `capture` | Overview, Camera |
| Start / stop video | `POST /api/video/start` `{durationMs}` / `POST /api/video/stop` | `videoStart` / `videoStop` | Overview, Camera |
| OLED text / clear | `POST /api/display` `{text, durationMs}` | `display` | Display |
| OLED image pages | `POST /api/display/bitmap?pages=&durationMs=` | — (Wi-Fi only) | Display |
| Photo and video lists | `GET /api/photos`, `GET /api/videos` (`before`, `limit` ≤ 50 / 20) | `photos` (the website does not use it) | Storage & Media, AI Prompt |
| Photo and video files | `GET /api/photos/{id}`, `GET /api/videos/{id}` | — (Wi-Fi only) | Camera, Storage & Media, AI Prompt |
| Glasses Wi-Fi | `GET /api/network`, `POST /api/network/mode`, `/scan`, `/internet-check`, `/setup` | — (Wi-Fi only) | Settings |

**Not in the firmware, so not in the website:** battery level, camera
preview or image settings, deleting or renaming files, OLED brightness,
turning Bluetooth on or off, changing the pairing code over the network
(`auth new` on the USB console only). The setup-network endpoints
(`/setup`, `/api/setup/*`) are served only on the glasses' own setup network
and are opened there directly, not through the gateway.

**Errors:** the firmware's codes are shown in words: `Unauthorized`,
`TooManyAttempts` (with the `retryAfterS` countdown), `NotPaired`, `Busy`,
`Fault`, `StorageNotReady`, `StorageFull`, `CaptureFailed`, `SaveFailed`,
`Starting`; over Bluetooth also `FramingError` (the glasses refused frames),
`ProtocolMismatch` / `FramingMismatch` (incompatible firmware; the
connection is closed before any request) and link timeouts.

## How it fits together

```
Browser or phone (React)                         ┌──── Bluetooth LE (Chrome/Edge only) ───┐
   │  same origin: /gateway, /device/api/*, /device/ws, /ai/*                               │
   ▼                                                                                        ▼
Local Node.js server (the gateway; npm start or the macOS LaunchAgent)               ESP32 GATT service
   ├─ HTTP proxy ──────────► ESP32  http://<glasses>/api/*   (allowlisted; Bearer <pairing code>)
   ├─ ONE WebSocket ───────► ESP32  ws://<glasses>/ws        (shared by every browser tab and phone)
   ├─ media library ───────► GET /api/photos|videos[/{id}]  → <state>/Media (a verified copy; the card is never changed)
   ├─ AI jobs              ANALYZE_MEDIA / website / rerun → media selection → active prompt → summary-first paged POST /api/display
   └─ AI service ─ HTTPS ──► Google Gemini generateContent (x-goog-api-key header)
                             (the key from the macOS Keychain or a 0600 file; server only)
```

- **The browser never calls the ESP32 over Wi-Fi directly.** It needs no CORS
  entry in the firmware, and the AI key never reaches the browser.
- **One event connection:** the firmware accepts at most 4 WebSocket clients,
  so the gateway keeps one authenticated connection and fans the events out.
  - **Heartbeat:** `ping` every 15 s; a connection silent for 25 s is replaced.
  - **Reconnect:** back-off from 1 s doubling to 30 s.
  - **Duplicates:** identical events are dropped.
  - **Missed events:** after every reconnect the pages re-read the status and
    lists, because the firmware does not keep events for absent clients.
- **The gateway is not an open proxy:**
  - **Devices:** it forwards only to a private-network address (or a `*.local`
    name resolving to one) that answers `GET /api/info` as "VisionX V1".
  - **Endpoints:** only the firmware's endpoints, with their methods, query
    keys and size limits.
- **The glasses work on their own.** Camera, storage, recording, the OLED and
  the controls never depend on the website or the gateway.

## Requirements

- **Node.js 20.19 or newer** (22 LTS recommended).
  - This Mac had none, so one was installed in `~/.local/node` (official
    build, checksum verified).
  - Use it with `export PATH="$HOME/.local/node/bin:$PATH"`, or install
    Node.js from https://nodejs.org.
- **Firmware:** 1.2.0-dev or newer for Wi-Fi; **1.3.0-dev** for Bluetooth.
  - The glasses and this computer must be on the same Wi-Fi network for
    Wi-Fi features.
- **For AI analysis:** a Google Gemini API key (see
  [docs/GEMINI_SETUP.md](docs/GEMINI_SETUP.md)).

## Install and run

```sh
cd ~/Documents/VisionX_V1_Companion
npm install
cp .env.example .env        # then edit .env
npm run build               # type-check and build the website into dist/
npm start                   # website + gateway: http://localhost:8000
```

**Development, with live reload (this computer only):**

```sh
npm run dev                 # Vite on http://localhost:8000, gateway on :8787
```

**Try it without the glasses (MOCK device, not the real firmware):**

```sh
npm run mock-device                               # terminal 1: a stand-in on 127.0.0.1:8090
VISIONX_ALLOW_LOOPBACK_DEVICE=1 npm start         # terminal 2
# Overview → Wi-Fi → address 127.0.0.1:8090 → Connect; the mock prints its pairing code
```

The mock's photos and videos are synthetic; nothing it does proves the
glasses behave the same way.

**Checks:**

```sh
npm test                    # unit, component, gateway, background and HTTPS tests (Vitest)
npm run typecheck           # TypeScript (frontend) + JSDoc type check (server)
npx playwright install chromium webkit   # once
npm run e2e                 # browser checks against the mock device (needs npm run build)
```

**One gateway at a time:**
- A second `npm start` (or one next to the LaunchAgent) prints "another
  gateway is already running" and exits.
- The lock is `gateway.lock` in the state folder (`~/Library/Application
  Support/VisionX Companion`).

## Connect to the glasses

### Over Wi-Fi

1. **Address:** on **Overview**, choose **Wi-Fi**. Enter the glasses'
   address (`visionx.local`, or the IP address shown on the OLED and by
   `status` on the USB console), then press **Connect**.
2. **Pairing code:** the page asks for it. Two ways to see it:
   - long-press the touch sensor, and the OLED shows it for 60 s;
   - type `auth show` on the USB console.
3. **Pair.**
   - **Wrong codes:** after 5 wrong codes the glasses refuse codes for 30 s,
     doubling up to 10 min.
   - **Shared lockout:** all browsers and phones reach the glasses through the
     gateway, so wrong codes count together.
4. **Connected:** the indicator shows **Connected · Live events on**.
   - **Revoking:** `auth new` on the console replaces the code. Pages and
     the background processor stop using the old one and ask again.

### Over Bluetooth LE

1. **Choose:** on **Overview**, choose **Bluetooth**, press **Choose
   glasses…** and pick **VisionX**.
2. **Bluetooth pairing (first time):** the system asks for a 6-digit code.
   The glasses show it on the OLED ("Bluetooth pairing code").
3. **Pair:** enter the glasses' pairing code as for Wi-Fi.

**Browser support** (checked 2026-11-01 against the
[W3C implementation status](https://github.com/WebBluetoothCG/web-bluetooth/blob/main/implementation-status.md);
check again before relying on it):

| Browser | Bluetooth here |
|---|---|
| Chrome / Edge on macOS, Windows, ChromeOS | yes (`http://localhost` is secure) |
| Chrome / Edge on Android | yes, **only over HTTPS** (see [HTTPS](#https-on-a-phone)) |
| Chrome on Linux | partial upstream support; not supported here |
| Safari (macOS, iPhone, iPad), every iOS browser, Firefox | **no**: these browsers have no Web Bluetooth. Use Wi-Fi |

The page detects support and says why Bluetooth is unavailable.

**What Bluetooth does (and what needs Wi-Fi):**
- **Over Bluetooth:** status, live events, capture, OLED text, and video
  start/stop.
- **Wi-Fi only:**
  - photo and video files (previews, downloads)
  - OLED image pages for non-Latin scripts
  - Wi-Fi settings and setup
  - background operation
  - AI analysis of the glasses' photos and videos

Each of these shows "… needs the Wi-Fi connection" with a **Switch to Wi-Fi**
button. Details: [BLE_FIRMWARE_INTEGRATION.md](BLE_FIRMWARE_INTEGRATION.md).

### First Wi-Fi setup (glasses not on any network yet)

1. **Setup network:** with no saved network, the glasses open a WPA2 network
   **`VisionX-Setup-XXXX`** after about 10 s. Its password is on the OLED.
2. **Join and open:** join it with a phone or laptop and open
   **http://192.168.4.1/setup** (served by the glasses, setup network only).
3. **Finish:** add your network and press **Finish**.
4. **Back here:** connect from Overview.

Connected glasses can also be sent into setup mode from **Connection & AI
Settings → Glasses Wi-Fi → Open Wi-Fi setup…**. Wi-Fi passwords never pass through this website.

## Background operation

**What it is:** the gateway answers the glasses' own analysis requests
(firmware 1.4.0: a long press of the encoder sends `ANALYZE_MEDIA` with the
newest photo and video ids and a request id). Each request becomes an **AI
job** (`server/ai/jobs.js`, contract in `docs/V1_RELEASE_API.md`):

1. **queued.** A repeat of the same request (`deviceId:bootId:requestId`)
   is ignored. A new long press while a glasses job is queued or running
   gets "Already analysing" on the OLED.
2. **Preflight:** a Gemini key is saved, and the glasses are connected for
   delivery. A failure stops here and the OLED says why (for example "AI
   error: no API key on the computer"). No media is fetched and nothing is
   sent to Google.
3. **waitingMedia:** the media are chosen: a **manual selection** from the
   website (used once), else the **active prompt's overrides**, else the
   **global default** (latest 3 photos, the latest video, 8 frames). Only
   synced files are used, and files marked damaged are skipped. The files
   the glasses named are downloaded first, and the wait is bounded (90 s by
   default) and can be cancelled. A video becomes up to 8 valid frames, in
   time order, each labelled with its time. **Audio is not analyzed:** the
   glasses record no sound, and the instructions say so.
4. **running:** one Gemini request with every image (each after its label)
   and the prompt, bounded by the analysis timeout (90 s by default,
   30–180 s). Gemini starts its reply with a one-sentence `SUMMARY:` line.
5. **delivering:** the **full** answer is kept. The OLED gets a page stream:
   "Summary" and the summary, then "Full answer" and the answer, in windows
   of the glasses' `displayWindowPages` (firmware 1.5) or 6 pages (21
   columns × 3 lines per page). Turning the encoder past a window asks the
   gateway for the next one (`DISPLAY_PAGE_REQUEST`). Every display carries
   the request id, which clears the glasses' "Already analysing" guard.
6. **done**, or **failed** (with the stage, an error code and a short OLED
   text such as "AI error: key rejected"), **cancelled**, or
   **deliveryFailed** (the answer is kept; **Send to glasses again** in AI
   history).

Every job stores the prompt snapshot, the model, the media (with the frame
times), the selection source, the timings, the summary and full answer, the
error and the delivery, in `jobs.json` (the last 200). Jobs that were running
when the gateway stopped are marked **failed (Interrupted)**, never invented
as finished. History lets you copy an answer, send it to the glasses again
or **rerun** a job (same media and prompt snapshot; another model may be
chosen).

## Media library

The gateway keeps a **second copy** of the glasses' photos and videos on this
Mac (`VISIONX_LIBRARY_DIR`, default `<state folder>/Media`). **The microSD card
stays the original: nothing is ever deleted from it.**

- **When:** after every (re)connect and every 60 s while connected, the
  gateway asks the glasses for files newer than the last one it saw
  (`?after=`, firmware 1.5.0), plus a full listing at the first connect and
  every 10 minutes. `CAPTURE_COMPLETE` / `VIDEO_COMPLETE` queue the new file
  at once.
- **Identity (firmware 1.5.0, protocol v2):** `deviceId~cardId~kind~id`. The
  glasses never reuse a number on a card, so switching between the IP address
  and `visionx.local`, reconnecting or restarting the gateway never downloads
  a file again. A new or reformatted card has a new card id: its files are new
  items, stored next to the old ones with a size suffix
  (`IMG_000001-<size>.jpg`), never over them.
- **Upgrade from 1.0:** the first v2 listing adopts each existing entry with
  the same kind, file name and size: the key changes in place, the file stays
  where it is (nothing is moved, downloaded again or deleted), and the old key
  keeps working. `library.json` is copied to `library.json.bak` first.
- **Older firmware (API version 1):** reduced mode with a warning in the
  status: files are keyed by address + name + size as in 1.0, no CRC check,
  no resumed downloads.
- **Safe copies:** one file at a time (the glasses have one request slot).
  Each file is streamed to a `.part` file. An interrupted download keeps it and
  continues with `Range` where it stopped (only when the glasses answer `206`
  with the matching `Content-Range`; otherwise from the start). The copy must
  have the listed size, then the listed CRC-32 (firmware 1.5.0), then valid
  JPEG markers or AVI structure; it is flushed, linked under a free name
  (never replacing an existing file), the index is written, and only then is
  it shown as synced. A copy that fails the CRC is discarded and downloaded
  again later.
- **Damaged files on the card:** when the CRC-32 matches, the copy is
  byte-identical to the card's original. If that original is itself damaged
  (a JPEG with no end marker, a video with too few complete frames), the copy
  is still kept, marked "damaged on the card" (`integrity: 'damaged'` and a
  reason such as `NoJpegEoi` or `TooFewValidFrames`), so AI requests can skip
  it. With firmware 1.4.0 (no CRC) a damaged copy cannot be told apart from
  a transfer error: it is downloaded again from the start up to 3 times, then
  marked failed with the reason.
- **Queue:** the transfer queue (pending, downloading, verifying, failed, with
  attempts, the next retry time and the bytes already copied) is part of
  `library.json` and survives restarts. **Library status** shows the counts,
  the first 10 entries, the current transfer and the last successful copy.
- **Recording:** downloads pause while the glasses record video (the
  glasses' main loop serves them and would lose frames) and continue after.
- **Retry:** failures back off (5 s, 30 s, 2 min, 10 min, 30 min); after 5 the
  item is *failed* until the next reconnect or **Retry**.
- **Videos:** a video's first valid frame is kept as a poster
  (`posters/` in the library folder) for the gallery.
- **Thumbnails:** the grid shows 256 px thumbnails (`thumbs/`), made on first
  view with macOS `sips` (a photo already that small is used as is; a video
  uses its poster). Without `sips` (other systems) the grid shows a
  placeholder and the full photo opens in the item view. Video files over 64 MB
  are not read.
- **Space:** sync pauses (**lowSpace**) when a download would leave less than
  `VISIONX_LIBRARY_MIN_FREE_MB` (default 500 MB) free.
- **Delete** removes the Mac copy only and remembers it, so the next sync does
  not download it again; **Retry** brings it back from the card.

**Turning it on:** **Connection & AI Settings → Pairing → Remember on this
computer** (on by default when pairing). **Answers on the glasses** switches
the automatic answers on and off. The gateway then:
- keeps its own connection to the glasses, and reconnects after drops and
  restarts (re-resolving `visionx.local` before every attempt, so a new DHCP
  address is found);
- stores the pairing code in the **macOS Keychain** (login keychain, service
  "VisionX Companion AI", account `visionx-pairing`); `pairing.json` in the
  state folder holds only the address and the glasses' deviceId. Without the
  Keychain (other systems, `VISIONX_CREDENTIAL_STORE=file`) the code is kept
  in `credential.json`, readable only by your user (mode 0600). A
  `credential.json` from 1.0 is moved into the Keychain once the Keychain
  read-back matches. Turning it off, **Unpair**, or the glasses refusing
  the code (`auth new`) deletes it;
- **never sends the stored code to other glasses:** before connecting it
  checks that `GET /api/info` reports the paired deviceId (firmware 1.5.0).
  If other glasses answer at that address, the status says "different glasses
  found" and it waits for the paired ones;
- resumes after a restart (e.g. at login) and keeps retrying while the
  glasses are off.

**First pairing without the USB console (firmware 1.5.0):** `POST
/gateway/pair/request` (Settings in a later release) makes the glasses show
their pairing code on the OLED for 60 s; type it into the website as usual.
The code itself never travels over the network.

Even with background mode off, the gateway answers requests while a website
tab is connected.

**Status:** the **Background operation** panel shows:
- the gateway (uptime, access mode)
- the glasses' event connection (state, last event, reconnects, last error)
- the AI processor (enabled, AI configured, current job)
- the last successful answer and the last error

The **AI Prompt** section lists recent requests with their answers and
lets you change the default prompt.

**What keeps working, and what stops:**

| Situation | Glasses (camera, SD, OLED, controls) | Gateway answers the glasses |
|---|---|---|
| Browser closed, computer awake | yes | yes (background mode on) |
| Display off / locked screen, computer awake | yes | yes |
| Computer asleep, lid closed without external power/display, or off | yes | **no**: requests during that time are lost, because the firmware does not queue them |
| Glasses out of Wi-Fi range | yes | no; it reconnects when back |

The gateway does **not** keep the computer awake. If you want that, use the
macOS energy settings yourself. The service worker caches the website's files
for offline loading and installing; it does not run background tasks.

### Start the gateway at login (macOS LaunchAgent)

```sh
npm run build
npm run launchagent:install      # scripts/macos/install-launchagent.sh
npm run launchagent:uninstall    # scripts/macos/uninstall-launchagent.sh
```

**What the install script does:**
- **Copies the gateway:** macOS does not let background agents read
  `~/Documents`, so it copies the built gateway (server, dist, production
  dependencies, `.env`, `certs/`) to `~/Library/Application Support/VisionX
  Companion/app`.
- **Installs the agent:** `~/Library/LaunchAgents/com.visionx.companion.plist`
  starts at login, and restarts after a crash (at most every 30 s).
- **Logs:** they go to `~/Library/Logs/VisionX Companion/gateway.log`.

**Run the install again** after `npm run build` or after editing `.env`.

**Uninstall** removes the agent and the copy. It keeps the logs and the state
folder (settings). Turn background operation off first if you want the stored
code deleted, or delete the state folder.

## Open it on a phone (LAN access)

1. **Turn LAN access on:** in `.env` set `VISIONX_ACCESS=lan`, then restart
   (`npm start`, or reinstall the LaunchAgent).
2. **Scan:** on the computer, **Connection & AI Settings → Open on your phone** shows the URL
   (`http://<this computer's LAN IP>:8000/`) and a **QR code**. Scan it with
   the phone's camera. The phone must be on the same Wi-Fi.
3. **Pair:** enter the glasses' pairing code on the phone too.

**LAN mode limits who can connect:**
- **Peers:** the server listens on all interfaces but drops any connection
  that does not come from this computer or a private/link-local address.
  Public internet addresses are refused before HTTP.
- **Host names:** only this computer's addresses, `localhost`,
  `<name>.local` and `VISIONX_ALLOWED_HOSTS` are accepted (DNS-rebinding
  protection).
- **Cross-site requests:**
  - other websites' pages are refused (Origin check);
  - every state-changing request must carry `X-VisionX-Request: 1`, which
    other sites cannot send (no CORS);
  - glasses data and background state need the pairing code;
  - choosing or dropping the glasses (`/gateway/connect`, `/gateway/disconnect`)
    needs the pairing code from a phone; the overview shows a phone without
    the code no answer text and no glasses status.
- **Router:** do not forward this port on your router.

Leaving the page (app switch, screen off) suspends it. When you return, it
reconnects and re-reads the status and lists.

### HTTPS on a phone

Over plain `http://<LAN IP>`, a phone treats the page as insecure:
- no Web Bluetooth;
- no "install as app";
- the pairing code crosses the Wi-Fi unencrypted between phone and computer.

To use HTTPS:

```sh
npm run cert                      # local CA + certificate for this computer's names and LAN IP
# .env: VISIONX_HTTPS=1 and VISIONX_ACCESS=lan, then restart
```

- **Ports:** HTTPS is served on `HTTPS_PORT` (8443) next to HTTP; the QR code
  then points to `https://…:8443/`.
- **Files:** `certs/` is in `.gitignore`, and private keys are mode 0600.
- **CA limits:** the local CA is name-constrained to `localhost`, `*.local`
  and private addresses, so even a leaked CA key cannot impersonate public
  websites to a phone that trusts it.
- **When to re-run:** after this computer's LAN address changes. The CA is
  kept, so the phone stays set up.

**Trust the CA on the phone (once):**
- **iPhone/iPad:**
  1. Open `http://<LAN IP>:8000/gateway/ca.crt` in Safari; it is also linked
     in the phone panel.
  2. Install the profile under **Settings → General → VPN & Device
     Management**.
  3. Enable it under **Settings → General → About → Certificate Trust
     Settings**.

  iOS has no Web Bluetooth even then; HTTPS still helps with install and
  privacy.
- **Android:**
  1. Download the same file.
  2. Install it under **Settings → Security → More security settings →
     Encryption & credentials → Install a certificate → CA certificate**. The
     menu names vary by maker.
  3. Chrome then trusts `https://<LAN IP>:8443/`, and Bluetooth works there.
- **The computer:** for `https://localhost:8443`, add `certs/ca.crt` to the
  login keychain and set it to "Always Trust". `http://localhost:8000` works
  without this.

## AI (Google Gemini)

Since 1.1 the only AI provider is **Google Gemini**: OpenAI and Anthropic
were removed. Its key is used by Prompt Studio runs and by the glasses' own
requests (encoder long press). **Step by step:** [docs/GEMINI_SETUP.md](docs/GEMINI_SETUP.md)
(getting a key, saving it, testing it, models, costs and limits, and what to
do about each error). The API contract is in `docs/V1_RELEASE_API.md`.

| API | Models offered (checked 2026-12-16) | Key from |
|---|---|---|
| `models.generateContent` (REST, `v1beta`), key in the `x-goog-api-key` header, `thinkingLevel: LOW`, `maxOutputTokens: 8192` | `gemini-4-hydrogen` (default), `gemini-4-neon`, `gemini-4-carbon`, `gemini-3.8-flash`, `gemini-3.6-flash`, `gemini-3.5-flash-lite` | https://aistudio.google.com/apikey |

- **Where the models come from:** `server/ai/catalog.js`, checked against
  Google's model list (https://aistudio.google.com/docs/models). That page
  states text and image modalities for the Gemini 4 models only; image input
  of the 3.x models comes from the previous check. A retired model saved in
  the settings is replaced, with a notice.
- **Upgrading from 1.0:** settings that named OpenAI or Claude now use
  Gemini, with a notice in Settings. Their saved keys (Keychain accounts
  `openai`, `anthropic`) are left untouched and unused; delete them in
  Keychain Access if you like. `ANTHROPIC_API_KEY` in `.env` is ignored.

### Configure Gemini

1. Open **Connection & AI Settings → AI provider** on this computer. The provider is fixed
   to **Google Gemini**; choose a **Model**.
2. Paste the API key and press **Save key**. The field empties, and the
   panel shows only **Configured, stored in …**.
3. Press **Test connection** (`GET /v1beta/models/{model}`: checks the key and
   the model; it generates nothing and costs nothing).
4. **Replace:** paste a new key and press **Save key**. **Remove:** press
   **Remove key**, then **Remove**.

Keys, AI settings and the key test work **only from this computer**, even
with LAN access on (`403 LocalOnly` elsewhere). A paired phone can run
prompts and read the history. It cannot see, replace or remove a key.

### Where the key is stored

| Where | Location | Protection |
|---|---|---|
| **macOS (default)** | login Keychain: generic password, service **`VisionX Companion AI`**, account `gemini` | macOS Keychain; written by `/usr/bin/security` with the key on stdin, never in a process argument list |
| **Other systems, or `VISIONX_CREDENTIAL_STORE=file`** | `ai-credentials.json` in the gateway's state folder (`~/Library/Application Support/VisionX Companion/` on macOS, `~/.config/visionx-companion/` elsewhere) | file mode `0600` in a `0700` folder. Outside the project folder, so never in Git |

**Never stored:** in the browser (not in `localStorage`, `sessionStorage` or
the built JavaScript), in a frontend environment variable, in Git, in a job
record, or in the firmware. No route returns a key, and logs and WebSocket
messages never contain it. Google's error texts are not passed on, because
some quote part of the key.

### Statuses

The Overview shows four separate AI layers (`GET /gateway/overview` →
`ai.statuses`):
- **Internet:** a keyless HEAD to `generativelanguage.googleapis.com` every
  60 s.
- **Gemini service:** from its last answer.
- **Key:** checked at startup, on demand and after an auth error.
- **Current job.**

A gateway or glasses problem is never reported as a Gemini failure.

### What is sent, and limits

- **Only on request:** a Prompt Studio run (after the confirmation dialog), a
  rerun, or a long press on the glasses while automatic answers are on
  (the default; `autoAnswer` in `POST /gateway/background/settings`). Captured photos are not sent on their own.
- **Retries:** at most one, and only when Gemini is overloaded (503/504) or
  asks to wait 10 s or less (429). Never for a rejected key, missing
  permission, an exhausted quota or an invalid request. Never to another
  model.
- **Limits:**
  - prompts up to 4000 characters;
  - up to 6 photos and 12 video frames (18 images), 18 MB per request;
  - 90 s per analysis by default (30–180 s);
  - output up to 8192 tokens. An answer cut there is kept and marked.
- **Answers:** the full answer is kept in AI History, with a one-sentence
  summary that the glasses show first.
- **What Google keeps:** Google's terms apply. On the free tier, Google may
  use prompts and images to improve its products (see GEMINI_SETUP.md).

### Known limitations

- **No real API call tested yet:** every test used the local fake Gemini
  (`scripts/fake-gemini.mjs`). A check with your own key is planned (run
  **Test connection** and one analysis).
- **429 details:** the gateway tells "quota used up" from "rate limited" by
  the documented `QuotaFailure` / `quota_exceeded` details. Google's pages do
  not show a complete 429 body, so that split is only mocked.
- **Model list may go stale:** a model Google retires must be removed from
  `catalog.js`; Test connection reports it as unavailable.
- **Keychain while logged out:** a locked login keychain cannot be read; the
  panel then says so.
- **No streaming:** answers appear when complete.
- **Bluetooth:** AI needs the Wi-Fi connection (the gateway reads the
  glasses' files).

## Media and OLED notes

- **Photos:**
  - thumbnails are the full JPEGs, loaded when visible, at most two at a
    time;
  - downloads keep the card's file name;
  - there is no delete (the firmware has no endpoint).
- **Videos:** MJPEG in AVI. The page decodes the frames itself, because
  browsers cannot play AVI; the download plays in VLC.
- **OLED text:** previewed with a port of the firmware's `foldText()` and
  `wrapWords()`.
- **OLED image pages:** drawn with this computer's fonts and packed as
  1–8 × 1024 bytes. **Not yet checked on the real panel.**
- **No read-back:** the website cannot read back what the OLED shows (the
  firmware reports state only).

## Installable app

- **Install:** Chrome and Edge offer "Install" on `http://localhost:8000` and
  on the HTTPS address.
- **What is cached:** the service worker caches the site's own files only,
  never device data, media, codes or AI requests.
- **Limits:** it does not keep connections alive while the page is
  suspended; [Background operation](#background-operation) does that, in the
  gateway.

## Project layout

```
server/                   Node gateway (JavaScript with JSDoc types)
  index.js                entry: .env, single-instance lock, HTTP/HTTPS listeners, background restore
  app.js                  Express app: /gateway (state, connect, background, access, ca.crt), /device, /ai
  config.js               environment variables
  security.js             Host/peer/Origin checks, CSRF header, CSP
  access.js               LAN addresses, phone URLs, QR code
  ai/jobs.js              AI jobs: preflight → media → frames → AI → paged OLED; history, rerun, cancel
  ai/prompts.js           Prompt Studio store (7 built-in prompts, active/default)
  library/                the Mac media library (sync, verify, retry, tombstones) and /library routes
  media/avi.js            AVI (MJPEG) parser and evenly spaced frame extraction
  oled/text.js            OLED wrap/paging (port of the firmware's wrapper) and answer windows
  background/store.js     state folder: credential (0600), settings, lock
  device/session.js       the one authenticated device WebSocket: heartbeat, reconnect, fan-out
  device/wsProxy.js       browsers attach to the session (/device/ws)
  device/target.js        device address validation (private network only)
  device/upstream.js      HTTP to the ESP32 (≤ 3 sockets, timeouts)
  device/proxy.js         allowlisted /device/api/* forwarding
  device/gateway.js       current device, /api/info identification
  ai/catalog.js           Gemini models (checked 2026-12-16)
  ai/service.js           model, media default, timeouts, key, statuses; the only place requests are made
  ai/credentials.js       key storage: macOS Keychain, or a 0600 file
  ai/gemini.js            Gemini generateContent (REST): error mapping, bounded retry, 18 MB cap
  ai/http.js, errors.js   timeouts, cancellation; error codes and messages
  ai/prompt.js            instructions, SUMMARY line parsing
  ai/prompts.js           Prompt Studio profiles (media overrides, tombstones)
  ai/selection.js         the one-use manual media selection
  ai/jobs.js              the job lifecycle, media, OLED delivery and paging
  ai/routes.js            /ai routes
src/                      React + TypeScript frontend
  transport/              DeviceTransport, WiFiTransport, BLETransport (+ ble/framing.ts),
                          EventSocket, ConnectionManager
  api/                    firmware response types, errors, AI and gateway clients
  sections/               Overview, Camera, Display, Media (+ video player), Diagnostics, Settings
                          (+ Wi-Fi, Background, Access panels), Prompt
  state/                  connection (ConnectionManager in React), navigation, AI analysis
  oled/, media/           OLED text/bitmaps, AVI reader, media cache, image preparation
scripts/                  dev.mjs, make-cert.mjs, e2e-mock.mjs, fake-gemini.mjs (the FAKE Gemini API for tests),
                          macos/ (LaunchAgent install/uninstall)
mock/                     MOCK DEVICE for tests and development (not the glasses)
test/                     gateway, background, HTTPS integration tests
```

## Testing

| What | How | Ran against | Result |
|---|---|---|---|
| Frontend unit and component tests: each of the five sections (status rows with ages and wrong glasses, alerts and dismiss, sync queue, current job; lazy thumbnails, sort and damaged filter, metadata, multi-select → Analyze now, remove Mac copy; prompts with tombstones and restore, fresh preview; pairing via Show code on glasses with 202/409/429/501/503, remember, unpair, key never echoed, AI defaults, automatic answers, OLED test, diagnostics "Unavailable" and v2 fields; history filters, media links, rerun confirmation, re-send), old links, polling only while shown, error wording, Bluetooth transport and framing, the firmware's recorded Bluetooth answers and error bodies (contract), OLED screens counted as max(pages, 1) | `npm test` | fake transports; a **simulated** Web Bluetooth device; a fake `/ai/*` gateway and a fake library/prompts/selection/jobs/pairing gateway (`src/test/fakeCompanion.ts`) | 147/147 pass (2026-12-16) |
| Gateway: Gemini adapter (request format, error mapping per code, retry limits, 18 MB cap, cut-off and safety outcomes, abort and timeout), summary parsing, provider migration, statuses, key stores; AI jobs (selection precedence, damaged items, duplicate long press and "Already analysing", cancel during media wait and Gemini call, timeouts, failure journeys, delivery failure and re-send, the full photo and video journeys with summary-first paging); media library, Prompt Studio, OLED layout, AVI frames, overview and pairing restore, LAN/CSRF checks, HTTPS; library thumbnails, sort order and job-list filters; reliability (Gemini down, reboot mid-job with a new bootId, Companion restart mid-job); the Companion ↔ firmware contract (generated display requests; the firmware's recorded device answers and events through the real gateway); the read-only hardware acceptance script in dry-run | `npm test` | **mock device**; the **fake Gemini API** (`scripts/fake-gemini.mjs`); the firmware's recorded fixtures; real `openssl` certificates; macOS `sips` for one thumbnail test | 172/172 pass (2026-12-16) |
| Keychain key store with the real `/usr/bin/security` | manual script, on a **temporary keychain file** (not the login keychain) | — | save, read back, remove: passed (2026-11-04) |
| Type checks, production build | `npm run typecheck`, `npm run build` | — | clean |
| Browser end-to-end: desktop (sidebar) and 390 px phone (tab strip), all five sections, old links (`#camera`, `#display`, `#diagnostics`, `#library`, `#jobs`), pairing via **Show code on glasses** (202, then 429 with Retry-After), LAN address and QR, app switch, no horizontal scroll, no CSP or console errors, Media Library (lazy 256 px thumbnails, viewer with metadata, video frames, phone over the LAN), remembered pairing, background with the browser closed and the reopened page paired without the code; AI: Gemini fixed with a model choice, save key (0600 file, not in the page; header only), Test connection, a Prompt Studio run with confirmation (3 photos + 8 labelled frames), manual selection → **Analyze now** (exactly the 2 chosen photos, used once), summary-first answers paged onto the OLED, **Send to glasses again** from AI History, remove key; failure states (Chromium): the damaged badge and viewer note, an answer the OLED refused then **Send to glasses again**, a rejected key in the status rows, the OLED and AI History, wrong glasses in the status rows and Pairing, then reconnecting | `npm run e2e`, Chromium and WebKit | **mock device**; the **fake Gemini API** on 127.0.0.1 (`VISIONX_TEST_PROVIDER_URL`) | 167/167 pass (2026-12-16) |
| macOS LaunchAgent: install, runs at load, single instance, restart after `kill -9`, uninstall | manual, on this Mac (temporary label) | — | passed; removed afterwards |
| Firmware Bluetooth framing and protocol | `pio test -e native` in the firmware repo | host build | 182/182 overall (firmware 15c7a81, 2026-11-03) |
| Firmware ↔ website framing (VXB2) | `python3 -I ~/Documents/VisionX-ESP32/tools/ble_crosscheck/run_crosscheck.py ~/Documents/VisionX_V1_Companion` | firmware C++ on the host + this repo's `framing.ts` under Node | 308/308 (2026-11-03) |
| Real VisionX hardware (Wi-Fi, Bluetooth, OLED, background answer on the panel) | — | — | **not done** |
| Real Google Gemini API call | — | — | **not done** (planned with the user's key and consent) |
| Real phone (QR scan, HTTPS trust, mobile Chrome Bluetooth, iOS keyboard) | — | — | **not done** (phone sizes emulated only) |

**The mock and simulated devices:**
- **Mock device:** `npm run mock-device` mimics the firmware's HTTP/WebSocket
  API. Its media are synthetic.
- **Simulated Bluetooth device:** `src/test/fakeBluetooth.ts` speaks the
  firmware's framing and protocol in memory.
- **What they prove:** that the website follows the documented contract,
  not that the glasses behave the same way.

[docs/TEST_MATRIX.md](docs/TEST_MATRIX.md) maps each reliability scenario
(interrupted sync, Gemini failures, corrupt media, duplicate requests, OLED
failures, reboots, wrong glasses, restarts) to the tests that cover it.

### Contract tests (Companion ↔ firmware)

The contract runs in both directions.

**Companion → firmware.** `test/fixtures/contract/display_requests.json`
holds the exact `POST /api/display` bodies the Companion sends.

- It is generated from the real OLED layout and delivery code:
  `node scripts/contract-fixtures.mjs` (`--check` only compares).
- The firmware's native test checks every case against its own line and page
  layout.

**Firmware → Companion.** The firmware's native test records its HTTP, event
and Bluetooth answers in `~/Documents/VisionX-ESP32/test/contract/device/`.

- Copy them into `test/fixtures/contract/device/`, and report differences in
  both directions (including the firmware's copy of `display_requests.json`):

  ```bash
  node scripts/contract-sync.mjs --firmware ~/Documents/VisionX-ESP32          # copy and report
  node scripts/contract-sync.mjs --firmware ~/Documents/VisionX-ESP32 --check  # report only; exit 1 on any difference
  ```

- `test/contract.test.js` feeds these files through the gateway's real code:
  `parseInfo`, the status snapshot, the library listing and events, analysis
  requests and paging, and the pairing route.
- `src/transport/ble/contract.test.ts` feeds the Bluetooth answers and every
  error body through the website's transport and error handling.

### Hardware acceptance script (read-only)

`scripts/hw-acceptance.mjs` checks the real glasses **without changing
anything on them**. It sends only GET requests and listens on the event
WebSocket: no capture, no display, no pairing request, no settings.

**What it checks:**
1. It resolves `visionx.local` (or `--address`).
2. It checks `/api/info`: API version 2, the features, and the 7-page window.
3. It reads `/api/status` with the pairing code.
4. It lists the media, including `after=` paging.
5. It downloads the newest photo and video into a new temporary folder and
   verifies the size, the CRC-32 from `crcOffset` and the JPEG/AVI structure.
6. It tries a Range request.
7. It deletes only the files it downloaded.

```bash
VISIONX_CODE=... node scripts/hw-acceptance.mjs                 # or leave VISIONX_CODE out: hidden prompt
node scripts/hw-acceptance.mjs --guided --address 192.168.1.23  # plus the manual steps
node scripts/hw-acceptance.mjs --dry-run --guided               # against the mock device (no glasses)
```

**Guided mode** prints each manual step and waits, with a timeout
(`--step-timeout`, default 30 s), for the matching event:

| Step | Expected result |
|---|---|
| Double tap | `CAPTURE_COMPLETE`, then the new photo is downloaded and verified |
| 1 s hold, twice | `VIDEO_STARTED`, then `VIDEO_STOPPING` / `VIDEO_COMPLETE`, then the new video is verified |
| Triple tap, and 4+ taps | nothing happens for `--quiet` seconds (default 8) |
| Encoder long press | `ANALYZE_MEDIA` with `requestId` and `bootId` |
| Encoder rotation | `ENCODER_ROTATION` |

- After each step it asks whether the OLED showed what the firmware's
  hardware checklist expects (y/n/s).
- **Long press, nothing answers:** with the Companion stopped, nothing answers
  the long press. The glasses release the "Already analysing" guard when the
  script disconnects, or after 120 s.
- **Long press, Companion connected:** if the glasses report another connected
  client (probably the Companion), the script asks before the long-press step.
  The Companion would answer it with an AI request, billed with a real key.

**Report and pairing code:**
- The report is JSON with PASS/FAIL/SKIPPED per check.
- It is written to `--report <file>`, or by default to
  `hw-acceptance/report-<time>.json` in the gateway state folder (mode 0600).
- The pairing code comes from `VISIONX_CODE` or a prompt without echo. It is
  never printed, logged or written. The report is not written at all if it
  would contain the code.

**Tests:** `test/hw-acceptance.test.js` runs `--dry-run --guided` against the
mock, which plays the wearer's part. It checks three things:
- every check passes;
- the mock received only GET requests;
- the code is in neither the output nor the report.

The step-by-step acceptance with the website, the real Gemini key and the
OLED is in
[docs/HARDWARE_ACCEPTANCE_COMPANION.md](docs/HARDWARE_ACCEPTANCE_COMPANION.md).
Installing and running the Companion is in [docs/START.md](docs/START.md).
The consolidated checklist for the whole system (firmware and Companion, in
one session) and the V1 release report are in the firmware repository:
`VisionX-ESP32/docs/HARDWARE_ACCEPTANCE.md` and `VisionX-ESP32/docs/V1_RELEASE_REPORT.md`.

### Hardware acceptance tests still required

1. **Wi-Fi:** connect by IP and `visionx.local`; pair; wrong-code lockout;
   status matches the glasses.
2. **Media:** capture from the website and from the glasses; real JPEG
   gallery and download; 5 s and 30 s videos play and download.
3. **OLED:** text (paging, 480 bytes, clear); Hindi and Telugu image pages
   **on the panel**.
4. **Background:**
   1. Turn background mode on, close the browser, and long-press the encoder.
   2. The active provider's answer appears on the OLED (with a key).
   3. Repeat with the display off, and after a reboot of the computer
      (LaunchAgent).
   4. Unplug the glasses and plug them in again: the gateway reconnects.
   5. Run `auth new`: background stops and says so.
5. **Phone:** scan the QR code, then run every section, the
   upload, and switching apps. Over HTTPS, trust the CA, check that the
   address bar shows a secure page, and install the app.
6. **Bluetooth** (Chrome on Android over HTTPS, and on macOS):
   1. Chooser lists VisionX.
   2. The OLED passkey is accepted.
   3. Pair, read status, OLED text, capture, video start/stop, events.
   4. Walk out of range and back; power-cycle.
   5. Wi-Fi still works with BLE connected.
   6. Video frame rate with and without BLE.
   7. Heap log at boot (`Bluetooth LE on … internal heap A -> B`).

## Troubleshooting

| Symptom | Likely cause / fix |
|---|---|
| "visionx.local was not found" | mDNS blocked on this network; use the IP address from the OLED or `status`. |
| "The glasses cannot be reached" | Different network, glasses off, or a hotspot that isolates clients. |
| "is not a private network address" | The gateway only talks to 10.x, 172.16–31.x, 192.168.x and 169.254.x. |
| "not a VisionX V1" | Another device answered, or the firmware is older than 1.2. |
| "The pairing code was not accepted" / "Too many wrong pairing codes" | Read it again (touch long-press or `auth show`); codes never contain 0, 1, I or O. Wait for the countdown. |
| "Pairing code refused" in Background operation | `auth new` was run; pair again in the website and turn background mode on again. |
| Background answers stop overnight | The computer slept. The gateway cannot work while it sleeps. |
| LaunchAgent installed but nothing on port 8000 | See `~/Library/Logs/VisionX Companion/gateway.log`. "another gateway is already running": stop the terminal `npm start` and run the install again. |
| Phone cannot open the URL | `VISIONX_ACCESS=lan` set and server restarted? Same Wi-Fi? Some routers isolate clients ("AP isolation"). The macOS firewall may ask to allow `node`. |
| "This host name is not allowed" | Open the site via `localhost`, this computer's IP or `<name>.local`, or add the name to `VISIONX_ALLOWED_HOSTS`. |
| Phone shows a certificate warning | Install and trust `ca.crt` (see [HTTPS](#https-on-a-phone)); run `npm run cert` again after the LAN address changed. |
| Bluetooth option disabled | The browser has no Web Bluetooth (Safari, iOS, Firefox) or the page is not secure (phone over http). The panel says which. |
| "No VisionX was chosen" | Glasses off or too far away, firmware older than 1.3, or Bluetooth off on the glasses (see their serial log). |
| "Bluetooth pairing failed" | Enter the 6-digit code shown on the OLED. On Android, forget the old "VisionX" pairing in system Bluetooth settings and try again. |
| "… needs the Wi-Fi connection" | That feature is Wi-Fi-only; press **Switch to Wi-Fi**. |
| "No API key is saved for Google Gemini" / OLED "AI error: no API key on the computer" | Connection & AI Settings → AI provider: save a Gemini key, then **Test connection**. |
| "rejected the API key" / OLED "AI error: key rejected" | The key is wrong, revoked or deleted. Create a new one in Google AI Studio and save it. More errors: [docs/GEMINI_SETUP.md](docs/GEMINI_SETUP.md#troubleshooting). |
| "does not offer the model" / OLED "AI error: model not available" | The model was retired or is not available to this key: choose another model (and update `server/ai/catalog.js`). |
| "quota … used up" / OLED "AI error: quota used up" | The daily or monthly quota or prepaid credit is used up; waiting a minute does not help. See your limits in Google AI Studio. |
| "The macOS Keychain could not be read" | The login keychain is locked (e.g. the gateway started before login). Log in, then press **Refresh** in Connection & AI Settings → AI provider. |
| "can only be changed on the computer running the website's server" | Keys and AI settings are changed on that computer, not from a phone. |
| Port 8000 already in use | Another gateway (see above) or another program; set `PORT` in `.env`. |
| `npm` / `node` not found | `export PATH="$HOME/.local/node/bin:$PATH"`, or install Node.js. |

## Security summary

- **Gemini API key:** sent once from the browser to the local gateway, then
  kept in the macOS Keychain (or a `0600` file in the state folder). It is
  never returned, logged, put in a job record or WebSocket message, or stored
  in the browser; it goes to Google only in the `x-goog-api-key` header, and
  can be changed only from this computer.
- **Pairing code, in the browser:** memory and this tab's `sessionStorage`,
  sent as `Authorization: Bearer`.
- **Pairing code, in the gateway:**
  - held in memory while a tab is connected or background mode is on;
  - stored only while background mode is on: in the macOS Keychain, or a
    0600 file where there is no Keychain;
  - sent only to glasses that report the paired deviceId (firmware 1.5.0);
  - compared in constant time;
  - never logged, and never in the overview or library index.
- **Bluetooth:** LE Secure Connections with the OLED passkey (MITM-protected),
  then the same pairing code.
- **Gateway:** not an open proxy. It forwards only to private-network
  devices that identify as VisionX V1, and only the firmware's endpoints.
- **LAN mode:** private peers only; Host, Origin and CSRF-header checks; no
  CORS; strict Content-Security-Policy.
- **Plain HTTP links:**
  - **Gateway to glasses:** plain HTTP, since the ESP32 has no TLS.
  - **Phone to gateway:** plain HTTP unless HTTPS is set up.

  On the same Wi-Fi, a device that captures traffic could read the pairing
  code. Use trusted networks.
