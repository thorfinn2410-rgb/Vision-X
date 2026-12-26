# VisionX V1 firmware

Firmware for the VisionX glasses on a **Seeed Studio XIAO ESP32-S3 Sense** (OV2640 camera on the extension cable, microSD slot on the Sense board).

- Framework: PlatformIO + Arduino-ESP32 2.0.17 (`espressif32@6.9.0`), C++11.
- Architecture: 25 modules plus shared helper headers in `lib/Common` (15 original, 7 for Wi-Fi/HTTP, DeviceAuth, AviFormat, BleLink), built and verified one at a time ([`docs/ARCHITECTURE.md`](docs/ARCHITECTURE.md)).
- Pin map: [`include/config.h`](include/config.h) (authoritative), explained in [`docs/HARDWARE.md`](docs/HARDWARE.md). External wiring is provisional until checked on the hardware.
- Per-module progress and evidence: [`docs/TEST_LOG.md`](docs/TEST_LOG.md).
- Build, tests and flashing (owner only): [`docs/BUILD_AND_FLASH.md`](docs/BUILD_AND_FLASH.md).
- V1 release: [`docs/V1_RELEASE_REPORT.md`](docs/V1_RELEASE_REPORT.md) (status, deliverables, limitations), [`docs/HARDWARE_ACCEPTANCE.md`](docs/HARDWARE_ACCEPTANCE.md) (the consolidated hardware checklist), [`docs/TEST_EVIDENCE.md`](docs/TEST_EVIDENCE.md), [`docs/MOBILE_MIGRATION.md`](docs/MOBILE_MIGRATION.md).

## Status (firmware 1.5.0, 2026-12-16)

**Controls:**
- **Single tap** = no V1 action (reserved for a future wake-up).
- **Double tap** = capture one photo.
- **Continuous 1 s touch hold** = start recording; a second, separate 1 s hold stops and saves it.
- **Triple tap** = no V1 action (reserved for a future sleep mode); four or more taps do nothing.
- **Encoder long press** = AI analysis of the recent media, through the companion. One at a time: while a request is in flight, further long presses show "Already analysing" and send nothing, until the answer arrives, the companion disconnects or 120 s pass.
- **Encoder rotation** = pages of the answer (clockwise = later pages, anticlockwise = earlier). Never sends an analysis request.
- **Encoder click** = nothing, in every state (Fault included).
- **Fault recovery** = 1 s touch hold or encoder long press.

**What 1.5.0 adds:**
- Touch: a GPIO interrupt logs every TTP223 edge with its time (lock-free ring), so a slow main-loop iteration no longer stretches taps or gaps; polling stays as the fallback; a lost edge cancels the waiting taps (never a photo).
- OLED: automatic re-probe and re-init after a panel failure or a missing panel at boot (1 s doubling to 30 s, one attempt per loop iteration), then the current view is redrawn; contrast `config::kOledContrast` = 0x7F.
- API, protocol v2 (`apiVersion` **2**, additive only; full contract in [`docs/PROTOCOL.md`](docs/PROTOCOL.md)): `cardId` and an append-only media index on the card (`/VISIONX/VXMETA`), ids never reused on a card, zlib CRC-32 of every new photo and video (`crcOffset` 0 / 224), `capturedAt` from SNTP (or `null`; never invented), `after=` paging, single-range downloads (206 / 416), `time`, `features` and `displayWindowPages` (7) in `/api/info`. Earlier in 1.5.0: `deviceId` (`vx-` + factory MAC) in `/api/info` and `DEVICE_CONNECTED`; `bootId` in `ANALYZE_MEDIA`; optional `requestId` in `POST /api/display`; `POST /api/pair/show`; display health, touch counters, analysis guard and memory / stack / loop diagnostics in `GET /api/status`; mDNS `_visionx._tcp` with TXT `id`, `api`, `fw`.
- No task watchdog on the loop task, on purpose: legitimate blocking (card scans, SD writes, camera re-init) has no bound below its 5 s panic timeout. The loop's longest iteration and stall count are reported instead ([`lib/VisionXController/README.md`](lib/VisionXController/README.md#loop-diagnostics-and-the-watchdog-decision-150)).

**Checks (host and build only, 2026-12-16, Part 5 integration):**
- Build for `xiao_esp32s3`: SUCCESS, 0 compiler warnings (clean build); RAM 40.1 %, flash 46.4 %.
- `pio test -e native`: 282/282 (20 suites), including `test_contract`: 66 byte-exact device documents for the Companion (`test/contract/device/`) and the Companion's 14 OLED delivery cases replayed through the `/api/display` parser and DisplayManager.
- `test/compile_fail/run.sh`: 42/42 with the host compiler and with the ESP32-S3 compiler.
- `tools/check_partitions.py`: all checks pass. Standalone single-file project regenerated and built (0 warnings).
- Build, test and flashing procedure: [`docs/BUILD_AND_FLASH.md`](docs/BUILD_AND_FLASH.md). Hardware checks HW-1 to HW-20: [`docs/HARDWARE.md`](docs/HARDWARE.md).

**Not flashed, not run on the board.** The TTP223 polarity and output mode, the interrupt edge log, the 250 / 300 / 1000 ms touch timing on a real finger, the encoder direction, the OLED recovery after unplugging the panel, the mDNS record, `POST /api/pair/show`, the card metadata (`CARD.ID`, `MEDIA.IDX`), CRCs of real files, SNTP time and Range downloads all still need the hardware tests in `docs/TEST_LOG.md`.

### Earlier: V1 touch controls (2026-12-13; reported version 1.4.0)

Double tap = photo, continuous 1 s hold = start / stop video, single and triple tap = no action; encoder click = recovery in Fault only. Checks then: build RAM 37.8 %, flash 45.8 %; `pio test -e native` 227/227. Not flashed.

### Earlier: firmware 1.4.0, V1 release controls (2026-12-06)

Touch tap = one photo; 3 s touch hold = start / stop video; encoder as above. Checks then: build RAM 37.8 %, flash 45.8 %; `pio test -e native` 221/221. Not flashed.

### Earlier: firmware 1.3.0-dev, release audit 2026-11-03

**Release audit (2026-11-03):** the session `info` response reports `"framing"` next to `"protocol"` (as the Info characteristic does), the cross-task BLE counters are atomic or under a spinlock, the firmware framing is cross-checked against the companion website's (`tools/ble_crosscheck`), and CameraManager's resolution recovery has host tests. Clean build: 0 warnings (RAM 37.7 %, flash 45.7 %). Checks: 182/182 host tests, 35/35 config checks, partition check passing, website 123/123. **Not flashed**; see `docs/TEST_LOG.md`.

**Final audit (2026-11-02):**
- Nine confirmed defects were fixed; `docs/TEST_LOG.md` lists them with their tests.
- The clean build has 0 warnings (RAM 37.7 %, flash 45.6 % of the 3 MB app slot in `default_8MB.csv`).
- Checks: 161/161 host tests, 35/35 config checks, partition check passing.
- **Not flashed**; every hardware behaviour is still unverified.


1.3 adds a **Bluetooth LE GATT service** ([`lib/BleLink`](lib/BleLink/README.md)) next to Wi-Fi:
- **What it carries:** status, live events, capture, OLED text, video start/stop and the photo list. The HTTP API is unchanged.
- **Security:** LE Secure Connections with a passkey shown on the OLED, then the pairing code.
- **Checks on 2026-11-01, all passing:**
  - a clean build for `xiao_esp32s3` with **0 warnings** (RAM 37.7 %, flash 45.6 %)
  - `pio test -e native` **156/156** (11 new in `test_ble_link`)
  - the config.h checks **35/35**
  - the single-file export compiles standalone

  **Not flashed, not run on the board** (`docs/TEST_LOG.md`, hardware acceptance tests for 1.3).

Earlier, on 2026-10-30 (1.2.0-dev), all modules except BatteryManager (11, deferred) had source and were linked into the firmware:
- A clean build for `xiao_esp32s3` passed with **0 warnings** (`-Wall -Wextra`; RAM 28.2 %, flash 27.7 %).
- `pio test -e native` passed **145/145**.
- The config.h compile-time checks passed **35/35** on both compilers.

1.2 adds:
- API authentication (pairing code)
- encoder long press = analysis request
- smoother network selection
- UTF-8 folding and dashboard-rendered image pages on the OLED
- MJPEG-in-AVI video
- website Wi-Fi setup over a WPA2 setup network

**Nothing has been flashed or run on the board**: every hardware behaviour is unverified (see `docs/TEST_LOG.md`, hardware acceptance tests).

| # | Module | Location | Coded | Host-tested | Board-verified |
|---|---|---|---|---|---|
| 1 | config.h | `include/config.h` | yes; OLED and network settings added (provisional) | yes: `test_config`, compile-time checks | no |
| 2 | DisplayManager | `lib/DisplayManager` | yes; paged word-wrapped text added | yes: `test_display_manager`, `test_display_text` | no |
| 2b | OledBackend | `lib/OledDisplay` | yes: SSD1306/SH1106 over I2C, address probe; controller unidentified | no (no host seam) | no |
| 3 | EncoderManager | `lib/EncoderManager` | yes; electrical behaviour assumed | decoder only | no |
| 4 | TouchManager | `lib/TouchManager` | yes; polarity and mode provisional | yes | no |
| 5 | TouchGesture | `lib/TouchGesture` | yes; timings provisional | yes | no |
| 6 | CameraManager | `lib/CameraManager` | yes; settings provisional | resolution changes and ModeError recovery, against a fake driver (`test_camera_manager`) | no |
| 7 | WiFiManager | `lib/WiFiManager` | yes; scans, idle station, status details added; **now part of the firmware** | no (no host seam) | no |
| 8 | StorageManager | `lib/StorageManager` | yes; newest-first listing and chunked reads added | no (no host seam) | no |
| 9 | CommunicationManager | `lib/CommunicationManager` | protocol core; no transport attached (the dashboard uses the HTTP API) | yes | no |
| 10 | StateMachine | `lib/StateMachine` | yes | yes | n/a |
| 11 | BatteryManager | `lib/BatteryManager` | no (deferred) | no | no |
| 12 | PhoneLink | `lib/PhoneLink` | protocol core; idle (no transport) | yes | no |
| 13 | VisionXController | `lib/VisionXController` | yes; network, API, encoder click/long-press, events added | no (no host seam) | no |
| 14 | ErrorManager | `lib/ErrorManager` | yes; history now reported by `/api/status` and the console | yes | n/a |
| 15 | main.cpp | `src/main.cpp` | yes; wiring only | n/a | no |
| 16 | NetworkStore | `lib/NetworkStore` | yes: up to 6 networks in NVS (Preferences) | yes: `test_network_store` | no |
| 17 | NetworkPolicy | `lib/NetworkPolicy` | yes: automatic / phone priority / manual, failover, backoff, stability | yes: `test_network_policy` | n/a |
| 18 | NetworkSupervisor + LinkProbe | `lib/NetworkSupervisor` | yes: runs the policy, gateway/internet ping, mDNS | no (no host seam) | no |
| 19 | ApiBridge | `lib/ApiBridge` | yes: HTTP task ↔ main loop handoff | no (FreeRTOS) | no |
| 20 | ApiFormat | `lib/ApiFormat` | yes: JSON writer/reader, enum names, API documents | yes: `test_api_format` | n/a |
| 21 | HttpApi | `lib/HttpApi` | yes: esp_http_server REST + WebSocket, CORS | no (no host seam) | no |
| 22 | DeviceConsole | `lib/DeviceConsole` | yes: USB serial log, Wi-Fi provisioning, pairing code | no (no host seam) | no |
| 23 | DeviceAuth | `lib/DeviceAuth` | yes: pairing code, constant-time check, lockout | yes: `test_device_auth` | no |
| 24 | AviFormat | `lib/VideoFormat` | yes: MJPEG-in-AVI bytes | yes: `test_avi_format` | n/a |
| 25 | BleLink | `lib/BleLink` | yes (1.3): GATT service, VXB2 framing, request protocol, passkey on the OLED | yes: `test_ble_link` (framing, transfer, protocol); framing cross-checked with the website | no |

## Using it

1. Build and upload (only when you decide to flash): `~/.platformio/penv/bin/pio run -e xiao_esp32s3 -t upload`.
2. Open the console: `~/.platformio/penv/bin/pio device monitor` (115200 baud). Type `help`.
3. Add networks (passwords are typed blind and never printed):
   `wifi scan`, then `wifi add <number>`; for the phone hotspot `wifi add <number> phone`.
4. `status` prints the IP address; the OLED status line shows it too.
5. Open the dashboard on the laptop (`~/Documents/VisionX_V1_Dashboard`, see its README) with `?device=<ip>`.

6. Pair the companion: it asks the glasses to show the pairing code (`POST /api/pair/show`), the code appears on the OLED for 60 s, and you type it into the companion. The code is never sent over the network by that request. Fallback: type `auth show` on the USB console to print it. `auth new` revokes every dashboard. (A touch hold records video; it does not show the pairing code.)
7. No network in reach? The glasses open the WPA2 network `VisionX-Setup-XXXX` (password on the OLED). Join it and open `http://192.168.4.1/setup`. `wifi setup` opens it on request.

The HTTP/WebSocket contract is the dashboard's `API.md`.

**Secrets:** Wi-Fi passwords and the pairing code are stored in NVS. The flash is unencrypted, so anyone with physical access to the board can read them. They are never sent over HTTP or printed in the log. `auth show` prints the code only on request, and `POST /api/pair/show` only draws it on the OLED.

**Encryption:** HTTP is not encrypted, so a device on the same network that captures traffic could read the code.

OLED backend, no battery | n/a | no |

## Build and test

```sh
# Host tests (no board). On this Mac the default macOS 27 SDK fails to link, so select 26.5:
SDKROOT=/Library/Developer/CommandLineTools/SDKs/MacOSX26.5.sdk ~/.platformio/penv/bin/pio test -e native

# Compile-time check tests for config.h (host compiler, then the ESP32-S3 compiler)
test/compile_fail/run.sh c++ ~/.platformio/packages/toolchain-xtensa-esp32s3/bin/xtensa-esp32s3-elf-g++

# On-board tests: build only, or build + upload + run with the board on USB
~/.platformio/penv/bin/pio test -e xiao_esp32s3 --without-uploading --without-testing
~/.platformio/penv/bin/pio test -e xiao_esp32s3

# Firmware build (no upload)
~/.platformio/penv/bin/pio run -e xiao_esp32s3
```

`pio run` builds the firmware from `src/main.cpp` (Module 15). The `-I include` build flag in `platformio.ini` is required: without it the `lib/` modules find the toolchain's own `config.h` instead of `include/config.h`.

## Ground rules

- Camera and microSD pins are fixed by the board and never reassigned. No GPIO is used twice.
- The firmware never formats or repartitions the microSD card.
- A module is "done" only after all three gates in `docs/TEST_LOG.md`, with recorded evidence.
- Unknown hardware details (OLED controller and address, TTP223 output mode, battery specification) are measured, not assumed.
