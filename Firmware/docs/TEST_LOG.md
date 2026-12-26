# VisionX V1 test log

A module is complete only when all three gates pass, each with evidence recorded below.

1. **Coded**: builds for `xiao_esp32s3` with `-Wall -Wextra` and no warnings.
2. **Host-tested**: `pio test -e native` passes (fakes, normal and failure cases). Modules that are pure hardware wrappers record "n/a" with the reason.
3. **Board-verified**: an on-board test (`pio test -e xiao_esp32s3`) or a recorded serial log on the real hardware, run by the owner.

| # | Module | Coded | Host-tested | Board-verified | Evidence |
|---|---|---|---|---|---|
| 1 | config.h | yes: finalized 2026-10-19; builds for `xiao_esp32s3`, no warnings (2026-10-27) | yes: final revision re-tested 2026-10-27 (13/13 host tests, 35/35 compile-time checks on both compilers) | **no** | Module 1 section below. Wiring is provisional; the on-board test was built, not run |
| 2 | DisplayManager | partial: core builds for `xiao_esp32s3`, no warnings (2026-10-27); OLED backend pending | yes: `test_display_manager` 10/10 (fake backend) | no | `lib/DisplayManager/README.md`; controller, resolution, address and font unverified |
| 3 | EncoderManager | yes: builds for `xiao_esp32s3`, no warnings (2026-10-27) | decoder only: `test_quadrature` 5/5; GPIO/interrupt part has no host seam | no | `lib/EncoderManager/README.md`; direction, detent type, pull-ups, polarity and bounce unverified |
| 4 | TouchManager | yes: builds for `xiao_esp32s3`, no warnings (2026-10-27) | yes: `test_touch_gesture` (5 TouchManager cases) | no | `lib/TouchManager/README.md`; TTP223 polarity, output mode and wiring unverified |
| 5 | TouchGesture | yes: builds for `xiao_esp32s3`, no warnings (2026-10-27; V1 touch controls 2026-12-13) | yes: `test_touch_gesture` (20 TouchGesture cases, 2026-12-13) | no | `lib/TouchGesture/README.md`; timing defaults (250 / 300 / 1000 ms) not tuned on the device |
| 6 | CameraManager | yes: builds for `xiao_esp32s3`, no warnings (2026-10-27) | no (no host seam) | no | `lib/CameraManager/README.md`; sensor, PSRAM, XCLK and image settings unverified |
| 7 | WiFiManager | builds for `xiao_esp32s3` in a scratch build, no warnings (2026-10-27); **not part of the firmware** (no transport uses it; `main.cpp` does not construct it) | no (no host seam) | no | `lib/WiFiManager/README.md`; no connection, reconnection, AP, timeout or persistence behaviour verified |
| 8 | StorageManager | yes: builds for `xiao_esp32s3`, no warnings (2026-10-27) | no (no host seam) | no | `lib/StorageManager/README.md`; no card mounted, no file written; exFAT cards unsupported by the framework build |
| 9 | CommunicationManager | partial: protocol core builds for `xiao_esp32s3`, no warnings (2026-10-27); transport not decided, no adapter | yes: `test_communication` 16/16 (fake transport) | no | `lib/CommunicationManager/README.md`; no end-to-end path exists |
| 10 | StateMachine | yes: builds for `xiao_esp32s3`, no warnings (2026-10-27) | yes: `test_state_machine` 6/6 (every state x event pair) | n/a (no hardware) | `lib/StateMachine/README.md`; state model is a V1 proposal |
| 11 | BatteryManager | - (deferred: readiness gate not met) | - | - | `lib/BatteryManager/README.md`: no sensing circuit, battery, pin, divider or calibration on record |
| 12 | PhoneLink | partial: protocol/session core builds for `xiao_esp32s3`, no warnings (2026-10-27); transport undecided; stored-photo send blocked (no StorageManager read API) | yes: `test_phone_link` 14/14 | no | `lib/PhoneLink/README.md`; no phone app, no peer has used the protocol |
| 13 | VisionXController | yes: builds for `xiao_esp32s3`, no warnings (2026-10-27) | no: camera and storage managers have no host seam | no | `lib/VisionXController/README.md`; phone path idle (no transport), SendPhoto unavailable (no StorageManager read API), no OLED backend |
| 14 | ErrorManager | yes: builds for `xiao_esp32s3`, no warnings (2026-10-27) | yes: `test_error_manager` 9/9 | n/a (no hardware) | `lib/ErrorManager/README.md`; reporting wired in VisionXController; history not read or printed yet (main.cpp does not print it) |
| 15 | main.cpp | yes: builds for `xiao_esp32s3`, no warnings (2026-10-27); links the firmware (RAM 8.1 %, flash 11.5 %) | n/a (Arduino entry point only) | no | `src/README.md`; no transport, no OLED backend, no battery, SendPhoto unavailable; never flashed |
| 2b | OledBackend | yes: builds, 0 warnings (2026-10-30) | n/a (I2C hardware wrapper) | no | `lib/OledDisplay/README.md`; controller, size, address unverified |
| 16 | NetworkStore | yes: builds, 0 warnings (2026-10-30) | yes: `test_network_store` 10/10 | no | NVS persistence not run on the board |
| 17 | NetworkPolicy | yes: builds, 0 warnings (2026-10-30) | yes: `test_network_policy` 12/12 | n/a (no hardware) | thresholds are starting values |
| 18 | NetworkSupervisor + LinkProbe | yes: builds, 0 warnings (2026-10-30) | n/a (decisions tested in Module 17) | no | no scan, join, ping or mDNS tried |
| 19 | ApiBridge | yes: builds, 0 warnings (2026-10-30) | no (FreeRTOS) | no | |
| 20 | ApiFormat | yes: builds, 0 warnings (2026-10-30) | yes: `test_api_format` 8/8 | n/a (no hardware) | |
| 21 | HttpApi | yes: builds, 0 warnings (2026-10-30) | no (no host seam) | no | no request served on the board |
| 22 | DeviceConsole | yes: builds, 0 warnings (2026-10-30) | no (no host seam) | no | |
| 23 | DeviceAuth | yes: builds, 0 warnings (2026-10-30) | yes: `test_device_auth` 7/7 | no | NVS storage and RNG not run on the board |
| 24 | AviFormat | yes: builds, 0 warnings (2026-10-30) | yes: `test_avi_format` 4/4 | n/a (no hardware) | files not yet played from a real recording |

## Module 1: `include/config.h` (2026-10-19)

Status: **finalized for code review. Re-tested in its final form on 2026-10-27 (13/13 host tests; 35/35 compile-time checks with Apple clang and with GCC 8.4; on-board test built, not run). Not hardware-verified.** The pin values follow `docs/HARDWARE.md`; none of the external wiring has been checked on the board.

The results below are from the review pass (same day), which added fixed camera/microSD map locks, the camera PWDN/RESET overlap check and the all-constants pin list. They apply to that revision. The later finalization pass changed `config.h` without re-running anything (see the session log), so the final revision must be re-tested in the dedicated testing phase.

| Check | Command | Result |
|---|---|---|
| Host unit tests (Unity, 13 tests: pin values, chip GPIO range, the exact set of usable external pins, board-reserved pins, GPIO3/43 unassigned, pin list counts and distinctness, camera control pins vs assigned GPIOs, battery deferred, `kNoPin`) | `SDKROOT=/Library/Developer/CommandLineTools/SDKs/MacOSX26.5.sdk pio test -e native` | **13/13 passed**, built with `-std=c++11 -Wall -Wextra -Werror` |
| Pin list completeness (source check: every `constexpr Gpio` constant listed exactly once in `kPinAssignments`) | part of `test/compile_fail/run.sh` | **passed**: 27 pin constants |
| Compile-time checks, host compiler | `test/compile_fail/run.sh` (Apple clang 21) | **35/35 passed**: 2 must-compile cases + 33 must-fail cases, each rejected with its expected message |
| Compile-time checks, target compiler | `test/compile_fail/run.sh ~/.platformio/packages/toolchain-xtensa-esp32s3/bin/xtensa-esp32s3-elf-g++` (GCC 8.4) | **35/35 passed** |
| Target build of the on-board test (checks the whole fixed camera and microSD map, and cross-checks pins against the board variant's `pins_arduino.h`, at compile time) | `pio test -e xiao_esp32s3 --without-uploading --without-testing` (clean build) | **built, no warnings**, `firmware.bin` 255,520 bytes. PlatformIO prints "SKIPPED" because running was turned off. |
| On-board run (`test_values_on_target`, `test_psram_present`) | `pio test -e xiao_esp32s3` with the board on USB | **not run**: board not connected |

Mutation check (scratch copies, not committed). Each change to a production constant stopped the build with the matching message:
- first pass: encoder DT = GPIO3, touch = GPIO10 or GPIO8, encoder SW = GPIO43, SCL = SDA, camera Y2 = Y3, SD CS = GPIO1, battery enabled, battery pin = GPIO3;
- review pass: XCLK = 41, Y5 = 42, SD MISO = 42, SD MOSI = 42, SD CS = 41, PWDN = GPIO4 (also with the list reordered), RESET = GPIO21.

The board guard rejected a non-XIAO ESP32 build and a build without the USB CDC console. Removing `kBatterySensePin` from `kPinAssignments`, or adding a new pin constant without listing it, still compiles: the source check in `run.sh` is what catches those (it failed in both cases, as intended).

Notes:
- With the default macOS 27 SDK the native test binary does not link (`tapi error: malformed file` in `libSystem.tbd`). Selecting the 26.5 SDK through `SDKROOT` for the command works; this is a Mac toolchain issue, not a project issue.
- `pio test -vvv` on the board environment crashes in SCons while printing the `firmware.bin` command (`TypeError: '_Null' + 'str'`), after compiling and linking successfully. A normal-verbosity build is unaffected.

## Hardware bring-up checks (not run)

| Check | Method | Result |
|---|---|---|
| eFuse `STRAP_JTAG_SEL` (GPIO3 is unused either way) | `espefuse.py summary` (read-only) | not run: board not connected on 2026-10-19 |
| Module 1 on-board test | `pio test -e xiao_esp32s3` | not run |
| OLED controller, address, pin order | silkscreen + I2C scan | not run |
| TTP223 polarity and mode | multimeter / serial level log | not run |
| KY-040 pull-ups and rest levels | multimeter / serial level log | not run |
| OV2640 sensor ID and test photo | serial log | not run |
| microSD read-only mount and listing | serial log; card not modified | not run |
| Battery specification | label / datasheet / measurement | not run |

## Firmware board validation checklist (not run)

Prepared 2026-10-27 for the integrated firmware (`src/main.cpp`). Nothing below has been run: no firmware has been flashed. Run in order; stop at the first failure.

**Observability limit (decision needed first).** The firmware has no output channel today: no OLED backend, no serial output, no transport, and ErrorManager's history is not printed. Results can only be seen indirectly (files on the card, current draw). A small, bounded diagnostic print of `controller.status()` and the ErrorManager history from `main.cpp` would make most checks below observable; it is not added because it is a design decision.

| # | Check | Steps | Pass criterion |
|---|---|---|---|
| 1 | eFuse read-only summary | `espefuse.py summary` (read-only; never burn) | `STRAP_JTAG_SEL` recorded; nothing written |
| 2 | Module 1 on-board test | `pio test -e xiao_esp32s3` with the board on USB | `test_values_on_target` and `test_psram_present` pass |
| 3 | Flash the firmware | `pio run -e xiao_esp32s3 -t upload`, then `pio device monitor` | Boots; no panic, watchdog or brownout reset in the boot log (the firmware itself prints nothing) |
| 4 | Camera init | Boot with the camera fitted | Needs observability (decision above): `cameraInitError == None`, `state == Idle`; sensor PID 0x26 (OV2640) |
| 5 | SD mount | Boot with a FAT32 card (back it up first) | `/VISIONX` directory exists on the card afterwards; nothing else on the card changed |
| 6 | Capture via touch Tap | One short tap on the TTP223 | One new `IMG_000001.jpg` (then 000002, ...) in `/VISIONX`; opens as a valid VGA JPEG on a PC |
| 7 | Capture via encoder press | Press the KY-040 button once | One new image per press; no image on release or rotation |
| 8 | One capture per update | Tap and press at the same moment | Two images at most, never a corrupted one |
| 9 | Touch polarity / mode | Multimeter or level log on GPIO4 | Confirms active-high momentary output, or `config.h` updated with the measured values |
| 10 | Encoder pull-ups and direction | Multimeter; rotate | Rest level 11; no images from rotation |
| 11 | No card at boot | Boot without a card | No images; device in Fault (`StorageInit`) - observable only with the decision above |
| 12 | Card removed, then recovery | Remove the card, tap (save fails), reinsert, long-press | After the long-press, new taps save again |
| 13 | Full card | Use a nearly full card | Save fails cleanly; no partial `IMG_*.jpg`; no stale `.tmp` after the next boot |
| 14 | Capture duration | Time from tap to the file on the card | Recorded; `update()` is blocked for that long |
| 15 | Long run | Repeated captures for 30 min | No reset; numbering continues without gaps or overwrites |
| 16 | OLED | When a backend exists | Status, messages and the error screen appear as documented (not testable today) |
| 17 | Battery / power | When the battery hardware is verified | Deferred with BatteryManager; for now record USB supply current during capture |

## Session log

- 2026-10-19: project skeleton created (platformio.ini, docs, empty module folders). No code, no build yet. Committed as `a7ae7f6`.
- 2026-10-19: eFuse read attempted; board not connected, nothing read.
- 2026-10-19: Module 1 (`include/config.h`) implemented with host, compile-time and target-build tests. Not committed yet.
- 2026-10-19: Module 1 review pass: fixed camera/microSD map locks, PWDN/RESET overlap check, all pin constants in one list plus a source completeness check; results above. Not committed yet.
- 2026-10-19: Module 1 finalization pass (static review only; no tests, builds, compilers or hardware checks run). `config.h`: explicit parentheses in `isAssignedExceptCameraControl()` (same logic), corrected comments (compile-time checks don't cover a pin missing from `kPinAssignments`; the USB CDC guard can't stop code starting UART0; GPIO21 rule), two long lines wrapped. Pin values and checks unchanged. Not committed. Re-test deferred to the testing phase after all 15 modules.
- 2026-10-19: Module 2 (DisplayManager) core written: `DisplayManager.h/.cpp`, `DisplayBackend.h`. The OLED backend is not written (controller, resolution, address unverified). Static review only; not compiled, not tested. Not committed.
- 2026-10-19: Module 2 final static review: public types renamed with a `Display` prefix (`DisplayScreen`, `DisplayAvailability`, `DisplayLinkState`, `DisplayBackendResult`) to avoid collisions at integration; comment and README corrections (message timer runs while not Ready; exact input read bounds). No logic change. Not compiled, not tested. Not committed.
- 2026-10-19: Module 2 correction: a failed `present()` now keeps the cause (`DeviceNotResponding` when the backend reports no acknowledgement, otherwise `RenderFailed`); state handling unchanged. `invalidate()` was already declared in the header; no change needed. Static review only; not compiled, not tested. Not committed.
- 2026-10-19: Module 2 finalization (static review only; nothing compiled or run). No code defects found; comment/README corrections only: the 4 x 21 frame described as a logical format not yet known to fit the panel; `invalidate()` waits for an update() that can draw; message expiry counts as a view change for the single retry; wrap-safe timing, `StatusView` initialization and one-manager-per-display notes. Not committed.
- 2026-10-19: Module 2 pre-freeze inspection (static only). All files complete and balanced; all 14 declared functions defined once with matching signatures; no code defects. README: exact retry triggers and which null inputs are accepted. Not compiled, not tested. Not committed.
- 2026-10-19: Module 2 rebuilt from scratch as complete files (`DisplayBackend.h`, `DisplayManager.h`, `DisplayManager.cpp`, `README.md`) at the owner's request; same public API and behaviour. Changes from the previous version: copying `DisplayManager` disabled (one manager per display); `markChanged()` helper removed (sets `dirty_` directly); error code formatted as `uint16_t`. Static review only; not compiled, not tested. Not committed.
- 2026-10-19: Module 2 rewritten again as complete files against the master specification. Code change: `append()` measures line length with a bounded loop instead of `strlen()`. Documentation: status-field meanings, backend result meanings, explicit progress argument for `wrapText()`, `invalidate()` semantics, timing assumptions. Same public API. Static review only; not compiled, not tested. Not committed.
- 2026-10-19: Module 3 (EncoderManager) written: `EncoderManager.h/.cpp`, `README.md`. Interrupt-driven quadrature decoder (rest-state detent counting), polled 25 ms button debounce, 16-event queue dropping the newest on overflow. Uses `config::kEncoderClk/kEncoderDt/kEncoderSw`. Static review only; not compiled, not tested, no hardware check. Not committed.
- 2026-10-19: Module 3 refactor: pure `QuadratureDecoder.h` (header-only, `<stdint.h>` only) split out of `EncoderManager`; transition table replaced by equivalent cycle-position arithmetic; `EncoderManager.cpp` built only for `ARDUINO_ARCH_ESP32` so a host test can include the decoder alone. Public API and behaviour unchanged. Static review only; not compiled, not tested. Not committed.
- 2026-10-20: Module 3 documentation cleanup: README status row states that compilation is pending; `VISIONX_DECODER_INLINE` undefined at the end of `QuadratureDecoder.h`. No runtime change. Not committed.
- 2026-10-20: Module 3 reconstruction (complete files): `QuadratureDecoder.h` now uses an explicit transition rule (switch over the 8 valid transitions) instead of cycle-position arithmetic, has no forced-inline macro and no `volatile` (all access is serialized by the adapter's spinlock); `EncoderManager.cpp` drops `ARDUINO_ISR_ATTR`, stops the build if `CONFIG_ARDUINO_ISR_IRAM` is on, and resets the decoder under the spinlock in `begin()`. Same public API and behaviour. Static review only; not compiled, not tested, no hardware check. Not committed.
- 2026-10-20: Module 3 final static review: all files complete (the truncation in a pasted excerpt was not in the files). `transitionCode()` moved above its use in `transitionDirection()`'s case labels, so it is defined before being evaluated in a constant expression; no behaviour change. Not compiled, not tested. Not committed.
- 2026-10-20: Module 3 rebuilt against the master prompt (complete files). Half-cycle detent mode removed (single default: full cycle, rest 11, threshold 2). Interrupt lifecycle: the handler no longer receives the object; it feeds the manager named by a file-scope active pointer read under the spinlock, which `begin()` and the destructor clear under the same lock first, so an in-flight handler can never touch an object being reset or destroyed (independent of `detachInterrupt()` timing). One active manager at a time. Public API unchanged. Static review only; not compiled, not tested, no hardware check. Not committed.
- 2026-10-20: Module 4 (TouchManager) written: `TouchManager.h/.cpp` (pure C++, no Arduino), `TouchInput.h` (`ITouchInput`), `GpioTouchInput.h/.cpp` (ESP32 only), `README.md`. Polled, 20 ms stability filter, 8-event queue dropping the newest, glitch counter. Uses `config::kTouchSignal`; polarity/mode from `config.h`, with a reported provisional default (active-high, momentary) while they are Unverified; toggle mode refused. Static review only; not compiled, not tested, no hardware check. Not committed.
- 2026-10-20: Module 5 (TouchGesture) written: `TouchGesture.h/.cpp`, `README.md`. Consumes TouchManager events in order; Tap / DoubleTap / LongPress decided from event timestamps (defaults 250 / 300 / 600 ms, plus a 20 ms settle margin for decisions taken from the current time); 8-gesture queue dropping the newest. No changes to Modules 1-4. Static review only; not compiled, not tested. Not committed.
- 2026-10-20: Module 5 static review: `settleMs` now has a minimum of `kMinSettleMs` (TouchManager's default stability time, 20 ms); a press whose TouchUp was dropped upstream is now abandoned (and counted) instead of blocking a pending tap; README states the exact timing guarantees and the re-initialization requirement. Static review only; not compiled, not tested. Not committed.
- 2026-10-20: Module 6 (CameraManager) written: `CameraManager.h/.cpp` (ESP32 only), `README.md`. esp32-camera with config.h pins and XCLK, JPEG VGA quality 12, one PSRAM frame buffer; PSRAM checked with `psramFound()`; one borrowed frame at a time (capture refused and end() refused while held; invalid frames returned at once). Driver API checked against the pinned framework's `esp_camera.h`. Static review only; not compiled, not tested, no hardware check. Not committed.
- 2026-10-20: Module 7 (WiFiManager) written: `WiFiManager.h/.cpp` (ESP32 only), `README.md`. Station (runtime SSID/passphrase validated and kept in fixed RAM buffers, `persistent(false)`, framework auto-reconnect off, non-blocking retry at most every 5 s from `update()`) or WPA2 access point (no open AP); every start replaces the current mode; `end()` erases driver configs, switches the radio off and wipes credentials. API checked against the pinned framework's `WiFiSTA/WiFiAP/WiFiGeneric` sources. Static review only; not compiled, not tested, no hardware or network check. Not committed.
- 2026-10-20: Module 7 targeted corrections (static only): copy constructor and copy assignment confirmed deleted in the saved header (no change needed); README placeholder confirmed gone from the saved file. Access point start-up window investigated in the pinned framework: `mode(WIFI_AP)` starts the radio before `softAP()` can apply the configuration and the public API offers no way around it, so the previous/default (possibly open) AP may be on the air briefly; documented in the header and README, not eliminated. No code logic changed. Not compiled, not tested. Not committed.
- 2026-10-20: Module 7 hardening (static review only). Access point start fails closed (`AccessPointUnavailable`, radio untouched): the pinned framework starts the AP before `softAP()` can apply its configuration, and no public API avoids it; options A-D in the module README. Shutdown no longer calls `softAPdisconnect()` (it applies an open, empty AP config to a running AP). Connection now requires `WL_CONNECTED` plus a synchronous driver association check (`WiFi.BSSID()`), since the framework status is asynchronous and can be stale after a restart. `beginStation()` configures with `begin(..., connect=false)` and takes the connect result from `reconnect()`'s bool; the `begin()` fallback in retries (stale-status miscount) removed. Retained credential buffers removed (retries use the driver's config). Lost connections follow the retry interval (no rapid loop). Failed shutdown reports mode `Unknown` instead of `Off`. Not compiled, not tested, no hardware or network check. Not committed.
- 2026-10-20: Module 7 state review (static only). The reported missing `state_ = StationConnecting` in `beginStation()` is not present in the saved file (it is set together with `mode_ = Station` on the success path); no code change needed. Configure-only `WiFi.begin()` re-traced: every refusal returns `WL_CONNECT_FAILED`, any other result means the requested config is in the driver, so treating `WL_CONNECT_FAILED` as refusal is kept (fail-safe: possibly spurious, never an unintended config); comment and README made precise, ambiguity recorded as unresolved. README: AP unavailable pending an architectural decision; `getMode()` trust and stale-`WL_CONNECTED` early-return noted. Not compiled, not tested. Not committed.
- 2026-10-20: Module 7 reimplemented on public ESP-IDF APIs (static review only). The Arduino `WiFi` object is no longer used: its AP start cannot apply the configuration before the radio starts. Both modes now follow init (nvs_enable = 0, RAM storage) -> set_mode -> set_config -> start; the secured AP (WPA2-PSK, CCMP) is configured before start, so no open/default AP is started. Event callbacks update a spinlock-protected record gated per session; StationConnected requires association + IPv4 events plus synchronous driver/netif checks. Attempt-based retry (5 s interval, 20 s attempt timeout). Ownership flags for driver/radio/netifs/handlers with honest ShutdownFailed and mode Unknown; shared netif init and default event loop never torn down; foreign driver/netifs refused with DriverInUse. Public API changes listed in the module README (no call sites yet). Not compiled, not tested, no hardware or network check. Not committed.
- 2026-10-20: Module 7 lifecycle hardening (static review only; the bundled IDF 4.4.7 library was inspected read-only with nm/objdump, nothing built or run). Netif failure clean-up now always uses esp_netif_destroy_default_wifi() (disassembly shows esp_netif_attach_wifi records the netif in an internal table before creating the driver glue, so esp_netif_destroy() alone left a dangling entry). Event-handler registration transactional with ownership claimed first and kept if rollback fails. AP: start timeout (AccessPointStartTimeout, 5 s) and unexpected stop (AccessPointStopped) shut the radio down and enter Failed. Destructor releases in order and on any failure sets a fail-stop flag (DriverInUse until reboot) instead of leaving a pointer to the destroyed object. Event correlation: pendingStops counter (posting-order delivery, one STOP per stop of a started driver) ignores a previous session's START/STOP events; residual assumption documented. New status field resourcesHeld. Not compiled, not tested, no hardware check. Not committed.
- 2026-10-25: Module 7 lifecycle fixes (static review only). (1) Ownership: shutdownRadio() returns without touching anything when the object has no radio or driver, resetLink() runs only for the owner's own session, and the destructor of an instance owning nothing returns at once, so a DriverInUse failure or destroying a never-started instance can no longer reset another manager's event record. (2) Stop reservation: the sessionStopSeen check and the pendingStops increment now happen in one spinlock section; a failed stop withdraws only its own reservation (newestReserved flag, consumed last in FIFO order) instead of blindly decrementing. Residual assumption (one STOP per successful stop of a started driver) documented. Not compiled, not tested, no hardware check. Not committed.
- 2026-10-25: Module 8 (StorageManager) written: `StorageManager.h/.cpp` (ESP32 only), `README.md`. Arduino SD library mount on a dedicated SPIClass(HSPI) with the config.h pins, format_if_empty = false; file I/O through the VFS POSIX calls. Save: exclusive IMG_nnnnnn.tmp, chunked writes from the caller's buffer, fsync, close, non-replacing rename to IMG_nnnnnn.jpg; next number recovered by one directory scan at begin(). Bounded sorted listing by sequence, metadata, deletion, cached capacity. Framework behaviour checked read-only (SD/SPI sources, ffconf.h, disassembly of the bundled VFS-FAT open/rename/fsync). Static review only; not compiled, not tested, no card used. Not committed.
- 2026-10-25: Module 8 hardening (static review only). Media errors (EIO/ENODEV) now invalidate all cached mount data (capacity, image count, next sequence, last saved name fully zeroed; cleanup counter kept) while the card stays mounted until end() + begin(). Temporary-file removal reports its errno: during the begin() scan a card error ends begin() with MediaError (unmounted) instead of reaching Ready; during a failed save the original error is kept, the cleanup failure counted, and a card error enters MediaError. Saves now stat() the closed temporary file (regular file, exact size) before the rename; new result VerifyFailed. Not compiled, not tested, no card used. Not committed.
- 2026-10-25: Module 9 (CommunicationManager) core written: `CommProtocol.h/.cpp` (VisionX protocol v1: 20-byte big-endian header, CRC-32 over header bytes 0-15 + payload, strict decode), `CommTransport.h` (`ICommTransport`: isReady, linkGeneration, maxFrameSize, sendFrame Sent/Busy/Failed), `CommunicationManager.h/.cpp` (chunking at min(transport, 1044) bytes per frame, borrowed send buffer, single in-order reassembly into a caller buffer, pending-message hold, 5 s reassembly and send-stall timeouts, link-change handling), `README.md`. Transport not decided (ARCHITECTURE: BLE and/or Wi-Fi later): no adapter written, no transport chosen. Pure C++, no Arduino headers. Static review only; not compiled, not tested. Not committed.
- 2026-10-25: Module 9 static audit. Saved source complete (codec signatures match their uses; encodeFrame writes nothing on invalid input; status() sets all 23 fields); suspected omissions were transcript artifacts. Corrected: CommResult comments (InvalidArgument does not cover type 0, which is InvalidType; Cancelled only from cancelSend()), end()/begin() comment (borrow ends with state Idle), README states the receiver's chunk-size rule (variable sizes accepted, offsets from bytes received), ARCHITECTURE flow now includes the transport adapter boundary. No code logic changed. Not compiled, not tested, no transport. Not committed.
- 2026-10-25: Module 9 correction (static only). `encodeFrame()` now rejects headers that `decodeFrame()` would reject (type/transferId 0, chunkIndex >= chunkCount, inconsistent lengths) before writing anything; both use one shared `checkHeaderFields()`, so the rules cannot drift. Variable receiver chunk sizes and the wire format unchanged. `failOutgoing()` already cleared the borrowed `txData_`/`txLength_` (no change needed). Not compiled, not tested, no transport. Not committed.
- 2026-10-25: Module 10 (StateMachine) written: `StateMachine.h/.cpp`, `README.md`. No state model existed; minimal V1 proposal: Booting (initial), Idle, Capturing, Saving, Transferring, Fault; 11 events; one table of 16 rules (FatalError in Fault = Ignored, everything unlisted = Rejected, out-of-range = InvalidEvent, state unchanged in all three); recovery only Fault -> Booting via RecoveryRequested; no chaining, no reset. Pure C++11, no heap/globals/hardware; compile-time checks tie counts and name tables to the enums. Static review only; not compiled, not tested. Not committed.
- 2026-10-25: Module 10 final static review. All 16 rules re-checked against the README table (each state/event pair once; only defined values; Fault+FatalError the only Ignored rule); handleEvent() changes the state only on Accepted via check(), so both always agree; check() safe with a null pointer; out-of-range events give InvalidEvent before any table lookup; names cannot drift (static_asserts); state private, changed only to table values. No code defects. Documentation: "no globals" replaced by "no mutable global state (immutable internal tables)" in header and README; README status adds that the state model is a proposed V1 model. The module README already had no stale "not started" text and each table had one Module 10 row (no change needed). Not compiled, not tested, not integrated. Not committed.
- 2026-10-25: Module 11 (BatteryManager) readiness check, repository evidence only: gate NOT met (no sensing circuit on the board, battery unspecified, no ADC pin free or assigned, divider/filter/formula/calibration undecided, nothing measured). Implementation stays deferred; no ADC code, no config.h change. Module README now lists the missing facts and the minimum evidence to unblock. Not committed.
- 2026-10-25: Module 12 (PhoneLink) written: `PhoneLink.h/.cpp`, `README.md`. Proposed VisionX Phone Protocol v1 over CommunicationManager message types (Hello 0x01, HelloAck 0x02, CommandRequest 0x10, CommandResponse 0x11, StatusReport 0x12, PhotoData 0x20; big-endian, exact lengths); commands CapturePhoto/GetStatus/SendPhoto(sequence 1-999999, no paths); session None/Active (Hello is not authentication; resetSession() on link change); one pending request with accept/reject/complete/reportStatus correlated by requestId and phase; 4 fixed response slots lent one at a time to match CommunicationManager's borrowed send buffers. Integration gap found: StorageManager has no read API, so sending a stored photo is blocked until Module 8 gets one (not changed here). Pure C++, no heap. Static review only; not compiled, not tested. Not committed.
- 2026-10-25: Module 12 static audit. Confirmed defect fixed: a valid Hello that restarted a session on the same link kept the previous session's queued responses, which would have been sent before the new HelloAck; handleHello() now calls resetSession() (drops queued responses and the pending request, keeps a lent response's memory and marks it stale) before activating the session and queuing the ack. Counters unchanged. Ownership, request correlation, Accepted vs Completed, no manager/StateMachine calls, no authentication claim, transport undecided, no battery data, enums/lengths/README tables re-checked: consistent. Not compiled, not tested. Not committed.
- 2026-10-25: Module 12 edge case fixed (static only): with a full response queue, handleMessage() returned QueueFull before recognizing a valid Hello, so a session restart was blocked behind obsolete responses. A valid Hello (1 byte, version 1) now bypasses the full-queue check; resetSession() frees every slot except a lent one, so the HelloAck fits without touching a borrowed buffer. All other messages, including malformed or wrong-version Hellos, still get QueueFull with no change. README backpressure section updated. Not compiled, not tested. Not committed.
- 2026-10-26: Module 13 (VisionXController) written: `VisionXController.h/.cpp`, `README.md`. Owns no manager (ControllerModules references from main.cpp). Startup: display/encoder/touch/gestures optional, comm core started without transport (no radio), camera + storage essential (StartupCompleted or FatalError). Capture -> save synchronous with every StateMachine result checked; frame released once after saveJpeg; MediaError -> Fault; LongPress in Fault -> RecoveryRequested + startup again. Phone: one message per update into PhoneLink (QueueFull kept), GetStatus from real manager status, CapturePhoto accept -> capture -> complete (outcome kept if the queue is full), SendPhoto rejected Unavailable (no StorageManager read API); responses lent to CommunicationManager only with a ready transport, released after Sending ends. Static source inspection only: nothing compiled, no tests or test scripts run, no hardware used. Not committed.
- 2026-10-26: Module 13 static audit. Fixed: (1) enterFault() ignored the FatalError result; it now records the fault only on Accepted/Ignored and otherwise counts unexpectedTransitions (new status field), as do all refused flow-required events; (2) one update() could start up to three synchronous captures (phone, Tap, encoder press); now at most one per update, later inputs stay queued in their modules and a phone capture stays pending (not accepted). README: transition-result handling, one-capture rule, and what is reported when a manager succeeds but a transition is refused. Module README status was already single and correct. Static inspection only; not compiled, not tested. Not committed.
- 2026-10-26: Module 13 final static pass. No code defects found; `VisionXController.h/.cpp` unchanged. Re-checked against the saved headers: PhoneLink (accept/reject/complete/reportStatus phases and results, WrongRequest/QueueFull handling, lend/release/retry), CommunicationManager (begin, message/releaseMessage, send borrow until Sending ends), CameraManager (captureJpeg holds no frame on failure; releaseFrame exactly once), StorageManager (saveJpeg Ok only on success; MediaError), StateMachine (check/handleEvent results). One-capture-per-update guard, pending phone request id and stashed completions confirmed. Status marked source-complete in the module README, README.md and this table. Not compiled, not tested, no hardware used. Not committed.
- 2026-10-26: Module 13 final fault-display and lifecycle pass (static only). DisplayManager guarantees error-screen priority (showMessage() refused with ErrorScreenActive while the error is active; showStatus() changes only the base screen; visibleScreen() order error > message > base), so messages after enterFault() and status refreshes in Fault never replace the error screen; no controller guard was needed. Fixed in handleRecovery(): (1) the status-view cache stayed valid after showStartup("Restarting") replaced the base screen, so a repeated identical view would not have been redrawn; the cache is now invalidated; (2) a refused RecoveryRequested in Fault was not counted; it now increments unexpectedTransitions. README display and recovery sections updated. Not compiled, not tested, no hardware used. Not committed.
- 2026-10-26: Module 14 (ErrorManager) written: `ErrorManager.h/.cpp`, `README.md`. Fixed ring of 32 records of 16 bytes each (sequence, caller timestamp, source, severity, event, the module's own error code, detail); when full, the oldest record is overwritten and counted; invalid enum values are refused and counted; get() in age order. Never exposes an unwritten slot. Saturating counters, no heap, no Serial, no time source, no manager calls. VisionXController integration: `ControllerModules` gains `ErrorManager& errors` (last member); reports at optional/essential/comm init failure, capture failure, save failure (Critical in MediaError), every required transition refusal (routed through one helper that also increments unexpectedTransitions), and permanent response drops. Expected conditions (busy/rejected requests, QueueFull, temporary send refusals, SendPhoto Unavailable) are not reported. Controller behaviour otherwise unchanged. ARCHITECTURE: only the controller reports; reset reason and serial output are not in Module 14. Static source inspection only: not compiled, no tests or test scripts run, no hardware used. Not committed.
- 2026-10-27: Integration repair pass (static only). Checked every VisionXController call against the actual headers: ControllerModules (all ten references, including PhoneLink and ErrorManager; no status fields in it), PhoneLink, CommunicationManager (CommResult values), StateMachine (table and TransitionResult), Camera/Storage/Display/Touch/Gesture/Encoder APIs and field names, plus the constructor initializer order and ErrorManager calls. No source defect found; no source changed. Docs: README status sentence (was "Module 1 is finalized…") now matches the module table; ARCHITECTURE lists 9 and 12 among the modules without hardware access, matching their rows. Not compiled, no tests or test scripts run, no hardware used. Not committed.
- 2026-10-27: VisionXController runCapture(): a CaptureRequested refused while StateMachine is Idle (where Module 10 accepts it) was counted as an ordinary requestsRejected. It is now a state mismatch: transitionRefused() (one unexpectedTransitions count, one ErrorManager record) and enterFault(StateMismatch). Refusals outside Idle stay ordinary rejections and are not reported. A phone request that was already accepted is still completed as Failed. Controller README updated (inputs, capture step 1, error-reporting table). Static inspection only: not compiled, no tests run, no hardware used. Not committed.
- 2026-10-27: VisionXController handlePhoneCapture(): a states.check(CaptureRequested) refusal while Idle was answered Busy and counted in requestsRejected, which hid the same state mismatch fixed in runCapture(). Now it is answered NotAllowed; once that reply is queued, it goes through transitionRefused() (one unexpectedTransitions count, one ErrorManager record) and enterFault(StateMismatch). With PhoneLink full the request stays AwaitingDecision and is decided again, so the refusal is counted once. Busy (Capturing/Saving/Transferring) and NotAllowed (Booting/Fault) are unchanged and not reported. Controller README phone table updated. Static inspection only: not compiled, no tests run, no hardware used. Not committed.
- 2026-10-27: Module 15 (main.cpp) written: `src/main.cpp`. Constructs once, in static storage and in this order: DisplayManager(nullptr) (no OLED backend), EncoderManager, GpioTouchInput, TouchManager(&touchInput), TouchGesture(&touch), CameraManager, StorageManager, CommunicationManager (no transport attached), StateMachine, PhoneLink, ErrorManager; then ControllerModules in the header's field order and VisionXController. setup() calls controller.begin(millis()) once; loop() calls controller.update(millis()). No manager begin()/update() is called directly. No WiFiManager, no BatteryManager, no radio, no Serial output; the error history is not printed. Docs updated (README, ARCHITECTURE, src/README, controller and ErrorManager READMEs). Static inspection only: not compiled, no tests run, nothing flashed, no hardware used. Not committed.
- 2026-10-27: Integration and validation phase (first builds and software tests). Final-code selection: the saved source is the approved version of every part; the accepted VisionXController CaptureRequested-in-Idle corrections (runCapture() line 272, handlePhoneCapture() line 441) are present. Firmware build `pio run -e xiao_esp32s3`: **failed** at first. Every `lib/` source that includes "config.h" (CameraManager, EncoderManager, TouchManager, GpioTouchInput, StorageManager) reported `'config' has not been declared`. Cause, confirmed with the preprocessor: PlatformIO does not put the project `include/` folder on the include path of `lib/` libraries, so the toolchain's newlib `xtensa-esp32s3-elf/sys-include/config.h` was opened instead. Fix: `-I include` added to `build_flags` of `[env:xiao_esp32s3]` and, after the same defect stopped the TouchManager host test (`'config.h' file not found`), of `[env:native]`. No source file changed. Clean rebuild: **SUCCESS**, 0 compiler warnings with `-Wall -Wextra` over 66 compiled units, RAM 26,488 B (8.1 %), flash 385,989 B (11.5 %); linked: all modules except WiFiManager (not included by anything) plus the framework's SD/SPI/FS. Existing suites: `test_config` 13/13; `test/compile_fail/run.sh` 35/35 with Apple clang and 35/35 with xtensa GCC 8.4; on-board test `embedded/test_config` built (`--without-uploading --without-testing`), not uploaded or run. New host suites (test-only fakes; no production change): `test_state_machine` 6, `test_error_manager` 9, `test_communication` 16, `test_phone_link` 14, `test_touch_gesture` 13, `test_display_manager` 10, `test_quadrature` 5. Full `pio test -e native`: **86/86 passed** (built with `-Werror`). Not host-testable as is: VisionXController (CameraManager/StorageManager are ESP32-only), CameraManager, StorageManager, WiFiManager, EncoderManager's GPIO part. Nothing flashed, no hardware used, no eFuse access. Not committed.
- 2026-10-27: Re-validation and static safety review (no source changes). Clean firmware build `pio run -e xiao_esp32s3`: SUCCESS, 0 compiler warnings, RAM 8.1 %, flash 11.5 %; `pio test -e native`: 86/86. Host suite rerun under AddressSanitizer + UndefinedBehaviorSanitizer (flags via `PLATFORMIO_BUILD_FLAGS`, separate build dir; instrumentation confirmed in the binaries): 86/86, no sanitizer report. Stack: `-fstack-usage` build (separate dir): every project function has a static frame, largest `StorageManager::saveJpeg` 208 B; the deepest project path (update -> runCapture -> saveJpeg -> writeTempFile) uses under 1 KB of the 8 KB loop stack, excluding framework VFS/FatFs frames (not measured). Source scan: no heap allocation, `String`, `Serial` or `delay()` in production code. Framework config (`tools/sdk/esp32s3/qio_opi/include/sdkconfig.h`): loop on core 1, 8 KB stack; task watchdog checks only the CPU0 idle task, so a blocking capture in `update()` does not trip it (to confirm on the board); `CONFIG_ARDUINO_ISR_IRAM` off (EncoderManager's `#error` guard did not fire); octal PSRAM enabled. Reviewed by hand: CameraManager frame ownership (every path returns the frame once), StorageManager temp-file/rename/cleanup and MediaError remount, EncoderManager ISR locking, controller recovery (faultReason set again by enterFault on any failed restart; no success claimed). Residual risks: esp32-camera re-init after a failed init (precompiled driver, not verifiable here); framework stack depth; no output channel for board checks. Board validation checklist added above. Nothing flashed; no hardware used. Not committed.
- 2026-10-27: Whole-project bug review (five parallel read-only reviews, each finding re-checked against the source before any change). WiFiManager compiled for the first time (scratch build, not part of the firmware): 0 warnings. Confirmed and fixed: (1) VisionXController: recovery from Fault was possible only through a touch LongPress, so with a failed, missing or disconnected touch sensor (GpioTouchInput::configure() cannot detect one) a Fault could be left only by power-cycling. handleEncoder() now treats an encoder ButtonPressed in Fault as a recovery attempt (handleRecovery(), same path as LongPress); outside Fault it still takes a photo. (2) VisionXController (hardening): handleEncoder() took at most one encoder event per update although EncoderManager asks for its queue to be drained; rotation and release events (no function) now are discarded while looking for the next press, so they cannot fill the 16-event queue and drop a press. Still at most one press per update. (3) WiFiManager::update(): while StationConnected, lastAttemptMs_ was never refreshed, so after ~49.7 days connected the elapsed time wrapped and the first reconnect could wait up to 5 s instead of starting at once; it is now held at exactly kRetryIntervalMs old once that old. Reviewed with no defect found: DisplayManager, EncoderManager, TouchManager, TouchGesture, CameraManager, StorageManager (checked against the framework SD/SPI sources), CommProtocol, CommunicationManager, PhoneLink, StateMachine, ErrorManager, main.cpp. Not fixable without hardware evidence: esp32-camera cleanup after a failed init (binary only); a card error inside rename()'s final sync could leave a photo that was reported as failed (rescan on remount keeps numbering correct). After the fixes: clean firmware build SUCCESS, 0 warnings, RAM 8.1 %, flash 11.5 %; WiFiManager scratch build 0 warnings; `pio test -e native` 86/86. The fixes themselves have no host test (the controller needs the ESP32-only camera and storage managers; WiFiManager has no host seam); they need board checks. Docs updated (controller README inputs and recovery, ARCHITECTURE, WiFiManager README). Nothing flashed. Not committed.
- 2026-10-27: Single-file firmware generated: `~/Documents/VisionX_V1_SingleFile/VisionX_V1/VisionX_V1.cpp` (7,489 lines; plus a one-comment `VisionX_V1.ino`) by the new `tools/make_single_file.py`. Mechanical combination only: project files verbatim in dependency order, `#pragma once` and project `#include` lines removed, six private names shared by several modules (saturatingIncrement, get16, get32, put16, put32, kEventNames) renamed per module with #define/#undef; the script asserts every kept source line appears in order. A single `.ino` holding all code failed (Arduino's .ino prototype generation inserts declarations before their types), hence the `.cpp` + stub `.ino`. Builds for `xiao_esp32s3` with `-Wall -Wextra`: 0 warnings, 0 errors (RAM 26,488 B, flash 385,569 B), and also with `-DVISIONX_INCLUDE_WIFIMANAGER=1`. Not flashed. Not committed.
- 2026-10-27: Static audit pass (no build, no tests run, by request). Confirmed and fixed: reconnect gap. VisionXController reset the PhoneLink session only when transport readiness changed, so a disconnect + reconnect between two updates (readiness looking unchanged) kept the old phone's session on the new link. CommunicationManager already ends the old link on every new `linkGeneration()`, readiness loss or transport change (`handleLinkLost()`); it now counts them in a new `CommStatus::linkChanges` (wraps, not reset by `begin()`), and the controller also resets the session whenever that counter changes. Transport-independent; it relies on the future adapter changing `linkGeneration()` per link, as `ICommTransport` already requires. A completed message from the old link that CommunicationManager still holds is processed after the reset (at worst a NoSession reply, or a session the new phone's Hello resets). New host test `test_link_changes_counter` written, NOT run. Docs updated (CommunicationManager README, controller README; the "link-generation gap" limitation is closed). Single-file export, Arduino sketch, zips and full listing regenerated; their READMEs now say this version is not compiled yet. Not built, not tested, not flashed. Not committed.
- 2026-10-27: Two-defect repair (static only; no build, no tests run, by request). (A) Stale incoming message across a reconnect: CommunicationManager kept a completed, unconsumed message when its link ended, so after the controller reset PhoneLink's session the old phone's Hello could start a session on the new link (or an old command reach it). handleLinkLost() now also discards that message (counted in the new `CommStatus::staleMessagesDropped`; the buffer is not cleared, only overwritten by a later accepted frame), at the same point where a partial transfer is already aborted and `linkChanges` incremented. The CommMessage contract now says the pointer must not be kept across another call; the controller already reads it within one call. A new-link frame delivered by receiveFrame() first triggers the link check, so the old message is dropped before the new one is stored. ICommTransport now states the adapter contract (new linkGeneration() per connection; never deliver old-connection data after it). (B) Capture right after recovery: a touch LongPress recovered the device in handleGesture() and a queued encoder press was then taken as a capture in handleEncoder(). Every recovery now sets encoderPressSuppressed_; encoder presses are ignored until a ButtonReleased event, or until the debounced button has stayed up for kEncoderQuietMs (50 ms = 2 x debounce) with no press, so a queued, still-debouncing or held press never becomes a capture or a second recovery, and the suppression cannot stick. Rotation unchanged; one capture per update unchanged. New host tests written, NOT run: test_reconnect_discards_unconsumed_message, test_frame_after_reconnect_replaces_old_message. Docs updated (CommunicationManager README, CommTransport.h, controller README inputs and limitation 3). Exports regenerated. Not built, not tested, not flashed. Not committed.
- 2026-10-27: Encoder suppression after recovery made robust (static only; no build, no tests run, by request). The previous version ended the suppression on any ButtonReleased event or after 50 ms of the debounced button reading up: a stale release still queued, or the 50 ms expiring just before a new press finished debouncing, could let that press capture; and after a touch-triggered recovery the only encoder sample was taken before the blocking restart. Now: EncoderManager has a read-only `buttonRawReleasedFor(nowMs, durationMs)` (new private flag `buttonRawChangeKnown_`; debouncing unchanged). VisionXController ends the suppression only when the queue is drained, at least one encoder sample was taken after the recovery (`encoderSampledSinceRecovery_`), the raw level has been released and unchanged for `kButtonDebounceMs`, and the debounced level is released. Release events and timers are no longer used; `kEncoderQuietMs` and the quiet-timer members were removed. Docs updated (controller README, EncoderManager README). Exports regenerated. Not built, not tested, not flashed. Not committed.
- 2026-10-27: Encoder suppression timing fix (static only; no build, no tests run, by request). `EncoderManager::buttonRawReleasedFor()` returned true when no raw change had been recorded since `begin()`, so the first released sample after a recovery ended the suppression at once, without a debounce interval observed after the recovery (a press bouncing open on that one sample could then complete as a capture). Now the controller times its own interval: `encoderReleaseTiming_` / `encoderReleaseSinceMs_` (reset by every recovery) start at the first sample after the recovery on which the raw AND debounced levels are released; any pressed sample (also checked in updates that ran a capture) or press event restarts it; suppression ends only when `nowMs - encoderReleaseSinceMs_ >= kButtonDebounceMs` (unsigned, wrap-safe) with the queue drained. `buttonRawReleasedFor()` and its `buttonRawChangeKnown_` flag were replaced by the plain read-only `buttonRawPressed()`; debouncing unchanged. Docs updated (EncoderManager and controller READMEs). Exports regenerated. Not built, not tested, not flashed. Not committed.
- 2026-10-30: Git checkpoint of the audited state (`803e6db`). Then the Wi-Fi/HTTP integration (`4844a56`): WiFiManager extended (scan, idle station, status details) and wired in; new modules 2b, 16-22; StorageManager listing-newest-first and chunked reads; DisplayManager paged text; VisionXController network/API/events and encoder click/long press. Results, all on the Mac, nothing on the board: clean `pio run -e xiao_esp32s3` SUCCESS, **0 warnings**, RAM 24.5 % (80,404 B), flash 26.8 % (897,321 B); `pio test -e native` **124/124** (89 previous + 35 new: network store 10, network policy 12, API format 8, display text 5); `test/compile_fail/run.sh` **35/35** with Apple clang and with xtensa GCC 8.4. One defect found by the new tests and fixed before the commit: a word longer than a line was split once and its remainder moved to a new line. Single-file version regenerated (14,597 lines) and compiled standalone in a scratch project: SUCCESS, 0 warnings. **Not flashed; no hardware behaviour verified.**
- 2026-10-30: Dashboard (`~/Documents/VisionX_V1_Dashboard`, now a Git repository) connected to the API: JavaScript syntax checked with JavaScriptCore; scripted demo-mode run under a DOM stand-in 26/26 checks, no runtime errors. Not run in a browser or against the device.

## Hardware test checklist for 1.1.0-dev (Phase 10, not run)

Run in order with the console open (`pio device monitor`); stop at the first failure and record the console output here. Back up the microSD card first. Never erase flash or touch eFuses.

| # | Check | Steps | Pass criterion |
|---|---|---|---|
| H1 | Boot log | Flash (`pio run -e xiao_esp32s3 -t upload`, only when approved), open the monitor | Banner `VisionX V1 firmware 1.1.0-dev`; `Startup: camera None, storage Ok, ...`; no panic, watchdog or brownout reset |
| H2 | OLED | Look at the panel | Status screen readable (`VisionX V1`, `Cam:OK SD:OK`, `Link:...`); else follow docs/HARDWARE.md "OLED panel" |
| H3 | Scan | `wifi scan` | Both `Nirupam_2.4G` and `Nirupam's F23` listed (note the exact apostrophe the scan shows) |
| H4 | Save home network | `wifi add <n>`, type the password | `Saved ... in slot 0`; the password never appears on screen |
| H5 | Join home network | wait ≤ 30 s, `status` | `Wi-Fi: connected to "Nirupam_2.4G"`, an IP, RSSI; OLED note `Idle <IP>` |
| H6 | Persistence | press RESET, wait | Reconnects to the same network without re-entering anything |
| H7 | Save hotspot | phone hotspot on (2.4 GHz), `wifi scan`, `wifi add <n> phone` | Saved in slot 1 as phone hotspot |
| H8 | Phone priority | `wifi mode phone` | Switches to the hotspot within ~30 s; `status` shows it |
| H9 | Manual | `wifi mode manual 0` | Back on the home network |
| H10 | Automatic fallback | `wifi mode auto`, then switch the home router (or its 2.4 GHz band) off | After ≤ 20 s grace + scan, joins the hotspot; log shows `lost` then `connected` |
| H11 | Reconnection | router back on, hotspot off | Returns to the home network; `reconnectCount` increases; no reboot |
| H12 | Dashboard reach | laptop on the same network, open the dashboard with `?device=<ip>` | Connection card: Wi-Fi Yes, computer ↔ glasses Yes; Live pill green |
| H13 | Internet check | "Test internet" | Reachable on a working network (or Unreachable with ICMP blocked; record which) |
| H14 | Capture from dashboard | Take Photo | `Saved IMG_...`; new photo first in the gallery; console log line |
| H15 | Capture from glasses | touch tap; encoder click (release) | One new photo each; CAPTURE_COMPLETE events in "Live events" |
| H16 | Original photo | open a photo, Download original | The downloaded file is byte-identical to the card file (compare on the PC) |
| H17 | Encoder events | turn, click, hold 1 s | ENCODER_ROTATION / CLICK / LONG_PRESS events; record the direction sign |
| H18 | OLED text | Glasses display: send a long text | Paged with `-- 1/n --`; encoder turns pages; long press dismisses |
| H19 | AI flow | AI backend running (yours), ask about a photo, Show on glasses | Answer appears on the OLED (no key anywhere in the dashboard) |
| H20 | Offline operation | switch every saved network off | Touch/encoder captures still save to SD; the device backs off scanning (5 s ... 300 s) and stays responsive |
| H21 | Contention | start a photo download in the dashboard, then capture on the glasses | Both complete; no corrupted file; no reset |
| H22 | No card | boot without card | Fault (Storage init failed) on OLED/console; dashboard shows Fault; Wi-Fi and dashboard still work |
| H23 | Long run | 30 min connected with periodic captures | No reset; heap stable (add a check if needed); numbering continuous |
- 2026-10-30 (1.2.0-dev, correction pass): commits b90b899 (duplicates removed), 8679136 (authentication), dd23380 (encoder long press = analysis), 7d5be4e (network selection), 48b45bc (display languages), d239f8f (video), a9d87d1 (website provisioning).
  - **Build:** clean `pio run -e xiao_esp32s3` SUCCESS, **0 warnings**.
    - RAM 92,548 B (28.2 %), up from 80,404 B: +8,192 OLED image pages, +2,400 video frame index, +720 video list buffer, small tables.
    - Flash 926,489 B (27.7 %), up from 897,321 B.
    - No new PSRAM use.
  - **Stack:** largest project stack frame (`-fstack-usage`) `StorageManager::finishVideo` 992 B, all static.
  - **Tests:** `pio test -e native` **145/145** (14 suites; new: device auth 7, AVI format 4, network policy +4, display text +6). `test/compile_fail/run.sh` **35/35** on clang and GCC 8.4.
  - **Dashboard:** scripted demo-mode run 40/40.
  - **Not flashed; no hardware behaviour verified.**

## Hardware acceptance tests for 1.2.0-dev (not run)

Software status: everything below builds and its pure logic is host-tested. Each item needs the board.

| Area | Check | Pass criterion |
|---|---|---|
| Security | Dashboard without a code: status, photos, capture, display, network mode | 401 each; nothing changes on the device |
| Security | 6 wrong codes from one computer | 6th answer 429 with Retry-After; another computer still works |
| Security | WebSocket without the auth message | Closed after 5 s; no event received (watch with a raw WS client) |
| Security | `auth new` | Old dashboard gets 401 and its socket closes; pairing with the new code works |
| Security | Request from a page on an unlisted origin | Browser blocks reading (no Access-Control-Allow-Origin); the handshake is closed |
| Encoder | Click / long press / rotation | Click: one photo. Long press (0.8 s, held 3 s): exactly one ANALYZE_MEDIA for the newest photo. Rotation pages paged text |
| Encoder | In Fault: click and long press | Each tries a recovery; no capture or analysis |
| Network | Home Wi-Fi, hotspot, automatic, manual, phone priority, reconnect | As in the 1.1 list H3-H11; also: no automatic switch within 10 min of one; scans become rarer on a poor link |
| Network | Offline | Captures and recordings still save to SD |
| Display | English, accented text, Hindi and Telugu (dashboard image pages) | English sharp; `cafe 'ok'` for `café ’ok’`; Hindi and Telugu shapes correct on the panel (compare with the dashboard preview); unsupported characters as `?` |
| Video | 10 s recording | VID_nnnnnn.avi appears; list shows about 80 frames and about 10 s; plays in the dashboard and in VLC on the computer |
| Video | Pull the card during a recording; power off during a recording | VIDEO_FAILED / no .avi; after remount no .tmp remains |
| Video | Photo during recording | Refused (Busy); the recording continues |
| Provisioning | Boot with no saved network | Setup network appears within about 15 s; the OLED shows its name and password; WPA2 needed to join |
| Provisioning | /setup on the setup network: add the home network, finish | Saved (password never shown again); glasses join it; GET responses never contain it |
| Provisioning | /api/setup/* from the home network | 403 SetupNetworkOnly |
| Provisioning | All saved networks off for 5 min | Recovery setup network for 5 min, then station attempts again |
| Dashboard | Pair, status, gallery, original download, events, OLED text, videos, setup button | All work against the device; errors are shown in words |


## Firmware 1.3.0-dev: Bluetooth LE (2026-11-01)

What was run on 2026-11-01, on the Mac (no board):

| Check | Result |
|---|---|
| `pio run -e xiao_esp32s3` | SUCCESS, 0 warnings; RAM 123,540 B (37.7 %), flash 1,523,381 B (45.6 %); before: 92,548 B / 926,489 B |
| `SDKROOT=…/MacOSX26.5.sdk pio test -e native` | 156/156 (145 before + 11 in `test_ble_link`). The default macOS 27 SDK's `.tbd` stubs fail to link on this Mac for every suite, an environment issue |
| `test/compile_fail/run.sh` | 35/35 |
| Single-file export (`tools/make_single_file.py`, 3 BleLink files added) | compiles standalone, 0 warnings |
| `test_api_format` | changed: `network.clients` gained `"bluetooth"` after `lastRequestAgeMs` (field order of existing fields unchanged) |

Refactors without behaviour change:
- `apiStatusError()` (EnumNames): HttpApi's error table, now shared with BleSession.
- `authLockEnter()`/`authLockExit()` (EspAuthStorage): HttpApi's DeviceAuth spinlock, now shared with BleLink.
- `kApiMaxDisplayDurationMs` (ApiBridge.h).

### Hardware acceptance tests for 1.3.0-dev (not run)

| Area | Check | Pass criterion |
|---|---|---|
| Boot | Serial log after start | `Bluetooth LE on ("VisionX"): internal heap A -> B bytes`; record A and B. B well above 30 KB |
| Discovery | Chrome on Android, macOS and Windows: the website's Bluetooth → Choose glasses | Chooser lists "VisionX" (service filter) |
| Pairing | First connection | OLED shows "Bluetooth pairing code: nnnnnn"; the OS prompt accepts it; a wrong passkey fails and nothing is readable |
| Auth | Correct pairing code; wrong code 5×; `auth new` while connected | Connected; 429 with retryAfterS; next command 401 and the website asks again |
| Status | Website status over BLE | Same values as over Wi-Fi; `network.clients.bluetooth` = 1 |
| Commands | OLED text (480 bytes), clear, capture, video start/stop | Each confirmed by the device; CAPTURE_COMPLETE and VIDEO_* events arrive over BLE |
| Encoder | Long press with only a BLE client | No "No dashboard connected"; ANALYZE_MEDIA arrives over BLE |
| Reconnect | Walk out of range and back; power-cycle the glasses | The website reconnects (no chooser), authenticates again, resyncs |
| Coexistence | Video recording with and without a BLE link; HTTP gallery while BLE is connected | Frame rate and Wi-Fi throughput recorded; no failures |
| Wi-Fi | All 1.2 acceptance tests with BLE enabled | Still pass |
| Resources | One hour connected over BLE with periodic status | No reset; free heap stable |

## Firmware 1.3.0-dev: final correction pass (2026-11-01)

Corrections (no new features, no configuration or pin changes):

| # | Defect | Fix |
|---|---|---|
| 1 | `ble.begin()` ran in `setup()` right after `controller.begin()`, before the first `controller.update()` starts Wi-Fi and the HTTP server, so the 80 KB internal-heap check measured memory before them | `main.cpp`: `ble.begin()` is called once from `loop()`, in the first pass where `HttpApi::running()` is true. If the HTTP server never starts, Bluetooth stays off; a failed `begin()` is not retried |
| 2 | ApiBridge: with two callers (HttpApi, BleLink), a caller waiting for the slot could drain the owner's completion signal; the owner then waited its full timeout (up to 18 s) | `ApiBridge::call()` holds a mutex for the whole call; a signal is accepted only while the slot is `Done` |
| 3 | BleLink: the worker rewrote the Info characteristic while Bluedroid could be reading it (the library copies the value without the lock `setValue()` takes), right when a client reads Info after connecting; the multi-packet read could also see the value change between packets | Info is built in an `onRead` callback on the Bluetooth task; the worker no longer writes it |

Checked and not changed:
- Worker stack: a `DeviceSnapshot` is 480 bytes on a 64-bit host, smaller on the target.
- Lock use: DeviceAuth under `authLockEnter/Exit`; no NVS write under the spinlock.
- Event rings and session reset on disconnect.

Risks that depend on hardware (not confirmed defects):
- Bluedroid heap use with Wi-Fi.
- Coexistence with video recording.
- Pairing prompts on each OS.
- `ble.begin()` blocks the main loop once while Bluedroid initializes; the duration is unmeasured.

| Check (Mac, no board) | Result |
|---|---|
| `pio run -e xiao_esp32s3`, clean | SUCCESS, 0 warnings; RAM 123,548 B (37.7 %), flash 1,523,745 B (45.6 %) |
| `pio test -e native` (macOS 26.5 SDK) | 156/156 |
| `test/compile_fail/run.sh` | 35/35 |
| Single-file export, Arduino toolchain (esp32 core 2.0.17, XIAO_ESP32S3, OPI PSRAM, CDC on boot, HW CDC/JTAG, default_8MB, no erase) | see the final report of this pass |

Nothing was flashed. The hardware acceptance tests for 1.3.0-dev above are still open, plus one new item:
- the serial log shows `Bluetooth LE starts after the HTTP server`, then `Bluetooth LE on (...)` only after the `HTTP API:` line.

## Firmware 1.3.0-dev: final audit and release (2026-11-02)

Two independent reviews (camera/storage/display/input; network/HTTP/bridge/BLE/auth) and a cppcheck pass over `src/`, `lib/` and `include/`. Every defect below was checked against the code before it was fixed.

| # | Defect | Fix | Test |
|---|---|---|---|
| A | The single-file export header named "Default 4MB with spiffs"; every build uses `default_8MB.csv` (2 x 3,342,336 B app slots; the 1.52 MB firmware does not fit a 4 MB scheme) | Generator header corrected; `platformio.ini` states `board_build.partitions = default_8MB.csv` (the board's default, so the build is unchanged) | `tools/check_partitions.py` |
| B | `BleLink::begin()` advertised before creating its worker, and did not check that the Bluetooth stack started | `BleStartup` order: worker, stack (verified), service, advertising last; rollback on failure | `test_ble_link`: 3 start-order tests |
| C | Encoder click could not stop a recording; presses and taps during a recording became photos afterwards | Input handlers read their queues while recording | none (no host seam): hardware test |
| D | Photos could show the scene from when the previous frame was released, and be QVGA right after a recording | Stale frame discarded; non-VGA frame refused | none (no host seam): hardware test |
| E | Recording start errors other than "no space" reported as MediaError | `storageApiStatus()` | none (no host seam) |
| F | After `auth new`, a BLE client that sent no commands kept receiving events | Session revalidated before events are forwarded | `test_revalidate_ends_an_idle_session_after_auth_new` |
| G | An expired auth lockout read as active again after 24.8 days (signed deadline compare) | Lockout stored as start + length, compared as unsigned elapsed time | `test_expired_lockout_survives_millis_wraparound` (fails on the old code) |
| H | Image upload received into a buffer still lent to a timed-out chunk read | `ApiBridge::waitForLentBuffer()` before receiving | none (FreeRTOS) |
| I | The setup network password was written to the USB log | Removed from the log (OLED only) | review |

cppcheck: 1 high and 1 medium report, both false positives (`lastView_.note` is set to null right after the copy; the event-text loop stops at the terminator), plus style-level reports.

Recorded, not changed (unproven or hardware-dependent):
- After a card I/O error during recording, the `.tmp` video file is only removed at the next mount.
- The stated video frame rate is an average, including skipped frames.
- A video list page can be short when damaged files are skipped.
- Event text is cut at 47 bytes and can split a UTF-8 character.
- `/api/network` could exceed its 6 KB buffer only with pathological SSIDs.
- Advertising restarts only after a long-running BLE request (up to 18 s) finishes.
- A microsecond window in which a disconnect lands between the worker's reset and advertising checks.
- A notify-only characteristic read by a deliberately misbehaving authenticated client.

| Check (Mac, no board) | Result |
|---|---|
| `pio run -e xiao_esp32s3`, clean (espressif32 6.9.0, framework-arduinoespressif32 3.20017.241212 = Arduino-ESP32 2.0.17, xtensa-esp32s3 8.4.0) | SUCCESS, 0 warnings; RAM 123,588 B (37.7 %), flash 1,523,525 B (45.6 % of the 3,342,336 B app slot) |
| `pio test -e native` (macOS 26.5 SDK) | 161/161 |
| `test/compile_fail/run.sh` | 35/35 |
| `tools/check_partitions.py` | all pass |
| `pio check` (cppcheck) | no confirmed defect (see above) |

Hardware acceptance additions (not run):
- Click the encoder during a recording: it stops; no photo afterwards.
- Tap during a recording: refused; no photo afterwards.
- Photo right after a recording: 640x480 and current.
- Photo after a long idle period: shows the moment of the tap.
- Run `auth new` with a BLE client only listening: events stop and the website asks for the code.

## 1.3.0-dev review fixes (2026-11-02)

| # | Finding | Fix | Host coverage |
|---|---|---|---|
| 1 | `finishRecording()` / `failRecording()` ignored the result of returning the camera to VGA | `restorePhotoResolution()`: a failure is reported (camera error, code `ResolutionFailed`), logged, and shown with "Saved …" as "Camera error"; the video result is reported unchanged. The camera enters `CameraState::ModeError` (status `camera.state` "ModeError", OLED camera "failed"), captures are refused, and the next photo first retries VGA | enum names (`test_api_format`); CameraManager has no host seam, so the state change itself is a hardware test |
| 2 | Outbound BLE frames could be MTU − 3 = 514 bytes, inbound frames were limited to 512 | One limit, `ble::maxFrameForMtu()` = min(MTU − 3, 512), for both directions; the outbound buffer is 512 bytes | `test_frame_limit_follows_mtu_and_att_maximum` |
| 3 | `mdns_hostname_set()` / `mdns_instance_name_set()` / `mdns_service_add()` results ignored | All checked; on failure `mdns_free()` and `mdnsStarted_` stays false, so the next connection initializes once again | none (ESP-IDF) |

| Check (Mac, no board) | Result |
|---|---|
| `pio run -e xiao_esp32s3`, clean | SUCCESS, 0 warnings; RAM 123,580 B (37.7 %), flash 1,524,529 B (45.6 %); firmware.bin 1,524,896 B |
| `pio test -e native` (macOS 26.5 SDK) | 162/162 |
| `test/compile_fail/run.sh` | 35/35 |
| `tools/check_partitions.py` | all pass |

Hardware tests (not run):
- Force a VGA restore failure (or observe one) after a recording: video reported saved, camera error reported, photos refused with `ResolutionFailed` until a retry or recovery succeeds.
- Normal recording then photo: photo 640x480, camera state `Ready`.
- BLE with MTU 517 (Chrome/Android): a full status arrives in 512-byte frames; a 512-byte website write is accepted.
- mDNS: `visionx.local` resolves after the first connection; reconnecting does not re-initialize it.

## 1.3.0-dev BLE reliability fixes (2026-11-02)

| # | Finding | Fix | Host coverage |
|---|---|---|---|
| 1 | `sendMessage()` went on with later frames after a frame failed every retry | `ble::sendFramedMessage()` (BleTransfer) stops the message at that frame; `txMessagesAborted` / `txLastFailedFrame`, logged by main.cpp | `test_send_all_retries_of_first_frame_fail`, `test_send_middle_frame_failure_sends_no_continuation`, `test_send_recovers_after_transient_failures_and_after_a_failed_message`, `test_send_stops_when_the_link_goes_down` |
| 2 | `xQueueSend()` result ignored in `onWrite()`; a dropped frame could leave a message to be completed from the frames around it | `ble::InboundWriter` counts drops (`rxFramesDropped`); queued frames carry the drop count; `ble::InboundReader` abandons the message at the gap and the worker answers `FramingError`; never waits in the Bluetooth task | `test_inbound_queue_overflow_abandons_the_message` |
| 3 | Framing had no fragment index: a lost middle frame went unnoticed | Framing version 2 (VXB2): 16-bit fragment index; Missing / Duplicate / OutOfSequence / Discarded results; version 1 refused; Info `"framing":2`; companion website updated together | `test_missing_middle_fragment_drops_the_message`, `test_duplicate_and_out_of_order_fragments_drop_the_message`, `test_unexpected_continuation_is_out_of_sequence`, shared vector; website `ble.test.ts` |
| 4 | mDNS was only tried on a new connection | `MdnsStarter`: retried from the main loop while connected, 2 s doubling to 60 s; responder freed after a partial setup; never initialized twice | `test_mdns_starter` (4 tests) |

| Check (Mac, no board) | Result |
|---|---|
| `pio run -e xiao_esp32s3`, clean (119 units compiled) | SUCCESS, 0 warnings; RAM 123,628 B (37.7 %), flash 1,526,685 B (45.7 %); firmware.bin 1,527,056 B |
| `pio test -e native` (macOS 26.5 SDK) | 174/174 |
| Companion website `npm test` / `npm run build` | 122/122; build OK (tsc + vite) |

Hardware tests (not run):
- Website and glasses connect with framing 2; an older website or firmware is refused with a clear message.
- Long status at MTU 23 (about 130 notifications) and at MTU 517 arrives whole.
- Force notification congestion (e.g. many events): an aborted message is logged, and the next response arrives.
- Write frames faster than the worker drains them: `FramingError` "Frames were lost", the website's request fails at once, the next request works.
- mDNS: `visionx.local` resolves; with a failure forced (or seen), it resolves after a retry while Wi-Fi stays connected.

## 1.3.0-dev release audit (2026-11-03)

| # | Task | Change | Coverage |
|---|---|---|---|
| 1 | BLE info consistency | The session `info` response now has `"framing":2` next to `"protocol":1` (separate fields). Both it and the GATT Info characteristic write them with `writeBleVersionFields()` (BleSession) | `test_info_reports_protocol_and_framing_versions_like_gatt_info` |
| 2 | Companion compatibility | Website `framing.ts` inspected: VXB2 header, flags, big-endian index, discard rules and `maxFrameForMtu` as in BleFraming. The website reads Info and refuses another or missing `framing` **before any request** (`readInfo()` in `attach()`); it now also checks the session `info` response (`ProtocolMismatch` / `FramingMismatch`, disconnects) | `tools/ble_crosscheck/run_crosscheck.py`: 308 checks, 0 failed (272 encode cases byte-identical, both cross-decode directions, 15 error scenarios on both sides, 36,357-operation differential fuzz). Mutation check: a copy of `framing.ts` with the discard rule removed fails 7 checks. Website `ble.test.ts` new session-version test |
| 3 | Cross-task diagnostics | `InboundWriter::dropped_` is a `std::atomic<uint32_t>` (relaxed; `static_assert` lock-free; the ESP32-S3 build uses inline `s32c1i`, no library call), so the Bluetooth callback never waits. `rxFramingErrors_`, `txAborted_`, `txLastFailedFrame_` are plain fields written by the worker and copied by `status()` under `gStatsLock` (portMUX, as WiFiManager / LinkProbe); no Bluetooth callback takes it | `test_inbound_drop_count_snapshots_from_another_thread` (host threads: never decreasing, final count exact). The spinlock part is code inspection + build only |
| 4 | Regression coverage | Missing, duplicate, out-of-order, overflow, notification failure, success after failure and mDNS retry were covered already (1813081). Added: lost final fragment (`test_lost_final_fragment_is_abandoned_and_the_next_message_arrives`), camera restore failure then recovery (`test_camera_manager`, 5 tests, fake esp32-camera driver; mutation check: skipping the sensor write in ModeError fails `test_mode_error_always_reprograms_the_sensor`) | — |
| 5 | Project verification | `platformio.ini`: `espressif32@6.9.0`, `board = seeed_xiao_esp32s3`, `board_build.partitions = default_8MB.csv`; unchanged | below |

| Check (Mac, no board) | Result |
|---|---|
| `pio run -e xiao_esp32s3`, clean (119 units compiled) | SUCCESS, 0 warnings; RAM 123,628 B (37.7 %), flash 1,526,789 B (45.7 %); firmware.bin 1,527,152 B |
| `pio test -e native` (macOS 26.5 SDK) | 182/182 |
| `test/compile_fail/run.sh` | 35/35 |
| `tools/check_partitions.py` | all pass |
| `tools/ble_crosscheck/run_crosscheck.py` (website effc23f + session check) | 308/308 |
| Companion website `npm test` / `npm run build` | 123/123; build OK |

Not covered by host tests: VisionXController's retry of VGA in `captureFreshPhoto()` (inspection), the spinlock around the BleLink counters, and everything involving the radio.

Hardware tests (not run):
- Website connects; Info and session `info` both show `"framing":2`.
- The earlier lists (review fixes, BLE reliability fixes) still apply unchanged.

## Physical input control redesign (2026-11-06)

Touch: Tap = OLED on, DoubleTap = photo, TripleTap = standby, LongPress (1000 ms) = start / stop video (Fault: recovery). Encoder: click and double press reserved (Fault: recovery), long press = `ANALYZE_MEDIA`, rotation scrolls (clockwise = down). Standby = OLED panel and camera off, everything else running (see `lib/VisionXController/README.md`).

| Check (Mac, no board) | Result |
|---|---|
| `pio run -e xiao_esp32s3`, clean | SUCCESS, 0 warnings; RAM 123,644 B (37.7 %), flash 1,527,877 B (45.7 %) |
| `pio test -e native` (macOS 26.5 SDK) | 216/216 (182 before; `test_touch_gesture` 13 -> 20, new `test_controller_inputs` 27) |
| `test/compile_fail/run.sh` | 35/35 |
| `tools/check_partitions.py` | all pass |
| Mutation check: wake-touch suppression disabled | 3 `test_controller_inputs` tests fail, as intended |

`test_controller_inputs` links the real VisionXController against test doubles of the ESP32-only managers; it says nothing about the real camera, card, OLED, encoder or touch module.

Hardware tests (not run):
- TTP223 polarity and momentary mode (config.h: still Unverified); tap, double, triple tap and 1 s long press feel right with the 250 / 300 / 1000 ms timings.
- Triple tap: OLED goes dark (command 0xAE), camera off; supply current before and after.
- Touch wakes: OLED back with the current screen, camera starts, the waking touch does nothing else (also a waking double tap, triple tap, long press).
- Photos after wake are 640x480 and fresh; repeated sleep / wake cycles (camera re-init each time, PSRAM frame buffer).
- Long press starts a video; second long press saves a playable `VID_nnnnnn.avi`; a 30 s recording stops by itself.
- Encoder: clockwise turn scrolls a long answer down (flip `kReverseDirection` if not); click and double press do nothing; long press sends ANALYZE_MEDIA and the companion's answer appears on the OLED.
- Wi-Fi, HTTP and BLE stay connected through standby; a dashboard capture during standby wakes the glasses.
- Fault (e.g. camera unplugged before wake): error screen visible, touch long press and encoder press recover.

## Firmware 1.4.0: V1 release controls (2026-12-06)

Branch `release/v1-controls`; recovery point `8e4040e` (the clean tree before this work).

**Host results (Mac only):**

| Check | Result |
|---|---|
| `pio run -e xiao_esp32s3` | SUCCESS (RAM 37.8 %, flash 45.8 %) |
| `pio test -e native` (with `SDKROOT=.../MacOSX26.5.sdk`) | 221/221 |
| `test_touch_gesture` | 21 tests: a tap is reported at release; the 600 ms boundary; 2.9 s and 2.999 s are not a Hold; a Hold fires at 3 s while held, and a release at exactly 3 s is one Hold; a 14 s hold is one Hold; release then a second hold is a second Hold; millis() wrap; queue overflow; late processing |
| `test_controller_inputs` | 26 tests: a tap is one photo; each tap is one photo; no display/standby side effects; a save failure gives no photo; 2.9 s starts no recording; 3 s starts once while held; release + second hold stops, finalizes, restores VGA and reports VID_ name; short presses don't stop; the 30 s limit; card nearly full; failed finalize; millis() rollover through tap/record/stop; encoder short and double press do nothing; a long press sends one request (photo, video, request number); no companion; the note times out; rotation pages; answer window requests (with the retry guard and the first/last page of the whole answer); manual windows don't cycle; Fault recovery |
| `test_display_manager` | +3 answer-window tests (indicator, edges, clamped initial page, plain text clears the window) |
| `test_api_format` | +2: the ANALYZE_MEDIA / DISPLAY_PAGE_REQUEST / VIDEO_STOPPING JSON; readTextPaging validation; the status `lastVideoId`, `recording.stopping` and `display.answer` fields |

**Hardware acceptance tests for 1.4.0 (not run; required before release):**
1. **TTP223 module.** Check the A/B jumpers: both open means active-high, momentary (the provisional `config.h` default). With a meter on GPIO4, confirm that the level is HIGH only while touched. Then mark polarity and mode as verified in `config.h`.
2. **Tap.** One photo per tap, with "Photo saved / IMG_…" on the OLED. No photo for a 1 to 2 s press (the hint is shown).
3. **Hold.** At about 3 s, recording starts and the OLED shows "REC m:ss". Holding longer neither stops nor restarts it. Release, then hold 3 s again: "Saving video...", then "Video saved / VID_…". The AVI plays on the Mac, and the next tap is a full 640x480 photo.
4. **Power loss during a recording.** Remove power mid-recording. After boot, no partial `VID_` appears and the earlier files are intact.
5. **Encoder.**
   - A click does nothing.
   - A long press with the companion running shows "AI request sent", then the answer.
   - Clockwise rotation shows later pages. If the direction is reversed, set `kReverseDirection`.
   - Scrolling past page 6 of a long answer loads page 7 within about 1 s.
6. **OLED.**
   - Disconnect the panel and boot: the device keeps working, and `display.state` reports the error.
   - Check that the panel does not get hot during a long paged answer. If it does, stop and investigate before continuing.
7. **No companion.** A long press shows "AI: companion not connected".

## V1 touch controls (2026-12-13)

Branch `feature/stage1a-touch-classifier`; implementation commit `513322c`, on top of `release/v1` (`3218ce0`, tag `pre-v1-final`). The firmware still reports version 1.4.0.

**Controls:** single tap = no V1 action (future wake-up); double tap = one photo; continuous 1 s hold = start / stop video; triple tap = no V1 action (future sleep mode). Encoder, OLED, storage and API behaviour are unchanged.

**Host results (Mac only; nothing was run on the board):**

| Check | Result |
|---|---|
| `pio run -e xiao_esp32s3` | SUCCESS, no warnings (RAM 37.8 %, flash 45.8 %; `firmware.bin` 1,530,048 B) |
| `python3 -I tools/check_partitions.py` | all checks passed |
| `pio test -e native` (with `SDKROOT=.../MacOSX26.5.sdk`) | 227/227 (18 suites) |
| `test_touch_gesture` | 25 tests (5 TouchManager, 20 TouchGesture): a single tap is reported only after the gap; a double tap is one gesture; a triple tap never gives a double tap; 4 or more taps are discarded; the 250 / 251 ms tap boundary; the 300 / 301 ms gap boundary; a long press fires once while held (at 1000 ms + 20 ms settle); 999 ms is not a long press, a release at exactly 1000 ms is one; release then hold again is a second long press; a long press cancels waiting taps; a finished tap before a hold is kept; a bounce inside a press; millis() wrap; an update time older than an event; TouchManager restart; queue overflow; `discardQueued()`; late processing |
| `test_controller_inputs` | 28 tests: a double tap is one photo, taken after the gap; each double tap is one photo; single, triple and 4+ taps do nothing (no photo, no refusal counted, no panel or camera change); a save failure gives no photo; 999 ms shows the hint only; a 1 s hold starts recording once while held; tap, tap, hold records without a photo; a second hold stops and finalizes; presses during a recording do not stop it (a double tap is refused); the 30 s limit; card nearly full; failed finalize; millis() rollover (a double tap and a recording across the wrap); the encoder and answer-window tests are unchanged; Fault recovery |
| `sh test/compile_fail/run.sh` | 38 passed, 0 failed (3 new: touch debounce range, gap above the debounce, long press longer than a tap) |
| Mutation check | 7 deliberate classifier faults (gap boundary; long press not cancelling waiting taps, on both paths; tap length boundary; unsigned elapsed time; 4 taps reported as a triple; double tap without the gap wait): each makes at least one test fail |
| Standalone export | regenerated with `tools/make_single_file.py`; builds (RAM 37.8 %, flash 45.7 %) |

**Hardware acceptance tests for the V1 touch controls (not run; they replace touch steps 2 and 3 of the 1.4.0 list and the touch steps of earlier lists):**
1. **TTP223 module.** As in step 1 of the 1.4.0 list (jumpers, polarity, momentary mode). Also note whether the module is in its low-power mode: a response time of up to about 220 ms would make a 250 ms tap unreliable.
2. **Double tap.** 50 double taps give exactly 50 new photos, each with "Photo saved / IMG_…" on the OLED, shortly (about 0.3 s) after the second tap.
3. **Single tap.** 20 single taps give no photo and no video.
4. **Triple tap.** 20 triple taps give no photo and no video.
5. **1 s hold.** 20 cycles of hold (recording starts, "REC m:ss"), release, hold again ("Saving video...", then "Video saved / VID_…") give 20 videos that play on the Mac. Holding longer neither stops nor restarts a recording. A press of about 0.5 s shows "Double tap: photo / Hold 1 s: video".
6. **Tap, tap, hold.** A video starts and no photo is taken.
7. **During a recording.** A double tap is refused (the REC indicator stays) and no photo appears after the recording.
8. **Timing.** If 250 / 300 / 1000 ms do not suit a real finger, record the values that do. Touch is still sampled from the main loop, so note any double tap missed during an SD write or an OLED redraw.

## Firmware 1.5.0: complete glasses firmware, Part 1 (2026-12-16)

Branch `feature/v1-complete` on top of `f528dfa`; changes uncommitted at the time of this entry. Firmware version `1.5.0`, `apiVersion` 1.

**Scope:**
- Touch interrupt edge log with replay, overflow resync and gesture cancellation.
- Encoder: click = nothing in every state; long press = recovery in Fault, otherwise `ANALYZE_MEDIA` with an in-flight guard and a per-boot `bootId`.
- OLED: automatic recovery with backoff; contrast `kOledContrast`.
- Reliability: memory, stack and loop diagnostics in the status. The task watchdog is not enabled; the reasons are in `lib/VisionXController/README.md`.
- Device connectivity: `deviceId`, mDNS `_visionx._tcp`, `POST /api/pair/show`.

**Host results (Mac only; nothing was flashed or run on the board):**

| Check | Result |
|---|---|
| `pio run -e xiao_esp32s3` (after `-t clean`) | SUCCESS, 0 compiler warnings. RAM 38.1 % (124,780 B), flash 45.9 % (1,534,937 B); `firmware.bin` 1,535,296 B |
| ISR placement (`firmware.elf` / `firmware.map`) | `onTouchEdge` at 0x403754a4 in `.iram0.text`. It calls only `esp_timer_get_time` (0x40378840, IRAM) and `__udivdi3` (0x40002544, ROM); the ring is in DRAM `.bss`. Arduino's `__onPinInterrupt` dispatcher is in flash (`CONFIG_ARDUINO_ISR_IRAM` off), as documented |
| `python3 -I tools/check_partitions.py` | all checks passed (`firmware.bin` 45.9 % of the 3,342,336 B app slot) |
| `pio test -e native` (`SDKROOT=.../MacOSX26.5.sdk`) | 253/253 (18 suites; 227 before) |
| `test_touch_gesture` | 33 (+8): ring FIFO and overflow count; edges replayed in order at their own times; a double tap made entirely inside a 900 ms loop stall is still one double tap, and a 600 ms press inside a stall stays a 600 ms press (no hold); a glitch shorter than 20 ms is rejected from edge times; ring overflow → resync, no photo; overflow while touched → no events until the next full touch; sampling fallback when no edge is logged; lost TouchManager events cancel the waiting taps |
| `test_display_manager` | 16 (+3, 1 changed): backoff 1 s → 2 → 4 → 8 → 16 → 30 → 30 s with one backend call per `update()` and a redraw on the next one; a failed boot `begin()` is retried; an answer window and its page survive an outage. `test_render_failure_and_recovery` now expects the automatic retry |
| `test_controller_inputs` | 40 (+12, 2 changed): `bootId` in `ANALYZE_MEDIA`; long presses ignored while in flight ("Already analysing", counted; rotation sends nothing); guard cleared by the matching `requestId` only (text or clear), by any answer window, by disconnect (kept while a BLE client remains), and after 120 s; click does nothing in Fault (no camera re-init) while a long press recovers; `pair/show` shows the code on the OLED only, 60 s, 15 s rate limit with the remaining time, `Unavailable` without a code (the limit is not started), `Busy` while recording, `NotAllowed` on the error screen; loop stall and diagnostics in the snapshot (source read at most once a second). Changed on purpose: the second long press in `test_encoder_long_press_sends_one_analyze_request` now comes after the answer; `test_fault_encoder_short_press_recovers` became `test_fault_encoder_short_press_does_nothing` |
| `test_api_format` | 13 (+3, 2 extended): `bootId` "0000abcd" / "deadbeef"; `deviceId` format and `DEVICE_CONNECTED` (string or null); `requestId` absent / 7 / 2147483647 accepted, 0 / 2147483648 / -3 rejected; status `display` recovery counters, `input.touch` counters, `analysis`, `diagnostics` (null before the first read; `ble` stack null when not running); `RateLimited` = 429 |
| `sh test/compile_fail/run.sh` | 42 passed, 0 failed (4 new: edge ring not a power of two, edge ring too large, OLED contrast out of range, OLED retry min above max; `ok_valid_maps.cpp` checks the boundary values). Also 42/42 with `xtensa-esp32s3-elf-g++` |
| Status document size | worst case (every field at its longest) about 4.4 KB in a scratch host harness, under the 6,144 B buffers of HttpApi and BleLink |
| Standalone export | `python3 -I tools/make_single_file.py ~/Documents/VisionX-ESP32 ~/Documents/PlatformIO/Projects/VisionX-V1-Standalone/src/main.cpp kEventNames,noAction` (80 files, 21,294 lines; `DeviceId.h` and `TouchEdgeRing.h` added to the lists), then `pio run` there: SUCCESS, RAM 38.1 %, flash 45.9 % |

**Hardware acceptance tests for 1.5.0 (not run; in addition to the V1 touch control list above):**
1. **Touch interrupt.** Repeat the double tap / single tap / triple tap / 1 s hold tests (steps 2-6 above). Then check `GET /api/status`: `input.touch.edgesReplayed` rises with every touch, and `edgeOverflows` and `droppedEvents` stay 0.
2. **Touch during blocking work.** Double tap while a photo is being saved, during a video finalize, and while the dashboard lists photos. Each double tap still gives one photo, or is refused when Recording. No extra photo appears.
3. **Fast tapping.** Tap as fast as possible for 10 s: no photo, no crash. Note `edgeOverflows`. If it is non-zero, check that no photo was taken.
4. **Encoder click.** In Idle, Recording and Fault, a click does nothing (Fault stays Fault). A long press in Fault recovers.
5. **Analysis guard.** A long press shows "AI request sent". A second long press shows "Already analysing" and the companion receives one request. After the answer (`requestId` echoed), a new long press is sent. Close the companion during a request: "AI: companion disconnected", and the next long press (after reconnecting) is sent. Without an answer, the guard ends after 120 s.
6. **`bootId`.** Two `ANALYZE_MEDIA` events in one boot have the same `bootId`; after a reboot it differs.
7. **OLED recovery.** Unplug the OLED's SDA or VCC while text is paged. Status `display.state` becomes `RenderFailed` / `InitFailed` and `retryDelayMs` grows to 30000. Plug it back: the panel returns within one retry delay, with the same page, and `recoveries` +1. Boot with the panel unplugged, then plug it in: the panel comes up. Note whether the main loop stalls during retries (`diagnostics.loopMaxMs`).
8. **Contrast and heat.** 0x7F is readable indoors and outdoors. Check the panel temperature after 30 min. If the panel gets hot, check the wiring and supply first (3V3, no short), not the contrast.
9. **Diagnostics.** After 1 h of mixed use, record `diagnostics` from the status: heap free / min / largest block, PSRAM, the three stack values (none near 0), `loopMaxMs` and `loopStalls`. These numbers decide whether a loop watchdog can ever be enabled.
10. **Identity and discovery.** `GET /api/info` shows `deviceId` = `vx-` + the board's MAC (compare with esptool's read-only `read_mac` output only if it is already known; do not run esptool for this). `dns-sd -B _visionx._tcp` finds the glasses. `dns-sd -L` shows the TXT records `id`, `api=1` and `fw=1.5.0`. `visionx.local` and `_http._tcp` still work.
11. **`POST /api/pair/show`.** Returns 202 `{"shownForMs":60000}` and the code appears on the OLED for 60 s. The response body and the serial log do not contain the code. Calling again within 15 s gives 429 with `Retry-After`. While recording it gives 409. Pairing the companion with the shown code works.
12. **No regressions.** Photo save, video record / finalize, SD listing, Wi-Fi reconnects, BLE pairing and status, and Fault entry / recovery behave as in 1.4.0.

## Firmware 1.5.0: protocol v2, media integrity and sync support, Part 2 (2026-12-16)

On top of `43cc5fa` (`feature/v1-complete`); changes uncommitted at the time of this entry. Firmware version stays `1.5.0`; `apiVersion` is now **2**. The contract is `docs/PROTOCOL.md` (new).

**Scope:** `cardId` and `/VISIONX/VXMETA/{CARD.ID,MEDIA.IDX}`; ids never reused on a card (`max(index high-water, highest file) + 1`); zlib CRC-32 of every new photo (whole file, from the frame buffer) and video (bytes 224 to the end, incremental); SNTP and `capturedAt` / `time`; `/api/info` v2 (`cardId`, `bootId`, `displayWindowPages` 7, `time`, `features`); `device.bootId`, `storage.cardId`, `time` in the status; `cardId`/`bootId` in `DEVICE_CONNECTED`; `after=` paging (HTTP lists and the BLE `photos` op); single-range downloads (206 / 416, `Accept-Ranges`, `If-Range`); chunked encoding kept (no `Content-Length`).

**Host results (Mac only; nothing was flashed or run on the board):**

| Check | Result |
|---|---|
| `pio run -e xiao_esp32s3` (after `-t clean`) | SUCCESS, 0 compiler warnings (121 files compiled). RAM 40.1 % (131,524 B; +6,744 B: HTTP JSON buffer +2 KB, the BLE hello snapshot, media metadata state), flash 46.4 % (1,551,141 B) |
| `python3 -I tools/check_partitions.py` | all checks passed (`firmware.bin` 1,551,504 B, 46.4 % of the 3,342,336 B app slot) |
| `pio test -e native` (`SDKROOT=.../MacOSX26.5.sdk`) | **272/272** (19 suites; 253 before) |
| `test_media_index` (new) | 10: CRC-32 vectors (`"123456789"` = `cbf43926`, empty, `"a"`, the quick brown fox, 32 zeros, `ff ff ff ff`); incremental = one pass for 9 split points and byte by byte; index line format incl. the longest line (72 B ≤ 80); strict parse (19 malformed lines rejected) and round trip; parser fed in 5-byte pieces: invalid line skipped, empty line not counted, torn tail ignored and flagged, a torn tail that would parse is still ignored, an overlong line rejected; id high-water incl. "newest file deleted, reboot" (index 9, files up to 7 → 10), files newer than the index, empty card, exhaustion; `CARD.ID` format and parse; wall-clock validity at 2024-01-01; Range parse (17 ignored forms: suffix, multi-range, junk, 19 digits, spaces inside, other units) and resolve (clamp, last byte, N ≥ size, N > M, empty file) |
| `test_api_format` | 16 (+3, 3 changed): `/api/info` v2 field order and values (`displayWindowPages` 7 = 66-byte pages), `time` advanced by the uptime since the snapshot; status `device.bootId`, `storage.cardId`/`metadataReady`/`metadataErrors`, `time` (valid flag without a value is reported invalid); `checkListPaging` (after 0 and 999999 valid, before+after refused, invalid value reported first). Changed on purpose: `apiVersion` 1 → 2 in the status and hello tests; `writeHelloJson` takes the snapshot (adds `cardId`, `bootId`); the photo list and `CAPTURE_COMPLETE` expect the four item fields and `"after":null`; a video list with `after` and `crcOffset 224` |
| `test_ble_link` | 29 (+2, 2 changed): `info` carries the v2 fields from the snapshot plus `transport`/`protocol`/`framing`; `photos` with `after` (option and `arg2` set), with both (400 "before and after cannot be combined"), `after` -1 and 1000000 refused. Changed on purpose: `apiVersion` 2 in the status test; the capture result's photo has the four item fields |
| `test_controller_inputs` | 43 (+3): `capturedAt` 0 with an invalid clock and the clock value once valid (photo, `Capture` response, both events, video start time); `crc32`/`crcOffset` reach `CAPTURE_COMPLETE`, the response and `VIDEO_COMPLETE`; snapshot `deviceId`, `bootId` (also passed to storage), `timeValid`/`epochMs`; list requests take `before` or `after` by `option` (photos and videos) |
| `test_avi_format` | 5 (+1): `kAviHeaderSize` = 224 = `movi` offset + 4; the first `00dc` chunk at byte 224; incremental per-chunk CRC = CRC of [224, end); rewriting the header with other values leaves it unchanged |
| `test_communication` | 19, unchanged and passing after the CRC moved to `lib/Common/Crc32.h` |
| `sh test/compile_fail/run.sh` | 42 passed, 0 failed; also 42/42 with `xtensa-esp32s3-elf-g++` |
| Document sizes (scratch host harness, every number at its maximum) | status 4,132 B (Part 1 build of the same harness: 3,987 B; its earlier "4.4 KB" read past an unterminated test string); 50-photo page 6,990 B (HTTP buffer raised 6,144 → 8,192 B); 20-video page 4,759 B; BLE 10-photo page 1,470 B (BLE buffer 6,144 B); `/api/info` 340 B; worst `VIDEO_COMPLETE` 296 B (event buffer 512 B) |
| Standalone export | `make_single_file.py` (86 files, 22,793 lines; `Crc32.h`, `WallClock.h`, `MediaIndex.h/.cpp`, `HttpRange.h/.cpp` added to the lists; no new renames needed), then `pio run -t clean` and `pio run` there: SUCCESS, 0 warnings, RAM 40.1 %, flash 46.3 % |

**Decisions recorded:** crcOffset = **224** (checked in `lib/VideoFormat`, `static_assert` in StorageManager); `displayWindowPages` = **7** (`min((480 + 1) / (3 × 22), 8)`); **chunked transfer encoding kept**, no `Content-Length` (the pinned `esp_http_server` streams only through `httpd_resp_send_chunk`; `httpd_send` would need a hand-built response head; details in `docs/PROTOCOL.md` 8.3).

**Hardware acceptance tests for protocol v2 (not run):**
1. **Card metadata.** On a card used by older firmware: boot, then `GET /api/info` shows a 16-hex `cardId`; `/VISIONX/VXMETA/CARD.ID` exists; old photos list with `crc32: null`. Reboot: the same `cardId`. Another card: another `cardId`.
2. **CRC.** Take 5 photos and 2 videos; copy them to the Mac. `python3 -c "import zlib,sys;d=open(sys.argv[1],'rb').read();print('%08x'%zlib.crc32(d[int(sys.argv[2]):]))" IMG_….jpg 0` (and `VID_….avi 224`) equals the listed `crc32`. `MEDIA.IDX` has one line per file.
3. **Ids never reused.** Delete the newest photo on the Mac, put the card back, reboot, take a photo: it gets the deleted id + 1.
4. **Torn index.** Pull power right after a capture 10 times; the card still mounts, listings work, `storage.metadataErrors` and the index stay sane (a torn last line is followed by a clean line after the next capture).
5. **Time.** Before Wi-Fi: `time.valid` false and new items have `capturedAt: null`. After station Wi-Fi with internet: `time.valid` true within a minute; new items have a `capturedAt` within a few seconds of the Mac's clock. On a network without internet it stays invalid.
6. **Range.** `curl -H "Authorization: Bearer …" -r 1000- -D - http://visionx.local/api/photos/N` gives 206 with the right `Content-Range` and bytes (compare with `dd`); `-r 99999999-` gives 416 `bytes */size`; `-H "Range: bytes=0-1,5-6"` gives 200 with the whole file; `If-Range` with a stale ETag gives 200. Interrupt a video download half-way and resume it; the CRC matches. Check that Safari/URLSession accept the chunked 206.
7. **after=.** `GET /api/photos?after=0&limit=5` lists the oldest five ascending; following `more` with the last id reaches the newest; `before` + `after` gives 400.
8. **Listing speed.** With 500 photos, time `GET /api/photos?limit=50` and `after=` pages, and `diagnostics.loopMaxMs`; note the cost of the index read.

## Firmware 1.5.0: integration and release, Part 5 (2026-12-16)

On top of `afd9391` (`feature/v1-complete`). Changes were uncommitted when this entry was written. The firmware version stays `1.5.0` and `apiVersion` stays 2. There is no behaviour change on the device.

**Scope.**
- **Contract fixtures, both directions.** New suite `test_contract`; files under `test/contract/`.
- **Response bodies moved into `ApiFormat`.** The bodies `HttpApi` / `BleSession` built inline now come from `ApiFormat`, so the fixtures are the handlers' real bytes:
  - `writeInfoJson`, `writeRootJson`, `writeCaptureJson`, `writeDisplayResultJson`, `writeBitmapResultJson`, `writeVideoStartJson`, `writeOkJson`, `writePairShowJson`, `writeNetworkModeJson`;
  - the `kError*` error bodies;
  - the WebSocket `AUTH_FAILED` / `PONG` literals.

  The `POST /api/display` body parsing became `parseDisplayRequest()`, the same checks in the same order with the same messages.
- **New docs.** `docs/BUILD_AND_FLASH.md` is new. `docs/HARDWARE.md` gains the property status table, power notes and the hardware checks HW-1 to HW-20. `docs/PROTOCOL.md` gains the meaning of the display `pages` field.

**Host and build results (Mac only; nothing was flashed or run on the board):**

| Check | Result |
|---|---|
| `pio run -e xiao_esp32s3` (after `-t clean`) | SUCCESS, **0 compiler warnings** (121 files). RAM 40.1 % (131,524 B, unchanged); flash 46.4 % (1,551,449 B, +308 B for the out-of-line writers); `firmware.bin` 1,551,808 B |
| `python3 -I tools/check_partitions.py` | all partition checks passed (46.4 % of the 3,342,336 B app slot) |
| `pio test -e native` (`SDKROOT=.../MacOSX26.5.sdk`) | **282/282** (20 suites; 272 before, +10 in `test_contract`) |
| `test_contract`, device → Companion | 66 fixtures in `test/contract/device/`: 36 HTTP, 22 WebSocket events, 8 BLE, plus `MANIFEST.json`, compared byte for byte. Mutation check against a scratch copy (`VISIONX_CONTRACT_ROOT`): changing one byte (`"pages":3` → `4`) fails with the file name and offset |
| `test_contract`, Companion → device | all 14 cases of the Companion's `display_requests.json` (copied verbatim, SHA-256 `1270b440…298d2`) pass through `parseDisplayRequest` + the controller dispatch + `DisplayManager`: the screen count and every line, the `N/T` indicators, the initial page and the duration. Mutation check: changing one expected line ("on the computer" → "on the computerX") fails, naming the case and line |
| `sh test/compile_fail/run.sh c++ xtensa-esp32s3-elf-g++` | 42 passed, 0 failed with each compiler |
| Standalone export | `make_single_file.py ... kEventNames,noAction` (86 files, 22,909 lines; no list changes needed), then `pio run -t clean` and `pio run` there: SUCCESS, 0 warnings, RAM 40.1 % (131,508 B), flash 46.3 % (1,548,549 B) |

**Contract finding.** There is no line or page mismatch. One difference in meaning, recorded in `docs/PROTOCOL.md` 6.6:
- the `POST /api/display` response reports `pages: 0` for text that fits one screen (the four short notes: "Already analysing", "No answer received", the two AI errors);
- the Companion's `expect.pages` counts screens (1).

The firmware is unchanged. The test checks both the screen count and the reply's 0.

**Hardware acceptance tests.** Not run. The list is `docs/HARDWARE.md` HW-1 to HW-20; the earlier lists in this log still apply.
