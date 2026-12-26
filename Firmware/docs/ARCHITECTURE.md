# VisionX V1 architecture

## The modules (15 original + 7 network/API modules, firmware 1.1.0-dev)

| # | Module | Location | Responsibility | Hardware access |
|---|---|---|---|---|
| 1 | config.h | `include/config.h` | Pin assignments, feature switches, timings; compile-time checks that no GPIO is reused or reserved | none |
| 2 | DisplayManager | `lib/DisplayManager` | Display lifecycle, startup/status screens, timed messages, error screen, redraw only on change; automatic panel recovery with backoff (1.5.0) | Through `IDisplayBackend`; the I2C OLED adapter is pending |
| 3 | EncoderManager | `lib/EncoderManager` | KY-040 decoding: whole detents (interrupt-driven quadrature), debounced button press/release, event queue | GPIO + CLK/DT interrupts |
| 4 | TouchManager | `lib/TouchManager` | Reads the TTP223 SIG output: edges logged by a GPIO interrupt with their times (1.5.0), polled level as the fallback; stability filter on the edge times; overflow → resync; TouchDown/TouchUp event queue | GPIO + CHANGE interrupt, through `ITouchInput` (`GpioTouchInput`, `TouchEdgeRing`) |
| 5 | TouchGesture | `lib/TouchGesture` | Turns TouchManager's TouchDown/TouchUp events into Tap, DoubleTap and TripleTap (taps <= 250 ms, <= 300 ms apart; decided after the gap) and LongPress (1 s) gestures | none (uses TouchManager's public API) |
| 6 | CameraManager | `lib/CameraManager` | OV2640 init (config.h pins, PSRAM buffer), JPEG capture, one borrowed frame at a time with explicit release | camera (esp32-camera) |
| 7 | WiFiManager | `lib/WiFiManager` | The radio only, through public ESP-IDF APIs (no Arduino `WiFi`): station mode (non-blocking connect, 5 s retry) or WPA2 access point configured before the radio starts; driver without NVS; state / IPv4 / RSSI status | Wi-Fi (esp_wifi / esp_netif / esp_event) |
| 8 | StorageManager | `lib/StorageManager` | microSD mount (FAT, never formats) on a dedicated SPI controller; JPEG saves as IMG_nnnnnn.jpg (exclusive temp file, sync, non-replacing rename); bounded listing, metadata, deletion; capacity and status; v2: `VXMETA/CARD.ID`, append-only `MEDIA.IDX` (`MediaIndex.h/.cpp`, pure), CRC-32, ids never reused | SPI SD (Arduino SD + VFS POSIX) |
| 9 | CommunicationManager | `lib/CommunicationManager` | Transport-independent message layer: VisionX protocol v1 frames (CRC-32), chunking, in-order reassembly into a caller buffer, one transfer each way, timeouts, errors. Link behind `ICommTransport`; BLE vs Wi-Fi not decided, no transport implemented | none (through a future transport adapter) |
| 10 | StateMachine | `lib/StateMachine` | Operating states and allowed transitions; pure logic. V1 proposal: Booting, Idle, Capturing, Saving, Transferring, Fault; 11 events; one transition table; rejected/invalid events never change the state | none |
| 11 | BatteryManager | `lib/BatteryManager` | Battery voltage and approximate level. **Deferred** until the battery and sensing circuit are verified | ADC |
| 12 | PhoneLink | `lib/PhoneLink` | Phone protocol v1 (proposed: Hello, CommandRequest CapturePhoto/GetStatus/SendPhoto, responses, StatusReport, PhotoData) and logical session; validates requests into one pending action for the controller; queues small responses (4 lent slots). No execution, no transport, no authentication | none (messages via CommunicationManager, through the controller) |
| 13 | VisionXController | `lib/VisionXController` | Orchestration: startup order, inputs (touch double tap = photo, continuous 1 s hold = start/stop video, single and triple tap = no action, encoder long press = AI request, rotation = answer pages; one analysis in flight at a time; in Fault, 1 s hold or encoder long press = recovery; loop timing and system diagnostics for the status), capture -> save with StateMachine events, PhoneLink <-> CommunicationManager bridging and request outcomes, display status. Owns no manager (references from main.cpp) | none directly |
| 14 | ErrorManager | `lib/ErrorManager` | Bounded diagnostic history: a fixed ring of 32 error records (source, severity, event, the module's own error code, caller timestamp), oldest overwritten and counted, plus counters. Records only; decides nothing. Reset reason and serial output are not part of it | none |
| 15 | main.cpp | `src/main.cpp` | Construct modules (static storage, once each), `setup()` -> `controller.begin(millis())`, `loop()` -> `controller.update(millis())`; wiring only, no logic. Constructs no WiFiManager and no BatteryManager; attaches no transport and no display backend | - |
| 2b | OledBackend | `lib/OledDisplay` | `IDisplayBackend` for SSD1306/SH1106 over I2C (Wire, port 0); address probe 0x3C/0x3D; 5x7 font | I2C |
| 16 | NetworkStore | `lib/NetworkStore` | Up to 6 saved Wi-Fi networks (SSID, passphrase, phone flag, success history) in NVS; passphrases only to the radio | NVS (Preferences) |
| 17 | NetworkPolicy | `lib/NetworkPolicy` | Which network, when to scan/connect/back off/switch: automatic, phone priority, manual; pure logic | none |
| 18 | NetworkSupervisor + LinkProbe | `lib/NetworkSupervisor` | Executes NetworkPolicy with WiFiManager; gateway/internet ping; mDNS (`visionx.local`, `_http._tcp`, `_visionx._tcp` with TXT id/api/fw) | Wi-Fi (through WiFiManager), ICMP, mDNS |
| 19 | ApiBridge | `lib/ApiBridge` | Snapshot / single request slot (one caller at a time: HTTP task, BleLink worker) / event rings between those tasks and the main loop | none (FreeRTOS primitives) |
| 20 | ApiFormat | `lib/ApiFormat` | JSON writer/reader, enum names, API documents; `HttpRange` (Range parsing, v2) | none |
| 21 | HttpApi | `lib/HttpApi` | REST API + `/ws` WebSocket on esp_http_server, CORS; never calls a manager | TCP (esp_http_server) |
| 22 | DeviceConsole | `lib/DeviceConsole` | USB serial log and Wi-Fi provisioning commands | USB CDC Serial |
| 23 | DeviceAuth | `lib/DeviceAuth` | API pairing code (NVS, hardware RNG), constant-time check, per-client lockout | NVS, RNG |
| 24 | AviFormat | `lib/VideoFormat` | MJPEG-in-AVI header, chunk and index bytes; header parser | none |
| 25 | BleLink (1.3) | `lib/BleLink` | Bluetooth LE GATT service: VXB2 framing (fragment index), request protocol (BleSession) through ApiBridge, LE Secure Connections + pairing code, passkey on the OLED. Media stay on Wi-Fi | BLE (Bluedroid, Arduino `BLE` library) |
| - | Common | `lib/Common` | `Util.h`: the one definition of shared helpers (counters, byte order, secure zeroing, deadlines, readable alphabet); `DeviceId.h` (1.5.0): `deviceId` from the factory MAC; `Crc32.h` (zlib CRC-32, shared); `WallClock.h` (time validity) | eFuse MAC read (ESP32 only) |

## Dependency rules

```
inputs (Encoder, Touch -> TouchGesture) --events--> VisionXController <--> StateMachine
VisionXController --commands--> Display, Camera, Storage, Battery, PhoneLink
PhoneLink <--messages (moved by VisionXController)--> CommunicationManager -> transport adapter (ICommTransport; BLE or Wi-Fi, not decided) -> WiFiManager / BLE owner
VisionXController -> ErrorManager (report only; managers return their own codes and do not call it)
VisionXController -> NetworkSupervisor -> WiFiManager, NetworkStore, NetworkPolicy, LinkProbe
HttpApi (own task) <--snapshot / request slot / events--> ApiBridge <--> VisionXController (main loop)
VisionXController -> DeviceConsole (log); DeviceConsole -> NetworkSupervisor / NetworkStore (provisioning), ApiBridge (read snapshot)
every module -> config.h
```

- Managers never call each other, except the fixed chain CommunicationManager -> transport adapter -> radio owner. Only VisionXController reports to ErrorManager. PhoneLink does not call CommunicationManager: VisionXController passes complete messages to PhoneLink and hands PhoneLink's lent responses to CommunicationManager. CommunicationManager only talks to the adapter (`ICommTransport`); the adapter uses the radio owner's network and never starts or stops the radio.
- Only VisionXController issues commands across modules. Only main.cpp constructs and wires modules.
- No circular includes.

## Common module contract

Every manager provides:
- `begin()`: bounded time; returns a status (ready / not present / failed). Never blocks forever on missing hardware.
- `update(nowMs)`: called every loop; never blocks.
- `status()`: current state; can change at runtime (e.g. card removed).
- Errors are returned as codes; VisionXController reports the significant ones to ErrorManager. Never only printed.

Hardware access sits behind a small interface in each module so the logic can be tested on the Mac with fakes.
Modules 5, 9, 10, 12, 13 and 14 contain no hardware access at all.

## Build order

Proposed: 1 -> 14 -> 5 -> 4 -> 10 -> 3 -> 2 -> 8 -> 6 -> 7 -> 9 -> 12 -> 11 -> 13 -> 15.
ErrorManager was planned early so every module could report to it; it was built as Module 14, after the controller, which is its only reporter. BatteryManager comes late because the battery is not yet verified.
Each module passes its three gates (see `TEST_LOG.md`) before the next one starts.

## Threads (1.1.0-dev)

| Task | Core | Runs | May touch |
|---|---|---|---|
| Arduino loop | 1 | VisionXController and every manager | everything except HttpApi internals |
| esp_http_server | 0 | HttpApi handlers and queued WebSocket sends | ApiBridge only; DeviceAuth under `authLockEnter/Exit` |
| `vx_ble` worker (1.3) | 0 | BleLink: reassembly, BleSession requests, notifications | ApiBridge only; DeviceAuth under `authLockEnter/Exit` |
| Bluedroid (BT) task | 0 | GATT/GAP callbacks | BleLink's frame queue and flags only |
| ESP-IDF event / Wi-Fi / ping / mDNS tasks | 0 | driver callbacks | their module's spinlocked record only |
| encoder interrupt | 1 | QuadratureDecoder step | the decoder, under its spinlock |
| touch interrupt (1.5.0) | 1 | `onTouchEdge` (IRAM): input register read, `esp_timer` time, push | the edge ring only (lock-free single producer; the main loop is the single consumer) |

The single-task rule of the original modules still holds: no manager is called from more than one task.

### Startup order (1.3.0-dev)

1. `setup()`: `controller.begin()`. It starts the console, ApiBridge, display, inputs, camera and storage, and loads the saved networks. The radio is not started yet.
2. `loop()`: `controller.update()`. The first pass starts the Wi-Fi station. The HTTP server starts on the first connection, or when the setup network opens.
3. `loop()`: in the first pass where `HttpApi::running()` is true, `ble.begin()` runs, once per boot. Its internal-heap check then sees Wi-Fi and the HTTP server.
4. `loop()`: `ble.update()`, which shows the pairing passkey on the OLED.

## Firmware 1.5.0 additions (2026-12-16)

- **Touch edge log.** `GpioTouchInput` attaches a CHANGE interrupt (attached on the core that runs `setup()`, core 1, with the Arduino GPIO ISR service) whose IRAM handler pushes (level, millis) into a `TouchEdgeRing` (`config::kTouchEdgeRing` = 32, power of two, compile-time checked). The ring uses `std::atomic` head and tail counters with acquire/release ordering; the producer never waits, a full ring counts an overflow. TouchManager replays the edges at their own times, so the 20 ms stability rule and the gesture timing are measured in interrupt time, not loop time. On an overflow it resyncs to the sampled level without events and TouchGesture cancels the waiting taps.
- **Display recovery.** DisplayManager re-probes the panel itself after a failure (1 s doubling to 30 s, at most one backend call per `update()`), then redraws the view held in RAM.
- **Diagnostics.** `main.cpp` provides an `IDiagnosticsSource` (heap_caps, `uxTaskGetStackHighWaterMark` of the loop task, `httpd` and `vx_ble`); the controller reads it at most once a second into the snapshot and measures every loop iteration. No loop-task watchdog (reasons in `lib/VisionXController/README.md`).
- **Identity.** `deviceId` (factory MAC), `bootId` (`esp_random()` once per boot), `requestId` (per boot): together they name an analysis request. Every API change is additive; with protocol v2 (below) `apiVersion` became 2.

## Protocol v2 (firmware 1.5.0, 2026-12-16)

The complete client contract is [`docs/PROTOCOL.md`](PROTOCOL.md) (`apiVersion` 2, additive).

| Concern | Where | Pure / host-tested |
|---|---|---|
| CRC-32 (zlib) | `lib/Common/Crc32.h`, used by StorageManager and CommProtocol | yes (`test_media_index`, `test_communication`) |
| Index line format, parser, torn tail, id high-water (`nextMediaId`), `CARD.ID` format | `lib/StorageManager/MediaIndex.h/.cpp` | yes (`test_media_index`) |
| `VXMETA` files, appends, lookups | `StorageManager.cpp` (ESP32) | no: compiled only |
| Range parsing and decision | `lib/ApiFormat/HttpRange.h/.cpp` | yes (`test_media_index`) |
| 206 / 416 streaming | `HttpApi::streamMedia` (ESP32) | no: compiled only |
| v2 JSON (info, status, items, hello, paging) | `lib/ApiFormat/ApiJson.cpp` | yes (`test_api_format`, `test_ble_link`) |
| Time validity | `lib/Common/WallClock.h`; SNTP start in NetworkSupervisor; `IWallClock` in the controller (main.cpp implements it) | validity and controller use: yes; SNTP: compiled only |

Data flow of a photo: the controller reads the wall clock → `saveJpeg(frame, capturedAt)` computes the CRC from the frame buffer, writes the temp file, syncs, verifies the size, renames, then appends the `MEDIA.IDX` line → the `StorageMediaMeta` goes into the `Capture` response and `CAPTURE_COMPLETE`. Listings read the directory once and the index once per page. The main loop does all card I/O; the HTTP and BLE tasks only see the snapshot and request results (ApiBridge), as before.
