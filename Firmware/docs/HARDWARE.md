# VisionX V1 hardware

Board: Seeed Studio XIAO ESP32-S3 **Sense** (not the Plus), OV2640 on the camera extension cable, microSD in the Sense board's slot.

Status key:
- **FIXED** = set by the board, from vendor sources.
- **PROVISIONAL** = chosen on paper and encoded in `include/config.h`; the wiring is not yet checked on hardware.
- **UNVERIFIED** = must be measured on the hardware.

`include/config.h` (Module 1) is the authoritative pin map. This document explains it; if they ever disagree, the header wins and this file is wrong.

Build, test and flashing commands are in [`BUILD_AND_FLASH.md`](BUILD_AND_FLASH.md).

## Property status (firmware 1.5.0, 2026-12-16)

**No property below has been verified on the hardware.** Nothing has been flashed or run on the board by this project's process, and no measurement is recorded in `docs/TEST_LOG.md`.

The two markings mean:
- **Verified (source)**: checked against vendor sources and enforced at compile time. This is evidence about the design, not a hardware observation.
- **Unverified / configurable**: an assumption, together with the constant that changes it once it has been measured. Changing pins, `kTouchPolarity` or `kTouchOutputMode` needs a recorded measurement first.

| Property | Value | Status | Evidence, or where to change it |
|---|---|---|---|
| Camera bus: XCLK 10, SIOD 40, SIOC 39, Y9..Y2 = 48, 11, 12, 14, 16, 18, 17, 15, VSYNC 38, HREF 47, PCLK 13, PWDN/RESET none | `kCamera*` | **Verified (source)** | Arduino-ESP32 2.0.17 `camera_pins.h` (`CAMERA_MODEL_XIAO_ESP32S3`); `CameraPinCheck` `static_assert`s in `config.h`; the on-board test target build cross-checks `pins_arduino.h`. The sensor PID has not been read on the board |
| Camera XCLK | 20 MHz | Unverified / configurable | `kCameraXclkHz` (vendor example value; not tried over the extension cable) |
| microSD: CS 21, SCK 7, MISO 8, MOSI 9 | `kSd*` | **Verified (source)** | Seeed wiki and `pins_arduino.h`; compile-time checks. Nothing else may use D8-D10 |
| microSD SPI clock | 4 MHz | Unverified / configurable | `kSdSpiHz` |
| microSD card | FAT32; the firmware never formats it | Unverified | Seeed documents FAT32 up to 32 GB. The card in use (possibly 64 GB) has not been mounted by this firmware yet |
| OLED SDA / SCL | GPIO5 / GPIO6 (D4 / D5) | Unverified (wiring) | `kI2cSda` / `kI2cScl`; the board's default I2C pins (`pins_arduino.h`) |
| OLED I2C clock | 100 kHz | Unverified / configurable | `kI2cHz`; consider 400 kHz only after bring-up |
| OLED controller | SSD1306 | Unverified / configurable | `kOledController` (`Sh1106` if the text is shifted by 2 columns) |
| OLED size | 128 × 64 | Unverified / configurable | `kOledHeight` (64 or 32) |
| OLED address | 0x3C, then 0x3D | Unverified | Both are probed at every (re)initialization. The address found is in `display.address` (60 = 0x3C) and in the console line `Display: Ready, panel at 0x3C` |
| OLED contrast | 0x7F | Unverified / configurable | `kOledContrast`; the range 0x10-0xFF is a compile-time check (`compile_fail`). Readability and panel temperature have not been checked |
| OLED recovery | 1 s doubling to 30 s | Host-tested (software) | `kOledRetryMinMs` / `kOledRetryMaxMs`; `test_display_manager` |
| TTP223 signal | GPIO4 (D3) | Unverified (wiring) | `kTouchSignal` |
| TTP223 polarity | `Unverified`; the firmware runs active-high (provisional) with the internal pull-down | **Unverified** | `kTouchPolarity` stays `Unverified` until measured; status `input.touch.polarityProvisional` is `true` |
| TTP223 output mode | `Unverified`; the firmware runs momentary (provisional) | **Unverified** | `kTouchOutputMode` stays `Unverified` until measured. A toggle-mode module would make every touch a long state change |
| Touch timing | tap ≤ 250 ms, gap ≤ 300 ms, hold 1000 ms, debounce 20 ms | Host-tested; Unverified on a finger | `kTouchMaxTapMs`, `kTouchTapGapMs`, `kTouchLongPressMs`, `kTouchStableMs` (compile-time range checks) |
| Encoder CLK / DT / SW | GPIO2 / GPIO1 / GPIO44 (D1 / D0 / D7) | Unverified (wiring) | `kEncoderClk`, `kEncoderDt`, `kEncoderSw`; all three `INPUT_PULLUP` (internal) |
| Encoder direction | clockwise = later pages | Unverified / configurable | `kReverseDirection` in `lib/EncoderManager/EncoderManager.cpp` |
| Encoder detents | KY-040 style, at rest with both contacts open | Unverified | `QuadratureDecoder` (`kDetentThreshold` 2) |
| Encoder long press | 800 ms | Software | `VisionXController::kEncoderLongPressMs` |
| USB console | USB CDC (`ARDUINO_USB_CDC_ON_BOOT=1`) | **Verified (source)** | Compile-time check in `config.h`; it keeps GPIO43/44 free of UART0 |
| GPIO3, GPIO43 | unused | Design decision | Strapping pin / U0TXD driven at boot (below) |
| Battery sense | none | Deferred | `kBatterySenseEnabled = false`, `kBatterySensePin = kNoPin` (compile-time enforced) |

## Power notes

- **Supply.**
  - The board runs from USB-C 5 V through its own 3.3 V regulator.
  - Every external module (OLED, TTP223, encoder) is powered from the **3V3** pin, never 5 V. The ESP32-S3 GPIOs are not 5 V tolerant, and the OLED and KY-040 pull-ups connect to the module supply.
- **Shared rail.** The camera, the microSD card, Wi-Fi and Bluetooth all share that regulator.
  - The heaviest moments are video recording while Wi-Fi is serving a download.
  - A supply problem shows as a reset with `Brownout detector was triggered` in the boot log. Watch for it in checks HW-10 and HW-15.
- **OLED heat.** A panel that gets hot is an electrical fault until proven otherwise: some modules swap VCC and GND, and a 3.3 V-only module may be on 5 V.
  - Unplug it and check the wiring first.
  - The lowered contrast (0x7F) is only a secondary measure.
- **Battery.** Deferred. Facts and constraints are below under "Battery".

## Hardware acceptance checks (firmware 1.5.0, protocol v2): not run

**Before you start.**
- Flash as in `BUILD_AND_FLASH.md` section 6, keep the USB console open (`pio device monitor`), and stop at the first unexpected result.
- Abbreviations used below:
  - `T` = the pairing code;
  - `GET status` = `curl -s -H "Authorization: Bearer $T" http://visionx.local/api/status`;
  - "WS" = the Companion's live event view, or any WebSocket client after `{"type":"auth","token":T}`.
- The expected documents have the shapes in `test/contract/device/`.

1. **HW-1 Boot.** Reset the board with the console open.
   - **Log:** no panic, watchdog or brownout reset. `VisionX V1 firmware 1.5.0. Type 'help' for commands.`, then `Startup: camera None, storage Ok, display None (panel found), touch None -> Idle`.
   - **OLED:** `VisionX V1` / `Starting...`, then the status screen `VisionX V1` / `Cam:OK  SD:OK` / `Link:connecting` or `Link:connected` / `Idle <ip>`.
   - **Console `status`:**
     - `Camera: Ready (PID 0x26), ...`
     - `Display: Ready, panel at 0x3C` (record 0x3C or 0x3D)
     - `Touch: ...`
2. **HW-2 Wi-Fi.** With a network saved (`wifi scan`, `wifi add <n>`):
   - **Log:** `Wi-Fi connected to "<ssid>": <ip>, <rssi> dBm`, then `HTTP API: http://<ip>/ and http://visionx.local/`.
   - **OLED:** `WiFi <ssid>` / `<ip>`.
   - **WS:** `WIFI_CONNECTED`.
   - **API:** `GET status` → `network.wifi.connected: true` with that `ipv4`.
3. **HW-3 mDNS.**
   - `ping visionx.local` answers.
   - `dns-sd -B _visionx._tcp` lists the glasses.
   - `dns-sd -L "VisionX V1" _visionx._tcp` shows TXT `id=vx-<12 hex>`, `api=2`, `fw=1.5.0`.
   - `dns-sd -B _http._tcp` still lists it.
   - **API:** `GET http://visionx.local/api/info` gives a `deviceId` equal to the TXT `id`, and `GET status` shows `network.mdns.active: true`.
4. **HW-4 Pairing code on the OLED.** Run `curl -i -X POST http://visionx.local/api/pair/show`.
   - **Response:** `202` with body `{"shownForMs":60000}`.
   - **OLED:** `Pairing code` and the code on the next two lines, for 60 s.
   - **Log:** `Pairing code shown on the display for 60 s`.
   - The code appears in neither the response nor the log.
   - Repeat within 15 s: `429` with `Retry-After` and the body of `http_error_pair_shown_recently.json`.
   - During a recording: `409`.
   - Pair the Companion with the shown code: its requests then succeed.
5. **HW-5 TTP223 polarity and output mode** (do this before the touch checks).
   - Note the module's A/B solder pads. With a meter on GPIO4 (D3):
     - HIGH only while touched = active-high, momentary: the provisional settings match;
     - LOW while touched, or a level that stays after release (toggle) = **stop**. The touch checks below would be wrong; report it, because a `config.h` change needs the owner's decision.
   - Note the response time (a low-power-mode module may take about 220 ms).
   - **API:** `input.touch.polarityProvisional` stays `true` until `config.h` records the measurement.
6. **HW-6 Double tap.** Do 20 double taps.
   - **Result:** exactly 20 new photos.
   - **OLED:** `Photo saved` / `IMG_nnnnnn.jpg`, about 0.3 s after each second tap.
   - **Log:** `Saved IMG_nnnnnn.jpg (<bytes> bytes, from touch)`.
   - **WS:** `CAPTURE_COMPLETE` with `"source":"touch"` and a non-null `crc32`.
   - **API:** `device.photosSaved` rises by 20; `input.touch.edgeOverflows` and `droppedEvents` stay 0.
7. **HW-7 Single tap.** Do 10 single taps.
   - **Log:** `Touch: single tap (no action in V1)` each time.
   - No photo, no video, no OLED change.
8. **HW-8 Triple tap.** Do 10 triple taps.
   - **Log:** `Touch: triple tap (no action in V1)` each time.
   - No photo, no video, no OLED change.
9. **HW-9 Four or more taps.** Do 10 bursts of 4-6 taps.
   - No log line, no photo, no OLED change; `device.photosSaved` unchanged.
10. **HW-10 1 s hold.**
    - **Hold 1 s:**
      - OLED `REC  0:01` / `Recording video` / `Hold 1 s to stop`;
      - log `Recording started (30000 ms, from touch)`;
      - WS `VIDEO_STARTED` with `durationMs: 30000`.
    - Holding longer neither stops nor restarts the recording.
    - **Release, then hold 1 s again:**
      - OLED `Saving video...`, then `Video saved` / `VID_nnnnnn.avi`;
      - log `Recording stop requested (touch)`, then `Saved VID_nnnnnn.avi: <frames> frames, <ms> ms, <bytes> bytes`;
      - WS `VIDEO_STOPPING`, then `VIDEO_COMPLETE` with `crcOffset: 224`.
    - The AVI plays on the Mac.
    - A recording left alone stops by itself at 30 s.
    - A press of about 0.5 s in Idle shows `Double tap: photo` / `Hold 1 s: video`.
    - A double tap during a recording is refused: log `Photo refused: recording (hold 1 s to stop)`.
11. **HW-11 Encoder rotation.** Show a long answer from the Companion (more than 7 pages).
    - Clockwise moves to later pages. The indicator `-- N/T -- v` counts up, `^` appears after page 1, and `v` disappears on the last page. If the direction is reversed, note it (`kReverseDirection`).
    - Scrolling past the window's last page sends WS `DISPLAY_PAGE_REQUEST` with the next page and `direction: 1`, and the next window appears within about 1 s.
    - Scrolling back past its first page sends `direction: -1`.
    - Rotation never sends `ANALYZE_MEDIA`, and a click does nothing.
12. **HW-12 Encoder long press and "Already analysing".** Use a long press (≥ 0.8 s) with the Companion connected.
    - **First long press:**
      - OLED `AI request sent` / `Analyzing recent` / `media...`;
      - log `Analyze request <n> sent (newest photo <id>, video <id>; 1 client(s))`;
      - WS `ANALYZE_MEDIA` with `requestId` and `bootId`.
    - **Second long press before the answer:**
      - OLED `Already analysing`;
      - log `Analyze request not sent: request <n> is still in flight`;
      - API `analysis.ignoredWhileInFlight` +1; the Companion receives one request only.
    - **After the answer** (summary page first, then the answer): the next long press is sent.
    - **Without a Companion:** OLED `AI: companion` / `not connected`.
    - **Reboot:** the `bootId` changes; within one boot it stays the same.
13. **HW-13 SD card ID and media index.**
    - **API:** `GET /api/info` → `cardId` is 16 hex characters; `GET status` → `storage.cardId` is the same, with `metadataReady: true` and `metadataErrors: 0`.
    - **Card:** on the Mac, the card holds `/VISIONX/VXMETA/CARD.ID`, and `MEDIA.IDX` has one line per photo and video taken since this firmware.
    - Photos from older firmware list with `crc32: null`.
    - Reboot: the same `cardId`. Another card: a different `cardId`.
14. **HW-14 CRC of a downloaded file.**
    - Download a new photo with `curl -s -H "Authorization: Bearer $T" -o p.jpg http://visionx.local/api/photos/<id>`.
    - Compute `python3 -c "import zlib,sys;d=open(sys.argv[1],'rb').read();print('%08x'%zlib.crc32(d[int(sys.argv[2]):]))" p.jpg 0`. It equals the `crc32` in the listing.
    - The same for a video with offset `224`.
15. **HW-15 Range resume.**
    - `curl -s -H "Authorization: Bearer $T" -r 1000- -D - -o tail.bin http://visionx.local/api/photos/<id>` → `206`, with `Content-Range: bytes 1000-<size-1>/<size>`. The bytes equal `dd if=p.jpg bs=1 skip=1000`.
    - `-r 99999999-` → `416` with `Content-Range: bytes */<size>` and the body of `http_error_range_not_satisfiable.json`.
    - Interrupt a video download (`curl -o v.avi ...`, Ctrl-C half-way), then resume with `curl -C - -o v.avi ...`. The CRC from offset 224 matches the listing.
16. **HW-16 SNTP time.**
    - **Before Wi-Fi:** `time.valid: false` and new photos have `capturedAt: null`.
    - **On a network with internet:** `GET /api/info` → `time.valid: true` within about a minute, with `epochMs` within a few seconds of `python3 -c "import time;print(int(time.time()*1000))"`. New items carry a `capturedAt`.
    - **On a network without internet:** it stays invalid.
17. **HW-17 OLED recovery.** Unplug the OLED's SDA (or VCC) while an answer page is shown.
    - **While unplugged:** `GET status` → `display.state` becomes `RenderFailed` (or `InitFailed`), and `display.retryDelayMs` grows 1000 → 2000 → … → 30000. The device keeps working: double tap still saves photos.
    - **Plug it back:** the panel returns within one retry delay, showing the same page, and `display.recoveries` rises by 1.
    - **Boot with the panel unplugged, then plug it in:** it comes up (`Startup: ... display <error> (panel none) ...` at boot).
    - Note `diagnostics.loopMaxMs` during the retries.
18. **HW-18 Diagnostics.** After 1 h of mixed use, record from `GET status`:
    - `diagnostics.internalHeapFreeBytes`, `internalHeapMinFreeBytes` and `internalLargestFreeBlockBytes`;
    - `psramFreeBytes`;
    - `stackFreeBytes.loop`, `.http` and `.ble` (all non-null and none near 0);
    - `loopMaxMs`, `loopStalls` and `loopWatchdog: false`.

    Also check `errors.recent`: no unexpected entries.
19. **HW-19 Bluetooth LE.**
    - **Log at startup:** `Bluetooth LE on ("VisionX"): internal heap <a> -> <b> bytes`.
    - **Pairing:** pair from the Companion or website over Web Bluetooth. The OLED shows `Bluetooth pairing` / `code: nnnnnn`; enter it.
    - **Operations:**
      - `info` before auth: the `ble_info.json` shape;
      - `auth` with the pairing code: `{"authenticated":true}`, then `DEVICE_CONNECTED`;
      - `status`: `network.clients.bluetooth: 1`.
    - **Events:** a double tap gives `CAPTURE_COMPLETE` over BLE too.
    - Wi-Fi stays connected throughout.
20. **HW-20 No regressions.** Fault entry and recovery (unplug the camera before boot → error screen; a 1 s hold or an encoder long press recovers), Wi-Fi reconnect after the router restarts, and the dashboard gallery and downloads all behave as in 1.4.0.

Earlier, more detailed lists (Wi-Fi failover H1-H21, the V1 touch counts, protocol v2 card cases such as ids never reused and a torn index) remain in `docs/TEST_LOG.md`. Run them as well before a release.

## Fixed by the board (never reassigned)

Sources: Arduino-ESP32 2.0.17 `CameraWebServer/camera_pins.h` (`CAMERA_MODEL_XIAO_ESP32S3`), Seeed wiki "XIAO ESP32S3 Sense camera usage", Arduino-ESP32 `variants/XIAO_ESP32S3/pins_arduino.h`.

| Function | GPIO |
|---|---|
| Camera PWDN / RESET | not connected (-1) |
| Camera XCLK | 10 |
| Camera SIOD / SIOC (SCCB) | 40 / 39 |
| Camera Y9..Y2 | 48, 11, 12, 14, 16, 18, 17, 15 |
| Camera VSYNC / HREF / PCLK | 38 / 47 / 13 |
| microSD CS (also the user LED) | 21 |
| microSD SCK / MISO / MOSI (also header D8 / D9 / D10) | 7 / 8 / 9 |
| USB D- / D+ | 19 / 20 |
| Octal PSRAM and flash | 26-37 |
| Sense PDM microphone (unused) | 41 / 42 |

Nothing external may be connected to D8, D9 or D10.

## External pin map (PROVISIONAL, encoded in `include/config.h`)

Header pins not used by the board: GPIO 1, 2, 3, 4, 5, 6 (D0-D5), 43 (D6), 44 (D7). GPIO3 and GPIO43 are excluded on purpose (below), leaving exactly six: 1, 2, 4, 5, 6, 44. All six are now assigned.

| Function | Constant | GPIO | XIAO pin | Notes |
|---|---|---|---|---|
| OLED SDA | `kI2cSda` | 5 | D4 | Board default I2C pins; bus at 100 kHz until the OLED is verified |
| OLED SCL | `kI2cScl` | 6 | D5 | |
| TTP223 SIG | `kTouchSignal` | 4 | D3 | Digital input; the module drives it. RTC-capable (deep-sleep wake possible later) |
| Encoder CLK | `kEncoderClk` | 2 | D1 | Input |
| Encoder DT | `kEncoderDt` | 1 | D0 / A0 | Input. Chosen instead of GPIO3 (see below) |
| Encoder SW | `kEncoderSw` | 44 | D7 | U0RXD; input only, safe while UART0 is unused |
| Battery sense | `kBatterySensePin` | none (`kNoPin`) | - | Deferred; `kBatterySenseEnabled = false` |
| Not used | - | 3 | D2 | Strapping pin |
| Not used | - | 43 | D6 | U0TXD, driven at boot |

Changed from the earlier proposal (2026-10-19, owner's decision): encoder DT moved from GPIO3 to GPIO1, GPIO3 is now unused, and GPIO1 is no longer reserved for the battery. These were provisional external choices; no board-fixed pin changed.

### Why encoder DT is on GPIO1

- GPIO1 is not a strapping pin (the ESP32-S3's are GPIO0, 3, 45 and 46), is not driven at boot, and has nothing else on the XIAO board connected to it.
- It removes any dependence on the GPIO3 eFuse state, which could not be read yet (board not connected on 2026-10-19).
- Cost: GPIO1 (A0) was the natural battery-sense pin. All ADC1-capable header pins (GPIO1-6) are now either assigned or excluded, so battery sensing will need a deliberate reallocation (see Battery).

### Boot-time pin behaviour

- **GPIO3 (strapping, JTAG signal source).** Sampled at reset; it only takes effect if the eFuse `STRAP_JTAG_SEL` is burned (and JTAG is not otherwise disabled). The eFuse state is **unknown**: no read has been done yet. Left unused, so its state does not matter. Read-only check for later: `espefuse.py --chip esp32s3 --port <port> summary` (`STRAP_JTAG_SEL`, `DIS_PAD_JTAG`, `DIS_USB_JTAG`).
- **GPIO43 (U0TXD).** The ROM and the bootloader print boot messages on it, so it is an **output** during boot. A TTP223 output would fight it, and a KY-040 contact closing to GND would short it. Unused.
- **GPIO44 (U0RXD).** An input during boot; the ROM only listens on it in download mode (GPIO0 held low). The console is USB CDC (`ARDUINO_USB_CDC_ON_BOOT=1`, enforced by `config.h`), so UART0 is not started. A button pulling it low at boot is harmless.
- **GPIO0, 45, 46** (boot mode, flash voltage, ROM log) are not on the header and are not used.

### Remaining risks

1. No spare header pins: any new peripheral must go on the I2C bus (GPIO5/6) or replace an existing assignment.
2. GPIO44 must stay an input. `config.h` checks the console setting at compile time, but it cannot stop code from calling `Serial0.begin()`; review for that when Modules 14/15 add diagnostics.
3. OLED and KY-040 pull-ups connect to their supply: power both from 3V3, never 5 V.
4. Camera XCLK 20 MHz is the vendor example's value, not yet tested over the extension cable.

## Peripherals: what is known and what must be verified

| Item | Known | UNVERIFIED (measure before relying on it) |
|---|---|---|
| OLED 0.96" I2C, 4 pins | I2C, 4-pin | Controller (SSD1306 / SH1106 / other), resolution, VCC/GND pin order, I2C address, works at 3.3 V |
| TTP223 module | Digital SIG output | Output polarity and momentary/toggle mode (set by the module's A/B pads), level at 3.3 V supply, power-on calibration time |
| KY-040-style encoder | CLK, DT, SW | Pull-ups present on CLK/DT/SW, detent vs pulse count, works at 3.3 V |
| Camera | OV2640 on extension cable | Sensor ID read back; image integrity at 20 MHz XCLK over the cable |
| microSD | Sense slot, SPI | The (possibly 64 GB) card's filesystem; Seeed documents FAT32 up to 32 GB. Tested read-only first; never formatted |
| Battery | A lithium cell is available | Nominal / max voltage, capacity, protection circuit, connector polarity vs the BAT pads |

Power every external module from **3V3**, never 5 V (the ESP32-S3 GPIOs are not 5 V tolerant).

## Battery (DEFERRED)

Facts from the Seeed XIAO ESP32S3 wiki:
- Battery to the BAT pads on the underside; negative is the pad nearest the USB port. Seeed recommends a rechargeable 3.7 V lithium cell.
- Onboard charger; the red LED flashes while charging and turns off when full. The charge state is not on any GPIO.
- No battery-voltage GPIO on this board ("we do not have a GPIO configured for the battery pin"). The Plus has ADC_BAT on GPIO10, which on the Sense is the camera XCLK, so that does not apply.

Not decided: the sensing circuit (divider values, filter capacitor), the battery itself, and the pin. `config.h` has `kBatterySenseEnabled = false` and `kBatterySensePin = kNoPin`, and a compile-time check refuses any other value, so enabling it is a deliberate change. That change must also pick a pin: every ADC1 header pin is assigned or excluded, so it means reassigning a peripheral or revisiting the GPIO3 exclusion (ADC1 channel 2) after the eFuse check. BatteryManager stays unimplemented until all of this is verified.

## OLED panel (PROVISIONAL, 2026-10-30)

`config.h` assumes the common 0.96" module: **SSD1306, 128 x 64, I2C address 0x3C** (0x3D is tried second), on SDA GPIO5 / SCL GPIO6 at 100 kHz, powered from 3V3. None of this is checked. At bring-up:

1. Read the silkscreen (address jumper, "SSD1306"/"SH1106", 3.3 V tolerance).
2. Boot with the console open: the startup log reports `display ... (panel found|none)` and `status` prints the address.
3. If the text is shifted by two pixel columns or the right edge shows noise, set `kOledController = Sh1106`. If text is squashed or doubled, check `kOledHeight` (32 vs 64).
4. Only after that, consider `kI2cHz = 400000` for faster redraws.

## Wi-Fi (2026-10-30)

2.4 GHz station only, through the board's U.FL/PCB antenna. Networks are provisioned over USB (`wifi scan`, `wifi add <n>`). The phone hotspot must be 2.4 GHz (on iPhone: "Maximize Compatibility"). Some phones isolate hotspot clients from each other; then the laptop cannot reach the glasses on that hotspot even though both are online.

## OLED languages (2026-10-30)

- **English and Latin text:** the 5 × 7 font is ASCII. `DisplayManager::foldText()` maps typographic punctuation and accented Latin letters to ASCII and shows one `?` for any other character.
- **Hindi and Telugu:** not rendered on the device. Correct rendering needs shaping (vowel signs placed before or above consonants, conjuncts) that a per-character font cannot do.
  - Storage would not be the limit: one fixed 16 × 16 glyph per code point would fit, at 32 bytes × 128 code points ≈ 4 KB per script. Glyph assembly is the problem.
  - The dashboard instead draws the text with the computer's fonts into 128 × 64 pages (`POST /api/display/bitmap`).
  - This was checked only in the dashboard preview, not on the panel.
- **Test strings:**
  - English `The door is on your left.`
  - Hindi `नमस्ते, यह एक परीक्षण है।`
  - Telugu `నమస్కారం, ఇది ఒక పరీక్ష.`

## Video feasibility (2026-10-30)

- **Capture:** the OV2640 produces hardware JPEG. esp32-camera's `set_framesize` switches to QVGA inside the VGA frame buffer allocated at `begin()`, so there is no extra PSRAM.
- **SD bandwidth:** about 5–15 KB per QVGA frame at quality 12 and about 8 fps is about 40–120 KB/s, well within SPI SD at 4 MHz (about 400 KB/s raw).
- **Not measured on the board:** the real frame rate, the frame sizes, and the SD write latency at 4 MHz.
