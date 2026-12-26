// VisionX V1 firmware - the complete firmware in ONE file.
// Seeed Studio XIAO ESP32-S3 Sense + OV2640, Arduino-ESP32 2.0.17.
//
// GENERATED from the VisionX-ESP32 project (the master copy; edit that, then
// regenerate). Every project file appears below verbatim, in dependency order,
// marked "FILE:". Only mechanical changes were made to combine them:
//   - `#pragma once` and `#include "<project header>"` lines removed;
//   - private names that more than one module defines in its anonymous
//     namespace (e.g. kEventNames, noAction) are renamed per module with
//     #define/#undef. Shared helpers have one definition (lib/Common/Util.h).
// BatteryManager (Module 11) is deferred and has no source. No Wi-Fi
// password is in this file: networks are added on the USB serial console.
//
// Arduino IDE: esp32 core 2.0.17, Board XIAO_ESP32S3, PSRAM "OPI PSRAM",
// USB CDC On Boot "Enabled", USB Mode "Hardware CDC and JTAG", Flash Size
// "8MB", Partition Scheme "Default with spiffs (3MB APP/1.5MB SPIFFS)"
// (default_8MB: two 3,342,336-byte app slots; the firmware is about 1.5 MB,
// too large for any 4 MB scheme). Erase All Flash: Disabled (keeps NVS).

// ================================================================================================
// FILE: include/config.h
// ================================================================================================
// VisionX V1 - Module 1: board and pin configuration.
//
// The single source of truth for GPIO assignments and the few bus settings that
// belong to the board rather than to a driver. Pure C++11: no Arduino headers,
// no runtime code, no allocation, no side effects. The assignments are checked
// at compile time (see "Compile-time checks" at the end of this file); a pin
// constant missing from kPinAssignments is caught only by
// test/compile_fail/run.sh.
//
// Two kinds of value (details and sources in docs/HARDWARE.md):
//   FIXED        wired on the XIAO ESP32-S3 Sense; never reassign.
//   PROVISIONAL  external wiring chosen on paper; not yet checked on hardware.

#include <stdint.h>

// ----- Build-target guards (active only in firmware builds) -----
// PlatformIO's seeed_xiao_esp32s3 board definition supplies these macros.
#if defined(ARDUINO_ARCH_ESP32)
#if !defined(ARDUINO_XIAO_ESP32S3)
#error "config.h describes the XIAO ESP32-S3 Sense: build with board = seeed_xiao_esp32s3"
#endif
// The encoder button sits on GPIO44 (UART0 RX). With the console on USB CDC,
// `Serial` does not use UART0. Firmware code must still never start UART0
// (`Serial0`), which this guard cannot check.
#if !defined(ARDUINO_USB_CDC_ON_BOOT) || ARDUINO_USB_CDC_ON_BOOT != 1
#error "GPIO44 carries the encoder button: the console must be USB CDC (ARDUINO_USB_CDC_ON_BOOT=1)"
#endif
#endif

namespace visionx {
namespace config {

// A GPIO number, as taken by esp32-camera and the Arduino pin functions.
typedef int Gpio;

// "Deliberately unassigned". Never a valid GPIO, so it can't pass any check
// meant for an active pin.
constexpr Gpio kNoPin = -1;

// ===== Board identity =====

constexpr const char* kBoardName = "Seeed Studio XIAO ESP32-S3 Sense";
constexpr const char* kCameraSensorName = "OV2640";

// ===== Camera (FIXED: Sense board camera connector) =====
// Source: Arduino-ESP32 2.0.17 CameraWebServer camera_pins.h
// (CAMERA_MODEL_XIAO_ESP32S3); matches Seeed's Sense camera pin table.

constexpr Gpio kCameraPwdn = kNoPin;   // not connected on this board
constexpr Gpio kCameraReset = kNoPin;  // not connected on this board
constexpr Gpio kCameraXclk = 10;
constexpr Gpio kCameraSiod = 40;  // SCCB data
constexpr Gpio kCameraSioc = 39;  // SCCB clock
constexpr Gpio kCameraY9 = 48;
constexpr Gpio kCameraY8 = 11;
constexpr Gpio kCameraY7 = 12;
constexpr Gpio kCameraY6 = 14;
constexpr Gpio kCameraY5 = 16;
constexpr Gpio kCameraY4 = 18;
constexpr Gpio kCameraY3 = 17;
constexpr Gpio kCameraY2 = 15;
constexpr Gpio kCameraVsync = 38;
constexpr Gpio kCameraHref = 47;
constexpr Gpio kCameraPclk = 13;

// XCLK frequency used by the vendor example. PROVISIONAL over the extension
// cable: lower it if the sensor ID or images are unreliable.
constexpr uint32_t kCameraXclkHz = 20000000;

// ===== microSD (FIXED: Sense board slot, SPI) =====
// GPIO7/8/9 are also header pins D8/D9/D10: nothing external may use them.
// GPIO21 also drives the board's user LED: never configure it as an LED output.

constexpr Gpio kSdCs = 21;
constexpr Gpio kSdSck = 7;
constexpr Gpio kSdMiso = 8;
constexpr Gpio kSdMosi = 9;

// Conservative starting clock; the card's compatibility is not yet tested.
constexpr uint32_t kSdSpiHz = 4000000;

// ===== External peripherals (PROVISIONAL: not yet checked on hardware) =====

// I2C bus for the 0.96" OLED: the board's default SDA/SCL pins (D4/D5).
// The OLED's controller, resolution and address are unknown; DisplayManager
// discovers the address at bring-up. Power the module from 3V3 only.
constexpr Gpio kI2cSda = 5;
constexpr Gpio kI2cScl = 6;
constexpr uint32_t kI2cHz = 100000;  // standard mode until the OLED is verified

// TTP223 module SIG output, read as a digital input (D3).
constexpr Gpio kTouchSignal = 4;

// TTP223 output behaviour is set by solder pads on the module and has not been
// measured. TouchManager must not assume a value while these are Unverified.
enum class TouchPolarity : uint8_t { Unverified, ActiveHigh, ActiveLow };
enum class TouchOutputMode : uint8_t { Unverified, Momentary, Toggle };
constexpr TouchPolarity kTouchPolarity = TouchPolarity::Unverified;
constexpr TouchOutputMode kTouchOutputMode = TouchOutputMode::Unverified;

// Touch gesture timing (TouchGesture). Software starting values, NOT measured
// on the hardware: confirm with the hardware checklist (a TTP223 in its
// low-power mode can take up to ~220 ms to respond, which would leave little
// room inside a 250 ms tap).
//   double tap      = photo (decided only after the gap has passed, so a
//                     triple tap never takes a photo)
//   1 s hold        = start / stop video (once per hold)
//   single / triple = no action (reserved for future wake / sleep)
constexpr uint32_t kTouchMaxTapMs = 250;      // a tap's press lasts at most this long
constexpr uint32_t kTouchTapGapMs = 300;      // max release-to-next-press time inside a multi-tap
constexpr uint32_t kTouchLongPressMs = 1000;  // continuous hold that toggles recording
constexpr uint32_t kTouchStableMs = 20;       // debounce: a level must stay this long

template <uint32_t MaxTap, uint32_t Gap, uint32_t LongPress, uint32_t Stable>
struct TouchTimingCheck {
  // TouchGesture requires its settle time (= this debounce) to be at least
  // TouchManager's default stability time, 20 ms.
  static_assert(Stable >= 20 && Stable <= 100, "touch debounce must be 20..100 ms");
  static_assert(MaxTap > Stable && MaxTap <= 1000,
                "touch tap length must be above the debounce and at most 1000 ms");
  static_assert(Gap > Stable && Gap <= 2000,
                "touch tap gap must be above the debounce and at most 2000 ms");
  static_assert(LongPress > MaxTap && LongPress <= 10000,
                "touch long press must be longer than a tap and at most 10 s");
  static constexpr bool kPassed = true;
};
static_assert(TouchTimingCheck<kTouchMaxTapMs, kTouchTapGapMs, kTouchLongPressMs,
                               kTouchStableMs>::kPassed,
              "touch timing");

// Touch edges are timestamped by a GPIO interrupt (GpioTouchInput) into a
// lock-free ring of this many entries, which TouchManager empties every loop.
// A stalled main loop (a photo save, a video finalize) then no longer
// stretches taps or gaps. Overflow (more edges than this between two loops)
// is counted, and the waiting tap sequence is cancelled (never a photo).
// Power of two: the ring indexes with a mask.
constexpr uint32_t kTouchEdgeRing = 32;

template <uint32_t Ring>
struct TouchEdgeRingCheck {
  static_assert(Ring >= 8 && Ring <= 256 && (Ring & (Ring - 1)) == 0,
                "touch edge ring must be a power of two between 8 and 256");
  static constexpr bool kPassed = true;
};
static_assert(TouchEdgeRingCheck<kTouchEdgeRing>::kPassed, "touch edge ring");

// KY-040-style rotary encoder. Module power from 3V3 only.
constexpr Gpio kEncoderClk = 2;  // D1
// D0. Chosen over GPIO3, which is a strapping pin. GPIO1 has no boot-time
// role. It was the natural battery-sense pin (A0), so a future battery circuit
// needs a deliberate reallocation (docs/HARDWARE.md).
constexpr Gpio kEncoderDt = 1;
// D7 = UART0 RX: only an input while UART0 is unused (see guard above).
constexpr Gpio kEncoderSw = 44;

// ===== Battery sensing (DEFERRED) =====
// The board has no battery-sense circuit. Neither the battery nor an external
// divider has been verified, so measurement is off and no GPIO is assigned.
constexpr bool kBatterySenseEnabled = false;
constexpr Gpio kBatterySensePin = kNoPin;

// ===== OLED panel (PROVISIONAL: controller and size not yet identified) =====
// A 0.96" I2C OLED is usually an SSD1306 with 128x64 pixels; some modules use
// an SH1106 (132-column RAM, 2-column offset). OledBackend probes both
// addresses below and uses the first that acknowledges. Change these after
// the I2C scan and a visual check on the real module (docs/HARDWARE.md).
enum class OledController : uint8_t { Ssd1306, Sh1106 };
constexpr OledController kOledController = OledController::Ssd1306;
constexpr uint8_t kOledWidth = 128;
constexpr uint8_t kOledHeight = 64;  // 64 or 32
constexpr uint8_t kOledAddressPrimary = 0x3C;
constexpr uint8_t kOledAddressSecondary = 0x3D;
static_assert(kOledHeight == 64 || kOledHeight == 32, "OLED height must be 64 or 32 pixels");
static_assert(kOledWidth == 128, "OledBackend draws 128-pixel-wide panels only");
// Panel contrast (SSD1306/SH1106 command 0x81). Lowered from the common 0xCF
// to a moderate value: less segment current, so slightly less heat and power.
// This is a SECONDARY measure only. A panel that gets hot is first an
// electrical question: check the OLED wiring and its supply (3V3, never 5 V
// on a 3.3 V-only module; no short on VCC/GND) before relying on this.
constexpr uint32_t kOledContrast = 0x7F;
// After the panel stops answering (or was not found at boot), DisplayManager
// re-probes and re-initializes it, waiting this long before the first try
// and doubling the wait after each failed try, up to the maximum.
constexpr uint32_t kOledRetryMinMs = 1000;
constexpr uint32_t kOledRetryMaxMs = 30000;

template <uint32_t Contrast, uint32_t RetryMin, uint32_t RetryMax>
struct OledSettingsCheck {
  static_assert(Contrast >= 0x10 && Contrast <= 0xFF, "OLED contrast must be 0x10..0xFF");
  static_assert(RetryMin >= 100 && RetryMin <= RetryMax && RetryMax <= 600000,
                "OLED retry delays must satisfy 100 ms <= min <= max <= 600000 ms");
  static constexpr bool kPassed = true;
};
static_assert(OledSettingsCheck<kOledContrast, kOledRetryMinMs, kOledRetryMaxMs>::kPassed,
              "OLED settings");

// ===== AI requests (encoder long press) =====
// After an ANALYZE_MEDIA request, further long presses are ignored ("Already
// analysing") until the companion answers it, every companion disconnects, or
// this much time has passed.
constexpr uint32_t kAnalyzeTimeoutMs = 120000;

// ===== Network services (no credentials here: they live in NVS) =====
// Wi-Fi networks are added through the USB serial console and stored by
// NetworkStore in NVS; no SSID or passphrase is ever compiled in.
constexpr uint16_t kHttpPort = 80;
constexpr const char* kMdnsHostname = "visionx";  // http://visionx.local/
constexpr const char* kFirmwareVersion = "1.5.0";
// HTTP/WebSocket API version (apiVersion in /api/info, /api/status, events,
// mDNS TXT "api"). 2 = every item of protocol v2 is implemented
// (docs/PROTOCOL.md); all v2 changes are additive, so v1 clients still work.
constexpr uint8_t kApiVersion = 2;
// SNTP (UTC) once station Wi-Fi is up; capture times are reported only after
// it has set the clock. Public pools; the strings must stay valid (SNTP keeps
// the pointers).
constexpr const char* kNtpServer1 = "pool.ntp.org";
constexpr const char* kNtpServer2 = "time.google.com";
constexpr const char* kNtpServer3 = "time.cloudflare.com";

// ===== Bluetooth LE (BleLink; BLE_FIRMWARE_INTEGRATION.md in the companion) =====
// A GATT service next to Wi-Fi: status, events, capture, OLED text, video
// start/stop. Media files stay on Wi-Fi. Bluedroid from the pinned framework.
constexpr bool kBleEnabled = true;
constexpr const char* kBleDeviceName = "VisionX";
// Link-layer security: LE Secure Connections, bonding, and a passkey shown on
// the OLED (MITM protection). false = encrypted "Just Works" pairing (no MITM
// protection); the pairing code is still required either way.
constexpr bool kBleRequireMitm = true;
constexpr uint16_t kBleMtu = 517;  // requested; the peer decides
// BLE starts only if this much internal heap is free after Wi-Fi and the HTTP
// server (Bluedroid allocates mostly from internal RAM).
constexpr uint32_t kBleMinFreeInternalHeap = 80 * 1024;

// ===== Video recording (MJPEG in AVI) =====
// QVGA frames inside the photo (VGA) buffer; one frame per interval while the
// main loop runs (the real rate is measured and written into the file).
constexpr uint16_t kVideoWidth = 320;
constexpr uint16_t kVideoHeight = 240;
constexpr uint32_t kVideoFrameIntervalMs = 125;  // target 8 fps
constexpr uint32_t kVideoDefaultDurationMs = 10000;
constexpr uint32_t kVideoMaxDurationMs = 30000;  // 240 frames at 8 fps

// Browser origins allowed to call the API from another page (CORS). A
// dashboard served by the device itself (same origin) needs no entry. Add
// the exact origin ("http://host:port") a laptop dashboard is served from.
// CORS only limits which web pages may read responses; every protected
// request still needs the pairing token.
constexpr const char* kDashboardOrigins[] = {
    "http://localhost:8000", "http://127.0.0.1:8000", "http://localhost:8080",
    "http://127.0.0.1:8080", "http://localhost:5500", "http://127.0.0.1:5500",
};

// ===== Pin classification =====
// Three separate questions:
//   isChipGpio            does the ESP32-S3 have this GPIO at all?
//   isBoardReservedGpio   is it wired to something on the board itself?
//   isExternalPeripheralGpio  may an external module be wired to it?

// The ESP32-S3 has GPIO0-21 and GPIO26-48 (22-25 do not exist).
constexpr bool isChipGpio(Gpio g) { return (g >= 0 && g <= 21) || (g >= 26 && g <= 48); }

// Header pins D0-D10.
constexpr bool isHeaderGpio(Gpio g) { return (g >= 1 && g <= 9) || g == 43 || g == 44; }

constexpr bool isCameraGpio(Gpio g) {
  return isChipGpio(g) &&
         (g == kCameraPwdn || g == kCameraReset || g == kCameraXclk || g == kCameraSiod ||
          g == kCameraSioc || g == kCameraY9 || g == kCameraY8 || g == kCameraY7 ||
          g == kCameraY6 || g == kCameraY5 || g == kCameraY4 || g == kCameraY3 ||
          g == kCameraY2 || g == kCameraVsync || g == kCameraHref || g == kCameraPclk);
}

constexpr bool isSdGpio(Gpio g) {
  return isChipGpio(g) && (g == kSdCs || g == kSdSck || g == kSdMiso || g == kSdMosi);
}

// Used by the board: camera, microSD, USB D-/D+ (19, 20), flash and octal PSRAM
// (26-37), Sense PDM microphone (41, 42), boot strapping pins not on the
// header (0, 45, 46).
constexpr bool isBoardReservedGpio(Gpio g) {
  return isCameraGpio(g) || isSdGpio(g) || g == 19 || g == 20 || (g >= 26 && g <= 37) ||
         g == 41 || g == 42 || g == 0 || g == 45 || g == 46;
}

// Header pins left unused on purpose: GPIO3 is a strapping pin (JTAG source
// select); GPIO43 is UART0 TX, which the ROM and bootloader drive at boot.
constexpr bool isExcludedHeaderGpio(Gpio g) { return g == 3 || g == 43; }

constexpr bool isExternalPeripheralGpio(Gpio g) {
  return isChipGpio(g) && isHeaderGpio(g) && !isBoardReservedGpio(g) && !isExcludedHeaderGpio(g);
}

// ===== Helpers for the checks (C++11 constexpr: one return statement) =====

constexpr bool listContains(const Gpio* pins, int count, Gpio g) {
  return count > 0 && (pins[0] == g || listContains(pins + 1, count - 1, g));
}

constexpr bool listDistinct(const Gpio* pins, int count) {
  return count <= 1 ||
         (!listContains(pins + 1, count - 1, pins[0]) && listDistinct(pins + 1, count - 1));
}

// Like listDistinct, but any number of kNoPin entries is allowed.
constexpr bool listDistinctIgnoringNoPin(const Gpio* pins, int count) {
  return count <= 1 ||
         ((pins[0] == kNoPin || !listContains(pins + 1, count - 1, pins[0])) &&
          listDistinctIgnoringNoPin(pins + 1, count - 1));
}

constexpr bool listValidOrNoPin(const Gpio* pins, int count) {
  return count == 0 ||
         ((pins[0] == kNoPin || isChipGpio(pins[0])) && listValidOrNoPin(pins + 1, count - 1));
}

constexpr int countAssigned(const Gpio* pins, int count) {
  return count == 0 ? 0 : (pins[0] != kNoPin ? 1 : 0) + countAssigned(pins + 1, count - 1);
}

constexpr int countOf(const Gpio* pins, int count, Gpio g) {
  return count == 0 ? 0 : (pins[0] == g ? 1 : 0) + countOf(pins + 1, count - 1, g);
}

// ===== Every pin constant, in one list =====
// Every `constexpr Gpio k... =` constant above (except kNoPin) appears here
// exactly once, including the optional ones that are kNoPin today, so a later
// change to any of them is covered by the global checks at the end.
// C++ cannot enumerate a namespace's constants, so the compiler cannot detect
// a constant missing from this list. test/compile_fail/run.sh compares the list
// with the declarations in this file; that external check is required.
constexpr Gpio kPinAssignments[] = {
    kCameraPwdn, kCameraReset,
    kCameraXclk, kCameraSiod, kCameraSioc, kCameraY9,    kCameraY8,   kCameraY7,  kCameraY6,
    kCameraY5,   kCameraY4,   kCameraY3,   kCameraY2,    kCameraVsync, kCameraHref, kCameraPclk,
    kSdCs,       kSdSck,      kSdMiso,     kSdMosi,
    kI2cSda,     kI2cScl,     kTouchSignal, kEncoderClk, kEncoderDt, kEncoderSw,
    kBatterySensePin,
};
constexpr int kPinAssignmentCount =
    static_cast<int>(sizeof(kPinAssignments) / sizeof(kPinAssignments[0]));
constexpr int kAssignedPinCount = countAssigned(kPinAssignments, kPinAssignmentCount);

// Is this GPIO used by any pin constant? kNoPin never counts as assigned.
constexpr bool isAssigned(Gpio g) {
  return g != kNoPin && listContains(kPinAssignments, kPinAssignmentCount, g);
}

// Is this GPIO used by anything other than the camera control pins? Counts g's
// occurrences in kPinAssignments and removes only the entries that are the
// current kCameraPwdn / kCameraReset themselves, so the result does not depend
// on list order. Used to check where PWDN/RESET may go.
constexpr bool isAssignedExceptCameraControl(Gpio g) {
  return (g != kNoPin) &&
         ((countOf(kPinAssignments, kPinAssignmentCount, g) - (kCameraPwdn == g ? 1 : 0) -
           (kCameraReset == g ? 1 : 0)) > 0);
}

constexpr bool differsFromAll(Gpio) { return true; }
template <typename... Rest>
constexpr bool differsFromAll(Gpio g, Gpio first, Rest... rest) {
  return g != first && differsFromAll(g, rest...);
}

constexpr bool allDistinct() { return true; }
template <typename... Rest>
constexpr bool allDistinct(Gpio first, Rest... rest) {
  return differsFromAll(first, rest...) && allDistinct(rest...);
}

// ===== Compile-time checks =====
// Each check is a template, so tests can instantiate it with deliberately bad
// values and confirm the build fails (test/compile_fail). The production values
// are checked by the instantiations at the bottom.

template <Gpio Pwdn, Gpio Reset, Gpio Xclk, Gpio Siod, Gpio Sioc, Gpio Y9, Gpio Y8, Gpio Y7,
          Gpio Y6, Gpio Y5, Gpio Y4, Gpio Y3, Gpio Y2, Gpio Vsync, Gpio Href, Gpio Pclk>
struct CameraPinCheck {
  static_assert(isChipGpio(Xclk) && isChipGpio(Siod) && isChipGpio(Sioc) && isChipGpio(Y9) &&
                    isChipGpio(Y8) && isChipGpio(Y7) && isChipGpio(Y6) && isChipGpio(Y5) &&
                    isChipGpio(Y4) && isChipGpio(Y3) && isChipGpio(Y2) && isChipGpio(Vsync) &&
                    isChipGpio(Href) && isChipGpio(Pclk),
                "camera: every signal pin must be a valid ESP32-S3 GPIO");
  static_assert(allDistinct(Xclk, Siod, Sioc, Y9, Y8, Y7, Y6, Y5, Y4, Y3, Y2, Vsync, Href, Pclk),
                "camera: signal pins must be distinct");
  static_assert((Pwdn == kNoPin || (isChipGpio(Pwdn) && differsFromAll(Pwdn, Xclk, Siod, Sioc, Y9,
                                                                        Y8, Y7, Y6, Y5, Y4, Y3, Y2,
                                                                        Vsync, Href, Pclk))) &&
                    (Reset == kNoPin ||
                     (isChipGpio(Reset) && Reset != Pwdn &&
                      differsFromAll(Reset, Xclk, Siod, Sioc, Y9, Y8, Y7, Y6, Y5, Y4, Y3, Y2,
                                     Vsync, Href, Pclk))),
                "camera: PWDN/RESET must be kNoPin or a distinct valid GPIO");
  static constexpr bool kPassed = true;
};

// The optional camera control lines, against every other assignment (microSD,
// peripherals, battery, camera signals). Not connected on this board; this
// catches an overlap if a future board wires them.
template <Gpio Pwdn, Gpio Reset>
struct CameraControlPinCheck {
  static_assert(Pwdn == kNoPin || isChipGpio(Pwdn),
                "camera PWDN: must be kNoPin or a valid ESP32-S3 GPIO");
  static_assert(Reset == kNoPin || isChipGpio(Reset),
                "camera RESET: must be kNoPin or a valid ESP32-S3 GPIO");
  static_assert(!isAssignedExceptCameraControl(Pwdn),
                "camera PWDN: GPIO is already assigned (camera, microSD, peripheral or battery)");
  static_assert(!isAssignedExceptCameraControl(Reset),
                "camera RESET: GPIO is already assigned (camera, microSD, peripheral or battery)");
  static_assert(Pwdn == kNoPin || Pwdn != Reset, "camera PWDN and RESET must differ");
  static constexpr bool kPassed = true;
};

// Locks the camera to the approved XIAO ESP32-S3 Sense wiring. The values are
// written out again on purpose: editing a constant above without editing this
// check stops the build.
template <Gpio Pwdn, Gpio Reset, Gpio Xclk, Gpio Siod, Gpio Sioc, Gpio Y9, Gpio Y8, Gpio Y7,
          Gpio Y6, Gpio Y5, Gpio Y4, Gpio Y3, Gpio Y2, Gpio Vsync, Gpio Href, Gpio Pclk>
struct FixedCameraMapCheck {
  static_assert(Pwdn == kNoPin,
                "camera: PWDN is not connected on the XIAO ESP32-S3 Sense (kNoPin)");
  static_assert(Reset == kNoPin,
                "camera: RESET is not connected on the XIAO ESP32-S3 Sense (kNoPin)");
  static_assert(Xclk == 10, "camera: XCLK is fixed at GPIO10");
  static_assert(Siod == 40, "camera: SIOD is fixed at GPIO40");
  static_assert(Sioc == 39, "camera: SIOC is fixed at GPIO39");
  static_assert(Y9 == 48, "camera: Y9 is fixed at GPIO48");
  static_assert(Y8 == 11, "camera: Y8 is fixed at GPIO11");
  static_assert(Y7 == 12, "camera: Y7 is fixed at GPIO12");
  static_assert(Y6 == 14, "camera: Y6 is fixed at GPIO14");
  static_assert(Y5 == 16, "camera: Y5 is fixed at GPIO16");
  static_assert(Y4 == 18, "camera: Y4 is fixed at GPIO18");
  static_assert(Y3 == 17, "camera: Y3 is fixed at GPIO17");
  static_assert(Y2 == 15, "camera: Y2 is fixed at GPIO15");
  static_assert(Vsync == 38, "camera: VSYNC is fixed at GPIO38");
  static_assert(Href == 47, "camera: HREF is fixed at GPIO47");
  static_assert(Pclk == 13, "camera: PCLK is fixed at GPIO13");
  static constexpr bool kPassed = true;
};

template <Gpio Cs, Gpio Sck, Gpio Miso, Gpio Mosi>
struct SdPinCheck {
  static_assert(isChipGpio(Cs) && isChipGpio(Sck) && isChipGpio(Miso) && isChipGpio(Mosi),
                "microSD: every pin must be a valid ESP32-S3 GPIO");
  static_assert(allDistinct(Cs, Sck, Miso, Mosi), "microSD: pins must be distinct");
  static_assert(!isCameraGpio(Cs) && !isCameraGpio(Sck) && !isCameraGpio(Miso) &&
                    !isCameraGpio(Mosi),
                "microSD: pins must not overlap the camera");
  static constexpr bool kPassed = true;
};

// Locks the microSD interface to the Sense board's slot wiring.
template <Gpio Cs, Gpio Sck, Gpio Miso, Gpio Mosi>
struct FixedSdMapCheck {
  static_assert(Cs == 21, "microSD: CS is fixed at GPIO21");
  static_assert(Sck == 7, "microSD: SCK is fixed at GPIO7");
  static_assert(Miso == 8, "microSD: MISO is fixed at GPIO8");
  static_assert(Mosi == 9, "microSD: MOSI is fixed at GPIO9");
  static constexpr bool kPassed = true;
};

// One external peripheral pin.
template <Gpio G>
struct ExternalPinCheck {
  static_assert(isChipGpio(G),
                "external peripheral: not a valid ESP32-S3 GPIO (kNoPin cannot be an active pin)");
  static_assert(!isBoardReservedGpio(G),
                "external peripheral: GPIO is used by the board (camera, microSD, USB, "
                "flash/PSRAM, microphone or boot strapping)");
  static_assert(!isExcludedHeaderGpio(G),
                "external peripheral: GPIO3 and GPIO43 are deliberately left unused "
                "(strapping pin / UART0 TX boot output)");
  static_assert(isHeaderGpio(G), "external peripheral: GPIO is not on the XIAO header");
  static constexpr bool kPassed = true;
};

template <Gpio Sda, Gpio Scl, Gpio Touch, Gpio EncClk, Gpio EncDt, Gpio EncSw>
struct ExternalPinMapCheck {
  static_assert(ExternalPinCheck<Sda>::kPassed && ExternalPinCheck<Scl>::kPassed &&
                    ExternalPinCheck<Touch>::kPassed && ExternalPinCheck<EncClk>::kPassed &&
                    ExternalPinCheck<EncDt>::kPassed && ExternalPinCheck<EncSw>::kPassed,
                "external peripheral pin check failed");
  static_assert(allDistinct(Sda, Scl, Touch, EncClk, EncDt, EncSw),
                "external peripherals: GPIOs must be distinct");
  static constexpr bool kPassed = true;
};

template <bool Enabled, Gpio Pin>
struct BatterySenseCheck {
  static_assert(!Enabled,
                "battery sensing is deferred until the battery and sensing circuit are verified "
                "(docs/HARDWARE.md)");
  static_assert(Pin == kNoPin, "battery sensing is deferred: no GPIO may be assigned yet");
  static constexpr bool kPassed = true;
};

// ----- Production values -----

static_assert(!isChipGpio(kNoPin), "kNoPin must never be a valid GPIO");

static_assert(CameraPinCheck<kCameraPwdn, kCameraReset, kCameraXclk, kCameraSiod, kCameraSioc,
                             kCameraY9, kCameraY8, kCameraY7, kCameraY6, kCameraY5, kCameraY4,
                             kCameraY3, kCameraY2, kCameraVsync, kCameraHref,
                             kCameraPclk>::kPassed,
              "camera pin check");
static_assert(FixedCameraMapCheck<kCameraPwdn, kCameraReset, kCameraXclk, kCameraSiod,
                                  kCameraSioc, kCameraY9, kCameraY8, kCameraY7, kCameraY6,
                                  kCameraY5, kCameraY4, kCameraY3, kCameraY2, kCameraVsync,
                                  kCameraHref, kCameraPclk>::kPassed,
              "fixed camera map check");
static_assert(CameraControlPinCheck<kCameraPwdn, kCameraReset>::kPassed,
              "camera control pin check");
static_assert(SdPinCheck<kSdCs, kSdSck, kSdMiso, kSdMosi>::kPassed, "microSD pin check");
static_assert(FixedSdMapCheck<kSdCs, kSdSck, kSdMiso, kSdMosi>::kPassed,
              "fixed microSD map check");
static_assert(ExternalPinMapCheck<kI2cSda, kI2cScl, kTouchSignal, kEncoderClk, kEncoderDt,
                                  kEncoderSw>::kPassed,
              "external pin check");
static_assert(BatterySenseCheck<kBatterySenseEnabled, kBatterySensePin>::kPassed,
              "battery sense check");

// Across every pin constant in kPinAssignments (optional ones included): each
// is a valid GPIO or kNoPin, no GPIO is used twice, and the excluded pins stay
// free.
static_assert(listValidOrNoPin(kPinAssignments, kPinAssignmentCount),
              "every pin constant must be a valid ESP32-S3 GPIO or kNoPin");
static_assert(listDistinctIgnoringNoPin(kPinAssignments, kPinAssignmentCount),
              "a GPIO is assigned more than once");
static_assert(!isAssigned(3) && !isAssigned(43), "GPIO3 and GPIO43 must stay unassigned");

}  // namespace config
}  // namespace visionx
// END OF FILE: include/config.h

// ================================================================================================
// FILE: lib/Common/Util.h
// ================================================================================================
// VisionX V1 - shared helpers (header only, pure C++11).
//
// Small functions that several modules need in identical form. They used to
// be copied into each module's anonymous namespace; this is now the single
// definition.

#include <stddef.h>
#include <stdint.h>

namespace visionx {

// Counters that stop at UINT32_MAX instead of wrapping.
inline void saturatingIncrement(uint32_t& counter) {
  if (counter != UINT32_MAX) {
    ++counter;
  }
}

// Big-endian (network order) field access.
inline uint16_t get16(const uint8_t* p) {
  return static_cast<uint16_t>((static_cast<uint16_t>(p[0]) << 8) | p[1]);
}

inline uint32_t get32(const uint8_t* p) {
  return (static_cast<uint32_t>(p[0]) << 24) | (static_cast<uint32_t>(p[1]) << 16) |
         (static_cast<uint32_t>(p[2]) << 8) | static_cast<uint32_t>(p[3]);
}

inline void put16(uint8_t* p, uint16_t v) {
  p[0] = static_cast<uint8_t>(v >> 8);
  p[1] = static_cast<uint8_t>(v);
}

inline void put32(uint8_t* p, uint32_t v) {
  p[0] = static_cast<uint8_t>(v >> 24);
  p[1] = static_cast<uint8_t>(v >> 16);
  p[2] = static_cast<uint8_t>(v >> 8);
  p[3] = static_cast<uint8_t>(v);
}

// Overwrites memory through a volatile pointer so the stores are not
// optimized away (used for buffers that held passphrases or tokens).
inline void secureZero(void* buffer, size_t size) {
  volatile uint8_t* p = static_cast<volatile uint8_t*>(buffer);
  for (size_t i = 0; i < size; ++i) {
    p[i] = 0;
  }
}

// Length of s, reading at most maxLength + 1 bytes: a result above
// maxLength means "too long" (s need not be terminated within the limit).
inline size_t boundedLength(const char* s, size_t maxLength) {
  size_t n = 0;
  while (n <= maxLength && s[n] != '\0') {
    ++n;
  }
  return n;
}

// Characters for codes people read and type (pairing code, setup
// passphrase): 32 symbols without look-alikes (no 0, 1, I, O), so every
// random byte's low 5 bits give one uniformly chosen character.
inline char readableCharacter(uint8_t randomByte) {
  static const char kReadable[] = "23456789ABCDEFGHJKLMNPQRSTUVWXYZ";
  return kReadable[randomByte & 0x1F];
}

inline bool isReadableCharacter(char c) {
  return (c >= '2' && c <= '9') || (c >= 'A' && c <= 'Z' && c != 'I' && c != 'O');
}

// Wrap-safe: has `now` reached `deadline` (within half the uint32_t range)?
inline bool timeReached(uint32_t now, uint32_t deadline) {
  return static_cast<int32_t>(now - deadline) >= 0;
}

}  // namespace visionx
// END OF FILE: lib/Common/Util.h

// ================================================================================================
// FILE: lib/Common/DeviceId.h
// ================================================================================================
// VisionX V1 - device identity: deviceId = "vx-" + the 12 lowercase hex
// digits of the factory base MAC (protocol: GET /api/info, DEVICE_CONNECTED,
// mDNS TXT "id"). Stable for the life of the board.
//
// formatDeviceId() is pure C++11 (host-tested). readDeviceId() exists on the
// ESP32 only: it READS the factory MAC from eFuse block 0
// (esp_efuse_mac_get_default, ESP-IDF 4.4); nothing is ever written to
// eFuses. It keeps no state, so any task may call it.

#include <stddef.h>
#include <stdint.h>
#include <stdio.h>

#if defined(ARDUINO_ARCH_ESP32)
#include "esp_mac.h"
#endif

namespace visionx {

constexpr size_t kDeviceIdLength = 15;  // "vx-" + 12 hex digits

inline void formatDeviceId(const uint8_t (&mac)[6], char (&out)[kDeviceIdLength + 1]) {
  snprintf(out, sizeof(out), "vx-%02x%02x%02x%02x%02x%02x", mac[0], mac[1], mac[2], mac[3],
           mac[4], mac[5]);
}

#if defined(ARDUINO_ARCH_ESP32)
// False (out = "") if the eFuse MAC could not be read (its CRC failed).
inline bool readDeviceId(char (&out)[kDeviceIdLength + 1]) {
  uint8_t mac[6] = {0, 0, 0, 0, 0, 0};
  if (esp_efuse_mac_get_default(mac) != ESP_OK) {
    out[0] = '\0';
    return false;
  }
  formatDeviceId(mac, out);
  return true;
}
#endif

}  // namespace visionx
// END OF FILE: lib/Common/DeviceId.h

// ================================================================================================
// FILE: lib/Common/Crc32.h
// ================================================================================================
// VisionX V1 - CRC-32 (header only, pure C++11): the one implementation used
// by the frame protocol (CommProtocol), the media integrity values
// (StorageManager, MEDIA.IDX, the API's "crc32") and the host tests.
//
// IEEE 802.3 / zlib crc32(): reflected polynomial 0xEDB88320, initial value
// 0xFFFFFFFF, final XOR 0xFFFFFFFF. "123456789" gives 0xCBF43926, the same as
// zlib's crc32() and Node's zlib.crc32(). Incremental: feed the bytes in any
// number of pieces between crc32Begin() and crc32End(); the result equals
// one pass over the concatenation.
//
// A 16-entry (nibble) table: two lookups per byte, 64 bytes of constants,
// no static initialisation. About 10 CPU cycles per byte.

#include <stddef.h>
#include <stdint.h>

namespace visionx {

inline uint32_t crc32Begin() {
  return 0xFFFFFFFFu;
}

inline uint32_t crc32Update(uint32_t state, const uint8_t* data, size_t length) {
  static const uint32_t kNibble[16] = {
      0x00000000u, 0x1DB71064u, 0x3B6E20C8u, 0x26D930ACu, 0x76DC4190u, 0x6B6B51F4u,
      0x4DB26158u, 0x5005713Cu, 0xEDB88320u, 0xF00F9344u, 0xD6D6A3E8u, 0xCB61B38Cu,
      0x9B64C2B0u, 0x86D3D2D4u, 0xA00AE278u, 0xBDBDF21Cu,
  };
  for (size_t i = 0; i < length; ++i) {
    state ^= data[i];
    state = (state >> 4) ^ kNibble[state & 0x0Fu];
    state = (state >> 4) ^ kNibble[state & 0x0Fu];
  }
  return state;
}

inline uint32_t crc32End(uint32_t state) {
  return state ^ 0xFFFFFFFFu;
}

// One pass over a whole buffer.
inline uint32_t crc32Of(const uint8_t* data, size_t length) {
  return crc32End(crc32Update(crc32Begin(), data, length));
}

}  // namespace visionx
// END OF FILE: lib/Common/Crc32.h

// ================================================================================================
// FILE: lib/Common/WallClock.h
// ================================================================================================
// VisionX V1 - wall-clock validity (header only, pure C++11).
//
// The ESP32 has no battery-backed clock: after power-on the system time
// starts near 1970 and becomes real only once SNTP has set it
// (NetworkSupervisor starts SNTP when station Wi-Fi is up). A time is
// treated as valid only from 2024-01-01T00:00:00Z on; anything earlier is
// "unknown", never reported as a capture time (capturedAt is then null).

#include <stdint.h>

namespace visionx {

constexpr int64_t kValidEpochFromSeconds = 1704067200;  // 2024-01-01T00:00:00Z

inline bool epochSecondsValid(int64_t epochSeconds) {
  return epochSeconds >= kValidEpochFromSeconds;
}

// Epoch milliseconds from a timeval-like pair; 0 when the time is not valid
// (0 is never a valid capture time, so it doubles as "unknown").
inline uint64_t validEpochMs(int64_t seconds, int64_t micros) {
  if (!epochSecondsValid(seconds) || micros < 0) {
    return 0;
  }
  return static_cast<uint64_t>(seconds) * 1000u + static_cast<uint64_t>(micros / 1000);
}

}  // namespace visionx
// END OF FILE: lib/Common/WallClock.h

// ================================================================================================
// FILE: lib/VideoFormat/AviFormat.h
// ================================================================================================
// VisionX V1 - Module 24: AVI (RIFF) container for MJPEG video.
//
// The byte layout of the files VisionX records: one video stream of JPEG
// frames ("MJPG"), a fixed 224-byte header, the frames as '00dc' chunks in
// the 'movi' list, and an 'idx1' index at the end. This is the classic
// AVI 1.0 layout that VLC, ffmpeg and Windows players read. Browsers do not
// play AVI; the dashboard decodes it itself.
//
//   offset 0    RIFF <size> 'AVI '
//          12   LIST <192> 'hdrl'  avih(56) + LIST 'strl' { strh(56), strf(40) }
//          212  LIST <movi size> 'movi'
//          224  '00dc' <len> <JPEG> [pad byte]   ... one per frame
//          end  'idx1' <16 * frames> { '00dc', flags, offset, length } ...
//
// Index offsets are relative to the 'movi' FOURCC (byte 220), as AVI 1.0
// specifies. All fields are little-endian.
//
// Pure C++11: builds and parses bytes only; StorageManager writes the file.

#include <stddef.h>
#include <stdint.h>

namespace visionx {

constexpr size_t kAviHeaderSize = 224;
constexpr size_t kAviMoviFourccOffset = 220;  // index offsets count from here
constexpr size_t kAviChunkHeaderSize = 8;
constexpr size_t kAviIndexEntrySize = 16;

struct AviInfo {
  uint16_t width;
  uint16_t height;
  uint32_t frames;
  uint32_t microsPerFrame;  // average frame interval (from the real recording time)
  uint32_t maxFrameBytes;   // largest frame (suggested buffer size)
  uint32_t moviBytes;       // bytes of all frame chunks (headers + data + padding)
};

// Writes the 224-byte header for `info`. With frames = 0 (and moviBytes = 0)
// it is the placeholder written before the first frame.
void aviWriteHeader(const AviInfo& info, uint8_t (&out)[kAviHeaderSize]);

// The 8-byte header of one frame chunk; the chunk is followed by `length`
// data bytes and one zero pad byte when `length` is odd.
void aviWriteChunkHeader(uint32_t length, uint8_t (&out)[kAviChunkHeaderSize]);
uint32_t aviChunkSpan(uint32_t length);  // 8 + length + pad

// The 8-byte 'idx1' list header for `frames` entries, and one entry.
void aviWriteIndexHeader(uint32_t frames, uint8_t (&out)[kAviChunkHeaderSize]);
void aviWriteIndexEntry(uint32_t offsetFromMovi, uint32_t length,
                        uint8_t (&out)[kAviIndexEntrySize]);

// Total file size of a finished recording.
uint64_t aviFileSize(uint32_t frames, uint32_t moviBytes);

// Reads a header written by aviWriteHeader() (or any AVI with the same
// fixed layout). False if the bytes are not such a header.
bool aviParseHeader(const uint8_t* data, size_t length, AviInfo& out);

}  // namespace visionx
// END OF FILE: lib/VideoFormat/AviFormat.h

// ================================================================================================
// FILE: lib/DisplayManager/DisplayBackend.h
// ================================================================================================
// VisionX V1 - Module 2: interface between DisplayManager and the OLED driver.
//
// DisplayManager decides *what* is shown and hands the backend one finished
// text frame; the backend decides *how* to draw it (controller commands, font,
// pixel layout). The OLED's controller, resolution, address and font are not
// yet identified, so no backend exists yet (see README.md in this folder).

#include <stddef.h>
#include <stdint.h>

namespace visionx {

// The screen is a fixed grid of text lines. This is a logical format, not a
// statement about the panel: it was sized for a 128-pixel-wide panel with a
// 6x8-pixel font (21 x 6 = 126 px wide, 4 x 8 = 32 px high), but the real panel
// and font are unknown.
constexpr size_t kDisplayLineCount = 4;
constexpr size_t kDisplayLineLength = 21;  // characters per line, excluding the NUL

// One complete screen. DisplayManager zeroes every byte before filling it, so
// each line is NUL-terminated, holds only printable ASCII (0x20-0x7E), and the
// bytes after the terminator are zero.
struct DisplayFrame {
  char lines[kDisplayLineCount][kDisplayLineLength + 1];
};

// One full-screen 1-bit image, 128 x 64 pixels, in the controller's page
// layout: 8 pages of 128 column bytes, page p holds rows 8p..8p+7, bit 0 is
// the top row. Used for text the device cannot render itself (Hindi, Telugu),
// which the dashboard shapes and rasterizes with the computer's fonts.
constexpr size_t kDisplayBitmapWidth = 128;
constexpr size_t kDisplayBitmapHeight = 64;
constexpr size_t kDisplayBitmapBytes = kDisplayBitmapWidth * kDisplayBitmapHeight / 8;  // 1024

enum class DisplayBackendResult : uint8_t {
  Ok,             // the operation completed as the contract below requires
  NotResponding,  // the expected device did not acknowledge communication
  Failed,         // the operation failed for any other reason
};

// Implemented by the hardware adapter once the OLED is identified.
//
// begin()          Probe and initialize the device and clear the panel. Uses
//                  bounded operations only and never waits indefinitely for an
//                  absent device. May be called again to re-initialize.
// present(frame)   Draw the whole frame. Called only after begin() returned Ok.
//                  Must not keep a pointer or reference to `frame` after
//                  returning. Must not return Ok when it knows the frame was
//                  not completely delivered (for example because it would be
//                  clipped). Ok means the data reached the controller; it does
//                  not prove that the pixels are visibly correct.
//
// DisplayManager does not own the backend; the backend must outlive it. The
// destructor is protected and non-virtual because nothing deletes a backend
// through this interface.
class IDisplayBackend {
 public:
  virtual DisplayBackendResult begin() = 0;
  virtual DisplayBackendResult present(const DisplayFrame& frame) = 0;
  // Draws one kDisplayBitmapBytes image (layout above). Same rules as
  // present(). Backends that cannot draw images keep this default.
  virtual DisplayBackendResult presentBitmap(const uint8_t* pixels, size_t length) {
    (void)pixels;
    (void)length;
    return DisplayBackendResult::Failed;
  }

 protected:
  ~IDisplayBackend() {}
};

}  // namespace visionx
// END OF FILE: lib/DisplayManager/DisplayBackend.h

// ================================================================================================
// FILE: lib/DisplayManager/DisplayManager.h
// ================================================================================================
// VisionX V1 - Module 2: DisplayManager.
//
// Decides what the status display shows and when it is redrawn: a base screen
// (startup or status), a transient message above it, and a sticky error screen
// above both. Views are stored as bounded text; update() composes the visible
// screen and passes it to the IDisplayBackend only when it changed.
// No heap, no String, no Serial output, no delays. Not thread-safe: call every
// method from the same task (the main loop).

#include <stddef.h>
#include <stdint.h>


namespace visionx {

// Current operating state (what the manager can do now).
enum class DisplayState : uint8_t {
  NotInitialized,  // begin() has not been called
  Ready,           // backend initialized; the last present(), if any, succeeded
  InitFailed,      // the last begin() failed; nothing is drawn
  RenderFailed,    // backend initialized, but the last present() failed
};

// Cause of the most recent failure (history, not current state).
enum class DisplayError : uint8_t {
  None,
  NoBackend,            // begin(): constructed without a backend
  DeviceNotResponding,  // begin() or present(): the device did not acknowledge
  InitFailed,           // begin(): failed for another reason (or unknown result)
  RenderFailed,         // present(): failed for another reason (or unknown result)
};

// Result of a show*() call. Accepted and Truncated mean the view was stored;
// InvalidArgument and ErrorScreenActive mean nothing changed.
enum class ViewResult : uint8_t {
  Accepted,
  Truncated,          // stored, but the text was cut to fit
  InvalidArgument,    // required text was null, or an enum value is out of range
  ErrorScreenActive,  // showMessage() while the error screen is active
};

// Logical screen selected for display.
enum class DisplayScreen : uint8_t { None, Startup, Status, Message, Error };

// Subsystem availability shown on the status screen. Unknown is the default for
// anything that has not been reported.
enum class DisplayAvailability : uint8_t { Unknown, Ready, Unavailable, Failed };

enum class DisplayLinkState : uint8_t { Unknown, Off, Connecting, Connected };

// Input for showStatus(). `note` may be null (no note); it is copied during
// the call. C++11 aggregates cannot have default member values, so set every
// field.
struct StatusView {
  DisplayAvailability camera;
  DisplayAvailability storage;
  DisplayLinkState link;
  const char* note;
};

// Where a text window sits inside a longer text (an AI answer the companion
// keeps in full). The companion sends the answer one window at a time: up to
// kMaxTextPages pages of pre-wrapped lines. Page numbers are 0-based and
// count kTextPageLines-line pages of the whole text.
struct TextPaging {
  uint32_t answerId;     // the companion's answer number; 0 = ordinary text (no window)
  uint16_t firstPage;    // whole-text index of this window's first page
  uint16_t totalPages;   // pages of the whole text; 0 = only this window
  uint16_t initialPage;  // whole-text page shown first (clamped into the window)
  bool manual;           // pages change only with scrollText() (no automatic turning)
};

// Result of scrollText().
enum class ScrollResult : uint8_t {
  NotPaged,  // no paged text or image is shown
  Moved,     // the page changed
  AtFirst,   // already on the window's first page; nothing changed
  AtLast,    // already on the window's last page; nothing changed
};

struct DisplayStatus {
  DisplayState state;        // current operating state
  DisplayError lastError;    // most recent failure since the last successful begin();
                             // a later successful present() does not clear it
  DisplayScreen screen;      // logical screen selected now (same rule update() uses)
  uint32_t framesPresented;  // present() calls that returned Ok, since construction
  uint32_t renderFailures;   // present() calls that did not return Ok, since construction
  uint32_t initFailures;     // begin() calls (incl. automatic retries) that failed
  uint32_t recoveryAttempts; // automatic re-probe / re-initialization attempts
  uint32_t recoveries;       // automatic attempts that brought the panel back
  uint32_t retryDelayMs;     // wait before the next automatic attempt (backoff)
};

class DisplayManager {
 public:
  // Text limits. Longer text is cut and the call returns Truncated.
  static constexpr size_t kStartupDetailLength = kDisplayLineLength;  // one line
  static constexpr size_t kStatusNoteLength = kDisplayLineLength;     // one line
  static constexpr size_t kMessageLines = kDisplayLineCount;          // 4 lines
  static constexpr size_t kErrorTextLines = kDisplayLineCount - 1;    // 3 lines under the heading
  // Paged text (showText()): word-wrapped into up to kTextLines lines and
  // shown kTextPageLines at a time above a page indicator ("-- 2/5 --").
  static constexpr size_t kTextLines = 24;
  static constexpr size_t kTextPageLines = kDisplayLineCount - 1;
  static constexpr size_t kMaxTextPages = kTextLines / kTextPageLines;  // 8
  static constexpr uint32_t kTextPageMs = 4000;  // automatic page change
  static constexpr size_t kMaxBitmapPages = 8;     // showBitmapPages(): 8 KB of images
  // Default bounds of the automatic recovery backoff (setRecoveryTiming()).
  static constexpr uint32_t kRecoveryMinMs = 1000;
  static constexpr uint32_t kRecoveryMaxMs = 30000;

  // `backend` may be null; begin() then fails with NoBackend. The backend is
  // not owned and must outlive this object.
  explicit DisplayManager(IDisplayBackend* backend);

  // One manager per display: copying would make two managers drive one backend.
  DisplayManager(const DisplayManager&) = delete;
  DisplayManager& operator=(const DisplayManager&) = delete;

  // Initializes the backend. Returns None on success, otherwise the cause, which
  // is also stored as status().lastError. Stored views are kept and drawn by
  // the next update() after a success. After a failure (except NoBackend)
  // update() retries by itself (below); the caller may also call begin()
  // again at any time.
  DisplayError begin();

  // The only method that draws. Runs the message timer and, if the visible
  // screen changed or a redraw was requested, presents it. Calls the backend
  // at most once per call and never blocks except inside the backend.
  //
  // Automatic recovery (nonblocking): after a failed begin() (boot included,
  // NoBackend excepted) or a failed present() (DeviceNotResponding or
  // RenderFailed), nothing is drawn; the panel is re-probed and
  // re-initialized with begin() once the retry delay has passed. The delay
  // starts at the minimum (default kRecoveryMinMs) and doubles after every
  // attempt up to the maximum (kRecoveryMaxMs); a successful draw resets it.
  // An update() that re-initializes does not also draw: the current view
  // (all views, an answer window and its page included, stay in RAM) is
  // redrawn by the next update(). An answer window does not expire while
  // the panel cannot draw it.
  void update(uint32_t nowMs);

  // Bounds of the recovery backoff (1 <= minMs <= maxMs); otherwise ignored.
  // Resets the current delay to minMs.
  void setRecoveryTiming(uint32_t minMs, uint32_t maxMs);

  DisplayStatus status() const;

  // ---- Views. Text is copied during the call; views may be set before begin().
  // None of these access the backend. Text is UTF-8, converted by foldText()
  // (unsupported characters are shown as '?'). In showMessage() and
  // showError(), '\n' starts a new line and text wraps every 21 characters;
  // in one-line texts '\n' is shown as '?'. At most 4 x ((lines x 22) + 2)
  // bytes of the input are read.

  // Base screen: product name, "Starting...", and an optional one-line
  // detail (null means none).
  ViewResult showStartup(const char* detail);

  // Base screen: product name, camera/storage availability, link state and an
  // optional note. Rejects out-of-range enum values without changing anything.
  ViewResult showStatus(const StatusView& view);

  // Transient message over the base screen, up to 4 lines. Replaces an earlier
  // message. Its duration starts at the first update() after this call;
  // durationMs == 0 keeps it until replaced or cleared. The timer also runs
  // while the display cannot draw, so a message can expire undrawn.
  // Rejected (ErrorScreenActive) while the error screen is active.
  ViewResult showMessage(const char* text, uint32_t durationMs);

  // Transient text such as an AI answer. Word-wrapped (words longer than a
  // line are split); text that fits in 4 lines is shown like showMessage().
  // Longer text is paged: 3 lines per page plus a page indicator, the pages
  // cycling every kTextPageMs until durationMs ends (0 = until replaced or
  // cleared); scrollText() moves between pages and restarts that interval.
  // Text beyond kTextLines lines is cut (Truncated). Same priority, timing and
  // ErrorScreenActive rule as showMessage(). At most kTextLines * 22 + 1 bytes
  // of the input are read.
  ViewResult showText(const char* text, uint32_t durationMs);

  // showText() for one window of a longer text (see TextPaging). The window
  // is paged whenever the whole text has more than one page, the page
  // indicator counts pages of the whole text ("-- 9/23 --"), and with
  // `manual` the pages never turn on their own; each scroll then also
  // restarts durationMs, so an answer being read does not expire. Same rules
  // as showText() otherwise. paging.answerId == 0 is plain showText().
  ViewResult showTextWindow(const char* text, uint32_t durationMs, const TextPaging& paging);

  // Moves `pages` pages forward (negative: back), clamped to the window's
  // first and last page. AtFirst / AtLast: the page did not change because
  // the window has no page further that way (the companion may hold more).
  ScrollResult scrollText(int32_t pages);

  // The window shown now (answerId 0 when the message is not a text window).
  TextPaging textWindow() const;
  // Whole-text index of the visible page (window first page + local page).
  uint16_t textWindowPage() const;

  // Removes a message or text; the base screen (or the error screen) is
  // visible again. Does not touch the error screen.
  void clearMessage();

  // Full-screen images as a message (1..kMaxBitmapPages pages of
  // kDisplayBitmapBytes each, copied during the call), with the same timing,
  // paging, scrollText() and priority rules as paged text. For scripts the
  // 5x7 font cannot show. Drawn only by a backend with presentBitmap().
  ViewResult showBitmapPages(const uint8_t* pixels, size_t pageCount, uint32_t durationMs);

  // Paged text or images are the active message (it may be hidden by the
  // error screen).
  bool textPaged() const;
  uint8_t textPageCount() const;  // 0 unless textPaged()
  bool bitmapShown() const;       // the active message is an image

  // Converts UTF-8 text to what the 5x7 font can draw: printable ASCII and
  // '\n' are kept; common typographic punctuation and accented Latin
  // letters become ASCII (\u2019 -> ', \u00e9 -> e); combining marks are
  // dropped; every other character becomes one '?'; malformed bytes become
  // '?'. Writes at most capacity - 1 characters plus a terminator and reads
  // at most 4 * capacity bytes. *truncated: input was left over.
  static size_t foldText(const char* src, char* dst, size_t capacity, bool* truncated);

  // Sticky error screen: "ERROR" (followed by the code if it is non-zero) and up
  // to 3 lines of text. Replaces any message, and any earlier error. Stays until
  // clearError() or clear().
  ViewResult showError(const char* text, uint16_t code);

  // Leaves the error screen; the base screen (or a blank screen) is shown again.
  void clearError();

  // Removes the base screen, message and error; the display goes blank.
  void clear();

  // Requests one present() of the visible screen even if it is unchanged. The
  // request is kept until an update() that can draw (Ready or RenderFailed).
  void invalidate();

 private:
  typedef char Line[kDisplayLineLength + 1];

  // The single screen-selection rule: error > message > base screen > blank.
  DisplayScreen visibleScreen() const;
  void compose(DisplayFrame& frame) const;
  // Bookkeeping after a backend call.
  void noteDrawn();
  void noteDrawFailed(DisplayBackendResult result);
  // A due recovery attempt (begin()). False: nothing may be drawn now.
  bool serviceRecovery(uint32_t nowMs);

  IDisplayBackend* backend_;
  DisplayState state_;
  DisplayError lastError_;
  uint32_t framesPresented_;
  uint32_t renderFailures_;

  // Automatic recovery.
  uint32_t initFailures_;
  uint32_t recoveryAttempts_;
  uint32_t recoveries_;
  uint32_t recoveryMinMs_;
  uint32_t recoveryMaxMs_;
  uint32_t retryDelayMs_;  // wait before the next attempt
  bool retryScheduled_;    // nextRetryMs_ is set
  uint32_t nextRetryMs_;
  bool recovering_;        // the last automatic attempt is being confirmed by a draw

  // Base screen.
  DisplayScreen base_;  // None, Startup or Status
  Line startupDetail_;
  DisplayAvailability camera_;
  DisplayAvailability storage_;
  DisplayLinkState link_;
  Line statusNote_;

  // Transient message.
  bool messageActive_;
  bool messageTimerStarted_;
  uint32_t messageDurationMs_;
  uint32_t messageStartMs_;
  Line messageLines_[kMessageLines];

  // Paged text (part of the message: messageActive_ covers both).
  bool textPaged_;
  bool bitmapActive_;      // the message is bitmap_ pages (textPage_/textPageCount_ apply)
  bool bitmapPresented_;   // the panel shows bitmap_[presentedPage_]
  uint8_t presentedPage_;
  uint8_t textPage_;
  uint8_t textPageCount_;
  TextPaging window_;  // answerId 0 unless showTextWindow() set the message
  bool pageTimerStarted_;
  uint32_t pageStartMs_;
  Line textLines_[kTextLines];
  uint8_t bitmap_[kMaxBitmapPages][kDisplayBitmapBytes];

  // Error screen.
  bool errorActive_;
  uint16_t errorCode_;
  Line errorLines_[kErrorTextLines];

  // Rendering.
  bool dirty_;           // a view changed since the last compose
  bool forceRedraw_;     // invalidate() was called and no present() has been attempted since
  bool lastFrameValid_;  // lastFrame_ is what the backend last accepted
  DisplayFrame lastFrame_;
};

}  // namespace visionx
// END OF FILE: lib/DisplayManager/DisplayManager.h

// ================================================================================================
// FILE: lib/OledDisplay/OledBackend.h
// ================================================================================================
// VisionX V1 - Module 2b: I2C OLED backend for DisplayManager.
//
// Draws DisplayManager's 4 x 21 text frame on a 128-pixel-wide SSD1306 or
// SH1106 panel (config::kOledController, kOledHeight; both PROVISIONAL until
// the module is identified). Uses the Arduino Wire library on I2C port 0 with
// the config.h SDA/SCL pins and clock; the camera's SCCB bus uses its own
// port, so the two never share a controller.
//
// begin() probes config::kOledAddressPrimary, then kOledAddressSecondary,
// initializes the first that acknowledges and clears the panel. Every I2C
// transfer is bounded by the Wire timeout (kI2cTimeoutMs); an absent panel
// gives NotResponding without waiting further.
//
// Drawing: 5x7 ASCII font in 6-pixel cells (21 characters = 126 pixels).
// On a 64-pixel panel each text line uses every second 8-pixel page (pages 0,
// 2, 4, 6) for readability; on a 32-pixel panel pages 0-3. Only those pages
// are rewritten by present(): about 512 bytes, roughly 50 ms at 100 kHz,
// during which the main loop is blocked.
//
// The definitions (OledBackend.cpp) are built for the ESP32 target only.

#include <stdint.h>


namespace visionx {

class OledBackend : public IDisplayBackend {
 public:
  static constexpr uint16_t kI2cTimeoutMs = 20;

  OledBackend();

  OledBackend(const OledBackend&) = delete;
  OledBackend& operator=(const OledBackend&) = delete;

  DisplayBackendResult begin() override;
  DisplayBackendResult present(const DisplayFrame& frame) override;
  // 128 x 64 image in page layout (kDisplayBitmapBytes). A 32-pixel panel
  // shows the top half. About 1 KB over I2C (~100 ms at 100 kHz).
  DisplayBackendResult presentBitmap(const uint8_t* pixels, size_t length) override;

  // I2C address of the panel found by the last successful begin(); 0 = none.
  uint8_t address() const;

  // Panel power (controller command 0xAF on / 0xAE off). The display RAM is
  // kept while off, and present() still writes it, so the content is current
  // when the panel is switched on again. Failed when no panel was found.
  DisplayBackendResult setPanelOn(bool on);

 private:
  DisplayBackendResult sendCommands(const uint8_t* commands, uint8_t count);
  DisplayBackendResult writePage(uint8_t page, const uint8_t* columns);
  bool probe(uint8_t address);

  bool wireStarted_;
  uint8_t address_;
};

}  // namespace visionx
// END OF FILE: lib/OledDisplay/OledBackend.h

// ================================================================================================
// FILE: lib/EncoderManager/QuadratureDecoder.h
// ================================================================================================
// VisionX V1 - Module 3: pure quadrature and detent decoder.
//
// Hardware-independent C++11: no Arduino, GPIO, FreeRTOS, ESP32 or interrupt
// code, so it can be driven directly by a host unit test. EncoderManager feeds
// it CLK/DT samples from its interrupt handler and serializes every call with a
// spinlock; this class does no synchronization of its own.
//
// A sample is the 2-bit quadrature state (CLK << 1) | DT. With the pull-ups,
// a KY-040 rests in a detent at 11 (both contacts open). One detent is one full
// quadrature cycle (4 transitions) from rest state to rest state.

#include <stdint.h>

namespace visionx {

class QuadratureDecoder {
 private:
  // Defined before its first use: transitionDirection() needs it in case
  // labels, i.e. in constant expressions.
  static constexpr uint8_t transitionCode(uint8_t from, uint8_t to) {
    return static_cast<uint8_t>(((from & 0x3) << 2) | (to & 0x3));
  }

 public:
  // The four quadrature states, written as (CLK, DT).
  static constexpr uint8_t kState00 = 0x0;
  static constexpr uint8_t kState01 = 0x1;  // CLK low, DT high
  static constexpr uint8_t kState10 = 0x2;  // CLK high, DT low
  static constexpr uint8_t kState11 = 0x3;
  static constexpr uint8_t kRestState = kState11;

  // Net transitions needed, on arrival at the rest state, to count one detent:
  // half of the 4 transitions in a cycle.
  static constexpr int8_t kDetentThreshold = 2;
  // Bound for the transition sum between rest states.
  static constexpr int8_t kMaxTransitionSum = 8;
  // Bound for detents not yet taken. Further detents in the same direction are
  // discarded until takeDetents() is called.
  static constexpr int32_t kMaxPendingDetents = 1000;

  QuadratureDecoder() : state_(kRestState), transitionSum_(0), pendingDetents_(0) {}

  // Starts from `state` (low 2 bits used) with no partial or pending rotation.
  void reset(uint8_t state) {
    state_ = static_cast<uint8_t>(state & 0x3);
    transitionSum_ = 0;
    pendingDetents_ = 0;
  }

  // The direction of one transition between two samples (low 2 bits used):
  //   +1  one step of 11 -> 01 -> 00 -> 10 -> 11 (CLK changes before DT)
  //   -1  one step of the reverse sequence
  //    0  unchanged, or both bits changed at once (invalid; direction unknown)
  static int8_t transitionDirection(uint8_t from, uint8_t to) {
    switch (transitionCode(from, to)) {
      case transitionCode(kState11, kState01):
      case transitionCode(kState01, kState00):
      case transitionCode(kState00, kState10):
      case transitionCode(kState10, kState11):
        return 1;
      case transitionCode(kState01, kState11):
      case transitionCode(kState00, kState01):
      case transitionCode(kState10, kState00):
      case transitionCode(kState11, kState10):
        return -1;
      default:
        return 0;
    }
  }

  // Feeds one sample (low 2 bits used); constant time, no loops.
  // 1. The transition's direction is added to the sum (bounded to
  //    +/-kMaxTransitionSum), and the sample becomes the current state, also
  //    after an invalid jump, so decoding continues from what the pins show.
  // 2. If the sample is the rest state: a sum of +kDetentThreshold or more
  //    counts one detent in the + direction, -kDetentThreshold or less one in
  //    the - direction (each only while pendingDetents() is within its bound),
  //    and the sum is reset to 0.
  // So bounce or a partial turn that returns to the rest state counts nothing,
  // a single transition never counts, and a cycle still counts when up to two
  // of its transitions were missed or were invalid jumps, as long as at least
  // two net transitions in one direction were seen before reaching the rest
  // state. With fewer, that detent is lost.
  void onState(uint8_t sample) {
    const uint8_t state = static_cast<uint8_t>(sample & 0x3);
    int sum = transitionSum_ + transitionDirection(state_, state);
    state_ = state;
    if (sum > kMaxTransitionSum) {
      sum = kMaxTransitionSum;
    } else if (sum < -kMaxTransitionSum) {
      sum = -kMaxTransitionSum;
    }

    if (state == kRestState) {
      if (sum >= kDetentThreshold && pendingDetents_ < kMaxPendingDetents) {
        ++pendingDetents_;
      } else if (sum <= -kDetentThreshold && pendingDetents_ > -kMaxPendingDetents) {
        --pendingDetents_;
      }
      sum = 0;
    }
    transitionSum_ = static_cast<int8_t>(sum);
  }

  // Returns the detents counted since the previous call and clears them.
  // Positive = the + direction above; |result| <= kMaxPendingDetents.
  int32_t takeDetents() {
    const int32_t detents = pendingDetents_;
    pendingDetents_ = 0;
    return detents;
  }

  // For tests and diagnostics.
  uint8_t state() const { return state_; }
  int32_t pendingDetents() const { return pendingDetents_; }

 private:
  uint8_t state_;           // last sample, 0..3
  int8_t transitionSum_;    // within +/-kMaxTransitionSum
  int32_t pendingDetents_;  // within +/-kMaxPendingDetents
};

}  // namespace visionx
// END OF FILE: lib/EncoderManager/QuadratureDecoder.h

// ================================================================================================
// FILE: lib/EncoderManager/EncoderManager.h
// ================================================================================================
// VisionX V1 - Module 3: EncoderManager.
//
// Turns the KY-040 rotary encoder (CLK, DT, SW; pins from include/config.h)
// into debounced application events: rotation by whole detents, button pressed,
// button released. It does not decide what the events mean (that is the
// controller's job) and has no click, long-press or navigation logic.
//
//   KY-040 -> interrupt handler (pin reads) -> QuadratureDecoder (pure logic)
//          -> update(): position, button debounce, event queue -> controller
//
// Rotation: an interrupt on every CLK/DT edge samples both pins and passes the
// sample to the active manager's QuadratureDecoder under a spinlock. update()
// takes the counted detents, updates position() and queues at most one
// Rotation event. Button: polled and debounced in update(); no interrupt, no
// delay.
//
// One manager is active at a time (the device has one encoder): begin() makes
// this object the one the interrupt handler feeds.
//
// Fixed memory, no heap, no String, no Serial output. Call every public method
// from the main loop; only the private interrupt handler runs elsewhere. The
// implementation (EncoderManager.cpp) is built for the ESP32 target only.

#include <stddef.h>
#include <stdint.h>


namespace visionx {

enum class EncoderEventType : uint8_t {
  Rotation,        // `delta` holds the net number of detents
  ButtonPressed,   // debounced press
  ButtonReleased,  // debounced release
};

struct EncoderEvent {
  EncoderEventType type;
  // Rotation: net detents collected by one update(), never 0.
  // Positive = clockwise as seen from the shaft (assumed; see README).
  // Button events: always 0.
  int32_t delta;
  // The nowMs of the update() that produced the event. For buttons, that is
  // the update() at which the new level had been stable for the debounce
  // interval.
  uint32_t timestampMs;
};

class EncoderManager {
 public:
  static constexpr size_t kEventQueueCapacity = 16;
  // Initial software debounce for the push button, not a measured property of
  // the switch.
  static constexpr uint32_t kButtonDebounceMs = 25;

  // Before begin(): no pins are configured, update() does nothing,
  // buttonPressed() is false, position() is 0 and the queue is empty.
  EncoderManager();
  // Stops the interrupt handler from using this object, then detaches the
  // CLK/DT interrupts if this object attached them.
  ~EncoderManager();

  // The interrupt handler refers to this object: no copies.
  EncoderManager(const EncoderManager&) = delete;
  EncoderManager& operator=(const EncoderManager&) = delete;

  // (Re)initializes: stops the handler from using this object and detaches the
  // interrupts if attached; configures CLK, DT and SW as inputs with pull-ups;
  // resets the decoder to the current CLK/DT levels and makes this object the
  // active manager; takes the current button level as the debounced state (no
  // event); sets position() to 0; empties the queue; attaches CHANGE interrupts
  // on CLK and DT. May be called again; it never attaches twice. Queued events
  // are discarded; droppedEventCount() is kept. A passive encoder cannot be
  // detected, so there is no success result.
  void begin();

  // Main-loop processing: takes the detents counted since the previous call,
  // adds them to position() and queues one Rotation event if their net sum is
  // non-zero; then debounces the button. Does nothing before begin(). Never
  // blocks.
  void update(uint32_t nowMs);

  // Moves the oldest queued event into `event` and returns true, or returns
  // false and leaves `event` unchanged if the queue is empty. Drain the queue
  // every loop: when it is full, new events are dropped (droppedEventCount()).
  bool popEvent(EncoderEvent& event);

  // Current debounced button state (true = pressed). False before begin().
  bool buttonPressed() const;

  // Net detents since begin(), saturating at INT32_MIN / INT32_MAX. Updated
  // even when the Rotation event could not be queued.
  int32_t position() const;

  // Events dropped because the queue was full, since construction; saturates
  // at UINT32_MAX. Not reset by begin().
  uint32_t droppedEventCount() const;

  // Read-only: the raw (undebounced) button level that the latest update()
  // sampled (true = pressed). False before begin(). Changes nothing;
  // debouncing and events are unaffected. Only sampled levels are known: a
  // press and release entirely between two update() calls is not seen.
  bool buttonRawPressed() const;

 private:
  static void handleEdge();  // interrupt handler for CLK and DT edges
  void deactivate();         // stop the handler from using this object
  void pushEvent(EncoderEventType type, int32_t delta, uint32_t timestampMs);
  void detachInterrupts();

  // Shared with the interrupt handler; every access is inside the spinlock in
  // EncoderManager.cpp.
  QuadratureDecoder decoder_;

  // Main-loop state.
  bool initialized_;
  bool interruptsAttached_;
  int32_t position_;
  bool buttonStable_;           // debounced level: true = pressed
  bool buttonRaw_;              // last raw level: true = pressed
  uint32_t buttonRawChangeMs_;  // update() time of the last raw change
  bool buttonEventsArmed_;      // false while a press held since begin() lasts

  // Event queue: fixed FIFO ring, main loop only.
  EncoderEvent queue_[kEventQueueCapacity];
  size_t queueHead_;   // index of the oldest event, < kEventQueueCapacity
  size_t queueCount_;  // number of queued events, <= kEventQueueCapacity
  uint32_t droppedEvents_;
};

}  // namespace visionx
// END OF FILE: lib/EncoderManager/EncoderManager.h

// ================================================================================================
// FILE: lib/TouchManager/TouchEdgeRing.h
// ================================================================================================
// VisionX V1 - Module 4: TouchEdgeRing.
//
// A lock-free single-producer / single-consumer ring of timestamped touch
// edges. On the ESP32 the producer is GpioTouchInput's GPIO interrupt handler
// (one entry per CHANGE interrupt: the level it read and the millis() time)
// and the consumer is TouchManager::update() in the main loop.
//
//   producer (interrupt)           consumer (main loop)
//   push(level, ms)   -- slots --> pop(level, ms)
//   owns tail_, overflows_         owns head_; discardAll()
//
// head_ and tail_ are free-running counters (index = counter & mask): the
// ring holds tail_ - head_ entries. Each side writes only its own counter and
// reads the other's with acquire ordering; a slot is published by the
// release store of tail_ after it is written, and released for reuse by the
// release store of head_ after it is read. No lock, no interrupt masking, no
// heap. A full ring drops the new edge and counts it in overflows(): the
// consumer then knows that the log no longer describes everything that
// happened (TouchManager resynchronizes and the waiting tap sequence is
// cancelled).
//
// push() is forced inline so that an IRAM_ATTR interrupt handler that calls
// it keeps all of its code in IRAM. The std::atomic loads and stores of a
// 32-bit value are single aligned load/store instructions (plus barriers) on
// the ESP32-S3 and on the host: no library call.
//
// Pure C++11 (std::atomic), host-testable. Capacity: a power of two
// (config::kTouchEdgeRing on the device).

#include <stddef.h>
#include <stdint.h>

#include <atomic>

namespace visionx {

template <uint32_t Capacity>
class TouchEdgeRing {
  static_assert(Capacity >= 2 && Capacity <= 0x80000000u && (Capacity & (Capacity - 1)) == 0,
                "TouchEdgeRing capacity must be a power of two");

 public:
  static constexpr uint32_t kCapacity = Capacity;

  TouchEdgeRing() : head_(0), tail_(0), overflows_(0) {
    for (uint32_t i = 0; i < Capacity; ++i) {
      slots_[i].timestampMs = 0;
      slots_[i].levelHigh = false;
    }
  }

  TouchEdgeRing(const TouchEdgeRing&) = delete;
  TouchEdgeRing& operator=(const TouchEdgeRing&) = delete;

  // ---- producer only (the interrupt handler) ----
  // Appends one edge. False (and overflows() + 1, saturating) when full.
  inline __attribute__((always_inline)) bool push(bool levelHigh, uint32_t timestampMs) {
    const uint32_t tail = tail_.load(std::memory_order_relaxed);
    const uint32_t head = head_.load(std::memory_order_acquire);
    if (tail - head >= Capacity) {
      const uint32_t n = overflows_.load(std::memory_order_relaxed);
      if (n != UINT32_MAX) {
        overflows_.store(n + 1, std::memory_order_release);
      }
      return false;
    }
    Slot& slot = slots_[tail & (Capacity - 1)];
    slot.timestampMs = timestampMs;
    slot.levelHigh = levelHigh;
    tail_.store(tail + 1, std::memory_order_release);
    return true;
  }

  // ---- consumer only (the main loop) ----
  // Moves the oldest edge into levelHigh / timestampMs and returns true, or
  // returns false (arguments unchanged) when the ring is empty.
  bool pop(bool& levelHigh, uint32_t& timestampMs) {
    const uint32_t head = head_.load(std::memory_order_relaxed);
    const uint32_t tail = tail_.load(std::memory_order_acquire);
    if (head == tail) {
      return false;
    }
    const Slot& slot = slots_[head & (Capacity - 1)];
    levelHigh = slot.levelHigh;
    timestampMs = slot.timestampMs;
    head_.store(head + 1, std::memory_order_release);
    return true;
  }

  // Drops every edge recorded so far (the consumer's head jumps to the
  // producer's tail). Edges pushed afterwards are kept.
  void discardAll() {
    head_.store(tail_.load(std::memory_order_acquire), std::memory_order_release);
  }

  // ---- either side ----
  uint32_t size() const {
    return tail_.load(std::memory_order_acquire) - head_.load(std::memory_order_acquire);
  }
  // Edges dropped because the ring was full, since construction (saturating).
  uint32_t overflows() const { return overflows_.load(std::memory_order_acquire); }

 private:
  struct Slot {
    uint32_t timestampMs;
    bool levelHigh;
  };

  std::atomic<uint32_t> head_;       // written by the consumer only
  std::atomic<uint32_t> tail_;       // written by the producer only
  std::atomic<uint32_t> overflows_;  // written by the producer only
  Slot slots_[Capacity];
};

template <uint32_t Capacity>
constexpr uint32_t TouchEdgeRing<Capacity>::kCapacity;

}  // namespace visionx
// END OF FILE: lib/TouchManager/TouchEdgeRing.h

// ================================================================================================
// FILE: lib/TouchManager/TouchInput.h
// ================================================================================================
// VisionX V1 - Module 4: raw input boundary for TouchManager.
//
// TouchManager contains no hardware access; it reads the sensor through this
// interface. GpioTouchInput implements it on the ESP32; a host test can supply
// a fake.

#include <stdint.h>

namespace visionx {

class ITouchInput {
 public:
  // Prepares the input (pin mode; on the ESP32 also the edge interrupt).
  // Returns false if it cannot be used.
  virtual bool configure() = 0;
  // Current electrical level of the sensor output: true = HIGH. Must be
  // non-blocking and must not depend on polarity; TouchManager applies it.
  virtual bool readLevelHigh() = 0;

  // Optional edge log: level changes recorded with their own time (by an
  // interrupt on the ESP32), oldest first, so that a press and a release that
  // happen while the main loop is blocked are still timed correctly. Moves
  // the oldest recorded edge into levelHigh / timestampMs (same millisecond
  // clock as TouchManager::update()) and returns true, or returns false when
  // none is recorded. An entry may repeat the previous level (TouchManager
  // ignores it). Inputs without an edge log keep this default; TouchManager
  // then relies on sampling alone.
  virtual bool popEdge(bool& levelHigh, uint32_t& timestampMs) {
    (void)levelHigh;
    (void)timestampMs;
    return false;
  }
  // Edges lost because the log was full, since start (saturating). A change
  // means the edge log no longer describes everything that happened.
  virtual uint32_t edgeOverflows() const { return 0; }

 protected:
  ~ITouchInput() {}
};

}  // namespace visionx
// END OF FILE: lib/TouchManager/TouchInput.h

// ================================================================================================
// FILE: lib/TouchManager/GpioTouchInput.h
// ================================================================================================
// VisionX V1 - Module 4: ESP32 GPIO implementation of ITouchInput.
//
// Reads the TTP223 SIG output on config::kTouchSignal. A CHANGE interrupt
// (IRAM_ATTR handler) logs every level change with its millis() time in a
// lock-free TouchEdgeRing of config::kTouchEdgeRing entries; TouchManager
// replays that log every loop, so taps are timed correctly even while the
// main loop is blocked. readLevelHigh() stays available as the polled
// fallback. The definitions in GpioTouchInput.cpp are built for the ESP32
// target only; on the host this class is declared but not defined (use a
// fake ITouchInput there).
//
// One instance per device (one touch pin): the interrupt handler writes a
// single static ring, never an object, so no handler can reach a destroyed
// object. configure() detaches before it reconfigures and attaches once; the
// destructor detaches.


namespace visionx {

class GpioTouchInput : public ITouchInput {
 public:
  GpioTouchInput();
  ~GpioTouchInput();

  GpioTouchInput(const GpioTouchInput&) = delete;
  GpioTouchInput& operator=(const GpioTouchInput&) = delete;

  // Detaches the edge interrupt if attached; sets the pin to INPUT with a
  // weak pull towards the released level (pull-down for active-high,
  // pull-up for active-low), so a disconnected sensor reads as released;
  // drops every logged edge; attaches the CHANGE interrupt. The TTP223
  // drives its output push-pull, which overrides the pull. Always returns
  // true; a digital input cannot be probed for a connected sensor.
  bool configure() override;
  bool readLevelHigh() override;
  bool popEdge(bool& levelHigh, uint32_t& timestampMs) override;
  uint32_t edgeOverflows() const override;

 private:
  bool attached_;
};

}  // namespace visionx
// END OF FILE: lib/TouchManager/GpioTouchInput.h

// ================================================================================================
// FILE: lib/TouchManager/TouchManager.h
// ================================================================================================
// VisionX V1 - Module 4: TouchManager.
//
// Turns the TTP223 touch sensor output into a stable touched/released state and
// a queue of TouchDown / TouchUp events. Gestures (taps, 1 s hold) are
// TouchGesture's job (Module 5), which consumes this interface.
//
//   TTP223 SIG -> ITouchInput (GpioTouchInput on the ESP32: edge interrupt
//              -> TouchEdgeRing) -> TouchManager -> isTouched(), popEvent()
//              -> TouchGesture
//
// update() first replays the input's edge log (level changes timestamped by
// the interrupt), debouncing from those timestamps, then samples the level
// once as a fallback and safety net (inputs without a log, an edge the log
// missed). So a stalled main loop no longer stretches taps or gaps. If the log
// overflowed, the logged edges are discarded and the state resynchronizes to
// the sampled level without an event (counted in edgeOverflows, which makes
// TouchGesture cancel a waiting tap sequence). No delay, no heap, no Serial
// output. Pure C++11 with no Arduino dependency, so it can be tested on the
// host with a fake ITouchInput. Call every method from the main loop.

#include <stddef.h>
#include <stdint.h>


namespace visionx {

enum class TouchEventType : uint8_t {
  TouchDown,  // stable transition to touched
  TouchUp,    // stable transition to released
};

struct TouchEvent {
  TouchEventType type;
  // When the new level began: its edge time from the input's edge log, else
  // the nowMs of the update() that first sampled it (never later than that
  // update's nowMs). The event is queued only once that level has stayed
  // unchanged for the stability time.
  uint32_t timestampMs;
};

enum class TouchState : uint8_t {
  NotInitialized,  // begin() not called yet
  Ready,           // input configured; update() samples it
  InitFailed,      // the last begin() failed; update() does nothing
};

enum class TouchError : uint8_t {
  None,
  NoInput,                // constructed without an ITouchInput
  InputConfigFailed,      // ITouchInput::configure() returned false
  UnsupportedOutputMode,  // config says the sensor is in toggle mode
  InvalidConfiguration,   // out-of-range polarity or mode value in config.h
};

struct TouchStatus {
  TouchState state;
  TouchError lastError;  // cause of the last failed begin(); None after a success
  // True while config.h leaves the value Unverified and the module's
  // provisional default (TTP223 factory setting) is in use.
  bool polarityProvisional;
  bool outputModeProvisional;
  uint32_t droppedEvents;     // events dropped because the queue was full
  uint32_t rejectedGlitches;  // level changes that reverted before becoming stable
  // Times the input's edge log was found to have overflowed (edges lost). Each
  // time, the logged edges were discarded and the state resynchronized to the
  // sampled level without an event; TouchGesture cancels a waiting tap
  // sequence when this grows.
  uint32_t edgeOverflows;
  uint32_t edgesReplayed;  // logged edges processed (diagnostics; saturating)
};

class TouchManager {
 public:
  // Large enough for every event one update() can produce from a full edge
  // log (one per logged edge, plus one from the sample), so a full log never
  // overflows the queue while TouchGesture drains it every loop.
  static constexpr size_t kEventQueueCapacity = config::kTouchEdgeRing + 2;
  // Logged edges processed per update() at most (the log's capacity).
  static constexpr uint32_t kMaxEdgesPerUpdate = config::kTouchEdgeRing;
  // Default stability time: a new level must stay unchanged this long before it
  // is accepted. A software starting value, not a measured property.
  static constexpr uint32_t kDefaultStableMs = 20;

  // `input` may be null (begin() then fails with NoInput). It is not owned and
  // must outlive this object. stableMs = 0 accepts a new level in the update()
  // that first sees it.
  explicit TouchManager(ITouchInput* input, uint32_t stableMs = kDefaultStableMs);

  // (Re)initializes: resolves polarity and output mode from config.h,
  // configures the input, takes the current level as the stable state without
  // an event, and empties the queue. Returns None on success, otherwise the
  // cause (also in status().lastError); after a failure the state is
  // InitFailed and update() does nothing. May be called again at any time.
  // Edges logged before the call are discarded. The counters are kept.
  TouchError begin();

  // Replays the input's logged edges (oldest first, each at its own time,
  // at most kMaxEdgesPerUpdate), then samples the input once; whenever a new
  // level has been stable for the stability time, updates isTouched() and
  // queues one event. After an edge-log overflow it resynchronizes instead
  // (see the file comment). Does nothing unless the state is Ready. Never
  // blocks.
  void update(uint32_t nowMs);

  // Current stable state (true = touched). False unless Ready.
  bool isTouched() const;

  // Moves the oldest event into `event` and returns true, or returns false and
  // leaves `event` unchanged if the queue is empty. Drain it every loop: when
  // it is full, new events are dropped.
  bool popEvent(TouchEvent& event);

  TouchStatus status() const;

 private:
  void pushEvent(TouchEventType type, uint32_t timestampMs);
  // A logged edge: the level `touched` began at time t (clamped into
  // [time of the pending change, nowMs]).
  void observeEdge(bool touched, uint32_t t, uint32_t nowMs);
  // The raw level changed to `touched` at time t.
  void applyChange(bool touched, uint32_t t);
  // Accepts a pending change that has stayed unchanged until time t.
  void settle(uint32_t t);
  // After an edge-log overflow: drop the log, take the sampled level as the
  // stable state without an event.
  void resynchronize();
  void discardEdges();

  ITouchInput* input_;
  uint32_t stableMs_;

  TouchState state_;
  TouchError lastError_;
  bool activeHigh_;  // resolved polarity: true = HIGH means touched
  bool polarityProvisional_;
  bool outputModeProvisional_;

  bool stableTouched_;    // accepted state
  bool rawTouched_;       // last sampled state
  bool changePending_;    // rawTouched_ differs from stableTouched_
  uint32_t rawChangeMs_;  // update() time at which rawTouched_ was first seen
  bool eventsArmed_;      // false while a touch held since begin() lasts

  TouchEvent queue_[kEventQueueCapacity];
  size_t queueHead_;   // index of the oldest event, < kEventQueueCapacity
  size_t queueCount_;  // number of queued events, <= kEventQueueCapacity
  uint32_t droppedEvents_;
  uint32_t rejectedGlitches_;
  uint32_t edgeOverflows_;
  uint32_t edgesReplayed_;
  uint32_t lastInputOverflows_;  // the input's overflow count at the last check
};

}  // namespace visionx
// END OF FILE: lib/TouchManager/TouchManager.h

// ================================================================================================
// FILE: lib/TouchGesture/TouchGesture.h
// ================================================================================================
// VisionX V1 - Module 5: TouchGesture.
//
// Turns TouchManager's TouchDown / TouchUp events into the touch gestures of
// the V1 control scheme:
//
//   Tap             one short press (at most maxTapMs) not followed by another
//   DoubleTap       two short presses, each starting within tapGapMs of the
//                   previous release
//   TripleTap       three such presses
//   LongPress       one press held for longPressMs, reported once, while held
//   IncompleteHold  released after maxTapMs but before longPressMs
//
// A tap sequence is reported only after the gap following its last tap has
// passed with no new press, so a Tap or DoubleTap is never reported while it
// could still grow: a triple tap can never also produce a DoubleTap. Four or
// more taps are discarded whole (counted, no gesture). Any press longer than
// a tap ends a sequence without reporting it: a LongPress or IncompleteHold
// CANCELS the waiting taps (tap, tap, hold = LongPress only). A LongPress is
// reported once per press; another one needs a release first. A press or
// release lost upstream (TouchManager's queue full, or its edge log
// overflowed: TouchStatus droppedEvents / edgeOverflows grew) abandons the
// press in progress and cancels a waiting sequence, so a damaged sequence
// never becomes a command (never a photo).
//
// What the gestures do is the controller's decision (README): in V1 a
// DoubleTap takes a photo, a LongPress starts / stops a video, and Tap,
// TripleTap and IncompleteHold carry no command.
//
// No hardware access: it only uses TouchManager's public interface
// (popEvent(), isTouched(), status()). Pure C++11, no heap, no delay, no
// Serial output; host-testable with a TouchManager driven by a fake input.
// All timing is wrap-safe (differences of millis() values).
//
// Main-loop order: touch.update(now); gesture.update(now); then drain
// gesture.popEvent(). TouchGesture is the only consumer of TouchManager's
// event queue.

#include <stddef.h>
#include <stdint.h>


namespace visionx {

enum class GestureType : uint8_t {
  Tap,             // one short press, not followed by another within the gap
  DoubleTap,       // two short presses in sequence
  TripleTap,       // three short presses in sequence
  LongPress,       // one press held for at least longPressMs (reported once per press)
  IncompleteHold,  // released after maxTapMs but before longPressMs: no command
};

struct GestureEvent {
  GestureType type;
  // Tap / DoubleTap / TripleTap: release time of the last tap.
  // IncompleteHold: its release time. LongPress: press start + longPressMs
  // (the threshold crossing). All derived from TouchEvent timestamps, not from
  // when update() ran.
  uint32_t timestampMs;
};

// All values in milliseconds. Software starting values (config.h), not
// measured on the hardware.
struct GestureTiming {
  uint32_t maxTapMs;     // a tap's press lasts at most this long
  uint32_t tapGapMs;     // max time from one tap's release to the next tap's press
  uint32_t longPressMs;  // a press held this long is a LongPress (> maxTapMs)
  // Extra wait before deciding from the current time alone (long press while
  // held, end of the multi-tap wait), so that a touch change still inside
  // TouchManager's stability window is processed first. Must be at least
  // TouchManager's stability time; begin() enforces kMinSettleMs (the default
  // stability time) but cannot see a custom one.
  uint32_t settleMs;
};

enum class GestureState : uint8_t {
  NotInitialized,  // begin() not called yet
  Ready,           // recognizing
  InitFailed,      // the last begin() failed; update() does nothing
};

enum class GestureError : uint8_t {
  None,
  NoTouchManager,  // constructed with a null TouchManager
  InvalidTiming,   // timing values out of range (see begin())
};

struct GestureStatus {
  GestureState state;
  GestureError lastError;  // cause of the last failed begin(); None after a success
  uint32_t droppedEvents;  // gestures dropped because the queue was full
  // TouchDown during a press, TouchUp without a press, or a press whose TouchUp
  // was lost upstream (released, but no TouchUp arrived).
  uint32_t ignoredTouchEvents;
  // Tap sequences of more than kMaxTaps taps: discarded whole, no gesture.
  uint32_t discardedSequences;
  // Tap sequences ended by a longer press or a lost touch event: no gesture.
  uint32_t cancelledSequences;
  // Times TouchManager reported lost events or an edge-log overflow (its
  // droppedEvents / edgeOverflows grew): the press in progress was abandoned
  // and a waiting sequence cancelled.
  uint32_t touchDiscontinuities;
};

class TouchGesture {
 public:
  static constexpr size_t kEventQueueCapacity = 8;
  static constexpr uint32_t kDefaultMaxTapMs = 250;
  static constexpr uint32_t kDefaultTapGapMs = 300;
  static constexpr uint32_t kDefaultLongPressMs = 1000;
  // Longest tap sequence that is a gesture (TripleTap); a longer one is discarded.
  static constexpr uint8_t kMaxTaps = 3;
  static constexpr uint32_t kDefaultSettleMs = TouchManager::kDefaultStableMs;
  // Smallest settleMs begin() accepts: TouchManager's default stability time.
  static constexpr uint32_t kMinSettleMs = TouchManager::kDefaultStableMs;
  // Upper bound for every timing value; keeps all sums far below the uint32_t
  // half range used by the wrap-safe comparisons.
  static constexpr uint32_t kMaxTimingMs = 60000;

  static GestureTiming defaultTiming();

  // `touch` may be null (begin() then fails with NoTouchManager). Not owned;
  // it must outlive this object. The timing is copied.
  explicit TouchGesture(TouchManager* touch, const GestureTiming& timing = defaultTiming());

  // Validates the timing (maxTapMs, tapGapMs and longPressMs in
  // 1..kMaxTimingMs; settleMs in kMinSettleMs..kMaxTimingMs; maxTapMs <
  // longPressMs) and clears every pending press, waiting tap and queued
  // gesture, and takes TouchManager's current loss counters as the baseline.
  // Does not touch the TouchManager or its queue; call it again whenever
  // TouchManager::begin() is called again.
  // Returns None and enters Ready, or returns the cause and enters
  // InitFailed. May be called again; the counters are kept.
  GestureError begin();

  // Consumes all queued TouchManager events in order, then applies the
  // time-based decisions for nowMs (same clock as TouchManager). Does nothing
  // unless Ready. While the TouchManager is not Ready, an unfinished press and
  // any waiting taps are abandoned and no touch events are read. Never blocks.
  void update(uint32_t nowMs);

  // Moves the oldest gesture into `event` and returns true, or returns false
  // and leaves `event` unchanged if none is queued.
  bool popEvent(GestureEvent& event);

  // Drops every queued gesture (the press in progress and any waiting taps are
  // kept and can still produce their gesture). Returns how many were dropped.
  size_t discardQueued();

  GestureStatus status() const;

  // True when no press is in progress and no tap sequence is waiting to be
  // decided: every touch seen so far has produced its gesture (if any).
  bool idle() const;

  // A press is in progress and has not (yet) become a LongPress.
  bool pressPending() const;

 private:
  void handleTouchEvent(const TouchEvent& event);
  void flushPendingTaps();   // report a finished tap sequence (Tap / DoubleTap / TripleTap)
  void cancelPendingTaps();  // end a tap sequence without a gesture
  // True (once) when TouchManager's droppedEvents or edgeOverflows changed.
  bool touchLossSeen();
  void pushEvent(GestureType type, uint32_t timestampMs);

  TouchManager* touch_;
  GestureTiming timing_;
  GestureState state_;
  GestureError lastError_;

  // Current press.
  bool pressActive_;        // a TouchDown was received and no TouchUp yet
  uint32_t pressStartMs_;   // its TouchDown timestamp
  bool longPressEmitted_;   // LongPress already emitted for this press

  // Completed short taps not yet reported: 0 = none; kMaxTaps + 1 = too many
  // (the sequence is discarded when it ends).
  uint8_t pendingTaps_;
  uint32_t lastTapUpMs_;  // release timestamp of the last of them

  GestureEvent queue_[kEventQueueCapacity];
  size_t queueHead_;   // index of the oldest gesture, < kEventQueueCapacity
  size_t queueCount_;  // number of queued gestures, <= kEventQueueCapacity
  uint32_t droppedEvents_;
  uint32_t ignoredTouchEvents_;
  uint32_t discardedSequences_;
  uint32_t cancelledSequences_;
  uint32_t touchDiscontinuities_;
  uint32_t seenTouchDropped_;    // TouchStatus::droppedEvents at the last check
  uint32_t seenEdgeOverflows_;   // TouchStatus::edgeOverflows at the last check
};

}  // namespace visionx
// END OF FILE: lib/TouchGesture/TouchGesture.h

// ================================================================================================
// FILE: lib/CameraManager/CameraManager.h
// ================================================================================================
// VisionX V1 - Module 6: CameraManager.
//
// Initializes the OV2640 through esp32-camera and captures JPEG frames. One
// frame at a time: captureJpeg() borrows a frame buffer from the driver,
// frame() gives read-only access to it, and releaseFrame() hands it back.
// The caller must finish reading or copying the data before releaseFrame().
//
// No image processing, storage, Wi-Fi or application logic; no Serial output,
// no extra heap (frames live in the driver's own PSRAM buffers). This header
// exposes no driver types. The implementation (CameraManager.cpp) is built for
// the ESP32 target only. Call every method from the main loop (one task).

#include <stddef.h>
#include <stdint.h>

namespace visionx {

enum class CameraState : uint8_t {
  NotInitialized,  // before begin(), or after end()
  Ready,           // driver initialized; captures possible
  InitFailed,      // the last begin() failed
  ModeError,       // driver running, but the last frame-size change failed: the
                   // size is unknown, no captures until setResolution() succeeds
};

enum class CameraError : uint8_t {
  None,
  NotReady,          // operation needs the Ready state
  PsramUnavailable,  // no PSRAM found; frame buffers are configured for PSRAM
  DriverInitFailed,  // esp_camera_init() failed (see status().lastDriverError)
  DriverDeinitFailed,  // esp_camera_deinit() failed; state is NotInitialized anyway
  FrameHeld,         // a frame is still held: release it first
  CaptureFailed,     // the driver returned no frame
  InvalidFrame,      // the driver returned a frame that is not a usable JPEG
  NoFrame,           // releaseFrame() without a held frame
  ResolutionFailed,  // the sensor refused the frame size
};

// Frame sizes this firmware uses. Photos are VGA; video uses QVGA so frames
// stay small (fewer bytes per frame on the card) inside the VGA buffer.
enum class CameraResolution : uint8_t { Vga, Qvga };

// Read-only view of the held frame. Valid only until releaseFrame(), end() or
// destruction; all fields are zero/null when no frame is held.
struct CameraFrame {
  const uint8_t* data;  // JPEG bytes, starting with the SOI marker FF D8
  size_t length;        // number of bytes at data
  uint16_t width;       // pixels
  uint16_t height;      // pixels
};

struct CameraStatus {
  CameraState state;
  CameraError lastError;    // result of the most recent begin/capture/release/end call
  int32_t lastDriverError;  // esp_err_t of the last failed driver init/deinit; 0 = none
  bool frameHeld;           // a frame is borrowed and not yet released
  uint16_t sensorPid;       // sensor product ID read after init (OV2640 = 0x26); 0 = unknown
  uint32_t captureFailures; // CaptureFailed + InvalidFrame results, saturating
};

class CameraManager {
 public:
  // Provisional starting settings, not validated on the device.
  static constexpr int kJpegQuality = 12;  // esp32-camera scale 0-63, lower = better
  static constexpr size_t kFrameBufferCount = 1;
  // Photo frame size (VGA, set in begin()); video switches to QVGA.
  static constexpr uint16_t kPhotoWidth = 640;
  static constexpr uint16_t kPhotoHeight = 480;

  // No hardware access.
  CameraManager();
  // Returns a frame that is still held (borrowed data becomes invalid) and
  // de-initializes the driver if this object initialized it.
  ~CameraManager();

  // One object owns the camera driver: no copies.
  CameraManager(const CameraManager&) = delete;
  CameraManager& operator=(const CameraManager&) = delete;

  // Checks for PSRAM, then initializes the driver: config.h camera pins and
  // XCLK, JPEG, VGA (640x480), quality kJpegQuality, kFrameBufferCount buffer
  // in PSRAM. Returns None and enters Ready, or the cause and enters
  // InitFailed. Already Ready: returns None and changes nothing. After a
  // failure it may be called again.
  CameraError begin();

  // Borrows the next frame from the driver. Only in Ready and with no frame
  // held (otherwise NotReady / FrameHeld, and the held frame stays valid).
  // Blocks inside the driver until a frame is available (bounded by the
  // driver's own timeout). On success, frame() describes it. A frame without
  // data, of zero length, not in JPEG format or not starting with FF D8 is
  // returned to the driver at once and reported as InvalidFrame.
  CameraError captureJpeg();

  bool hasFrame() const;
  CameraFrame frame() const;  // the held frame, or all zero/null

  // Returns the held frame to the driver; its data must not be used afterwards.
  CameraError releaseFrame();

  // De-initializes the driver. Refused with FrameHeld while a frame is held, so
  // borrowed data is never invalidated silently. Not Ready: returns None.
  CameraError end();

  // Changes the frame size at runtime (esp32-camera set_framesize). In Ready
  // or ModeError, with no frame held. Smaller than VGA only, so frames always
  // fit the buffer allocated at begin(). The next frame after a change can
  // still have the old size; callers check frame().width. A failure enters
  // ModeError (captureJpeg() then refuses); from ModeError the sensor is
  // always reprogrammed, and success returns to Ready.
  CameraError setResolution(CameraResolution resolution);
  CameraResolution resolution() const;

  CameraStatus status() const;

 private:
  CameraError finish(CameraError result);  // records lastError_, returns result

  CameraState state_;
  CameraError lastError_;
  int32_t lastDriverError_;
  uint16_t sensorPid_;
  uint32_t captureFailures_;
  void* heldFrame_;  // camera_fb_t* owned by the driver, or null
  CameraFrame frameView_;
  CameraResolution resolution_;
};

}  // namespace visionx
// END OF FILE: lib/CameraManager/CameraManager.h

// ================================================================================================
// FILE: lib/StorageManager/MediaIndex.h
// ================================================================================================
// VisionX V1 - media metadata on the card (pure C++11, host-tested).
//
// /sd/VISIONX/VXMETA/ holds what the API reports about each original but the
// file itself cannot: its CRC-32, its capture time and the boot that made it.
// StorageManager reads and writes the files; this header only formats,
// parses and decides.
//
//   CARD.ID    16 lowercase hex digits (+ "\n"): the card's identity, made
//              once from esp_random() and never rewritten.
//   MEDIA.IDX  append-only text, one line per completed file, written after
//              the file's verified rename:
//              1,<p|v>,<id>,<sizeBytes>,<crc32 hex8>,<crcOffset>,<capturedAtEpochMs or 0>,<bootId hex8>\n
//              The leading 1 is the line-format version. A line that does
//              not parse (a torn last line after a power loss, or any damage)
//              is ignored; so are lines of other versions.
//
// Media IDs are never reused on a card: the next ID of a kind is one above
// both the highest ID the index has recorded and the highest existing file
// (nextMediaId()). If MEDIA.IDX itself is deleted, only the files count.

#include <stddef.h>
#include <stdint.h>

namespace visionx {

enum class MediaKind : uint8_t { Photo, Video };

struct MediaIndexRecord {
  MediaKind kind;
  uint32_t id;            // 1..kMediaMaxId
  uint32_t sizeBytes;     // the file's size when it was recorded
  uint32_t crc32;         // over bytes [crcOffset, sizeBytes)
  uint32_t crcOffset;     // 0 for photos; the AVI header size for videos
  uint64_t capturedAtMs;  // Unix epoch ms; 0 = the clock was not valid
  uint32_t bootId;
};

constexpr uint32_t kMediaMaxId = 999999;
// The longest valid line is 72 bytes with its '\n' (20-digit time); longer
// lines are invalid.
constexpr size_t kMediaIndexLineMax = 80;

// Writes the record's line, '\n' included, NUL-terminated. Returns its length,
// or 0 if the record cannot be written (id outside 1..kMediaMaxId).
size_t formatMediaIndexLine(const MediaIndexRecord& record, char (&out)[kMediaIndexLineMax + 1]);

// Parses one line without its '\n'. Strict: version 1, kind p or v, decimal
// fields without sign, exactly 8 lowercase hex digits for crc32 and bootId,
// exactly eight fields, nothing else. False leaves `out` unspecified.
bool parseMediaIndexLine(const char* line, size_t length, MediaIndexRecord& out);

// Splits MEDIA.IDX, fed in pieces of any size, into lines and hands every
// valid record to the callback, in file order.
class MediaIndexParser {
 public:
  typedef void (*RecordFunction)(const MediaIndexRecord& record, void* context);

  MediaIndexParser(RecordFunction function, void* context);
  void feed(const uint8_t* data, size_t length);
  // End of the file. A last line without '\n' was torn by a power loss
  // during an append: it is ignored, and tornTail() is true so the next
  // append can start on a fresh line.
  void finish();

  uint32_t validLines() const { return valid_; }
  uint32_t invalidLines() const { return invalid_; }
  bool tornTail() const { return tornTail_; }

 private:
  void endLine();

  RecordFunction function_;
  void* context_;
  char line_[kMediaIndexLineMax + 1];
  size_t length_;
  bool overlong_;
  uint32_t valid_;
  uint32_t invalid_;
  bool tornTail_;
};

// Highest IDs recorded per kind (a MediaIndexParser callback target).
struct MediaHighWater {
  uint32_t photo;
  uint32_t video;
  static void note(const MediaIndexRecord& record, void* self);
};

// The next free ID of a kind: max(indexHighWater, highestFile) + 1.
// kMediaMaxId + 1 means the numbers are used up.
uint32_t nextMediaId(uint32_t indexHighWater, uint32_t highestFile);

// ---- CARD.ID ----
constexpr size_t kCardIdLength = 16;
// 16 lowercase hex digits of high:low.
void formatCardId(uint32_t high, uint32_t low, char (&out)[kCardIdLength + 1]);
// The content of CARD.ID: exactly 16 lowercase hex digits, optionally
// followed by one "\n". Anything else is invalid (out = "").
bool parseCardId(const char* data, size_t length, char (&out)[kCardIdLength + 1]);

// 8 lowercase hex digits (crc32, bootId).
void formatHex8(uint32_t value, char (&out)[9]);

}  // namespace visionx
// END OF FILE: lib/StorageManager/MediaIndex.h

// ================================================================================================
// FILE: lib/StorageManager/StorageManager.h
// ================================================================================================
// VisionX V1 - Module 8: StorageManager.
//
// Owns the microSD card in the XIAO ESP32-S3 Sense slot (SPI, config.h pins):
// mounts its FAT filesystem (never formats), keeps camera JPEGs in one
// directory (/sd/VISIONX), and offers bounded listing, metadata, deletion and
// capacity reporting.
//
// Saving: the caller's JPEG bytes (borrowed, e.g. CameraManager::frame().data,
// PSRAM is fine) are written to a temporary file, synced, closed, checked
// with stat() (regular file of the expected size) and only then renamed to
// the final name, which must not exist yet. A save that fails is never
// reported as saved.
//
// Protocol v2 metadata (firmware 1.5.0, MediaIndex.h): /sd/VISIONX/VXMETA/
// holds CARD.ID (the card's identity, made once) and MEDIA.IDX (one line per
// completed file, appended after its verified rename: size, CRC-32, capture
// time, bootId). Listings report those values when a line matches the
// file's id and size; files without a line (older firmware) report none.
// Nothing in VISIONX is ever rewritten or deleted for metadata, and the
// photo and video scans ignore the VXMETA directory. IDs are never reused
// on a card: the next ID is above both the files and the index's record.
//
// No camera, Wi-Fi, BLE, HTTP or phone logic; no Serial output; no tasks; no
// heap use by this module (the SD library allocates its own driver state).
// Every call performs storage I/O synchronously and may take time
// proportional to the data (and a directory scan where stated). This header
// exposes no Arduino or ESP-IDF types. The implementation (StorageManager.cpp)
// is built for the ESP32 target only. Not thread-safe: call every method from
// one task (the main loop).

#include <stddef.h>
#include <stdint.h>


namespace visionx {

enum class StorageState : uint8_t {
  NotMounted,   // before begin(), after end(), or after a failed begin()
  Ready,        // mounted, image directory present, sequence recovered
  MediaError,   // still mounted, but an operation reported a card/disk error; cached
                // capacity, count, sequence and last name are invalidated; call end() + begin()
};

enum class StorageResult : uint8_t {
  Ok,
  NotReady,           // the operation needs the Ready state
  InvalidArgument,    // null pointer, zero length, zero capacity
  NotJpeg,            // the data does not start with the JPEG SOI marker FF D8
  InvalidName,        // not a managed image name (IMG_nnnnnn.jpg, 000001-999999)
  NotFound,           // the managed image does not exist
  InsufficientSpace,  // not enough free space (checked up front, or the write came up short)
  SequenceExhausted,  // no free image number left (999999 reached)
  BusInitFailed,      // the SPI bus could not be started
  InUse,              // the SD library is already mounted by other code
  MountFailed,        // no card, card not responding, or no mountable FAT filesystem
  DirectoryError,     // the image directory could not be created, opened or read
  MediaError,         // the card reported an I/O error (EIO/ENODEV); state MediaError
  VerifyFailed,       // the written temporary file is not a regular file of the expected size
  IoError,            // another filesystem error (see status().lastErrno)
  LimitReached,       // a video reached kMaxVideoFrames or kMaxVideoBytes (the frame is not added)
};

enum class StorageCardType : uint8_t {
  None,     // not mounted
  Mmc,
  Sd,       // SDSC
  Sdhc,     // SDHC / SDXC
  Unknown,
};

// Integrity and capture time of one file, from MEDIA.IDX (or computed while
// it was written). crcKnown = false: no index line matches the file (older
// firmware, or an index that could not be written or read).
struct StorageMediaMeta {
  bool crcKnown;
  uint32_t crc32;         // CRC-32 (zlib) of bytes [crcOffset, end of file)
  uint32_t crcOffset;     // 0 for photos; StorageManager::kVideoCrcOffset for videos
  uint64_t capturedAtMs;  // Unix epoch ms; 0 = unknown (the clock was not valid)
};

// One managed image. name is NUL-terminated.
struct StorageImageInfo {
  char name[16];      // "IMG_000001.jpg"
  uint32_t sequence;  // 1..999999
  uint32_t sizeBytes;
  StorageMediaMeta meta;  // filled by the listings and saveJpeg(); zero elsewhere
};

// One finished video (MJPEG in AVI). Metadata from the file's own header.
struct StorageVideoInfo {
  char name[16];      // "VID_000001.avi"
  uint32_t sequence;  // 1..999999 (separate numbering from photos)
  uint32_t sizeBytes;
  uint16_t width;
  uint16_t height;
  uint32_t frames;
  uint32_t durationMs;
  StorageMediaMeta meta;  // filled by the listings and finishVideo()
};

struct StorageStatus {
  StorageState state;
  StorageCardType cardType;
  StorageResult lastResult;     // result of the most recent public operation
  int32_t lastErrno;            // errno behind the last failed filesystem call; 0 = none
  bool capacityKnown;           // totalBytes / freeBytes valid (filesystem figures, cluster-rounded)
  uint64_t totalBytes;          // 0 when !capacityKnown
  uint64_t freeBytes;           // 0 when !capacityKnown
  bool imageCountKnown;         // imageCount valid (scanned at begin(), kept by save/delete)
  uint32_t imageCount;          // managed images in the directory
  uint32_t nextSequence;        // number the next save will try first; 0 when not Ready
  char lastSavedName[16];       // "" until a save succeeded in this mount
  uint32_t tempCleanupFailures; // temporary files that could not be removed (saturating)
  bool videoCountKnown;
  uint32_t videoCount;          // finished videos in the directory
  bool recording;               // a video file is open (beginVideo() .. finish/abort)
  uint32_t recordingFrames;     // frames written to it so far
  // Protocol v2 metadata (VXMETA). cardId is "" unless cardIdKnown.
  bool metadataReady;           // VXMETA usable: index lines are written and read
  bool cardIdKnown;
  char cardId[kCardIdLength + 1];
  uint32_t metadataErrors;      // failed CARD.ID / MEDIA.IDX reads or writes (saturating)
  uint32_t indexInvalidLines;   // MEDIA.IDX lines ignored at the last mount (torn or damaged)
};

class StorageManager {
 public:
  static constexpr uint32_t kMaxSequence = 999999;
  static constexpr size_t kImageNameLength = 14;  // "IMG_000001.jpg"
  static constexpr uint8_t kMaxOpenFiles = 4;     // VFS file slots requested from the SD library
  static constexpr uint32_t kMaxVideoFrames = 300;            // index kept in RAM: 2.4 KB
  static constexpr uint32_t kMaxVideoBytes = 32u * 1024 * 1024;  // per file
  static constexpr uint64_t kMinFreeForVideo = 4ull * 1024 * 1024;
  // A video's CRC covers the frames and the idx1 index: every byte after the
  // AVI header, which is rewritten when the recording stops (kAviHeaderSize,
  // checked in StorageManager.cpp).
  static constexpr uint32_t kVideoCrcOffset = 224;

  // No hardware access.
  StorageManager();
  // Unmounts if this object mounted the card.
  ~StorageManager();

  // One object owns the card: no copies.
  StorageManager(const StorageManager&) = delete;
  StorageManager& operator=(const StorageManager&) = delete;

  // Starts the SPI bus on the config.h pins, mounts the card at /sd without
  // ever formatting it, creates /sd/VISIONX if missing, scans it once to
  // recover the next image number and the image count (and removes stale
  // temporary files), and reads the capacity. Ok: state Ready. Ready already:
  // Ok, nothing repeated. MediaError: remounts. On failure everything this
  // call set up is released again (state NotMounted).
  StorageResult begin();

  // Unmounts and releases the SPI bus if this object mounted them. Safe to
  // call repeatedly. The SD library reports no unmount result.
  StorageResult end();

  bool isReady() const;  // state == Ready: saving, listing and deleting are possible

  // The bootId written into MEDIA.IDX lines (main.cpp's per-boot random value).
  void setBootId(uint32_t bootId);

  // Saves a JPEG as the next IMG_nnnnnn.jpg. data/length are borrowed and only
  // read during the call (never retained, freed or modified). data must start
  // with FF D8. On Ok, *saved (if not null) describes the new file; on any
  // error no new image exists and *saved is untouched. The CRC-32 is computed
  // from `data` before the write (no read-back); after the rename one
  // MEDIA.IDX line records it with capturedAtMs (Unix epoch ms, 0 = unknown).
  // A failed index append does not fail the save (counted in metadataErrors).
  StorageResult saveJpeg(const uint8_t* data, size_t length, StorageImageInfo* saved,
                         uint64_t capturedAtMs);

  // Fills entries[0..count) with the managed images whose sequence is greater
  // than afterSequence, in ascending sequence order, at most capacity of
  // them. more = further images follow (pass the last entry's sequence as
  // afterSequence for the next page). Scans the directory once per call.
  StorageResult listImages(uint32_t afterSequence, StorageImageInfo* entries, size_t capacity,
                           size_t& count, bool& more);

  // Newest first: the managed images whose sequence is below beforeSequence
  // (0 = no upper limit), in descending sequence order, at most capacity of
  // them. more = older images follow (pass the last entry's sequence as
  // beforeSequence for the next page). Scans the directory once per call.
  StorageResult listImagesBefore(uint32_t beforeSequence, StorageImageInfo* entries,
                                 size_t capacity, size_t& count, bool& more);

  // Reads up to `capacity` bytes of image `sequence` (IMG_nnnnnn.jpg) from
  // byte `offset` into `buffer`. bytesRead = 0 at the end of the file.
  // fileSize is the size of the file now, so a reader can notice a file that
  // changed between two chunks. Opens and closes the file in every call (no
  // handle is kept between calls). InvalidName: sequence out of range;
  // InvalidArgument: null buffer, zero capacity, or offset beyond the end.
  StorageResult readImageChunk(uint32_t sequence, uint32_t offset, uint8_t* buffer,
                               size_t capacity, size_t& bytesRead, uint32_t& fileSize);

  // ---- Video (MJPEG in AVI, see lib/VideoFormat) ----
  // One recording at a time, written incrementally: a temporary
  // VID_nnnnnn.tmp gets a placeholder header, then one chunk per frame;
  // finishVideo() appends the index, rewrites the header with the real
  // values, syncs, closes, checks the size and only then renames it to
  // VID_nnnnnn.avi (never replacing a file). A recording that fails, is
  // aborted or is cut by a reset never appears as a video (stale .tmp files
  // are removed at the next mount). Needs kMinFreeForVideo free space.
  // capturedAtMs: the recording's start (Unix epoch ms, 0 = unknown). The
  // CRC-32 of everything after the header is computed as the bytes are written.
  StorageResult beginVideo(uint16_t width, uint16_t height, uint64_t capturedAtMs);
  // Appends one JPEG frame (borrowed during the call). LimitReached: the
  // file is full; finish it. Any other error aborts the recording.
  StorageResult appendVideoFrame(const uint8_t* jpeg, size_t length);
  // Finalizes. durationMs is the real recording time (sets the frame rate).
  // No frame written: InvalidArgument and the temporary file is removed.
  StorageResult finishVideo(uint32_t durationMs, StorageVideoInfo* saved);
  void abortVideo();  // removes the temporary file; safe to call anytime
  bool recording() const;

  // Videos newest first, like listImagesBefore(); metadata read from each
  // file's header (InvalidName entries with an unreadable header are skipped).
  StorageResult listVideosBefore(uint32_t beforeSequence, StorageVideoInfo* entries,
                                 size_t capacity, size_t& count, bool& more);
  // Oldest first: the videos whose sequence is above afterSequence, like
  // listImages() (protocol v2 "after" paging).
  StorageResult listVideosAfter(uint32_t afterSequence, StorageVideoInfo* entries,
                                size_t capacity, size_t& count, bool& more);
  // Like readImageChunk(), for VID_nnnnnn.avi.
  StorageResult readVideoChunk(uint32_t sequence, uint32_t offset, uint8_t* buffer,
                               size_t capacity, size_t& bytesRead, uint32_t& fileSize);

  // Metadata of one managed image by name; NotFound if it does not exist.
  StorageResult getImageInfo(const char* name, StorageImageInfo& info);

  // Deletes one managed image by name; NotFound if it does not exist.
  StorageResult deleteImage(const char* name);

  StorageStatus status() const;

 private:
  StorageResult finish(StorageResult result);  // records lastResult_, returns result
  StorageResult failWithErrno(int err);        // maps errno, records it, may enter MediaError
  StorageResult scanDirectory();
  void refreshCapacity();
  void unmount();
  void clearMountState();
  void invalidateMountData();
  void enterMediaError();
  StorageResult writeTempFile(const char* tempPath, const uint8_t* data, size_t length);
  int removeTemp(const char* tempPath);
  StorageResult collectNewest(const char* prefix, const char* ext, uint32_t beforeSequence,
                              uint32_t* sequences, size_t capacity, size_t& count, bool& more);
  StorageResult collectOldest(const char* prefix, const char* ext, uint32_t afterSequence,
                              uint32_t* sequences, size_t capacity, size_t& count, bool& more);
  StorageResult describeVideos(const uint32_t* sequences, size_t filled, StorageVideoInfo* entries,
                               size_t& count);
  // VXMETA: directory, CARD.ID, MEDIA.IDX high-water marks (begin()).
  StorageResult openMetadata(uint32_t& photoHighWater, uint32_t& videoHighWater);
  void loadCardId();
  void appendIndex(const MediaIndexRecord& record);
  // Fills metas[i] for ids[i] / sizes[i] from MEDIA.IDX (one pass).
  void lookupMeta(MediaKind kind, const uint32_t* ids, const uint32_t* sizes,
                  StorageMediaMeta* const* metas, size_t count);
  StorageResult readMediaChunk(const char* prefix, const char* ext, uint32_t sequence,
                               uint32_t offset, uint8_t* buffer, size_t capacity,
                               size_t& bytesRead, uint32_t& fileSize);
  StorageResult writeAll(int fd, const uint8_t* data, size_t length);
  StorageResult failVideo(StorageResult result);
  void closeVideoFile();

  StorageState state_;
  StorageCardType cardType_;
  StorageResult lastResult_;
  int32_t lastErrno_;
  bool mounted_;        // this object mounted SD (and started the bus)
  bool capacityKnown_;
  uint64_t totalBytes_;
  uint64_t freeBytes_;
  bool imageCountKnown_;
  uint32_t imageCount_;
  uint32_t nextSequence_;
  char lastSavedName_[16];
  uint32_t tempCleanupFailures_;

  // Videos.
  bool videoCountKnown_;
  uint32_t videoCount_;
  uint32_t nextVideoSequence_;
  int videoFd_;              // open temporary file, or -1
  uint32_t videoSequence_;   // its number
  uint16_t videoWidth_;
  uint16_t videoHeight_;
  uint32_t videoFrames_;
  uint32_t videoMoviBytes_;
  uint32_t videoMaxFrame_;
  uint32_t videoIndex_[kMaxVideoFrames][2];  // offset from 'movi', length
  uint32_t videoCrc_;            // running CRC-32 state of bytes after the header
  uint64_t videoCapturedAtMs_;

  // Protocol v2 metadata.
  uint32_t bootId_;
  bool metadataReady_;
  bool cardIdKnown_;
  char cardId_[kCardIdLength + 1];
  bool indexNeedsNewline_;       // MEDIA.IDX ends in a torn line: start the next on a new one
  uint32_t metadataErrors_;
  uint32_t indexInvalidLines_;
};

}  // namespace visionx
// END OF FILE: lib/StorageManager/StorageManager.h

// ================================================================================================
// FILE: lib/CommunicationManager/CommProtocol.h
// ================================================================================================
// VisionX V1 - Module 9: VisionX frame protocol, version 1 (proposed).
//
// Pure C++11, no Arduino or ESP-IDF headers: the codec is independent of the
// radio that will carry it. Frame layout (all multi-byte fields big-endian):
//
//   offset size field
//    0     2    magic          'V' 'X' (0x56 0x58)
//    2     1    version        1
//    3     1    type           message type, 1-255 (0 is invalid); meaning defined by the
//                              caller (PhoneLink), not by this layer
//    4     2    transferId     1-65535 (0 is invalid); same for every chunk of one message
//    6     2    chunkIndex     0 .. chunkCount-1
//    8     2    chunkCount     1-65535
//   10     4    totalLength    message length in bytes (all chunks together)
//   14     2    payloadLength  bytes of payload in this frame
//   16     4    crc32          CRC-32 (IEEE 802.3) over bytes 0-15 and the payload
//   20     n    payload        payloadLength bytes
//
// A frame is exactly 20 + payloadLength bytes. The CRC detects accidental
// corruption only: it is not authentication, and the protocol provides no
// confidentiality.

#include <stddef.h>
#include <stdint.h>

namespace visionx {

// Results of the protocol layer and of CommunicationManager. Values from Ok to
// DuplicateIgnored are successes; everything after them is a failure.
enum class CommResult : uint8_t {
  Ok,                  // done / accepted
  MessageComplete,     // the frame completed an incoming message
  DuplicateIgnored,    // a repeated chunk or message, dropped without changing state
  // Usage
  NotInitialized,      // begin() has not succeeded
  InvalidArgument,     // null pointer with a non-zero length, zero capacity, nothing to cancel/release
  NoTransport,         // no transport attached
  TransportNotReady,   // the attached transport reports no usable link
  Busy,                // an outgoing transfer is already in progress
  MessageTooLarge,     // longer than the receive buffer, or needs more than 65535 chunks
  FrameTooLarge,       // the transport's frame capacity is too small, or shrank mid-transfer
  // Malformed frames (nothing changes)
  FrameTooShort,       // fewer than 20 bytes
  BadMagic,
  UnsupportedVersion,
  InvalidType,         // type 0
  InvalidTransferId,   // transferId 0
  LengthMismatch,      // frame length != 20 + payloadLength
  CrcMismatch,
  InvalidChunk,        // chunkCount 0, or chunkIndex >= chunkCount
  InconsistentTransfer,  // impossible lengths, or a chunk that does not fit its transfer
  // Transfer state
  ReceiverBusy,        // a completed message is waiting, or another transfer is in progress
  OutOfOrder,          // a chunk other than the next expected one
  Timeout,             // incoming transfer stalled, or outgoing transfer blocked too long
  TransportFailed,     // the transport rejected a frame permanently
  TransportLost,       // the link went away or was replaced (detach, not ready, new generation)
  Cancelled,           // the outgoing transfer was stopped by cancelSend()
};

inline bool isSuccess(CommResult r) {
  return r == CommResult::Ok || r == CommResult::MessageComplete ||
         r == CommResult::DuplicateIgnored;
}

namespace commproto {

constexpr uint8_t kMagic0 = 0x56;  // 'V'
constexpr uint8_t kMagic1 = 0x58;  // 'X'
constexpr uint8_t kVersion = 1;
constexpr size_t kHeaderSize = 20;
constexpr size_t kMaxPayload = 65535;  // payloadLength is 16 bits

// Decoded header fields (not a wire image: never copied to or from bytes).
struct FrameHeader {
  uint8_t type;
  uint16_t transferId;
  uint16_t chunkIndex;
  uint16_t chunkCount;
  uint32_t totalLength;
  uint16_t payloadLength;
};

// CRC-32 (IEEE 802.3, reflected polynomial 0xEDB88320). Start with
// crc32Begin(), feed any number of blocks, finish with crc32End().
uint32_t crc32Begin();
uint32_t crc32Update(uint32_t state, const uint8_t* data, size_t length);
uint32_t crc32End(uint32_t state);

// Writes header + payload into out. header.payloadLength must equal the
// payload size; payload may be null only when it is 0. The header must obey
// the same context-free rules decodeFrame() enforces (type and transferId
// non-zero, chunkIndex < chunkCount, consistent lengths). Returns the frame
// length, or 0 if any argument is invalid or out is too small (nothing
// written in that case).
size_t encodeFrame(const FrameHeader& header, const uint8_t* payload, uint8_t* out,
                   size_t outCapacity);

// Validates one complete frame of exactly length bytes (structure, CRC, and the
// rules that need no transfer context, see README) and decodes it. On Ok,
// payload points into frame (valid as long as frame is). On failure header
// and payload are unspecified.
CommResult decodeFrame(const uint8_t* frame, size_t length, FrameHeader& header,
                       const uint8_t*& payload);

// For byte-stream transports: from the first `available` bytes of a stream,
// reports the total length of the frame that starts there. Needs at least 16
// bytes (through payloadLength); checks magic and version only.
// Ok: frameLength set. FrameTooShort: read more bytes first. BadMagic /
// UnsupportedVersion: the stream is out of sync (the adapter must drop it).
CommResult frameLengthFromPrefix(const uint8_t* bytes, size_t available, size_t& frameLength);

}  // namespace commproto
}  // namespace visionx
// END OF FILE: lib/CommunicationManager/CommProtocol.h

// ================================================================================================
// FILE: lib/CommunicationManager/CommTransport.h
// ================================================================================================
// VisionX V1 - Module 9: transport interface for CommunicationManager.
//
// The concrete link (BLE, Wi-Fi socket, ...) is NOT decided yet; no
// implementation of this interface exists in the project. A future adapter
// implements it on top of the radio owned by its own module (e.g. WiFiManager)
// and never lets CommunicationManager start or stop that radio.
//
// Threading: every method is called from the main-loop task. An adapter whose
// library delivers data or connection events from another task must queue
// them and hand them to CommunicationManager from the main loop.

#include <stddef.h>
#include <stdint.h>

namespace visionx {

enum class TransportSendResult : uint8_t {
  Sent,    // the transport took the frame (copied or transmitted it); NOT proof of delivery
  Busy,    // temporarily cannot take it (backpressure); try again later, nothing was taken
  Failed,  // cannot send this frame on this link (permanent for the current link)
};

class ICommTransport {
 public:
  virtual ~ICommTransport() {}

  // A peer link exists now and frames can be sent and received.
  virtual bool isReady() const = 0;

  // Changes whenever a new link replaces the previous one (e.g. a counter
  // incremented on every connect). CommunicationManager drops all transfer
  // state of the previous link, including a completed message not yet
  // consumed, when it sees a different value. An adapter MUST report a new
  // value for every new connection, and MUST NOT deliver (receiveFrame())
  // data received on an old connection after it reports the new value:
  // CommunicationManager can only separate links by this value.
  virtual uint32_t linkGeneration() const = 0;

  // Largest complete frame (20-byte header + payload) one sendFrame() may carry
  // on the current link, e.g. derived from the negotiated BLE MTU.
  virtual size_t maxFrameSize() const = 0;

  // Hands over one complete frame. frame is valid only during the call: the
  // transport must copy or transmit it before returning, never keep the pointer.
  virtual TransportSendResult sendFrame(const uint8_t* frame, size_t length) = 0;
};

}  // namespace visionx
// END OF FILE: lib/CommunicationManager/CommTransport.h

// ================================================================================================
// FILE: lib/CommunicationManager/CommunicationManager.h
// ================================================================================================
// VisionX V1 - Module 9: CommunicationManager.
//
// Transport-independent message layer: splits outgoing messages into VisionX
// protocol v1 frames (CommProtocol.h), reassembles incoming frames into
// messages, tracks both transfers, applies timeouts and reports errors. The
// link itself is an ICommTransport supplied by the caller; which link VisionX
// uses (BLE and/or Wi-Fi) is not decided, and no transport exists yet.
//
// One outgoing and one incoming message at a time. No acknowledgements or
// retransmission: "Sent" means every frame was handed to the transport, not
// that the peer received it. No authentication or encryption (the CRC only
// detects accidental corruption).
//
// Pure C++11 (no Arduino/ESP-IDF headers), no heap, no tasks, no Serial
// output. Not thread-safe: call every method from one task (the main loop).

#include <stddef.h>
#include <stdint.h>


namespace visionx {

enum class CommOutgoingState : uint8_t {
  Idle,     // nothing submitted since begin()
  Sending,  // frames still to hand over; the caller's buffer is borrowed
  Sent,     // every frame was taken by the transport (not proof of delivery)
  Failed,   // stopped; see outgoingError
};

// A completed incoming message. data points into the receive buffer given to
// begin(). The message is discarded (hasMessage() false) when the link it
// arrived on ends: a new linkGeneration(), readiness lost, or the transport
// attached/replaced/detached, so a message from an old link is never handed
// to the caller as one from the current link. The buffer is not cleared then;
// it is overwritten only by a later accepted frame. So read data at once and
// do not keep the pointer across another call into this object; it is also
// invalid after releaseMessage(), end() or begin().
struct CommMessage {
  uint8_t type;
  uint16_t transferId;
  const uint8_t* data;  // null when length is 0
  size_t length;
};

struct CommStatus {
  bool initialized;
  bool transportAttached;
  bool transportReady;              // as of the last update()/send()/receiveFrame() check
  CommOutgoingState outgoingState;
  CommResult outgoingError;         // why the last outgoing transfer failed; Ok otherwise
  uint16_t outgoingTransferId;      // 0 = none yet
  uint16_t outgoingChunksSent;
  uint16_t outgoingChunkCount;
  bool incomingActive;              // a message is being reassembled
  uint16_t incomingTransferId;      // 0 when not active
  uint16_t incomingChunksReceived;
  uint16_t incomingChunkCount;
  bool messagePending;              // a completed message waits for releaseMessage()
  CommResult lastRejectReason;      // last frame or transfer that was rejected/aborted; Ok = none
  uint32_t framesSent;              // all counters saturate
  uint32_t framesReceived;          // frames accepted into a transfer
  uint32_t framesRejected;
  uint32_t duplicatesIgnored;
  uint32_t messagesSent;
  uint32_t messagesReceived;
  uint32_t incomingAborted;         // transfers dropped (inconsistent, out of order, link lost)
  uint32_t incomingTimeouts;
  uint32_t outgoingFailures;
  // Links that ended (new linkGeneration(), ready -> not ready, transport
  // attached/replaced/detached). Wraps; not reset by begin(), so a caller can
  // compare it with its last value to see a reconnect that happened between
  // two of its checks even when transportReady looks unchanged.
  uint32_t linkChanges;
  // Completed messages discarded unconsumed because their link ended (saturates).
  uint32_t staleMessagesDropped;
};

class CommunicationManager {
 public:
  static constexpr size_t kMaxFrameSize = commproto::kHeaderSize + 1024;  // internal frame buffer
  static constexpr uint32_t kReassemblyTimeoutMs = 5000;  // incoming: max gap between chunks
  static constexpr uint32_t kSendStallTimeoutMs = 5000;   // outgoing: max time without progress
  static constexpr uint8_t kMaxFramesPerUpdate = 8;       // outgoing frames handed over per update()

  CommunicationManager();

  // One object owns its transfer state: no copies.
  CommunicationManager(const CommunicationManager&) = delete;
  CommunicationManager& operator=(const CommunicationManager&) = delete;

  // rxBuffer/rxCapacity: caller-owned storage for incoming messages (borrowed
  // until end()); rxCapacity is the largest incoming message accepted. Resets
  // all transfer state and counters; keeps an attached transport.
  CommResult begin(uint8_t* rxBuffer, size_t rxCapacity);

  // Ends the outgoing transfer (state Idle, borrow ended), drops incoming
  // state and the pending message, detaches the transport and releases
  // rxBuffer. begin() likewise ends a borrow (state Idle, not Failed).
  void end();

  // Attaches (or replaces) the transport; nullptr detaches. The transport is
  // not owned and must outlive its attachment. Any change of transport cancels
  // an outgoing transfer (TransportLost) and drops a partial incoming one.
  void attachTransport(ICommTransport* transport);

  // Submits a message. Ok = accepted (state Sending); frames are handed to the
  // transport by update(). data is BORROWED: it must stay valid and unchanged
  // while status().outgoingState == Sending (until Sent, Failed or
  // cancelSend()). The chunk size is fixed here from the transport's
  // maxFrameSize() (at most kMaxFrameSize). length 0 sends an empty message.
  CommResult send(uint8_t type, const uint8_t* data, size_t length, uint32_t nowMs);

  // Stops an outgoing transfer (state Failed, Cancelled); ends the borrow.
  // The peer may have received some chunks; it discards them on its own timeout.
  CommResult cancelSend();

  // Delivers one complete incoming frame (from the transport adapter, main
  // loop). The frame is only read during the call. Returns Ok (chunk stored),
  // MessageComplete, DuplicateIgnored, or the rejection reason.
  CommResult receiveFrame(const uint8_t* frame, size_t length, uint32_t nowMs);

  // Call every loop: follows the link, expires a stalled incoming transfer,
  // and hands up to kMaxFramesPerUpdate outgoing frames to the transport.
  void update(uint32_t nowMs);

  bool hasMessage() const;
  CommMessage message() const;   // all zero/null when none
  CommResult releaseMessage();   // frees the receive buffer for the next message

  CommStatus status() const;

 private:
  void checkLink();
  void handleLinkLost();
  void abortIncoming(CommResult reason);
  void failOutgoing(CommResult reason);
  void pumpOutgoing(uint32_t nowMs);
  void resetTransfers();
  CommResult reject(CommResult reason);

  bool initialized_;
  ICommTransport* transport_;
  bool transportReady_;
  bool generationKnown_;
  uint32_t generation_;

  // Receive side.
  uint8_t* rxBuffer_;
  size_t rxCapacity_;
  bool incomingActive_;
  uint8_t incomingType_;
  uint16_t incomingId_;
  uint16_t incomingCount_;
  uint16_t incomingNext_;    // next expected chunk index
  uint32_t incomingTotal_;
  size_t incomingReceived_;  // bytes stored so far
  uint32_t lastRxMs_;
  bool messagePending_;
  uint8_t pendingType_;
  uint16_t pendingId_;
  size_t pendingLength_;
  bool lastCompletedValid_;  // duplicate detection within the current link
  uint16_t lastCompletedId_;

  // Send side.
  CommOutgoingState outgoingState_;
  CommResult outgoingError_;
  const uint8_t* txData_;    // borrowed while Sending
  size_t txLength_;
  uint8_t txType_;
  uint16_t txId_;
  uint16_t txChunkCount_;
  uint16_t txChunksSent_;
  size_t txChunkPayload_;
  uint32_t lastTxProgressMs_;
  uint16_t nextTransferId_;
  bool framePrepared_;       // frameBuffer_ holds chunk txChunksSent_
  size_t frameLength_;
  uint8_t frameBuffer_[kMaxFrameSize];

  // Diagnostics.
  CommResult lastRejectReason_;
  uint32_t framesSent_;
  uint32_t framesReceived_;
  uint32_t framesRejected_;
  uint32_t duplicatesIgnored_;
  uint32_t messagesSent_;
  uint32_t messagesReceived_;
  uint32_t incomingAborted_;
  uint32_t incomingTimeouts_;
  uint32_t outgoingFailures_;
  uint32_t linkChanges_;
  uint32_t staleMessagesDropped_;
};

}  // namespace visionx
// END OF FILE: lib/CommunicationManager/CommunicationManager.h

// ================================================================================================
// FILE: lib/StateMachine/StateMachine.h
// ================================================================================================
// VisionX V1 - Module 10: StateMachine.
//
// The application's operating state and the rules for changing it: pure
// logic, no hardware, no side effects. VisionXController (Module 13) submits
// high-level events, reads the result and the new state, and performs the
// actual work through the managers. An accepted transition means "the
// application may now do this / considers this phase finished"; it is never
// proof that the camera, card or link succeeded.
//
// Deterministic: the same start state and the same ordered events always give
// the same results. One table (StateMachine.cpp) holds every allowed
// transition; anything not in it is Rejected and leaves the state unchanged.
//
// Pure C++11: no Arduino/ESP-IDF headers, no heap, no mutable global state
// (only immutable internal transition and name tables), no Serial output, no
// time. Not thread-safe: one task (the main loop / controller).

#include <stdint.h>

namespace visionx {

// V1 operating states (proposed minimal model; see README).
enum class OperatingState : uint8_t {
  Booting,       // initial state: the controller is starting the modules
  Idle,          // ready for a new operation
  Capturing,     // a photo is being taken
  Saving,        // the captured photo is being written to storage
  Transferring,  // a stored photo is being sent to the phone
  Recording,     // a video is being recorded (the camera and the card are in use)
  Fault,         // a failure the controller considers fatal; waits for recovery
};

// High-level events from VisionXController. Values at or above kSystemEventCount
// (e.g. from a bad cast) are invalid.
enum class SystemEvent : uint8_t {
  StartupCompleted,   // all modules required for Idle started
  CaptureRequested,   // user (touch/encoder) or phone asked for a photo
  CaptureCompleted,   // a JPEG frame was captured and is held for saving
  CaptureFailed,      // the capture did not produce a usable frame
  SaveCompleted,      // the photo was saved (StorageManager reported Ok)
  SaveFailed,         // the save failed; no new image exists
  TransferRequested,  // the phone asked for a stored photo
  TransferCompleted,  // the photo was handed over completely (per CommunicationManager)
  TransferFailed,     // the transfer failed or was cancelled
  FatalError,         // the controller decided the system cannot continue
  RecoveryRequested,  // the controller starts a recovery attempt from Fault
  RecordRequested,    // the dashboard asked for a video recording
  RecordCompleted,    // the video file was finalized (StorageManager reported Ok)
  RecordFailed,       // the recording failed or was discarded; no new video exists
};

constexpr uint8_t kOperatingStateCount = 7;
constexpr uint8_t kSystemEventCount = 14;
static_assert(static_cast<uint8_t>(OperatingState::Fault) + 1 == kOperatingStateCount,
              "kOperatingStateCount must match OperatingState");
static_assert(static_cast<uint8_t>(SystemEvent::RecordFailed) + 1 == kSystemEventCount,
              "kSystemEventCount must match SystemEvent");

enum class TransitionResult : uint8_t {
  Accepted,      // the state changed to the rule's next state
  Ignored,       // allowed, but its effect already holds (FatalError in Fault); no change
  Rejected,      // not allowed in the current state; no change
  InvalidEvent,  // not a defined SystemEvent value; no change
};

class StateMachine {
 public:
  // Starts in Booting. No initialization call is needed.
  StateMachine();

  OperatingState state() const;

  // Applies the table: Accepted (state changed), Ignored, Rejected or
  // InvalidEvent (state unchanged). Never changes the state otherwise and
  // never processes a follow-up event by itself.
  TransitionResult handleEvent(SystemEvent event);

  // What handleEvent(event) would return now, without changing anything.
  // On Accepted, *next (if not null) receives the state it would move to;
  // otherwise *next receives the current state.
  TransitionResult check(SystemEvent event, OperatingState* next) const;

  // Diagnostic names ("Idle", "CaptureRequested", ...); "Invalid" for values
  // outside the enums. Static strings, never null.
  static const char* stateName(OperatingState state);
  static const char* eventName(SystemEvent event);

 private:
  OperatingState state_;
};

}  // namespace visionx
// END OF FILE: lib/StateMachine/StateMachine.h

// ================================================================================================
// FILE: lib/PhoneLink/PhoneLink.h
// ================================================================================================
// VisionX V1 - Module 12: PhoneLink.
//
// The phone-facing protocol ("VisionX Phone Protocol v1", proposed; see README)
// and the logical phone session. PhoneLink parses complete messages that
// VisionXController takes from CommunicationManager, turns valid commands into
// one pending action for the controller, and builds the small control
// responses the controller hands back to CommunicationManager. It never
// executes anything: no camera, storage, state machine or radio calls.
//
// The session is a protocol handshake only: NOT authentication, no
// encryption, no pairing. Which transport carries it is not decided.
//
// Pure C++11: no Arduino/ESP-IDF headers, no heap, no mutable global state, no
// Serial output. Not thread-safe: one task (the main loop / controller).

#include <stddef.h>
#include <stdint.h>

namespace visionx {

// Message types (the CommunicationManager frame's 1-byte type field).
enum class PhoneMessageType : uint8_t {
  Hello = 0x01,            // phone -> device: start a session
  HelloAck = 0x02,         // device -> phone
  CommandRequest = 0x10,   // phone -> device
  CommandResponse = 0x11,  // device -> phone
  StatusReport = 0x12,     // device -> phone: answer to GetStatus
  PhotoData = 0x20,        // device -> phone: raw JPEG bytes (sent by the controller)
};

enum class PhoneCommand : uint8_t {
  CapturePhoto = 0x01,  // no arguments
  GetStatus = 0x02,     // no arguments
  SendPhoto = 0x03,     // argument: photo sequence number (1-999999)
};

// Status codes in HelloAck and CommandResponse.
enum class PhoneStatusCode : uint8_t {
  Accepted = 0x01,            // valid and taken on; the outcome follows later
  Completed = 0x02,           // the operation finished (see README for what that means)
  Failed = 0x10,              // the accepted operation failed
  MalformedRequest = 0x20,    // wrong length, request id 0, invalid argument value
  UnknownCommand = 0x21,
  NoSession = 0x22,           // a command before a successful Hello
  Busy = 0x23,                // another request is still pending, or the device is busy
  NotAllowed = 0x24,          // not possible in the device's current state
  NotFound = 0x25,            // the requested photo does not exist
  Unavailable = 0x26,         // a needed resource (storage, camera, link) is not available
  UnsupportedVersion = 0x27,  // Hello with a protocol version other than 1
};

// Device state as reported to the phone (the controller maps its own state).
enum class PhoneDeviceState : uint8_t {
  Unknown = 0,
  Starting = 1,
  Ready = 2,
  Capturing = 3,
  Saving = 4,
  Transferring = 5,
  Fault = 6,
};

enum class PhoneSessionState : uint8_t {
  None,    // no valid Hello on the current link
  Active,  // a valid Hello was received on the current link
};

enum class PhoneActionPhase : uint8_t {
  None,              // no pending request
  AwaitingDecision,  // a validated request waits for acceptAction/rejectAction/reportStatus
  InProgress,        // accepted; waits for completeAction
};

// What handleMessage() did.
enum class PhoneMessageResult : uint8_t {
  SessionStarted,   // valid Hello: session Active, HelloAck queued
  ActionReady,      // a validated command is pending (see action())
  Responded,        // handled here; a response was queued (rejection, bad Hello, ...)
  Ignored,          // a repeat of the pending or the last finished request; nothing queued
  Dropped,          // unknown type or a device->phone type; nothing queued
  QueueFull,        // NOT processed: no response slot free; offer the message again later
  InvalidArgument,  // null data with a non-zero length
};

// Results of the controller-facing calls.
enum class PhoneResult : uint8_t {
  Ok,
  InvalidArgument,  // bad status code for this call, or null pointer
  WrongRequest,     // no matching pending request in the required phase
  QueueFull,        // no response slot free; nothing changed, try again later
  NothingToLend,    // no queued response
  AlreadyLent,      // the front response is already lent out
  NotLent,          // no response is lent out
};

// A validated phone request, handed to the controller.
struct PhoneAction {
  uint16_t requestId;    // 1-65535, chosen by the phone
  PhoneCommand command;
  uint32_t sequence;     // SendPhoto: photo number 1-999999; otherwise 0
};

// Status for a GetStatus request, filled in by the controller from the
// managers' own status. Nothing here is invented by PhoneLink; battery is not
// reported (BatteryManager is deferred).
struct PhoneStatusSnapshot {
  PhoneDeviceState state;
  bool storageReady;
  bool capacityKnown;
  uint64_t freeBytes;      // used only if capacityKnown
  bool imageCountKnown;
  uint32_t imageCount;     // used only if imageCountKnown
};

// A queued response, lent to the caller for CommunicationManager::send().
struct PhoneOutgoing {
  uint8_t type;          // PhoneMessageType value
  const uint8_t* data;   // points into PhoneLink; valid until releaseOutgoing()/retryOutgoingLater()
  size_t length;
};

struct PhoneLinkStatus {
  PhoneSessionState session;
  PhoneActionPhase actionPhase;
  uint16_t pendingRequestId;  // 0 when none
  uint8_t queuedResponses;    // including a lent one
  bool responseLent;
  uint32_t messagesHandled;   // all counters saturate
  uint32_t malformedRequests;
  uint32_t droppedMessages;
  uint32_t busyRejections;
  uint32_t duplicatesIgnored;
};

class PhoneLink {
 public:
  static constexpr uint8_t kProtocolVersion = 1;
  static constexpr uint32_t kMaxPhotoSequence = 999999;  // StorageManager::kMaxSequence
  static constexpr uint8_t kResponseSlots = 4;
  static constexpr size_t kMaxResponseLength = 16;

  // Session None, nothing queued.
  PhoneLink();

  // One object owns its session and response buffers: no copies.
  PhoneLink(const PhoneLink&) = delete;
  PhoneLink& operator=(const PhoneLink&) = delete;

  // Ends the logical session: call whenever the underlying link changes or
  // goes away (CommunicationManager link generation / readiness), and to reset.
  // Drops the pending request and every queued response, except one that is
  // currently lent (its memory stays valid until released; it is never
  // offered again).
  void resetSession();

  // Processes one complete incoming message (from CommunicationManager::message();
  // data is only read during the call). Needs a free response slot; otherwise
  // returns QueueFull without looking at the message, so the caller can keep
  // it and try again.
  PhoneMessageResult handleMessage(uint8_t type, const uint8_t* data, size_t length);

  // The pending request (phase AwaitingDecision or InProgress); all zero when none.
  PhoneAction action() const;
  PhoneActionPhase actionPhase() const;

  // Decisions on a request in AwaitingDecision (CapturePhoto / SendPhoto):
  // acceptAction queues Accepted (sizeBytes: SendPhoto size in bytes, else 0)
  // and moves to InProgress; rejectAction queues Busy / NotAllowed / NotFound /
  // Unavailable and ends the request.
  PhoneResult acceptAction(uint16_t requestId, uint32_t sizeBytes);
  PhoneResult rejectAction(uint16_t requestId, PhoneStatusCode code);

  // Outcome of an InProgress request: code Completed or Failed. CapturePhoto
  // Completed: sequence/sizeBytes of the saved photo. SendPhoto Completed: all
  // bytes handed to CommunicationManager (not proof of delivery).
  PhoneResult completeAction(uint16_t requestId, PhoneStatusCode code, uint32_t sequence,
                             uint32_t sizeBytes);

  // Answer to a GetStatus request in AwaitingDecision: queues StatusReport.
  PhoneResult reportStatus(uint16_t requestId, const PhoneStatusSnapshot& snapshot);

  // Outgoing responses, oldest first. lendOutgoing() hands out the front one
  // for CommunicationManager::send(); its data stays valid and unchanged until
  // releaseOutgoing() (done: sent, failed or abandoned; call once
  // CommunicationManager's outgoing state has left Sending, or when send()
  // refused it and it should be dropped) or retryOutgoingLater() (send()
  // refused it; it stays at the front, unless the session was reset).
  bool hasOutgoing() const;
  PhoneResult lendOutgoing(PhoneOutgoing& out);
  PhoneResult releaseOutgoing();
  PhoneResult retryOutgoingLater();

  PhoneLinkStatus status() const;

 private:
  struct Slot {
    uint8_t type;
    uint8_t length;
    uint8_t bytes[kMaxResponseLength];
  };

  bool queueFull() const;
  Slot* pushSlot(PhoneMessageType type, uint8_t length);
  void queueHelloAck(PhoneStatusCode code);
  void queueCommandResponse(uint16_t requestId, uint8_t command, PhoneStatusCode code,
                            uint32_t sequence, uint32_t sizeBytes);
  void finishAction();
  PhoneMessageResult handleHello(const uint8_t* data, size_t length);
  PhoneMessageResult handleCommand(const uint8_t* data, size_t length);
  PhoneMessageResult respondToCommand(uint16_t requestId, uint8_t command, PhoneStatusCode code);

  PhoneSessionState session_;
  PhoneActionPhase phase_;
  PhoneAction action_;
  bool lastFinishedValid_;
  uint16_t lastFinishedId_;

  Slot slots_[kResponseSlots];
  uint8_t head_;
  uint8_t count_;
  bool lent_;
  bool lentStale_;  // the lent response belongs to a reset session: drop on release/retry

  uint32_t messagesHandled_;
  uint32_t malformedRequests_;
  uint32_t droppedMessages_;
  uint32_t busyRejections_;
  uint32_t duplicatesIgnored_;
};

}  // namespace visionx
// END OF FILE: lib/PhoneLink/PhoneLink.h

// ================================================================================================
// FILE: lib/ErrorManager/ErrorManager.h
// ================================================================================================
// VisionX V1 - Module 14: ErrorManager.
//
// A small diagnostic recorder: a fixed ring of the most recent error records,
// in chronological order, plus saturating counters. VisionXController reports
// failures at the point where their outcome is known; ErrorManager only
// stores them. It never decides anything: no StateMachine events, no Fault,
// no restarts, no manager calls, and it does not change any operation result.
// A record is not a Fault: StateMachine stays the only source of the
// operating state.
//
// Each record keeps the reporting module's own error value (`code`), not a
// new universal code space; `event` says what kind of failure it was.
//
// Pure C++11: no Arduino/ESP-IDF headers, no heap, no strings, no Serial
// output, no time source (the caller passes its timestamp). Not thread-safe:
// one task (the main loop / controller).

#include <stddef.h>
#include <stdint.h>

namespace visionx {

// The module whose failure is recorded. Values at or above kErrorSourceCount
// (e.g. from a bad cast) are invalid.
enum class ErrorSource : uint8_t {
  Controller,     // VisionXController itself (no native code)
  Display,        // code: DisplayError
  Touch,          // code: TouchError
  Gesture,        // code: GestureError
  Camera,         // code: CameraError
  Storage,        // code: StorageResult
  Communication,  // code: CommResult
  StateMachine,   // code: TransitionResult, detail: SystemEvent
};
constexpr uint8_t kErrorSourceCount = 8;

enum class ErrorSeverity : uint8_t {
  Warning,   // an optional part is missing or a single response was lost; the device keeps working
  Error,     // an operation failed; the device returns to a working state
  Critical,  // the controller enters (or tried to enter) Fault, or its state flow broke
};
constexpr uint8_t kErrorSeverityCount = 3;

enum class ErrorEvent : uint8_t {
  InitFailed,         // begin() of the source module failed
  CaptureFailed,      // captureJpeg() failed
  SaveFailed,         // saveJpeg() failed (Critical when the card is in MediaError)
  TransitionRefused,  // StateMachine refused an event the controller's flow requires
  ResponseDropped,    // CommunicationManager permanently refused a phone response (detail: message type)
};
constexpr uint8_t kErrorEventCount = 5;

struct ErrorRecord {
  uint32_t sequence;       // 1, 2, 3, ... in recording order (saturates); gaps show overwritten records
  uint32_t timeMs;         // caller-supplied timestamp (VisionXController: its nowMs)
  ErrorSource source;
  ErrorSeverity severity;
  ErrorEvent event;
  uint16_t code;           // the source module's own enum value (0 for Controller)
  uint16_t detail;         // extra context defined per event (see the enum comments), else 0
};

struct ErrorStats {
  uint32_t recorded;     // records accepted since construction (saturates)
  uint32_t overwritten;  // oldest records replaced because the ring was full (saturates)
  uint32_t rejected;     // record() calls refused for invalid enum values (saturates)
  uint32_t warnings;     // accepted records per severity (saturate)
  uint32_t errors;
  uint32_t criticals;
};

class ErrorManager {
 public:
  // Ring size: 32 records x 16 bytes = 512 bytes.
  static constexpr size_t kCapacity = 32;

  // Empty history, all counters zero.
  ErrorManager();

  // One history and one set of counters per object: no copies.
  ErrorManager(const ErrorManager&) = delete;
  ErrorManager& operator=(const ErrorManager&) = delete;

  // Appends one record. When the ring is full, the oldest record is replaced
  // and counted in `overwritten`. Returns false (nothing stored, `rejected`
  // counted) if source, severity or event is not a defined value. Constant
  // time; never calls another module.
  bool record(ErrorSource source, ErrorSeverity severity, ErrorEvent event, uint16_t code,
              uint16_t detail, uint32_t timeMs);

  // Number of retained records (0 ... kCapacity).
  size_t count() const;

  // Retained record by age: index 0 is the oldest, count() - 1 the newest.
  // Returns false and leaves `out` unchanged when index >= count().
  bool get(size_t index, ErrorRecord& out) const;

  // The newest record; false (out unchanged) when there is none.
  bool latest(ErrorRecord& out) const;

  ErrorStats stats() const;

  // Short fixed names for diagnostics output (e.g. by main.cpp); "Invalid" for
  // undefined values.
  static const char* sourceName(ErrorSource source);
  static const char* severityName(ErrorSeverity severity);
  static const char* eventName(ErrorEvent event);

 private:
  ErrorRecord records_[kCapacity];
  size_t head_;   // index of the oldest retained record
  size_t count_;  // retained records
  ErrorStats stats_;
};

}  // namespace visionx
// END OF FILE: lib/ErrorManager/ErrorManager.h

// ================================================================================================
// FILE: lib/WiFiManager/WiFiManager.h
// ================================================================================================
// VisionX V1 - Module 7: WiFiManager.
//
// Owns the Wi-Fi radio through the public ESP-IDF APIs bundled with the
// pinned framework (esp_wifi, esp_netif, esp_event): station mode (join an
// existing network, non-blocking reconnection driven by update()) or a WPA2
// access point, never both. Reports state, SSID, IPv4 address, gateway, RSSI
// and connection uptime, and runs non-blocking scans for NetworkSupervisor
// (Module 18), which decides which saved network to join.
//
// The access point is configured (SSID, WPA2 passphrase, auth mode) before the
// radio is started, so no open or default AP is ever started. The driver is
// initialized without NVS, with RAM configuration storage.
//
// No HTTP, WebSocket, BLE, phone protocol or file transfer; no Serial output,
// no delay(), no tasks of its own. Credentials are copied into the driver
// configuration only and never retained by this object or shown in the
// status. This header exposes no ESP-IDF types. The implementation
// (WiFiManager.cpp) is built for the ESP32 target only.
//
// Threading: call every method from one task (the main loop). ESP-IDF event
// callbacks run in the system event task and only update a small,
// spinlock-protected record that update() and status() read.
//
// Ownership: one WiFiManager at a time may own Wi-Fi, and no other code may
// initialize the Wi-Fi driver, create the default Wi-Fi netifs or use the
// Arduino WiFi object's lifecycle (WiFi.mode/begin/softAP); such conflicts are
// detected where possible and refused with DriverInUse. If a manager is
// destroyed while the driver could not be shut down, Wi-Fi stays blocked
// (DriverInUse for every later manager) until reboot.

#include <stddef.h>
#include <stdint.h>

namespace visionx {

enum class WiFiLinkMode : uint8_t {
  Off,          // radio not running
  Station,
  AccessPoint,
  Unknown,      // stopping the radio failed: it may still be on; call end()
};

enum class WiFiState : uint8_t {
  Stopped,              // nothing started, or after a successful end()
  StationIdle,          // station started without a connection request (for scanning)
  StationConnecting,    // station started and a connection requested; not connected
  StationConnected,     // associated AND an IPv4 address obtained (see update())
  AccessPointStarting,  // AP configured and started; the driver's start event not seen yet
  AccessPointActive,    // the driver reported the AP as started, and no stop since
  Failed,               // a start, the AP or a shutdown failed (see lastError, mode)
};

enum class WiFiError : uint8_t {
  None,
  InvalidSsid,              // null, empty or longer than kMaxSsidLength
  InvalidPassphrase,        // null, wrong length, or a character outside printable ASCII
  DriverInUse,              // another manager or other code owns (or blocked) Wi-Fi resources
  ResourceInitFailed,       // TCP/IP stack, event loop, handler or netif set-up failed
  RadioStartFailed,         // driver init, storage, mode or start failed
  ConfigRejected,           // the driver rejected the station / AP configuration
  StationStartFailed,       // the driver rejected the first connect request
  AccessPointStartTimeout,  // no AP start event within kApStartTimeoutMs (set by update())
  AccessPointStopped,       // the AP stopped without end() (set by update())
  ShutdownFailed,           // stopping or de-initializing the driver failed
  ScanFailed,               // startScan(): not possible in this state, or the driver refused it
};

enum class WiFiScanState : uint8_t {
  Idle,     // no scan requested, or the results were taken
  Running,  // started; the driver's scan-done event has not arrived yet
  Done,     // results ready for takeScanResults()
  Failed,   // the driver reported a failed scan, or no result within kScanTimeoutMs
};

// One access point found by a scan. Never contains a passphrase.
struct WiFiScanResult {
  char ssid[33];   // exact SSID bytes, NUL-terminated ("" for a hidden network)
  int8_t rssi;     // dBm
  uint8_t channel;
  bool secured;    // false: open network
};

// Snapshot for diagnostics. Never contains an SSID or passphrase.
struct WiFiStatus {
  WiFiState state;
  WiFiLinkMode mode;
  WiFiError lastError;           // see WiFiManager::status()
  char ssid[33];                 // station: network joined / being joined; AP: own SSID; else ""
  uint32_t connectedSinceMs;     // update() time StationConnected began; valid while connected
  uint32_t gatewayIpv4;          // station gateway (lwIP byte order); 0 = unknown
  uint8_t channel;               // while StationConnected; 0 otherwise
  int32_t lastDriverError;       // esp_err_t behind the last failure; 0 = none
  bool stationConnected;         // state == StationConnected (as of the last update())
  bool accessPointActive;        // state == AccessPointActive (as of the last update())
  bool resourcesHeld;            // this manager holds Wi-Fi resources (blocks other managers)
  char ipv4[16];                 // "a.b.c.d" of the active interface, otherwise ""
  int8_t rssiDbm;                // while StationConnected; 0 otherwise or if unavailable
  uint8_t lastDisconnectReason;  // station: wifi_err_reason_t of the last disconnect; 0 = none
  uint32_t reconnectAttempts;    // connect requests started by update(), saturating
  uint32_t retryStartFailures;   // of those, rejected by the driver, saturating
};

class WiFiManager {
 public:
  static constexpr size_t kMaxSsidLength = 32;          // bytes, without terminator
  static constexpr size_t kMinPassphraseLength = 8;     // WPA2 passphrase
  static constexpr size_t kMaxPassphraseLength = 63;    // WPA2 passphrase (64-hex PSK not supported)
  static constexpr uint32_t kRetryIntervalMs = 5000;    // minimum time between station attempts
  static constexpr uint32_t kAttemptTimeoutMs = 20000;  // an attempt still open after this is abandoned
  static constexpr uint32_t kApStartTimeoutMs = 5000;   // AP start event must arrive within this
  static constexpr uint8_t kApChannel = 1;
  static constexpr uint8_t kApMaxClients = 4;
  static constexpr size_t kMaxScanResults = 16;
  static constexpr uint32_t kScanTimeoutMs = 10000;

  // No hardware access.
  WiFiManager();
  // Stops the radio, de-initializes the driver and releases owned netifs and
  // event handlers. If any of that fails, nothing more is freed and Wi-Fi is
  // blocked for later managers until reboot (fail-stop; see README).
  ~WiFiManager();

  // One object owns the Wi-Fi subsystem: no copies.
  WiFiManager(const WiFiManager&) = delete;
  WiFiManager& operator=(const WiFiManager&) = delete;

  // Joins a network. ssid: 1-32 bytes. passphrase: "" = open network,
  // otherwise 8-63 printable ASCII characters (WPA2-PSK or better). Strings
  // are read only during the call. Invalid input: returns the error (recorded
  // as lastError) and changes nothing else. Valid input: always replaces the
  // current operation (the radio is stopped first), starts the station and
  // requests a connection, then returns without waiting. None means the
  // driver accepted the request (state StationConnecting), not that the
  // device is connected.
  WiFiError beginStation(const char* ssid, const char* passphrase);

  // Starts a WPA2-PSK access point (channel kApChannel, at most kApMaxClients
  // clients, SSID visible). passphrase: 8-63 printable ASCII characters; no
  // open access point. Same validation and replacement rules as
  // beginStation(). The configuration is accepted by the driver before the
  // radio starts. None: state AccessPointStarting; update() reports
  // AccessPointActive once the driver's AP start event has arrived, or fails
  // with AccessPointStartTimeout after kApStartTimeoutMs.
  WiFiError beginAccessPoint(const char* ssid, const char* passphrase);

  // Call every loop. Never waits. Station: follows the connection and starts
  // a retry at most every kRetryIntervalMs while not connected. AP: Starting
  // -> Active on the start event; a start timeout or an AP stop shuts the
  // radio down and enters Failed with AccessPointStartTimeout /
  // AccessPointStopped. Does nothing when Stopped or Failed.
  void update(uint32_t nowMs);

  // Stops and de-initializes the driver and clears retry state. Safe to call
  // repeatedly: Stopped returns None without touching the radio.
  // ShutdownFailed: state Failed, mode Unknown (radio may be on) or Off
  // (stopped, de-init failed); calling end() again retries. Netifs and event
  // handlers stay owned until destruction.
  WiFiError end();

  // Starts a non-blocking scan of all channels. From Stopped or Failed, the
  // station is first started without a connection (state StationIdle). A
  // connection attempt in progress (StationConnecting) is abandoned first
  // (StationIdle); a connected station keeps its connection while scanning.
  // Refused (ScanFailed, nothing changed) in access point mode or while a
  // scan is running. Does not change lastError unless starting the station
  // fails. update() reports the end of the scan through scanState().
  WiFiError startScan();
  WiFiScanState scanState() const;
  // Copies up to `capacity` (at most kMaxScanResults) results, strongest
  // first, frees the driver's list and returns the scan state to Idle.
  // Returns 0 unless scanState() is Done.
  size_t takeScanResults(WiFiScanResult* out, size_t capacity);

  WiFiState state() const;
  bool isConnected() const;          // state == StationConnected
  bool isAccessPointActive() const;  // state == AccessPointActive

  // Reads addresses and RSSI from the driver; never starts, retries or
  // changes anything. lastError: the result of the most recent
  // beginStation / beginAccessPoint / end call, or the AP failure update()
  // detected after it.
  WiFiStatus status() const;

 private:
  WiFiError finish(WiFiError result);     // records lastError_, returns result
  WiFiError failStart(WiFiError result);  // shut down, Failed; keeps the original driver error
  WiFiError acquireShared();
  WiFiError ensureNetif(bool station);
  WiFiError startDriver(bool station, void* config);
  bool shutdownRadio(int32_t& driverError);
  bool releaseOwned();
  bool ownsAnything() const;
  void releaseOwnershipIfIdle();
  void resetRetry();
  void startAttempt(uint32_t nowMs);
  bool stationLinkUp() const;
  void pollScan(uint32_t nowMs);
  void cancelScan();
  WiFiError startIdleStation();

  WiFiState state_;
  WiFiLinkMode mode_;
  WiFiError lastError_;
  int32_t lastDriverError_;

  // Resources owned by this object (shared ones are never torn down).
  bool driverInitialized_;   // esp_wifi_init() succeeded; esp_wifi_deinit() pending
  bool radioStarted_;        // esp_wifi_start() was called; esp_wifi_stop() pending
  bool startConfirmed_;      // that esp_wifi_start() returned ESP_OK (a stop event will follow a stop)
  void* staNetif_;           // esp_netif_t*, created here, or null
  void* apNetif_;            // esp_netif_t*, created here, or null
  void* wifiEventHandler_;   // esp_event_handler_instance_t, or null
  void* ipEventHandler_;     // esp_event_handler_instance_t, or null

  // Timing reference (station attempts; AP start timeout) and station retry state.
  bool attemptTimeKnown_;      // lastAttemptMs_ holds a real timestamp
  bool attemptOpen_;           // a connect request has not ended yet
  uint32_t attemptBaseline_;   // disconnect-event count when the attempt started
  uint32_t lastAttemptMs_;
  uint32_t reconnectAttempts_;
  uint32_t retryStartFailures_;

  // Status details (not secret).
  char ssid_[33];
  uint32_t connectedSinceMs_;

  // Scan state (see startScan()).
  WiFiScanState scanState_;
  bool scanTimeKnown_;
  uint32_t scanStartMs_;
};

}  // namespace visionx
// END OF FILE: lib/WiFiManager/WiFiManager.h

// ================================================================================================
// FILE: lib/NetworkStore/NetworkStore.h
// ================================================================================================
// VisionX V1 - Module 16: NetworkStore.
//
// The saved Wi-Fi networks: up to kMaxNetworks SSID + passphrase pairs, a
// "phone hotspot" flag per network and a small connection history used by
// NetworkPolicy (most recent success, success count). Persisted as one
// checksummed record through INetworkPersistence (NVS via Preferences on the
// ESP32, PreferencesNetworkPersistence); a fake is used on the host.
//
// Passphrases leave this class only through copyPassphrase(), which exists
// for NetworkSupervisor to hand them to the Wi-Fi driver. get() and every
// other reader return the SSID and flags only. Nothing here prints, logs or
// serializes a passphrase, and removed records are wiped in RAM before the
// table is saved again.
//
// NVS on this board is not encrypted: anyone with physical access to the
// flash can read the stored passphrases (the same as the Arduino WiFi
// library's own NVS storage). See README.
//
// Pure C++11: no Arduino/ESP-IDF headers, no heap, no Serial output. Not
// thread-safe: one task (the main loop).

#include <stddef.h>
#include <stdint.h>

namespace visionx {

// Storage for the table, as one opaque blob.
class INetworkPersistence {
 public:
  // Reads exactly `size` bytes. False if nothing is stored, the stored record
  // has a different size, or the read failed (`blob` contents unspecified).
  virtual bool load(void* blob, size_t size) = 0;
  // Replaces the stored record. False if it could not be written.
  virtual bool save(const void* blob, size_t size) = 0;

 protected:
  ~INetworkPersistence() {}
};

enum class NetworkStoreResult : uint8_t {
  Ok,
  InvalidSsid,        // null, empty, longer than 32 bytes, or a control character
  InvalidPassphrase,  // not "" (open) and not 8-63 printable ASCII characters
  InvalidSlot,        // slot out of range or empty
  Full,               // kMaxNetworks networks are already saved
  PersistFailed,      // the change is applied in RAM but could not be saved
  NotLoaded,          // begin() has not run
};

// A saved network as everyone except the radio sees it: no passphrase.
struct SavedNetwork {
  uint8_t slot;
  char ssid[33];              // exact SSID bytes (may be UTF-8), NUL-terminated
  bool phoneHotspot;          // preferred in PhonePriority mode
  bool open;                  // saved without a passphrase
  uint32_t lastSuccessOrder;  // 0 = never connected; larger = more recent
  uint16_t successes;         // connections since it was saved (saturating)
};

class NetworkStore {
 public:
  static constexpr size_t kMaxNetworks = 6;
  static constexpr size_t kMaxSsidLength = 32;
  static constexpr size_t kMinPassphraseLength = 8;
  static constexpr size_t kMaxPassphraseLength = 63;

  // `persistence` may be null (nothing is loaded or saved; PersistFailed on
  // every change). Not owned; it must outlive this object.
  explicit NetworkStore(INetworkPersistence* persistence);
  // Wipes every passphrase held in RAM.
  ~NetworkStore();

  NetworkStore(const NetworkStore&) = delete;
  NetworkStore& operator=(const NetworkStore&) = delete;

  // Loads the table. A missing, foreign or corrupted record gives an empty
  // table (Ok); nothing is written until the first change.
  NetworkStoreResult begin();
  bool loaded() const;

  // Saves a network. An SSID that is already saved keeps its slot and history
  // and gets the new passphrase and flag. ssid: 1-32 bytes, no control
  // characters (0x00-0x1F, 0x7F); UTF-8 is accepted. passphrase: "" for an open
  // network, otherwise 8-63 printable ASCII characters. *slotOut (if not null)
  // receives the slot on Ok and on PersistFailed.
  NetworkStoreResult add(const char* ssid, const char* passphrase, bool phoneHotspot,
                         uint8_t* slotOut);
  NetworkStoreResult remove(uint8_t slot);
  NetworkStoreResult setPhoneHotspot(uint8_t slot, bool phoneHotspot);
  NetworkStoreResult clearAll();

  // A connection to `slot` succeeded: it becomes the most recent success.
  NetworkStoreResult recordSuccess(uint8_t slot);

  size_t count() const;
  bool get(uint8_t slot, SavedNetwork& out) const;  // false (out unchanged) for an empty slot
  int findSsid(const char* ssid) const;             // slot, or -1
  bool isPhoneHotspot(uint8_t slot) const;          // false for an empty slot
  // The slot with the largest lastSuccessOrder, or -1 if none ever connected.
  int mostRecentSuccess() const;

  // For the radio only (NetworkSupervisor). Wipe `out` after use.
  bool copyPassphrase(uint8_t slot, char (&out)[kMaxPassphraseLength + 1]) const;

  // Changes whenever the set of networks or a flag changes (not on
  // recordSuccess), so NetworkPolicy can re-plan.
  uint32_t revision() const;

  static bool isValidSsid(const char* ssid);
  static bool isValidPassphrase(const char* passphrase);

 private:
  struct Record {
    uint8_t used;
    uint8_t phoneHotspot;
    uint16_t successes;
    uint32_t lastSuccessOrder;
    char ssid[kMaxSsidLength + 1];
    char passphrase[kMaxPassphraseLength + 1];
  };

  NetworkStoreResult persist();
  void wipeRecord(Record& r);

  INetworkPersistence* persistence_;
  bool loaded_;
  uint32_t successCounter_;  // last lastSuccessOrder handed out
  uint32_t revision_;
  Record records_[kMaxNetworks];
};

}  // namespace visionx
// END OF FILE: lib/NetworkStore/NetworkStore.h

// ================================================================================================
// FILE: lib/NetworkStore/PreferencesNetworkPersistence.h
// ================================================================================================
// VisionX V1 - Module 16: NVS storage for NetworkStore (ESP32 only).
//
// Stores the table as one binary entry ("table") in the NVS namespace
// "vx_net" through the Arduino Preferences library. The definitions are built
// for the ESP32 target only; on the host, use a fake INetworkPersistence.


namespace visionx {

class PreferencesNetworkPersistence : public INetworkPersistence {
 public:
  bool load(void* blob, size_t size) override;
  bool save(const void* blob, size_t size) override;
};

}  // namespace visionx
// END OF FILE: lib/NetworkStore/PreferencesNetworkPersistence.h

// ================================================================================================
// FILE: lib/NetworkPolicy/NetworkPolicy.h
// ================================================================================================
// VisionX V1 - Module 17: NetworkPolicy.
//
// Decides which saved network to use and when: pure logic, no radio access.
// NetworkSupervisor feeds it the link state (from WiFiManager), scan results
// and link quality, and executes the single action update() returns
// (StartScan, Connect(slot), Stop).
//
//   NoNetworks  nothing saved: the radio is stopped.
//   Waiting     before the first scan, or backing off after every candidate
//               failed (5 s, 15 s, 30 s, 60 s, 120 s, then every 300 s).
//   Scanning    a scan is running.
//   Connecting  one candidate is being tried (at most kConnectTimeoutMs);
//               a failure moves on to the next candidate, then to Waiting.
//   Connected   associated with an IPv4 address.
//
// Stability rules:
// - A short drop is left to WiFiManager's own retry on the same network;
//   only after kLostGraceMs without the link is the area scanned again.
// - A working connection is never dropped for a slightly better one. A
//   background scan runs only when the mode asks for another network
//   (Manual / PhonePriority) or the current link is poor (RSSI below
//   kPoorRssi or smoothed packet loss of at least kPoorLossPercent), after
//   kMinDwellMs on the network. Its interval starts at kEvaluateIntervalMs
//   and doubles (up to kMaxEvaluateIntervalMs) each time it finds nothing
//   better, so a poor link that cannot be improved costs few scans.
// - In Automatic mode a switch needs a score margin of kSwitchScoreMargin
//   and at least kSwitchRssiMargin dB more signal, and no other automatic
//   switch for kSwitchCooldownMs (hysteresis against flapping between two
//   similar networks). Mode changes by the user are not delayed.
// - Gateway latency and loss are smoothed (each new probe counts 1/4), so
//   one bad probe cannot move the ranking much. Failed join attempts lower
//   a network's score and are forgotten after kFailureForgetMs.
// - Scans are at least kMinScanIntervalMs apart.
//
// What this measures: signal (RSSI), join history, and the round trip and
// loss to the local gateway. It does not measure internet throughput, so
// "best" means "most likely to give a stable local link", not "fastest".
//
// Pure C++11, no heap, no Serial output. Not thread-safe: one task.

#include <stddef.h>
#include <stdint.h>


namespace visionx {

enum class NetworkMode : uint8_t {
  Automatic,      // best saved network by availability, history, signal and quality
  PhonePriority,  // a saved phone hotspot first, whenever one is visible
  Manual,         // only the one network the user selected
};
constexpr uint8_t kNetworkModeCount = 3;

// One visible access point (from a scan).
struct NetworkScanEntry {
  char ssid[33];
  int8_t rssi;  // dBm
  uint8_t channel;
  bool secured;  // false: an open network
};

// What NetworkSupervisor sees of the radio now.
enum class NetworkLinkObservation : uint8_t {
  Down,        // radio off, idle or scanning; no connection attempt running
  Connecting,  // a connection attempt (or WiFiManager's retry) is running
  Connected,   // associated with an IPv4 address
  Failed,      // the last start failed (WiFiManager state Failed)
};

enum class NetworkActionType : uint8_t { None, StartScan, Connect, Stop };

enum class NetworkEventType : uint8_t {
  None,
  Connected,      // eventSlot: the network now in use (also after a recovered drop)
  Disconnected,   // eventSlot: the network that was lost
  ConnectFailed,  // eventSlot: a candidate that could not be joined
};

struct NetworkAction {
  NetworkActionType type;
  uint8_t slot;  // Connect: the NetworkStore slot to join
  NetworkEventType event;
  uint8_t eventSlot;
};

enum class NetworkPolicyState : uint8_t { NoNetworks, Waiting, Scanning, Connecting, Connected };

struct NetworkQuality {
  bool known;
  uint16_t latencyMs;   // average round trip to the gateway
  uint8_t lossPercent;  // 0-100
};

// A ranked candidate from the last scan.
struct NetworkCandidate {
  uint8_t slot;
  int8_t rssi;
  int16_t score;
};

struct NetworkPolicyStatus {
  NetworkPolicyState state;
  NetworkMode mode;
  int8_t manualSlot;   // -1 when none
  int8_t currentSlot;  // network in use or being tried; -1 when none
  bool connected;
  uint32_t connectedSinceMs;  // valid while connected
  uint32_t reconnectCount;    // connections lost (saturating)
  uint32_t scanCount;         // scans started (saturating)
  uint32_t connectAttempts;   // Connect actions (saturating)
  uint32_t waitRemainingMs;   // Waiting: time until the next scan
  uint8_t candidateCount;     // candidates from the last scan
};

class NetworkPolicy {
 public:
  static constexpr size_t kMaxCandidates = 8;
  static constexpr uint32_t kConnectTimeoutMs = 20000;
  static constexpr uint32_t kScanTimeoutMs = 12000;
  static constexpr uint32_t kMinScanIntervalMs = 10000;
  static constexpr uint32_t kLostGraceMs = 20000;
  static constexpr uint32_t kEvaluateIntervalMs = 120000;
  static constexpr uint32_t kMaxEvaluateIntervalMs = 1800000;
  static constexpr uint32_t kSwitchCooldownMs = 600000;
  static constexpr uint32_t kFailureForgetMs = 1800000;
  static constexpr uint32_t kMinDwellMs = 60000;  // connected this long before a voluntary switch
  static constexpr int8_t kMinUsableRssi = -88;
  static constexpr int8_t kPoorRssi = -78;
  static constexpr int8_t kPhoneMinRssi = -80;
  static constexpr uint8_t kPoorLossPercent = 30;
  static constexpr int16_t kSwitchScoreMargin = 15;
  static constexpr int8_t kSwitchRssiMargin = 8;

  NetworkPolicy();

  NetworkPolicy(const NetworkPolicy&) = delete;
  NetworkPolicy& operator=(const NetworkPolicy&) = delete;

  // Manual needs a slot 0..kMaxNetworks-1 (whether it is saved is checked
  // at the next scan). Returns false and changes nothing otherwise. Any
  // change asks for a re-plan (a scan as soon as allowed).
  bool setMode(NetworkMode mode, int slot);
  NetworkMode mode() const;
  int manualSlot() const;

  // The user asked for a scan: re-plan as soon as allowed (also while
  // connected; a switch still follows the stability rules).
  void requestScan();

  // The radio was used for something else (the setup access point) and is
  // off now: forget the current connection and plan again at once. Mode,
  // history and counters are kept.
  void restart(uint32_t nowMs);

  // Results of the scan the last StartScan action started.
  void onScanResults(const NetworkStore& store, const NetworkScanEntry* entries, size_t count);
  void onScanFailed();

  // A new gateway probe of the network currently in use (smoothed in).
  void onQuality(const NetworkQuality& quality);
  // The smoothed quality recorded for a slot (known = false if none).
  NetworkQuality quality(uint8_t slot) const;

  // One step. currentRssi is used only while connected.
  NetworkAction update(const NetworkStore& store, NetworkLinkObservation link, int8_t currentRssi,
                       uint32_t nowMs);

  NetworkPolicyStatus status(uint32_t nowMs) const;
  size_t candidates(NetworkCandidate* out, size_t capacity) const;

  // Candidate ranking (also used by tests): every saved network present in
  // `entries` that the mode allows, strongest duplicate only, best first.
  // Open/secured must match what was saved (a saved secured network is never
  // joined as an open one). failures and quality may be null.
  static size_t rank(const NetworkStore& store, NetworkMode mode, int manualSlot,
                     const NetworkScanEntry* entries, size_t count, const uint8_t* failures,
                     const NetworkQuality* quality, NetworkCandidate* out, size_t capacity);

 private:
  NetworkAction beginScan(uint32_t nowMs, NetworkAction action);
  NetworkAction connectNext(uint32_t nowMs, NetworkAction action);
  NetworkAction enterWaiting(uint32_t nowMs, NetworkAction action);
  bool wantsEvaluation(const NetworkStore& store, int8_t currentRssi) const;
  bool shouldSwitch(const NetworkStore& store, int8_t currentRssi, const NetworkCandidate& best,
                    const NetworkCandidate* current, uint32_t nowMs) const;

  NetworkPolicyState state_;
  NetworkMode mode_;
  int8_t manualSlot_;
  int8_t currentSlot_;
  uint32_t knownRevision_;
  bool revisionKnown_;
  bool replanRequested_;

  bool scanInFlight_;
  bool scanResultsReady_;
  bool evaluating_;  // the running scan is a background evaluation while connected
  uint32_t scanStartMs_;
  bool scannedOnce_;
  uint32_t lastScanMs_;

  NetworkCandidate candidates_[kMaxCandidates];
  uint8_t candidateCount_;
  uint8_t nextCandidate_;
  uint32_t connectStartMs_;

  uint32_t connectedSinceMs_;
  bool lostValid_;
  uint32_t lostSinceMs_;
  uint32_t lastEvaluateMs_;
  uint32_t evaluateIntervalMs_;  // current background evaluation interval
  bool evaluatingPeriodic_;      // the running evaluation was not requested by the user
  bool switching_;               // the running Connect is a voluntary switch
  bool hasSwitched_;
  uint32_t lastSwitchMs_;

  uint32_t waitUntilMs_;
  uint8_t backoffIndex_;

  uint8_t failures_[NetworkStore::kMaxNetworks];  // failed attempts since the last success
  uint32_t lastFailureMs_[NetworkStore::kMaxNetworks];
  NetworkQuality quality_[NetworkStore::kMaxNetworks];

  uint32_t reconnectCount_;
  uint32_t scanCount_;
  uint32_t connectAttempts_;
};

}  // namespace visionx
// END OF FILE: lib/NetworkPolicy/NetworkPolicy.h

// ================================================================================================
// FILE: lib/NetworkSupervisor/LinkProbe.h
// ================================================================================================
// VisionX V1 - Module 18: LinkProbe.
//
// A small ICMP echo ("ping") probe through ESP-IDF's ping session API, used by
// NetworkSupervisor to measure the gateway's round-trip time and packet loss,
// and, only when asked, internet reachability. One probe at a time; a few
// 64-byte packets per probe, so the data cost on a phone hotspot is
// negligible. ICMP can be blocked by a network, so "no reply" means "not
// reachable by ping", not proof that nothing else works.
//
// The ping session runs in its own ESP-IDF task; its callbacks only update a
// spinlock-protected record that takeResult() reads. Call the public methods
// from one task (the main loop). The definitions (LinkProbe.cpp) are built
// for the ESP32 target only.

#include <stdint.h>

namespace visionx {

struct LinkProbeResult {
  uint32_t targetIpv4;  // lwIP byte order
  uint8_t sent;
  uint8_t received;
  uint16_t averageMs;   // average round trip of the replies; 0 when none
};

class LinkProbe {
 public:
  static constexpr uint8_t kMaxCount = 10;
  static constexpr uint32_t kIntervalMs = 200;
  static constexpr uint32_t kReplyTimeoutMs = 1000;

  LinkProbe();
  ~LinkProbe();  // stops and deletes a running session

  LinkProbe(const LinkProbe&) = delete;
  LinkProbe& operator=(const LinkProbe&) = delete;

  // Starts `count` (1-kMaxCount) echo requests to targetIpv4 (lwIP byte
  // order, non-zero). False if a probe is running or the session could not
  // be created.
  bool start(uint32_t targetIpv4, uint8_t count, uint32_t nowMs);
  bool running() const;

  // True once per probe, when it has finished (or was abandoned because the
  // session never reported its end; then every request counts as lost).
  bool takeResult(LinkProbeResult& out, uint32_t nowMs);

 private:
  void stopSession();

  void* session_;  // esp_ping_handle_t
  bool active_;
  uint32_t target_;
  uint8_t count_;
  uint32_t startMs_;
};

}  // namespace visionx
// END OF FILE: lib/NetworkSupervisor/LinkProbe.h

// ================================================================================================
// FILE: lib/NetworkSupervisor/MdnsStarter.h
// ================================================================================================
// VisionX V1 - mDNS start and retry (pure C++11).
//
// mDNS (visionx.local, _http._tcp) is started once, while Wi-Fi is
// connected. A failed attempt is retried from the main loop, without
// waiting there: 2 s after the failure, then 4, 8, ... up to 60 s between
// attempts, for as long as the connection lasts. A new connection tries at
// once. An attempt initializes the responder only when none exists: a
// responder whose setup failed half-way is released before the next try, and
// one that was set up completely is never initialized again (it follows
// later IP changes and reconnections on its own).

#include <stdint.h>

namespace visionx {

class IMdnsSteps {
 public:
  virtual ~IMdnsSteps() {}
  virtual bool init() = 0;       // create the responder
  virtual bool configure() = 0;  // hostname, instance name, HTTP service
  virtual void release() = 0;    // free a responder (after a failed configure)
};

class MdnsStarter {
 public:
  static constexpr uint32_t kFirstRetryMs = 2000;
  static constexpr uint32_t kMaxRetryMs = 60000;

  MdnsStarter();

  // Main loop. Makes at most one attempt per call, only when connected, not
  // started and the retry time has come.
  void poll(uint32_t nowMs, bool connected, IMdnsSteps& steps);

  bool started() const { return started_; }
  uint32_t failures() const { return failures_; }  // failed attempts since boot
  uint32_t retryDelayMs() const { return waitMs_; }  // before the next attempt

 private:
  bool started_;
  bool wasConnected_;
  uint32_t lastAttemptMs_;
  uint32_t waitMs_;     // since lastAttemptMs_
  uint32_t backoffMs_;  // the wait after the next failure
  uint32_t failures_;
};

}  // namespace visionx
// END OF FILE: lib/NetworkSupervisor/MdnsStarter.h

// ================================================================================================
// FILE: lib/NetworkSupervisor/NetworkSupervisor.h
// ================================================================================================
// VisionX V1 - Module 18: NetworkSupervisor.
//
// Runs the multi-network Wi-Fi behaviour: executes NetworkPolicy's decisions
// with WiFiManager (scan, join a saved network, stop), takes passphrases from
// NetworkStore only to hand them to the radio, measures link quality with
// LinkProbe (gateway ping every kQualityIntervalMs; internet ping only on
// request), records successful connections, and starts mDNS
// (config::kMdnsHostname + ".local", HTTP service on config::kHttpPort) after
// the first connection.
//
// It owns no radio code itself (WiFiManager does) and makes no decisions
// itself (NetworkPolicy does). Four conditions are kept apart:
//   Wi-Fi connected    status().connected (associated with an IPv4 address)
//   gateway reachable  status().qualityKnown / lossPercent
//   internet reachable status().internet, only after requestInternetCheck()
//   laptop / AI        not known here: HttpApi reports dashboard clients;
//                      only the dashboard can reach the AI backend.
//
// Never blocks, except inside WiFiManager calls that restart the driver
// (beginStation / startScan from Stopped), which take a few hundred
// milliseconds. Not thread-safe: one task (the main loop).

#include <stddef.h>
#include <stdint.h>


namespace visionx {

enum class InternetState : uint8_t { Unknown, Testing, Reachable, Unreachable };

// Website provisioning through a temporary WPA2 access point.
enum class SetupPhase : uint8_t {
  Off,
  Scanning,  // the station scans once so the setup page can list networks
  Starting,  // access point configured and started; not reported active yet
  Active,    // access point up; the setup page is served on 192.168.4.1
  Failed,    // the access point could not start (setup ends shortly)
};

struct SetupInfo {
  SetupPhase phase;
  bool automatic;           // started by the device (no network saved, or recovery)
  char ssid[33];            // "VisionX-Setup-XXXX"
  char passphrase[16];      // "XXXX-XXXX-XXXX": for the OLED and USB console only
  uint32_t remainingMs;     // until the setup network closes on its own; 0 = no limit
};

struct NetworkStatus {
  bool storeLoaded;
  uint8_t savedCount;
  NetworkMode mode;
  int8_t manualSlot;
  NetworkPolicyState policyState;
  WiFiState wifiState;
  WiFiError lastWifiError;
  bool connected;               // Wi-Fi associated with an IPv4 address
  int8_t currentSlot;           // network in use or being tried; -1 when none
  char ssid[33];                // "" when none; never a passphrase
  char ipv4[16];                // "" unless connected
  int8_t rssiDbm;               // 0 unless connected
  uint8_t channel;              // 0 unless connected
  uint32_t connectedForMs;      // 0 unless connected
  uint32_t reconnectCount;      // connections lost since boot
  uint32_t scanCount;
  uint32_t waitRemainingMs;     // backing off: time until the next scan
  bool qualityKnown;            // a gateway probe finished on the current connection
  uint16_t latencyMs;
  uint8_t lossPercent;
  uint32_t qualityAgeMs;
  InternetState internet;
  uint32_t internetAgeMs;       // since the last finished internet test; 0 if none
  bool mdnsActive;
  bool timeSyncStarted;         // SNTP started (once, at the first station connection)
  SetupPhase setupPhase;        // website provisioning (setup access point)
  char setupSsid[33];           // "" unless the setup network is up (never the passphrase)
};

struct NetworkEvent {
  NetworkEventType type;
  uint8_t slot;
  char ssid[33];
  bool setupChanged;  // the setup access point came up or went down
};

class NetworkSupervisor {
 public:
  static constexpr uint32_t kStatusRefreshMs = 1000;
  static constexpr uint32_t kQualityIntervalMs = 30000;
  static constexpr uint32_t kFirstQualityDelayMs = 3000;
  static constexpr uint8_t kGatewayPings = 4;
  static constexpr uint8_t kInternetPings = 3;
  static constexpr size_t kMaxScanEntries = WiFiManager::kMaxScanResults;
  static constexpr uint32_t kSetupAutoStartMs = 10000;       // no network saved: after boot
  static constexpr uint32_t kRecoverySetupAfterMs = 300000;  // saved networks unreachable this long
  static constexpr uint32_t kRecoverySetupWindowMs = 300000; // automatic setup network lifetime
  static constexpr uint32_t kSetupIdleTimeoutMs = 900000;    // requested setup without activity
  static constexpr uint32_t kSetupFailedHoldMs = 10000;

  NetworkSupervisor(WiFiManager& wifi, NetworkStore& store, LinkProbe& probe);

  NetworkSupervisor(const NetworkSupervisor&) = delete;
  NetworkSupervisor& operator=(const NetworkSupervisor&) = delete;

  // Loads the saved networks. The radio starts with the first update().
  NetworkStoreResult begin();

  // Call every loop. Returns what happened to the connection in this call.
  NetworkEvent update(uint32_t nowMs);

  NetworkStatus status(uint32_t nowMs) const;

  bool setMode(NetworkMode mode, int slot);
  void requestScan();
  // False (nothing requested) when not connected or a test is running.
  bool requestInternetCheck();

  // The last scan's visible networks (saved or not), strongest first.
  size_t lastScan(NetworkScanEntry* out, size_t capacity) const;
  uint32_t lastScanId() const;  // increments whenever new results are stored
  // Per saved network: smoothed gateway quality, and the score from the last
  // scan ranking (false when the network was not a candidate).
  NetworkQuality quality(uint8_t slot) const;
  bool lastScore(uint8_t slot, int16_t& score) const;

  NetworkStore& store();
  const NetworkStore& store() const;

  // ---- Website provisioning ----
  // Starts the setup access point: one scan (for the page's network list),
  // then a WPA2 AP named "VisionX-Setup-XXXX" (last MAC bytes) with a new
  // random passphrase. Station mode stops meanwhile; local capture and
  // storage keep working. False if setup is already running.
  bool startSetup(bool automatic, uint32_t nowMs);
  // Ends setup and returns to station mode (plans a connection at once).
  void stopSetup(uint32_t nowMs);
  // Scans again (the access point is off for a few seconds, then returns
  // with the same name and passphrase).
  void requestSetupRescan();
  void noteSetupActivity(uint32_t nowMs);
  SetupInfo setupInfo(uint32_t nowMs) const;

 private:
  enum class ProbeKind : uint8_t { None, Gateway, Internet };

  void refreshWifiStatus(uint32_t nowMs, bool force);
  void startMdns(uint32_t nowMs);  // MdnsStarter: at most one attempt per update
  void startTimeSync();            // SNTP once station Wi-Fi is up (ESP32 build)
  void handleProbe(uint32_t nowMs);
  bool collectScan(bool& produced);  // true when the scan this object started has ended
  void updateSetup(uint32_t nowMs, NetworkEvent& event);
  void checkAutomaticSetup(uint32_t nowMs);

  WiFiManager& wifi_;
  NetworkStore& store_;
  LinkProbe& probe_;
  NetworkPolicy policy_;

  bool scanStarted_;
  NetworkScanEntry lastScan_[kMaxScanEntries];
  uint8_t lastScanCount_;
  uint32_t lastScanId_;

  WiFiStatus wifiStatus_;
  bool wifiStatusValid_;
  uint32_t wifiStatusMs_;
  WiFiState lastWifiState_;

  ProbeKind probeKind_;
  uint32_t nextQualityMs_;
  NetworkQuality quality_;
  uint32_t qualityMs_;
  bool internetRequested_;
  InternetState internet_;
  uint32_t internetMs_;
  MdnsStarter mdns_;
  bool timeSyncStarted_;

  // Setup access point.
  SetupPhase setupPhase_;
  bool setupAutomatic_;
  bool setupRescan_;
  bool setupEventPending_;
  uint32_t setupPhaseMs_;      // when the current phase began
  uint32_t setupActivityMs_;   // last setup page request (or start)
  uint32_t lastConnectedMs_;   // last time Wi-Fi was connected (or boot)
  uint32_t setupEndedMs_;
  bool setupEverEnded_;
  char setupSsid_[33];
  char setupPassphrase_[16];
};

}  // namespace visionx
// END OF FILE: lib/NetworkSupervisor/NetworkSupervisor.h

// ================================================================================================
// FILE: lib/ApiBridge/ApiBridge.h
// ================================================================================================
// VisionX V1 - Module 19: ApiBridge.
//
// The only meeting point between the HTTP server task (HttpApi) and the main
// loop (VisionXController). Every manager stays single-task:
//
//   HTTP task                         main loop
//   readSnapshot()    <-- copy --     publishSnapshot() (every 250 ms)
//   call(request) --> one slot -->    takeRequest() ... complete(response)
//   takeEvent()       <-- ring --     postEvent() (WebSocket events)
//
// call() blocks the HTTP task (never the main loop) until the controller has
// served the request or the timeout passes. A request's `buffer` belongs to
// the HTTP task and is lent to the main loop only while the request is held;
// after a timeout the slot is not reused until the main loop has finished
// with it, so a late completion can never write into a buffer that is in use
// again.
//
// The header is pure C++11 (no FreeRTOS types); the implementation
// (ApiBridge.cpp, FreeRTOS spinlock and semaphore) is built for the ESP32
// target only. One ApiBridge exists (main.cpp).

#include <stddef.h>
#include <stdint.h>


namespace visionx {

constexpr size_t kApiMaxTextLength = 480;  // POST /api/display text, bytes after JSON decoding
constexpr int64_t kApiMaxAnswerPages = 2000;  // POST /api/display totalPages
constexpr uint32_t kApiMaxDisplayDurationMs = 600000;  // POST /api/display durationMs
constexpr size_t kApiRecentErrors = 8;
constexpr size_t kApiEventTextLength = 47;
constexpr size_t kApiEventQueueCapacity = 16;
constexpr size_t kApiBleEventQueueCapacity = 8;  // BleLink's own queue
constexpr size_t kApiSetupPassOffset = 64;  // SetupAdd: passphrase position in ApiRequest::text

// GET /api/info "displayWindowPages" (protocol v2): the most answer-window
// pages one POST /api/display may carry. A page is kTextPageLines (3) lines
// of kDisplayLineLength (21) characters, each line ended by '\n' except the
// very last one, so P pages need P * 3 * 22 - 1 bytes of text. Limited by
// the request's text buffer (kApiMaxTextLength bytes after JSON decoding)
// and by the pages DisplayManager keeps (kMaxTextPages). Counted in
// single-byte characters: UTF-8 text with multi-byte characters needs more
// bytes per line, and kApiMaxTextLength still applies to it.
constexpr size_t kApiDisplayPageBytes = DisplayManager::kTextPageLines * (kDisplayLineLength + 1);
constexpr size_t kApiDisplayWindowPagesByText = (kApiMaxTextLength + 1) / kApiDisplayPageBytes;
constexpr size_t kApiDisplayWindowPages =
    (kApiDisplayWindowPagesByText < DisplayManager::kMaxTextPages) ? kApiDisplayWindowPagesByText
                                                                   : DisplayManager::kMaxTextPages;
static_assert(kApiDisplayWindowPages >= 1, "one answer page must fit the display text buffer");

// Runtime health for GET /api/status ("diagnostics"). The memory and stack
// values are read on the ESP32 (main.cpp's diagnostics source, at most once
// a second); the loop values are the controller's own measurements.
struct SystemDiagnostics {
  bool memoryValid;                        // the memory / stack values were read
  uint32_t internalHeapFreeBytes;          // internal RAM free now
  uint32_t internalHeapMinFreeBytes;       // lowest internal free RAM since boot
  uint32_t internalLargestFreeBlockBytes;  // largest internal block (fragmentation)
  uint32_t psramFreeBytes;                 // external PSRAM free now
  int32_t loopStackFreeBytes;              // stack high-water marks: never-used
  int32_t httpStackFreeBytes;              // bytes of each task's stack, -1 when
  int32_t bleStackFreeBytes;               // unknown (task not running)
  uint32_t loopMaxMs;                      // longest main-loop iteration since boot
  uint32_t loopStalls;                     // iterations longer than loopStallThresholdMs
  uint32_t loopStallThresholdMs;
};

// Everything GET /api/status (and the serial console) reports, copied
// whole. Values only; no pointers except static strings.
struct DeviceSnapshot {
  bool valid;
  uint32_t uptimeMs;
  OperatingState state;
  const char* faultText;  // static string; "" when not in Fault
  CameraStatus camera;
  StorageStatus storage;
  DisplayStatus display;
  // Protocol v2 identity and time. deviceId "" = unknown; the time is the
  // wall clock at uptimeMs (epochMs 0 / timeValid false: not set by SNTP yet).
  char deviceId[16];
  uint32_t bootId;
  bool timeValid;
  uint64_t epochMs;
  bool displayPanelFound;
  uint8_t displayAddress;  // I2C address of the panel; 0 = none
  bool displayTextPaged;
  bool displayBitmapShown;
  TouchStatus touch;
  GestureState gestureState;
  int32_t encoderPosition;
  bool encoderPressed;
  ErrorStats errorStats;
  uint8_t recentErrorCount;
  ErrorRecord recentErrors[kApiRecentErrors];  // newest first
  NetworkStatus network;
  uint32_t photosSaved;
  uint32_t captureFailures;
  uint32_t saveFailures;
  uint32_t requestsRejected;
  uint32_t lastPhotoSequence;  // last photo saved in this boot; 0 = none
  uint32_t lastVideoSequence;  // last video saved in this boot; 0 = none
  uint32_t recordingElapsedMs;   // while state == Recording
  uint32_t recordingDurationMs;  // longest length of that recording
  bool recordingStopping;        // Recording, stop requested: the file is being finalized
  TextPaging displayWindow;      // the AI answer window on the OLED (answerId 0 = none)
  uint16_t displayWindowPage;    // its visible page (whole-answer index)
  SystemDiagnostics diagnostics;
  bool analyzeInFlight;          // an ANALYZE_MEDIA request awaits its answer
  uint32_t analyzeRequests;      // requests sent this boot
  uint32_t analyzeIgnored;       // long presses ignored while one was in flight
};

// GET /api/network. Never contains a passphrase.
struct NetworkInfo {
  NetworkMode mode;
  int8_t manualSlot;
  uint8_t savedCount;
  SavedNetwork saved[NetworkStore::kMaxNetworks];
  NetworkQuality savedQuality[NetworkStore::kMaxNetworks];  // smoothed gateway probes
  bool savedScored[NetworkStore::kMaxNetworks];             // ranked in the last scan
  int16_t savedScore[NetworkStore::kMaxNetworks];
  uint8_t scanCount;
  NetworkScanEntry scan[NetworkSupervisor::kMaxScanEntries];
  uint32_t scanId;
};

enum class ApiRequestType : uint8_t {
  None,
  // arg0: before sequence (0 = newest), arg1: limit; buffer: StorageImageInfo[].
  // option = true (protocol v2 "after"): arg2 = after sequence, oldest first.
  ListPhotos,
  ReadPhotoChunk,  // arg0: sequence, arg1: offset; buffer: bytes
  Capture,
  ShowText,        // text; arg0: duration ms (0 = until replaced or cleared); paging
  ClearText,
  ShowBitmap,      // buffer: arg1 pages x kDisplayBitmapBytes; arg0: duration ms
  SetNetworkMode,  // arg0: NetworkMode, arg1: slot (Manual)
  StartScan,
  InternetCheck,
  GetNetwork,      // buffer: NetworkInfo
  StartVideo,      // arg0: duration ms
  StopVideo,
  ListVideos,      // as ListPhotos; buffer: StorageVideoInfo[]
  ReadVideoChunk,  // arg0: sequence, arg1: offset; buffer: bytes
  StartSetup,      // open the setup access point (dashboard request)
  SetupState,      // buffer: NetworkInfo (setup page; no passphrases)
  SetupAdd,        // text: SSID at [0], passphrase at [kApiSetupPassOffset]; arg0: phone hotspot
  SetupDelete,     // arg0: slot
  SetupRescan,
  SetupFinish,
  ShowPairingCode,  // POST /api/pair/show: the pairing code on the OLED (never in the reply)
};

struct ApiRequest {
  ApiRequestType type;
  uint32_t arg0;
  uint32_t arg1;
  uint32_t arg2;
  bool option;      // per type (ListPhotos / ListVideos: "after" paging)
  void* buffer;     // owned by the HTTP task; lent while the request is held
  size_t capacity;  // bytes at buffer
  TextPaging paging;  // ShowText: answer window (answerId 0 = ordinary text)
  // ShowText / ClearText: the ANALYZE_MEDIA requestId this text answers
  // (0 = none); a match ends that request's in-flight guard.
  uint32_t requestId;
  char text[kApiMaxTextLength + 1];
};

enum class ApiStatus : uint8_t {
  Ok,
  Busy,             // another operation is running
  Fault,            // the device is in Fault
  NotReady,         // storage (or camera) not ready
  NotFound,
  InvalidArgument,
  CaptureFailed,
  SaveFailed,
  StorageFull,
  MediaError,
  NotAllowed,       // e.g. text refused while the error screen is shown
  Timeout,          // the main loop did not serve the request in time
  Unavailable,      // ApiBridge not started, or the feature is not available
  RateLimited,      // asked again too soon (value0: ms until allowed)
};

struct ApiResponse {
  ApiStatus status;
  // ListPhotos: count, total (images on the card), more (0/1)
  // ReadPhotoChunk: bytes read, file size
  // Capture: sequence, size in bytes
  // ShowText: pages (0 = not paged)
  uint32_t value0;
  uint32_t value1;
  uint32_t value2;
  uint8_t code;   // the module's own result value (CameraError / StorageResult / ...)
  char name[16];  // Capture: "IMG_nnnnnn.jpg"
  StorageMediaMeta media;  // Capture: CRC-32 and capture time of the saved photo
};

enum class ApiEventType : uint8_t {
  WifiConnected,     // text: SSID
  WifiDisconnected,  // text: SSID
  CaptureComplete,   // value0: sequence, value1: size, text: name, media, source
  CaptureFailed,     // code: CameraError or StorageResult (value0: 0 camera, 1 save), source
  // value0: newest photo (0 = none), value1: newest video of this boot (0 =
  // none), value2: request number (1, 2, ... per boot), value3: bootId (bit
  // pattern; random per boot), source
  AnalyzeMedia,
  DisplayUpdate,     // value0: pages (0 = not paged), value1: 1 = cleared, text: start of the text
  StorageError,      // code: StorageResult
  EncoderRotation,   // value0: detents, value1: position
  EncoderClick,
  EncoderLongPress,
  VideoStarted,      // value0: planned duration ms
  VideoComplete,     // value0: sequence, value1: size, value2: duration ms, value3: frames, text: name, media
  VideoFailed,       // value0: 0 camera, 1 storage; code: CameraError or StorageResult
  // The wearer scrolled past the answer window on the OLED: value0 answer id,
  // value1 the whole-answer page wanted, value2 +1 (down) or -1 (up)
  DisplayPageRequest,
  // Recording: a stop was requested (value0: elapsed ms); VIDEO_COMPLETE or
  // VIDEO_FAILED follows once the file is finalized
  VideoStopping,
};

enum class ApiEventSource : uint8_t { Device, Touch, Encoder, Dashboard, Phone };

struct ApiEvent {
  ApiEventType type;
  ApiEventSource source;
  uint8_t code;
  uint32_t timeMs;
  int32_t value0;
  int32_t value1;
  int32_t value2;
  int32_t value3;
  char text[kApiEventTextLength + 1];
  StorageMediaMeta media;  // CaptureComplete / VideoComplete (protocol v2 item fields)
};

struct ApiClientActivity {
  uint8_t webSocketClients;
  uint8_t bleClients;      // authenticated Bluetooth clients (BleLink: 0 or 1)
  bool requestSeen;        // any HTTP request since boot
  uint32_t lastRequestMs;  // valid when requestSeen
};

class ApiBridge {
 public:
  typedef void (*WakeFunction)(void* context);

  ApiBridge();
  ~ApiBridge();

  ApiBridge(const ApiBridge&) = delete;
  ApiBridge& operator=(const ApiBridge&) = delete;

  // Creates the semaphore. False if that failed (every call() then returns
  // Unavailable).
  bool begin();

  // ---- HTTP task ----
  // Hands `request` to the main loop and waits up to timeoutMs (including
  // the wait for another caller and for a busy slot). Returns
  // response.status, or Timeout / Unavailable (response then unspecified).
  // Callers on several tasks (HttpApi, BleLink) are served one at a time.
  ApiStatus call(const ApiRequest& request, ApiResponse& response, uint32_t timeoutMs);
  // Waits up to timeoutMs until no timed-out request still lends its buffer
  // to the main loop. A caller that writes a buffer BEFORE call() (HttpApi's
  // image upload) uses this first, so it never writes a buffer the main loop
  // is still filling for an abandoned request. False on timeout.
  bool waitForLentBuffer(uint32_t timeoutMs);
  bool readSnapshot(DeviceSnapshot& out) const;  // false until the first publish
  bool takeEvent(ApiEvent& out);
  // Called after each postEvent() (from the main loop) so the HTTP side can
  // schedule sending. The function must not block.
  void setEventWake(WakeFunction function, void* context);
  void noteRequest(uint32_t nowMs);
  void setWebSocketClients(uint8_t count);

  // ---- BleLink task ----
  // While a Bluetooth client is authenticated, every event is also queued
  // for it (its own ring, independent of the WebSocket ring).
  void setBleClient(bool connected);
  bool takeBleEvent(ApiEvent& out);

  // ---- main loop ----
  // The pending request, or null. A Capture request is left pending unless
  // allowCapture. The pointer stays valid until complete().
  ApiRequest* takeRequest(bool allowCapture);
  void complete(const ApiResponse& response);
  void publishSnapshot(const DeviceSnapshot& snapshot);
  // Queued for the WebSocket clients and for an authenticated Bluetooth
  // client; discarded when none is connected. When a ring is full its oldest
  // event is dropped (droppedEvents() counts both rings).
  void postEvent(const ApiEvent& event);

  // ---- either task ----
  ApiClientActivity clientActivity() const;
  uint32_t droppedEvents() const;

 private:
  enum class SlotState : uint8_t { Free, Pending, Taken, Done, Abandoned };

  ApiStatus callExclusive(const ApiRequest& request, ApiResponse& response, uint32_t start,
                          uint32_t limit);

  void* done_;     // SemaphoreHandle_t (binary): the slot owner's completion signal
  void* callers_;  // SemaphoreHandle_t (mutex): held by the one caller using the slot
  SlotState slotState_;
  ApiRequest slot_;
  ApiResponse response_;
  DeviceSnapshot snapshot_;
  ApiEvent events_[kApiEventQueueCapacity];
  size_t eventHead_;
  size_t eventCount_;
  uint32_t droppedEvents_;
  ApiEvent bleEvents_[kApiBleEventQueueCapacity];
  size_t bleHead_;
  size_t bleCount_;
  WakeFunction wake_;
  void* wakeContext_;
  ApiClientActivity activity_;
};

}  // namespace visionx
// END OF FILE: lib/ApiBridge/ApiBridge.h

// ================================================================================================
// FILE: lib/ApiFormat/Json.h
// ================================================================================================
// VisionX V1 - Module 20: minimal JSON writer and reader for the HTTP API.
//
// JsonWriter writes into a caller buffer, escapes strings, and records
// overflow instead of writing past the end (ok() is false afterwards; the
// buffer then holds a terminated but incomplete document that must not be
// sent). JsonReader looks up members of one top-level JSON object, which is
// all the small POST bodies need. No heap, no floating point, no exceptions.
// Pure C++11.

#include <stddef.h>
#include <stdint.h>

namespace visionx {

class JsonWriter {
 public:
  static constexpr uint8_t kMaxDepth = 16;

  JsonWriter(char* buffer, size_t capacity);

  void beginObject();
  void endObject();
  void beginArray();
  void endArray();
  void key(const char* name);  // inside an object, before each value

  void string(const char* value);  // null writes JSON null
  void integer(int64_t value);
  void unsignedInteger(uint64_t value);
  void boolean(bool value);
  void null();

  // key + value
  void fieldString(const char* name, const char* value);
  void fieldInt(const char* name, int64_t value);
  void fieldUint(const char* name, uint64_t value);
  void fieldBool(const char* name, bool value);
  void fieldNull(const char* name);

  bool ok() const;  // no overflow and every object/array closed
  size_t length() const;
  const char* c_str() const;

 private:
  void beforeValue();
  void writeQuoted(const char* value);
  void raw(const char* text);
  void rawChar(char c);

  char* buffer_;
  size_t capacity_;
  size_t length_;
  bool overflow_;
  uint8_t depth_;
  bool afterKey_;
  uint32_t hasItems_;  // bit d: the container at depth d already has an item
};

// Looks up `key` among the members of the top-level object in json[0..length).
// Every function returns false if the text is not a well-formed object (up to
// the member found), the key is missing, or the value has another type.
class JsonReader {
 public:
  // Decodes the string value into out (always terminated when capacity > 0);
  // \uXXXX escapes become UTF-8, an invalid surrogate becomes '?'.
  // *truncated (if not null) is set when the value did not fit.
  static bool getString(const char* json, size_t length, const char* key, char* out,
                        size_t capacity, bool* truncated);
  // An integer without fraction or exponent, within int64_t.
  static bool getInt(const char* json, size_t length, const char* key, int64_t& out);
  static bool getBool(const char* json, size_t length, const char* key, bool& out);
};

}  // namespace visionx
// END OF FILE: lib/ApiFormat/Json.h

// ================================================================================================
// FILE: lib/ApiFormat/EnumNames.h
// ================================================================================================
// VisionX V1 - Module 20: the firmware's enum values as the strings the HTTP
// API and the serial console use. Each name is the enumerator's own name
// (API.md: "enum values are sent as strings that use the firmware's own enum
// names"); a value outside the enum gives "Unknown". Static strings, never
// null. Pure C++11.

#include <stdint.h>


namespace visionx {

const char* cameraStateName(CameraState v);
const char* cameraErrorName(CameraError v);
const char* storageStateName(StorageState v);
const char* storageResultName(StorageResult v);
const char* storageCardTypeName(StorageCardType v);
const char* displayStateName(DisplayState v);
const char* displayErrorName(DisplayError v);
const char* touchStateName(TouchState v);
const char* touchErrorName(TouchError v);
const char* gestureStateName(GestureState v);
const char* gestureErrorName(GestureError v);
const char* commResultName(CommResult v);
const char* transitionResultName(TransitionResult v);
const char* wifiStateName(WiFiState v);
const char* wifiErrorName(WiFiError v);
const char* networkPolicyStateName(NetworkPolicyState v);
const char* internetStateName(InternetState v);
const char* setupPhaseName(SetupPhase v);

// "automatic", "phonePriority", "manual" (the API's spelling).
const char* networkModeName(NetworkMode v);
bool parseNetworkMode(const char* text, NetworkMode& out);

// The name of an ErrorRecord's code, interpreted by its source ("" for
// Controller, which has no code space of its own).
const char* errorCodeName(ErrorSource source, uint16_t code);

// "CAPTURE_COMPLETE", ... and "touch", "encoder", ...
const char* apiEventName(ApiEventType v);
const char* apiEventSourceName(ApiEventSource v);

// How a bridge result that is not Ok is reported, shared by HttpApi and
// BleLink: the HTTP status line, the error code and a message.
struct ApiStatusError {
  const char* httpStatus;  // "409 Conflict"
  const char* code;        // "Busy"
  const char* message;
};
ApiStatusError apiStatusError(ApiStatus v);

}  // namespace visionx
// END OF FILE: lib/ApiFormat/EnumNames.h

// ================================================================================================
// FILE: lib/ApiFormat/ApiJson.h
// ================================================================================================
// VisionX V1 - Module 20: JSON documents of the VisionX HTTP API v1 (API.md).
// Builders only: they read the values they are given and write them with
// JsonWriter; check writer.ok() before sending. Pure C++11.

#include <stddef.h>
#include <stdint.h>


namespace visionx {

constexpr uint8_t kApiVersion = config::kApiVersion;
// GET /api/info "features" (protocol v2): what this firmware implements.
constexpr const char* kApiFeatures[] = {"range", "crc32", "mediaIndex", "after", "analysisGuard"};

// The paging of a photo or video listing as requested. v1: before (0 =
// newest), newest first. v2 "after" (afterMode): ids above `after`, oldest
// first.
struct ListPage {
  uint32_t before;
  bool afterMode;
  uint32_t after;
  uint32_t limit;
};

// GET /api/status
void writeStatusJson(JsonWriter& w, const DeviceSnapshot& s, const ApiClientActivity& clients,
                     uint32_t nowMs);
// GET /api/network
void writeNetworkJson(JsonWriter& w, const NetworkInfo& info, const NetworkStatus& status);
// The paging arguments of GET /api/photos and /api/videos (and the BLE
// photos operation): has* = the argument was given, *Valid = it parsed
// (before 0-1000000, after 0-999999). Fills page.before / afterMode / after
// (not limit) and returns null, or returns the 400 InvalidArgument message:
// an invalid value, or before and after together.
const char* checkListPaging(MediaKind kind, bool hasBefore, bool beforeValid, uint32_t before,
                            bool hasAfter, bool afterValid, uint32_t after, ListPage& page);
// GET /api/photos
void writePhotoListJson(JsonWriter& w, const StorageImageInfo* photos, size_t count,
                        uint32_t total, const ListPage& page, bool more);
// GET /api/videos
void writeVideoListJson(JsonWriter& w, const StorageVideoInfo* videos, size_t count,
                        uint32_t total, const ListPage& page, bool more);
// {"id":..,"name":..,"sizeBytes":..,"crc32":..,"crcOffset":..,"capturedAt":..,"timeValid":..}
void writePhotoJson(JsonWriter& w, uint32_t sequence, const char* name, uint32_t sizeBytes,
                    const StorageMediaMeta& meta);
// WebSocket events
void writeEventJson(JsonWriter& w, const ApiEvent& e);
// The optional answer-window fields of POST /api/display (and the BLE display
// operation): answerId, firstPage, totalPages, page, manual (default true).
// Without answerId, `paging` is all zero (ordinary text) and nullptr is
// returned. Returns an error message for out-of-range values.
const char* readTextPaging(const char* json, size_t length, TextPaging& paging);
// The optional "requestId" of POST /api/display (and the BLE display
// operation): the ANALYZE_MEDIA request the text answers. 0 when absent;
// returns an error message when present but not 1-2147483647.
const char* readDisplayRequestId(const char* json, size_t length, uint32_t& requestId);

// DEVICE_CONNECTED. deviceId may be "" (written as null); cardId and bootId
// come from the snapshot (null when it is null or not yet valid).
void writeHelloJson(JsonWriter& w, uint32_t nowMs, const char* deviceId,
                    const DeviceSnapshot* snapshot);
// The members of GET /api/info (and the BLE info operation), without the
// enclosing braces: name, apiVersion, firmware, authRequired,
// pairingCodeExists, deviceId, cardId, bootId, displayWindowPages,
// displayTextMaxBytes, time, features. snapshot may be null (before the
// first one is published: cardId, bootId and time are then null).
void writeInfoFields(JsonWriter& w, bool paired, const char* deviceId,
                     const DeviceSnapshot* snapshot, uint32_t nowMs);
// The 8 lowercase hex digits of a bootId.
void formatBootId(uint32_t bootId, char (&out)[9]);
// {"error":{"code":..,"message":..}}
void writeErrorJson(JsonWriter& w, const char* code, const char* message);

// ---- Small response documents, shared by the HTTP handlers and the
// contract fixtures (test/native/test_contract) ----
// GET /api/info: {writeInfoFields}.
void writeInfoJson(JsonWriter& w, bool paired, const char* deviceId,
                   const DeviceSnapshot* snapshot, uint32_t nowMs);
// GET /: {"name","apiVersion","info":"/api/info"}.
void writeRootJson(JsonWriter& w);
// POST /api/capture (and the BLE capture operation): {"photo":{...}}.
void writeCaptureJson(JsonWriter& w, uint32_t id, const char* name, uint32_t sizeBytes,
                      const StorageMediaMeta& meta);
// POST /api/display: {"ok":true,"cleared","pages","truncatedOnDisplay"}.
void writeDisplayResultJson(JsonWriter& w, bool cleared, uint32_t pages, bool truncatedOnDisplay);
// POST /api/display/bitmap: {"ok":true,"pages"}.
void writeBitmapResultJson(JsonWriter& w, uint32_t pages);
// POST /api/video/start: {"recording":true,"durationMs"}.
void writeVideoStartJson(JsonWriter& w, uint32_t durationMs);
// {"ok":true}: POST /api/video/stop, /api/network/scan, /internet-check, /setup, ...
void writeOkJson(JsonWriter& w);
// POST /api/pair/show, 202: {"shownForMs"}.
void writePairShowJson(JsonWriter& w, uint32_t shownForMs);
// POST /api/network/mode: {"ok":true,"mode","manualSlot"} (slot used only for manual).
void writeNetworkModeJson(JsonWriter& w, NetworkMode mode, int64_t slot);

// Fixed WebSocket frames (string literals, so HttpApi can size arrays with them).
#define VISIONX_WS_AUTH_FAILED_JSON "{\"event\":\"AUTH_FAILED\"}"
#define VISIONX_WS_PONG_JSON "{\"event\":\"PONG\"}"

// Fixed HTTP errors that are not an ApiStatus (apiStatusError() covers
// those): status line, error.code and message, as HttpApi sends them.
extern const ApiStatusError kErrorUnauthorized;        // 401 + WWW-Authenticate
extern const ApiStatusError kErrorTooManyAttempts;     // 429 + Retry-After
extern const ApiStatusError kErrorNotPaired;           // 503
extern const ApiStatusError kErrorPairShownRecently;   // 429 TooManyRequests + Retry-After
extern const ApiStatusError kErrorStarting;            // 503
extern const ApiStatusError kErrorRangeNotSatisfiable; // 416 + Content-Range: bytes */size
extern const ApiStatusError kErrorPayloadTooLarge;     // 413
extern const ApiStatusError kErrorTextTooLong;         // 413
extern const ApiStatusError kErrorTextOnErrorScreen;   // 409 ErrorScreenActive (text)

// The body of POST /api/display, parsed exactly as HttpApi does: "text"
// (required, at most kApiMaxTextLength bytes), "durationMs" (0-600000),
// the answer-window fields (readTextPaging) and "requestId"
// (readDisplayRequestId). `request` must be zeroed by the caller; on success
// it holds type ShowText (ClearText for ""), text, arg0 = durationMs, paging
// and requestId, and true is returned. Otherwise `error` is the 400 / 413
// response to send.
bool parseDisplayRequest(const char* body, size_t length, ApiRequest& request,
                         ApiStatusError& error);

}  // namespace visionx
// END OF FILE: lib/ApiFormat/ApiJson.h

// ================================================================================================
// FILE: lib/ApiFormat/HttpRange.h
// ================================================================================================
// VisionX V1 - the Range request header of the media downloads (pure C++11,
// host-tested). GET /api/photos/{id} and /api/videos/{id} accept exactly one
// byte range:
//
//   bytes=N-     from N to the end
//   bytes=N-M    N to M inclusive (M past the end is cut to the end)
//
// Everything else (other units, suffix ranges "bytes=-N", several ranges,
// junk, numbers that do not fit) is ignored: the whole file is sent with
// 200, as if there were no Range header. A well-formed range that cannot be
// served (N >= size, or N > M) is answered with 416 and
// "Content-Range: bytes */<size>".

#include <stddef.h>
#include <stdint.h>

namespace visionx {

struct ByteRangeRequest {
  bool present;   // a single well-formed "bytes=N-" or "bytes=N-M"
  uint64_t first;
  bool hasLast;   // false for "bytes=N-"
  uint64_t last;
};

// Syntax only (the file size is not needed). header may be null (no Range
// header) and need not be NUL-terminated within `length`.
ByteRangeRequest parseRangeHeader(const char* header, size_t length);

enum class ByteRangeResult : uint8_t {
  Full,           // no usable Range: 200 with the whole file
  Partial,        // 206: bytes first..last (inclusive) of totalSize
  Unsatisfiable,  // 416 with "Content-Range: bytes */totalSize"
};

// The response for `request` on a file of totalSize bytes. On Partial,
// first <= last < totalSize.
ByteRangeResult resolveByteRange(const ByteRangeRequest& request, uint32_t totalSize,
                                 uint32_t& first, uint32_t& last);

}  // namespace visionx
// END OF FILE: lib/ApiFormat/HttpRange.h

// ================================================================================================
// FILE: lib/DeviceAuth/DeviceAuth.h
// ================================================================================================
// VisionX V1 - Module 23: DeviceAuth.
//
// The device's API token and the check of presented tokens, with a per-client
// rate limit. HttpApi uses it for every protected HTTP request and for the
// WebSocket handshake message.
//
// Token: 24 characters from a 32-character alphabet without look-alikes
// (no 0, 1, I, O), i.e. 120 random bits from IRandomSource (the ESP32-S3
// hardware RNG). Shown to people as "XXXX-XXXX-XXXX-XXXX-XXXX-XXXX"; checks
// accept any case and ignore '-' and spaces. Stored through ITokenStorage
// (NVS on the ESP32). It is never part of a URL, a log line or an error.
//
// Rate limit: per client (IPv4 address), the first kFreeAttempts wrong tokens
// cost nothing; each further one locks that client out for kBaseLockoutMs,
// doubling up to kMaxLockoutMs. A correct token clears the client's record.
// While locked out, presented tokens are not even compared.
//
// Pure C++11, no heap. Not thread-safe: the caller serializes access
// (HttpApi holds a spinlock around every call that touches the token).

#include <stddef.h>
#include <stdint.h>

namespace visionx {

class ITokenStorage {
 public:
  // Copies the stored token (terminated) into out; false if none is stored.
  virtual bool load(char* out, size_t capacity) = 0;
  virtual bool save(const char* token) = 0;

 protected:
  ~ITokenStorage() {}
};

class IRandomSource {
 public:
  virtual void fill(uint8_t* buffer, size_t length) = 0;

 protected:
  ~IRandomSource() {}
};

enum class AuthCheck : uint8_t {
  Ok,
  Missing,    // no token presented (not counted as a failure)
  Invalid,    // wrong or malformed token (counted)
  LockedOut,  // too many wrong tokens from this client; retry later
  NoToken,    // the device has no token yet (created with the first server start)
};

class DeviceAuth {
 public:
  static constexpr size_t kTokenLength = 24;
  static constexpr size_t kFormattedLength = 29;  // 6 groups of 4, 5 dashes
  static constexpr size_t kMaxPresentedLength = 64;
  static constexpr size_t kClientSlots = 8;
  static constexpr uint8_t kFreeAttempts = 5;
  static constexpr uint32_t kBaseLockoutMs = 30000;
  static constexpr uint32_t kMaxLockoutMs = 600000;

  DeviceAuth(ITokenStorage* storage, IRandomSource* random);
  ~DeviceAuth();  // wipes the token held in RAM

  DeviceAuth(const DeviceAuth&) = delete;
  DeviceAuth& operator=(const DeviceAuth&) = delete;

  // Loads the stored token, if there is a valid one. Does not create one.
  void begin();
  bool hasToken() const;

  // Makes a new random token into `out` (terminated) without applying it.
  void createToken(char (&out)[kTokenLength + 1]);
  // Saves `token` (must be a valid token) through the storage.
  bool persist(const char* token);
  // Makes `token` the active one and forgets every client record. Returns
  // false (nothing changed) for an invalid token.
  bool apply(const char* token);

  // The active token grouped for display; false if there is none.
  bool formatted(char (&out)[kFormattedLength + 1]) const;

  // Checks a presented token (length bytes, not necessarily terminated) for
  // client `clientId` (its IPv4 address; 0 if unknown).
  AuthCheck check(const char* presented, size_t length, uint32_t clientId, uint32_t nowMs);
  // Time left in the client's lockout; 0 when not locked out.
  uint32_t retryAfterMs(uint32_t clientId, uint32_t nowMs) const;

  // Canonical form of a presented token (upper case, separators removed).
  // False if it is not exactly kTokenLength alphabet characters.
  static bool normalize(const char* presented, size_t length, char (&out)[kTokenLength + 1]);
  static bool isValidToken(const char* token);

 private:
  struct ClientRecord {
    bool used;
    uint32_t clientId;
    uint8_t failures;
    // A lockout is its start and length (0 = none), compared as elapsed time
    // (unsigned now - start), which stays correct across millis() wrap-around.
    // An absolute deadline would read as "not reached" again 2^31 ms (24.8
    // days) after it passed.
    uint32_t lockStartMs;
    uint32_t lockMs;
    uint32_t lastSeenMs;
  };

  ClientRecord* recordFor(uint32_t clientId, uint32_t nowMs, bool create);

  ITokenStorage* storage_;
  IRandomSource* random_;
  bool hasToken_;
  char token_[kTokenLength + 1];
  ClientRecord clients_[kClientSlots];
};

}  // namespace visionx
// END OF FILE: lib/DeviceAuth/DeviceAuth.h

// ================================================================================================
// FILE: lib/DeviceAuth/EspAuthStorage.h
// ================================================================================================
// VisionX V1 - Module 23: ESP32 storage and randomness for DeviceAuth.
//
// PreferencesTokenStorage keeps the token in the NVS namespace "vx_auth"
// (key "token"). EspRandomSource uses esp_fill_random(), which is a true
// random source while the radio is on (HttpApi creates the token only after
// Wi-Fi has started). Definitions are built for the ESP32 target only.


namespace visionx {

class PreferencesTokenStorage : public ITokenStorage {
 public:
  bool load(char* out, size_t capacity) override;
  bool save(const char* token) override;
};

class EspRandomSource : public IRandomSource {
 public:
  void fill(uint8_t* buffer, size_t length) override;
};

// DeviceAuth is single-task. Every caller outside the main loop (HttpApi on
// the server task, BleLink on its worker task) and the main loop's own
// rotation and display calls hold this spinlock around RAM-only DeviceAuth
// operations (never around NVS writes).
void authLockEnter();
void authLockExit();

}  // namespace visionx
// END OF FILE: lib/DeviceAuth/EspAuthStorage.h

// ================================================================================================
// FILE: lib/HttpApi/SetupPage.h
// ================================================================================================
// VisionX V1 - Module 21: the Wi-Fi setup page (GET /setup), served only on
// the setup access point. Plain HTML and JavaScript stored in flash; it talks
// to /api/setup/* on the same origin and writes every SSID with textContent.
// Passwords are sent once (POST) and never shown or returned.

namespace visionx {

const char kSetupPage[] = R"VXPAGE(<!doctype html>
<html lang="en"><head><meta charset="utf-8">
<meta name="viewport" content="width=device-width,initial-scale=1">
<title>VisionX Wi-Fi setup</title>
<style>
:root{--bg:#f3f5f7;--card:#fff;--ink:#16202a;--muted:#5b6875;--line:#d5dce3;--accent:#1d6fe0;--ok:#17803d;--bad:#c3262f}
@media (prefers-color-scheme:dark){:root{--bg:#10151b;--card:#1a2129;--ink:#e6ebf0;--muted:#97a3b0;--line:#2b3540;--accent:#4b8df0;--ok:#4cc777;--bad:#ff6b72}}
*{box-sizing:border-box}body{margin:0;background:var(--bg);color:var(--ink);font:16px/1.45 system-ui,-apple-system,sans-serif}
main{max-width:520px;margin:0 auto;padding:16px;display:grid;gap:14px}
h1{font-size:20px;margin:4px 0}h2{font-size:16px;margin:0 0 8px}
section{background:var(--card);border:1px solid var(--line);border-radius:12px;padding:14px}
ul{list-style:none;margin:0;padding:0;display:grid;gap:6px}
li{display:flex;justify-content:space-between;align-items:center;gap:8px;padding:8px 10px;border:1px solid var(--line);border-radius:9px}
li .n{font-weight:600;overflow-wrap:anywhere}li .m{color:var(--muted);font-size:13px;white-space:nowrap}
button{font:inherit;font-weight:600;padding:9px 14px;border-radius:9px;border:1px solid var(--accent);background:var(--accent);color:#fff;cursor:pointer}
button.alt{background:transparent;color:var(--accent)}button.small{padding:5px 10px;font-size:14px}
label{display:block;margin:8px 0 4px;color:var(--muted);font-size:14px}
input[type=text],input[type=password]{width:100%;font:inherit;padding:9px 10px;border-radius:9px;border:1px solid var(--line);background:var(--bg);color:var(--ink)}
.check{display:flex;gap:8px;align-items:center;color:var(--ink);font-size:15px}
.row{display:flex;flex-wrap:wrap;gap:8px;margin-top:10px}
.msg{min-height:1.2em;font-size:14px;margin:8px 0 0}.ok{color:var(--ok)}.bad{color:var(--bad)}
.muted{color:var(--muted);font-size:14px;margin:6px 0 0}
</style></head><body><main>
<h1>VisionX Wi-Fi setup</h1>
<p class="muted">Add the networks the glasses should join. Passwords stay on the glasses and are never shown again.</p>
<section><h2>Networks nearby</h2><ul id="scan"></ul>
<div class="row"><button class="alt" id="rescan" type="button">Scan again</button></div>
<p class="muted">Scanning turns this setup network off for a few seconds. Your phone or computer reconnects to it afterwards (same name and password).</p></section>
<section><h2>Add a network</h2>
<label for="ssid">Network name (SSID)</label><input id="ssid" type="text" autocomplete="off" autocapitalize="off" spellcheck="false" maxlength="32">
<label for="pass">Password (leave empty for an open network)</label><input id="pass" type="password" autocomplete="new-password" maxlength="63">
<label class="check"><input id="phone" type="checkbox"> This is my phone's hotspot</label>
<div class="row"><button id="save" type="button">Save network</button></div><p id="msg" class="msg" role="status"></p></section>
<section><h2>Saved on the glasses</h2><ul id="saved"></ul></section>
<section><div class="row"><button id="finish" type="button">Done: join my network</button></div>
<p class="muted">The glasses close this setup network and join the best saved network.</p><p id="done" class="msg" role="status"></p></section>
</main><script>
(function(){
function $(i){return document.getElementById(i);}
function el(t,c,x){var e=document.createElement(t);if(c)e.className=c;if(x!==undefined)e.textContent=x;return e;}
function say(n,t,ok){n.textContent=t;n.className='msg '+(ok?'ok':'bad');}
function api(m,p,b){var o={method:m,headers:{'Accept':'application/json'}};if(b!==undefined){o.headers['Content-Type']='application/json';o.body=JSON.stringify(b);}
return fetch(p,o).then(function(r){return r.json().catch(function(){return {};}).then(function(j){if(!r.ok)throw new Error(j&&j.error&&j.error.message?j.error.message:'HTTP '+r.status);return j;});});}
function load(){api('GET','/api/setup/state').then(function(s){
var scan=$('scan');scan.textContent='';(s.scan&&s.scan.networks||[]).forEach(function(n){if(!n.ssid)return;var li=el('li');li.appendChild(el('span','n',n.ssid));
li.appendChild(el('span','m',n.rssiDbm+' dBm'+(n.secured?'':' open')+(n.saved?' saved':'')));li.addEventListener('click',function(){$('ssid').value=n.ssid;$('pass').focus();});scan.appendChild(li);});
if(!scan.children.length)scan.appendChild(el('li','m','No networks found. Type the name below or scan again.'));
var saved=$('saved');saved.textContent='';(s.saved||[]).forEach(function(n){var li=el('li');li.appendChild(el('span','n',n.ssid+(n.phoneHotspot?' (phone)':'')));
var b=el('button','alt small','Forget');b.type='button';b.addEventListener('click',function(){api('POST','/api/setup/delete',{slot:n.slot}).then(load,function(e){say($('msg'),e.message,false);});});li.appendChild(b);saved.appendChild(li);});
if(!saved.children.length)saved.appendChild(el('li','m','Nothing saved yet.'));
},function(e){say($('msg'),'Could not load: '+e.message,false);});}
$('save').addEventListener('click',function(){var ssid=$('ssid').value,pass=$('pass').value;
if(!ssid){say($('msg'),'Enter the network name.',false);return;}
if(pass&&(pass.length<8||pass.length>63)){say($('msg'),'A Wi-Fi password has 8 to 63 characters.',false);return;}
api('POST','/api/setup/networks',{ssid:ssid,password:pass,phoneHotspot:$('phone').checked}).then(function(){$('pass').value='';say($('msg'),'Saved "'+ssid+'".',true);load();},function(e){say($('msg'),e.message,false);});});
$('rescan').addEventListener('click',function(){api('POST','/api/setup/rescan').then(function(){say($('msg'),'Scanning. Reconnect to the setup network if needed, then reload this page.',true);},function(e){say($('msg'),e.message,false);});});
$('finish').addEventListener('click',function(){api('POST','/api/setup/finish').then(function(){say($('done'),'Setup closed. The glasses are joining your network; this page stops working now.',true);},function(e){say($('done'),e.message,false);});});
load();})();
</script></body></html>
)VXPAGE";

}  // namespace visionx
// END OF FILE: lib/HttpApi/SetupPage.h

// ================================================================================================
// FILE: lib/HttpApi/HttpApi.h
// ================================================================================================
// VisionX V1 - Module 21: HttpApi.
//
// The VisionX HTTP API v1 and WebSocket endpoint (API.md in the dashboard
// project), served by ESP-IDF's esp_http_server on config::kHttpPort:
//
//   GET  /                            device banner
//   GET  /api/status                  device, camera, storage, display, input, network, errors
//   GET  /api/network                 saved networks (no passphrases), last scan, mode
//   POST /api/network/mode            {"mode":"automatic"|"phonePriority"|"manual","slot":n}
//   POST /api/network/scan            scan now (still subject to the minimum scan interval)
//   POST /api/network/internet-check  ping test to the internet
//   GET  /api/photos?before=&limit=   photo list, newest first
//   GET  /api/photos/{id}             the JPEG, streamed from the card in 8 KB chunks
//   GET  /api/videos?before=&limit=   video list (MJPEG AVI), newest first, with metadata
//   GET  /api/videos/{id}             the AVI file, streamed in 8 KB chunks
//   POST /api/video/start             {"durationMs":n}: start a bounded recording
//   POST /api/video/stop              end the recording early
//   POST /api/display/bitmap          image pages for scripts the OLED font lacks
//   POST /api/capture                 take a photo (through the controller)
//   POST /api/display                 {"text":"...","durationMs":n[,"requestId":n]}: text on the OLED
//   POST /api/pair/show               public: show the pairing code on the OLED (never returned)
//   POST /api/network/setup           open the WPA2 setup network (website provisioning)
//   GET  /setup, /api/setup/state     setup page and its data   } only through the setup
//   POST /api/setup/networks|delete|rescan|finish                 } access point itself
//   GET  /ws                          WebSocket: device events
//   OPTIONS /*                        CORS preflight
//
// Authentication (DeviceAuth, Module 23): every endpoint except GET /,
// GET /api/info, POST /api/pair/show and OPTIONS needs "Authorization: Bearer <pairing code>".
// Wrong codes are rate-limited per client IP (401, then 429 with
// Retry-After). A WebSocket client must send {"type":"auth","token":"..."}
// within kAuthTimeoutMs after the handshake; until then it receives nothing
// and it is closed if the code is wrong or missing. The code never appears in
// a URL, a log line or an error message.
//
// CORS: only the origins in config::kDashboardOrigins get
// Access-Control-Allow-Origin (same-origin pages need none). CORS is not
// authentication. No endpoint accepts or returns a Wi-Fi passphrase.
//
// Handlers run in the server's own task and never call a manager: they read
// ApiBridge's snapshot or hand a request to the main loop through ApiBridge.
// The server task is pinned to core 0; the Arduino loop runs on core 1.
// The definitions (HttpApi.cpp) are built for the ESP32 target only.

#include <stddef.h>
#include <stdint.h>


namespace visionx {

class HttpApi {
 public:
  static constexpr uint8_t kMaxWebSocketClients = 4;
  static constexpr uint32_t kRequestTimeoutMs = 5000;
  static constexpr uint32_t kCaptureTimeoutMs = 18000;
  static constexpr uint32_t kAuthTimeoutMs = 5000;  // WebSocket: time to send the auth message

  HttpApi(ApiBridge& bridge, DeviceAuth& auth);
  ~HttpApi();

  HttpApi(const HttpApi&) = delete;
  HttpApi& operator=(const HttpApi&) = delete;

  // Starts the server (needs the TCP/IP stack, which WiFiManager starts).
  // True if it is running. Calling it again while running returns true.
  bool begin(uint16_t port);
  bool running() const;
  void end();

  // Main loop. Loads the stored pairing code (call once at startup). begin()
  // creates one if none exists: by then Wi-Fi is on, so the hardware RNG is
  // a true random source.
  void prepare();
  // The pairing code grouped for display; false if none exists yet.
  bool pairingCode(char (&out)[DeviceAuth::kFormattedLength + 1]);
  // Replaces the pairing code (saved to NVS first) and closes every
  // WebSocket session, so every paired dashboard must pair again. False if
  // the new code could not be saved (the old one stays valid).
  bool rotateToken();

 private:
  friend struct HttpApiAccess;

  void addClient(int fd);
  void removeClient(int fd);
  bool authenticateClient(int fd, const char* token, size_t length, uint32_t clientId);
  void closeExpiredClients(uint32_t nowMs);
  bool ensureToken();
  void publishClientCount();
  void queueWork();
  void sendPending();
  void sendToClients(const char* text, size_t length);

  ApiBridge& bridge_;
  DeviceAuth& auth_;
  void* server_;  // httpd_handle_t
  int clientFds_[kMaxWebSocketClients];
  bool authed_[kMaxWebSocketClients];          // sent a valid pairing code
  uint32_t authDeadlineMs_[kMaxWebSocketClients];
  bool helloPending_[kMaxWebSocketClients];
  bool workQueued_;
  bool closeAllPending_;  // rotateToken(): end every session in the server task
};

}  // namespace visionx
// END OF FILE: lib/HttpApi/HttpApi.h

// ================================================================================================
// FILE: lib/BleLink/BleFraming.h
// ================================================================================================
// VisionX V1 - Module 24a: BLE message framing ("VXB2", framing version 2).
//
// A GATT write or notification carries one frame; frames carry pieces of one
// message (UTF-8 JSON). The companion website implements the same rules
// (src/transport/ble/framing.ts); both are tested with the same vectors.
//
//   byte 0     (version << 4) | flags   version 2; flags: bit 0 START, bit 1 END;
//                                       bits 2-3 reserved (0)
//   byte 1     message counter          the same in every frame of one message
//   bytes 2-3  fragment index           big-endian; 0 in the START frame, then
//                                       +1 per frame (at most 65,536 frames)
//   4..n       payload                  at least 1 byte
//
// A message is the payloads from a START frame (index 0) to the next END
// frame, with consecutive indices (one frame can be both START and END).
// The receiver drops the partial message on: a continuation without its
// START or with another counter (OutOfSequence), an index ahead of the next
// one (Missing: a fragment was lost or arrives late), an index behind it or a
// repeated START (Duplicate), a reserved bit or a START with index != 0
// (BadHeader), another version, or a message longer than its buffer. Later
// frames of a message dropped this way are Discarded quietly (one error per
// message, not one per frame), until the next START.
//
// Version 1 (2-byte header, no index) is not accepted: it cannot show a lost
// middle frame. The Info characteristic reports "framing":2 so the website
// can refuse a firmware with another framing. Pure C++11, no heap.

#include <stddef.h>
#include <stdint.h>

namespace visionx {
namespace ble {

constexpr uint8_t kFrameVersion = 2;
constexpr uint8_t kFlagStart = 0x01;
constexpr uint8_t kFlagEnd = 0x02;
constexpr size_t kFrameHeaderSize = 4;
constexpr size_t kMaxFragments = 65536;  // 16-bit fragment index
// A frame is one ATT attribute value: at most 512 bytes (Bluetooth Core,
// Vol 3 Part F 3.2.9) and at most ATT_MTU - 3 in one write or notification.
// Both directions use the same limit, header included.
constexpr size_t kMaxFrame = 512;
constexpr size_t kDefaultFrame = 20;  // ATT_MTU 23, before any exchange

// The largest frame for a negotiated ATT_MTU: min(mtu - 3, kMaxFrame), or
// kDefaultFrame for an MTU below the 23-byte minimum.
size_t maxFrameForMtu(uint16_t mtu);

enum class FeedResult : uint8_t {
  Partial,        // stored; more frames follow
  Message,        // a complete message is in data()/length()
  BadHeader,      // shorter than 5 bytes, a reserved bit set, or a START with index != 0
  BadVersion,
  OutOfSequence,  // a continuation without its START, or another counter
  Missing,        // an index ahead of the next one: a fragment was lost or is late
  Duplicate,      // an index behind the next one, or the START of the message again
  TooLarge,       // the message does not fit the buffer
  Discarded,      // a later frame of a message already dropped (no new error)
};

class Reassembler {
 public:
  Reassembler(uint8_t* buffer, size_t capacity);

  FeedResult feed(const uint8_t* frame, size_t length);
  // The last complete message (valid after Message until the next feed()).
  const uint8_t* data() const { return buffer_; }
  size_t length() const { return length_; }
  bool inProgress() const { return active_; }
  // Forgets everything, including which message was dropped.
  void reset();
  // Drops the partial message (frames of it were lost elsewhere, e.g. a full
  // queue); its later frames are Discarded.
  void abandon();

 private:
  FeedResult drop(FeedResult why, uint8_t counter);

  uint8_t* buffer_;
  size_t capacity_;
  size_t length_;
  bool active_;
  uint8_t counter_;
  uint32_t nextIndex_;
  bool discarding_;
  uint8_t discardCounter_;
};

// Frames needed for a message with frames of at most maxFrame bytes;
// 0 when the message is empty, maxFrame leaves no room for payload, or the
// message would need more than kMaxFragments frames.
size_t frameCount(size_t messageLength, size_t maxFrame);

// Writes frame `index` of the message into out and returns its length, or 0
// if the arguments are invalid or out is too small.
size_t buildFrame(const uint8_t* message, size_t messageLength, size_t index, size_t maxFrame,
                  uint8_t counter, uint8_t* out, size_t outCapacity);

}  // namespace ble
}  // namespace visionx
// END OF FILE: lib/BleLink/BleFraming.h

// ================================================================================================
// FILE: lib/BleLink/BleTransfer.h
// ================================================================================================
// VisionX V1 - Module 24d: moving BleFraming frames through the link (pure C++11).
//
// Outbound (worker task): sendFramedMessage() sends a message frame by frame
// and tries each frame up to `attempts` times. When a frame still fails, the
// rest of the message is not sent: a receiver never gets a continuation after
// a gap. The receiver drops the partial message when the next message's START
// arrives (or, on the firmware side, after a timeout).
//
// Inbound: the Bluetooth task copies each written frame into a queue with
// InboundWriter, without waiting. A frame that does not fit (queue full, or
// an invalid length) is dropped and counted. Every queued frame carries the
// drop count at the time it was queued, so InboundReader (worker task) sees
// exactly where frames went missing and abandons the partial message there,
// before it could be completed from the frames around the gap. The fragment
// index (BleFraming) catches the same gaps; the drop count also catches a
// lost last frame and lets the worker answer at once.

#include <stddef.h>
#include <stdint.h>

#include <atomic>


namespace visionx {
namespace ble {

// ---- Outbound ----

class IFrameSink {
 public:
  virtual ~IFrameSink() {}
  virtual bool linkUp() = 0;
  // One attempt; true when the Bluetooth stack accepted the frame.
  virtual bool sendFrame(const uint8_t* frame, size_t length) = 0;
  virtual void afterFailedAttempt() = 0;  // e.g. wait for the stack to drain
  virtual void betweenFrames() = 0;
};

enum class SendResult : uint8_t {
  Sent,         // every frame accepted
  FrameFailed,  // frame `failedFrame` failed every attempt; later frames not sent
  LinkDown,     // the link ended; later frames not sent
  Invalid,      // empty message, or no frame could be built
};

struct SendReport {
  SendResult result;
  size_t frames;        // frames in the message
  size_t framesSent;    // frames accepted (0..frames)
  size_t failedFrame;   // index of the frame that failed (FrameFailed only)
};

// frame/frameCapacity: scratch for one frame (at least maxFrame bytes).
SendReport sendFramedMessage(const uint8_t* message, size_t length, size_t maxFrame,
                             uint8_t counter, int attempts, uint8_t* frame, size_t frameCapacity,
                             IFrameSink& sink);

// ---- Inbound ----

struct InboundFrame {
  uint16_t length;
  uint32_t dropsBefore;  // frames dropped before this one was queued
  uint8_t data[kMaxFrame];
};

class IInboundQueue {
 public:
  virtual ~IInboundQueue() {}
  virtual bool tryPush(const InboundFrame& frame) = 0;  // must not block
};

// Bluetooth task. One writer, one task. dropped() may be read from any task:
// the count is a lock-free atomic (never torn, never blocks the callback).
class InboundWriter {
 public:
  InboundWriter();
  // Queues a copy of the frame (the scratch copy is wiped afterwards: frames
  // can hold the pairing code). False, and the drop counted, if it was not
  // queued.
  bool write(const uint8_t* data, size_t length, IInboundQueue& queue);
  uint32_t dropped() const { return dropped_.load(std::memory_order_relaxed); }

 private:
  InboundFrame scratch_;
  std::atomic<uint32_t> dropped_;  // read by other tasks
};

struct InboundResult {
  bool framesLost;  // frames were dropped just before this one (partial abandoned)
  FeedResult fed;   // this frame's result, after that
};

// Worker task.
class InboundReader {
 public:
  InboundReader(uint8_t* buffer, size_t capacity);
  InboundResult take(const InboundFrame& frame);
  // The queue is empty: true (and the partial abandoned) when frames were
  // dropped after the last frame taken.
  bool checkIdle(uint32_t droppedNow);
  // Link ended: forget the message; drops so far are not reported later.
  void reset(uint32_t droppedNow);
  Reassembler& reassembler() { return reassembler_; }

 private:
  bool newDrops(uint32_t dropped);

  Reassembler reassembler_;
  uint32_t seenDrops_;
};

// The Bluetooth callback must not wait on a lock: a 32-bit atomic has to be
// lock-free on every target (it is on the ESP32-S3 and on the host).
static_assert(ATOMIC_INT_LOCK_FREE == 2 && sizeof(unsigned int) == sizeof(uint32_t),
              "InboundWriter needs a lock-free 32-bit atomic");

}  // namespace ble
}  // namespace visionx
// END OF FILE: lib/BleLink/BleTransfer.h

// ================================================================================================
// FILE: lib/BleLink/BleSession.h
// ================================================================================================
// VisionX V1 - Module 24b: the BLE request protocol (pure C++11).
//
// One authenticated Bluetooth client at a time. Requests and responses are
// UTF-8 JSON messages carried by BleFraming:
//
//   request   {"v":1,"id":7,"op":"display","text":"Hi","durationMs":5000}
//   response  {"id":7,"ok":true,"result":{...}}
//             {"id":7,"ok":false,"status":409,"error":{"code":"Busy","message":"..."}}
//   event     {"event":"CAPTURE_COMPLETE",...}   (the WebSocket event JSON)
//
// Operations: info, auth, ping (allowed before authentication); status,
// capture, display, videoStart, videoStop, photos (after it). Results and
// error codes are those of the HTTP API (same JSON writers, same
// apiStatusError() table), so a client can share its parsing code.
//
// Authentication uses the HTTP API's pairing code (DeviceAuth through the
// backend). The presented code is kept for the session and checked again
// before every command, so `auth new` ends a Bluetooth session too. It is
// wiped when the link ends. Never logged.

#include <stddef.h>
#include <stdint.h>


namespace visionx {

constexpr uint8_t kBleProtocolVersion = 1;
constexpr size_t kBlePhotoListLimit = 10;

// Writes "protocol" (this JSON request protocol, kBleProtocolVersion) and
// "framing" (BleFraming's ble::kFrameVersion), two separate versions. Used by
// both the session's info response and the GATT Info characteristic, so the
// two always report the same values.
void writeBleVersionFields(JsonWriter& w);

// What BleSession needs from the firmware; BleLink implements it with
// ApiBridge and DeviceAuth, tests with a fake.
class IBleBackend {
 public:
  virtual ~IBleBackend() {}
  virtual ApiStatus call(const ApiRequest& request, ApiResponse& response, uint32_t timeoutMs) = 0;
  virtual bool readSnapshot(DeviceSnapshot& out) = 0;
  virtual ApiClientActivity clientActivity() = 0;
  virtual bool hasToken() = 0;
  virtual AuthCheck checkToken(const char* token, size_t length, uint32_t nowMs) = 0;
  virtual uint32_t retryAfterMs(uint32_t nowMs) = 0;
  // An authenticated client exists (events are queued for it) or not.
  virtual void setSubscribed(bool subscribed) = 0;
};

class BleSession {
 public:
  static constexpr uint32_t kRequestTimeoutMs = 5000;   // as HttpApi
  static constexpr uint32_t kCaptureTimeoutMs = 18000;  // as HttpApi

  explicit BleSession(IBleBackend& backend);

  BleSession(const BleSession&) = delete;
  BleSession& operator=(const BleSession&) = delete;

  // Handles one complete request message. Writes the response into out and
  // returns its length (0 only if out is too small for any response).
  // *justAuthenticated (if not null) is set when this request authenticated
  // the session (the caller then sends the DEVICE_CONNECTED event).
  size_t handle(const char* request, size_t length, uint32_t nowMs, char* out, size_t capacity,
                bool* justAuthenticated);

  bool authenticated() const { return authenticated_; }

  // Checks the stored code again (BleLink calls this before forwarding
  // events, so `auth new` also stops the event stream of a client that sends
  // no commands). False, and the session reset, when it is no longer valid.
  bool revalidate(uint32_t nowMs) { return stillAuthorized(nowMs); }

  // The link ended: forget the session and wipe the stored code.
  void reset();

 private:
  bool stillAuthorized(uint32_t nowMs);

  IBleBackend& backend_;
  bool authenticated_;
  char token_[DeviceAuth::kMaxPresentedLength + 1];
  size_t tokenLength_;
  ApiRequest request_;
  StorageImageInfo photos_[kBlePhotoListLimit];
};

}  // namespace visionx
// END OF FILE: lib/BleLink/BleSession.h

// ================================================================================================
// FILE: lib/BleLink/BleStartup.h
// ================================================================================================
// VisionX V1 - Module 24c: the order in which BleLink starts (pure C++11).
//
//   1. the request worker task (idle until frames arrive)
//   2. the Bluetooth stack (controller + Bluedroid), checked to be running
//   3. the GATT server, service and characteristics
//   4. advertising, last
//
// Nothing is advertised unless every earlier step succeeded, so a phone never
// sees a VisionX service that cannot answer. A failure undoes what it can:
// the worker is deleted when the stack or the service could not be set up.
// The Bluetooth stack itself is not torn down after a failed service step
// (the Arduino BLE library cannot be initialized again in the same boot);
// it then runs without a service and without advertising. BleLink is started
// at most once per boot (main.cpp), so there is no retry.

#include <stdint.h>

namespace visionx {

class IBleStartupSteps {
 public:
  virtual ~IBleStartupSteps() {}
  virtual bool createWorker() = 0;
  virtual void deleteWorker() = 0;
  virtual bool startStack() = 0;    // true only if the stack actually runs
  virtual bool buildService() = 0;  // GATT server, service, characteristics, started
  virtual void startAdvertising() = 0;
};

enum class BleStartupResult : uint8_t {
  Started,
  WorkerFailed,   // no task: nothing else was touched
  StackFailed,    // controller or Bluedroid did not start; worker deleted
  ServiceFailed,  // GATT service not created; worker deleted, not advertising
};

BleStartupResult runBleStartup(IBleStartupSteps& steps);

// For the serial log and BleLinkStatus.notStartedReason ("" for Started).
const char* bleStartupFailureText(BleStartupResult result);

}  // namespace visionx
// END OF FILE: lib/BleLink/BleStartup.h

// ================================================================================================
// FILE: lib/BleLink/BleLink.h
// ================================================================================================
// VisionX V1 - Module 24: Bluetooth LE link (GATT server).
//
// An additive transport next to Wi-Fi. It serves BleSession requests (status,
// capture, OLED text, video start/stop, photo list) through the same
// ApiBridge as the HTTP API, so the controller handles a Bluetooth command
// exactly like an HTTP one. Media files are not transferred over BLE.
//
// GATT service 06dacb59-9c74-4e1e-b56a-25455179ed5a:
//   Info     12eeae5a-9ed6-46d0-8c43-e27e7eb1910b  read (no encryption): JSON
//            {"name","firmware","protocol","framing","mtu","service":"VisionX"}
//            (protocol: BleSession JSON version; framing: BleFraming version)
//   Request  d49d89fc-1f3e-4322-8cdc-8bd157ad8102  write: BleFraming frames
//   Response 01e1018a-01f9-42dd-815a-d7e837ef3c17  notify: BleFraming frames
//            (responses and events)
// Request and Response require an encrypted link (with MITM protection when
// config::kBleRequireMitm): the passkey is shown on the OLED.
//
// Threads: Bluedroid callbacks only copy data into a queue, set flags, or
// (Info reads) refresh the Info value they are about to send; a worker task
// (core 0, low priority) reassembles, handles requests (blocking on
// ApiBridge like the HTTP task does) and sends notifications; the main loop
// calls update() to show pairing passkeys on the OLED. One client at a time.
// Built for the ESP32 target only.

#include <stddef.h>
#include <stdint.h>


namespace visionx {

struct BleLinkStatus {
  bool started;           // GATT server running
  bool connected;         // a central is connected
  bool authenticated;     // it presented the pairing code
  uint16_t mtu;           // negotiated ATT MTU (23 until changed)
  uint32_t freeHeapBefore;  // internal heap before BLE init (bytes)
  uint32_t freeHeapAfter;   // after init
  const char* notStartedReason;  // static string; "" when started
  // Diagnostics since boot (BleTransfer).
  uint32_t rxFramesDropped;    // written frames not queued (queue full or bad length)
  uint32_t rxFramingErrors;    // messages refused by the reassembler
  uint32_t txMessagesAborted;  // messages ended early: a frame failed every attempt
  uint16_t txLastFailedFrame;  // index of the last frame that failed
};

class BleLink : private IBleStartupSteps {
 public:
  BleLink(ApiBridge& bridge, DeviceAuth& auth);

  BleLink(const BleLink&) = delete;
  BleLink& operator=(const BleLink&) = delete;

  // Main loop, once, after the controller started the HTTP server (main.cpp
  // waits for HttpApi::running(), so Wi-Fi is up too).
  // Starts nothing (and returns false) when disabled in config.h or when the
  // free internal heap is below config::kBleMinFreeInternalHeap. Otherwise
  // runs BleStartup's order (worker, stack, service, advertising last) and
  // undoes the worker and allocations if a step fails; status() then says
  // which step.
  bool begin();
  // Main loop: shows a pending pairing passkey or pairing result on the OLED.
  void update(DisplayManager& display, uint32_t nowMs);
  BleLinkStatus status() const;

  // Called by the GATT callbacks and the worker (implementation details).
  void onConnect(uint16_t connId);
  void onDisconnect();
  void onMtu(uint16_t mtu);
  void onWrite(const uint8_t* data, size_t length);
  void onPasskey(uint32_t passkey);
  void onPairingResult(bool success);
  // Info value with the current MTU: in begin(), then on the Bluetooth task
  // when a client reads it.
  void refreshInfo();

 private:
  static void workerEntry(void* self);
  void worker();
  void sendMessage(const char* message, size_t length);

  // IBleStartupSteps
  bool createWorker() override;
  void deleteWorker() override;
  bool startStack() override;
  bool buildService() override;
  void startAdvertising() override;
  void releaseSession();

  ApiBridge& bridge_;
  DeviceAuth& auth_;
  void* queue_;      // QueueHandle_t of inbound frames
  void* worker_;     // TaskHandle_t of the request worker
  void* server_;     // BLEServer*
  void* response_;   // BLECharacteristic* (notify)
  void* info_;       // BLECharacteristic* (read)
  volatile bool started_;
  volatile bool connected_;
  volatile bool authenticated_;
  volatile bool linkLost_;  // the worker must reset the session
  volatile uint16_t mtu_;
  volatile uint32_t passkey_;  // 0 = none pending
  volatile bool passkeyPending_;
  volatile int8_t pairingResult_;  // -1 none, 0 failed, 1 ok
  uint32_t heapBefore_;
  uint32_t heapAfter_;
  const char* notStarted_;
  uint8_t counter_;
  // Written by the worker task, copied by status(); always under gStatsLock
  // (BleLink.cpp), so a snapshot never pairs an abort count with another
  // abort's frame index.
  uint32_t rxFramingErrors_;
  uint32_t txAborted_;
  uint16_t txLastFailedFrame_;
};

}  // namespace visionx
// END OF FILE: lib/BleLink/BleLink.h

// ================================================================================================
// FILE: lib/DeviceConsole/DeviceConsole.h
// ================================================================================================
// VisionX V1 - Module 22: DeviceConsole.
//
// The USB serial console (115200 baud, `pio device monitor`): a timestamped
// event log and a small command line for provisioning Wi-Fi networks and
// reading the device status. It is the only module that uses Serial.
//
//   help                         list the commands
//   status                       device, storage, camera, network summary
//   errors                       recent error records
//   wifi list                    saved networks (SSID and flags, never passphrases)
//   wifi scan                    scan and list visible networks with numbers
//   wifi add <n> [phone]         save network <n> from the last scan list; asks for the
//                                password without echoing it
//   wifi add                     type the SSID, then the password
//   wifi del <slot>              forget a saved network
//   wifi phone <slot> on|off     mark / unmark a saved network as the phone hotspot
//   wifi mode auto|phone         selection mode
//   wifi mode manual <slot>
//   wifi check                   internet reachability test (ping)
//   wifi setup [stop]            open (close) the WPA2 setup network for website provisioning
//   wifi forget-all              forget every network (asks for "yes")
//   auth show                    print the dashboard pairing code (explicit local request)
//   auth new                     replace the pairing code; every dashboard must pair
//                                again (asks for "yes")
//
// Passphrases are read character by character, echoed as '*', handed to
// NetworkStore and wiped from the console's buffers; they are never printed
// or logged. Prefer "wifi add <n>" for SSIDs with unusual characters (for
// example a phone hotspot named with a typographic apostrophe), so the
// exact SSID bytes come from the scan.
//
// Output never blocks: the TX timeout is 0 and a line that does not fit the
// USB buffer is dropped (droppedLines()). Input is polled in update().
// The definitions (DeviceConsole.cpp) are built for the ESP32 target only.

#include <stddef.h>
#include <stdint.h>


namespace visionx {

class DeviceConsole {
 public:
  static constexpr uint32_t kBaudRate = 115200;
  static constexpr size_t kLineLength = 96;

  DeviceConsole(NetworkSupervisor& network, ApiBridge& api, HttpApi& http);

  DeviceConsole(const DeviceConsole&) = delete;
  DeviceConsole& operator=(const DeviceConsole&) = delete;

  void begin();
  // Reads pending input and runs at most one command. Never blocks.
  void update(uint32_t nowMs);

  // One log line, prefixed with the uptime. Never pass a passphrase.
  void log(const char* format, ...) __attribute__((format(printf, 2, 3)));

  uint32_t droppedLines() const;

 private:
  enum class InputMode : uint8_t { Command, Ssid, Password, ConfirmForgetAll, ConfirmNewToken };

  void handleLine(uint32_t nowMs);
  void runCommand(char* line, uint32_t nowMs);
  void wifiCommand(char* args, uint32_t nowMs);
  void authCommand(char* args);
  void startAdd(const char* ssid, bool phone, bool openAllowed);
  void finishAdd();
  void printStatus(uint32_t nowMs);
  void printErrors();
  void printSaved();
  void printScan();
  void print(const char* format, ...) __attribute__((format(printf, 2, 3)));
  void write(const char* text, size_t length);
  void prompt();

  NetworkSupervisor& network_;
  ApiBridge& api_;
  HttpApi& http_;
  bool started_;
  InputMode mode_;
  char line_[kLineLength + 1];
  size_t lineLength_;
  bool lastWasCr_;
  char pendingSsid_[NetworkStore::kMaxSsidLength + 1];
  bool pendingPhone_;
  bool pendingOpenAllowed_;
  char password_[NetworkStore::kMaxPassphraseLength + 2];
  size_t passwordLength_;
  bool passwordTooLong_;
  bool waitingForScan_;
  uint32_t scanIdBefore_;
  uint32_t scanRequestMs_;
  uint32_t droppedLines_;
};

}  // namespace visionx
// END OF FILE: lib/DeviceConsole/DeviceConsole.h

// ================================================================================================
// FILE: lib/VisionXController/VisionXController.h
// ================================================================================================
// VisionX V1 - Module 13: VisionXController.
//
// The application orchestration layer. It owns no manager: main.cpp
// constructs every module and passes references in ControllerModules (the
// architecture rule "only main.cpp constructs and wires modules"). The
// controller decides, through StateMachine, what may happen, performs it
// through the responsible manager, and reports real outcomes back
// (StateMachine events, PhoneLink completions, display).
//
// Network side: NetworkSupervisor (Module 18) keeps Wi-Fi connected; the
// controller starts HttpApi (Module 21) after the first connection, serves
// the HTTP/WebSocket requests that ApiBridge (Module 19) hands over (one per
// update), publishes the device snapshot every kSnapshotIntervalMs and posts
// device events for the dashboard. Every request still goes through the
// same StateMachine rules as a touch or encoder request. DeviceConsole
// (Module 22) logs events over USB.
//
// Not here: camera, storage, protocol, radio or input logic (their modules),
// battery (BatteryManager is deferred). Failures are reported to
// ErrorManager (Module 14), which only records them.
//
// Pure C++11 (manager headers only, no Arduino/ESP-IDF calls of its own), no
// heap, no tasks. Not thread-safe: begin() and update() run in the main loop.

#include <stddef.h>
#include <stdint.h>


namespace visionx {

// References to the modules main.cpp owns. They must outlive the controller;
// nothing else may drive them while the controller is in use.
struct ControllerModules {
  DisplayManager& display;
  EncoderManager& encoder;
  TouchManager& touch;
  TouchGesture& gestures;
  CameraManager& camera;
  StorageManager& storage;
  CommunicationManager& comm;
  StateMachine& states;
  PhoneLink& phone;
  ErrorManager& errors;
  OledBackend& oled;
  NetworkSupervisor& network;
  ApiBridge& api;
  HttpApi& http;
  DeviceConsole& console;
};

// Memory and task-stack readings for GET /api/status (SystemDiagnostics).
// main.cpp supplies the ESP32 implementation; the controller adds its own
// loop measurements. Optional: without one the memory values are "unknown".
class IDiagnosticsSource {
 public:
  // Fills the memory and stack fields of `d` (and sets d.memoryValid). Called
  // from the main loop, at most once per kDiagnosticsIntervalMs.
  virtual void read(SystemDiagnostics& d) = 0;

 protected:
  ~IDiagnosticsSource() {}
};

// UTC wall-clock time for capturedAt and the time fields (protocol v2).
// main.cpp supplies the SNTP-backed ESP32 implementation. Optional: without
// one, capturedAt is null and time.valid is false. The device never invents
// a time.
class IWallClock {
 public:
  // True and `epochMs` set only when the clock is valid (synchronised, past
  // 2024-01-01; see Common/WallClock.h). Called from the main loop.
  virtual bool epochMs(uint64_t& epochMs) = 0;

 protected:
  ~IWallClock() {}
};

// Why the controller entered Fault (its own policy; see README).
enum class FaultReason : uint8_t {
  None,
  CameraInit,     // CameraManager::begin() failed (see cameraInitError)
  StorageInit,    // StorageManager::begin() failed (see storageInitResult)
  StorageMedia,   // a save reported StorageResult::MediaError
  StateMismatch,  // StateMachine refused an event the controller's flow requires
};

struct ControllerStatus {
  bool started;                 // begin() has run
  OperatingState state;         // StateMachine state
  FaultReason faultReason;      // None unless state is Fault
  DisplayError displayInitError;
  TouchError touchInitError;
  GestureError gestureInitError;
  CameraError cameraInitError;
  StorageResult storageInitResult;
  CameraError lastCaptureError;   // last captureJpeg() result
  StorageResult lastSaveResult;   // last saveJpeg() result
  uint32_t photosSaved;           // counters saturate
  uint32_t captureFailures;
  uint32_t saveFailures;
  uint32_t requestsRejected;      // local or phone requests refused by StateMachine
  uint32_t responsesDropped;      // phone responses CommunicationManager refused permanently
  uint32_t unexpectedTransitions; // StateMachine refused an event the flow requires (incl. FatalError)
  bool phoneCompletionPending;    // a phone outcome waits for a free PhoneLink slot
  bool httpRunning;               // HttpApi started (after the first Wi-Fi connection)
  uint32_t analyzeRequests;       // encoder long presses sent to the companion (this boot)
  uint32_t answerPageRequests;    // answer windows requested by scrolling past one
  bool analyzeInFlight;           // an ANALYZE_MEDIA request awaits its answer
  uint32_t analyzeInFlightId;     // its requestId (0 = none)
  uint32_t analyzeIgnored;        // long presses ignored while one was in flight
  uint32_t bootId;                // random per boot (setBootId())
  uint32_t loopMaxMs;             // longest gap between two update() calls since begin()
  uint32_t loopStalls;            // gaps longer than kLoopStallMs
};

class VisionXController {
 public:
  // Receive buffer for incoming phone messages (largest phone->device message
  // in protocol v1 is 7 bytes).
  static constexpr size_t kRxBufferSize = 64;
  static constexpr uint32_t kSavedMessageMs = 2000;  // "Saved ..." message on the display
  static constexpr uint32_t kHintMessageMs = 2500;   // control hints ("Hold 1 s ...")
  // "AI request sent" stays until the companion answers, and the in-flight
  // guard (further long presses ignored) lasts at most this long.
  static constexpr uint32_t kAnalyzeNoteMs = config::kAnalyzeTimeoutMs;
  static constexpr uint32_t kNetworkMessageMs = 3000;  // "WiFi: ..." message on the display
  static constexpr uint32_t kSnapshotIntervalMs = 250;  // ApiBridge snapshot refresh
  // Encoder button: a press released before this is a click (no action in
  // any state); a press held this long is a long press (recovery in Fault,
  // otherwise an AI analysis request for the recent media, ANALYZE_MEDIA).
  // Software starting values, not measured.
  static constexpr uint32_t kEncoderLongPressMs = 800;
  // Scrolling past an answer window asks the companion for the next one; the
  // same page is asked for again only after this long (no request storms).
  static constexpr uint32_t kPageRequestRetryMs = 1500;
  // The recording indicator ("REC 0:12") is redrawn this often.
  static constexpr uint32_t kRecordIndicatorMs = 1000;
  static constexpr uint32_t kPairingCodeMs = 60000;  // pairing code on the display
  // POST /api/pair/show: the code is shown again at most this often.
  static constexpr uint32_t kPairShowIntervalMs = 15000;
  // A main-loop iteration longer than this counts as a stall (diagnostics).
  static constexpr uint32_t kLoopStallMs = 200;
  // The diagnostics source is read at most this often.
  static constexpr uint32_t kDiagnosticsIntervalMs = 1000;
  // Upper bound of a recording started with a 1 s touch hold; a second,
  // separate 1 s hold stops it earlier (the dashboard chooses its own duration).
  static constexpr uint32_t kTouchRecordingMaxMs = config::kVideoMaxDurationMs;

  explicit VisionXController(const ControllerModules& modules);

  VisionXController(const VisionXController&) = delete;
  VisionXController& operator=(const VisionXController&) = delete;

  // Runs startup once (later calls only return the state): starts display,
  // inputs, camera, storage and the communication core, then submits
  // StartupCompleted (camera and storage ready) or FatalError. Blocks for as
  // long as the managers' own begin() calls take (camera init, SD mount).
  // Returns the resulting state (Idle or Fault).
  OperatingState begin(uint32_t nowMs);

  // Call every loop after begin(). Bounded work per call: one console
  // command, one network step, one incoming phone message, one HTTP request,
  // one gesture, one encoder action, one outgoing response, and at most ONE
  // capture (phone first, then dashboard, then touch, then encoder; inputs
  // not handled stay queued for the next call). A capture runs synchronously
  // inside this call (captureJpeg() blocks in the driver, saveJpeg() does
  // card I/O).
  void update(uint32_t nowMs);

  ControllerStatus status() const;

  // The per-boot random id sent in ANALYZE_MEDIA (bootId). main.cpp draws it
  // from esp_random() once at boot, before begin(). With requestId (a
  // counter from 1 in each boot) it names a request uniquely across reboots.
  void setBootId(uint32_t bootId);
  // Optional memory / stack readings for the status snapshot. Not owned.
  void setDiagnosticsSource(IDiagnosticsSource* source);
  // Optional wall clock for capturedAt and the time fields. Not owned.
  void setWallClock(IWallClock* clock);
  // The device id (Common/DeviceId.h) for the status snapshot; copied.
  void setDeviceId(const char* deviceId);

 private:
  enum class CaptureOutcome : uint8_t { Saved, Rejected, CaptureFailed, SaveFailed };

  bool startModules();
  void handleRecovery();
  void enterFault(FaultReason reason);
  bool submit(SystemEvent event);
  CaptureOutcome runCapture(StorageImageInfo& saved, ApiEventSource source);
  CameraError captureFreshPhoto();
  bool restorePhotoResolution();
  void requestLocalCapture(ApiEventSource source);
  void handleGesture();
  void onTouchDoubleTap();
  void onTouchLongPress();
  void handleEncoder();
  void onEncoderRotation(int32_t delta);
  void showRecordingIndicator(uint32_t nowMs, bool force);
  void onEncoderClick();
  void onEncoderLongPress();
  void requestAnalyze(ApiEventSource source);
  void endAnalyzeWait(const char* why);
  void checkAnalyzeWait(uint32_t nowMs);
  ApiStatus showPairingCode();
  void measureLoop(uint32_t nowMs);
  void handleNetwork(uint32_t nowMs);
  void onSetupChanged(uint32_t nowMs);
  ApiStatus startRecording(uint32_t durationMs, ApiEventSource source);
  void serviceRecording(uint32_t nowMs);
  void finishRecording(uint32_t nowMs);
  void failRecording(uint8_t stage, uint8_t code);
  void serviceApiRequest();
  void publishSnapshot(uint32_t nowMs, bool force);
  void postEvent(ApiEventType type, ApiEventSource source, int32_t value0, int32_t value1,
                 uint8_t code, const char* text, const StorageMediaMeta* media = nullptr);
  // capturedAt for a new photo or video: epoch ms, or 0 without a valid clock.
  uint64_t captureTimeMs();
  void checkLink();
  void deliverPendingCompletion();
  void receivePhoneMessage();
  void handlePhoneAction();
  void handlePhoneCapture(const PhoneAction& action);
  void completePhoneRequest(uint16_t requestId, PhoneStatusCode code, uint32_t sequence,
                            uint32_t sizeBytes);
  void pumpOutgoing(uint32_t nowMs);
  void refreshDisplay();
  PhoneStatusSnapshot statusSnapshot() const;
  void report(ErrorSource source, ErrorSeverity severity, ErrorEvent event, uint16_t code,
              uint16_t detail = 0);
  void transitionRefused(SystemEvent event, TransitionResult result);

  ControllerModules m_;
  bool started_;
  FaultReason faultReason_;
  DisplayError displayInitError_;
  TouchError touchInitError_;
  GestureError gestureInitError_;
  CameraError cameraInitError_;
  StorageResult storageInitResult_;
  CameraError lastCaptureError_;
  StorageResult lastSaveResult_;
  uint32_t photosSaved_;
  uint32_t captureFailures_;
  uint32_t saveFailures_;
  uint32_t requestsRejected_;
  uint32_t responsesDropped_;
  uint32_t unexpectedTransitions_;
  bool captureRanThisUpdate_;  // at most one capture per update()
  // Set when a recovery starts: an encoder press made around it (queued, being
  // debounced, held, or begun during the blocking restart) must not become a
  // capture or a second recovery. Cleared only after the controller itself has
  // seen the raw AND debounced button released on every sample for at least
  // kButtonDebounceMs, counted from the first such sample taken after the
  // recovery, with the event queue drained (see handleEncoder()).
  // Encoder click / long press (handleEncoder()).
  bool encoderPressActive_;       // a ButtonPressed was taken and no ButtonReleased yet
  bool encoderLongFired_;         // the long press of that press was handled
  uint32_t encoderPressStartMs_;  // its ButtonPressed timestamp
  bool encoderPressSuppressed_;
  bool encoderSampledSinceRecovery_;  // encoder.update() ran after the last recovery
  bool encoderReleaseTiming_;         // a continuous released interval is being observed
  uint32_t encoderReleaseSinceMs_;    // update() time it began (valid while encoderReleaseTiming_)
  uint32_t nowMs_;             // timestamp of the current begin()/update() call (error records)
  TransitionResult lastTransition_;  // result of the last submit()

  // A phone outcome that could not be queued yet (PhoneLink full).
  bool completionPending_;
  uint16_t completionId_;
  PhoneStatusCode completionCode_;
  uint32_t completionSequence_;
  uint32_t completionSize_;

  bool responseLent_;        // a PhoneLink response is lent to CommunicationManager
  bool linkWasReady_;        // CommunicationManager transport readiness at the last check
  uint32_t lastLinkChanges_; // CommStatus::linkChanges at the last check

  bool viewValid_;           // lastView_ was shown
  StatusView lastView_;
  OperatingState lastViewState_;

  // Video recording (state Recording).
  uint32_t recordStartMs_;
  uint32_t recordDurationMs_;
  uint32_t recordNextFrameMs_;
  bool recordStopRequested_;
  uint8_t recordCameraFailures_;  // consecutive
  ApiEventSource recordSource_;
  uint32_t recordIndicatorMs_;    // last redraw of the recording indicator

  // AI analysis requests and answer windows.
  uint32_t analyzeRequests_;
  uint32_t answerPageRequests_;
  bool pageRequestSent_;
  uint32_t pageRequestAnswer_;
  uint16_t pageRequestPage_;
  uint32_t pageRequestMs_;
  uint32_t bootId_;
  bool analyzeInFlight_;      // waiting for the companion's answer to analyzeRequests_
  uint32_t analyzeSentMs_;    // when that request was sent
  uint32_t analyzeIgnored_;

  // Pairing code display requests (POST /api/pair/show).
  bool pairShown_;
  uint32_t pairShownMs_;

  // Main-loop timing and diagnostics.
  bool loopTimed_;
  uint32_t lastUpdateMs_;
  uint32_t loopMaxMs_;
  uint32_t loopStalls_;
  IDiagnosticsSource* diagnosticsSource_;
  IWallClock* wallClock_;
  char deviceId_[16];
  bool diagnosticsRead_;
  uint32_t diagnosticsMs_;
  SystemDiagnostics diagnostics_;

  // Network / API side.
  bool httpStarted_;
  uint32_t lastSnapshotMs_;
  bool snapshotValid_;
  uint32_t lastPhotoSequence_;  // last photo saved in this boot; 0 = none
  uint32_t lastVideoSequence_;  // last video saved in this boot; 0 = none
  char lastNote_[kDisplayLineLength + 1];  // the status note last shown
  DeviceSnapshot snapshot_;     // built here, copied into ApiBridge

  uint8_t rxBuffer_[kRxBufferSize];
};

}  // namespace visionx
// END OF FILE: lib/VisionXController/VisionXController.h

// ================================================================================================
// FILE: lib/VideoFormat/AviFormat.cpp
// ================================================================================================
// VisionX V1 - Module 24: AVI container bytes. Pure C++11.

#include <string.h>

namespace visionx {

namespace {

const uint32_t kAvifHasIndex = 0x10;
const uint32_t kAviifKeyframe = 0x10;
const uint32_t kHdrlListSize = 192;  // 'hdrl' + avih chunk + strl list

void le16(uint8_t* p, uint16_t v) {
  p[0] = static_cast<uint8_t>(v);
  p[1] = static_cast<uint8_t>(v >> 8);
}

void le32(uint8_t* p, uint32_t v) {
  p[0] = static_cast<uint8_t>(v);
  p[1] = static_cast<uint8_t>(v >> 8);
  p[2] = static_cast<uint8_t>(v >> 16);
  p[3] = static_cast<uint8_t>(v >> 24);
}

uint32_t rd32(const uint8_t* p) {
  return static_cast<uint32_t>(p[0]) | (static_cast<uint32_t>(p[1]) << 8) |
         (static_cast<uint32_t>(p[2]) << 16) | (static_cast<uint32_t>(p[3]) << 24);
}

void fourcc(uint8_t* p, const char* c) {
  memcpy(p, c, 4);
}

bool isFourcc(const uint8_t* p, const char* c) {
  return memcmp(p, c, 4) == 0;
}

}  // namespace

uint32_t aviChunkSpan(uint32_t length) {
  return static_cast<uint32_t>(kAviChunkHeaderSize) + length + (length & 1u);
}

uint64_t aviFileSize(uint32_t frames, uint32_t moviBytes) {
  return static_cast<uint64_t>(kAviHeaderSize) + moviBytes + kAviChunkHeaderSize +
         static_cast<uint64_t>(frames) * kAviIndexEntrySize;
}

void aviWriteHeader(const AviInfo& info, uint8_t (&out)[kAviHeaderSize]) {
  memset(out, 0, sizeof(out));
  const uint64_t fileSize = aviFileSize(info.frames, info.moviBytes);
  const uint32_t riffSize = static_cast<uint32_t>(fileSize - 8);
  const uint32_t bytesPerSec =
      (info.microsPerFrame != 0 && info.frames != 0)
          ? static_cast<uint32_t>((static_cast<uint64_t>(info.moviBytes) * 1000000u) /
                                  (static_cast<uint64_t>(info.microsPerFrame) * info.frames))
          : 0;
  uint8_t* p = out;
  fourcc(p + 0, "RIFF");
  le32(p + 4, riffSize);
  fourcc(p + 8, "AVI ");
  // LIST hdrl
  fourcc(p + 12, "LIST");
  le32(p + 16, kHdrlListSize);
  fourcc(p + 20, "hdrl");
  // avih (MainAVIHeader, 56 bytes)
  fourcc(p + 24, "avih");
  le32(p + 28, 56);
  le32(p + 32, info.microsPerFrame);
  le32(p + 36, bytesPerSec);
  le32(p + 40, 0);  // padding granularity
  le32(p + 44, kAvifHasIndex);
  le32(p + 48, info.frames);
  le32(p + 52, 0);  // initial frames
  le32(p + 56, 1);  // streams
  le32(p + 60, info.maxFrameBytes);
  le32(p + 64, info.width);
  le32(p + 68, info.height);
  // 72..87 reserved
  // LIST strl
  fourcc(p + 88, "LIST");
  le32(p + 92, 116);
  fourcc(p + 96, "strl");
  // strh (AVIStreamHeader, 56 bytes)
  fourcc(p + 100, "strh");
  le32(p + 104, 56);
  fourcc(p + 108, "vids");
  fourcc(p + 112, "MJPG");
  le32(p + 116, 0);  // flags
  le32(p + 120, 0);  // priority, language
  le32(p + 124, 0);  // initial frames
  le32(p + 128, info.microsPerFrame != 0 ? info.microsPerFrame : 1);  // scale
  le32(p + 132, 1000000);                                             // rate: fps = rate / scale
  le32(p + 136, 0);  // start
  le32(p + 140, info.frames);
  le32(p + 144, info.maxFrameBytes);
  le32(p + 148, 0xFFFFFFFFu);  // quality: default
  le32(p + 152, 0);            // sample size: variable
  le16(p + 156, 0);            // rcFrame left, top, right, bottom
  le16(p + 158, 0);
  le16(p + 160, info.width);
  le16(p + 162, info.height);
  // strf (BITMAPINFOHEADER, 40 bytes)
  fourcc(p + 164, "strf");
  le32(p + 168, 40);
  le32(p + 172, 40);
  le32(p + 176, info.width);
  le32(p + 180, info.height);
  le16(p + 184, 1);   // planes
  le16(p + 186, 24);  // bit count
  fourcc(p + 188, "MJPG");
  le32(p + 192, static_cast<uint32_t>(info.width) * info.height * 3u);
  // 196..211: pixels per metre, colours used / important = 0
  // LIST movi
  fourcc(p + 212, "LIST");
  le32(p + 216, 4u + info.moviBytes);
  fourcc(p + 220, "movi");
}

void aviWriteChunkHeader(uint32_t length, uint8_t (&out)[kAviChunkHeaderSize]) {
  fourcc(out, "00dc");
  le32(out + 4, length);
}

void aviWriteIndexHeader(uint32_t frames, uint8_t (&out)[kAviChunkHeaderSize]) {
  fourcc(out, "idx1");
  le32(out + 4, frames * static_cast<uint32_t>(kAviIndexEntrySize));
}

void aviWriteIndexEntry(uint32_t offsetFromMovi, uint32_t length,
                        uint8_t (&out)[kAviIndexEntrySize]) {
  fourcc(out, "00dc");
  le32(out + 4, kAviifKeyframe);
  le32(out + 8, offsetFromMovi);
  le32(out + 12, length);
}

bool aviParseHeader(const uint8_t* data, size_t length, AviInfo& out) {
  if (data == nullptr || length < kAviHeaderSize) {
    return false;
  }
  if (!isFourcc(data, "RIFF") || !isFourcc(data + 8, "AVI ") || !isFourcc(data + 12, "LIST") ||
      !isFourcc(data + 20, "hdrl") || !isFourcc(data + 24, "avih") ||
      !isFourcc(data + 108, "vids") || !isFourcc(data + 112, "MJPG") ||
      !isFourcc(data + 212, "LIST") || !isFourcc(data + 220, "movi")) {
    return false;
  }
  const uint32_t width = rd32(data + 64);
  const uint32_t height = rd32(data + 68);
  const uint32_t movi = rd32(data + 216);
  if (width == 0 || width > 0xFFFF || height == 0 || height > 0xFFFF || movi < 4) {
    return false;
  }
  out.width = static_cast<uint16_t>(width);
  out.height = static_cast<uint16_t>(height);
  out.microsPerFrame = rd32(data + 32);
  out.frames = rd32(data + 48);
  out.maxFrameBytes = rd32(data + 60);
  out.moviBytes = movi - 4;
  return true;
}

}  // namespace visionx
// END OF FILE: lib/VideoFormat/AviFormat.cpp

// ================================================================================================
// FILE: lib/DisplayManager/DisplayManager.cpp
// ================================================================================================

#include <string.h>

namespace visionx {

// Out-of-class definitions for the class constants (required in C++11 if they
// are ever odr-used).
constexpr size_t DisplayManager::kStartupDetailLength;
constexpr size_t DisplayManager::kStatusNoteLength;
constexpr size_t DisplayManager::kMessageLines;
constexpr size_t DisplayManager::kErrorTextLines;
constexpr size_t DisplayManager::kTextLines;
constexpr size_t DisplayManager::kTextPageLines;
constexpr size_t DisplayManager::kMaxTextPages;
constexpr uint32_t DisplayManager::kTextPageMs;
constexpr size_t DisplayManager::kMaxBitmapPages;
constexpr uint32_t DisplayManager::kRecoveryMinMs;
constexpr uint32_t DisplayManager::kRecoveryMaxMs;

namespace {

typedef char FrameLine[kDisplayLineLength + 1];

const char kProductName[] = "VisionX V1";
const char kStartupLabel[] = "Starting...";
const char kErrorHeading[] = "ERROR";

// Printable ASCII is kept; everything else becomes '?'.
char sanitize(char c) {
  const unsigned char u = static_cast<unsigned char>(c);
  return (u >= 0x20 && u <= 0x7E) ? c : '?';
}

// ASCII stand-ins for characters the 5x7 font lacks (see foldText()).
struct Fold {
  uint16_t codePoint;
  const char* ascii;
};
const Fold kFolds[] = {
    {0x00A0, " "},   {0x00A1, "!"},   {0x00A9, "(c)"}, {0x00AB, "\""},  {0x00AE, "(R)"},
    {0x00B0, "deg"}, {0x00B7, "."},   {0x00BB, "\""},  {0x00BF, "?"},   {0x00C6, "AE"},
    {0x00C7, "C"},   {0x00D0, "D"},   {0x00D1, "N"},   {0x00D7, "x"},   {0x00D8, "O"},
    {0x00DD, "Y"},   {0x00DE, "Th"},  {0x00DF, "ss"},  {0x00E6, "ae"},  {0x00E7, "c"},
    {0x00F0, "d"},   {0x00F1, "n"},   {0x00F7, "/"},   {0x00F8, "o"},   {0x00FD, "y"},
    {0x00FE, "th"},  {0x00FF, "y"},   {0x2010, "-"},   {0x2011, "-"},   {0x2012, "-"},
    {0x2013, "-"},   {0x2014, "-"},   {0x2015, "-"},   {0x2018, "'"},   {0x2019, "'"},
    {0x201A, "'"},   {0x201B, "'"},   {0x201C, "\""},  {0x201D, "\""},  {0x201E, "\""},
    {0x2022, "*"},   {0x2026, "..."}, {0x2032, "'"},   {0x2033, "\""},  {0x20AC, "EUR"},
    {0x20B9, "Rs"},  {0x2122, "TM"},  {0x2212, "-"},
};

// Base letters for U+00C0-U+00FF ('\0': no plain base, see kFolds).
const char kLatin1Base[] =
    "AAAAAA\0CEEEEIIII\0NOOOOO\0\0UUUUY\0\0"   // U+00C0-U+00DF
    "aaaaaa\0ceeeeiiii\0nooooo\0\0uuuuy\0y";    // U+00E0-U+00FF
static_assert(sizeof(kLatin1Base) == 65, "one entry per code point U+00C0-U+00FF");

// Marks that combine with the previous character: dropped, so a syllable
// shows as one '?' rather than several.
bool isCombiningMark(uint32_t cp) {
  return (cp >= 0x0300 && cp <= 0x036F) ||                       // Latin diacritics
         (cp >= 0x0900 && cp <= 0x0903) || (cp >= 0x093A && cp <= 0x094F) ||
         (cp >= 0x0951 && cp <= 0x0957) || (cp >= 0x0962 && cp <= 0x0963) ||  // Devanagari
         (cp >= 0x0C00 && cp <= 0x0C04) || (cp >= 0x0C3C && cp <= 0x0C56) ||
         (cp >= 0x0C62 && cp <= 0x0C63) ||                       // Telugu
         cp == 0x200C || cp == 0x200D || cp == 0xFE0F;           // joiners, emoji variation
}

// Decodes one UTF-8 sequence at s (bytes available: avail). Returns its
// length, or 0 if it is malformed (overlong, surrogate, out of range, cut).
size_t decodeUtf8(const unsigned char* s, size_t avail, uint32_t& cp) {
  const unsigned char b = s[0];
  size_t len = 0;
  uint32_t min = 0;
  if (b >= 0xC2 && b <= 0xDF) {
    len = 2;
    cp = b & 0x1F;
    min = 0x80;
  } else if (b >= 0xE0 && b <= 0xEF) {
    len = 3;
    cp = b & 0x0F;
    min = 0x800;
  } else if (b >= 0xF0 && b <= 0xF4) {
    len = 4;
    cp = b & 0x07;
    min = 0x10000;
  } else {
    return 0;
  }
  if (avail < len) {
    return 0;
  }
  for (size_t i = 1; i < len; ++i) {
    if ((s[i] & 0xC0) != 0x80) {
      return 0;
    }
    cp = (cp << 6) | (s[i] & 0x3F);
  }
  if (cp < min || cp > 0x10FFFF || (cp >= 0xD800 && cp <= 0xDFFF)) {
    return 0;
  }
  return len;
}

// Copies up to `maxLength` characters of `src` into `dst` (which holds
// maxLength + 1 bytes) and terminates it. Reads at most maxLength + 1 bytes of
// `src`. Returns true if `src` is longer than maxLength.
bool copyLine(char* dst, size_t maxLength, const char* src) {
  size_t i = 0;
  while (i < maxLength && src[i] != '\0') {
    dst[i] = sanitize(src[i]);
    ++i;
  }
  dst[i] = '\0';
  return src[i] != '\0';
}

// Fills `count` lines from `src`, starting a new line on '\n' and after every
// kDisplayLineLength characters. Every line is terminated; unused lines are
// empty. Returns true if `src` does not fit.
//
// Progress: every iteration either consumes one input byte or advances `line`,
// and `line` never exceeds `count` while input remains (the first check
// returns). So at most count * (kDisplayLineLength + 1) + 1 bytes are read.
bool wrapText(FrameLine* lines, size_t count, const char* src) {
  for (size_t i = 0; i < count; ++i) {
    lines[i][0] = '\0';
  }
  size_t line = 0;
  size_t column = 0;
  while (*src != '\0') {
    if (line == count) {
      return true;  // more text, but no line left
    }
    if (*src == '\n') {
      ++line;  // explicit break: consume it and start the next line
      column = 0;
      ++src;
    } else if (column == kDisplayLineLength) {
      ++line;  // line full: the character goes on the next line
      column = 0;
    } else {
      lines[line][column] = sanitize(*src);
      ++column;
      lines[line][column] = '\0';
      ++src;
    }
  }
  return false;
}

// Word-wraps `src` into `count` lines: breaks at spaces where possible, on
// '\n', and inside words longer than a line. Spaces at a line start are
// skipped and a space at a break is dropped. *used receives the number of
// lines that hold text (or were opened by '\n'). Returns true if `src` does
// not fit. Every iteration consumes input or advances `line`, and a word is
// measured at most kDisplayLineLength + 1 bytes ahead, so at most
// count * (kDisplayLineLength + 1) + 1 bytes are read.
bool wrapWords(FrameLine* lines, size_t count, const char* src, size_t* used) {
  for (size_t i = 0; i < count; ++i) {
    lines[i][0] = '\0';
  }
  size_t line = 0;
  size_t column = 0;
  bool truncated = false;
  bool splitting = false;  // inside a word longer than a line: fill character by character
  while (*src != '\0') {
    if (line == count) {
      truncated = true;
      break;
    }
    if (*src == '\n') {
      ++line;
      column = 0;
      splitting = false;
      ++src;
      continue;
    }
    if (*src == ' ') {
      splitting = false;
      if (column != 0 && column < kDisplayLineLength) {
        lines[line][column] = ' ';
        ++column;
        lines[line][column] = '\0';
      }
      ++src;
      continue;
    }
    if (splitting) {
      if (column == kDisplayLineLength) {
        ++line;
        column = 0;
        continue;
      }
      lines[line][column] = sanitize(*src);
      ++column;
      lines[line][column] = '\0';
      ++src;
      continue;
    }
    size_t word = 0;
    while (word <= kDisplayLineLength && src[word] != '\0' && src[word] != ' ' &&
           src[word] != '\n') {
      ++word;
    }
    if (column + word > kDisplayLineLength) {
      if (word <= kDisplayLineLength && column != 0) {
        // The word fits on a line of its own: break before it.
        if (lines[line][column - 1] == ' ') {
          lines[line][column - 1] = '\0';
        }
        ++line;
        column = 0;
        continue;
      }
      if (column == kDisplayLineLength) {
        ++line;  // a long word continues on the next line
        column = 0;
        continue;
      }
      // A word longer than a line: fill the lines character by character.
      splitting = true;
      lines[line][column] = sanitize(*src);
      ++column;
      lines[line][column] = '\0';
      ++src;
      continue;
    }
    for (size_t i = 0; i < word; ++i) {
      lines[line][column] = sanitize(src[i]);
      ++column;
    }
    lines[line][column] = '\0';
    src += word;
  }
  if (!truncated) {
    *used = (column != 0) ? line + 1 : line;
  } else {
    *used = count;
  }
  if (*used > count) {
    *used = count;
  }
  return truncated;
}

// Length of a frame line, never looking past kDisplayLineLength.
size_t lineLength(const char* line) {
  size_t length = 0;
  while (length < kDisplayLineLength && line[length] != '\0') {
    ++length;
  }
  return length;
}

// Appends `text` to `line`, stopping at kDisplayLineLength; `line` stays
// terminated. `text` is always an internal, terminated string of at most
// kDisplayLineLength characters, so at most that many bytes of it are read.
void append(char* line, const char* text) {
  size_t length = lineLength(line);
  while (length < kDisplayLineLength && *text != '\0') {
    line[length] = *text;
    ++length;
    ++text;
  }
  line[length] = '\0';
}

// Appends `value` in decimal, without sprintf.
void appendDecimal(char* line, uint16_t value) {
  char reversed[5];  // uint16_t has at most 5 decimal digits
  size_t count = 0;
  do {
    reversed[count] = static_cast<char>('0' + value % 10);
    ++count;
    value = static_cast<uint16_t>(value / 10);
  } while (value != 0);
  char digits[6];
  for (size_t i = 0; i < count; ++i) {
    digits[i] = reversed[count - 1 - i];
  }
  digits[count] = '\0';
  append(line, digits);
}

const char* availabilityLabel(DisplayAvailability a) {
  switch (a) {
    case DisplayAvailability::Ready: return "OK";
    case DisplayAvailability::Unavailable: return "--";
    case DisplayAvailability::Failed: return "ERR";
    case DisplayAvailability::Unknown: break;
  }
  return "?";
}

const char* linkLabel(DisplayLinkState s) {
  switch (s) {
    case DisplayLinkState::Off: return "off";
    case DisplayLinkState::Connecting: return "connecting";
    case DisplayLinkState::Connected: return "connected";
    case DisplayLinkState::Unknown: break;
  }
  return "?";
}

bool isValid(DisplayAvailability a) {
  return static_cast<uint8_t>(a) <= static_cast<uint8_t>(DisplayAvailability::Failed);
}

bool isValid(DisplayLinkState s) {
  return static_cast<uint8_t>(s) <= static_cast<uint8_t>(DisplayLinkState::Connected);
}

ViewResult storedResult(bool truncated) {
  return truncated ? ViewResult::Truncated : ViewResult::Accepted;
}

}  // namespace

size_t DisplayManager::foldText(const char* src, char* dst, size_t capacity, bool* truncated) {
  if (truncated != nullptr) {
    *truncated = false;
  }
  if (dst == nullptr || capacity == 0) {
    return 0;
  }
  size_t n = 0;
  const unsigned char* p = reinterpret_cast<const unsigned char*>(src != nullptr ? src : "");
  const size_t readLimit = 4 * capacity;
  size_t read = 0;
  while (*p != '\0') {
    if (read >= readLimit) {
      if (truncated != nullptr) {
        *truncated = true;
      }
      break;
    }
    // Decode one character; an output that does not fit ends the text.
    const char* out = "?";
    char single[2] = {0, 0};
    size_t consumed = 1;
    const unsigned char b = *p;
    if (b < 0x80) {
      if (b == '\n' || (b >= 0x20 && b <= 0x7E)) {
        single[0] = static_cast<char>(b);
        out = single;
      } else if (b == '\t') {
        out = " ";
      } else if (b == '\r') {
        out = "";
      }
    } else {
      // Bytes available for this sequence (stop at a terminator).
      size_t avail = 1;
      while (avail < 4 && p[avail] != '\0') {
        ++avail;
      }
      uint32_t cp = 0;
      const size_t len = decodeUtf8(p, avail, cp);
      if (len != 0) {
        consumed = len;
        if (isCombiningMark(cp)) {
          out = "";
        } else {
          for (size_t i = 0; i < sizeof(kFolds) / sizeof(kFolds[0]); ++i) {
            if (kFolds[i].codePoint == cp) {
              out = kFolds[i].ascii;
              break;
            }
          }
          if (out[0] == '?' && cp >= 0xC0 && cp <= 0xFF && kLatin1Base[cp - 0xC0] != '\0') {
            single[0] = kLatin1Base[cp - 0xC0];
            out = single;
          }
        }
      }
    }
    size_t outLen = 0;
    while (out[outLen] != '\0') {
      ++outLen;
    }
    if (n + outLen > capacity - 1) {
      if (truncated != nullptr) {
        *truncated = true;
      }
      break;
    }
    for (size_t i = 0; i < outLen; ++i) {
      dst[n++] = out[i];
    }
    p += consumed;
    read += consumed;
  }
  dst[n] = '\0';
  return n;
}

DisplayManager::DisplayManager(IDisplayBackend* backend)
    : backend_(backend),
      state_(DisplayState::NotInitialized),
      lastError_(DisplayError::None),
      framesPresented_(0),
      renderFailures_(0),
      initFailures_(0),
      recoveryAttempts_(0),
      recoveries_(0),
      recoveryMinMs_(kRecoveryMinMs),
      recoveryMaxMs_(kRecoveryMaxMs),
      retryDelayMs_(kRecoveryMinMs),
      retryScheduled_(false),
      nextRetryMs_(0),
      recovering_(false),
      base_(DisplayScreen::None),
      camera_(DisplayAvailability::Unknown),
      storage_(DisplayAvailability::Unknown),
      link_(DisplayLinkState::Unknown),
      messageActive_(false),
      messageTimerStarted_(false),
      messageDurationMs_(0),
      messageStartMs_(0),
      textPaged_(false),
      bitmapActive_(false),
      bitmapPresented_(false),
      presentedPage_(0),
      textPage_(0),
      textPageCount_(0),
      window_(),
      pageTimerStarted_(false),
      pageStartMs_(0),
      errorActive_(false),
      errorCode_(0),
      dirty_(false),
      forceRedraw_(false),
      lastFrameValid_(false) {
  memset(startupDetail_, 0, sizeof(startupDetail_));
  memset(statusNote_, 0, sizeof(statusNote_));
  memset(messageLines_, 0, sizeof(messageLines_));
  memset(textLines_, 0, sizeof(textLines_));
  memset(bitmap_, 0, sizeof(bitmap_));
  memset(errorLines_, 0, sizeof(errorLines_));
  memset(&lastFrame_, 0, sizeof(lastFrame_));
}

DisplayError DisplayManager::begin() {
  // The panel's contents are unknown after (re)initialization.
  lastFrameValid_ = false;

  if (backend_ == nullptr) {
    state_ = DisplayState::InitFailed;
    lastError_ = DisplayError::NoBackend;
    return lastError_;
  }

  const DisplayBackendResult result = backend_->begin();
  retryScheduled_ = false;  // a failure schedules from the next update()
  if (result == DisplayBackendResult::Ok) {
    state_ = DisplayState::Ready;
    lastError_ = DisplayError::None;
    dirty_ = true;  // draw the selected view on the next update()
    bitmapPresented_ = false;  // the panel was cleared
    return lastError_;
  }

  ++initFailures_;
  state_ = DisplayState::InitFailed;
  lastError_ = (result == DisplayBackendResult::NotResponding) ? DisplayError::DeviceNotResponding
                                                               : DisplayError::InitFailed;
  return lastError_;
}

void DisplayManager::update(uint32_t nowMs) {
  // 1. Message timing runs in every state; it never touches the backend.
  if (messageActive_) {
    if (!messageTimerStarted_) {
      messageStartMs_ = nowMs;
      messageTimerStarted_ = true;
    } else if (messageDurationMs_ != 0 &&
               static_cast<uint32_t>(nowMs - messageStartMs_) >= messageDurationMs_) {
      if (window_.answerId != 0 && state_ != DisplayState::Ready) {
        // An answer window waits for a panel that can draw it: its duration
        // starts again (the text stays in RAM).
        messageStartMs_ = nowMs;
      } else {
        messageActive_ = false;
        textPaged_ = false;
        bitmapActive_ = false;
        dirty_ = true;
      }
    }
  }
  // Paged text and images turn their pages on the same clock (also while undrawable).
  if (messageActive_ && (textPaged_ || bitmapActive_) && textPageCount_ > 1 &&
      !(window_.answerId != 0 && window_.manual)) {
    if (!pageTimerStarted_) {
      pageStartMs_ = nowMs;
      pageTimerStarted_ = true;
    } else if (static_cast<uint32_t>(nowMs - pageStartMs_) >= kTextPageMs) {
      textPage_ = static_cast<uint8_t>((textPage_ + 1) % textPageCount_);
      pageStartMs_ = nowMs;
      dirty_ = true;
    }
  }

  // 2. Nothing may be drawn before a successful begin(), nor while a failed
  //    panel waits for (or has just had) a recovery attempt.
  if (!serviceRecovery(nowMs)) {
    return;
  }

  // 3. Only draw when something changed or a redraw was requested.
  if (!dirty_ && !forceRedraw_) {
    return;
  }

  // 4a. An image message: draw the current page unless the panel has it.
  if (visibleScreen() == DisplayScreen::Message && bitmapActive_) {
    dirty_ = false;
    if (!forceRedraw_ && bitmapPresented_ && presentedPage_ == textPage_) {
      return;
    }
    forceRedraw_ = false;
    lastFrameValid_ = false;  // the panel no longer shows lastFrame_
    const DisplayBackendResult result =
        (backend_ != nullptr) ? backend_->presentBitmap(bitmap_[textPage_], kDisplayBitmapBytes)
                              : DisplayBackendResult::Failed;
    if (result == DisplayBackendResult::Ok) {
      bitmapPresented_ = true;
      presentedPage_ = textPage_;
      noteDrawn();
      return;
    }
    bitmapPresented_ = false;
    noteDrawFailed(result);
    return;
  }

  // 4. Compose a fully initialized frame.
  DisplayFrame frame;
  compose(frame);
  dirty_ = false;
  if (bitmapPresented_) {
    bitmapPresented_ = false;  // the panel shows an image: this text frame must be drawn
    lastFrameValid_ = false;
  }

  // 5. Skip it if the backend already has exactly this frame.
  if (!forceRedraw_ && lastFrameValid_ && memcmp(&frame, &lastFrame_, sizeof(frame)) == 0) {
    return;
  }

  // 6. One present() attempt. forceRedraw_ is served by this attempt, whatever
  // its result. backend_ is non-null here (Ready/RenderFailed are only reached
  // through a successful begin()); the check is defensive.
  forceRedraw_ = false;
  const DisplayBackendResult result =
      (backend_ != nullptr) ? backend_->present(frame) : DisplayBackendResult::Failed;

  // 7./8. Account for the result.
  if (result == DisplayBackendResult::Ok) {
    lastFrame_ = frame;
    lastFrameValid_ = true;
    noteDrawn();
    return;
  }

  // Failed: the panel's contents are unknown; serviceRecovery() re-initializes it.
  lastFrameValid_ = false;
  noteDrawFailed(result);
}

void DisplayManager::noteDrawn() {
  ++framesPresented_;
  state_ = DisplayState::Ready;
  retryDelayMs_ = recoveryMinMs_;  // working again: the next failure starts the backoff anew
  if (recovering_) {
    recovering_ = false;
    ++recoveries_;
  }
}

void DisplayManager::noteDrawFailed(DisplayBackendResult result) {
  ++renderFailures_;
  recovering_ = false;
  retryScheduled_ = false;  // scheduled by the next update()
  state_ = DisplayState::RenderFailed;
  lastError_ = (result == DisplayBackendResult::NotResponding) ? DisplayError::DeviceNotResponding
                                                               : DisplayError::RenderFailed;
}

bool DisplayManager::serviceRecovery(uint32_t nowMs) {
  if (state_ == DisplayState::Ready) {
    return true;
  }
  if (state_ == DisplayState::NotInitialized || backend_ == nullptr) {
    return false;  // never started, or nothing that could recover
  }
  // InitFailed or RenderFailed: one bounded attempt once the delay has passed.
  if (!retryScheduled_) {
    nextRetryMs_ = nowMs + retryDelayMs_;
    retryScheduled_ = true;
    return false;
  }
  if (static_cast<int32_t>(nowMs - nextRetryMs_) < 0) {
    return false;  // not due yet
  }
  retryDelayMs_ = (retryDelayMs_ > recoveryMaxMs_ / 2) ? recoveryMaxMs_ : retryDelayMs_ * 2;
  if (retryDelayMs_ < recoveryMinMs_) {
    retryDelayMs_ = recoveryMinMs_;
  }
  ++recoveryAttempts_;
  if (begin() == DisplayError::None) {
    recovering_ = true;  // counted as a recovery once the redraw succeeds
    forceRedraw_ = true;
  }
  return false;  // this update() has had its backend call; the redraw is next
}

void DisplayManager::setRecoveryTiming(uint32_t minMs, uint32_t maxMs) {
  if (minMs == 0 || maxMs < minMs) {
    return;
  }
  recoveryMinMs_ = minMs;
  recoveryMaxMs_ = maxMs;
  retryDelayMs_ = minMs;
}

DisplayStatus DisplayManager::status() const {
  DisplayStatus s;
  s.state = state_;
  s.lastError = lastError_;
  s.screen = visibleScreen();
  s.framesPresented = framesPresented_;
  s.renderFailures = renderFailures_;
  s.initFailures = initFailures_;
  s.recoveryAttempts = recoveryAttempts_;
  s.recoveries = recoveries_;
  s.retryDelayMs = retryDelayMs_;
  return s;
}

ViewResult DisplayManager::showStartup(const char* detail) {
  char folded[kStartupDetailLength + 2];
  bool cut = false;
  foldText(detail, folded, sizeof(folded), &cut);
  const bool truncated = copyLine(startupDetail_, kStartupDetailLength, folded) || cut;
  base_ = DisplayScreen::Startup;
  dirty_ = true;
  return storedResult(truncated);
}

ViewResult DisplayManager::showStatus(const StatusView& view) {
  // Validate everything before changing anything.
  if (!isValid(view.camera) || !isValid(view.storage) || !isValid(view.link)) {
    return ViewResult::InvalidArgument;
  }
  char folded[kStatusNoteLength + 2];
  bool cut = false;
  foldText(view.note, folded, sizeof(folded), &cut);
  const bool truncated = copyLine(statusNote_, kStatusNoteLength, folded) || cut;
  camera_ = view.camera;
  storage_ = view.storage;
  link_ = view.link;
  base_ = DisplayScreen::Status;
  dirty_ = true;
  return storedResult(truncated);
}

ViewResult DisplayManager::showMessage(const char* text, uint32_t durationMs) {
  if (text == nullptr) {
    return ViewResult::InvalidArgument;
  }
  if (errorActive_) {
    return ViewResult::ErrorScreenActive;
  }
  char folded[kMessageLines * (kDisplayLineLength + 1) + 2];
  bool cut = false;
  foldText(text, folded, sizeof(folded), &cut);
  const bool truncated = wrapText(messageLines_, kMessageLines, folded) || cut;
  messageActive_ = true;
  messageTimerStarted_ = false;
  messageDurationMs_ = durationMs;
  textPaged_ = false;
  bitmapActive_ = false;
  dirty_ = true;
  return storedResult(truncated);
}

ViewResult DisplayManager::showText(const char* text, uint32_t durationMs) {
  TextPaging none;
  memset(&none, 0, sizeof(none));
  return showTextWindow(text, durationMs, none);
}

ViewResult DisplayManager::showTextWindow(const char* text, uint32_t durationMs,
                                          const TextPaging& paging) {
  if (text == nullptr) {
    return ViewResult::InvalidArgument;
  }
  if (errorActive_) {
    return ViewResult::ErrorScreenActive;
  }
  char folded[kTextLines * (kDisplayLineLength + 1) + 2];
  bool cut = false;
  foldText(text, folded, sizeof(folded), &cut);
  size_t used = 0;
  const bool truncated = wrapWords(textLines_, kTextLines, folded, &used) || cut;
  bitmapActive_ = false;
  window_ = paging;
  const bool windowed = paging.answerId != 0;
  if (!windowed) {
    memset(&window_, 0, sizeof(window_));
  }
  if (used <= kMessageLines && !(windowed && paging.totalPages > 1)) {
    // Fits on one screen: an ordinary message.
    for (size_t i = 0; i < kMessageLines; ++i) {
      memcpy(messageLines_[i], textLines_[i], sizeof(messageLines_[i]));
    }
    textPaged_ = false;
    textPageCount_ = 0;
  } else {
    textPaged_ = true;
    const size_t lines = used == 0 ? 1 : used;
    textPageCount_ = static_cast<uint8_t>((lines + kTextPageLines - 1) / kTextPageLines);
  }
  textPage_ = 0;
  if (windowed && textPaged_ && paging.initialPage > paging.firstPage) {
    const uint32_t local = static_cast<uint32_t>(paging.initialPage - paging.firstPage);
    textPage_ = static_cast<uint8_t>(local < textPageCount_ ? local : textPageCount_ - 1);
  }
  pageTimerStarted_ = false;
  messageActive_ = true;
  messageTimerStarted_ = false;
  messageDurationMs_ = durationMs;
  dirty_ = true;
  return storedResult(truncated);
}

ViewResult DisplayManager::showBitmapPages(const uint8_t* pixels, size_t pageCount,
                                           uint32_t durationMs) {
  if (pixels == nullptr || pageCount == 0) {
    return ViewResult::InvalidArgument;
  }
  if (errorActive_) {
    return ViewResult::ErrorScreenActive;
  }
  const bool truncated = pageCount > kMaxBitmapPages;
  const size_t pages = truncated ? kMaxBitmapPages : pageCount;
  memcpy(bitmap_, pixels, pages * kDisplayBitmapBytes);
  bitmapActive_ = true;
  bitmapPresented_ = false;
  textPaged_ = false;
  textPage_ = 0;
  textPageCount_ = static_cast<uint8_t>(pages);
  memset(&window_, 0, sizeof(window_));
  pageTimerStarted_ = false;
  messageActive_ = true;
  messageTimerStarted_ = false;
  messageDurationMs_ = durationMs;
  dirty_ = true;
  return storedResult(truncated);
}

bool DisplayManager::bitmapShown() const {
  return messageActive_ && bitmapActive_;
}

ScrollResult DisplayManager::scrollText(int32_t pages) {
  if (!messageActive_ || !(textPaged_ || bitmapActive_) || textPageCount_ == 0) {
    return ScrollResult::NotPaged;
  }
  if (pages == 0) {
    return ScrollResult::Moved;  // nothing asked; nothing to report
  }
  int32_t page = static_cast<int32_t>(textPage_) + pages;
  if (page < 0) {
    page = 0;
  }
  if (page >= static_cast<int32_t>(textPageCount_)) {
    page = static_cast<int32_t>(textPageCount_) - 1;
  }
  pageTimerStarted_ = false;  // the automatic interval restarts at the next update()
  if (window_.answerId != 0 && window_.manual) {
    messageTimerStarted_ = false;  // being read: the duration starts again
  }
  if (static_cast<uint8_t>(page) == textPage_) {
    return pages < 0 ? ScrollResult::AtFirst : ScrollResult::AtLast;
  }
  textPage_ = static_cast<uint8_t>(page);
  dirty_ = true;
  return ScrollResult::Moved;
}

TextPaging DisplayManager::textWindow() const {
  if (messageActive_ && textPaged_ && window_.answerId != 0) {
    return window_;
  }
  TextPaging none;
  memset(&none, 0, sizeof(none));
  return none;
}

uint16_t DisplayManager::textWindowPage() const {
  return static_cast<uint16_t>(textWindow().firstPage + textPage_);
}

void DisplayManager::clearMessage() {
  if (messageActive_) {
    messageActive_ = false;
    textPaged_ = false;
    bitmapActive_ = false;
    dirty_ = true;
  }
}

bool DisplayManager::textPaged() const {
  return messageActive_ && textPaged_;
}

uint8_t DisplayManager::textPageCount() const {
  return (textPaged() || bitmapShown()) ? textPageCount_ : 0;
}

ViewResult DisplayManager::showError(const char* text, uint16_t code) {
  if (text == nullptr) {
    return ViewResult::InvalidArgument;
  }
  char folded[kErrorTextLines * (kDisplayLineLength + 1) + 2];
  bool cut = false;
  foldText(text, folded, sizeof(folded), &cut);
  const bool truncated = wrapText(errorLines_, kErrorTextLines, folded) || cut;
  errorCode_ = code;
  errorActive_ = true;
  messageActive_ = false;  // the error replaces any message
  textPaged_ = false;
  bitmapActive_ = false;
  dirty_ = true;
  return storedResult(truncated);
}

void DisplayManager::clearError() {
  if (errorActive_) {
    errorActive_ = false;
    dirty_ = true;
  }
}

void DisplayManager::clear() {
  base_ = DisplayScreen::None;
  messageActive_ = false;
  textPaged_ = false;
  bitmapActive_ = false;
  errorActive_ = false;
  dirty_ = true;
}

void DisplayManager::invalidate() {
  forceRedraw_ = true;
}

DisplayScreen DisplayManager::visibleScreen() const {
  if (errorActive_) {
    return DisplayScreen::Error;
  }
  if (messageActive_) {
    return DisplayScreen::Message;
  }
  return base_;
}

void DisplayManager::compose(DisplayFrame& frame) const {
  // Zero every byte so that frames compare deterministically with memcmp.
  memset(&frame, 0, sizeof(frame));
  FrameLine* lines = frame.lines;

  switch (visibleScreen()) {
    case DisplayScreen::Startup:
      append(lines[0], kProductName);
      append(lines[1], kStartupLabel);
      append(lines[3], startupDetail_);
      break;

    case DisplayScreen::Status:
      append(lines[0], kProductName);
      append(lines[1], "Cam:");
      append(lines[1], availabilityLabel(camera_));
      append(lines[1], "  SD:");
      append(lines[1], availabilityLabel(storage_));
      append(lines[2], "Link:");
      append(lines[2], linkLabel(link_));
      append(lines[3], statusNote_);
      break;

    case DisplayScreen::Message:
      if (textPaged_) {
        const size_t first = static_cast<size_t>(textPage_) * kTextPageLines;
        for (size_t i = 0; i < kTextPageLines && first + i < kTextLines; ++i) {
          append(lines[i], textLines_[first + i]);
        }
        // Whole-text numbers for an answer window, else this text's own.
        const bool windowed = window_.answerId != 0;
        const uint16_t shown = static_cast<uint16_t>((windowed ? window_.firstPage : 0) + textPage_ + 1);
        const uint16_t total =
            (windowed && window_.totalPages >= shown) ? window_.totalPages : textPageCount_;
        // An answer window marks "more above" (^) and "more below" (v).
        if (windowed) {
          append(lines[kDisplayLineCount - 1], shown > 1 ? "   ^ -- " : "     -- ");
        } else {
          append(lines[kDisplayLineCount - 1], "      -- ");
        }
        appendDecimal(lines[kDisplayLineCount - 1], shown);
        append(lines[kDisplayLineCount - 1], "/");
        appendDecimal(lines[kDisplayLineCount - 1], total);
        append(lines[kDisplayLineCount - 1], (windowed && shown < total) ? " -- v" : " --");
      } else {
        for (size_t i = 0; i < kMessageLines; ++i) {
          append(lines[i], messageLines_[i]);
        }
      }
      break;

    case DisplayScreen::Error:
      append(lines[0], kErrorHeading);
      if (errorCode_ != 0) {
        append(lines[0], " ");
        appendDecimal(lines[0], errorCode_);
      }
      for (size_t i = 0; i < kErrorTextLines; ++i) {
        append(lines[i + 1], errorLines_[i]);
      }
      break;

    case DisplayScreen::None:
      break;  // blank frame
  }
}

}  // namespace visionx
// END OF FILE: lib/DisplayManager/DisplayManager.cpp

// ================================================================================================
// FILE: lib/OledDisplay/OledBackend.cpp
// ================================================================================================
// VisionX V1 - Module 2b: I2C OLED backend, ESP32 implementation.
//
// Built for the ESP32 target only (Arduino Wire), so host tests that include
// DisplayManager headers never compile it.
#if defined(ARDUINO_ARCH_ESP32)


#include <Arduino.h>
#include <Wire.h>
#include <string.h>


namespace visionx {

constexpr uint16_t OledBackend::kI2cTimeoutMs;

namespace {

const uint8_t kControlCommands = 0x00;  // Co = 0, D/C# = 0: a stream of commands
const uint8_t kControlData = 0x40;      // Co = 0, D/C# = 1: a stream of display data
const uint8_t kDataBytesPerWrite = 16;  // well inside the Wire buffer
const uint8_t kCellWidth = 6;           // 5 font columns + 1 blank column
const uint8_t kSh1106ColumnOffset = 2;  // SH1106 RAM is 132 columns wide, centred

// Classic 5x7 font, ASCII 0x20-0x7E, 5 column bytes per glyph (bit 0 = top row).
const uint8_t kFont5x7[95][5] = {
    {0x00, 0x00, 0x00, 0x00, 0x00},  // ' '
    {0x00, 0x00, 0x5F, 0x00, 0x00},  // '!'
    {0x00, 0x07, 0x00, 0x07, 0x00},  // '"'
    {0x14, 0x7F, 0x14, 0x7F, 0x14},  // '#'
    {0x24, 0x2A, 0x7F, 0x2A, 0x12},  // '$'
    {0x23, 0x13, 0x08, 0x64, 0x62},  // '%'
    {0x36, 0x49, 0x55, 0x22, 0x50},  // '&'
    {0x00, 0x05, 0x03, 0x00, 0x00},  // '''
    {0x00, 0x1C, 0x22, 0x41, 0x00},  // '('
    {0x00, 0x41, 0x22, 0x1C, 0x00},  // ')'
    {0x08, 0x2A, 0x1C, 0x2A, 0x08},  // '*'
    {0x08, 0x08, 0x3E, 0x08, 0x08},  // '+'
    {0x00, 0x50, 0x30, 0x00, 0x00},  // ','
    {0x08, 0x08, 0x08, 0x08, 0x08},  // '-'
    {0x00, 0x60, 0x60, 0x00, 0x00},  // '.'
    {0x20, 0x10, 0x08, 0x04, 0x02},  // '/'
    {0x3E, 0x51, 0x49, 0x45, 0x3E},  // '0'
    {0x00, 0x42, 0x7F, 0x40, 0x00},  // '1'
    {0x42, 0x61, 0x51, 0x49, 0x46},  // '2'
    {0x21, 0x41, 0x45, 0x4B, 0x31},  // '3'
    {0x18, 0x14, 0x12, 0x7F, 0x10},  // '4'
    {0x27, 0x45, 0x45, 0x45, 0x39},  // '5'
    {0x3C, 0x4A, 0x49, 0x49, 0x30},  // '6'
    {0x01, 0x71, 0x09, 0x05, 0x03},  // '7'
    {0x36, 0x49, 0x49, 0x49, 0x36},  // '8'
    {0x06, 0x49, 0x49, 0x29, 0x1E},  // '9'
    {0x00, 0x36, 0x36, 0x00, 0x00},  // ':'
    {0x00, 0x56, 0x36, 0x00, 0x00},  // ';'
    {0x08, 0x14, 0x22, 0x41, 0x00},  // '<'
    {0x14, 0x14, 0x14, 0x14, 0x14},  // '='
    {0x00, 0x41, 0x22, 0x14, 0x08},  // '>'
    {0x02, 0x01, 0x51, 0x09, 0x06},  // '?'
    {0x32, 0x49, 0x79, 0x41, 0x3E},  // '@'
    {0x7E, 0x11, 0x11, 0x11, 0x7E},  // 'A'
    {0x7F, 0x49, 0x49, 0x49, 0x36},  // 'B'
    {0x3E, 0x41, 0x41, 0x41, 0x22},  // 'C'
    {0x7F, 0x41, 0x41, 0x22, 0x1C},  // 'D'
    {0x7F, 0x49, 0x49, 0x49, 0x41},  // 'E'
    {0x7F, 0x09, 0x09, 0x09, 0x01},  // 'F'
    {0x3E, 0x41, 0x49, 0x49, 0x7A},  // 'G'
    {0x7F, 0x08, 0x08, 0x08, 0x7F},  // 'H'
    {0x00, 0x41, 0x7F, 0x41, 0x00},  // 'I'
    {0x20, 0x40, 0x41, 0x3F, 0x01},  // 'J'
    {0x7F, 0x08, 0x14, 0x22, 0x41},  // 'K'
    {0x7F, 0x40, 0x40, 0x40, 0x40},  // 'L'
    {0x7F, 0x02, 0x0C, 0x02, 0x7F},  // 'M'
    {0x7F, 0x04, 0x08, 0x10, 0x7F},  // 'N'
    {0x3E, 0x41, 0x41, 0x41, 0x3E},  // 'O'
    {0x7F, 0x09, 0x09, 0x09, 0x06},  // 'P'
    {0x3E, 0x41, 0x51, 0x21, 0x5E},  // 'Q'
    {0x7F, 0x09, 0x19, 0x29, 0x46},  // 'R'
    {0x46, 0x49, 0x49, 0x49, 0x31},  // 'S'
    {0x01, 0x01, 0x7F, 0x01, 0x01},  // 'T'
    {0x3F, 0x40, 0x40, 0x40, 0x3F},  // 'U'
    {0x1F, 0x20, 0x40, 0x20, 0x1F},  // 'V'
    {0x3F, 0x40, 0x38, 0x40, 0x3F},  // 'W'
    {0x63, 0x14, 0x08, 0x14, 0x63},  // 'X'
    {0x07, 0x08, 0x70, 0x08, 0x07},  // 'Y'
    {0x61, 0x51, 0x49, 0x45, 0x43},  // 'Z'
    {0x00, 0x7F, 0x41, 0x41, 0x00},  // '['
    {0x02, 0x04, 0x08, 0x10, 0x20},  // '\'
    {0x00, 0x41, 0x41, 0x7F, 0x00},  // ']'
    {0x04, 0x02, 0x01, 0x02, 0x04},  // '^'
    {0x40, 0x40, 0x40, 0x40, 0x40},  // '_'
    {0x00, 0x01, 0x02, 0x04, 0x00},  // '`'
    {0x20, 0x54, 0x54, 0x54, 0x78},  // 'a'
    {0x7F, 0x48, 0x44, 0x44, 0x38},  // 'b'
    {0x38, 0x44, 0x44, 0x44, 0x20},  // 'c'
    {0x38, 0x44, 0x44, 0x48, 0x7F},  // 'd'
    {0x38, 0x54, 0x54, 0x54, 0x18},  // 'e'
    {0x08, 0x7E, 0x09, 0x01, 0x02},  // 'f'
    {0x0C, 0x52, 0x52, 0x52, 0x3E},  // 'g'
    {0x7F, 0x08, 0x04, 0x04, 0x78},  // 'h'
    {0x00, 0x44, 0x7D, 0x40, 0x00},  // 'i'
    {0x20, 0x40, 0x44, 0x3D, 0x00},  // 'j'
    {0x7F, 0x10, 0x28, 0x44, 0x00},  // 'k'
    {0x00, 0x41, 0x7F, 0x40, 0x00},  // 'l'
    {0x7C, 0x04, 0x18, 0x04, 0x78},  // 'm'
    {0x7C, 0x08, 0x04, 0x04, 0x78},  // 'n'
    {0x38, 0x44, 0x44, 0x44, 0x38},  // 'o'
    {0x7C, 0x14, 0x14, 0x14, 0x08},  // 'p'
    {0x08, 0x14, 0x14, 0x18, 0x7C},  // 'q'
    {0x7C, 0x08, 0x04, 0x04, 0x08},  // 'r'
    {0x48, 0x54, 0x54, 0x54, 0x20},  // 's'
    {0x04, 0x3F, 0x44, 0x40, 0x20},  // 't'
    {0x3C, 0x40, 0x40, 0x20, 0x7C},  // 'u'
    {0x1C, 0x20, 0x40, 0x20, 0x1C},  // 'v'
    {0x3C, 0x40, 0x30, 0x40, 0x3C},  // 'w'
    {0x44, 0x28, 0x10, 0x28, 0x44},  // 'x'
    {0x0C, 0x50, 0x50, 0x50, 0x3C},  // 'y'
    {0x44, 0x64, 0x54, 0x4C, 0x44},  // 'z'
    {0x00, 0x08, 0x36, 0x41, 0x00},  // '{'
    {0x00, 0x00, 0x7F, 0x00, 0x00},  // '|'
    {0x00, 0x41, 0x36, 0x08, 0x00},  // '}'
    {0x08, 0x04, 0x08, 0x10, 0x08},  // '~'
};
static_assert(sizeof(kFont5x7) == 95 * 5, "one glyph per printable ASCII character");

uint8_t pageForLine(size_t line) {
  return (config::kOledHeight == 64) ? static_cast<uint8_t>(line * 2) : static_cast<uint8_t>(line);
}

uint8_t pageCount() {
  return static_cast<uint8_t>(config::kOledHeight / 8);
}

// Wire's endTransmission(): 0 ok, 2 address NACK, others data NACK / bus errors.
DisplayBackendResult mapWireResult(uint8_t result) {
  if (result == 0) {
    return DisplayBackendResult::Ok;
  }
  return (result == 2) ? DisplayBackendResult::NotResponding : DisplayBackendResult::Failed;
}

}  // namespace

OledBackend::OledBackend() : wireStarted_(false), address_(0) {}

uint8_t OledBackend::address() const {
  return address_;
}

bool OledBackend::probe(uint8_t address) {
  Wire.beginTransmission(address);
  return Wire.endTransmission() == 0;
}

DisplayBackendResult OledBackend::begin() {
  address_ = 0;
  if (!wireStarted_) {
    if (!Wire.begin(static_cast<int>(config::kI2cSda), static_cast<int>(config::kI2cScl),
                    config::kI2cHz)) {
      return DisplayBackendResult::Failed;
    }
    Wire.setTimeOut(kI2cTimeoutMs);
    wireStarted_ = true;
  }
  uint8_t found = 0;
  if (probe(config::kOledAddressPrimary)) {
    found = config::kOledAddressPrimary;
  } else if (probe(config::kOledAddressSecondary)) {
    found = config::kOledAddressSecondary;
  } else {
    return DisplayBackendResult::NotResponding;
  }
  address_ = found;

  const bool sh1106 = config::kOledController == config::OledController::Sh1106;
  const uint8_t comPins = (config::kOledHeight == 64) ? 0x12 : 0x02;
  const uint8_t common[] = {
      0xAE,                                            // display off
      0xD5, 0x80,                                      // clock divide / oscillator
      0xA8, static_cast<uint8_t>(config::kOledHeight - 1),  // multiplex ratio
      0xD3, 0x00,                                      // display offset 0
      0x40,                                            // start line 0
      0xA1,                                            // segment remap (column 127 = SEG0)
      0xC8,                                            // COM scan direction: remapped
      0xDA, comPins,                                   // COM pin configuration
      0x81, static_cast<uint8_t>(config::kOledContrast),  // contrast (config.h)
      0xD9, 0xF1,                                      // pre-charge period
      0xDB, 0x40,                                      // VCOMH deselect level
      0xA4,                                            // display follows RAM
      0xA6,                                            // normal (not inverted)
  };
  DisplayBackendResult r = sendCommands(common, static_cast<uint8_t>(sizeof(common)));
  if (r != DisplayBackendResult::Ok) {
    address_ = 0;
    return r;
  }
  if (sh1106) {
    const uint8_t pump[] = {0xAD, 0x8B};  // SH1106: DC-DC converter on
    r = sendCommands(pump, static_cast<uint8_t>(sizeof(pump)));
  } else {
    const uint8_t pump[] = {0x8D, 0x14, 0x20, 0x02};  // SSD1306: charge pump on; page addressing
    r = sendCommands(pump, static_cast<uint8_t>(sizeof(pump)));
  }
  if (r != DisplayBackendResult::Ok) {
    address_ = 0;
    return r;
  }

  uint8_t blank[config::kOledWidth];
  memset(blank, 0, sizeof(blank));
  for (uint8_t page = 0; page < pageCount(); ++page) {
    r = writePage(page, blank);
    if (r != DisplayBackendResult::Ok) {
      address_ = 0;
      return r;
    }
  }
  const uint8_t on[] = {0xAF};
  r = sendCommands(on, 1);
  if (r != DisplayBackendResult::Ok) {
    address_ = 0;
  }
  return r;
}

DisplayBackendResult OledBackend::present(const DisplayFrame& frame) {
  if (address_ == 0) {
    return DisplayBackendResult::Failed;
  }
  uint8_t columns[config::kOledWidth];
  for (size_t line = 0; line < kDisplayLineCount; ++line) {
    memset(columns, 0, sizeof(columns));
    const char* text = frame.lines[line];
    for (size_t i = 0; i < kDisplayLineLength && text[i] != '\0'; ++i) {
      const unsigned char c = static_cast<unsigned char>(text[i]);
      const uint8_t glyph = (c >= 0x20 && c <= 0x7E) ? static_cast<uint8_t>(c - 0x20)
                                                     : static_cast<uint8_t>('?' - 0x20);
      const size_t x = i * kCellWidth;
      for (size_t col = 0; col < 5 && x + col < sizeof(columns); ++col) {
        columns[x + col] = kFont5x7[glyph][col];
      }
    }
    const DisplayBackendResult r = writePage(pageForLine(line), columns);
    if (r != DisplayBackendResult::Ok) {
      return r;  // not completely delivered: never report Ok
    }
  }
  return DisplayBackendResult::Ok;
}

DisplayBackendResult OledBackend::presentBitmap(const uint8_t* pixels, size_t length) {
  if (address_ == 0 || pixels == nullptr || length != kDisplayBitmapBytes) {
    return DisplayBackendResult::Failed;
  }
  for (uint8_t page = 0; page < pageCount(); ++page) {
    const DisplayBackendResult r = writePage(page, pixels + page * config::kOledWidth);
    if (r != DisplayBackendResult::Ok) {
      return r;
    }
  }
  return DisplayBackendResult::Ok;
}

DisplayBackendResult OledBackend::setPanelOn(bool on) {
  if (address_ == 0) {
    return DisplayBackendResult::Failed;
  }
  const uint8_t command[] = {static_cast<uint8_t>(on ? 0xAF : 0xAE)};
  return sendCommands(command, 1);
}

DisplayBackendResult OledBackend::sendCommands(const uint8_t* commands, uint8_t count) {
  Wire.beginTransmission(address_);
  Wire.write(kControlCommands);
  Wire.write(commands, count);
  return mapWireResult(Wire.endTransmission());
}

// Page addressing works on both controllers: page, then column low/high nibble.
DisplayBackendResult OledBackend::writePage(uint8_t page, const uint8_t* columns) {
  const uint8_t offset =
      (config::kOledController == config::OledController::Sh1106) ? kSh1106ColumnOffset : 0;
  const uint8_t position[] = {
      static_cast<uint8_t>(0xB0 | (page & 0x07)),
      static_cast<uint8_t>(0x00 | (offset & 0x0F)),
      static_cast<uint8_t>(0x10 | (offset >> 4)),
  };
  DisplayBackendResult r = sendCommands(position, static_cast<uint8_t>(sizeof(position)));
  if (r != DisplayBackendResult::Ok) {
    return r;
  }
  for (size_t start = 0; start < config::kOledWidth; start += kDataBytesPerWrite) {
    Wire.beginTransmission(address_);
    Wire.write(kControlData);
    Wire.write(columns + start, kDataBytesPerWrite);
    r = mapWireResult(Wire.endTransmission());
    if (r != DisplayBackendResult::Ok) {
      return r;
    }
  }
  return DisplayBackendResult::Ok;
}

}  // namespace visionx

#endif  // ARDUINO_ARCH_ESP32
// END OF FILE: lib/OledDisplay/OledBackend.cpp

// ================================================================================================
// FILE: lib/EncoderManager/EncoderManager.cpp
// ================================================================================================
// VisionX V1 - Module 3: EncoderManager, hardware adapter.
//
// Built for the ESP32 target only. PlatformIO compiles every source file of a
// library once any of its headers is included, so without this guard a host
// test that includes only QuadratureDecoder.h would also try to build this
// file and fail on <Arduino.h>.
#if defined(ARDUINO_ARCH_ESP32)


#include <Arduino.h>


// The interrupt path (handleEdge, readQuadratureState, digitalRead and the
// QuadratureDecoder calls) is not placed in IRAM. That is correct only while
// Arduino-ESP32 installs its GPIO interrupt service without the IRAM flag,
// which is the case when CONFIG_ARDUINO_ISR_IRAM is off (the project's current
// configuration). Stop the build rather than run a flash-resident handler in
// IRAM mode.
#if defined(CONFIG_ARDUINO_ISR_IRAM) && CONFIG_ARDUINO_ISR_IRAM
#error "EncoderManager's interrupt path is not IRAM-safe; CONFIG_ARDUINO_ISR_IRAM must be off"
#endif

namespace visionx {

constexpr size_t EncoderManager::kEventQueueCapacity;
constexpr uint32_t EncoderManager::kButtonDebounceMs;

namespace {

// ---- Provisional hardware assumptions (confirm on the real encoder) ---------

constexpr uint8_t kClkPin = static_cast<uint8_t>(config::kEncoderClk);
constexpr uint8_t kDtPin = static_cast<uint8_t>(config::kEncoderDt);
constexpr uint8_t kSwPin = static_cast<uint8_t>(config::kEncoderSw);

// The push button pulls SW to GND: LOW = pressed, with the internal pull-up.
const int kButtonPressedLevel = LOW;

// The single place to flip the rotation sign if clockwise turns out negative.
const bool kReverseDirection = false;

// ---- Shared with the interrupt handler ---------------------------------------

// Guards gActiveEncoder and the active manager's decoder_ (portENTER_CRITICAL_ISR
// in the handler, portENTER_CRITICAL in main-loop code). Entering disables
// interrupts on the current core, takes the spinlock against the other core,
// and calls an external function, so no shared value is kept in a register
// across it.
portMUX_TYPE gEncoderLock = portMUX_INITIALIZER_UNLOCKED;

// The manager the handler feeds, or null. Read and written only under
// gEncoderLock. Clearing it under the lock is what guarantees that no handler
// touches a manager afterwards: a handler either finished its locked section
// before, or takes the lock later and finds null. That does not depend on when
// detachInterrupt() takes effect.
EncoderManager* gActiveEncoder = nullptr;

uint8_t readQuadratureState() {
  const uint8_t clk = (digitalRead(kClkPin) == HIGH) ? 1 : 0;
  const uint8_t dt = (digitalRead(kDtPin) == HIGH) ? 1 : 0;
  return static_cast<uint8_t>((clk << 1) | dt);
}

bool readButtonPressedLevel() {
  return digitalRead(kSwPin) == kButtonPressedLevel;
}

int32_t saturatingAdd(int32_t a, int32_t b) {
  const int64_t sum = static_cast<int64_t>(a) + static_cast<int64_t>(b);
  if (sum > INT32_MAX) {
    return INT32_MAX;
  }
  if (sum < INT32_MIN) {
    return INT32_MIN;
  }
  return static_cast<int32_t>(sum);
}

}  // namespace

EncoderManager::EncoderManager()
    : decoder_(),
      initialized_(false),
      interruptsAttached_(false),
      position_(0),
      buttonStable_(false),
      buttonRaw_(false),
      buttonRawChangeMs_(0),
      buttonEventsArmed_(false),
      queueHead_(0),
      queueCount_(0),
      droppedEvents_(0) {
  for (size_t i = 0; i < kEventQueueCapacity; ++i) {
    queue_[i].type = EncoderEventType::Rotation;
    queue_[i].delta = 0;
    queue_[i].timestampMs = 0;
  }
}

EncoderManager::~EncoderManager() {
  deactivate();
  detachInterrupts();
}

void EncoderManager::begin() {
  // First make sure no handler can use this object while it is reset.
  initialized_ = false;
  deactivate();
  detachInterrupts();

  pinMode(kClkPin, INPUT_PULLUP);
  pinMode(kDtPin, INPUT_PULLUP);
  pinMode(kSwPin, INPUT_PULLUP);

  // Start from the current levels so that the starting state is not a step,
  // and become the manager the handler feeds.
  const uint8_t state = readQuadratureState();
  portENTER_CRITICAL(&gEncoderLock);
  decoder_.reset(state);
  gActiveEncoder = this;
  portEXIT_CRITICAL(&gEncoderLock);
  position_ = 0;

  // Take the current button level as the debounced state, without an event.
  // If the button is already held, buttonPressed() is true, its release
  // produces no event, and events start with the next full press.
  const bool pressed = readButtonPressedLevel();
  buttonStable_ = pressed;
  buttonRaw_ = pressed;
  buttonRawChangeMs_ = 0;  // only read after a raw change has set it
  buttonEventsArmed_ = !pressed;

  queueHead_ = 0;
  queueCount_ = 0;

  attachInterrupt(kClkPin, &EncoderManager::handleEdge, CHANGE);
  attachInterrupt(kDtPin, &EncoderManager::handleEdge, CHANGE);
  interruptsAttached_ = true;
  initialized_ = true;
}

void EncoderManager::update(uint32_t nowMs) {
  if (!initialized_) {
    return;
  }

  // Rotation.
  portENTER_CRITICAL(&gEncoderLock);
  int32_t detents = decoder_.takeDetents();
  portEXIT_CRITICAL(&gEncoderLock);

  if (detents != 0) {
    if (kReverseDirection) {
      detents = -detents;  // |detents| <= QuadratureDecoder::kMaxPendingDetents
    }
    position_ = saturatingAdd(position_, detents);
    pushEvent(EncoderEventType::Rotation, detents, nowMs);
  }

  // Button: accept a new level once it has been unchanged for kButtonDebounceMs.
  const bool raw = readButtonPressedLevel();
  if (raw != buttonRaw_) {
    buttonRaw_ = raw;
    buttonRawChangeMs_ = nowMs;
  } else if (raw != buttonStable_ &&
             static_cast<uint32_t>(nowMs - buttonRawChangeMs_) >= kButtonDebounceMs) {
    buttonStable_ = raw;
    if (buttonEventsArmed_) {
      pushEvent(raw ? EncoderEventType::ButtonPressed : EncoderEventType::ButtonReleased, 0,
                nowMs);
    } else if (!raw) {
      buttonEventsArmed_ = true;  // the press held since begin() has ended
    }
  }
}

bool EncoderManager::popEvent(EncoderEvent& event) {
  if (queueCount_ == 0) {
    return false;
  }
  event = queue_[queueHead_];
  queueHead_ = (queueHead_ + 1) % kEventQueueCapacity;
  --queueCount_;
  return true;
}

bool EncoderManager::buttonPressed() const {
  return buttonStable_;
}

int32_t EncoderManager::position() const {
  return position_;
}

uint32_t EncoderManager::droppedEventCount() const {
  return droppedEvents_;
}

bool EncoderManager::buttonRawPressed() const {
  return initialized_ && buttonRaw_;
}

// Interrupt handler for CLK and DT edges: two pin reads, then, under the
// spinlock, one constant-time decoder step for the active manager (if any).
// No allocation, logging, waiting or queue access.
void EncoderManager::handleEdge() {
  const uint8_t state = readQuadratureState();
  portENTER_CRITICAL_ISR(&gEncoderLock);
  EncoderManager* const active = gActiveEncoder;
  if (active != nullptr) {
    active->decoder_.onState(state);
  }
  portEXIT_CRITICAL_ISR(&gEncoderLock);
}

void EncoderManager::deactivate() {
  portENTER_CRITICAL(&gEncoderLock);
  if (gActiveEncoder == this) {
    gActiveEncoder = nullptr;
  }
  portEXIT_CRITICAL(&gEncoderLock);
}

void EncoderManager::pushEvent(EncoderEventType type, int32_t delta, uint32_t timestampMs) {
  if (queueCount_ == kEventQueueCapacity) {
    // Full: keep the queued events, drop the new one.
    if (droppedEvents_ != UINT32_MAX) {
      ++droppedEvents_;
    }
    return;
  }
  const size_t tail = (queueHead_ + queueCount_) % kEventQueueCapacity;
  queue_[tail].type = type;
  queue_[tail].delta = delta;
  queue_[tail].timestampMs = timestampMs;
  ++queueCount_;
}

void EncoderManager::detachInterrupts() {
  if (interruptsAttached_) {
    detachInterrupt(kClkPin);
    detachInterrupt(kDtPin);
    interruptsAttached_ = false;
  }
}

}  // namespace visionx

#endif  // ARDUINO_ARCH_ESP32
// END OF FILE: lib/EncoderManager/EncoderManager.cpp

// ================================================================================================
// FILE: lib/TouchManager/GpioTouchInput.cpp
// ================================================================================================
// VisionX V1 - Module 4: ESP32 GPIO implementation of ITouchInput.
//
// Built for the ESP32 target only, so that a host test which includes the
// TouchManager headers does not also compile Arduino code (PlatformIO builds
// every source of a library once any of its headers is included).
#if defined(ARDUINO_ARCH_ESP32)


#include <Arduino.h>

#include "esp_attr.h"
#include "esp_timer.h"
#include "hal/gpio_ll.h"
#include "soc/gpio_struct.h"

namespace visionx {

namespace {

constexpr uint8_t kTouchPin = static_cast<uint8_t>(config::kTouchSignal);
constexpr gpio_num_t kTouchGpioNum = static_cast<gpio_num_t>(config::kTouchSignal);

// The edge log. Static storage, written only by onTouchEdge() (producer) and
// read only from the main loop through GpioTouchInput (consumer).
TouchEdgeRing<config::kTouchEdgeRing> gTouchEdges;

// GPIO interrupt handler (CHANGE on the touch pin). Everything it runs is in
// IRAM or ROM: the inlined register read of the input level (gpio_ll), the
// IDF timer (esp_timer_get_time, IRAM in ESP-IDF 4.4; the 64-bit division is
// the ROM's __udivdi3) and the forced-inline ring push. No allocation, lock,
// logging or waiting. The time is computed exactly as Arduino's millis().
//
// Arduino-ESP32 2.0.17 dispatches GPIO interrupts through its own
// __onPinInterrupt, which is IRAM-resident only with CONFIG_ARDUINO_ISR_IRAM
// (off here); the GPIO interrupt is then allocated without
// ESP_INTR_FLAG_IRAM and is held off while the flash cache is disabled
// (flash writes), so an edge during a flash write is logged late, with the
// level current at that moment. TouchManager's sampling covers that case.
void IRAM_ATTR onTouchEdge() {
  const bool high = gpio_ll_get_level(&GPIO, kTouchGpioNum) != 0;
  const uint32_t nowMs = static_cast<uint32_t>(esp_timer_get_time() / 1000ULL);
  gTouchEdges.push(high, nowMs);
}

}  // namespace

GpioTouchInput::GpioTouchInput() : attached_(false) {}

GpioTouchInput::~GpioTouchInput() {
  if (attached_) {
    detachInterrupt(kTouchPin);
    attached_ = false;
  }
}

// A weak internal pull towards the "released" level: the TTP223 drives its
// output push-pull, which overrides it, but a disconnected or broken SIG wire
// then reads as released instead of floating (a floating input would produce
// random taps). Polarity as TouchManager resolves it: active-high (the TTP223
// factory setting, also while config.h leaves it Unverified) pulls down;
// active-low pulls up.
bool GpioTouchInput::configure() {
  if (attached_) {
    detachInterrupt(kTouchPin);  // never attach twice
    attached_ = false;
  }
  pinMode(kTouchPin, config::kTouchPolarity == config::TouchPolarity::ActiveLow ? INPUT_PULLUP
                                                                                 : INPUT_PULLDOWN);
  gTouchEdges.discardAll();  // edges from before this configuration belong to nothing
  attachInterrupt(kTouchPin, &onTouchEdge, CHANGE);
  attached_ = true;
  return true;
}

bool GpioTouchInput::readLevelHigh() {
  return digitalRead(kTouchPin) == HIGH;
}

bool GpioTouchInput::popEdge(bool& levelHigh, uint32_t& timestampMs) {
  return gTouchEdges.pop(levelHigh, timestampMs);
}

uint32_t GpioTouchInput::edgeOverflows() const {
  return gTouchEdges.overflows();
}

}  // namespace visionx

#endif  // ARDUINO_ARCH_ESP32
// END OF FILE: lib/TouchManager/GpioTouchInput.cpp

// ================================================================================================
// FILE: lib/TouchManager/TouchManager.cpp
// ================================================================================================


namespace visionx {

constexpr size_t TouchManager::kEventQueueCapacity;
constexpr uint32_t TouchManager::kDefaultStableMs;
constexpr uint32_t TouchManager::kMaxEdgesPerUpdate;

namespace {

// Provisional defaults used while config.h leaves a value Unverified: the
// TTP223 datasheet's factory setting (AHLB and TOG option pads open) is an
// active-high, momentary output. Not verified on this module; config.h takes
// precedence once it records the measured values.
const bool kProvisionalActiveHigh = true;

}  // namespace

TouchManager::TouchManager(ITouchInput* input, uint32_t stableMs)
    : input_(input),
      stableMs_(stableMs),
      state_(TouchState::NotInitialized),
      lastError_(TouchError::None),
      activeHigh_(kProvisionalActiveHigh),
      polarityProvisional_(false),
      outputModeProvisional_(false),
      stableTouched_(false),
      rawTouched_(false),
      changePending_(false),
      rawChangeMs_(0),
      eventsArmed_(false),
      queueHead_(0),
      queueCount_(0),
      droppedEvents_(0),
      rejectedGlitches_(0),
      edgeOverflows_(0),
      edgesReplayed_(0),
      lastInputOverflows_(0) {
  for (size_t i = 0; i < kEventQueueCapacity; ++i) {
    queue_[i].type = TouchEventType::TouchDown;
    queue_[i].timestampMs = 0;
  }
}

TouchError TouchManager::begin() {
  // Start from a clean, inactive state; Ready only at the very end.
  state_ = TouchState::InitFailed;
  activeHigh_ = kProvisionalActiveHigh;
  polarityProvisional_ = false;
  outputModeProvisional_ = false;
  stableTouched_ = false;
  rawTouched_ = false;
  changePending_ = false;
  rawChangeMs_ = 0;
  eventsArmed_ = false;
  queueHead_ = 0;
  queueCount_ = 0;

  if (input_ == nullptr) {
    lastError_ = TouchError::NoInput;
    return lastError_;
  }

  switch (config::kTouchOutputMode) {
    case config::TouchOutputMode::Momentary:
      outputModeProvisional_ = false;
      break;
    case config::TouchOutputMode::Unverified:
      outputModeProvisional_ = true;  // provisional: momentary
      break;
    case config::TouchOutputMode::Toggle:
      lastError_ = TouchError::UnsupportedOutputMode;
      return lastError_;
    default:
      lastError_ = TouchError::InvalidConfiguration;
      return lastError_;
  }

  switch (config::kTouchPolarity) {
    case config::TouchPolarity::ActiveHigh:
      activeHigh_ = true;
      polarityProvisional_ = false;
      break;
    case config::TouchPolarity::ActiveLow:
      activeHigh_ = false;
      polarityProvisional_ = false;
      break;
    case config::TouchPolarity::Unverified:
      activeHigh_ = kProvisionalActiveHigh;
      polarityProvisional_ = true;
      break;
    default:
      lastError_ = TouchError::InvalidConfiguration;
      return lastError_;
  }

  if (!input_->configure()) {
    lastError_ = TouchError::InputConfigFailed;
    return lastError_;
  }
  // Edges logged before this point belong to no event.
  lastInputOverflows_ = input_->edgeOverflows();
  discardEdges();

  // The current level becomes the stable state without an event. A touch
  // already held now is reported by isTouched(), but produces no TouchDown and
  // no TouchUp; events start with the next full touch.
  const bool touched = (input_->readLevelHigh() == activeHigh_);
  stableTouched_ = touched;
  rawTouched_ = touched;
  eventsArmed_ = !touched;

  lastError_ = TouchError::None;
  state_ = TouchState::Ready;
  return lastError_;
}

void TouchManager::update(uint32_t nowMs) {
  if (state_ != TouchState::Ready) {
    return;
  }

  // 1. Edges were lost: the log no longer describes what happened.
  const uint32_t overflows = input_->edgeOverflows();
  if (overflows != lastInputOverflows_) {
    lastInputOverflows_ = overflows;
    saturatingIncrement(edgeOverflows_);
    resynchronize();
    return;
  }

  // 2. Logged edges, oldest first, each at its own time.
  bool levelHigh = false;
  uint32_t edgeMs = 0;
  uint32_t replayed = 0;
  while (replayed < kMaxEdgesPerUpdate && input_->popEdge(levelHigh, edgeMs)) {
    ++replayed;
    saturatingIncrement(edgesReplayed_);
    observeEdge(levelHigh == activeHigh_, edgeMs, nowMs);
  }
  if (replayed == kMaxEdgesPerUpdate) {
    // More edges may still be logged: they are older than a sample taken now,
    // so the sample waits for the next update().
    return;
  }

  // 3. The level now. Normally the last edge already reported it; otherwise
  //    (no edge log, or an edge it missed) the change is dated to this update,
  //    exactly as sampling alone always did.
  const bool touched = (input_->readLevelHigh() == activeHigh_);
  if (touched != rawTouched_) {
    applyChange(touched, nowMs);
  }
  settle(nowMs);
}

void TouchManager::observeEdge(bool touched, uint32_t t, uint32_t nowMs) {
  // An edge never moves time past this update (logged after nowMs was read)
  // nor before the pending change (dated by a sample taken before the edge
  // was popped). Wrap-safe signed differences of millis() values.
  if (static_cast<int32_t>(t - nowMs) > 0) {
    t = nowMs;
  }
  if (changePending_ && static_cast<int32_t>(t - rawChangeMs_) < 0) {
    t = rawChangeMs_;
  }
  settle(t);  // the previous level lasted until this edge
  if (touched != rawTouched_) {
    applyChange(touched, t);
  }
}

void TouchManager::applyChange(bool touched, uint32_t t) {
  if (changePending_ && touched == stableTouched_) {
    saturatingIncrement(rejectedGlitches_);  // reverted before it became stable
  }
  rawTouched_ = touched;
  rawChangeMs_ = t;
  changePending_ = (touched != stableTouched_);
}

void TouchManager::settle(uint32_t t) {
  if (!changePending_ ||
      static_cast<int32_t>(t - rawChangeMs_) < static_cast<int32_t>(stableMs_)) {
    return;
  }
  stableTouched_ = rawTouched_;
  changePending_ = false;
  if (eventsArmed_) {
    pushEvent(stableTouched_ ? TouchEventType::TouchDown : TouchEventType::TouchUp,
              rawChangeMs_);
  } else if (!stableTouched_) {
    eventsArmed_ = true;  // the touch held since begin() (or a resync) has ended
  }
}

void TouchManager::resynchronize() {
  discardEdges();
  const bool touched = (input_->readLevelHigh() == activeHigh_);
  stableTouched_ = touched;
  rawTouched_ = touched;
  changePending_ = false;
  // A touch in progress now produces no events (as after begin()); events
  // start with the next full touch.
  eventsArmed_ = !touched;
}

void TouchManager::discardEdges() {
  bool levelHigh = false;
  uint32_t edgeMs = 0;
  for (uint32_t i = 0; i < kMaxEdgesPerUpdate && input_->popEdge(levelHigh, edgeMs); ++i) {
  }
}

bool TouchManager::isTouched() const {
  return state_ == TouchState::Ready && stableTouched_;
}

bool TouchManager::popEvent(TouchEvent& event) {
  if (queueCount_ == 0) {
    return false;
  }
  event = queue_[queueHead_];
  queueHead_ = (queueHead_ + 1) % kEventQueueCapacity;
  --queueCount_;
  return true;
}

TouchStatus TouchManager::status() const {
  TouchStatus s;
  s.state = state_;
  s.lastError = lastError_;
  s.polarityProvisional = polarityProvisional_;
  s.outputModeProvisional = outputModeProvisional_;
  s.droppedEvents = droppedEvents_;
  s.rejectedGlitches = rejectedGlitches_;
  s.edgeOverflows = edgeOverflows_;
  s.edgesReplayed = edgesReplayed_;
  return s;
}

void TouchManager::pushEvent(TouchEventType type, uint32_t timestampMs) {
  if (queueCount_ == kEventQueueCapacity) {
    saturatingIncrement(droppedEvents_);  // full: keep the queued events
    return;
  }
  const size_t tail = (queueHead_ + queueCount_) % kEventQueueCapacity;
  queue_[tail].type = type;
  queue_[tail].timestampMs = timestampMs;
  ++queueCount_;
}

}  // namespace visionx
// END OF FILE: lib/TouchManager/TouchManager.cpp

// ================================================================================================
// FILE: lib/TouchGesture/TouchGesture.cpp
// ================================================================================================

namespace visionx {

constexpr size_t TouchGesture::kEventQueueCapacity;
constexpr uint32_t TouchGesture::kDefaultMaxTapMs;
constexpr uint32_t TouchGesture::kDefaultTapGapMs;
constexpr uint32_t TouchGesture::kDefaultLongPressMs;
constexpr uint8_t TouchGesture::kMaxTaps;
constexpr uint32_t TouchGesture::kDefaultSettleMs;
constexpr uint32_t TouchGesture::kMinSettleMs;
constexpr uint32_t TouchGesture::kMaxTimingMs;

namespace {

// Wrap-safe elapsed time from `from` to `to`, 0 if `to` is before `from`
// (signed difference of millis() values; valid while below 2^31).
uint32_t elapsed(uint32_t from, uint32_t to) {
  const int32_t d = static_cast<int32_t>(to - from);
  return d > 0 ? static_cast<uint32_t>(d) : 0;
}

static_assert(TouchGesture::kMaxTaps == 3,
              "flushPendingTaps() maps 1, 2 and 3 taps to Tap, DoubleTap and TripleTap");

bool inRange(uint32_t value, uint32_t min) {
  return value >= min && value <= TouchGesture::kMaxTimingMs;
}

}  // namespace

GestureTiming TouchGesture::defaultTiming() {
  GestureTiming t;
  t.maxTapMs = kDefaultMaxTapMs;
  t.tapGapMs = kDefaultTapGapMs;
  t.longPressMs = kDefaultLongPressMs;
  t.settleMs = kDefaultSettleMs;
  return t;
}

TouchGesture::TouchGesture(TouchManager* touch, const GestureTiming& timing)
    : touch_(touch),
      timing_(timing),
      state_(GestureState::NotInitialized),
      lastError_(GestureError::None),
      pressActive_(false),
      pressStartMs_(0),
      longPressEmitted_(false),
      pendingTaps_(0),
      lastTapUpMs_(0),
      queueHead_(0),
      queueCount_(0),
      droppedEvents_(0),
      ignoredTouchEvents_(0),
      discardedSequences_(0),
      cancelledSequences_(0),
      touchDiscontinuities_(0),
      seenTouchDropped_(0),
      seenEdgeOverflows_(0) {
  for (size_t i = 0; i < kEventQueueCapacity; ++i) {
    queue_[i].type = GestureType::Tap;
    queue_[i].timestampMs = 0;
  }
}

GestureError TouchGesture::begin() {
  state_ = GestureState::InitFailed;
  pressActive_ = false;
  pressStartMs_ = 0;
  longPressEmitted_ = false;
  pendingTaps_ = 0;
  lastTapUpMs_ = 0;
  queueHead_ = 0;
  queueCount_ = 0;

  if (touch_ == nullptr) {
    lastError_ = GestureError::NoTouchManager;
    return lastError_;
  }
  const TouchStatus touchStatus = touch_->status();
  seenTouchDropped_ = touchStatus.droppedEvents;
  seenEdgeOverflows_ = touchStatus.edgeOverflows;
  if (!inRange(timing_.maxTapMs, 1) || !inRange(timing_.tapGapMs, 1) ||
      !inRange(timing_.longPressMs, 1) || !inRange(timing_.settleMs, kMinSettleMs) ||
      timing_.maxTapMs >= timing_.longPressMs) {
    lastError_ = GestureError::InvalidTiming;
    return lastError_;
  }

  lastError_ = GestureError::None;
  state_ = GestureState::Ready;
  return lastError_;
}

void TouchGesture::update(uint32_t nowMs) {
  if (state_ != GestureState::Ready) {
    return;
  }

  if (touch_->status().state == TouchState::Ready) {
    // 1. Every queued touch event, in order; decisions use their timestamps.
    //    Bounded: TouchManager holds at most kEventQueueCapacity events.
    TouchEvent event;
    while (touch_->popEvent(event)) {
      handleTouchEvent(event);
    }
    // Events were lost after the ones just handled (the newest are the ones
    // dropped), or the edge log overflowed and TouchManager resynchronized:
    // the press in progress and the waiting sequence are no longer complete.
    if (touchLossSeen()) {
      saturatingIncrement(touchDiscontinuities_);
      pressActive_ = false;
      longPressEmitted_ = false;
      cancelPendingTaps();
    }
    // TouchManager changes its stable state only in its update(), queueing an
    // event for every change it accepts (or counting it as dropped). So a press
    // still open here while the stable state is released means its TouchUp was
    // dropped: abandon it and the sequence it belonged to.
    if (pressActive_ && !touch_->isTouched()) {
      pressActive_ = false;
      longPressEmitted_ = false;
      saturatingIncrement(ignoredTouchEvents_);
      cancelPendingTaps();
    }
  } else {
    // Without a ready TouchManager neither the press nor a sequence can finish
    // normally.
    pressActive_ = false;
    longPressEmitted_ = false;
    cancelPendingTaps();
  }

  // 2. Long press while still held, exactly once per press. The extra
  //    settleMs lets a release that happened before the threshold, but is
  //    still being debounced, arrive (and be handled above) first. Waiting
  //    taps are cancelled, not reported.
  if (pressActive_ && !longPressEmitted_ && touch_->isTouched() &&
      elapsed(pressStartMs_, nowMs) >= timing_.longPressMs + timing_.settleMs) {
    cancelPendingTaps();
    pushEvent(GestureType::LongPress, pressStartMs_ + timing_.longPressMs);
    longPressEmitted_ = true;
  }

  // 3. End of the multi-tap wait, if no further press has started. The extra
  //    settleMs lets a press that started in time, but is still being
  //    debounced, arrive first.
  if (pendingTaps_ != 0 && !pressActive_ &&
      elapsed(lastTapUpMs_, nowMs) > timing_.tapGapMs + timing_.settleMs) {
    flushPendingTaps();
  }
}

bool TouchGesture::popEvent(GestureEvent& event) {
  if (queueCount_ == 0) {
    return false;
  }
  event = queue_[queueHead_];
  queueHead_ = (queueHead_ + 1) % kEventQueueCapacity;
  --queueCount_;
  return true;
}

size_t TouchGesture::discardQueued() {
  const size_t n = queueCount_;
  queueHead_ = 0;
  queueCount_ = 0;
  return n;
}

GestureStatus TouchGesture::status() const {
  GestureStatus s;
  s.state = state_;
  s.lastError = lastError_;
  s.droppedEvents = droppedEvents_;
  s.ignoredTouchEvents = ignoredTouchEvents_;
  s.discardedSequences = discardedSequences_;
  s.cancelledSequences = cancelledSequences_;
  s.touchDiscontinuities = touchDiscontinuities_;
  return s;
}

bool TouchGesture::idle() const {
  return !pressActive_ && pendingTaps_ == 0;
}

bool TouchGesture::pressPending() const {
  return pressActive_ && !longPressEmitted_;
}

void TouchGesture::handleTouchEvent(const TouchEvent& event) {
  const uint32_t t = event.timestampMs;

  if (event.type == TouchEventType::TouchDown) {
    if (pressActive_) {
      // A second TouchDown without a TouchUp (e.g. an event lost upstream):
      // the unfinished press and its sequence are abandoned; this one starts
      // fresh.
      saturatingIncrement(ignoredTouchEvents_);
      cancelPendingTaps();
    }
    // A waiting tap sequence whose gap had already passed is complete.
    if (pendingTaps_ != 0 && elapsed(lastTapUpMs_, t) > timing_.tapGapMs) {
      flushPendingTaps();
    }
    pressActive_ = true;
    pressStartMs_ = t;
    longPressEmitted_ = false;
    return;
  }

  // TouchUp.
  if (!pressActive_) {
    // No TouchDown was received for it (e.g. the press began before this
    // module started, or an event was lost upstream): no gesture.
    saturatingIncrement(ignoredTouchEvents_);
    return;
  }
  pressActive_ = false;

  if (longPressEmitted_) {
    longPressEmitted_ = false;
    return;  // already reported while held; the release adds nothing
  }

  const uint32_t duration = elapsed(pressStartMs_, t);
  if (duration >= timing_.longPressMs) {
    // Held past the threshold, but both events were processed only now.
    cancelPendingTaps();
    pushEvent(GestureType::LongPress, pressStartMs_ + timing_.longPressMs);
    return;
  }

  if (duration <= timing_.maxTapMs) {
    // Any waiting taps were continued in time (checked at this press's
    // TouchDown). The sequence is decided only when the gap after this tap
    // has passed. Counting stops at kMaxTaps + 1 ("too many").
    if (pendingTaps_ <= kMaxTaps) {
      ++pendingTaps_;
    }
    lastTapUpMs_ = t;
    return;
  }

  // Longer than a tap, shorter than a long press: no command, and the
  // sequence it interrupted ends without a gesture.
  cancelPendingTaps();
  pushEvent(GestureType::IncompleteHold, t);
}

void TouchGesture::flushPendingTaps() {
  const uint8_t taps = pendingTaps_;
  pendingTaps_ = 0;
  if (taps == 1) {
    pushEvent(GestureType::Tap, lastTapUpMs_);
  } else if (taps == 2) {
    pushEvent(GestureType::DoubleTap, lastTapUpMs_);
  } else if (taps == kMaxTaps) {
    pushEvent(GestureType::TripleTap, lastTapUpMs_);
  } else if (taps > kMaxTaps) {
    saturatingIncrement(discardedSequences_);  // more taps than any gesture: none
  }
}

void TouchGesture::cancelPendingTaps() {
  if (pendingTaps_ != 0) {
    pendingTaps_ = 0;
    saturatingIncrement(cancelledSequences_);
  }
}

bool TouchGesture::touchLossSeen() {
  const TouchStatus touchStatus = touch_->status();
  const bool changed = touchStatus.droppedEvents != seenTouchDropped_ ||
                       touchStatus.edgeOverflows != seenEdgeOverflows_;
  seenTouchDropped_ = touchStatus.droppedEvents;
  seenEdgeOverflows_ = touchStatus.edgeOverflows;
  return changed;
}

void TouchGesture::pushEvent(GestureType type, uint32_t timestampMs) {
  if (queueCount_ == kEventQueueCapacity) {
    saturatingIncrement(droppedEvents_);  // full: keep the queued gestures
    return;
  }
  const size_t tail = (queueHead_ + queueCount_) % kEventQueueCapacity;
  queue_[tail].type = type;
  queue_[tail].timestampMs = timestampMs;
  ++queueCount_;
}

}  // namespace visionx
// END OF FILE: lib/TouchGesture/TouchGesture.cpp

// ================================================================================================
// FILE: lib/CameraManager/CameraManager.cpp
// ================================================================================================
// VisionX V1 - Module 6: CameraManager, ESP32 implementation.
//
// Built for the ESP32 target only (esp32-camera and PSRAM APIs); a host build
// that includes CameraManager.h does not compile this file. PlatformIO builds
// every source of a library once any of its headers is included.
#if defined(ARDUINO_ARCH_ESP32)


#include <Arduino.h>
#include <string.h>

#include "esp_camera.h"

namespace visionx {

constexpr int CameraManager::kJpegQuality;
constexpr size_t CameraManager::kFrameBufferCount;
constexpr uint16_t CameraManager::kPhotoWidth;
constexpr uint16_t CameraManager::kPhotoHeight;

namespace {

// esp32-camera configuration from config.h. The Y9..Y2 data lines map to the
// driver's D7..D0. SCCB uses the driver's own I2C port (port 1 in this
// framework's configuration); XCLK uses LEDC timer 0 / channel 0.
camera_config_t makeCameraConfig() {
  camera_config_t c;
  memset(&c, 0, sizeof(c));  // every field not set below is 0 / its default
  c.pin_pwdn = config::kCameraPwdn;
  c.pin_reset = config::kCameraReset;
  c.pin_xclk = config::kCameraXclk;
  c.pin_sccb_sda = config::kCameraSiod;
  c.pin_sccb_scl = config::kCameraSioc;
  c.pin_d7 = config::kCameraY9;
  c.pin_d6 = config::kCameraY8;
  c.pin_d5 = config::kCameraY7;
  c.pin_d4 = config::kCameraY6;
  c.pin_d3 = config::kCameraY5;
  c.pin_d2 = config::kCameraY4;
  c.pin_d1 = config::kCameraY3;
  c.pin_d0 = config::kCameraY2;
  c.pin_vsync = config::kCameraVsync;
  c.pin_href = config::kCameraHref;
  c.pin_pclk = config::kCameraPclk;
  c.xclk_freq_hz = static_cast<int>(config::kCameraXclkHz);
  c.ledc_timer = LEDC_TIMER_0;
  c.ledc_channel = LEDC_CHANNEL_0;
  c.pixel_format = PIXFORMAT_JPEG;
  c.frame_size = FRAMESIZE_VGA;
  c.jpeg_quality = CameraManager::kJpegQuality;
  c.fb_count = CameraManager::kFrameBufferCount;
  c.fb_location = CAMERA_FB_IN_PSRAM;
  c.grab_mode = CAMERA_GRAB_WHEN_EMPTY;
  return c;
}

bool isUsableJpeg(const camera_fb_t* fb) {
  return fb->buf != nullptr && fb->len >= 2 && fb->format == PIXFORMAT_JPEG &&
         fb->buf[0] == 0xFF && fb->buf[1] == 0xD8;
}

CameraFrame emptyFrame() {
  CameraFrame f;
  f.data = nullptr;
  f.length = 0;
  f.width = 0;
  f.height = 0;
  return f;
}

}  // namespace

CameraManager::CameraManager()
    : state_(CameraState::NotInitialized),
      lastError_(CameraError::None),
      lastDriverError_(0),
      sensorPid_(0),
      captureFailures_(0),
      heldFrame_(nullptr),
      frameView_(emptyFrame()),
      resolution_(CameraResolution::Vga) {}

CameraManager::~CameraManager() {
  if (heldFrame_ != nullptr) {
    esp_camera_fb_return(static_cast<camera_fb_t*>(heldFrame_));
    heldFrame_ = nullptr;
    frameView_ = emptyFrame();
  }
  if (state_ == CameraState::Ready || state_ == CameraState::ModeError) {
    esp_camera_deinit();
    state_ = CameraState::NotInitialized;
  }
}

CameraError CameraManager::begin() {
  if (state_ == CameraState::Ready || state_ == CameraState::ModeError) {
    return finish(CameraError::None);  // already initialized: no second init
  }

  sensorPid_ = 0;
  if (!psramFound()) {
    state_ = CameraState::InitFailed;
    return finish(CameraError::PsramUnavailable);
  }

  const camera_config_t cameraConfig = makeCameraConfig();
  const esp_err_t err = esp_camera_init(&cameraConfig);
  if (err != ESP_OK) {
    lastDriverError_ = static_cast<int32_t>(err);
    state_ = CameraState::InitFailed;
    return finish(CameraError::DriverInitFailed);
  }

  const sensor_t* sensor = esp_camera_sensor_get();
  sensorPid_ = (sensor != nullptr) ? sensor->id.PID : 0;
  resolution_ = CameraResolution::Vga;
  lastDriverError_ = 0;
  state_ = CameraState::Ready;
  return finish(CameraError::None);
}

CameraError CameraManager::captureJpeg() {
  if (state_ == CameraState::ModeError) {
    return finish(CameraError::ResolutionFailed);  // frame size unknown
  }
  if (state_ != CameraState::Ready) {
    return finish(CameraError::NotReady);
  }
  if (heldFrame_ != nullptr) {
    return finish(CameraError::FrameHeld);  // the held frame stays valid
  }

  camera_fb_t* fb = esp_camera_fb_get();
  if (fb == nullptr) {
    saturatingIncrement(captureFailures_);
    return finish(CameraError::CaptureFailed);
  }
  if (!isUsableJpeg(fb)) {
    esp_camera_fb_return(fb);  // never expose it; return it exactly once
    saturatingIncrement(captureFailures_);
    return finish(CameraError::InvalidFrame);
  }

  heldFrame_ = fb;
  frameView_.data = fb->buf;
  frameView_.length = fb->len;
  frameView_.width = static_cast<uint16_t>(fb->width);
  frameView_.height = static_cast<uint16_t>(fb->height);
  return finish(CameraError::None);
}

bool CameraManager::hasFrame() const {
  return heldFrame_ != nullptr;
}

CameraFrame CameraManager::frame() const {
  return frameView_;
}

CameraError CameraManager::releaseFrame() {
  if (heldFrame_ == nullptr) {
    return finish(CameraError::NoFrame);
  }
  esp_camera_fb_return(static_cast<camera_fb_t*>(heldFrame_));
  heldFrame_ = nullptr;
  frameView_ = emptyFrame();
  return finish(CameraError::None);
}

CameraError CameraManager::end() {
  if (heldFrame_ != nullptr) {
    return finish(CameraError::FrameHeld);
  }
  if (state_ != CameraState::Ready && state_ != CameraState::ModeError) {
    state_ = CameraState::NotInitialized;
    return finish(CameraError::None);
  }
  const esp_err_t err = esp_camera_deinit();
  state_ = CameraState::NotInitialized;
  sensorPid_ = 0;
  if (err != ESP_OK) {
    lastDriverError_ = static_cast<int32_t>(err);
    return finish(CameraError::DriverDeinitFailed);
  }
  return finish(CameraError::None);
}

CameraError CameraManager::setResolution(CameraResolution resolution) {
  if (state_ != CameraState::Ready && state_ != CameraState::ModeError) {
    return finish(CameraError::NotReady);
  }
  if (heldFrame_ != nullptr) {
    return finish(CameraError::FrameHeld);
  }
  if (state_ == CameraState::Ready && resolution == resolution_) {
    return finish(CameraError::None);
  }
  sensor_t* sensor = esp_camera_sensor_get();
  const framesize_t size = (resolution == CameraResolution::Qvga) ? FRAMESIZE_QVGA : FRAMESIZE_VGA;
  if (sensor == nullptr || sensor->set_framesize == nullptr || sensor->set_framesize(sensor, size) != 0) {
    state_ = CameraState::ModeError;  // which size the sensor now has is not known
    return finish(CameraError::ResolutionFailed);
  }
  resolution_ = resolution;
  state_ = CameraState::Ready;
  return finish(CameraError::None);
}

CameraResolution CameraManager::resolution() const {
  return resolution_;
}

CameraStatus CameraManager::status() const {
  CameraStatus s;
  s.state = state_;
  s.lastError = lastError_;
  s.lastDriverError = lastDriverError_;
  s.frameHeld = heldFrame_ != nullptr;
  s.sensorPid = sensorPid_;
  s.captureFailures = captureFailures_;
  return s;
}

CameraError CameraManager::finish(CameraError result) {
  lastError_ = result;
  return result;
}

}  // namespace visionx

#endif  // ARDUINO_ARCH_ESP32
// END OF FILE: lib/CameraManager/CameraManager.cpp

// ================================================================================================
// FILE: lib/StorageManager/MediaIndex.cpp
// ================================================================================================
// VisionX V1 - media metadata on the card: formatting, parsing and the ID
// rule. Pure C++11 (built on the host for the tests and on the ESP32).

#include <stdio.h>
#include <string.h>

namespace visionx {

namespace {

const char kHexDigits[] = "0123456789abcdef";

// Unsigned decimal of at most maxDigits digits, no sign, no spaces.
bool parseDecimal(const char* p, size_t length, size_t maxDigits, uint64_t& out) {
  if (length == 0 || length > maxDigits) {
    return false;
  }
  uint64_t value = 0;
  for (size_t i = 0; i < length; ++i) {
    if (p[i] < '0' || p[i] > '9') {
      return false;
    }
    const uint64_t digit = static_cast<uint64_t>(p[i] - '0');
    if (value > (UINT64_MAX - digit) / 10) {
      return false;  // does not fit 64 bits
    }
    value = value * 10 + digit;
  }
  out = value;
  return true;
}

// Exactly 8 lowercase hex digits.
bool parseHex8(const char* p, size_t length, uint32_t& out) {
  if (length != 8) {
    return false;
  }
  uint32_t value = 0;
  for (size_t i = 0; i < 8; ++i) {
    const char c = p[i];
    uint32_t digit;
    if (c >= '0' && c <= '9') {
      digit = static_cast<uint32_t>(c - '0');
    } else if (c >= 'a' && c <= 'f') {
      digit = static_cast<uint32_t>(c - 'a' + 10);
    } else {
      return false;
    }
    value = (value << 4) | digit;
  }
  out = value;
  return true;
}

}  // namespace

void formatHex8(uint32_t value, char (&out)[9]) {
  for (int i = 7; i >= 0; --i) {
    out[i] = kHexDigits[value & 0x0Fu];
    value >>= 4;
  }
  out[8] = '\0';
}

size_t formatMediaIndexLine(const MediaIndexRecord& r, char (&out)[kMediaIndexLineMax + 1]) {
  out[0] = '\0';
  if (r.id == 0 || r.id > kMediaMaxId) {
    return 0;
  }
  char crc[9];
  char boot[9];
  formatHex8(r.crc32, crc);
  formatHex8(r.bootId, boot);
  const int n = snprintf(out, sizeof(out), "1,%c,%lu,%lu,%s,%lu,%llu,%s\n",
                         r.kind == MediaKind::Photo ? 'p' : 'v', static_cast<unsigned long>(r.id),
                         static_cast<unsigned long>(r.sizeBytes), crc,
                         static_cast<unsigned long>(r.crcOffset),
                         static_cast<unsigned long long>(r.capturedAtMs), boot);
  if (n <= 0 || static_cast<size_t>(n) >= sizeof(out)) {
    out[0] = '\0';
    return 0;
  }
  return static_cast<size_t>(n);
}

bool parseMediaIndexLine(const char* line, size_t length, MediaIndexRecord& out) {
  if (line == nullptr || length == 0 || length > kMediaIndexLineMax) {
    return false;
  }
  // Split into exactly eight comma-separated fields.
  const char* field[8];
  size_t fieldLength[8];
  size_t count = 0;
  size_t start = 0;
  for (size_t i = 0; i <= length; ++i) {
    if (i == length || line[i] == ',') {
      if (count == 8) {
        return false;  // a ninth field
      }
      field[count] = line + start;
      fieldLength[count] = i - start;
      ++count;
      start = i + 1;
    }
  }
  if (count != 8) {
    return false;
  }
  if (fieldLength[0] != 1 || field[0][0] != '1') {
    return false;  // another line-format version (or damage)
  }
  if (fieldLength[1] != 1 || (field[1][0] != 'p' && field[1][0] != 'v')) {
    return false;
  }
  uint64_t id = 0;
  uint64_t size = 0;
  uint64_t offset = 0;
  uint64_t captured = 0;
  if (!parseDecimal(field[2], fieldLength[2], 6, id) || id == 0 || id > kMediaMaxId ||
      !parseDecimal(field[3], fieldLength[3], 10, size) || size > UINT32_MAX ||
      !parseHex8(field[4], fieldLength[4], out.crc32) ||
      !parseDecimal(field[5], fieldLength[5], 10, offset) || offset > size ||
      !parseDecimal(field[6], fieldLength[6], 20, captured) ||
      !parseHex8(field[7], fieldLength[7], out.bootId)) {
    return false;
  }
  out.kind = (field[1][0] == 'p') ? MediaKind::Photo : MediaKind::Video;
  out.id = static_cast<uint32_t>(id);
  out.sizeBytes = static_cast<uint32_t>(size);
  out.crcOffset = static_cast<uint32_t>(offset);
  out.capturedAtMs = captured;
  return true;
}

MediaIndexParser::MediaIndexParser(RecordFunction function, void* context)
    : function_(function),
      context_(context),
      line_(),
      length_(0),
      overlong_(false),
      valid_(0),
      invalid_(0),
      tornTail_(false) {}

void MediaIndexParser::feed(const uint8_t* data, size_t length) {
  for (size_t i = 0; data != nullptr && i < length; ++i) {
    const char c = static_cast<char>(data[i]);
    if (c == '\n') {
      endLine();
      continue;
    }
    if (length_ < kMediaIndexLineMax) {
      line_[length_++] = c;
    } else {
      overlong_ = true;  // keeps reading to the '\n', then rejects the line
    }
  }
}

void MediaIndexParser::endLine() {
  MediaIndexRecord record;
  if (!overlong_ && parseMediaIndexLine(line_, length_, record)) {
    ++valid_;
    if (function_ != nullptr) {
      function_(record, context_);
    }
  } else if (length_ != 0 || overlong_) {
    ++invalid_;  // empty lines are not counted
  }
  length_ = 0;
  overlong_ = false;
}

void MediaIndexParser::finish() {
  tornTail_ = (length_ != 0 || overlong_);
  if (tornTail_) {
    ++invalid_;  // never parsed: it may be cut short in a way that still parses
  }
  length_ = 0;
  overlong_ = false;
}

void MediaHighWater::note(const MediaIndexRecord& record, void* self) {
  MediaHighWater* h = static_cast<MediaHighWater*>(self);
  uint32_t& high = (record.kind == MediaKind::Photo) ? h->photo : h->video;
  if (record.id > high) {
    high = record.id;
  }
}

uint32_t nextMediaId(uint32_t indexHighWater, uint32_t highestFile) {
  uint32_t high = (indexHighWater > highestFile) ? indexHighWater : highestFile;
  if (high > kMediaMaxId) {
    high = kMediaMaxId;
  }
  return high + 1;
}

void formatCardId(uint32_t high, uint32_t low, char (&out)[kCardIdLength + 1]) {
  char a[9];
  char b[9];
  formatHex8(high, a);
  formatHex8(low, b);
  memcpy(out, a, 8);
  memcpy(out + 8, b, 8);
  out[kCardIdLength] = '\0';
}

bool parseCardId(const char* data, size_t length, char (&out)[kCardIdLength + 1]) {
  out[0] = '\0';
  if (data == nullptr || (length != kCardIdLength && length != kCardIdLength + 1)) {
    return false;
  }
  if (length == kCardIdLength + 1 && data[kCardIdLength] != '\n') {
    return false;
  }
  for (size_t i = 0; i < kCardIdLength; ++i) {
    const char c = data[i];
    if (!((c >= '0' && c <= '9') || (c >= 'a' && c <= 'f'))) {
      return false;
    }
  }
  memcpy(out, data, kCardIdLength);
  out[kCardIdLength] = '\0';
  return true;
}

}  // namespace visionx
// END OF FILE: lib/StorageManager/MediaIndex.cpp

// ================================================================================================
// FILE: lib/StorageManager/StorageManager.cpp
// ================================================================================================
// VisionX V1 - Module 8: StorageManager, ESP32 implementation.
//
// Built for the ESP32 target only (Arduino SD library, ESP-IDF VFS); a host
// build that includes StorageManager.h does not compile this file. PlatformIO
// builds every source of a library once any of its headers is included.
//
// Mounting uses the Arduino-ESP32 2.0.17 SD library (SPI mode, FatFs through
// the ESP-IDF VFS at /sd, format_if_empty = false). File operations use the
// POSIX calls of that VFS (open/write/fsync/close/rename/unlink/stat/readdir)
// because, unlike fs::File, they report errors. Behaviour relied on, checked
// in the bundled IDF 4.4.7 FAT VFS (disassembly): open() with
// O_CREAT|O_EXCL maps to FatFs FA_CREATE_NEW (fails if the file exists);
// rename() calls f_rename() directly (fails if the target exists); fsync()
// calls f_sync().
#if defined(ARDUINO_ARCH_ESP32)


#include <Arduino.h>
#include <SD.h>
#include <SPI.h>
#include <dirent.h>
#include <errno.h>
#include <fcntl.h>
#include <stdio.h>
#include <string.h>
#include <sys/stat.h>
#include <unistd.h>

#include "esp_random.h"

namespace visionx {

constexpr uint32_t StorageManager::kMaxSequence;
constexpr size_t StorageManager::kImageNameLength;
constexpr uint8_t StorageManager::kMaxOpenFiles;
constexpr uint32_t StorageManager::kMaxVideoFrames;
constexpr uint32_t StorageManager::kMaxVideoBytes;
constexpr uint64_t StorageManager::kMinFreeForVideo;
constexpr uint32_t StorageManager::kVideoCrcOffset;
static_assert(StorageManager::kVideoCrcOffset == kAviHeaderSize,
              "the video CRC starts right after the AVI header (the first frame chunk)");

namespace {

const char kMountPoint[] = "/sd";
const char kImageDir[] = "/sd/VISIONX";
const char kImagePrefix[] = "IMG_";
const char kVideoPrefix[] = "VID_";
const char kImageExt[] = ".jpg";
const char kVideoExt[] = ".avi";
const char kTempExt[] = ".tmp";
const size_t kListScanLimit = 64;  // sequences collected per list request
const size_t kPathSize = 40;           // "/sd/VISIONX/IMG_000001.jpg" is 26 characters
const size_t kWriteChunk = 8192;       // bytes per write() call
const uint32_t kMaxCollisionSkips = 16;  // existing final names skipped per save
const size_t kMaxTempCleanup = 4;      // stale temporary files removed per scan

// Protocol v2 metadata (MediaIndex.h). 8.3 names; the directory is skipped by
// every media scan (they ignore directories).
const char kMetaDir[] = "/sd/VISIONX/VXMETA";
const char kCardIdPath[] = "/sd/VISIONX/VXMETA/CARD.ID";
const char kCardIdTemp[] = "/sd/VISIONX/VXMETA/CARD.TMP";
const char kIndexPath[] = "/sd/VISIONX/VXMETA/MEDIA.IDX";
const size_t kIndexReadBlock = 256;  // stack buffer of one MEDIA.IDX read

// Dedicated SPI controller (SPI3) for the card, so the global SPI object (and
// its default SS pin GPIO44, the encoder button) is never involved.
SPIClass gSdSpi(HSPI);

bool isMediaErrno(int err) {
  return err == EIO || err == ENODEV;
}

char lowerAscii(char c) {
  return (c >= 'A' && c <= 'Z') ? static_cast<char>(c - 'A' + 'a') : c;
}

bool sameChar(char a, char b, bool anyCase) {
  return anyCase ? lowerAscii(a) == lowerAscii(b) : a == b;
}

// Returns the sequence of "<prefix>nnnnnn<ext>" (4-character prefix and
// extension, exactly kImageNameLength characters, nnnnnn = 000001-999999), or
// 0 if name is anything else. Reads at most kImageNameLength + 1 characters.
// anyCase accepts e.g. "img_000001.JPG" (FAT names are case-insensitive);
// public names must match exactly.
uint32_t parseMediaName(const char* name, const char* prefix, const char* ext, bool anyCase) {
  if (name == nullptr) {
    return 0;
  }
  size_t length = 0;
  while (length <= StorageManager::kImageNameLength && name[length] != '\0') {
    ++length;
  }
  if (length != StorageManager::kImageNameLength) {
    return 0;
  }
  for (size_t i = 0; i < 4; ++i) {
    if (!sameChar(name[i], prefix[i], anyCase)) {
      return 0;
    }
  }
  uint32_t sequence = 0;
  for (size_t i = 4; i < 10; ++i) {
    if (name[i] < '0' || name[i] > '9') {
      return 0;
    }
    sequence = sequence * 10 + static_cast<uint32_t>(name[i] - '0');
  }
  for (size_t i = 0; i < 4; ++i) {
    if (!sameChar(name[10 + i], ext[i], anyCase)) {
      return 0;
    }
  }
  return (sequence >= 1 && sequence <= StorageManager::kMaxSequence) ? sequence : 0;
}

uint32_t parseImageName(const char* name, const char* ext, bool anyCase) {
  return parseMediaName(name, kImagePrefix, ext, anyCase);
}

// Fills all 16 bytes (zero padding after the terminator).
void formatMediaName(char (&out)[16], const char* prefix, uint32_t sequence, const char* ext) {
  memset(out, 0, sizeof(out));
  snprintf(out, sizeof(out), "%s%06lu%s", prefix, static_cast<unsigned long>(sequence), ext);
}

void formatImageName(char (&out)[16], uint32_t sequence, const char* ext) {
  formatMediaName(out, kImagePrefix, sequence, ext);
}

void buildPath(char (&out)[kPathSize], const char* fileName) {
  snprintf(out, sizeof(out), "%s/%s", kImageDir, fileName);
}

StorageCardType mapCardType(sdcard_type_t type) {
  switch (type) {
    case CARD_MMC:
      return StorageCardType::Mmc;
    case CARD_SD:
      return StorageCardType::Sd;
    case CARD_SDHC:
      return StorageCardType::Sdhc;
    case CARD_UNKNOWN:
      return StorageCardType::Unknown;
    default:
      return StorageCardType::None;
  }
}

// Inserts info into entries[0..filled), kept in ascending sequence order and
// limited to capacity; the largest entry drops out when full.
void insertSorted(StorageImageInfo* entries, size_t capacity, size_t& filled,
                  const StorageImageInfo& info) {
  size_t pos = filled;
  while (pos > 0 && entries[pos - 1].sequence > info.sequence) {
    --pos;
  }
  if (pos >= capacity) {
    return;
  }
  size_t last = (filled < capacity) ? filled : capacity - 1;
  for (size_t i = last; i > pos; --i) {
    entries[i] = entries[i - 1];
  }
  entries[pos] = info;
  if (filled < capacity) {
    ++filled;
  }
}

// Inserts `sequence` into seq[0..filled), kept in descending order and
// limited to capacity; the smallest drops out when full.
void insertDescending(uint32_t* seq, size_t capacity, size_t& filled, uint32_t sequence) {
  size_t pos = filled;
  while (pos > 0 && seq[pos - 1] < sequence) {
    --pos;
  }
  if (pos >= capacity) {
    return;
  }
  const size_t last = (filled < capacity) ? filled : capacity - 1;
  for (size_t i = last; i > pos; --i) {
    seq[i] = seq[i - 1];
  }
  seq[pos] = sequence;
  if (filled < capacity) {
    ++filled;
  }
}

// Inserts `sequence` into seq[0..filled), kept in ascending order and limited
// to capacity; the largest drops out when full.
void insertAscending(uint32_t* seq, size_t capacity, size_t& filled, uint32_t sequence) {
  size_t pos = filled;
  while (pos > 0 && seq[pos - 1] > sequence) {
    --pos;
  }
  if (pos >= capacity) {
    return;
  }
  const size_t last = (filled < capacity) ? filled : capacity - 1;
  for (size_t i = last; i > pos; --i) {
    seq[i] = seq[i - 1];
  }
  seq[pos] = sequence;
  if (filled < capacity) {
    ++filled;
  }
}

// MEDIA.IDX lookup for one listing page: the last line that matches a
// wanted id, kind and file size fills that entry's metadata.
struct MetaLookup {
  MediaKind kind;
  const uint32_t* ids;
  const uint32_t* sizes;
  StorageMediaMeta* const* metas;
  size_t count;

  static void visit(const MediaIndexRecord& record, void* self) {
    const MetaLookup* l = static_cast<const MetaLookup*>(self);
    if (record.kind != l->kind) {
      return;
    }
    for (size_t i = 0; i < l->count; ++i) {
      if (l->ids[i] == record.id) {
        if (l->sizes[i] == record.sizeBytes) {  // another file with this name: no values
          StorageMediaMeta& m = *l->metas[i];
          m.crcKnown = true;
          m.crc32 = record.crc32;
          m.crcOffset = record.crcOffset;
          m.capturedAtMs = record.capturedAtMs;
        }
        return;
      }
    }
  }
};

void clearMeta(StorageMediaMeta& m) {
  m.crcKnown = false;
  m.crc32 = 0;
  m.crcOffset = 0;
  m.capturedAtMs = 0;
}

}  // namespace

StorageManager::StorageManager()
    : state_(StorageState::NotMounted),
      cardType_(StorageCardType::None),
      lastResult_(StorageResult::Ok),
      lastErrno_(0),
      mounted_(false),
      capacityKnown_(false),
      totalBytes_(0),
      freeBytes_(0),
      imageCountKnown_(false),
      imageCount_(0),
      nextSequence_(0),
      lastSavedName_(),
      tempCleanupFailures_(0),
      videoCountKnown_(false),
      videoCount_(0),
      nextVideoSequence_(0),
      videoFd_(-1),
      videoSequence_(0),
      videoWidth_(0),
      videoHeight_(0),
      videoFrames_(0),
      videoMoviBytes_(0),
      videoMaxFrame_(0),
      videoCrc_(0),
      videoCapturedAtMs_(0),
      bootId_(0),
      metadataReady_(false),
      cardIdKnown_(false),
      cardId_(),
      indexNeedsNewline_(false),
      metadataErrors_(0),
      indexInvalidLines_(0) {
  memset(videoIndex_, 0, sizeof(videoIndex_));
}

void StorageManager::setBootId(uint32_t bootId) {
  bootId_ = bootId;
}

StorageManager::~StorageManager() {
  unmount();
}

StorageResult StorageManager::begin() {
  lastErrno_ = 0;
  if (state_ == StorageState::Ready) {
    return finish(StorageResult::Ok);  // already mounted: nothing repeated
  }
  unmount();  // MediaError: start again from a clean mount
  clearMountState();

  if (SD.cardType() != CARD_NONE) {
    return finish(StorageResult::InUse);  // the SD library is mounted by other code
  }
  gSdSpi.begin(static_cast<int8_t>(config::kSdSck), static_cast<int8_t>(config::kSdMiso),
               static_cast<int8_t>(config::kSdMosi), -1);
  if (gSdSpi.bus() == nullptr) {
    return finish(StorageResult::BusInitFailed);
  }
  // Never formats: format_if_empty = false.
  if (!SD.begin(static_cast<uint8_t>(config::kSdCs), gSdSpi, config::kSdSpiHz, kMountPoint,
                kMaxOpenFiles, false)) {
    gSdSpi.end();
    return finish(StorageResult::MountFailed);
  }
  mounted_ = true;
  cardType_ = mapCardType(SD.cardType());

  struct stat st;
  if (stat(kImageDir, &st) == 0) {
    if (!S_ISDIR(st.st_mode)) {
      lastErrno_ = ENOTDIR;  // a file named VISIONX is in the way; it is not touched
      unmount();
      return finish(StorageResult::DirectoryError);
    }
  } else {
    int err = errno;
    if (err == ENOENT) {
      err = (mkdir(kImageDir, 0777) == 0) ? 0 : errno;  // first use of this card
    }
    if (err != 0) {
      lastErrno_ = err;
      unmount();
      return finish(isMediaErrno(err) ? StorageResult::MediaError
                                      : StorageResult::DirectoryError);
    }
  }

  const StorageResult scan = scanDirectory();
  if (scan != StorageResult::Ok) {
    unmount();
    return finish(scan);
  }
  // IDs: above the highest file (scanDirectory()) and above every ID the
  // index has recorded, so a deleted newest file's number is never reused.
  uint32_t photoHighWater = 0;
  uint32_t videoHighWater = 0;
  const StorageResult meta = openMetadata(photoHighWater, videoHighWater);
  if (meta != StorageResult::Ok) {
    unmount();
    return finish(meta);  // a card error while reading VXMETA
  }
  nextSequence_ = nextMediaId(photoHighWater, nextSequence_ - 1);
  nextVideoSequence_ = nextMediaId(videoHighWater, nextVideoSequence_ - 1);
  refreshCapacity();
  state_ = StorageState::Ready;
  return finish(StorageResult::Ok);
}

StorageResult StorageManager::end() {
  lastErrno_ = 0;
  unmount();
  return finish(StorageResult::Ok);
}

bool StorageManager::isReady() const {
  return state_ == StorageState::Ready;
}

StorageResult StorageManager::saveJpeg(const uint8_t* data, size_t length,
                                       StorageImageInfo* saved, uint64_t capturedAtMs) {
  lastErrno_ = 0;
  if (state_ != StorageState::Ready) {
    return finish(StorageResult::NotReady);
  }
  if (data == nullptr || length == 0) {
    return finish(StorageResult::InvalidArgument);
  }
  if (length < 2 || data[0] != 0xFF || data[1] != 0xD8) {
    return finish(StorageResult::NotJpeg);
  }
  // Up-front check against the cached free space (a FAT file is also limited
  // to 4 GiB - 1); the write itself still detects a full card.
  if (length == UINT32_MAX || (capacityKnown_ && freeBytes_ < length)) {
    return finish(StorageResult::InsufficientSpace);
  }

  // Pick the first number from nextSequence_ whose final name does not exist
  // (an image copied onto the card may already use it).
  char name[16];
  char finalPath[kPathSize];
  uint32_t sequence = nextSequence_;
  for (uint32_t skipped = 0;; ++skipped) {
    if (sequence > kMaxSequence) {
      return finish(StorageResult::SequenceExhausted);
    }
    formatImageName(name, sequence, kImageExt);
    buildPath(finalPath, name);
    struct stat st;
    if (stat(finalPath, &st) != 0) {
      if (errno != ENOENT) {
        return failWithErrno(errno);
      }
      break;
    }
    if (skipped + 1 >= kMaxCollisionSkips) {
      lastErrno_ = EEXIST;
      return finish(StorageResult::IoError);
    }
    ++sequence;
  }

  char tempName[16];
  char tempPath[kPathSize];
  formatImageName(tempName, sequence, kTempExt);
  buildPath(tempPath, tempName);
  // A temporary file left by an interrupted save was never advertised.
  if (unlink(tempPath) != 0 && errno != ENOENT) {
    return failWithErrno(errno);
  }

  // From the caller's buffer, before the write: no read-back.
  const uint32_t crc = crc32Of(data, length);
  const StorageResult written = writeTempFile(tempPath, data, length);
  if (written != StorageResult::Ok) {
    return written;  // temporary file already removed (or counted)
  }
  // Commit: fails instead of replacing if the final name exists by now.
  if (rename(tempPath, finalPath) != 0) {
    const int err = errno;
    removeTemp(tempPath);
    return failWithErrno(err);
  }

  nextSequence_ = sequence + 1;
  if (imageCountKnown_) {
    saturatingIncrement(imageCount_);
  }
  memcpy(lastSavedName_, name, sizeof(lastSavedName_));
  MediaIndexRecord record;
  record.kind = MediaKind::Photo;
  record.id = sequence;
  record.sizeBytes = static_cast<uint32_t>(length);
  record.crc32 = crc;
  record.crcOffset = 0;
  record.capturedAtMs = capturedAtMs;
  record.bootId = bootId_;
  appendIndex(record);  // after the verified rename; a failure is only counted
  refreshCapacity();
  if (saved != nullptr) {
    memcpy(saved->name, name, sizeof(saved->name));
    saved->sequence = sequence;
    saved->sizeBytes = static_cast<uint32_t>(length);
    saved->meta.crcKnown = true;
    saved->meta.crc32 = crc;
    saved->meta.crcOffset = 0;
    saved->meta.capturedAtMs = capturedAtMs;
  }
  return finish(StorageResult::Ok);
}

StorageResult StorageManager::listImages(uint32_t afterSequence, StorageImageInfo* entries,
                                         size_t capacity, size_t& count, bool& more) {
  lastErrno_ = 0;
  count = 0;
  more = false;
  if (state_ != StorageState::Ready) {
    return finish(StorageResult::NotReady);
  }
  if (entries == nullptr || capacity == 0) {
    return finish(StorageResult::InvalidArgument);
  }
  if (capacity > kListScanLimit) {
    capacity = kListScanLimit;  // one page; more = true when images remain
  }

  DIR* dir = opendir(kImageDir);
  if (dir == nullptr) {
    const int err = errno;
    lastErrno_ = err;
    return isMediaErrno(err) ? failWithErrno(err) : finish(StorageResult::DirectoryError);
  }
  size_t filled = 0;
  bool overflow = false;
  int readError = 0;
  for (;;) {
    errno = 0;
    const struct dirent* entry = readdir(dir);
    if (entry == nullptr) {
      readError = errno;
      break;
    }
    if (entry->d_type == DT_DIR) {
      continue;
    }
    const uint32_t sequence = parseImageName(entry->d_name, kImageExt, true);
    if (sequence == 0 || sequence <= afterSequence) {
      continue;
    }
    if (filled == capacity) {
      overflow = true;  // at least one image beyond this page
    }
    StorageImageInfo info;
    formatImageName(info.name, sequence, kImageExt);
    info.sequence = sequence;
    info.sizeBytes = 0;
    insertSorted(entries, capacity, filled, info);
  }
  const int closeResult = closedir(dir);
  if (readError != 0) {
    return failWithErrno(readError);
  }
  if (closeResult != 0) {
    return failWithErrno(errno);
  }

  uint32_t ids[kListScanLimit];
  uint32_t sizes[kListScanLimit];
  StorageMediaMeta* metas[kListScanLimit];
  for (size_t i = 0; i < filled; ++i) {
    char path[kPathSize];
    buildPath(path, entries[i].name);
    struct stat st;
    if (stat(path, &st) != 0) {
      return failWithErrno(errno);
    }
    entries[i].sizeBytes = static_cast<uint32_t>(st.st_size);
    clearMeta(entries[i].meta);
    if (i < kListScanLimit) {
      ids[i] = entries[i].sequence;
      sizes[i] = entries[i].sizeBytes;
      metas[i] = &entries[i].meta;
    }
  }
  lookupMeta(MediaKind::Photo, ids, sizes, metas, filled < kListScanLimit ? filled : kListScanLimit);
  count = filled;
  more = overflow;
  return finish(StorageResult::Ok);
}

// One directory scan: the sequences of <prefix>nnnnnn<ext> below
// beforeSequence (0 = no limit), newest first, at most capacity of them.
StorageResult StorageManager::collectNewest(const char* prefix, const char* ext,
                                            uint32_t beforeSequence, uint32_t* sequences,
                                            size_t capacity, size_t& count, bool& more) {
  count = 0;
  more = false;
  DIR* dir = opendir(kImageDir);
  if (dir == nullptr) {
    const int err = errno;
    lastErrno_ = err;
    return isMediaErrno(err) ? failWithErrno(err) : finish(StorageResult::DirectoryError);
  }
  size_t filled = 0;
  bool overflow = false;
  int readError = 0;
  for (;;) {
    errno = 0;
    const struct dirent* entry = readdir(dir);
    if (entry == nullptr) {
      readError = errno;
      break;
    }
    if (entry->d_type == DT_DIR) {
      continue;
    }
    const uint32_t sequence = parseMediaName(entry->d_name, prefix, ext, true);
    if (sequence == 0 || (beforeSequence != 0 && sequence >= beforeSequence)) {
      continue;
    }
    if (filled == capacity) {
      overflow = true;  // at least one more beyond this page
    }
    insertDescending(sequences, capacity, filled, sequence);
  }
  const int closeResult = closedir(dir);
  if (readError != 0) {
    return failWithErrno(readError);
  }
  if (closeResult != 0) {
    return failWithErrno(errno);
  }
  count = filled;
  more = overflow;
  return StorageResult::Ok;
}

// One directory scan: the sequences of <prefix>nnnnnn<ext> above
// afterSequence, oldest first, at most capacity of them.
StorageResult StorageManager::collectOldest(const char* prefix, const char* ext,
                                            uint32_t afterSequence, uint32_t* sequences,
                                            size_t capacity, size_t& count, bool& more) {
  count = 0;
  more = false;
  DIR* dir = opendir(kImageDir);
  if (dir == nullptr) {
    const int err = errno;
    lastErrno_ = err;
    return isMediaErrno(err) ? failWithErrno(err) : finish(StorageResult::DirectoryError);
  }
  size_t filled = 0;
  bool overflow = false;
  int readError = 0;
  for (;;) {
    errno = 0;
    const struct dirent* entry = readdir(dir);
    if (entry == nullptr) {
      readError = errno;
      break;
    }
    if (entry->d_type == DT_DIR) {
      continue;  // VXMETA and any other directory
    }
    const uint32_t sequence = parseMediaName(entry->d_name, prefix, ext, true);
    if (sequence == 0 || sequence <= afterSequence) {
      continue;
    }
    if (filled == capacity) {
      overflow = true;
    }
    insertAscending(sequences, capacity, filled, sequence);
  }
  const int closeResult = closedir(dir);
  if (readError != 0) {
    return failWithErrno(readError);
  }
  if (closeResult != 0) {
    return failWithErrno(errno);
  }
  count = filled;
  more = overflow;
  return StorageResult::Ok;
}

StorageResult StorageManager::listImagesBefore(uint32_t beforeSequence, StorageImageInfo* entries,
                                               size_t capacity, size_t& count, bool& more) {
  lastErrno_ = 0;
  count = 0;
  more = false;
  if (state_ != StorageState::Ready) {
    return finish(StorageResult::NotReady);
  }
  if (entries == nullptr || capacity == 0) {
    return finish(StorageResult::InvalidArgument);
  }
  uint32_t sequences[kListScanLimit];
  const size_t limit = (capacity < kListScanLimit) ? capacity : kListScanLimit;
  size_t filled = 0;
  const StorageResult scan =
      collectNewest(kImagePrefix, kImageExt, beforeSequence, sequences, limit, filled, more);
  if (scan != StorageResult::Ok) {
    return scan;
  }
  uint32_t sizes[kListScanLimit];
  StorageMediaMeta* metas[kListScanLimit];
  for (size_t i = 0; i < filled; ++i) {
    StorageImageInfo& info = entries[i];
    formatImageName(info.name, sequences[i], kImageExt);
    info.sequence = sequences[i];
    char path[kPathSize];
    buildPath(path, info.name);
    struct stat st;
    if (stat(path, &st) != 0) {
      return failWithErrno(errno);
    }
    info.sizeBytes = static_cast<uint32_t>(st.st_size);
    clearMeta(info.meta);
    sizes[i] = info.sizeBytes;
    metas[i] = &info.meta;
  }
  lookupMeta(MediaKind::Photo, sequences, sizes, metas, filled);
  count = filled;
  return finish(StorageResult::Ok);
}

StorageResult StorageManager::listVideosBefore(uint32_t beforeSequence, StorageVideoInfo* entries,
                                               size_t capacity, size_t& count, bool& more) {
  lastErrno_ = 0;
  count = 0;
  more = false;
  if (state_ != StorageState::Ready) {
    return finish(StorageResult::NotReady);
  }
  if (entries == nullptr || capacity == 0) {
    return finish(StorageResult::InvalidArgument);
  }
  uint32_t sequences[kListScanLimit];
  const size_t limit = (capacity < kListScanLimit) ? capacity : kListScanLimit;
  size_t filled = 0;
  const StorageResult scan =
      collectNewest(kVideoPrefix, kVideoExt, beforeSequence, sequences, limit, filled, more);
  if (scan != StorageResult::Ok) {
    return scan;
  }
  return describeVideos(sequences, filled, entries, count);
}

StorageResult StorageManager::listVideosAfter(uint32_t afterSequence, StorageVideoInfo* entries,
                                              size_t capacity, size_t& count, bool& more) {
  lastErrno_ = 0;
  count = 0;
  more = false;
  if (state_ != StorageState::Ready) {
    return finish(StorageResult::NotReady);
  }
  if (entries == nullptr || capacity == 0) {
    return finish(StorageResult::InvalidArgument);
  }
  uint32_t sequences[kListScanLimit];
  const size_t limit = (capacity < kListScanLimit) ? capacity : kListScanLimit;
  size_t filled = 0;
  const StorageResult scan =
      collectOldest(kVideoPrefix, kVideoExt, afterSequence, sequences, limit, filled, more);
  if (scan != StorageResult::Ok) {
    return scan;
  }
  return describeVideos(sequences, filled, entries, count);
}

// Header metadata of each listed video (in the given order) and its
// MEDIA.IDX values. A file whose header does not parse is not listed.
StorageResult StorageManager::describeVideos(const uint32_t* sequences, size_t filled,
                                             StorageVideoInfo* entries, size_t& count) {
  uint32_t ids[kListScanLimit];
  uint32_t sizes[kListScanLimit];
  StorageMediaMeta* metas[kListScanLimit];
  size_t n = 0;
  for (size_t i = 0; i < filled && i < kListScanLimit; ++i) {
    StorageVideoInfo& info = entries[n];
    formatMediaName(info.name, kVideoPrefix, sequences[i], kVideoExt);
    info.sequence = sequences[i];
    char path[kPathSize];
    buildPath(path, info.name);
    const int fd = open(path, O_RDONLY);
    if (fd < 0) {
      return failWithErrno(errno);
    }
    uint8_t header[kAviHeaderSize];
    struct stat st;
    const bool statOk = fstat(fd, &st) == 0;
    const ssize_t got = statOk ? read(fd, header, sizeof(header)) : -1;
    const int err = errno;
    close(fd);
    if (!statOk || got < 0) {
      return failWithErrno(err);
    }
    AviInfo avi;
    if (static_cast<size_t>(got) != sizeof(header) || !aviParseHeader(header, sizeof(header), avi)) {
      continue;  // not one of our videos (or damaged): not listed
    }
    info.sizeBytes = static_cast<uint32_t>(st.st_size);
    info.width = avi.width;
    info.height = avi.height;
    info.frames = avi.frames;
    info.durationMs = static_cast<uint32_t>((static_cast<uint64_t>(avi.frames) * avi.microsPerFrame) / 1000u);
    clearMeta(info.meta);
    ids[n] = info.sequence;
    sizes[n] = info.sizeBytes;
    metas[n] = &info.meta;
    ++n;
  }
  lookupMeta(MediaKind::Video, ids, sizes, metas, n);
  count = n;
  return finish(StorageResult::Ok);
}

StorageResult StorageManager::readImageChunk(uint32_t sequence, uint32_t offset, uint8_t* buffer,
                                             size_t capacity, size_t& bytesRead,
                                             uint32_t& fileSize) {
  return readMediaChunk(kImagePrefix, kImageExt, sequence, offset, buffer, capacity, bytesRead,
                        fileSize);
}

StorageResult StorageManager::readVideoChunk(uint32_t sequence, uint32_t offset, uint8_t* buffer,
                                             size_t capacity, size_t& bytesRead,
                                             uint32_t& fileSize) {
  return readMediaChunk(kVideoPrefix, kVideoExt, sequence, offset, buffer, capacity, bytesRead,
                        fileSize);
}

StorageResult StorageManager::readMediaChunk(const char* prefix, const char* ext,
                                             uint32_t sequence, uint32_t offset, uint8_t* buffer,
                                             size_t capacity, size_t& bytesRead,
                                             uint32_t& fileSize) {
  lastErrno_ = 0;
  bytesRead = 0;
  fileSize = 0;
  if (state_ != StorageState::Ready) {
    return finish(StorageResult::NotReady);
  }
  if (sequence == 0 || sequence > kMaxSequence) {
    return finish(StorageResult::InvalidName);
  }
  if (buffer == nullptr || capacity == 0) {
    return finish(StorageResult::InvalidArgument);
  }
  char name[16];
  char path[kPathSize];
  formatMediaName(name, prefix, sequence, ext);
  buildPath(path, name);

  const int fd = open(path, O_RDONLY);
  if (fd < 0) {
    const int err = errno;
    if (err == ENOENT) {
      lastErrno_ = ENOENT;
      return finish(StorageResult::NotFound);
    }
    return failWithErrno(err);
  }
  struct stat st;
  if (fstat(fd, &st) != 0) {
    const int err = errno;
    close(fd);
    return failWithErrno(err);
  }
  if (!S_ISREG(st.st_mode)) {
    close(fd);
    return finish(StorageResult::NotFound);
  }
  fileSize = static_cast<uint32_t>(st.st_size);
  if (offset > fileSize) {
    close(fd);
    return finish(StorageResult::InvalidArgument);
  }
  if (offset != 0 && lseek(fd, static_cast<off_t>(offset), SEEK_SET) < 0) {
    const int err = errno;
    close(fd);
    return failWithErrno(err);
  }
  size_t done = 0;
  while (done < capacity) {
    const ssize_t n = read(fd, buffer + done, capacity - done);
    if (n < 0) {
      const int err = errno;
      close(fd);
      bytesRead = 0;
      return failWithErrno(err);
    }
    if (n == 0) {
      break;  // end of file
    }
    done += static_cast<size_t>(n);
  }
  close(fd);  // read-only: nothing to flush
  bytesRead = done;
  return finish(StorageResult::Ok);
}

// ---- Video recording ----

bool StorageManager::recording() const {
  return videoFd_ >= 0;
}

// Writes all bytes (in kWriteChunk pieces). A full card shows as a short
// write: InsufficientSpace.
StorageResult StorageManager::writeAll(int fd, const uint8_t* data, size_t length) {
  size_t done = 0;
  while (done < length) {
    const size_t remaining = length - done;
    const size_t chunk = (remaining < kWriteChunk) ? remaining : kWriteChunk;
    const ssize_t written = write(fd, data + done, chunk);
    if (written < 0) {
      return failWithErrno(errno);
    }
    if (written == 0) {
      lastErrno_ = ENOSPC;
      return finish(StorageResult::InsufficientSpace);
    }
    done += static_cast<size_t>(written);
  }
  return StorageResult::Ok;
}

void StorageManager::closeVideoFile() {
  if (videoFd_ >= 0) {
    close(videoFd_);
    videoFd_ = -1;
  }
}

// Ends a failed recording: the temporary file is removed (or counted), the
// original result is kept.
StorageResult StorageManager::failVideo(StorageResult result) {
  abortVideo();
  return finish(result);
}

void StorageManager::abortVideo() {
  if (videoFd_ < 0) {
    return;
  }
  closeVideoFile();
  char tempName[16];
  char tempPath[kPathSize];
  formatMediaName(tempName, kVideoPrefix, videoSequence_, kTempExt);
  buildPath(tempPath, tempName);
  removeTemp(tempPath);
  videoFrames_ = 0;
}

StorageResult StorageManager::beginVideo(uint16_t width, uint16_t height, uint64_t capturedAtMs) {
  lastErrno_ = 0;
  if (state_ != StorageState::Ready) {
    return finish(StorageResult::NotReady);
  }
  if (videoFd_ >= 0 || width == 0 || height == 0) {
    return finish(StorageResult::InvalidArgument);
  }
  if (capacityKnown_ && freeBytes_ < kMinFreeForVideo) {
    return finish(StorageResult::InsufficientSpace);
  }
  // First free final name from nextVideoSequence_ (as for photos).
  uint32_t sequence = nextVideoSequence_;
  for (uint32_t skipped = 0;; ++skipped) {
    if (sequence == 0 || sequence > kMaxSequence) {
      return finish(StorageResult::SequenceExhausted);
    }
    char name[16];
    char path[kPathSize];
    formatMediaName(name, kVideoPrefix, sequence, kVideoExt);
    buildPath(path, name);
    struct stat st;
    if (stat(path, &st) != 0) {
      if (errno != ENOENT) {
        return failWithErrno(errno);
      }
      break;
    }
    if (skipped + 1 >= kMaxCollisionSkips) {
      lastErrno_ = EEXIST;
      return finish(StorageResult::IoError);
    }
    ++sequence;
  }
  char tempName[16];
  char tempPath[kPathSize];
  formatMediaName(tempName, kVideoPrefix, sequence, kTempExt);
  buildPath(tempPath, tempName);
  if (unlink(tempPath) != 0 && errno != ENOENT) {
    return failWithErrno(errno);
  }
  const int fd = open(tempPath, O_WRONLY | O_CREAT | O_EXCL, 0666);
  if (fd < 0) {
    return failWithErrno(errno);
  }
  videoFd_ = fd;
  videoSequence_ = sequence;
  videoWidth_ = width;
  videoHeight_ = height;
  videoFrames_ = 0;
  videoMoviBytes_ = 0;
  videoMaxFrame_ = 0;
  videoCrc_ = crc32Begin();  // over everything written after the header
  videoCapturedAtMs_ = capturedAtMs;
  AviInfo placeholder = {width, height, 0, 0, 0, 0};
  uint8_t header[kAviHeaderSize];
  aviWriteHeader(placeholder, header);
  const StorageResult written = writeAll(fd, header, sizeof(header));
  if (written != StorageResult::Ok) {
    return failVideo(written);
  }
  return finish(StorageResult::Ok);
}

StorageResult StorageManager::appendVideoFrame(const uint8_t* jpeg, size_t length) {
  lastErrno_ = 0;
  if (videoFd_ < 0 || state_ != StorageState::Ready) {
    return finish(StorageResult::NotReady);
  }
  if (jpeg == nullptr || length < 2 || jpeg[0] != 0xFF || jpeg[1] != 0xD8) {
    return finish(StorageResult::NotJpeg);  // the recording continues without it
  }
  const uint32_t span = aviChunkSpan(static_cast<uint32_t>(length));
  if (length > kMaxVideoBytes || videoFrames_ >= kMaxVideoFrames ||
      static_cast<uint64_t>(videoMoviBytes_) + span > kMaxVideoBytes) {
    return finish(StorageResult::LimitReached);
  }
  uint8_t chunk[kAviChunkHeaderSize];
  aviWriteChunkHeader(static_cast<uint32_t>(length), chunk);
  StorageResult r = writeAll(videoFd_, chunk, sizeof(chunk));
  if (r == StorageResult::Ok) {
    r = writeAll(videoFd_, jpeg, length);
  }
  if (r == StorageResult::Ok && (length & 1u) != 0) {
    const uint8_t pad = 0;
    r = writeAll(videoFd_, &pad, 1);
  }
  if (r != StorageResult::Ok) {
    return failVideo(r);
  }
  // Exactly the bytes just written: chunk header, frame, pad byte.
  videoCrc_ = crc32Update(videoCrc_, chunk, sizeof(chunk));
  videoCrc_ = crc32Update(videoCrc_, jpeg, length);
  if ((length & 1u) != 0) {
    const uint8_t pad = 0;
    videoCrc_ = crc32Update(videoCrc_, &pad, 1);
  }
  videoIndex_[videoFrames_][0] = videoMoviBytes_ + 4;  // from the 'movi' FOURCC
  videoIndex_[videoFrames_][1] = static_cast<uint32_t>(length);
  ++videoFrames_;
  videoMoviBytes_ += span;
  if (length > videoMaxFrame_) {
    videoMaxFrame_ = static_cast<uint32_t>(length);
  }
  return finish(StorageResult::Ok);
}

StorageResult StorageManager::finishVideo(uint32_t durationMs, StorageVideoInfo* saved) {
  lastErrno_ = 0;
  if (videoFd_ < 0) {
    return finish(StorageResult::NotReady);
  }
  if (videoFrames_ == 0) {
    return failVideo(StorageResult::InvalidArgument);  // nothing recorded: no file
  }
  // Index: header, then the entries in small batches.
  uint8_t ih[kAviChunkHeaderSize];
  aviWriteIndexHeader(videoFrames_, ih);
  StorageResult r = writeAll(videoFd_, ih, sizeof(ih));
  if (r == StorageResult::Ok) {
    videoCrc_ = crc32Update(videoCrc_, ih, sizeof(ih));
  }
  uint8_t batch[32 * kAviIndexEntrySize];
  for (uint32_t i = 0; r == StorageResult::Ok && i < videoFrames_;) {
    size_t used = 0;
    for (; i < videoFrames_ && used < sizeof(batch); ++i) {
      uint8_t entry[kAviIndexEntrySize];
      aviWriteIndexEntry(videoIndex_[i][0], videoIndex_[i][1], entry);
      memcpy(batch + used, entry, sizeof(entry));
      used += sizeof(entry);
    }
    r = writeAll(videoFd_, batch, used);
    if (r == StorageResult::Ok) {
      videoCrc_ = crc32Update(videoCrc_, batch, used);
    }
  }
  if (r != StorageResult::Ok) {
    return failVideo(r);
  }
  // Header with the real values.
  AviInfo info;
  info.width = videoWidth_;
  info.height = videoHeight_;
  info.frames = videoFrames_;
  info.microsPerFrame =
      static_cast<uint32_t>((static_cast<uint64_t>(durationMs) * 1000u) / videoFrames_);
  info.maxFrameBytes = videoMaxFrame_;
  info.moviBytes = videoMoviBytes_;
  uint8_t header[kAviHeaderSize];
  aviWriteHeader(info, header);
  if (lseek(videoFd_, 0, SEEK_SET) != 0) {
    return failVideo(failWithErrno(errno));
  }
  r = writeAll(videoFd_, header, sizeof(header));
  if (r != StorageResult::Ok) {
    return failVideo(r);
  }
  if (fsync(videoFd_) != 0) {
    const int err = errno;
    return failVideo(failWithErrno(err));
  }
  const int fd = videoFd_;
  videoFd_ = -1;
  if (close(fd) != 0) {
    const int err = errno;
    char tempName[16];
    char tempPath[kPathSize];
    formatMediaName(tempName, kVideoPrefix, videoSequence_, kTempExt);
    buildPath(tempPath, tempName);
    removeTemp(tempPath);
    return failWithErrno(err);
  }
  char tempName[16];
  char tempPath[kPathSize];
  char name[16];
  char finalPath[kPathSize];
  formatMediaName(tempName, kVideoPrefix, videoSequence_, kTempExt);
  buildPath(tempPath, tempName);
  formatMediaName(name, kVideoPrefix, videoSequence_, kVideoExt);
  buildPath(finalPath, name);
  const uint64_t expected = aviFileSize(info.frames, info.moviBytes);
  struct stat st;
  if (stat(tempPath, &st) != 0) {
    const int err = errno;
    removeTemp(tempPath);
    return failWithErrno(err);
  }
  if (!S_ISREG(st.st_mode) || static_cast<uint64_t>(st.st_size) != expected) {
    removeTemp(tempPath);
    return finish(StorageResult::VerifyFailed);
  }
  if (rename(tempPath, finalPath) != 0) {
    const int err = errno;
    removeTemp(tempPath);
    return failWithErrno(err);
  }
  nextVideoSequence_ = videoSequence_ + 1;
  if (videoCountKnown_) {
    saturatingIncrement(videoCount_);
  }
  // The header (bytes 0..kVideoCrcOffset-1) was rewritten above and is not
  // covered; the client checks it by parsing the AVI.
  const uint32_t crc = crc32End(videoCrc_);
  MediaIndexRecord record;
  record.kind = MediaKind::Video;
  record.id = videoSequence_;
  record.sizeBytes = static_cast<uint32_t>(expected);
  record.crc32 = crc;
  record.crcOffset = kVideoCrcOffset;
  record.capturedAtMs = videoCapturedAtMs_;
  record.bootId = bootId_;
  appendIndex(record);  // after the verified rename; a failure is only counted
  refreshCapacity();
  if (saved != nullptr) {
    saved->meta.crcKnown = true;
    saved->meta.crc32 = crc;
    saved->meta.crcOffset = kVideoCrcOffset;
    saved->meta.capturedAtMs = videoCapturedAtMs_;
    memcpy(saved->name, name, sizeof(saved->name));
    saved->sequence = videoSequence_;
    saved->sizeBytes = static_cast<uint32_t>(expected);
    saved->width = info.width;
    saved->height = info.height;
    saved->frames = info.frames;
    saved->durationMs = durationMs;
  }
  videoFrames_ = 0;
  return finish(StorageResult::Ok);
}

StorageResult StorageManager::getImageInfo(const char* name, StorageImageInfo& info) {
  lastErrno_ = 0;
  if (state_ != StorageState::Ready) {
    return finish(StorageResult::NotReady);
  }
  const uint32_t sequence = parseImageName(name, kImageExt, false);
  if (sequence == 0) {
    return finish(StorageResult::InvalidName);
  }
  char path[kPathSize];
  buildPath(path, name);
  struct stat st;
  if (stat(path, &st) != 0) {
    if (errno == ENOENT) {
      lastErrno_ = ENOENT;
      return finish(StorageResult::NotFound);
    }
    return failWithErrno(errno);
  }
  if (S_ISDIR(st.st_mode)) {
    return finish(StorageResult::NotFound);  // not an image file
  }
  formatImageName(info.name, sequence, kImageExt);
  info.sequence = sequence;
  info.sizeBytes = static_cast<uint32_t>(st.st_size);
  clearMeta(info.meta);  // not looked up here
  return finish(StorageResult::Ok);
}

StorageResult StorageManager::deleteImage(const char* name) {
  lastErrno_ = 0;
  if (state_ != StorageState::Ready) {
    return finish(StorageResult::NotReady);
  }
  if (parseImageName(name, kImageExt, false) == 0) {
    return finish(StorageResult::InvalidName);
  }
  char path[kPathSize];
  buildPath(path, name);
  struct stat st;
  if (stat(path, &st) != 0) {
    if (errno == ENOENT) {
      lastErrno_ = ENOENT;
      return finish(StorageResult::NotFound);
    }
    return failWithErrno(errno);
  }
  if (S_ISDIR(st.st_mode)) {
    return finish(StorageResult::NotFound);  // never removes a directory
  }
  if (unlink(path) != 0) {
    return failWithErrno(errno);
  }
  if (imageCountKnown_ && imageCount_ > 0) {
    --imageCount_;
  }
  refreshCapacity();
  return finish(StorageResult::Ok);
}

StorageStatus StorageManager::status() const {
  StorageStatus s;
  s.state = state_;
  s.cardType = cardType_;
  s.lastResult = lastResult_;
  s.lastErrno = lastErrno_;
  s.capacityKnown = capacityKnown_;
  s.totalBytes = capacityKnown_ ? totalBytes_ : 0;
  s.freeBytes = capacityKnown_ ? freeBytes_ : 0;
  s.imageCountKnown = imageCountKnown_;
  s.imageCount = imageCountKnown_ ? imageCount_ : 0;
  s.nextSequence = (state_ == StorageState::Ready) ? nextSequence_ : 0;
  memcpy(s.lastSavedName, lastSavedName_, sizeof(s.lastSavedName));
  s.tempCleanupFailures = tempCleanupFailures_;
  s.videoCountKnown = videoCountKnown_;
  s.videoCount = videoCountKnown_ ? videoCount_ : 0;
  s.recording = videoFd_ >= 0;
  s.recordingFrames = videoFrames_;
  s.metadataReady = metadataReady_;
  s.cardIdKnown = cardIdKnown_;
  memcpy(s.cardId, cardId_, sizeof(s.cardId));
  if (!cardIdKnown_) {
    s.cardId[0] = '\0';
  }
  s.metadataErrors = metadataErrors_;
  s.indexInvalidLines = indexInvalidLines_;
  return s;
}

StorageResult StorageManager::finish(StorageResult result) {
  lastResult_ = result;
  return result;
}

// EIO/ENODEV (FatFs disk error / drive not ready, per the ESP-IDF FatFs errno
// mapping) mean the card itself failed or went away: state MediaError until
// end() + begin(). ENOSPC means full. Everything else is IoError.
StorageResult StorageManager::failWithErrno(int err) {
  lastErrno_ = err;
  if (isMediaErrno(err)) {
    enterMediaError();
    return finish(StorageResult::MediaError);
  }
  if (err == ENOSPC) {
    return finish(StorageResult::InsufficientSpace);
  }
  return finish(StorageResult::IoError);
}

// One pass over /sd/VISIONX: highest sequence and number of images (names in
// any letter case), and stale temporary files from interrupted saves, removed
// afterwards (not while the directory is being read).
StorageResult StorageManager::scanDirectory() {
  DIR* dir = opendir(kImageDir);
  if (dir == nullptr) {
    lastErrno_ = errno;
    return isMediaErrno(lastErrno_) ? StorageResult::MediaError : StorageResult::DirectoryError;
  }
  uint32_t highest = 0;
  uint32_t count = 0;
  uint32_t highestVideo = 0;
  uint32_t videos = 0;
  uint32_t stale[kMaxTempCleanup];
  const char* stalePrefix[kMaxTempCleanup];
  size_t staleCount = 0;
  int readError = 0;
  for (;;) {
    errno = 0;
    const struct dirent* entry = readdir(dir);
    if (entry == nullptr) {
      readError = errno;
      break;
    }
    if (entry->d_type == DT_DIR) {
      continue;
    }
    const uint32_t sequence = parseImageName(entry->d_name, kImageExt, true);
    if (sequence != 0) {
      saturatingIncrement(count);
      if (sequence > highest) {
        highest = sequence;
      }
      continue;
    }
    const uint32_t video = parseMediaName(entry->d_name, kVideoPrefix, kVideoExt, true);
    if (video != 0) {
      saturatingIncrement(videos);
      if (video > highestVideo) {
        highestVideo = video;
      }
      continue;
    }
    // Temporary files of interrupted photo saves and video recordings.
    const uint32_t tempSequence = parseImageName(entry->d_name, kTempExt, true);
    const uint32_t tempVideo = parseMediaName(entry->d_name, kVideoPrefix, kTempExt, true);
    if ((tempSequence != 0 || tempVideo != 0) && staleCount < kMaxTempCleanup) {
      stale[staleCount] = (tempSequence != 0) ? tempSequence : tempVideo;
      stalePrefix[staleCount] = (tempSequence != 0) ? kImagePrefix : kVideoPrefix;
      ++staleCount;
    }
  }
  const int closeResult = closedir(dir);
  if (readError != 0 || closeResult != 0) {
    lastErrno_ = (readError != 0) ? readError : errno;
    return isMediaErrno(lastErrno_) ? StorageResult::MediaError : StorageResult::DirectoryError;
  }

  // The directory is closed here. Ordinary removal failures are counted; a
  // card error stops the scan (begin() then unmounts).
  for (size_t i = 0; i < staleCount; ++i) {
    char tempName[16];
    char tempPath[kPathSize];
    formatMediaName(tempName, stalePrefix[i], stale[i], kTempExt);
    buildPath(tempPath, tempName);
    const int err = removeTemp(tempPath);
    if (isMediaErrno(err)) {
      lastErrno_ = err;
      return StorageResult::MediaError;
    }
  }
  imageCount_ = count;
  imageCountKnown_ = true;
  nextSequence_ = highest + 1;  // kMaxSequence + 1 means exhausted
  videoCount_ = videos;
  videoCountKnown_ = true;
  nextVideoSequence_ = highestVideo + 1;
  return StorageResult::Ok;
}

// Filesystem figures from FatFs (f_getfree via the SD library); cluster-rounded,
// so a file may need slightly more than its byte size. The SD library returns
// 0 on failure, and a mounted volume with the VISIONX directory always has
// used clusters, so 0 from either call (or used > total) means unknown.
void StorageManager::refreshCapacity() {
  const uint64_t total = SD.totalBytes();
  const uint64_t used = SD.usedBytes();
  if (total == 0 || used == 0 || used > total) {
    capacityKnown_ = false;
    totalBytes_ = 0;
    freeBytes_ = 0;
    return;
  }
  capacityKnown_ = true;
  totalBytes_ = total;
  freeBytes_ = total - used;
}

void StorageManager::unmount() {
  closeVideoFile();  // a recording in progress is lost; its .tmp is removed at the next mount
  if (mounted_) {
    SD.end();  // unmounts FatFs, unregisters /sd, releases the card (no result)
    gSdSpi.end();
    mounted_ = false;
  }
  clearMountState();
}

void StorageManager::clearMountState() {
  state_ = StorageState::NotMounted;
  cardType_ = StorageCardType::None;
  invalidateMountData();
}

// Mount-specific cached values that can no longer be trusted. The cumulative
// tempCleanupFailures_ counter is kept.
void StorageManager::invalidateMountData() {
  capacityKnown_ = false;
  totalBytes_ = 0;
  freeBytes_ = 0;
  imageCountKnown_ = false;
  imageCount_ = 0;
  nextSequence_ = 0;
  memset(lastSavedName_, 0, sizeof(lastSavedName_));
  videoCountKnown_ = false;
  videoCount_ = 0;
  nextVideoSequence_ = 0;
  videoFrames_ = 0;
  metadataReady_ = false;
  cardIdKnown_ = false;
  memset(cardId_, 0, sizeof(cardId_));
  indexNeedsNewline_ = false;
}

// The card failed while mounted: the filesystem stays mounted (and owned)
// until end(); only the cached data is invalidated. lastResult_/lastErrno_ are
// left to the caller.
void StorageManager::enterMediaError() {
  closeVideoFile();
  state_ = StorageState::MediaError;
  invalidateMountData();
}

// Creates the temporary file exclusively, writes all bytes, syncs and closes
// it. On any failure the descriptor is closed and the temporary file removed
// (a removal failure is counted in tempCleanupFailures_).
StorageResult StorageManager::writeTempFile(const char* tempPath, const uint8_t* data,
                                            size_t length) {
  const int fd = open(tempPath, O_WRONLY | O_CREAT | O_EXCL, 0666);
  if (fd < 0) {
    return failWithErrno(errno);
  }
  size_t done = 0;
  while (done < length) {
    const size_t remaining = length - done;
    const size_t chunk = (remaining < kWriteChunk) ? remaining : kWriteChunk;
    const ssize_t written = write(fd, data + done, chunk);
    if (written < 0) {
      const int err = errno;
      close(fd);
      removeTemp(tempPath);
      return failWithErrno(err);
    }
    if (written == 0) {
      // FatFs reports a full volume as a short write without an error.
      close(fd);
      removeTemp(tempPath);
      lastErrno_ = ENOSPC;
      return finish(StorageResult::InsufficientSpace);
    }
    done += static_cast<size_t>(written);
  }
  if (fsync(fd) != 0) {
    const int err = errno;
    close(fd);
    removeTemp(tempPath);
    return failWithErrno(err);
  }
  if (close(fd) != 0) {
    const int err = errno;
    removeTemp(tempPath);
    return failWithErrno(err);
  }
  // Read back what the filesystem recorded: a regular file of exactly length
  // bytes. (Confirms the directory entry and size, not the data on the card.)
  struct stat st;
  if (stat(tempPath, &st) != 0) {
    const int err = errno;
    removeTemp(tempPath);
    return failWithErrno(err);
  }
  if (!S_ISREG(st.st_mode) || static_cast<uint64_t>(st.st_size) != length) {
    removeTemp(tempPath);
    return finish(StorageResult::VerifyFailed);
  }
  return StorageResult::Ok;
}

// Removes a temporary file. Returns 0 if it is gone (or was never there),
// otherwise the errno, after counting the failure. A card error also enters
// MediaError (cached data invalidated); lastResult_/lastErrno_ are not
// touched, so the caller's original error is preserved.
int StorageManager::removeTemp(const char* tempPath) {
  if (unlink(tempPath) == 0) {
    return 0;
  }
  const int err = errno;
  if (err == ENOENT) {
    return 0;
  }
  saturatingIncrement(tempCleanupFailures_);
  if (isMediaErrno(err)) {
    enterMediaError();
  }
  return err;
}

// ---- Protocol v2 metadata (VXMETA) ----

// Called by begin() once the media directory is scanned. Creates VXMETA if
// missing, loads (or creates once) CARD.ID, and reads MEDIA.IDX for the
// highest IDs it has recorded. Any problem other than a card error only
// leaves the metadata unavailable (IDs then follow the files alone): the
// media on the card stay usable. A card error (EIO/ENODEV) fails the mount.
StorageResult StorageManager::openMetadata(uint32_t& photoHighWater, uint32_t& videoHighWater) {
  photoHighWater = 0;
  videoHighWater = 0;
  metadataReady_ = false;
  cardIdKnown_ = false;
  indexNeedsNewline_ = false;
  indexInvalidLines_ = 0;

  struct stat st;
  if (stat(kMetaDir, &st) == 0) {
    if (!S_ISDIR(st.st_mode)) {
      saturatingIncrement(metadataErrors_);  // a file named VXMETA: left alone
      return StorageResult::Ok;
    }
  } else {
    int err = errno;
    if (err == ENOENT) {
      err = (mkdir(kMetaDir, 0777) == 0) ? 0 : errno;
    }
    if (err != 0) {
      saturatingIncrement(metadataErrors_);
      if (isMediaErrno(err)) {
        lastErrno_ = err;
        return StorageResult::MediaError;
      }
      return StorageResult::Ok;
    }
  }
  metadataReady_ = true;
  loadCardId();

  const int fd = open(kIndexPath, O_RDONLY);
  if (fd < 0) {
    const int err = errno;
    if (err == ENOENT) {
      return StorageResult::Ok;  // nothing recorded yet on this card
    }
    saturatingIncrement(metadataErrors_);
    metadataReady_ = false;
    if (isMediaErrno(err)) {
      lastErrno_ = err;
      return StorageResult::MediaError;
    }
    return StorageResult::Ok;
  }
  MediaHighWater high = {0, 0};
  MediaIndexParser parser(&MediaHighWater::note, &high);
  uint8_t block[kIndexReadBlock];
  int readError = 0;
  for (;;) {
    const ssize_t n = read(fd, block, sizeof(block));
    if (n < 0) {
      readError = errno;
      break;
    }
    if (n == 0) {
      break;
    }
    parser.feed(block, static_cast<size_t>(n));
  }
  close(fd);
  parser.finish();
  if (readError != 0) {
    // An index that cannot be read completely could hide a high-water mark:
    // no more lines are appended to it this mount, and IDs follow the files.
    saturatingIncrement(metadataErrors_);
    metadataReady_ = false;
    if (isMediaErrno(readError)) {
      lastErrno_ = readError;
      return StorageResult::MediaError;
    }
    return StorageResult::Ok;
  }
  indexInvalidLines_ = parser.invalidLines();
  indexNeedsNewline_ = parser.tornTail();
  photoHighWater = high.photo;
  videoHighWater = high.video;
  return StorageResult::Ok;
}

// CARD.ID: read it, or create it once (temporary file, sync, then a rename
// that fails if CARD.ID appeared meanwhile). An existing but unreadable or
// malformed CARD.ID is never replaced: cardId stays unknown.
void StorageManager::loadCardId() {
  char buffer[kCardIdLength + 2];
  int fd = open(kCardIdPath, O_RDONLY);
  if (fd >= 0) {
    const ssize_t n = read(fd, buffer, sizeof(buffer));
    close(fd);
    if (n > 0 && parseCardId(buffer, static_cast<size_t>(n), cardId_)) {
      cardIdKnown_ = true;
    } else {
      saturatingIncrement(metadataErrors_);
    }
    return;
  }
  if (errno != ENOENT) {
    saturatingIncrement(metadataErrors_);
    return;
  }
  // First use of this card. esp_random(): hardware RNG; before the radio
  // runs ESP-IDF calls its output pseudo-random, which is enough for an
  // identifier that is never a secret.
  char id[kCardIdLength + 1];
  formatCardId(esp_random(), esp_random(), id);
  unlink(kCardIdTemp);  // a leftover of an interrupted creation
  fd = open(kCardIdTemp, O_WRONLY | O_CREAT | O_EXCL, 0666);
  if (fd < 0) {
    saturatingIncrement(metadataErrors_);
    return;
  }
  char line[kCardIdLength + 1];
  memcpy(line, id, kCardIdLength);
  line[kCardIdLength] = '\n';
  const bool written = write(fd, line, sizeof(line)) == static_cast<ssize_t>(sizeof(line)) &&
                       fsync(fd) == 0;
  const bool closed = close(fd) == 0;
  if (!written || !closed || rename(kCardIdTemp, kCardIdPath) != 0) {
    unlink(kCardIdTemp);
    saturatingIncrement(metadataErrors_);
    return;
  }
  memcpy(cardId_, id, sizeof(cardId_));
  cardIdKnown_ = true;
}

// One line at the end of MEDIA.IDX (created on first use), synced. Never
// rewrites earlier lines. After a torn last line a '\n' is written first, so
// the torn fragment stays a separate (ignored) line.
void StorageManager::appendIndex(const MediaIndexRecord& record) {
  if (!metadataReady_) {
    return;
  }
  char line[kMediaIndexLineMax + 1];
  const size_t length = formatMediaIndexLine(record, line);
  if (length == 0) {
    saturatingIncrement(metadataErrors_);
    return;
  }
  const int fd = open(kIndexPath, O_WRONLY | O_CREAT, 0666);
  if (fd < 0) {
    saturatingIncrement(metadataErrors_);
    return;
  }
  bool ok = lseek(fd, 0, SEEK_END) >= 0;
  if (ok && indexNeedsNewline_) {
    const char newline = '\n';
    ok = write(fd, &newline, 1) == 1;
    if (ok) {
      indexNeedsNewline_ = false;
    }
  }
  if (ok) {
    const ssize_t n = write(fd, line, length);
    ok = (n == static_cast<ssize_t>(length));
    if (!ok && n != 0) {
      indexNeedsNewline_ = true;  // a partial line: the next one starts fresh
    }
  }
  if (ok) {
    ok = fsync(fd) == 0;
  }
  if (close(fd) != 0) {
    ok = false;
  }
  if (!ok) {
    saturatingIncrement(metadataErrors_);
  }
}

// One pass over MEDIA.IDX for a listing page (at most kListScanLimit
// entries). Entries without a matching line keep crcKnown = false. A read
// problem only leaves the values unknown; the listing itself is unaffected.
void StorageManager::lookupMeta(MediaKind kind, const uint32_t* ids, const uint32_t* sizes,
                                StorageMediaMeta* const* metas, size_t count) {
  if (!metadataReady_ || count == 0) {
    return;
  }
  const int fd = open(kIndexPath, O_RDONLY);
  if (fd < 0) {
    if (errno != ENOENT) {
      saturatingIncrement(metadataErrors_);
    }
    return;
  }
  MetaLookup lookup = {kind, ids, sizes, metas, count};
  MediaIndexParser parser(&MetaLookup::visit, &lookup);
  uint8_t block[kIndexReadBlock];
  for (;;) {
    const ssize_t n = read(fd, block, sizeof(block));
    if (n < 0) {
      saturatingIncrement(metadataErrors_);
      break;
    }
    if (n == 0) {
      break;
    }
    parser.feed(block, static_cast<size_t>(n));
  }
  close(fd);
  parser.finish();
}

}  // namespace visionx

#endif  // ARDUINO_ARCH_ESP32
// END OF FILE: lib/StorageManager/StorageManager.cpp

// ================================================================================================
// FILE: lib/CommunicationManager/CommProtocol.cpp
// ================================================================================================
// VisionX V1 - Module 9: VisionX frame protocol v1 codec. Pure C++11.

#include <string.h>

namespace visionx {
namespace commproto {

namespace {

// CRC over header bytes 0-15 and the payload.
uint32_t frameCrc(const uint8_t* header, const uint8_t* payload, size_t payloadLength) {
  uint32_t state = crc32Begin();
  state = crc32Update(state, header, 16);
  state = crc32Update(state, payload, payloadLength);
  return crc32End(state);
}

// The v1 rules that need no transfer context, shared by encoder and decoder:
// type and transferId non-zero, chunkIndex < chunkCount, and every chunk
// carries at least one byte except the single chunk of an empty message.
// Chunk sizes may differ (no equal-size rule).
CommResult checkHeaderFields(const FrameHeader& header) {
  if (header.type == 0) {
    return CommResult::InvalidType;
  }
  if (header.transferId == 0) {
    return CommResult::InvalidTransferId;
  }
  if (header.chunkCount == 0 || header.chunkIndex >= header.chunkCount) {
    return CommResult::InvalidChunk;
  }
  if (header.totalLength == 0) {
    if (header.chunkCount != 1 || header.payloadLength != 0) {
      return CommResult::InconsistentTransfer;
    }
  } else if (header.payloadLength == 0 || header.payloadLength > header.totalLength ||
             header.totalLength < header.chunkCount) {
    return CommResult::InconsistentTransfer;
  }
  return CommResult::Ok;
}

}  // namespace

// The shared implementation (lib/Common/Crc32.h), kept under the v1 names.
uint32_t crc32Begin() {
  return visionx::crc32Begin();
}

uint32_t crc32Update(uint32_t state, const uint8_t* data, size_t length) {
  return visionx::crc32Update(state, data, length);
}

uint32_t crc32End(uint32_t state) {
  return visionx::crc32End(state);
}

size_t encodeFrame(const FrameHeader& header, const uint8_t* payload, uint8_t* out,
                   size_t outCapacity) {
  // Every check before the first write: on failure out is untouched.
  if (out == nullptr || (payload == nullptr && header.payloadLength != 0)) {
    return 0;
  }
  if (checkHeaderFields(header) != CommResult::Ok) {
    return 0;  // a frame decodeFrame() would reject is never produced
  }
  const size_t frameLength = kHeaderSize + static_cast<size_t>(header.payloadLength);
  if (frameLength > outCapacity) {
    return 0;
  }
  out[0] = kMagic0;
  out[1] = kMagic1;
  out[2] = kVersion;
  out[3] = header.type;
  put16(out + 4, header.transferId);
  put16(out + 6, header.chunkIndex);
  put16(out + 8, header.chunkCount);
  put32(out + 10, header.totalLength);
  put16(out + 14, header.payloadLength);
  if (header.payloadLength != 0) {
    memcpy(out + kHeaderSize, payload, header.payloadLength);
  }
  put32(out + 16, frameCrc(out, out + kHeaderSize, header.payloadLength));
  return frameLength;
}

CommResult decodeFrame(const uint8_t* frame, size_t length, FrameHeader& header,
                       const uint8_t*& payload) {
  if (frame == nullptr || length < kHeaderSize) {
    return CommResult::FrameTooShort;
  }
  if (frame[0] != kMagic0 || frame[1] != kMagic1) {
    return CommResult::BadMagic;
  }
  if (frame[2] != kVersion) {
    return CommResult::UnsupportedVersion;
  }
  header.type = frame[3];
  header.transferId = get16(frame + 4);
  header.chunkIndex = get16(frame + 6);
  header.chunkCount = get16(frame + 8);
  header.totalLength = get32(frame + 10);
  header.payloadLength = get16(frame + 14);
  // Exact length first, so the CRC never reads beyond the frame.
  if (length - kHeaderSize != static_cast<size_t>(header.payloadLength)) {
    return CommResult::LengthMismatch;
  }
  payload = frame + kHeaderSize;
  if (frameCrc(frame, payload, header.payloadLength) != get32(frame + 16)) {
    return CommResult::CrcMismatch;
  }
  return checkHeaderFields(header);
}

CommResult frameLengthFromPrefix(const uint8_t* bytes, size_t available, size_t& frameLength) {
  if (bytes == nullptr || available < 16) {
    return CommResult::FrameTooShort;
  }
  if (bytes[0] != kMagic0 || bytes[1] != kMagic1) {
    return CommResult::BadMagic;
  }
  if (bytes[2] != kVersion) {
    return CommResult::UnsupportedVersion;
  }
  frameLength = kHeaderSize + static_cast<size_t>(get16(bytes + 14));
  return CommResult::Ok;
}

}  // namespace commproto
}  // namespace visionx
// END OF FILE: lib/CommunicationManager/CommProtocol.cpp

// ================================================================================================
// FILE: lib/CommunicationManager/CommunicationManager.cpp
// ================================================================================================
// VisionX V1 - Module 9: CommunicationManager. Pure C++11, no hardware access.

#include <string.h>

namespace visionx {

constexpr size_t CommunicationManager::kMaxFrameSize;
constexpr uint32_t CommunicationManager::kReassemblyTimeoutMs;
constexpr uint32_t CommunicationManager::kSendStallTimeoutMs;
constexpr uint8_t CommunicationManager::kMaxFramesPerUpdate;


CommunicationManager::CommunicationManager()
    : initialized_(false),
      transport_(nullptr),
      transportReady_(false),
      generationKnown_(false),
      generation_(0),
      rxBuffer_(nullptr),
      rxCapacity_(0),
      incomingActive_(false),
      incomingType_(0),
      incomingId_(0),
      incomingCount_(0),
      incomingNext_(0),
      incomingTotal_(0),
      incomingReceived_(0),
      lastRxMs_(0),
      messagePending_(false),
      pendingType_(0),
      pendingId_(0),
      pendingLength_(0),
      lastCompletedValid_(false),
      lastCompletedId_(0),
      outgoingState_(CommOutgoingState::Idle),
      outgoingError_(CommResult::Ok),
      txData_(nullptr),
      txLength_(0),
      txType_(0),
      txId_(0),
      txChunkCount_(0),
      txChunksSent_(0),
      txChunkPayload_(0),
      lastTxProgressMs_(0),
      nextTransferId_(1),
      framePrepared_(false),
      frameLength_(0),
      frameBuffer_(),
      lastRejectReason_(CommResult::Ok),
      framesSent_(0),
      framesReceived_(0),
      framesRejected_(0),
      duplicatesIgnored_(0),
      messagesSent_(0),
      messagesReceived_(0),
      incomingAborted_(0),
      incomingTimeouts_(0),
      outgoingFailures_(0),
      linkChanges_(0),
      staleMessagesDropped_(0) {}

CommResult CommunicationManager::begin(uint8_t* rxBuffer, size_t rxCapacity) {
  resetTransfers();
  lastRejectReason_ = CommResult::Ok;
  framesSent_ = 0;
  framesReceived_ = 0;
  framesRejected_ = 0;
  duplicatesIgnored_ = 0;
  messagesSent_ = 0;
  messagesReceived_ = 0;
  incomingAborted_ = 0;
  incomingTimeouts_ = 0;
  outgoingFailures_ = 0;
  staleMessagesDropped_ = 0;  // linkChanges_ is deliberately not reset (see CommStatus)
  nextTransferId_ = 1;
  if (rxBuffer == nullptr || rxCapacity == 0) {
    initialized_ = false;
    rxBuffer_ = nullptr;
    rxCapacity_ = 0;
    return CommResult::InvalidArgument;
  }
  rxBuffer_ = rxBuffer;
  rxCapacity_ = rxCapacity;
  initialized_ = true;
  generationKnown_ = false;  // take the current link as the baseline
  checkLink();
  return CommResult::Ok;
}

void CommunicationManager::end() {
  resetTransfers();
  transport_ = nullptr;
  transportReady_ = false;
  generationKnown_ = false;
  rxBuffer_ = nullptr;
  rxCapacity_ = 0;
  initialized_ = false;
}

void CommunicationManager::attachTransport(ICommTransport* transport) {
  if (transport == transport_) {
    return;
  }
  handleLinkLost();  // nothing of the previous link carries over
  transport_ = transport;
  transportReady_ = false;
  generationKnown_ = false;
  checkLink();
}

CommResult CommunicationManager::send(uint8_t type, const uint8_t* data, size_t length,
                                      uint32_t nowMs) {
  if (!initialized_) {
    return CommResult::NotInitialized;
  }
  if (type == 0) {
    return CommResult::InvalidType;
  }
  if (data == nullptr && length != 0) {
    return CommResult::InvalidArgument;
  }
  if (outgoingState_ == CommOutgoingState::Sending) {
    return CommResult::Busy;  // the active transfer is untouched
  }
  checkLink();
  if (transport_ == nullptr) {
    return CommResult::NoTransport;
  }
  if (!transportReady_) {
    return CommResult::TransportNotReady;
  }

  size_t maxFrame = transport_->maxFrameSize();
  if (maxFrame > kMaxFrameSize) {
    maxFrame = kMaxFrameSize;
  }
  if (maxFrame <= commproto::kHeaderSize) {
    return CommResult::FrameTooLarge;  // not even one payload byte fits
  }
  const size_t chunkPayload = maxFrame - commproto::kHeaderSize;  // 1-1024
  const size_t chunks = (length == 0) ? 1 : (length - 1) / chunkPayload + 1;
  if (chunks > 0xFFFFu) {
    return CommResult::MessageTooLarge;  // chunkCount is 16 bits
  }
  // Hence length <= 65535 * 1024 bytes, which also fits the 32-bit totalLength.

  txData_ = data;
  txLength_ = length;
  txType_ = type;
  txId_ = nextTransferId_;
  nextTransferId_ = (nextTransferId_ == 0xFFFFu) ? 1 : static_cast<uint16_t>(nextTransferId_ + 1);
  txChunkCount_ = static_cast<uint16_t>(chunks);
  txChunksSent_ = 0;
  txChunkPayload_ = chunkPayload;
  lastTxProgressMs_ = nowMs;
  framePrepared_ = false;
  frameLength_ = 0;
  outgoingError_ = CommResult::Ok;
  outgoingState_ = CommOutgoingState::Sending;
  return CommResult::Ok;
}

CommResult CommunicationManager::cancelSend() {
  if (outgoingState_ != CommOutgoingState::Sending) {
    return CommResult::InvalidArgument;  // nothing in progress
  }
  failOutgoing(CommResult::Cancelled);
  return CommResult::Ok;
}

CommResult CommunicationManager::receiveFrame(const uint8_t* frame, size_t length,
                                              uint32_t nowMs) {
  if (!initialized_) {
    return reject(CommResult::NotInitialized);
  }
  checkLink();
  if (transport_ == nullptr) {
    return reject(CommResult::NoTransport);
  }
  if (!transportReady_) {
    return reject(CommResult::TransportNotReady);
  }

  // Everything that needs no transfer context is checked before any state changes.
  commproto::FrameHeader h;
  const uint8_t* payload = nullptr;
  const CommResult decoded = commproto::decodeFrame(frame, length, h, payload);
  if (decoded != CommResult::Ok) {
    return reject(decoded);
  }
  if (messagePending_) {
    return reject(CommResult::ReceiverBusy);  // the pending message is never overwritten
  }

  if (incomingActive_) {
    if (h.transferId != incomingId_) {
      return reject(CommResult::ReceiverBusy);  // the active transfer is not disturbed
    }
    if (h.type != incomingType_ || h.totalLength != incomingTotal_ ||
        h.chunkCount != incomingCount_) {
      abortIncoming(CommResult::InconsistentTransfer);
      return reject(CommResult::InconsistentTransfer);
    }
    if (h.chunkIndex < incomingNext_) {
      saturatingIncrement(duplicatesIgnored_);  // already stored; content not compared
      return CommResult::DuplicateIgnored;
    }
    if (h.chunkIndex > incomingNext_) {
      abortIncoming(CommResult::OutOfOrder);  // a chunk was lost: cannot complete in order
      return reject(CommResult::OutOfOrder);
    }
  } else {
    if (lastCompletedValid_ && h.transferId == lastCompletedId_) {
      saturatingIncrement(duplicatesIgnored_);  // repeat of the message just completed
      return CommResult::DuplicateIgnored;
    }
    if (h.chunkIndex != 0) {
      return reject(CommResult::OutOfOrder);  // start of the transfer was missed
    }
    if (static_cast<uint64_t>(h.totalLength) > static_cast<uint64_t>(rxCapacity_)) {
      return reject(CommResult::MessageTooLarge);
    }
    incomingActive_ = true;
    incomingType_ = h.type;
    incomingId_ = h.transferId;
    incomingCount_ = h.chunkCount;
    incomingTotal_ = h.totalLength;
    incomingNext_ = 0;
    incomingReceived_ = 0;
  }

  // h.chunkIndex == incomingNext_. incomingReceived_ <= incomingTotal_ <= rxCapacity_.
  const size_t remaining = static_cast<size_t>(incomingTotal_) - incomingReceived_;
  const size_t chunkLength = h.payloadLength;
  const bool last = static_cast<uint32_t>(h.chunkIndex) + 1u == h.chunkCount;
  const size_t chunksAfter =
      static_cast<size_t>(h.chunkCount) - static_cast<size_t>(h.chunkIndex) - 1u;
  const bool fits = last ? (chunkLength == remaining)
                         : (chunkLength <= remaining && remaining - chunkLength >= chunksAfter);
  if (!fits) {
    abortIncoming(CommResult::InconsistentTransfer);
    return reject(CommResult::InconsistentTransfer);
  }
  if (chunkLength != 0) {
    memcpy(rxBuffer_ + incomingReceived_, payload, chunkLength);
  }
  incomingReceived_ += chunkLength;
  ++incomingNext_;
  lastRxMs_ = nowMs;
  saturatingIncrement(framesReceived_);
  if (!last) {
    return CommResult::Ok;
  }

  messagePending_ = true;
  pendingType_ = incomingType_;
  pendingId_ = incomingId_;
  pendingLength_ = incomingReceived_;
  lastCompletedValid_ = true;
  lastCompletedId_ = incomingId_;
  incomingActive_ = false;
  incomingType_ = 0;
  incomingId_ = 0;
  incomingCount_ = 0;
  incomingNext_ = 0;
  incomingTotal_ = 0;
  incomingReceived_ = 0;
  saturatingIncrement(messagesReceived_);
  return CommResult::MessageComplete;
}

void CommunicationManager::update(uint32_t nowMs) {
  if (!initialized_) {
    return;
  }
  checkLink();
  if (incomingActive_ && static_cast<uint32_t>(nowMs - lastRxMs_) >= kReassemblyTimeoutMs) {
    abortIncoming(CommResult::Timeout);
  }
  pumpOutgoing(nowMs);
}

bool CommunicationManager::hasMessage() const {
  return messagePending_;
}

CommMessage CommunicationManager::message() const {
  CommMessage m;
  m.type = messagePending_ ? pendingType_ : 0;
  m.transferId = messagePending_ ? pendingId_ : 0;
  m.length = messagePending_ ? pendingLength_ : 0;
  m.data = (messagePending_ && pendingLength_ != 0) ? rxBuffer_ : nullptr;
  return m;
}

CommResult CommunicationManager::releaseMessage() {
  if (!messagePending_) {
    return CommResult::InvalidArgument;  // nothing to release
  }
  messagePending_ = false;
  pendingType_ = 0;
  pendingId_ = 0;
  pendingLength_ = 0;
  return CommResult::Ok;
}

CommStatus CommunicationManager::status() const {
  CommStatus s;
  s.initialized = initialized_;
  s.transportAttached = transport_ != nullptr;
  s.transportReady = transport_ != nullptr && transportReady_;
  s.outgoingState = outgoingState_;
  s.outgoingError = outgoingError_;
  s.outgoingTransferId = txId_;
  s.outgoingChunksSent = txChunksSent_;
  s.outgoingChunkCount = txChunkCount_;
  s.incomingActive = incomingActive_;
  s.incomingTransferId = incomingId_;
  s.incomingChunksReceived = incomingNext_;
  s.incomingChunkCount = incomingCount_;
  s.messagePending = messagePending_;
  s.lastRejectReason = lastRejectReason_;
  s.framesSent = framesSent_;
  s.framesReceived = framesReceived_;
  s.framesRejected = framesRejected_;
  s.duplicatesIgnored = duplicatesIgnored_;
  s.messagesSent = messagesSent_;
  s.messagesReceived = messagesReceived_;
  s.incomingAborted = incomingAborted_;
  s.incomingTimeouts = incomingTimeouts_;
  s.outgoingFailures = outgoingFailures_;
  s.linkChanges = linkChanges_;
  s.staleMessagesDropped = staleMessagesDropped_;
  return s;
}

// Polls the transport. A different linkGeneration(), or ready -> not ready,
// ends the previous link: its transfers are dropped.
void CommunicationManager::checkLink() {
  if (transport_ == nullptr) {
    transportReady_ = false;
    return;
  }
  const bool ready = transport_->isReady();
  const uint32_t generation = transport_->linkGeneration();
  if ((generationKnown_ && generation != generation_) || (transportReady_ && !ready)) {
    handleLinkLost();
  }
  generation_ = generation;
  generationKnown_ = true;
  transportReady_ = ready;
}

// The link this state belongs to is gone: an outgoing transfer fails, a
// partial incoming one is dropped, a completed message not yet consumed is
// discarded (it came from the old link and must not reach the new session),
// and duplicate detection restarts (the peer may restart its transfer ids).
// The receive buffer itself is not cleared; see CommMessage.
void CommunicationManager::handleLinkLost() {
  ++linkChanges_;  // wraps; callers compare for inequality only
  if (outgoingState_ == CommOutgoingState::Sending) {
    failOutgoing(CommResult::TransportLost);
  }
  if (incomingActive_) {
    abortIncoming(CommResult::TransportLost);
  }
  if (messagePending_) {
    messagePending_ = false;
    pendingType_ = 0;
    pendingId_ = 0;
    pendingLength_ = 0;
    lastRejectReason_ = CommResult::TransportLost;
    saturatingIncrement(staleMessagesDropped_);
  }
  lastCompletedValid_ = false;
  lastCompletedId_ = 0;
}

void CommunicationManager::abortIncoming(CommResult reason) {
  incomingActive_ = false;
  incomingType_ = 0;
  incomingId_ = 0;
  incomingCount_ = 0;
  incomingNext_ = 0;
  incomingTotal_ = 0;
  incomingReceived_ = 0;
  lastRejectReason_ = reason;
  if (reason == CommResult::Timeout) {
    saturatingIncrement(incomingTimeouts_);
  } else {
    saturatingIncrement(incomingAborted_);
  }
}

// Ends the borrow of the caller's buffer.
void CommunicationManager::failOutgoing(CommResult reason) {
  outgoingState_ = CommOutgoingState::Failed;
  outgoingError_ = reason;
  txData_ = nullptr;
  txLength_ = 0;
  framePrepared_ = false;
  frameLength_ = 0;
  saturatingIncrement(outgoingFailures_);
}

// Hands frames to the transport in order, at most kMaxFramesPerUpdate per
// call. A frame the transport refuses with Busy stays prepared and is offered
// again on the next update(); after kSendStallTimeoutMs without progress the
// transfer fails.
void CommunicationManager::pumpOutgoing(uint32_t nowMs) {
  if (outgoingState_ != CommOutgoingState::Sending) {
    return;
  }
  if (transport_ == nullptr || !transportReady_) {
    failOutgoing(CommResult::TransportLost);
    return;
  }
  for (uint8_t sentNow = 0; sentNow < kMaxFramesPerUpdate; ++sentNow) {
    if (!framePrepared_) {
      // txChunksSent_ < txChunkCount_ <= 65535 and txChunkPayload_ <= 1024,
      // so the offset fits easily and is <= txLength_.
      const size_t offset = static_cast<size_t>(txChunksSent_) * txChunkPayload_;
      const size_t remaining = txLength_ - offset;
      const size_t chunkLength = (remaining < txChunkPayload_) ? remaining : txChunkPayload_;
      commproto::FrameHeader h;
      h.type = txType_;
      h.transferId = txId_;
      h.chunkIndex = txChunksSent_;
      h.chunkCount = txChunkCount_;
      h.totalLength = static_cast<uint32_t>(txLength_);
      h.payloadLength = static_cast<uint16_t>(chunkLength);
      frameLength_ = commproto::encodeFrame(h, (chunkLength != 0) ? txData_ + offset : nullptr,
                                            frameBuffer_, sizeof(frameBuffer_));
      if (frameLength_ == 0) {
        failOutgoing(CommResult::FrameTooLarge);
        return;
      }
      framePrepared_ = true;
    }
    if (frameLength_ > transport_->maxFrameSize()) {
      failOutgoing(CommResult::FrameTooLarge);  // the link's capacity shrank mid-transfer
      return;
    }
    const TransportSendResult result = transport_->sendFrame(frameBuffer_, frameLength_);
    if (result == TransportSendResult::Busy) {
      if (static_cast<uint32_t>(nowMs - lastTxProgressMs_) >= kSendStallTimeoutMs) {
        failOutgoing(CommResult::Timeout);
      }
      return;
    }
    if (result != TransportSendResult::Sent) {
      failOutgoing(CommResult::TransportFailed);
      return;
    }
    framePrepared_ = false;
    ++txChunksSent_;
    lastTxProgressMs_ = nowMs;
    saturatingIncrement(framesSent_);
    if (txChunksSent_ == txChunkCount_) {
      outgoingState_ = CommOutgoingState::Sent;  // handed over, not confirmed delivered
      txData_ = nullptr;
      txLength_ = 0;
      saturatingIncrement(messagesSent_);
      return;
    }
  }
}

// Clears both transfers and the pending message (counters are kept).
void CommunicationManager::resetTransfers() {
  outgoingState_ = CommOutgoingState::Idle;
  outgoingError_ = CommResult::Ok;
  txData_ = nullptr;
  txLength_ = 0;
  txType_ = 0;
  txId_ = 0;
  txChunkCount_ = 0;
  txChunksSent_ = 0;
  txChunkPayload_ = 0;
  lastTxProgressMs_ = 0;
  framePrepared_ = false;
  frameLength_ = 0;
  incomingActive_ = false;
  incomingType_ = 0;
  incomingId_ = 0;
  incomingCount_ = 0;
  incomingNext_ = 0;
  incomingTotal_ = 0;
  incomingReceived_ = 0;
  lastRxMs_ = 0;
  messagePending_ = false;
  pendingType_ = 0;
  pendingId_ = 0;
  pendingLength_ = 0;
  lastCompletedValid_ = false;
  lastCompletedId_ = 0;
}

CommResult CommunicationManager::reject(CommResult reason) {
  saturatingIncrement(framesRejected_);
  lastRejectReason_ = reason;
  return reason;
}

}  // namespace visionx
// END OF FILE: lib/CommunicationManager/CommunicationManager.cpp

// ================================================================================================
// FILE: lib/StateMachine/StateMachine.cpp
// ================================================================================================
#define kEventNames StateMachine_kEventNames
// VisionX V1 - Module 10: StateMachine. Pure C++11, no hardware access.

#include <stddef.h>

namespace visionx {

namespace {

struct Rule {
  OperatingState from;
  SystemEvent event;
  OperatingState to;
  bool ignore;  // allowed, but no change (its effect already holds)
};

// The complete transition table. Each (from, event) pair appears at most once;
// every pair not listed is Rejected.
const Rule kRules[] = {
    {OperatingState::Booting, SystemEvent::StartupCompleted, OperatingState::Idle, false},
    {OperatingState::Booting, SystemEvent::FatalError, OperatingState::Fault, false},

    {OperatingState::Idle, SystemEvent::CaptureRequested, OperatingState::Capturing, false},
    {OperatingState::Idle, SystemEvent::TransferRequested, OperatingState::Transferring, false},
    {OperatingState::Idle, SystemEvent::RecordRequested, OperatingState::Recording, false},
    {OperatingState::Idle, SystemEvent::FatalError, OperatingState::Fault, false},

    {OperatingState::Capturing, SystemEvent::CaptureCompleted, OperatingState::Saving, false},
    {OperatingState::Capturing, SystemEvent::CaptureFailed, OperatingState::Idle, false},
    {OperatingState::Capturing, SystemEvent::FatalError, OperatingState::Fault, false},

    {OperatingState::Saving, SystemEvent::SaveCompleted, OperatingState::Idle, false},
    {OperatingState::Saving, SystemEvent::SaveFailed, OperatingState::Idle, false},
    {OperatingState::Saving, SystemEvent::FatalError, OperatingState::Fault, false},

    {OperatingState::Transferring, SystemEvent::TransferCompleted, OperatingState::Idle, false},
    {OperatingState::Transferring, SystemEvent::TransferFailed, OperatingState::Idle, false},
    {OperatingState::Transferring, SystemEvent::FatalError, OperatingState::Fault, false},

    {OperatingState::Recording, SystemEvent::RecordCompleted, OperatingState::Idle, false},
    {OperatingState::Recording, SystemEvent::RecordFailed, OperatingState::Idle, false},
    {OperatingState::Recording, SystemEvent::FatalError, OperatingState::Fault, false},

    {OperatingState::Fault, SystemEvent::FatalError, OperatingState::Fault, true},
    {OperatingState::Fault, SystemEvent::RecoveryRequested, OperatingState::Booting, false},
};

// Names in enum order; the static_asserts catch a missing or extra entry.
const char* const kStateNames[] = {
    "Booting", "Idle", "Capturing", "Saving", "Transferring", "Recording", "Fault",
};
static_assert(sizeof(kStateNames) / sizeof(kStateNames[0]) == kOperatingStateCount,
              "one name per OperatingState");

const char* const kEventNames[] = {
    "StartupCompleted", "CaptureRequested", "CaptureCompleted", "CaptureFailed",
    "SaveCompleted",    "SaveFailed",       "TransferRequested", "TransferCompleted",
    "TransferFailed",   "FatalError",       "RecoveryRequested", "RecordRequested",
    "RecordCompleted",  "RecordFailed",
};
static_assert(sizeof(kEventNames) / sizeof(kEventNames[0]) == kSystemEventCount,
              "one name per SystemEvent");

bool isValidEvent(SystemEvent event) {
  return static_cast<uint8_t>(event) < kSystemEventCount;
}

const Rule* findRule(OperatingState from, SystemEvent event) {
  for (size_t i = 0; i < sizeof(kRules) / sizeof(kRules[0]); ++i) {
    if (kRules[i].from == from && kRules[i].event == event) {
      return &kRules[i];
    }
  }
  return nullptr;
}

}  // namespace

StateMachine::StateMachine() : state_(OperatingState::Booting) {}

OperatingState StateMachine::state() const {
  return state_;
}

TransitionResult StateMachine::handleEvent(SystemEvent event) {
  OperatingState next = state_;
  const TransitionResult result = check(event, &next);
  if (result == TransitionResult::Accepted) {
    state_ = next;
  }
  return result;
}

TransitionResult StateMachine::check(SystemEvent event, OperatingState* next) const {
  if (next != nullptr) {
    *next = state_;
  }
  if (!isValidEvent(event)) {
    return TransitionResult::InvalidEvent;
  }
  const Rule* rule = findRule(state_, event);
  if (rule == nullptr) {
    return TransitionResult::Rejected;
  }
  if (rule->ignore) {
    return TransitionResult::Ignored;
  }
  if (next != nullptr) {
    *next = rule->to;
  }
  return TransitionResult::Accepted;
}

const char* StateMachine::stateName(OperatingState state) {
  const uint8_t index = static_cast<uint8_t>(state);
  return (index < kOperatingStateCount) ? kStateNames[index] : "Invalid";
}

const char* StateMachine::eventName(SystemEvent event) {
  const uint8_t index = static_cast<uint8_t>(event);
  return (index < kSystemEventCount) ? kEventNames[index] : "Invalid";
}

}  // namespace visionx
#undef kEventNames
// END OF FILE: lib/StateMachine/StateMachine.cpp

// ================================================================================================
// FILE: lib/PhoneLink/PhoneLink.cpp
// ================================================================================================
#define noAction PhoneLink_noAction
// VisionX V1 - Module 12: PhoneLink. Pure C++11, no hardware or manager calls.

#include <string.h>

namespace visionx {

constexpr uint8_t PhoneLink::kProtocolVersion;
constexpr uint32_t PhoneLink::kMaxPhotoSequence;
constexpr uint8_t PhoneLink::kResponseSlots;
constexpr size_t PhoneLink::kMaxResponseLength;

namespace {

// Payload sizes (bytes) of VisionX Phone Protocol v1; see README.
const size_t kHelloLength = 1;
const size_t kHelloAckLength = 2;
const size_t kCommandHeaderLength = 3;  // requestId (2) + command (1)
const size_t kSendPhotoLength = 7;      // header + sequence (4)
const uint8_t kCommandResponseLength = 12;
const uint8_t kStatusReportLength = 12;

// StatusReport flag bits.
const uint8_t kFlagStorageReady = 0x01;
const uint8_t kFlagCapacityKnown = 0x02;
const uint8_t kFlagImageCountKnown = 0x04;

PhoneAction noAction() {
  PhoneAction a;
  a.requestId = 0;
  a.command = static_cast<PhoneCommand>(0);
  a.sequence = 0;
  return a;
}

bool isRejectCode(PhoneStatusCode code) {
  return code == PhoneStatusCode::Busy || code == PhoneStatusCode::NotAllowed ||
         code == PhoneStatusCode::NotFound || code == PhoneStatusCode::Unavailable;
}

}  // namespace

PhoneLink::PhoneLink()
    : session_(PhoneSessionState::None),
      phase_(PhoneActionPhase::None),
      action_(noAction()),
      lastFinishedValid_(false),
      lastFinishedId_(0),
      slots_(),
      head_(0),
      count_(0),
      lent_(false),
      lentStale_(false),
      messagesHandled_(0),
      malformedRequests_(0),
      droppedMessages_(0),
      busyRejections_(0),
      duplicatesIgnored_(0) {}

void PhoneLink::resetSession() {
  session_ = PhoneSessionState::None;
  phase_ = PhoneActionPhase::None;
  action_ = noAction();
  lastFinishedValid_ = false;
  lastFinishedId_ = 0;
  if (lent_) {
    count_ = 1;  // keep only the lent response: its memory may still be read
    lentStale_ = true;
  } else {
    head_ = 0;
    count_ = 0;
  }
}

PhoneMessageResult PhoneLink::handleMessage(uint8_t type, const uint8_t* data, size_t length) {
  if (data == nullptr && length != 0) {
    return PhoneMessageResult::InvalidArgument;
  }
  // A valid Hello (exact length and version; data is non-null here) restarts
  // the session even with a full queue: the reset discards the old responses
  // and leaves at most the lent slot in use, so its HelloAck always fits.
  // Everything else needs a free slot for its possible reply.
  const bool validHello = type == static_cast<uint8_t>(PhoneMessageType::Hello) &&
                          length == kHelloLength && data[0] == kProtocolVersion;
  if (!validHello && queueFull()) {
    return PhoneMessageResult::QueueFull;  // not looked at; nothing changed
  }
  saturatingIncrement(messagesHandled_);
  if (type == static_cast<uint8_t>(PhoneMessageType::Hello)) {
    return handleHello(data, length);
  }
  if (type == static_cast<uint8_t>(PhoneMessageType::CommandRequest)) {
    return handleCommand(data, length);
  }
  // Unknown types and device->phone types are never answered (no echo loops).
  saturatingIncrement(droppedMessages_);
  return PhoneMessageResult::Dropped;
}

PhoneAction PhoneLink::action() const {
  return action_;
}

PhoneActionPhase PhoneLink::actionPhase() const {
  return phase_;
}

PhoneResult PhoneLink::acceptAction(uint16_t requestId, uint32_t sizeBytes) {
  if (phase_ != PhoneActionPhase::AwaitingDecision || requestId != action_.requestId ||
      action_.command == PhoneCommand::GetStatus) {
    return PhoneResult::WrongRequest;  // GetStatus is answered with reportStatus()
  }
  if (queueFull()) {
    return PhoneResult::QueueFull;
  }
  queueCommandResponse(requestId, static_cast<uint8_t>(action_.command), PhoneStatusCode::Accepted,
                       action_.sequence, sizeBytes);
  phase_ = PhoneActionPhase::InProgress;
  return PhoneResult::Ok;
}

PhoneResult PhoneLink::rejectAction(uint16_t requestId, PhoneStatusCode code) {
  if (!isRejectCode(code)) {
    return PhoneResult::InvalidArgument;
  }
  if (phase_ != PhoneActionPhase::AwaitingDecision || requestId != action_.requestId) {
    return PhoneResult::WrongRequest;
  }
  if (queueFull()) {
    return PhoneResult::QueueFull;
  }
  queueCommandResponse(requestId, static_cast<uint8_t>(action_.command), code, action_.sequence, 0);
  if (code == PhoneStatusCode::Busy) {
    saturatingIncrement(busyRejections_);
  }
  finishAction();
  return PhoneResult::Ok;
}

PhoneResult PhoneLink::completeAction(uint16_t requestId, PhoneStatusCode code, uint32_t sequence,
                                      uint32_t sizeBytes) {
  if (code != PhoneStatusCode::Completed && code != PhoneStatusCode::Failed) {
    return PhoneResult::InvalidArgument;
  }
  if (phase_ != PhoneActionPhase::InProgress || requestId != action_.requestId) {
    return PhoneResult::WrongRequest;  // stale or unknown request: nothing is sent
  }
  if (queueFull()) {
    return PhoneResult::QueueFull;
  }
  queueCommandResponse(requestId, static_cast<uint8_t>(action_.command), code, sequence, sizeBytes);
  finishAction();
  return PhoneResult::Ok;
}

PhoneResult PhoneLink::reportStatus(uint16_t requestId, const PhoneStatusSnapshot& snapshot) {
  if (phase_ != PhoneActionPhase::AwaitingDecision || requestId != action_.requestId ||
      action_.command != PhoneCommand::GetStatus) {
    return PhoneResult::WrongRequest;
  }
  if (queueFull()) {
    return PhoneResult::QueueFull;
  }
  uint8_t flags = 0;
  uint32_t freeKiB = 0;
  uint32_t imageCount = 0;
  if (snapshot.storageReady) {
    flags = static_cast<uint8_t>(flags | kFlagStorageReady);
  }
  if (snapshot.capacityKnown) {
    flags = static_cast<uint8_t>(flags | kFlagCapacityKnown);
    const uint64_t kib = snapshot.freeBytes / 1024u;
    freeKiB = (kib > 0xFFFFFFFFull) ? 0xFFFFFFFFu : static_cast<uint32_t>(kib);
  }
  if (snapshot.imageCountKnown) {
    flags = static_cast<uint8_t>(flags | kFlagImageCountKnown);
    imageCount = snapshot.imageCount;
  }
  Slot* slot = pushSlot(PhoneMessageType::StatusReport, kStatusReportLength);
  put16(slot->bytes, requestId);
  slot->bytes[2] = static_cast<uint8_t>(snapshot.state);
  slot->bytes[3] = flags;
  put32(slot->bytes + 4, freeKiB);
  put32(slot->bytes + 8, imageCount);
  finishAction();
  return PhoneResult::Ok;
}

bool PhoneLink::hasOutgoing() const {
  return count_ != 0 && !lent_;
}

PhoneResult PhoneLink::lendOutgoing(PhoneOutgoing& out) {
  if (lent_) {
    return PhoneResult::AlreadyLent;
  }
  if (count_ == 0) {
    return PhoneResult::NothingToLend;
  }
  const Slot& front = slots_[head_];
  out.type = front.type;
  out.data = front.bytes;
  out.length = front.length;
  lent_ = true;
  return PhoneResult::Ok;
}

PhoneResult PhoneLink::releaseOutgoing() {
  if (!lent_) {
    return PhoneResult::NotLent;
  }
  head_ = static_cast<uint8_t>((head_ + 1) % kResponseSlots);
  --count_;
  lent_ = false;
  lentStale_ = false;
  return PhoneResult::Ok;
}

PhoneResult PhoneLink::retryOutgoingLater() {
  if (!lent_) {
    return PhoneResult::NotLent;
  }
  if (lentStale_) {
    return releaseOutgoing();  // belongs to a reset session: never offered again
  }
  lent_ = false;
  return PhoneResult::Ok;
}

PhoneLinkStatus PhoneLink::status() const {
  PhoneLinkStatus s;
  s.session = session_;
  s.actionPhase = phase_;
  s.pendingRequestId = (phase_ != PhoneActionPhase::None) ? action_.requestId : 0;
  s.queuedResponses = count_;
  s.responseLent = lent_;
  s.messagesHandled = messagesHandled_;
  s.malformedRequests = malformedRequests_;
  s.droppedMessages = droppedMessages_;
  s.busyRejections = busyRejections_;
  s.duplicatesIgnored = duplicatesIgnored_;
  return s;
}

bool PhoneLink::queueFull() const {
  return count_ >= kResponseSlots;
}

// Callers check queueFull() first.
PhoneLink::Slot* PhoneLink::pushSlot(PhoneMessageType type, uint8_t length) {
  Slot* slot = &slots_[(head_ + count_) % kResponseSlots];
  memset(slot->bytes, 0, sizeof(slot->bytes));
  slot->type = static_cast<uint8_t>(type);
  slot->length = length;
  ++count_;
  return slot;
}

void PhoneLink::queueHelloAck(PhoneStatusCode code) {
  Slot* slot = pushSlot(PhoneMessageType::HelloAck, static_cast<uint8_t>(kHelloAckLength));
  slot->bytes[0] = kProtocolVersion;
  slot->bytes[1] = static_cast<uint8_t>(code);
}

void PhoneLink::queueCommandResponse(uint16_t requestId, uint8_t command, PhoneStatusCode code,
                                     uint32_t sequence, uint32_t sizeBytes) {
  Slot* slot = pushSlot(PhoneMessageType::CommandResponse, kCommandResponseLength);
  put16(slot->bytes, requestId);
  slot->bytes[2] = command;
  slot->bytes[3] = static_cast<uint8_t>(code);
  put32(slot->bytes + 4, sequence);
  put32(slot->bytes + 8, sizeBytes);
}

void PhoneLink::finishAction() {
  lastFinishedValid_ = true;
  lastFinishedId_ = action_.requestId;
  phase_ = PhoneActionPhase::None;
  action_ = noAction();
}

// Hello: exactly 1 byte, the protocol version. A valid Hello always starts a
// fresh session: resetSession() drops the previous session's pending request
// and queued responses (a lent one keeps its memory and is marked stale), so
// nothing from before can be sent after the new HelloAck.
PhoneMessageResult PhoneLink::handleHello(const uint8_t* data, size_t length) {
  if (length != kHelloLength) {
    saturatingIncrement(malformedRequests_);
    queueHelloAck(PhoneStatusCode::MalformedRequest);
    return PhoneMessageResult::Responded;  // session unchanged
  }
  if (data[0] != kProtocolVersion) {
    queueHelloAck(PhoneStatusCode::UnsupportedVersion);
    return PhoneMessageResult::Responded;  // session unchanged
  }
  resetSession();  // afterwards at most the lent slot is in use: room for the ack
  session_ = PhoneSessionState::Active;
  queueHelloAck(PhoneStatusCode::Accepted);
  return PhoneMessageResult::SessionStarted;
}

// CommandRequest: requestId (u16, non-zero), command (u8), then arguments.
// Every check happens before the pending request is set.
PhoneMessageResult PhoneLink::handleCommand(const uint8_t* data, size_t length) {
  if (length < kCommandHeaderLength) {
    saturatingIncrement(malformedRequests_);
    return respondToCommand(0, 0, PhoneStatusCode::MalformedRequest);
  }
  const uint16_t requestId = get16(data);
  const uint8_t command = data[2];
  if (requestId == 0) {
    saturatingIncrement(malformedRequests_);
    return respondToCommand(0, command, PhoneStatusCode::MalformedRequest);
  }
  if (session_ != PhoneSessionState::Active) {
    return respondToCommand(requestId, command, PhoneStatusCode::NoSession);
  }
  if ((phase_ != PhoneActionPhase::None && requestId == action_.requestId) ||
      (lastFinishedValid_ && requestId == lastFinishedId_)) {
    saturatingIncrement(duplicatesIgnored_);  // a repeat: its answer is or was already queued
    return PhoneMessageResult::Ignored;
  }
  if (phase_ != PhoneActionPhase::None) {
    saturatingIncrement(busyRejections_);
    return respondToCommand(requestId, command, PhoneStatusCode::Busy);
  }

  uint32_t sequence = 0;
  if (command == static_cast<uint8_t>(PhoneCommand::CapturePhoto) ||
      command == static_cast<uint8_t>(PhoneCommand::GetStatus)) {
    if (length != kCommandHeaderLength) {
      saturatingIncrement(malformedRequests_);
      return respondToCommand(requestId, command, PhoneStatusCode::MalformedRequest);
    }
  } else if (command == static_cast<uint8_t>(PhoneCommand::SendPhoto)) {
    if (length != kSendPhotoLength) {
      saturatingIncrement(malformedRequests_);
      return respondToCommand(requestId, command, PhoneStatusCode::MalformedRequest);
    }
    sequence = get32(data + kCommandHeaderLength);
    if (sequence == 0 || sequence > kMaxPhotoSequence) {
      saturatingIncrement(malformedRequests_);
      return respondToCommand(requestId, command, PhoneStatusCode::MalformedRequest);
    }
  } else {
    return respondToCommand(requestId, command, PhoneStatusCode::UnknownCommand);
  }

  action_.requestId = requestId;
  action_.command = static_cast<PhoneCommand>(command);
  action_.sequence = sequence;
  phase_ = PhoneActionPhase::AwaitingDecision;
  return PhoneMessageResult::ActionReady;
}

PhoneMessageResult PhoneLink::respondToCommand(uint16_t requestId, uint8_t command,
                                               PhoneStatusCode code) {
  queueCommandResponse(requestId, command, code, 0, 0);
  return PhoneMessageResult::Responded;
}

}  // namespace visionx
#undef noAction
// END OF FILE: lib/PhoneLink/PhoneLink.cpp

// ================================================================================================
// FILE: lib/ErrorManager/ErrorManager.cpp
// ================================================================================================
#define kEventNames ErrorManager_kEventNames
// VisionX V1 - Module 14: ErrorManager. Pure C++11 fixed ring of error records.

namespace visionx {

constexpr size_t ErrorManager::kCapacity;

namespace {

static_assert(static_cast<uint8_t>(ErrorSource::StateMachine) + 1 == kErrorSourceCount,
              "kErrorSourceCount must match ErrorSource");
static_assert(static_cast<uint8_t>(ErrorSeverity::Critical) + 1 == kErrorSeverityCount,
              "kErrorSeverityCount must match ErrorSeverity");
static_assert(static_cast<uint8_t>(ErrorEvent::ResponseDropped) + 1 == kErrorEventCount,
              "kErrorEventCount must match ErrorEvent");
static_assert(ErrorManager::kCapacity > 0, "the ring needs at least one record");

const char* const kSourceNames[kErrorSourceCount] = {
    "Controller", "Display", "Touch", "Gesture", "Camera", "Storage", "Communication", "StateMachine",
};
const char* const kSeverityNames[kErrorSeverityCount] = {"Warning", "Error", "Critical"};
const char* const kEventNames[kErrorEventCount] = {
    "InitFailed", "CaptureFailed", "SaveFailed", "TransitionRefused", "ResponseDropped",
};

ErrorStats emptyStats() {
  ErrorStats s;
  s.recorded = 0;
  s.overwritten = 0;
  s.rejected = 0;
  s.warnings = 0;
  s.errors = 0;
  s.criticals = 0;
  return s;
}

}  // namespace

ErrorManager::ErrorManager() : records_(), head_(0), count_(0), stats_(emptyStats()) {}

bool ErrorManager::record(ErrorSource source, ErrorSeverity severity, ErrorEvent event,
                          uint16_t code, uint16_t detail, uint32_t timeMs) {
  // Validate everything before changing anything.
  if (static_cast<uint8_t>(source) >= kErrorSourceCount ||
      static_cast<uint8_t>(severity) >= kErrorSeverityCount ||
      static_cast<uint8_t>(event) >= kErrorEventCount) {
    saturatingIncrement(stats_.rejected);
    return false;
  }

  size_t slot;
  if (count_ < kCapacity) {
    slot = (head_ + count_) % kCapacity;
    ++count_;
  } else {
    slot = head_;  // full: replace the oldest
    head_ = (head_ + 1) % kCapacity;
    saturatingIncrement(stats_.overwritten);
  }

  saturatingIncrement(stats_.recorded);
  ErrorRecord& r = records_[slot];
  r.sequence = stats_.recorded;
  r.timeMs = timeMs;
  r.source = source;
  r.severity = severity;
  r.event = event;
  r.code = code;
  r.detail = detail;

  if (severity == ErrorSeverity::Warning) {
    saturatingIncrement(stats_.warnings);
  } else if (severity == ErrorSeverity::Error) {
    saturatingIncrement(stats_.errors);
  } else {
    saturatingIncrement(stats_.criticals);
  }
  return true;
}

size_t ErrorManager::count() const {
  return count_;
}

bool ErrorManager::get(size_t index, ErrorRecord& out) const {
  if (index >= count_) {
    return false;  // never exposes a slot that was not written
  }
  out = records_[(head_ + index) % kCapacity];
  return true;
}

bool ErrorManager::latest(ErrorRecord& out) const {
  if (count_ == 0) {
    return false;
  }
  return get(count_ - 1, out);
}

ErrorStats ErrorManager::stats() const {
  return stats_;
}

const char* ErrorManager::sourceName(ErrorSource source) {
  const uint8_t index = static_cast<uint8_t>(source);
  return (index < kErrorSourceCount) ? kSourceNames[index] : "Invalid";
}

const char* ErrorManager::severityName(ErrorSeverity severity) {
  const uint8_t index = static_cast<uint8_t>(severity);
  return (index < kErrorSeverityCount) ? kSeverityNames[index] : "Invalid";
}

const char* ErrorManager::eventName(ErrorEvent event) {
  const uint8_t index = static_cast<uint8_t>(event);
  return (index < kErrorEventCount) ? kEventNames[index] : "Invalid";
}

}  // namespace visionx
#undef kEventNames
// END OF FILE: lib/ErrorManager/ErrorManager.cpp

// ================================================================================================
// FILE: lib/WiFiManager/WiFiManager.cpp
// ================================================================================================
// VisionX V1 - Module 7: WiFiManager, ESP32 implementation.
//
// Built for the ESP32 target only (ESP-IDF Wi-Fi APIs); a host build that
// includes WiFiManager.h does not compile this file. PlatformIO builds every
// source of a library once any of its headers is included.
//
// Uses only public ESP-IDF APIs (esp_wifi.h, esp_wifi_default.h, esp_netif.h,
// esp_event.h) of the IDF 4.4.7 bundled with Arduino-ESP32 2.0.17. The Arduino
// WiFi object is not used. Sequence for both modes: init (no NVS, RAM storage)
// -> set mode -> set config -> start, so the radio only ever starts with the
// requested configuration.
#if defined(ARDUINO_ARCH_ESP32)


#include <stdio.h>
#include <string.h>

#include "esp_err.h"
#include "esp_event.h"
#include "esp_netif.h"
#include "esp_wifi.h"
#include "esp_wifi_default.h"
#include "freertos/FreeRTOS.h"

namespace visionx {

constexpr size_t WiFiManager::kMaxSsidLength;
constexpr size_t WiFiManager::kMinPassphraseLength;
constexpr size_t WiFiManager::kMaxPassphraseLength;
constexpr uint32_t WiFiManager::kRetryIntervalMs;
constexpr uint32_t WiFiManager::kAttemptTimeoutMs;
constexpr uint32_t WiFiManager::kApStartTimeoutMs;
constexpr uint8_t WiFiManager::kApChannel;
constexpr uint8_t WiFiManager::kApMaxClients;
constexpr size_t WiFiManager::kMaxScanResults;
constexpr uint32_t WiFiManager::kScanTimeoutMs;

namespace {

// What the ESP-IDF event callbacks have reported for the current session.
// Written in the system event task, read by the main loop; always accessed
// under gLinkLock.
//
// Session correlation: events carry no session identifier. The default event
// loop delivers in posting order, and each successful esp_wifi_stop() of a
// started driver is assumed to post one STA_STOP or AP_STOP (unless that
// session's STOP already arrived). Before such a stop the manager reserves one
// pending STOP (reserveStopEvent(), atomic with the sessionStopSeen check).
// While pendingStops is non-zero, everything still queued belongs to an
// earlier session: START events are ignored and each STOP consumes the oldest
// reservation. The newest reservation is consumed exactly when the count
// reaches zero, which is how cancelStopReservation() knows whether its own
// reservation is still outstanding.
struct LinkRecord {
  bool staGate;             // this session's STA_START has arrived
  bool staAssociated;       // STA_CONNECTED, no later disconnect/stop
  bool staHasIp;            // STA_GOT_IP while associated, no later loss/disconnect/stop
  bool apStarted;           // this session's AP_START, no later AP_STOP
  bool apStopped;           // this session's AP stopped after it had started
  bool sessionStopSeen;     // this session's STA_STOP / AP_STOP has already arrived
  uint8_t lastReason;       // reason of the last STA_DISCONNECTED; 0 = none
  uint32_t staDisconnects;  // this session's STA_DISCONNECTED events (wraps)
  uint32_t pendingStops;    // reserved stop events not yet delivered
  bool newestReserved;      // the most recent reservation is still among them
  bool scanPending;         // startScan() started a scan; its SCAN_DONE has not arrived
  bool scanDone;            // that scan's SCAN_DONE arrived
  bool scanOk;              // ... and reported success
};

portMUX_TYPE gLinkLock = portMUX_INITIALIZER_UNLOCKED;
LinkRecord gLink = {false, false, false, false, false, false, 0, 0, 0, false, false, false, false};

// Driver scan records are copied here by takeScanResults() (main task only).
// Larger than kMaxScanResults so the strongest networks can be picked out.
const size_t kScanFetchLimit = 24;
wifi_ap_record_t gScanRecords[kScanFetchLimit];

// Main-task only (public methods are single-task): the manager holding Wi-Fi
// resources, and whether a destroyed manager left resources it could not
// release (then Wi-Fi stays blocked until reboot).
const WiFiManager* gOwner = nullptr;
bool gOrphaned = false;

LinkRecord readLink() {
  portENTER_CRITICAL(&gLinkLock);
  const LinkRecord copy = gLink;
  portEXIT_CRITICAL(&gLinkLock);
  return copy;
}

// Clears the session flags. The reservations (pendingStops, newestReserved)
// span sessions and are kept. Called only by the owning manager.
void resetLink() {
  portENTER_CRITICAL(&gLinkLock);
  gLink.staGate = false;
  gLink.staAssociated = false;
  gLink.staHasIp = false;
  gLink.apStarted = false;
  gLink.apStopped = false;
  gLink.sessionStopSeen = false;
  gLink.lastReason = 0;
  gLink.staDisconnects = 0;
  gLink.scanPending = false;
  gLink.scanDone = false;
  gLink.scanOk = false;
  portEXIT_CRITICAL(&gLinkLock);
}

// Under one lock: if this session's STOP has not arrived yet, reserve the STOP
// the coming esp_wifi_stop() will post. Returns whether a reservation was made.
bool reserveStopEvent() {
  portENTER_CRITICAL(&gLinkLock);
  const bool reserve = !gLink.sessionStopSeen;
  if (reserve) {
    ++gLink.pendingStops;
    gLink.newestReserved = true;
  }
  portEXIT_CRITICAL(&gLinkLock);
  return reserve;
}

// The stop failed: withdraw this operation's reservation if it is still
// outstanding. If a STOP already consumed it, nothing is withdrawn, so older
// sessions' reservations are never touched.
void cancelStopReservation() {
  portENTER_CRITICAL(&gLinkLock);
  if (gLink.newestReserved && gLink.pendingStops > 0) {
    --gLink.pendingStops;
    gLink.newestReserved = false;
  }
  portEXIT_CRITICAL(&gLinkLock);
}

// Event task, under gLinkLock: a STOP while reservations are outstanding
// belongs to an earlier session and consumes the oldest one.
bool consumeReservedStop() {
  if (gLink.pendingStops == 0) {
    return false;
  }
  --gLink.pendingStops;
  if (gLink.pendingStops == 0) {
    gLink.newestReserved = false;  // FIFO: the newest is consumed last
  }
  return true;
}

// Runs in the system event task: record only, no blocking calls.
void onNetworkEvent(void*, esp_event_base_t base, int32_t id, void* data) {
  portENTER_CRITICAL(&gLinkLock);
  if (base == WIFI_EVENT) {
    switch (id) {
      case WIFI_EVENT_STA_START:
        if (gLink.pendingStops == 0) {  // otherwise an earlier session's start
          gLink.staGate = true;
          gLink.staAssociated = false;
          gLink.staHasIp = false;
        }
        break;
      case WIFI_EVENT_STA_STOP:
        if (!consumeReservedStop()) {
          gLink.sessionStopSeen = true;  // this session's station stopped
        }
        gLink.staGate = false;
        gLink.staAssociated = false;
        gLink.staHasIp = false;
        break;
      case WIFI_EVENT_STA_CONNECTED:
        if (gLink.staGate) {
          gLink.staAssociated = true;
        }
        break;
      case WIFI_EVENT_STA_DISCONNECTED:
        if (gLink.staGate) {
          gLink.staAssociated = false;
          gLink.staHasIp = false;
          ++gLink.staDisconnects;
          gLink.lastReason =
              (data != nullptr) ? static_cast<const wifi_event_sta_disconnected_t*>(data)->reason : 0;
        }
        break;
      case WIFI_EVENT_SCAN_DONE:
        if (gLink.scanPending) {
          gLink.scanPending = false;
          gLink.scanDone = true;
          gLink.scanOk =
              data == nullptr || static_cast<const wifi_event_sta_scan_done_t*>(data)->status == 0;
        }
        break;
      case WIFI_EVENT_AP_START:
        if (gLink.pendingStops == 0) {
          gLink.apStarted = true;
        }
        break;
      case WIFI_EVENT_AP_STOP:
        if (!consumeReservedStop()) {
          gLink.sessionStopSeen = true;
          if (gLink.apStarted) {
            gLink.apStopped = true;  // this session's AP stopped without end()
          }
        }
        gLink.apStarted = false;
        break;
      default:
        break;
    }
  } else if (base == IP_EVENT) {
    if (id == IP_EVENT_STA_GOT_IP) {
      if (gLink.staGate && gLink.staAssociated) {
        gLink.staHasIp = true;
      }
    } else if (id == IP_EVENT_STA_LOST_IP) {
      gLink.staHasIp = false;
    }
  }
  portEXIT_CRITICAL(&gLinkLock);
}

bool isValidSsid(const char* ssid) {
  if (ssid == nullptr) {
    return false;
  }
  const size_t n = boundedLength(ssid, WiFiManager::kMaxSsidLength);
  return n >= 1 && n <= WiFiManager::kMaxSsidLength;
}

// "" is accepted only when allowOpen; otherwise 8-63 printable ASCII
// characters (the WPA2 passphrase format).
bool isValidPassphrase(const char* passphrase, bool allowOpen) {
  if (passphrase == nullptr) {
    return false;
  }
  const size_t n = boundedLength(passphrase, WiFiManager::kMaxPassphraseLength);
  if (n == 0) {
    return allowOpen;
  }
  if (n < WiFiManager::kMinPassphraseLength || n > WiFiManager::kMaxPassphraseLength) {
    return false;
  }
  for (size_t i = 0; i < n; ++i) {
    const unsigned char c = static_cast<unsigned char>(passphrase[i]);
    if (c < 0x20 || c > 0x7E) {
      return false;
    }
  }
  return true;
}

// Inputs are validated: ssidLen 1-32, passLen 0 or 8-63. The password field
// (64 bytes) stays zero-terminated; a 32-byte SSID fills its field exactly,
// as the driver's format allows.
void makeStationConfig(wifi_config_t& c, const char* ssid, size_t ssidLen, const char* pass,
                       size_t passLen) {
  memset(&c, 0, sizeof(c));
  memcpy(c.sta.ssid, ssid, ssidLen);
  memcpy(c.sta.password, pass, passLen);
  c.sta.scan_method = WIFI_ALL_CHANNEL_SCAN;
  c.sta.sort_method = WIFI_CONNECT_AP_BY_SIGNAL;
  c.sta.threshold.rssi = -127;
  // Open network only when no passphrase is given; otherwise WPA2-PSK minimum.
  c.sta.threshold.authmode = (passLen == 0) ? WIFI_AUTH_OPEN : WIFI_AUTH_WPA2_PSK;
  c.sta.pmf_cfg.capable = true;
  c.sta.pmf_cfg.required = false;
}

void makeAccessPointConfig(wifi_config_t& c, const char* ssid, size_t ssidLen, const char* pass,
                           size_t passLen) {
  memset(&c, 0, sizeof(c));
  memcpy(c.ap.ssid, ssid, ssidLen);
  c.ap.ssid_len = static_cast<uint8_t>(ssidLen);
  memcpy(c.ap.password, pass, passLen);
  c.ap.channel = WiFiManager::kApChannel;
  c.ap.authmode = WIFI_AUTH_WPA2_PSK;  // never open: passLen is 8-63
  c.ap.ssid_hidden = 0;
  c.ap.max_connection = WiFiManager::kApMaxClients;
  c.ap.beacon_interval = 100;
  c.ap.pairwise_cipher = WIFI_CIPHER_TYPE_CCMP;
  c.ap.ftm_responder = false;
}

bool readIpv4(void* netif, esp_netif_ip_info_t& info) {
  return netif != nullptr &&
         esp_netif_get_ip_info(static_cast<esp_netif_t*>(netif), &info) == ESP_OK &&
         info.ip.addr != 0;
}

void formatIpv4(const esp_netif_ip_info_t& info, char (&out)[16]) {
  if (esp_ip4addr_ntoa(&info.ip, out, sizeof(out)) == nullptr) {
    out[0] = '\0';
  }
}

// Unregisters one handler; the handle is cleared only on success, so a failed
// unregistration stays visible as an owned resource.
bool unregisterHandler(esp_event_base_t base, void*& handle) {
  if (handle == nullptr) {
    return true;
  }
  if (esp_event_handler_instance_unregister(base, ESP_EVENT_ANY_ID, handle) != ESP_OK) {
    return false;
  }
  handle = nullptr;
  return true;
}

}  // namespace

WiFiManager::WiFiManager()
    : state_(WiFiState::Stopped),
      mode_(WiFiLinkMode::Off),
      lastError_(WiFiError::None),
      lastDriverError_(0),
      driverInitialized_(false),
      radioStarted_(false),
      startConfirmed_(false),
      staNetif_(nullptr),
      apNetif_(nullptr),
      wifiEventHandler_(nullptr),
      ipEventHandler_(nullptr),
      attemptTimeKnown_(false),
      attemptOpen_(false),
      attemptBaseline_(0),
      lastAttemptMs_(0),
      reconnectAttempts_(0),
      retryStartFailures_(0),
      ssid_(),
      connectedSinceMs_(0),
      scanState_(WiFiScanState::Idle),
      scanTimeKnown_(false),
      scanStartMs_(0) {}

// Release order: radio stop -> driver de-init -> netifs -> handlers. A failed
// step stops the sequence: nothing the driver may still use is freed. The
// event handler uses only file-scope state, so a handler left registered
// never touches this object. Fail-stop: Wi-Fi stays blocked until reboot.
// An instance that owns nothing (never started, or refused with DriverInUse)
// touches no global state at all.
WiFiManager::~WiFiManager() {
  if (!ownsAnything()) {
    return;
  }
  int32_t ignored = 0;
  if (shutdownRadio(ignored) && releaseOwned()) {
    return;
  }
  gOrphaned = true;
  if (gOwner == this) {
    gOwner = nullptr;  // no pointer to a destroyed object; gOrphaned blocks others
  }
}

WiFiError WiFiManager::beginStation(const char* ssid, const char* passphrase) {
  if (!isValidSsid(ssid)) {
    return finish(WiFiError::InvalidSsid);  // only lastError changes
  }
  if (!isValidPassphrase(passphrase, true)) {
    return finish(WiFiError::InvalidPassphrase);
  }
  const size_t ssidLen = boundedLength(ssid, kMaxSsidLength);
  const size_t passLen = boundedLength(passphrase, kMaxPassphraseLength);

  WiFiError result = acquireShared();
  if (result != WiFiError::None) {
    return failStart(result);
  }
  int32_t err = 0;
  if (!shutdownRadio(err)) {  // replaces the current operation
    lastDriverError_ = err;
    return failStart(WiFiError::ShutdownFailed);
  }
  resetRetry();
  result = ensureNetif(true);
  if (result != WiFiError::None) {
    return failStart(result);
  }

  wifi_config_t config;
  makeStationConfig(config, ssid, ssidLen, passphrase, passLen);
  result = startDriver(true, &config);
  secureZero(&config, sizeof(config));  // the driver keeps its own copy
  if (result != WiFiError::None) {
    return failStart(result);
  }

  memset(ssid_, 0, sizeof(ssid_));
  memcpy(ssid_, ssid, ssidLen);  // shown in status(); the SSID is not secret
  attemptBaseline_ = readLink().staDisconnects;
  const esp_err_t connectErr = esp_wifi_connect();
  if (connectErr != ESP_OK) {
    lastDriverError_ = connectErr;
    return failStart(WiFiError::StationStartFailed);
  }
  attemptOpen_ = true;  // the first attempt; timed from the next update()
  lastDriverError_ = 0;
  state_ = WiFiState::StationConnecting;
  mode_ = WiFiLinkMode::Station;
  return finish(WiFiError::None);
}

WiFiError WiFiManager::beginAccessPoint(const char* ssid, const char* passphrase) {
  if (!isValidSsid(ssid)) {
    return finish(WiFiError::InvalidSsid);  // only lastError changes
  }
  if (!isValidPassphrase(passphrase, false)) {
    return finish(WiFiError::InvalidPassphrase);  // never an open access point
  }
  const size_t ssidLen = boundedLength(ssid, kMaxSsidLength);
  const size_t passLen = boundedLength(passphrase, kMaxPassphraseLength);

  WiFiError result = acquireShared();
  if (result != WiFiError::None) {
    return failStart(result);
  }
  int32_t err = 0;
  if (!shutdownRadio(err)) {  // replaces the current operation
    lastDriverError_ = err;
    return failStart(WiFiError::ShutdownFailed);
  }
  resetRetry();  // no station retry state in AP mode; the start timer restarts
  result = ensureNetif(false);
  if (result != WiFiError::None) {
    return failStart(result);
  }

  wifi_config_t config;
  makeAccessPointConfig(config, ssid, ssidLen, passphrase, passLen);
  result = startDriver(false, &config);  // config accepted before esp_wifi_start()
  secureZero(&config, sizeof(config));
  if (result != WiFiError::None) {
    return failStart(result);
  }

  memset(ssid_, 0, sizeof(ssid_));
  memcpy(ssid_, ssid, ssidLen);
  lastDriverError_ = 0;
  state_ = WiFiState::AccessPointStarting;  // Active once AP_START has arrived
  mode_ = WiFiLinkMode::AccessPoint;
  return finish(WiFiError::None);
}

void WiFiManager::update(uint32_t nowMs) {
  pollScan(nowMs);
  const bool apState =
      state_ == WiFiState::AccessPointStarting || state_ == WiFiState::AccessPointActive;
  const bool stationState =
      state_ == WiFiState::StationConnecting || state_ == WiFiState::StationConnected;
  if (!apState && !stationState) {
    return;
  }
  if (!attemptTimeKnown_) {
    lastAttemptMs_ = nowMs;  // the start was requested by beginStation/beginAccessPoint
    attemptTimeKnown_ = true;
  }
  const uint32_t elapsed = static_cast<uint32_t>(nowMs - lastAttemptMs_);

  if (apState) {
    const LinkRecord link = readLink();
    if (link.apStarted) {
      state_ = WiFiState::AccessPointActive;
    } else if (state_ == WiFiState::AccessPointActive || link.apStopped) {
      lastDriverError_ = 0;
      failStart(WiFiError::AccessPointStopped);  // radio shut down; state Failed
    } else if (elapsed >= kApStartTimeoutMs) {
      lastDriverError_ = 0;
      failStart(WiFiError::AccessPointStartTimeout);
    }
    return;
  }

  if (stationLinkUp()) {
    if (state_ != WiFiState::StationConnected) {
      connectedSinceMs_ = nowMs;
    }
    state_ = WiFiState::StationConnected;
    attemptOpen_ = false;
    // Once the last attempt is a full interval old, keep it exactly that old:
    // otherwise the difference grows until it wraps (after ~49.7 days
    // connected) and a later disconnect would wait instead of retrying at once.
    if (elapsed >= kRetryIntervalMs) {
      lastAttemptMs_ = nowMs - kRetryIntervalMs;
    }
    return;
  }
  state_ = WiFiState::StationConnecting;

  // An attempt has ended when the driver reported a disconnect after it began
  // (connection failure, or loss of an established connection).
  if (attemptOpen_ && readLink().staDisconnects != attemptBaseline_) {
    attemptOpen_ = false;
  }
  if (attemptOpen_) {
    if (elapsed >= kAttemptTimeoutMs) {
      // No result in time (e.g. associated but no DHCP lease): abandon it.
      // The next attempt follows after a full retry interval.
      esp_wifi_disconnect();
      attemptOpen_ = false;
      lastAttemptMs_ = nowMs;
    }
    return;
  }
  if (elapsed >= kRetryIntervalMs) {
    startAttempt(nowMs);
  }
}

WiFiError WiFiManager::end() {
  if (state_ == WiFiState::Stopped) {
    return finish(WiFiError::None);  // nothing running; radio untouched
  }
  resetRetry();
  int32_t err = 0;
  if (!shutdownRadio(err)) {
    lastDriverError_ = err;
    state_ = WiFiState::Failed;
    mode_ = radioStarted_ ? WiFiLinkMode::Unknown : WiFiLinkMode::Off;
    return finish(WiFiError::ShutdownFailed);
  }
  lastDriverError_ = 0;
  state_ = WiFiState::Stopped;
  mode_ = WiFiLinkMode::Off;
  return finish(WiFiError::None);
}

WiFiState WiFiManager::state() const {
  return state_;
}

bool WiFiManager::isConnected() const {
  return state_ == WiFiState::StationConnected;
}

bool WiFiManager::isAccessPointActive() const {
  return state_ == WiFiState::AccessPointActive;
}

WiFiStatus WiFiManager::status() const {
  WiFiStatus s;
  s.state = state_;
  s.mode = mode_;
  s.lastError = lastError_;
  s.lastDriverError = lastDriverError_;
  s.stationConnected = state_ == WiFiState::StationConnected;
  s.accessPointActive = state_ == WiFiState::AccessPointActive;
  s.resourcesHeld = ownsAnything();
  s.ipv4[0] = '\0';
  s.rssiDbm = 0;
  s.lastDisconnectReason = (mode_ == WiFiLinkMode::Station) ? readLink().lastReason : 0;
  s.reconnectAttempts = reconnectAttempts_;
  s.retryStartFailures = retryStartFailures_;
  const bool showSsid = state_ == WiFiState::StationConnecting ||
                        state_ == WiFiState::StationConnected ||
                        state_ == WiFiState::AccessPointStarting ||
                        state_ == WiFiState::AccessPointActive;
  memset(s.ssid, 0, sizeof(s.ssid));
  if (showSsid) {
    memcpy(s.ssid, ssid_, sizeof(s.ssid));
  }
  s.connectedSinceMs = (state_ == WiFiState::StationConnected) ? connectedSinceMs_ : 0;
  s.gatewayIpv4 = 0;
  s.channel = 0;

  esp_netif_ip_info_t info;
  if (state_ == WiFiState::StationConnected) {
    if (readIpv4(staNetif_, info)) {
      formatIpv4(info, s.ipv4);
      s.gatewayIpv4 = info.gw.addr;
    }
    wifi_ap_record_t ap;
    if (esp_wifi_sta_get_ap_info(&ap) == ESP_OK) {
      s.rssiDbm = ap.rssi;
      s.channel = ap.primary;
    }
  } else if (state_ == WiFiState::AccessPointActive) {
    if (readIpv4(apNetif_, info)) {
      formatIpv4(info, s.ipv4);
    }
  }
  return s;
}

WiFiError WiFiManager::finish(WiFiError result) {
  lastError_ = result;
  return result;
}

// A start or the AP failed: stop this object's radio again (if it has one)
// and report the original cause. lastDriverError_ keeps the failing step's
// code; if there was none, a failed shutdown's code is recorded. Mode Unknown
// if the radio could not be stopped. After DriverInUse this object owns no
// radio or driver, so only its own state changes.
WiFiError WiFiManager::failStart(WiFiError result) {
  resetRetry();
  int32_t shutdownError = 0;
  if (!shutdownRadio(shutdownError) && lastDriverError_ == 0) {
    lastDriverError_ = shutdownError;
  }
  state_ = WiFiState::Failed;
  mode_ = radioStarted_ ? WiFiLinkMode::Unknown : WiFiLinkMode::Off;
  return finish(result);
}

// Shared resources: the TCP/IP stack (esp_netif_init(), which the Arduino
// core also calls and which cannot be de-initialized) and the default event
// loop (created if missing, never deleted). Owned: the two event handler
// registrations, acquired as a pair: if the second fails, the first is
// unregistered again. Ownership (gOwner) is claimed before the first owned
// resource exists and given up only when this object owns nothing.
WiFiError WiFiManager::acquireShared() {
  if (gOrphaned || (gOwner != nullptr && gOwner != this)) {
    lastDriverError_ = 0;
    return WiFiError::DriverInUse;
  }
  esp_err_t err = esp_netif_init();
  if (err != ESP_OK) {
    lastDriverError_ = err;
    return WiFiError::ResourceInitFailed;
  }
  err = esp_event_loop_create_default();
  if (err != ESP_OK && err != ESP_ERR_INVALID_STATE) {  // INVALID_STATE: already exists
    lastDriverError_ = err;
    return WiFiError::ResourceInitFailed;
  }

  gOwner = this;
  const bool wifiRegisteredHere = wifiEventHandler_ == nullptr;
  if (wifiEventHandler_ == nullptr) {
    esp_event_handler_instance_t handle = nullptr;
    err = esp_event_handler_instance_register(WIFI_EVENT, ESP_EVENT_ANY_ID, &onNetworkEvent,
                                              nullptr, &handle);
    if (err != ESP_OK) {
      lastDriverError_ = err;
      releaseOwnershipIfIdle();
      return WiFiError::ResourceInitFailed;
    }
    wifiEventHandler_ = handle;
  }
  if (ipEventHandler_ == nullptr) {
    esp_event_handler_instance_t handle = nullptr;
    err = esp_event_handler_instance_register(IP_EVENT, ESP_EVENT_ANY_ID, &onNetworkEvent,
                                              nullptr, &handle);
    if (err != ESP_OK) {
      lastDriverError_ = err;  // the original error, even if the rollback fails
      if (wifiRegisteredHere) {
        unregisterHandler(WIFI_EVENT, wifiEventHandler_);  // on failure the handle stays owned
      }
      releaseOwnershipIfIdle();
      return WiFiError::ResourceInitFailed;
    }
    ipEventHandler_ = handle;
  }
  return WiFiError::None;
}

// Creates the default station or AP netif once: the steps of
// esp_netif_create_default_wifi_sta/ap() (which abort on failure), with
// error returns. IDF 4.4.7 (bundled library, disassembled): attaching first
// records the netif in wifi_default's internal table, then creates the
// driver glue, then esp_netif_attach() stores the glue in the netif before
// its post-attach step. esp_netif_destroy_default_wifi() reverses all of it
// (clears the table entry, unregisters the default handlers when no Wi-Fi
// netif is left, frees the glue, destroys the netif), so every failure after
// esp_netif_new() uses it; esp_netif_destroy() alone would leave a dangling
// table entry.
WiFiError WiFiManager::ensureNetif(bool station) {
  void*& slot = station ? staNetif_ : apNetif_;
  if (slot != nullptr) {
    return WiFiError::None;
  }
  const esp_netif_inherent_config_t* base =
      station ? ESP_NETIF_BASE_DEFAULT_WIFI_STA : ESP_NETIF_BASE_DEFAULT_WIFI_AP;
  if (esp_netif_get_handle_from_ifkey(base->if_key) != nullptr) {
    lastDriverError_ = 0;
    return WiFiError::DriverInUse;
  }
  esp_netif_config_t config;
  config.base = base;
  config.driver = nullptr;
  config.stack = station ? ESP_NETIF_NETSTACK_DEFAULT_WIFI_STA : ESP_NETIF_NETSTACK_DEFAULT_WIFI_AP;
  esp_netif_t* netif = esp_netif_new(&config);
  if (netif == nullptr) {
    lastDriverError_ = ESP_FAIL;
    return WiFiError::ResourceInitFailed;  // nothing attached yet
  }
  esp_err_t err = station ? esp_netif_attach_wifi_station(netif) : esp_netif_attach_wifi_ap(netif);
  if (err == ESP_OK) {
    err = station ? esp_wifi_set_default_wifi_sta_handlers()
                  : esp_wifi_set_default_wifi_ap_handlers();
  }
  if (err != ESP_OK) {
    esp_netif_destroy_default_wifi(netif);  // table entry, glue, handlers, netif
    lastDriverError_ = err;
    return WiFiError::ResourceInitFailed;
  }
  slot = netif;
  return WiFiError::None;
}

// Driver init (refused if another component already initialized it), RAM
// storage, mode, configuration, then start.
WiFiError WiFiManager::startDriver(bool station, void* config) {
  esp_err_t err;
  if (!driverInitialized_) {
    wifi_mode_t current;
    if (esp_wifi_get_mode(&current) != ESP_ERR_WIFI_NOT_INIT) {
      lastDriverError_ = 0;
      return WiFiError::DriverInUse;  // initialized by other code
    }
    wifi_init_config_t init = WIFI_INIT_CONFIG_DEFAULT();
    init.nvs_enable = 0;  // the driver neither loads nor saves Wi-Fi config in NVS
    err = esp_wifi_init(&init);
    if (err != ESP_OK) {
      lastDriverError_ = err;
      return WiFiError::RadioStartFailed;
    }
    driverInitialized_ = true;
  }
  err = esp_wifi_set_storage(WIFI_STORAGE_RAM);
  if (err != ESP_OK) {
    lastDriverError_ = err;
    return WiFiError::RadioStartFailed;
  }
  err = esp_wifi_set_mode(station ? WIFI_MODE_STA : WIFI_MODE_AP);
  if (err != ESP_OK) {
    lastDriverError_ = err;
    return WiFiError::RadioStartFailed;
  }
  err = esp_wifi_set_config(station ? WIFI_IF_STA : WIFI_IF_AP, static_cast<wifi_config_t*>(config));
  if (err != ESP_OK) {
    lastDriverError_ = err;
    return WiFiError::ConfigRejected;  // the radio was never started
  }
  resetLink();  // from here on only this session's events count
  radioStarted_ = true;  // set first, so a failed start is still stopped on clean-up
  startConfirmed_ = false;
  err = esp_wifi_start();
  if (err != ESP_OK) {
    lastDriverError_ = err;
    return WiFiError::RadioStartFailed;
  }
  startConfirmed_ = true;
  return WiFiError::None;
}

// Stops the radio and de-initializes the driver, if this object started them.
// Returns false (driverError set) if either step failed; the flags then still
// show what remains (radioStarted_: may be on; driverInitialized_: stopped
// but initialized), so the next call retries exactly that.
// Owns no radio or driver: returns true without touching anything, in
// particular not the shared event record, which may belong to another
// manager's session.
bool WiFiManager::shutdownRadio(int32_t& driverError) {
  driverError = 0;
  if (!radioStarted_ && !driverInitialized_) {
    return true;
  }
  if (radioStarted_) {
    // A confirmed start whose STOP has not arrived yet means this stop posts
    // one; reserve it before the call (atomically with the check), because the
    // event task may deliver it before the call returns.
    const bool reserved = startConfirmed_ && reserveStopEvent();
    const esp_err_t err = esp_wifi_stop();
    if (err != ESP_OK) {
      // Not stopped by this call (failure), or no driver to stop
      // (ESP_ERR_WIFI_NOT_INIT): either way no STOP event follows, so withdraw
      // this call's reservation if it is still outstanding.
      if (reserved) {
        cancelStopReservation();
      }
      if (err != ESP_ERR_WIFI_NOT_INIT) {
        driverError = err;
        return false;  // the radio may still be on
      }
      // No driver: nothing can be transmitting; treated as already stopped.
    }
    radioStarted_ = false;
    startConfirmed_ = false;
  }
  if (driverInitialized_) {
    // Radio stopped: overwrite the station credentials held by the driver
    // (best effort). The AP config is not overwritten: an empty AP config is
    // an open one, and it is freed with the driver anyway.
    wifi_mode_t current;
    if (esp_wifi_get_mode(&current) == ESP_OK && (current & WIFI_MODE_STA) != 0) {
      wifi_config_t empty;
      memset(&empty, 0, sizeof(empty));
      esp_wifi_set_config(WIFI_IF_STA, &empty);
    }
    const esp_err_t err = esp_wifi_deinit();
    if (err != ESP_OK && err != ESP_ERR_WIFI_NOT_INIT) {
      driverError = err;
      return false;  // radio stopped, driver still initialized
    }
    driverInitialized_ = false;
  }
  resetLink();  // this object's own session has ended
  scanState_ = WiFiScanState::Idle;  // a stopped radio has no scan
  scanTimeKnown_ = false;
  return true;
}

// Destructor only, after a successful shutdown (driver de-initialized):
// netifs, then handlers, then ownership. Returns false if a handler could not
// be unregistered (its handle is kept).
bool WiFiManager::releaseOwned() {
  if (staNetif_ != nullptr) {
    esp_netif_destroy_default_wifi(staNetif_);
    staNetif_ = nullptr;
  }
  if (apNetif_ != nullptr) {
    esp_netif_destroy_default_wifi(apNetif_);
    apNetif_ = nullptr;
  }
  const bool wifiOk = unregisterHandler(WIFI_EVENT, wifiEventHandler_);
  const bool ipOk = unregisterHandler(IP_EVENT, ipEventHandler_);
  releaseOwnershipIfIdle();
  return wifiOk && ipOk;
}

bool WiFiManager::ownsAnything() const {
  return driverInitialized_ || radioStarted_ || staNetif_ != nullptr || apNetif_ != nullptr ||
         wifiEventHandler_ != nullptr || ipEventHandler_ != nullptr;
}

void WiFiManager::releaseOwnershipIfIdle() {
  if (gOwner == this && !ownsAnything()) {
    gOwner = nullptr;
  }
}

void WiFiManager::resetRetry() {
  attemptTimeKnown_ = false;
  attemptOpen_ = false;
  attemptBaseline_ = 0;
  lastAttemptMs_ = 0;
  reconnectAttempts_ = 0;
  retryStartFailures_ = 0;
}

// One connect request. The timestamp and the disconnect baseline are taken
// before the call, so its outcome is attributed to this attempt and a
// rejected request also waits a full interval.
void WiFiManager::startAttempt(uint32_t nowMs) {
  saturatingIncrement(reconnectAttempts_);
  lastAttemptMs_ = nowMs;
  attemptBaseline_ = readLink().staDisconnects;
  if (esp_wifi_connect() == ESP_OK) {
    attemptOpen_ = true;
  } else {
    attemptOpen_ = false;
    saturatingIncrement(retryStartFailures_);
  }
}

// StationConnected: this session's events report association and an IPv4
// lease, AND the driver confirms the association now, AND the station netif
// holds a non-zero IPv4 address now. Event flags alone could be stale or
// still in flight; the synchronous queries alone could lag a disconnect.
bool WiFiManager::stationLinkUp() const {
  const LinkRecord link = readLink();
  if (!link.staGate || !link.staAssociated || !link.staHasIp) {
    return false;
  }
  wifi_ap_record_t ap;
  if (esp_wifi_sta_get_ap_info(&ap) != ESP_OK) {
    return false;
  }
  esp_netif_ip_info_t info;
  return readIpv4(staNetif_, info);
}

// Station started without a connection request, so the radio can scan.
WiFiError WiFiManager::startIdleStation() {
  WiFiError result = acquireShared();
  if (result != WiFiError::None) {
    return failStart(result);
  }
  int32_t err = 0;
  if (!shutdownRadio(err)) {
    lastDriverError_ = err;
    return failStart(WiFiError::ShutdownFailed);
  }
  resetRetry();
  result = ensureNetif(true);
  if (result != WiFiError::None) {
    return failStart(result);
  }
  wifi_config_t config;
  memset(&config, 0, sizeof(config));  // no SSID: the station never associates
  result = startDriver(true, &config);
  if (result != WiFiError::None) {
    return failStart(result);
  }
  lastDriverError_ = 0;
  memset(ssid_, 0, sizeof(ssid_));
  state_ = WiFiState::StationIdle;
  mode_ = WiFiLinkMode::Station;
  return WiFiError::None;
}

WiFiError WiFiManager::startScan() {
  if (scanState_ == WiFiScanState::Running) {
    return WiFiError::ScanFailed;
  }
  switch (state_) {
    case WiFiState::AccessPointStarting:
    case WiFiState::AccessPointActive:
      return WiFiError::ScanFailed;  // AP-only mode: the station interface is not running
    case WiFiState::Stopped:
    case WiFiState::Failed: {
      const WiFiError started = startIdleStation();
      if (started != WiFiError::None) {
        return started;
      }
      break;
    }
    case WiFiState::StationConnecting:
      // The driver cannot scan while it is still joining: abandon the attempt.
      esp_wifi_disconnect();
      attemptOpen_ = false;
      state_ = WiFiState::StationIdle;
      break;
    case WiFiState::StationIdle:
    case WiFiState::StationConnected:
      break;
  }

  portENTER_CRITICAL(&gLinkLock);
  gLink.scanPending = true;
  gLink.scanDone = false;
  gLink.scanOk = false;
  portEXIT_CRITICAL(&gLinkLock);

  wifi_scan_config_t scan;
  memset(&scan, 0, sizeof(scan));  // all channels, any SSID/BSSID
  scan.show_hidden = false;
  scan.scan_type = WIFI_SCAN_TYPE_ACTIVE;
  scan.scan_time.active.min = 60;   // ms per channel
  scan.scan_time.active.max = 150;
  if (esp_wifi_scan_start(&scan, false) != ESP_OK) {
    portENTER_CRITICAL(&gLinkLock);
    gLink.scanPending = false;
    portEXIT_CRITICAL(&gLinkLock);
    return WiFiError::ScanFailed;
  }
  scanState_ = WiFiScanState::Running;
  scanTimeKnown_ = false;  // timed from the next update()
  return WiFiError::None;
}

WiFiScanState WiFiManager::scanState() const {
  return scanState_;
}

size_t WiFiManager::takeScanResults(WiFiScanResult* out, size_t capacity) {
  if (scanState_ == WiFiScanState::Failed) {
    scanState_ = WiFiScanState::Idle;
    return 0;
  }
  if (scanState_ != WiFiScanState::Done) {
    return 0;
  }
  uint16_t fetched = static_cast<uint16_t>(kScanFetchLimit);
  if (esp_wifi_scan_get_ap_records(&fetched, gScanRecords) != ESP_OK) {
    fetched = 0;  // also frees the driver's list
  }
  scanState_ = WiFiScanState::Idle;
  portENTER_CRITICAL(&gLinkLock);
  gLink.scanDone = false;
  portEXIT_CRITICAL(&gLinkLock);

  // Strongest first (insertion sort over at most kScanFetchLimit records).
  for (uint16_t i = 1; i < fetched; ++i) {
    const wifi_ap_record_t key = gScanRecords[i];
    int j = static_cast<int>(i) - 1;
    while (j >= 0 && gScanRecords[j].rssi < key.rssi) {
      gScanRecords[j + 1] = gScanRecords[j];
      --j;
    }
    gScanRecords[j + 1] = key;
  }

  size_t limit = (capacity < kMaxScanResults) ? capacity : kMaxScanResults;
  if (out == nullptr) {
    limit = 0;
  }
  size_t n = 0;
  for (uint16_t i = 0; i < fetched && n < limit; ++i) {
    const wifi_ap_record_t& r = gScanRecords[i];
    WiFiScanResult& o = out[n];
    memset(o.ssid, 0, sizeof(o.ssid));
    memcpy(o.ssid, r.ssid, sizeof(o.ssid) - 1);  // r.ssid is 33 bytes, NUL-terminated
    o.rssi = r.rssi;
    o.channel = r.primary;
    o.secured = r.authmode != WIFI_AUTH_OPEN;
    ++n;
  }
  return n;
}

void WiFiManager::pollScan(uint32_t nowMs) {
  if (scanState_ != WiFiScanState::Running) {
    return;
  }
  if (!scanTimeKnown_) {
    scanStartMs_ = nowMs;
    scanTimeKnown_ = true;
  }
  const LinkRecord link = readLink();
  if (link.scanDone) {
    scanState_ = link.scanOk ? WiFiScanState::Done : WiFiScanState::Failed;
    return;
  }
  if (static_cast<uint32_t>(nowMs - scanStartMs_) >= kScanTimeoutMs) {
    cancelScan();
    scanState_ = WiFiScanState::Failed;
  }
}

void WiFiManager::cancelScan() {
  esp_wifi_scan_stop();
  portENTER_CRITICAL(&gLinkLock);
  gLink.scanPending = false;
  gLink.scanDone = false;
  portEXIT_CRITICAL(&gLinkLock);
}

}  // namespace visionx

#endif  // ARDUINO_ARCH_ESP32
// END OF FILE: lib/WiFiManager/WiFiManager.cpp

// ================================================================================================
// FILE: lib/NetworkStore/NetworkStore.cpp
// ================================================================================================
// VisionX V1 - Module 16: NetworkStore. Pure C++11.

#include <string.h>

namespace visionx {

constexpr size_t NetworkStore::kMaxNetworks;
constexpr size_t NetworkStore::kMaxSsidLength;
constexpr size_t NetworkStore::kMinPassphraseLength;
constexpr size_t NetworkStore::kMaxPassphraseLength;

namespace {

const uint32_t kStoreMagic = 0x56584E57u;  // "VXNW"
const uint16_t kStoreVersion = 1;

// The stored image of the table. Fixed layout (all fields naturally aligned).
struct StoredRecord {
  uint8_t used;
  uint8_t phoneHotspot;
  uint16_t successes;
  uint32_t lastSuccessOrder;
  char ssid[NetworkStore::kMaxSsidLength + 1];
  char passphrase[NetworkStore::kMaxPassphraseLength + 1];
  uint8_t reserved[2];
};

struct StoredTable {
  uint32_t magic;
  uint16_t version;
  uint16_t recordCount;
  uint32_t successCounter;
  StoredRecord records[NetworkStore::kMaxNetworks];
  uint32_t checksum;  // FNV-1a over every byte before this field
};

uint32_t fnv1a(const void* data, size_t length) {
  const uint8_t* p = static_cast<const uint8_t*>(data);
  uint32_t h = 2166136261u;
  for (size_t i = 0; i < length; ++i) {
    h ^= p[i];
    h *= 16777619u;
  }
  return h;
}

uint32_t tableChecksum(const StoredTable& t) {
  return fnv1a(&t, offsetof(StoredTable, checksum));
}

// The stored strings must be terminated within their fields.
bool terminated(const char* s, size_t fieldSize) {
  return memchr(s, '\0', fieldSize) != nullptr;
}

}  // namespace

NetworkStore::NetworkStore(INetworkPersistence* persistence)
    : persistence_(persistence), loaded_(false), successCounter_(0), revision_(0) {
  memset(records_, 0, sizeof(records_));
}

NetworkStore::~NetworkStore() {
  secureZero(records_, sizeof(records_));
}

bool NetworkStore::isValidSsid(const char* ssid) {
  if (ssid == nullptr) {
    return false;
  }
  const size_t n = boundedLength(ssid, kMaxSsidLength);
  if (n == 0 || n > kMaxSsidLength) {
    return false;
  }
  for (size_t i = 0; i < n; ++i) {
    const unsigned char c = static_cast<unsigned char>(ssid[i]);
    if (c < 0x20 || c == 0x7F) {
      return false;
    }
  }
  return true;
}

bool NetworkStore::isValidPassphrase(const char* passphrase) {
  if (passphrase == nullptr) {
    return false;
  }
  const size_t n = boundedLength(passphrase, kMaxPassphraseLength);
  if (n == 0) {
    return true;  // open network
  }
  if (n < kMinPassphraseLength || n > kMaxPassphraseLength) {
    return false;
  }
  for (size_t i = 0; i < n; ++i) {
    const unsigned char c = static_cast<unsigned char>(passphrase[i]);
    if (c < 0x20 || c > 0x7E) {
      return false;
    }
  }
  return true;
}

NetworkStoreResult NetworkStore::begin() {
  secureZero(records_, sizeof(records_));
  successCounter_ = 0;
  loaded_ = true;
  ++revision_;
  if (persistence_ == nullptr) {
    return NetworkStoreResult::Ok;
  }

  StoredTable t;
  const bool read = persistence_->load(&t, sizeof(t));
  const bool valid = read && t.magic == kStoreMagic && t.version == kStoreVersion &&
                     t.recordCount == kMaxNetworks && t.checksum == tableChecksum(t);
  if (valid) {
    successCounter_ = t.successCounter;
    for (size_t i = 0; i < kMaxNetworks; ++i) {
      const StoredRecord& s = t.records[i];
      if (s.used != 1 || !terminated(s.ssid, sizeof(s.ssid)) ||
          !terminated(s.passphrase, sizeof(s.passphrase)) || !isValidSsid(s.ssid) ||
          !isValidPassphrase(s.passphrase)) {
        continue;  // an unusable record is dropped, the others are kept
      }
      Record& r = records_[i];
      r.used = 1;
      r.phoneHotspot = s.phoneHotspot != 0 ? 1 : 0;
      r.successes = s.successes;
      r.lastSuccessOrder = s.lastSuccessOrder;
      memcpy(r.ssid, s.ssid, sizeof(r.ssid));
      memcpy(r.passphrase, s.passphrase, sizeof(r.passphrase));
    }
  }
  secureZero(&t, sizeof(t));
  return NetworkStoreResult::Ok;
}

bool NetworkStore::loaded() const {
  return loaded_;
}

NetworkStoreResult NetworkStore::add(const char* ssid, const char* passphrase, bool phoneHotspot,
                                     uint8_t* slotOut) {
  if (!loaded_) {
    return NetworkStoreResult::NotLoaded;
  }
  if (!isValidSsid(ssid)) {
    return NetworkStoreResult::InvalidSsid;
  }
  if (!isValidPassphrase(passphrase)) {
    return NetworkStoreResult::InvalidPassphrase;
  }
  int slot = findSsid(ssid);
  if (slot < 0) {
    for (size_t i = 0; i < kMaxNetworks; ++i) {
      if (records_[i].used == 0) {
        slot = static_cast<int>(i);
        break;
      }
    }
    if (slot < 0) {
      return NetworkStoreResult::Full;
    }
    Record& fresh = records_[slot];
    wipeRecord(fresh);
    fresh.used = 1;
    memcpy(fresh.ssid, ssid, boundedLength(ssid, kMaxSsidLength));
  }
  Record& r = records_[slot];
  secureZero(r.passphrase, sizeof(r.passphrase));
  memcpy(r.passphrase, passphrase, boundedLength(passphrase, kMaxPassphraseLength));
  r.phoneHotspot = phoneHotspot ? 1 : 0;
  ++revision_;
  if (slotOut != nullptr) {
    *slotOut = static_cast<uint8_t>(slot);
  }
  return persist();
}

NetworkStoreResult NetworkStore::remove(uint8_t slot) {
  if (!loaded_) {
    return NetworkStoreResult::NotLoaded;
  }
  if (slot >= kMaxNetworks || records_[slot].used == 0) {
    return NetworkStoreResult::InvalidSlot;
  }
  wipeRecord(records_[slot]);
  ++revision_;
  return persist();
}

NetworkStoreResult NetworkStore::setPhoneHotspot(uint8_t slot, bool phoneHotspot) {
  if (!loaded_) {
    return NetworkStoreResult::NotLoaded;
  }
  if (slot >= kMaxNetworks || records_[slot].used == 0) {
    return NetworkStoreResult::InvalidSlot;
  }
  records_[slot].phoneHotspot = phoneHotspot ? 1 : 0;
  ++revision_;
  return persist();
}

NetworkStoreResult NetworkStore::clearAll() {
  if (!loaded_) {
    return NetworkStoreResult::NotLoaded;
  }
  for (size_t i = 0; i < kMaxNetworks; ++i) {
    wipeRecord(records_[i]);
  }
  successCounter_ = 0;
  ++revision_;
  return persist();
}

NetworkStoreResult NetworkStore::recordSuccess(uint8_t slot) {
  if (!loaded_) {
    return NetworkStoreResult::NotLoaded;
  }
  if (slot >= kMaxNetworks || records_[slot].used == 0) {
    return NetworkStoreResult::InvalidSlot;
  }
  if (successCounter_ != UINT32_MAX) {
    ++successCounter_;
  }
  Record& r = records_[slot];
  r.lastSuccessOrder = successCounter_;
  if (r.successes != UINT16_MAX) {
    ++r.successes;
  }
  return persist();
}

size_t NetworkStore::count() const {
  size_t n = 0;
  for (size_t i = 0; i < kMaxNetworks; ++i) {
    n += records_[i].used != 0 ? 1 : 0;
  }
  return n;
}

bool NetworkStore::get(uint8_t slot, SavedNetwork& out) const {
  if (slot >= kMaxNetworks || records_[slot].used == 0) {
    return false;
  }
  const Record& r = records_[slot];
  out.slot = slot;
  memcpy(out.ssid, r.ssid, sizeof(out.ssid));
  out.phoneHotspot = r.phoneHotspot != 0;
  out.open = r.passphrase[0] == '\0';
  out.lastSuccessOrder = r.lastSuccessOrder;
  out.successes = r.successes;
  return true;
}

int NetworkStore::findSsid(const char* ssid) const {
  if (ssid == nullptr) {
    return -1;
  }
  for (size_t i = 0; i < kMaxNetworks; ++i) {
    if (records_[i].used != 0 && strncmp(records_[i].ssid, ssid, sizeof(records_[i].ssid)) == 0) {
      return static_cast<int>(i);
    }
  }
  return -1;
}

bool NetworkStore::isPhoneHotspot(uint8_t slot) const {
  return slot < kMaxNetworks && records_[slot].used != 0 && records_[slot].phoneHotspot != 0;
}

int NetworkStore::mostRecentSuccess() const {
  int best = -1;
  uint32_t bestOrder = 0;
  for (size_t i = 0; i < kMaxNetworks; ++i) {
    if (records_[i].used != 0 && records_[i].lastSuccessOrder > bestOrder) {
      bestOrder = records_[i].lastSuccessOrder;
      best = static_cast<int>(i);
    }
  }
  return best;
}

bool NetworkStore::copyPassphrase(uint8_t slot, char (&out)[kMaxPassphraseLength + 1]) const {
  if (slot >= kMaxNetworks || records_[slot].used == 0) {
    return false;
  }
  memcpy(out, records_[slot].passphrase, sizeof(out));
  return true;
}

uint32_t NetworkStore::revision() const {
  return revision_;
}

NetworkStoreResult NetworkStore::persist() {
  if (persistence_ == nullptr) {
    return NetworkStoreResult::PersistFailed;
  }
  StoredTable t;
  memset(&t, 0, sizeof(t));
  t.magic = kStoreMagic;
  t.version = kStoreVersion;
  t.recordCount = kMaxNetworks;
  t.successCounter = successCounter_;
  for (size_t i = 0; i < kMaxNetworks; ++i) {
    const Record& r = records_[i];
    StoredRecord& s = t.records[i];
    if (r.used == 0) {
      continue;
    }
    s.used = 1;
    s.phoneHotspot = r.phoneHotspot;
    s.successes = r.successes;
    s.lastSuccessOrder = r.lastSuccessOrder;
    memcpy(s.ssid, r.ssid, sizeof(s.ssid));
    memcpy(s.passphrase, r.passphrase, sizeof(s.passphrase));
  }
  t.checksum = tableChecksum(t);
  const bool ok = persistence_->save(&t, sizeof(t));
  secureZero(&t, sizeof(t));
  return ok ? NetworkStoreResult::Ok : NetworkStoreResult::PersistFailed;
}

void NetworkStore::wipeRecord(Record& r) {
  secureZero(&r, sizeof(r));
}

}  // namespace visionx
// END OF FILE: lib/NetworkStore/NetworkStore.cpp

// ================================================================================================
// FILE: lib/NetworkStore/PreferencesNetworkPersistence.cpp
// ================================================================================================
// VisionX V1 - Module 16: NVS storage for NetworkStore, ESP32 implementation.
//
// Built for the ESP32 target only, so that host tests of NetworkStore do not
// compile Arduino code (PlatformIO builds every source of a library once any
// of its headers is included).
#if defined(ARDUINO_ARCH_ESP32)


#include <Preferences.h>

namespace visionx {

namespace {
const char kNamespace[] = "vx_net";
const char kKey[] = "table";
}  // namespace

bool PreferencesNetworkPersistence::load(void* blob, size_t size) {
  Preferences prefs;
  // Read-only begin() fails when the namespace does not exist yet (first boot).
  if (!prefs.begin(kNamespace, true)) {
    return false;
  }
  const bool ok = prefs.getBytesLength(kKey) == size && prefs.getBytes(kKey, blob, size) == size;
  prefs.end();
  return ok;
}

bool PreferencesNetworkPersistence::save(const void* blob, size_t size) {
  Preferences prefs;
  if (!prefs.begin(kNamespace, false)) {
    return false;
  }
  const bool ok = prefs.putBytes(kKey, blob, size) == size;
  prefs.end();
  return ok;
}

}  // namespace visionx

#endif  // ARDUINO_ARCH_ESP32
// END OF FILE: lib/NetworkStore/PreferencesNetworkPersistence.cpp

// ================================================================================================
// FILE: lib/NetworkPolicy/NetworkPolicy.cpp
// ================================================================================================
#define noAction NetworkPolicy_noAction
// VisionX V1 - Module 17: NetworkPolicy. Pure C++11, no radio access.

#include <string.h>

namespace visionx {

constexpr size_t NetworkPolicy::kMaxCandidates;
constexpr uint32_t NetworkPolicy::kConnectTimeoutMs;
constexpr uint32_t NetworkPolicy::kScanTimeoutMs;
constexpr uint32_t NetworkPolicy::kMinScanIntervalMs;
constexpr uint32_t NetworkPolicy::kLostGraceMs;
constexpr uint32_t NetworkPolicy::kEvaluateIntervalMs;
constexpr uint32_t NetworkPolicy::kMaxEvaluateIntervalMs;
constexpr uint32_t NetworkPolicy::kSwitchCooldownMs;
constexpr uint32_t NetworkPolicy::kFailureForgetMs;
constexpr uint32_t NetworkPolicy::kMinDwellMs;
constexpr int8_t NetworkPolicy::kMinUsableRssi;
constexpr int8_t NetworkPolicy::kPoorRssi;
constexpr int8_t NetworkPolicy::kPhoneMinRssi;
constexpr uint8_t NetworkPolicy::kPoorLossPercent;
constexpr int16_t NetworkPolicy::kSwitchScoreMargin;
constexpr int8_t NetworkPolicy::kSwitchRssiMargin;

namespace {

const uint32_t kBackoffMs[] = {5000, 15000, 30000, 60000, 120000, 300000};
const uint8_t kBackoffSteps = sizeof(kBackoffMs) / sizeof(kBackoffMs[0]);

uint32_t since(uint32_t from, uint32_t now) {
  return static_cast<uint32_t>(now - from);
}

NetworkAction noAction() {
  NetworkAction a;
  a.type = NetworkActionType::None;
  a.slot = 0;
  a.event = NetworkEventType::None;
  a.eventSlot = 0;
  return a;
}

bool slotSaved(const NetworkStore& store, int slot) {
  SavedNetwork n;
  return slot >= 0 && store.get(static_cast<uint8_t>(slot), n);
}

int16_t candidateScore(const SavedNetwork& saved, int8_t rssi, NetworkMode mode, int recentSlot,
                       const uint8_t* failures, const NetworkQuality* quality) {
  int score = static_cast<int>(rssi) + 100;  // -100 dBm -> 0, -30 dBm -> 70
  if (score < 0) {
    score = 0;
  }
  if (mode == NetworkMode::PhonePriority && saved.phoneHotspot) {
    score += 100;
  }
  if (static_cast<int>(saved.slot) == recentSlot) {
    score += 10;  // most recently successful network
  }
  score += (saved.successes < 10) ? saved.successes : 10;
  if (failures != nullptr) {
    const uint8_t f = failures[saved.slot];
    score -= 15 * ((f < 3) ? f : 3);
  }
  if (quality != nullptr && quality[saved.slot].known) {
    score -= quality[saved.slot].lossPercent / 2;
    if (quality[saved.slot].latencyMs > 400) {
      score -= 10;
    } else if (quality[saved.slot].latencyMs > 150) {
      score -= 5;
    }
  }
  return static_cast<int16_t>(score);
}

// Keeps out[0..n) sorted by score (best first), one entry per slot.
void insertCandidate(NetworkCandidate* out, size_t capacity, size_t& n,
                     const NetworkCandidate& c) {
  for (size_t i = 0; i < n; ++i) {
    if (out[i].slot == c.slot) {
      if (out[i].score >= c.score) {
        return;  // the stronger duplicate is already listed
      }
      for (size_t j = i; j + 1 < n; ++j) {
        out[j] = out[j + 1];
      }
      --n;
      break;
    }
  }
  size_t pos = n;
  while (pos > 0 && out[pos - 1].score < c.score) {
    --pos;
  }
  if (pos >= capacity) {
    return;
  }
  const size_t last = (n < capacity) ? n : capacity - 1;
  for (size_t i = last; i > pos; --i) {
    out[i] = out[i - 1];
  }
  out[pos] = c;
  if (n < capacity) {
    ++n;
  }
}

}  // namespace

NetworkPolicy::NetworkPolicy()
    : state_(NetworkPolicyState::NoNetworks),
      mode_(NetworkMode::Automatic),
      manualSlot_(-1),
      currentSlot_(-1),
      knownRevision_(0),
      revisionKnown_(false),
      replanRequested_(false),
      scanInFlight_(false),
      scanResultsReady_(false),
      evaluating_(false),
      scanStartMs_(0),
      scannedOnce_(false),
      lastScanMs_(0),
      candidateCount_(0),
      nextCandidate_(0),
      connectStartMs_(0),
      connectedSinceMs_(0),
      lostValid_(false),
      lostSinceMs_(0),
      lastEvaluateMs_(0),
      evaluateIntervalMs_(kEvaluateIntervalMs),
      evaluatingPeriodic_(false),
      switching_(false),
      hasSwitched_(false),
      lastSwitchMs_(0),
      waitUntilMs_(0),
      backoffIndex_(0),
      reconnectCount_(0),
      scanCount_(0),
      connectAttempts_(0) {
  memset(candidates_, 0, sizeof(candidates_));
  memset(failures_, 0, sizeof(failures_));
  memset(lastFailureMs_, 0, sizeof(lastFailureMs_));
  memset(quality_, 0, sizeof(quality_));
}

bool NetworkPolicy::setMode(NetworkMode mode, int slot) {
  if (static_cast<uint8_t>(mode) >= kNetworkModeCount) {
    return false;
  }
  if (mode == NetworkMode::Manual &&
      (slot < 0 || slot >= static_cast<int>(NetworkStore::kMaxNetworks))) {
    return false;
  }
  mode_ = mode;
  manualSlot_ = (mode == NetworkMode::Manual) ? static_cast<int8_t>(slot) : -1;
  replanRequested_ = true;
  evaluateIntervalMs_ = kEvaluateIntervalMs;
  return true;
}

NetworkMode NetworkPolicy::mode() const {
  return mode_;
}

int NetworkPolicy::manualSlot() const {
  return manualSlot_;
}

void NetworkPolicy::requestScan() {
  replanRequested_ = true;
}

void NetworkPolicy::restart(uint32_t nowMs) {
  state_ = NetworkPolicyState::Waiting;
  waitUntilMs_ = nowMs;
  currentSlot_ = -1;
  lostValid_ = false;
  scanInFlight_ = false;
  scanResultsReady_ = false;
  evaluating_ = false;
  switching_ = false;
  replanRequested_ = true;
  backoffIndex_ = 0;
}

void NetworkPolicy::onScanResults(const NetworkStore& store, const NetworkScanEntry* entries,
                                  size_t count) {
  if (!scanInFlight_) {
    return;  // not a scan this policy asked for
  }
  scanInFlight_ = false;
  candidateCount_ = static_cast<uint8_t>(rank(store, mode_, manualSlot_, entries, count, failures_,
                                              quality_, candidates_, kMaxCandidates));
  scanResultsReady_ = true;
}

void NetworkPolicy::onScanFailed() {
  if (!scanInFlight_) {
    return;
  }
  scanInFlight_ = false;
  candidateCount_ = 0;
  scanResultsReady_ = true;
}

void NetworkPolicy::onQuality(const NetworkQuality& quality) {
  if (state_ != NetworkPolicyState::Connected || currentSlot_ < 0 || !quality.known) {
    return;
  }
  NetworkQuality& q = quality_[currentSlot_];
  if (!q.known) {
    q = quality;
    return;
  }
  // Exponential smoothing: the new probe counts 1/4.
  q.latencyMs = static_cast<uint16_t>((3u * q.latencyMs + quality.latencyMs + 2u) / 4u);
  q.lossPercent = static_cast<uint8_t>((3u * q.lossPercent + quality.lossPercent + 2u) / 4u);
}

NetworkQuality NetworkPolicy::quality(uint8_t slot) const {
  if (slot < NetworkStore::kMaxNetworks) {
    return quality_[slot];
  }
  NetworkQuality none;
  none.known = false;
  none.latencyMs = 0;
  none.lossPercent = 0;
  return none;
}

size_t NetworkPolicy::rank(const NetworkStore& store, NetworkMode mode, int manualSlot,
                           const NetworkScanEntry* entries, size_t count, const uint8_t* failures,
                           const NetworkQuality* quality, NetworkCandidate* out,
                           size_t capacity) {
  if (entries == nullptr || out == nullptr || capacity == 0) {
    return 0;
  }
  const int recent = store.mostRecentSuccess();
  size_t n = 0;
  for (size_t i = 0; i < count; ++i) {
    const NetworkScanEntry& e = entries[i];
    char ssid[sizeof(e.ssid)];
    memcpy(ssid, e.ssid, sizeof(ssid));
    ssid[sizeof(ssid) - 1] = '\0';
    const int slot = store.findSsid(ssid);
    if (slot < 0) {
      continue;  // never join a network without saved credentials
    }
    if (mode == NetworkMode::Manual && slot != manualSlot) {
      continue;
    }
    if (e.rssi < kMinUsableRssi) {
      continue;
    }
    SavedNetwork saved;
    if (!store.get(static_cast<uint8_t>(slot), saved)) {
      continue;
    }
    if (saved.open == e.secured) {
      continue;  // saved open but the AP is secured, or saved secured but the AP is open
    }
    NetworkCandidate c;
    c.slot = static_cast<uint8_t>(slot);
    c.rssi = e.rssi;
    c.score = candidateScore(saved, e.rssi, mode, recent, failures, quality);
    insertCandidate(out, capacity, n, c);
  }
  return n;
}

NetworkAction NetworkPolicy::update(const NetworkStore& store, NetworkLinkObservation link,
                                    int8_t currentRssi, uint32_t nowMs) {
  NetworkAction a = noAction();

  const uint32_t revision = store.revision();
  if (!revisionKnown_ || revision != knownRevision_) {
    if (revisionKnown_) {
      replanRequested_ = true;  // networks or flags changed
    }
    knownRevision_ = revision;
    revisionKnown_ = true;
  }

  // Old join failures stop counting against a network.
  for (size_t i = 0; i < NetworkStore::kMaxNetworks; ++i) {
    if (failures_[i] != 0 && since(lastFailureMs_[i], nowMs) >= kFailureForgetMs) {
      failures_[i] = 0;
    }
  }

  if (store.count() == 0) {
    if (state_ != NetworkPolicyState::NoNetworks) {
      if (state_ == NetworkPolicyState::Connected && currentSlot_ >= 0) {
        a.event = NetworkEventType::Disconnected;
        a.eventSlot = static_cast<uint8_t>(currentSlot_);
      }
      state_ = NetworkPolicyState::NoNetworks;
      scanInFlight_ = false;
      scanResultsReady_ = false;
      evaluating_ = false;
      candidateCount_ = 0;
      currentSlot_ = -1;
      lostValid_ = false;
      replanRequested_ = false;  // the removal itself is no reason to scan
    }
    // Nothing to join, but a user may scan to find a network to save.
    if (scanInFlight_) {
      if (since(scanStartMs_, nowMs) >= kScanTimeoutMs) {
        scanInFlight_ = false;
        a.type = NetworkActionType::Stop;
      }
      return a;
    }
    if (scanResultsReady_) {
      scanResultsReady_ = false;
      candidateCount_ = 0;
      a.type = NetworkActionType::Stop;  // radio off again after the scan
      return a;
    }
    if (replanRequested_ && (!scannedOnce_ || since(lastScanMs_, nowMs) >= kMinScanIntervalMs)) {
      replanRequested_ = false;
      scanInFlight_ = true;
      scanStartMs_ = nowMs;
      lastScanMs_ = nowMs;
      scannedOnce_ = true;
      saturatingIncrement(scanCount_);
      a.type = NetworkActionType::StartScan;
      return a;
    }
    if (link == NetworkLinkObservation::Connecting || link == NetworkLinkObservation::Connected) {
      a.type = NetworkActionType::Stop;
    }
    return a;
  }

  switch (state_) {
    case NetworkPolicyState::NoNetworks:
      backoffIndex_ = 0;
      return beginScan(nowMs, a);

    case NetworkPolicyState::Waiting:
      if (replanRequested_ || timeReached(nowMs, waitUntilMs_)) {
        return beginScan(nowMs, a);
      }
      return a;

    case NetworkPolicyState::Scanning:
      if (scanResultsReady_) {
        scanResultsReady_ = false;
        nextCandidate_ = 0;
        return connectNext(nowMs, a);  // Waiting when there is no candidate
      }
      if (scanInFlight_ && since(scanStartMs_, nowMs) >= kScanTimeoutMs) {
        scanInFlight_ = false;
        return enterWaiting(nowMs, a);
      }
      return a;

    case NetworkPolicyState::Connecting: {
      const uint8_t slot = static_cast<uint8_t>(currentSlot_);
      if (link == NetworkLinkObservation::Connected && slotSaved(store, currentSlot_)) {
        state_ = NetworkPolicyState::Connected;
        connectedSinceMs_ = nowMs;
        lostValid_ = false;
        lastEvaluateMs_ = nowMs;
        evaluateIntervalMs_ = kEvaluateIntervalMs;
        if (switching_) {
          hasSwitched_ = true;  // starts the cooldown against switching again
          lastSwitchMs_ = nowMs;
        }
        switching_ = false;
        backoffIndex_ = 0;
        failures_[slot] = 0;
        a.event = NetworkEventType::Connected;
        a.eventSlot = slot;
        return a;
      }
      if (link == NetworkLinkObservation::Failed || !slotSaved(store, currentSlot_) ||
          since(connectStartMs_, nowMs) >= kConnectTimeoutMs) {
        if (failures_[slot] != UINT8_MAX) {
          ++failures_[slot];
        }
        lastFailureMs_[slot] = nowMs;
        a.event = NetworkEventType::ConnectFailed;
        a.eventSlot = slot;
        return connectNext(nowMs, a);
      }
      return a;
    }

    case NetworkPolicyState::Connected:
      break;
  }

  // ---- Connected ----
  const uint8_t slot = static_cast<uint8_t>(currentSlot_);
  if (!slotSaved(store, currentSlot_)) {
    // The network in use was removed: leave it and plan again.
    a.event = NetworkEventType::Disconnected;
    a.eventSlot = slot;
    a.type = NetworkActionType::Stop;
    currentSlot_ = -1;
    lostValid_ = false;
    evaluating_ = false;
    scanInFlight_ = false;
    scanResultsReady_ = false;
    state_ = NetworkPolicyState::Waiting;
    waitUntilMs_ = nowMs;
    replanRequested_ = true;
    return a;
  }

  if (link != NetworkLinkObservation::Connected) {
    if (!lostValid_) {
      lostValid_ = true;
      lostSinceMs_ = nowMs;
      saturatingIncrement(reconnectCount_);
      a.event = NetworkEventType::Disconnected;
      a.eventSlot = slot;
      return a;
    }
    if (since(lostSinceMs_, nowMs) >= kLostGraceMs) {
      // WiFiManager's own retries did not bring it back: look around again.
      quality_[slot].known = false;
      lostValid_ = false;
      evaluating_ = false;
      scanInFlight_ = false;
      scanResultsReady_ = false;
      return beginScan(nowMs, a);
    }
    return a;
  }

  if (lostValid_) {
    lostValid_ = false;  // WiFiManager reconnected to the same network
    connectedSinceMs_ = nowMs;
    a.event = NetworkEventType::Connected;
    a.eventSlot = slot;
    return a;
  }

  if (scanResultsReady_) {
    scanResultsReady_ = false;
    if (evaluating_) {
      evaluating_ = false;
      if (candidateCount_ > 0) {
        const NetworkCandidate* current = nullptr;
        for (uint8_t i = 0; i < candidateCount_; ++i) {
          if (candidates_[i].slot == slot) {
            current = &candidates_[i];
            break;
          }
        }
        if (shouldSwitch(store, currentRssi, candidates_[0], current, nowMs)) {
          nextCandidate_ = 0;
          switching_ = true;
          return connectNext(nowMs, a);
        }
      }
      if (evaluatingPeriodic_) {
        // Nothing clearly better: look less often.
        evaluateIntervalMs_ = (evaluateIntervalMs_ >= kMaxEvaluateIntervalMs / 2)
                                  ? kMaxEvaluateIntervalMs
                                  : evaluateIntervalMs_ * 2;
      }
    }
    return a;
  }

  if (scanInFlight_) {
    if (since(scanStartMs_, nowMs) >= kScanTimeoutMs) {
      scanInFlight_ = false;
      evaluating_ = false;
    }
    return a;
  }

  const bool requested = replanRequested_;
  const bool periodic = since(lastEvaluateMs_, nowMs) >= evaluateIntervalMs_ &&
                        since(connectedSinceMs_, nowMs) >= kMinDwellMs &&
                        wantsEvaluation(store, currentRssi);
  if ((requested || periodic) &&
      (!scannedOnce_ || since(lastScanMs_, nowMs) >= kMinScanIntervalMs)) {
    replanRequested_ = false;
    lastEvaluateMs_ = nowMs;
    evaluating_ = true;
    evaluatingPeriodic_ = !requested;
    scanInFlight_ = true;
    scanResultsReady_ = false;
    scanStartMs_ = nowMs;
    lastScanMs_ = nowMs;
    scannedOnce_ = true;
    saturatingIncrement(scanCount_);
    a.type = NetworkActionType::StartScan;  // background scan; the connection stays up
  }
  return a;
}

NetworkPolicyStatus NetworkPolicy::status(uint32_t nowMs) const {
  NetworkPolicyStatus s;
  s.state = state_;
  s.mode = mode_;
  s.manualSlot = manualSlot_;
  s.currentSlot = currentSlot_;
  s.connected = state_ == NetworkPolicyState::Connected && !lostValid_;
  s.connectedSinceMs = s.connected ? connectedSinceMs_ : 0;
  s.reconnectCount = reconnectCount_;
  s.scanCount = scanCount_;
  s.connectAttempts = connectAttempts_;
  s.waitRemainingMs = (state_ == NetworkPolicyState::Waiting && !timeReached(nowMs, waitUntilMs_))
                          ? static_cast<uint32_t>(waitUntilMs_ - nowMs)
                          : 0;
  s.candidateCount = candidateCount_;
  return s;
}

size_t NetworkPolicy::candidates(NetworkCandidate* out, size_t capacity) const {
  size_t n = 0;
  while (out != nullptr && n < capacity && n < candidateCount_) {
    out[n] = candidates_[n];
    ++n;
  }
  return n;
}

NetworkAction NetworkPolicy::beginScan(uint32_t nowMs, NetworkAction a) {
  if (scannedOnce_ && since(lastScanMs_, nowMs) < kMinScanIntervalMs) {
    state_ = NetworkPolicyState::Waiting;  // too soon: wait for the minimum interval
    waitUntilMs_ = lastScanMs_ + kMinScanIntervalMs;
    currentSlot_ = -1;
    return a;
  }
  state_ = NetworkPolicyState::Scanning;
  replanRequested_ = false;
  switching_ = false;
  scanInFlight_ = true;
  scanResultsReady_ = false;
  evaluating_ = false;
  scanStartMs_ = nowMs;
  lastScanMs_ = nowMs;
  scannedOnce_ = true;
  currentSlot_ = -1;
  saturatingIncrement(scanCount_);
  a.type = NetworkActionType::StartScan;
  return a;
}

NetworkAction NetworkPolicy::connectNext(uint32_t nowMs, NetworkAction a) {
  if (nextCandidate_ < candidateCount_) {
    const NetworkCandidate c = candidates_[nextCandidate_];
    ++nextCandidate_;
    state_ = NetworkPolicyState::Connecting;
    currentSlot_ = static_cast<int8_t>(c.slot);
    connectStartMs_ = nowMs;
    lostValid_ = false;
    saturatingIncrement(connectAttempts_);
    a.type = NetworkActionType::Connect;
    a.slot = c.slot;
    return a;
  }
  return enterWaiting(nowMs, a);
}

NetworkAction NetworkPolicy::enterWaiting(uint32_t nowMs, NetworkAction a) {
  state_ = NetworkPolicyState::Waiting;
  currentSlot_ = -1;
  waitUntilMs_ = nowMs + kBackoffMs[backoffIndex_];
  if (backoffIndex_ + 1 < kBackoffSteps) {
    ++backoffIndex_;
  }
  a.type = NetworkActionType::Stop;  // radio off until the next scan
  return a;
}

bool NetworkPolicy::wantsEvaluation(const NetworkStore& store, int8_t currentRssi) const {
  const bool poor = currentRssi < kPoorRssi ||
                    (currentSlot_ >= 0 && quality_[currentSlot_].known &&
                     quality_[currentSlot_].lossPercent >= kPoorLossPercent);
  switch (mode_) {
    case NetworkMode::Manual:
      return currentSlot_ != manualSlot_;
    case NetworkMode::PhonePriority:
      return currentSlot_ < 0 || !store.isPhoneHotspot(static_cast<uint8_t>(currentSlot_)) || poor;
    case NetworkMode::Automatic:
      break;
  }
  return poor;
}

bool NetworkPolicy::shouldSwitch(const NetworkStore& store, int8_t currentRssi,
                                 const NetworkCandidate& best, const NetworkCandidate* current,
                                 uint32_t nowMs) const {
  if (currentSlot_ < 0 || best.slot == static_cast<uint8_t>(currentSlot_)) {
    return false;
  }
  if (mode_ == NetworkMode::Manual) {
    return best.slot == static_cast<uint8_t>(manualSlot_);
  }
  if (mode_ == NetworkMode::PhonePriority && store.isPhoneHotspot(best.slot) &&
      !store.isPhoneHotspot(static_cast<uint8_t>(currentSlot_)) && best.rssi >= kPhoneMinRssi) {
    return true;
  }
  // Automatic rule (also PhonePriority without a better phone): only away
  // from a poor link, and only to a clearly better one.
  const bool poor = currentRssi < kPoorRssi || (quality_[currentSlot_].known &&
                                                quality_[currentSlot_].lossPercent >= kPoorLossPercent);
  if (!poor) {
    return false;
  }
  if (hasSwitched_ && since(lastSwitchMs_, nowMs) < kSwitchCooldownMs) {
    return false;  // switched automatically not long ago: stay put for now
  }
  const int currentScore = (current != nullptr) ? current->score : static_cast<int>(currentRssi) + 100;
  return best.score >= currentScore + kSwitchScoreMargin &&
         static_cast<int>(best.rssi) >= static_cast<int>(currentRssi) + kSwitchRssiMargin;
}

}  // namespace visionx
#undef noAction
// END OF FILE: lib/NetworkPolicy/NetworkPolicy.cpp

// ================================================================================================
// FILE: lib/NetworkSupervisor/LinkProbe.cpp
// ================================================================================================
// VisionX V1 - Module 18: LinkProbe, ESP32 implementation (ESP-IDF ping).
#if defined(ARDUINO_ARCH_ESP32)


#include <string.h>

#include "freertos/FreeRTOS.h"
#include "lwip/ip_addr.h"
#include "ping/ping_sock.h"

namespace visionx {

constexpr uint8_t LinkProbe::kMaxCount;
constexpr uint32_t LinkProbe::kIntervalMs;
constexpr uint32_t LinkProbe::kReplyTimeoutMs;

namespace {

// Written by the ping task's callbacks, read by the main loop; always under gProbeLock.
struct ProbeRecord {
  bool finished;
  uint32_t sent;
  uint32_t received;
  uint32_t totalMs;
};

portMUX_TYPE gProbeLock = portMUX_INITIALIZER_UNLOCKED;
ProbeRecord gProbe = {false, 0, 0, 0};

void onPingSuccess(esp_ping_handle_t handle, void*) {
  uint32_t gapMs = 0;
  esp_ping_get_profile(handle, ESP_PING_PROF_TIMEGAP, &gapMs, sizeof(gapMs));
  portENTER_CRITICAL(&gProbeLock);
  ++gProbe.received;
  gProbe.totalMs += gapMs;
  portEXIT_CRITICAL(&gProbeLock);
}

void onPingTimeout(esp_ping_handle_t, void*) {}

void onPingEnd(esp_ping_handle_t handle, void*) {
  uint32_t sent = 0;
  esp_ping_get_profile(handle, ESP_PING_PROF_REQUEST, &sent, sizeof(sent));
  portENTER_CRITICAL(&gProbeLock);
  gProbe.sent = sent;
  gProbe.finished = true;
  portEXIT_CRITICAL(&gProbeLock);
}

uint8_t clampCount(uint32_t v) {
  return static_cast<uint8_t>(v > 255 ? 255 : v);
}

}  // namespace

LinkProbe::LinkProbe() : session_(nullptr), active_(false), target_(0), count_(0), startMs_(0) {}

LinkProbe::~LinkProbe() {
  stopSession();
}

bool LinkProbe::start(uint32_t targetIpv4, uint8_t count, uint32_t nowMs) {
  if (active_ || targetIpv4 == 0 || count == 0) {
    return false;
  }
  if (count > kMaxCount) {
    count = kMaxCount;
  }
  portENTER_CRITICAL(&gProbeLock);
  gProbe.finished = false;
  gProbe.sent = 0;
  gProbe.received = 0;
  gProbe.totalMs = 0;
  portEXIT_CRITICAL(&gProbeLock);

  esp_ping_config_t config = ESP_PING_DEFAULT_CONFIG();
  ip_addr_set_ip4_u32(&config.target_addr, targetIpv4);
  config.count = count;
  config.interval_ms = kIntervalMs;
  config.timeout_ms = kReplyTimeoutMs;
  config.task_stack_size = 3072;

  esp_ping_callbacks_t callbacks;
  memset(&callbacks, 0, sizeof(callbacks));
  callbacks.cb_args = nullptr;
  callbacks.on_ping_success = onPingSuccess;
  callbacks.on_ping_timeout = onPingTimeout;
  callbacks.on_ping_end = onPingEnd;

  esp_ping_handle_t handle = nullptr;
  if (esp_ping_new_session(&config, &callbacks, &handle) != ESP_OK) {
    return false;
  }
  if (esp_ping_start(handle) != ESP_OK) {
    esp_ping_delete_session(handle);
    return false;
  }
  session_ = handle;
  active_ = true;
  target_ = targetIpv4;
  count_ = count;
  startMs_ = nowMs;
  return true;
}

bool LinkProbe::running() const {
  return active_;
}

bool LinkProbe::takeResult(LinkProbeResult& out, uint32_t nowMs) {
  if (!active_) {
    return false;
  }
  portENTER_CRITICAL(&gProbeLock);
  const ProbeRecord r = gProbe;
  portEXIT_CRITICAL(&gProbeLock);

  // Every request is sent within count * interval and answered or timed out
  // one reply timeout later; a session that has not ended well after that is
  // abandoned.
  const uint32_t limitMs = count_ * kIntervalMs + kReplyTimeoutMs + 3000;
  const bool overdue = static_cast<uint32_t>(nowMs - startMs_) >= limitMs;
  if (!r.finished && !overdue) {
    return false;
  }
  stopSession();
  out.targetIpv4 = target_;
  out.sent = r.finished ? clampCount(r.sent) : count_;
  out.received = clampCount(r.received);
  out.averageMs = (r.received != 0) ? static_cast<uint16_t>(r.totalMs / r.received) : 0;
  if (out.received > out.sent) {
    out.received = out.sent;
  }
  return true;
}

void LinkProbe::stopSession() {
  if (session_ != nullptr) {
    esp_ping_handle_t handle = static_cast<esp_ping_handle_t>(session_);
    esp_ping_stop(handle);
    esp_ping_delete_session(handle);
    session_ = nullptr;
  }
  active_ = false;
}

}  // namespace visionx

#endif  // ARDUINO_ARCH_ESP32
// END OF FILE: lib/NetworkSupervisor/LinkProbe.cpp

// ================================================================================================
// FILE: lib/NetworkSupervisor/MdnsStarter.cpp
// ================================================================================================
// VisionX V1 - mDNS start and retry. See MdnsStarter.h.

namespace visionx {

MdnsStarter::MdnsStarter()
    : started_(false),
      wasConnected_(false),
      lastAttemptMs_(0),
      waitMs_(0),
      backoffMs_(kFirstRetryMs),
      failures_(0) {}

void MdnsStarter::poll(uint32_t nowMs, bool connected, IMdnsSteps& steps) {
  if (started_) {
    return;
  }
  if (!connected) {
    wasConnected_ = false;
    return;
  }
  if (!wasConnected_) {
    wasConnected_ = true;  // a new connection: try now, with a fresh backoff
    waitMs_ = 0;
    backoffMs_ = kFirstRetryMs;
  } else if (static_cast<uint32_t>(nowMs - lastAttemptMs_) < waitMs_) {
    return;
  }
  lastAttemptMs_ = nowMs;
  if (steps.init()) {
    if (steps.configure()) {
      started_ = true;
      return;
    }
    steps.release();  // the next attempt starts from a fresh init
  }
  ++failures_;
  waitMs_ = backoffMs_;
  backoffMs_ = backoffMs_ >= kMaxRetryMs / 2 ? kMaxRetryMs : backoffMs_ * 2;
}

}  // namespace visionx
// END OF FILE: lib/NetworkSupervisor/MdnsStarter.cpp

// ================================================================================================
// FILE: lib/NetworkSupervisor/NetworkSupervisor.cpp
// ================================================================================================
// VisionX V1 - Module 18: NetworkSupervisor, ESP32 implementation.
//
// Built for the ESP32 target only (mDNS); host tests cover NetworkPolicy and
// NetworkStore, which hold all of the decisions.
#if defined(ARDUINO_ARCH_ESP32)


#include <Arduino.h>  // configTime() (esp32-hal-time.c)
#include <stdio.h>
#include <string.h>

#include "esp_random.h"
#include "esp_system.h"
#include "mdns.h"

namespace visionx {

constexpr uint32_t NetworkSupervisor::kStatusRefreshMs;
constexpr uint32_t NetworkSupervisor::kQualityIntervalMs;
constexpr uint32_t NetworkSupervisor::kFirstQualityDelayMs;
constexpr uint8_t NetworkSupervisor::kGatewayPings;
constexpr uint8_t NetworkSupervisor::kInternetPings;
constexpr size_t NetworkSupervisor::kMaxScanEntries;
constexpr uint32_t NetworkSupervisor::kSetupAutoStartMs;
constexpr uint32_t NetworkSupervisor::kRecoverySetupAfterMs;
constexpr uint32_t NetworkSupervisor::kRecoverySetupWindowMs;
constexpr uint32_t NetworkSupervisor::kSetupIdleTimeoutMs;
constexpr uint32_t NetworkSupervisor::kSetupFailedHoldMs;

namespace {

// 8.8.8.8 (a public DNS resolver that answers ping) in lwIP byte order;
// every byte is the same, so the order does not matter.
const uint32_t kInternetTargetIpv4 = 0x08080808u;
// Treated as the RSSI while connected but the driver did not report one.
const int8_t kUnknownRssi = -60;

NetworkLinkObservation observe(WiFiState state) {
  switch (state) {
    case WiFiState::StationConnected:
      return NetworkLinkObservation::Connected;
    case WiFiState::StationConnecting:
      return NetworkLinkObservation::Connecting;
    case WiFiState::Failed:
      return NetworkLinkObservation::Failed;
    default:
      return NetworkLinkObservation::Down;
  }
}

}  // namespace

NetworkSupervisor::NetworkSupervisor(WiFiManager& wifi, NetworkStore& store, LinkProbe& probe)
    : wifi_(wifi),
      store_(store),
      probe_(probe),
      policy_(),
      scanStarted_(false),
      lastScanCount_(0),
      lastScanId_(0),
      wifiStatus_(),
      wifiStatusValid_(false),
      wifiStatusMs_(0),
      lastWifiState_(WiFiState::Stopped),
      probeKind_(ProbeKind::None),
      nextQualityMs_(0),
      quality_(),
      qualityMs_(0),
      internetRequested_(false),
      internet_(InternetState::Unknown),
      internetMs_(0),
      mdns_(),
      timeSyncStarted_(false),
      setupPhase_(SetupPhase::Off),
      setupAutomatic_(false),
      setupRescan_(false),
      setupEventPending_(false),
      setupPhaseMs_(0),
      setupActivityMs_(0),
      lastConnectedMs_(0),
      setupEndedMs_(0),
      setupEverEnded_(false) {
  memset(setupSsid_, 0, sizeof(setupSsid_));
  memset(setupPassphrase_, 0, sizeof(setupPassphrase_));
  memset(lastScan_, 0, sizeof(lastScan_));
  quality_.known = false;
  quality_.latencyMs = 0;
  quality_.lossPercent = 0;
}

NetworkStoreResult NetworkSupervisor::begin() {
  return store_.begin();
}

NetworkEvent NetworkSupervisor::update(uint32_t nowMs) {
  NetworkEvent event;
  event.type = NetworkEventType::None;
  event.slot = 0;
  event.ssid[0] = '\0';
  event.setupChanged = false;

  wifi_.update(nowMs);
  if (wifi_.state() == WiFiState::StationConnected) {
    lastConnectedMs_ = nowMs;
  }

  // Website provisioning owns the radio while it runs.
  if (setupPhase_ == SetupPhase::Off) {
    checkAutomaticSetup(nowMs);
  }
  if (setupPhase_ != SetupPhase::Off) {
    updateSetup(nowMs, event);
    event.setupChanged = setupEventPending_;
    setupEventPending_ = false;
    return event;
  }
  if (setupEventPending_) {
    event.setupChanged = true;  // setup just ended
    setupEventPending_ = false;
  }

  bool produced = false;
  if (collectScan(produced)) {
    if (produced) {
      policy_.onScanResults(store_, lastScan_, lastScanCount_);
    } else {
      policy_.onScanFailed();
    }
  }

  const WiFiState wifiState = wifi_.state();
  refreshWifiStatus(nowMs, wifiState != lastWifiState_);
  lastWifiState_ = wifiState;
  int8_t rssi = kUnknownRssi;
  if (wifiState == WiFiState::StationConnected && wifiStatus_.rssiDbm != 0) {
    rssi = wifiStatus_.rssiDbm;
  }

  const NetworkAction action = policy_.update(store_, observe(wifiState), rssi, nowMs);
  switch (action.type) {
    case NetworkActionType::StartScan:
      if (wifi_.startScan() == WiFiError::None) {
        scanStarted_ = true;
      } else {
        policy_.onScanFailed();
      }
      break;
    case NetworkActionType::Connect: {
      SavedNetwork saved;
      char passphrase[NetworkStore::kMaxPassphraseLength + 1];
      if (store_.get(action.slot, saved) && store_.copyPassphrase(action.slot, passphrase)) {
        wifi_.beginStation(saved.ssid, passphrase);  // a failure shows as WiFiState::Failed
      }
      secureZero(passphrase, sizeof(passphrase));
      scanStarted_ = false;  // a restarted radio has no scan
      break;
    }
    case NetworkActionType::Stop:
      wifi_.end();
      scanStarted_ = false;
      break;
    case NetworkActionType::None:
      break;
  }
  if (action.type != NetworkActionType::None) {
    refreshWifiStatus(nowMs, true);
    lastWifiState_ = wifi_.state();
  }

  if (action.event != NetworkEventType::None) {
    event.type = action.event;
    event.slot = action.eventSlot;
    SavedNetwork saved;
    if (store_.get(action.eventSlot, saved)) {
      memcpy(event.ssid, saved.ssid, sizeof(event.ssid));
    }
    if (action.event == NetworkEventType::Connected) {
      store_.recordSuccess(action.eventSlot);
      quality_.known = false;
      internet_ = InternetState::Unknown;
      nextQualityMs_ = nowMs + kFirstQualityDelayMs;
    } else if (action.event == NetworkEventType::Disconnected) {
      quality_.known = false;
    }
  }

  startMdns(nowMs);
  startTimeSync();
  handleProbe(nowMs);
  return event;
}

// Takes the results of the scan this object started, if it has ended (or
// vanished with a radio restart). produced: lastScan_ holds new results.
bool NetworkSupervisor::collectScan(bool& produced) {
  produced = false;
  if (!scanStarted_) {
    return false;
  }
  const WiFiScanState scan = wifi_.scanState();
  if (scan == WiFiScanState::Running) {
    return false;
  }
  scanStarted_ = false;
  if (scan != WiFiScanState::Done) {
    wifi_.takeScanResults(nullptr, 0);  // Failed -> Idle
    return true;
  }
  WiFiScanResult raw[kMaxScanEntries];
  const size_t n = wifi_.takeScanResults(raw, kMaxScanEntries);
  for (size_t i = 0; i < n; ++i) {
    memcpy(lastScan_[i].ssid, raw[i].ssid, sizeof(lastScan_[i].ssid));
    lastScan_[i].rssi = raw[i].rssi;
    lastScan_[i].channel = raw[i].channel;
    lastScan_[i].secured = raw[i].secured;
  }
  lastScanCount_ = static_cast<uint8_t>(n);
  ++lastScanId_;
  produced = true;
  return true;
}

// ---- Website provisioning ----

void NetworkSupervisor::checkAutomaticSetup(uint32_t nowMs) {
  if (store_.count() == 0) {
    // Nothing to join: open the setup network once after boot (not again
    // after the user closed it).
    if (!setupEverEnded_ && nowMs >= kSetupAutoStartMs) {
      startSetup(true, nowMs);
    }
    return;
  }
  // Recovery: no saved network has worked for a while.
  if (wifi_.state() == WiFiState::StationConnected) {
    return;
  }
  const bool waitedEnough = static_cast<uint32_t>(nowMs - lastConnectedMs_) >= kRecoverySetupAfterMs;
  const bool notTooSoon =
      !setupEverEnded_ || static_cast<uint32_t>(nowMs - setupEndedMs_) >= kRecoverySetupAfterMs;
  if (waitedEnough && notTooSoon) {
    startSetup(true, nowMs);
  }
}

bool NetworkSupervisor::startSetup(bool automatic, uint32_t nowMs) {
  if (setupPhase_ != SetupPhase::Off) {
    return false;
  }
  uint8_t mac[6] = {0, 0, 0, 0, 0, 0};
  esp_read_mac(mac, ESP_MAC_WIFI_SOFTAP);
  snprintf(setupSsid_, sizeof(setupSsid_), "VisionX-Setup-%02X%02X", mac[4], mac[5]);
  secureZero(setupPassphrase_, sizeof(setupPassphrase_));  // made once the radio is on
  setupAutomatic_ = automatic;
  setupRescan_ = false;
  setupPhase_ = SetupPhase::Scanning;
  setupPhaseMs_ = nowMs;
  setupActivityMs_ = nowMs;
  scanStarted_ = false;
  wifi_.end();  // station off; startScan() brings the station up idle
  return true;
}

void NetworkSupervisor::stopSetup(uint32_t nowMs) {
  if (setupPhase_ == SetupPhase::Off) {
    return;
  }
  wifi_.end();
  scanStarted_ = false;
  setupPhase_ = SetupPhase::Off;
  secureZero(setupPassphrase_, sizeof(setupPassphrase_));
  setupEndedMs_ = nowMs;
  setupEverEnded_ = true;
  setupEventPending_ = true;
  lastConnectedMs_ = nowMs;  // the recovery timer starts again
  policy_.restart(nowMs);
}

void NetworkSupervisor::requestSetupRescan() {
  if (setupPhase_ == SetupPhase::Active) {
    setupRescan_ = true;
  }
}

void NetworkSupervisor::noteSetupActivity(uint32_t nowMs) {
  setupActivityMs_ = nowMs;
}

SetupInfo NetworkSupervisor::setupInfo(uint32_t nowMs) const {
  SetupInfo info;
  memset(&info, 0, sizeof(info));
  info.phase = setupPhase_;
  info.automatic = setupAutomatic_;
  if (setupPhase_ == SetupPhase::Off) {
    return info;
  }
  memcpy(info.ssid, setupSsid_, sizeof(info.ssid));
  memcpy(info.passphrase, setupPassphrase_, sizeof(info.passphrase));
  if (store_.count() != 0) {
    const uint32_t limit = setupAutomatic_ ? kRecoverySetupWindowMs : kSetupIdleTimeoutMs;
    const uint32_t idle = static_cast<uint32_t>(nowMs - setupActivityMs_);
    info.remainingMs = (idle < limit) ? limit - idle : 0;
  }
  return info;
}

void NetworkSupervisor::updateSetup(uint32_t nowMs, NetworkEvent& event) {
  (void)event;
  const uint32_t inPhase = static_cast<uint32_t>(nowMs - setupPhaseMs_);
  switch (setupPhase_) {
    case SetupPhase::Scanning: {
      if (!scanStarted_) {
        if (wifi_.startScan() == WiFiError::None) {
          scanStarted_ = true;
        } else {
          setupPhase_ = SetupPhase::Starting;  // no list; the page still allows typing an SSID
          setupPhaseMs_ = nowMs;
        }
        return;
      }
      bool produced = false;
      if (collectScan(produced) || inPhase >= WiFiManager::kScanTimeoutMs + 2000) {
        setupPhase_ = SetupPhase::Starting;
        setupPhaseMs_ = nowMs;
      }
      return;
    }
    case SetupPhase::Starting: {
      const WiFiState state = wifi_.state();
      if (state == WiFiState::AccessPointActive) {
        setupPhase_ = SetupPhase::Active;
        setupPhaseMs_ = nowMs;
        setupEventPending_ = true;  // show the credentials
        return;
      }
      if (state != WiFiState::AccessPointStarting) {
        if (state == WiFiState::Failed && inPhase > 0) {
          setupPhase_ = SetupPhase::Failed;
          setupPhaseMs_ = nowMs;
          return;
        }
        if (setupPassphrase_[0] == '\0') {
          // The radio has been on for the scan, so the hardware RNG is a true source.
          uint8_t random[12];
          esp_fill_random(random, sizeof(random));
          size_t n = 0;
          for (size_t i = 0; i < sizeof(random); ++i) {
            if (i != 0 && i % 4 == 0) {
              setupPassphrase_[n++] = '-';
            }
            setupPassphrase_[n++] = readableCharacter(random[i]);
          }
          setupPassphrase_[n] = '\0';
          secureZero(random, sizeof(random));
        }
        if (wifi_.beginAccessPoint(setupSsid_, setupPassphrase_) != WiFiError::None) {
          setupPhase_ = SetupPhase::Failed;
          setupPhaseMs_ = nowMs;
        }
        return;
      }
      if (inPhase >= WiFiManager::kApStartTimeoutMs + 2000) {
        setupPhase_ = SetupPhase::Failed;
        setupPhaseMs_ = nowMs;
      }
      return;
    }
    case SetupPhase::Active:
      if (setupRescan_) {
        setupRescan_ = false;
        wifi_.end();  // the access point returns with the same name and passphrase
        scanStarted_ = false;
        setupPhase_ = SetupPhase::Scanning;
        setupPhaseMs_ = nowMs;
        return;
      }
      if (wifi_.state() != WiFiState::AccessPointActive) {
        setupPhase_ = SetupPhase::Failed;
        setupPhaseMs_ = nowMs;
        return;
      }
      if (store_.count() != 0) {
        const uint32_t limit = setupAutomatic_ ? kRecoverySetupWindowMs : kSetupIdleTimeoutMs;
        if (static_cast<uint32_t>(nowMs - setupActivityMs_) >= limit) {
          stopSetup(nowMs);
        }
      }
      return;
    case SetupPhase::Failed:
      if (inPhase >= kSetupFailedHoldMs) {
        stopSetup(nowMs);
      }
      return;
    case SetupPhase::Off:
      return;
  }
}

void NetworkSupervisor::handleProbe(uint32_t nowMs) {
  LinkProbeResult result;
  if (probe_.takeResult(result, nowMs)) {
    const uint8_t lost = static_cast<uint8_t>(result.sent - result.received);
    const uint8_t lossPercent =
        (result.sent != 0) ? static_cast<uint8_t>((lost * 100u) / result.sent) : 100;
    if (probeKind_ == ProbeKind::Gateway) {
      quality_.known = true;
      quality_.latencyMs = result.averageMs;
      quality_.lossPercent = lossPercent;
      qualityMs_ = nowMs;
      policy_.onQuality(quality_);
    } else if (probeKind_ == ProbeKind::Internet) {
      internet_ = (result.received != 0) ? InternetState::Reachable : InternetState::Unreachable;
      internetMs_ = nowMs;
    }
    probeKind_ = ProbeKind::None;
  }

  const bool connected = wifi_.state() == WiFiState::StationConnected;
  if (!connected) {
    if (internet_ == InternetState::Testing && !probe_.running()) {
      internet_ = InternetState::Unknown;  // the link went away before the test ran
    }
    internetRequested_ = false;
    return;
  }
  if (probe_.running()) {
    return;
  }
  if (internetRequested_) {
    internetRequested_ = false;
    if (probe_.start(kInternetTargetIpv4, kInternetPings, nowMs)) {
      probeKind_ = ProbeKind::Internet;
    } else {
      internet_ = InternetState::Unknown;
    }
    return;
  }
  if (timeReached(nowMs, nextQualityMs_) && wifiStatus_.gatewayIpv4 != 0) {
    nextQualityMs_ = nowMs + kQualityIntervalMs;
    if (probe_.start(wifiStatus_.gatewayIpv4, kGatewayPings, nowMs)) {
      probeKind_ = ProbeKind::Gateway;
    }
  }
}

NetworkStatus NetworkSupervisor::status(uint32_t nowMs) const {
  const NetworkPolicyStatus p = policy_.status(nowMs);
  NetworkStatus s;
  memset(&s, 0, sizeof(s));
  s.storeLoaded = store_.loaded();
  s.savedCount = static_cast<uint8_t>(store_.count());
  s.mode = p.mode;
  s.manualSlot = p.manualSlot;
  s.policyState = p.state;
  s.wifiState = wifi_.state();
  s.lastWifiError = wifiStatusValid_ ? wifiStatus_.lastError : WiFiError::None;
  s.connected = s.wifiState == WiFiState::StationConnected;
  s.currentSlot = p.currentSlot;
  if (wifiStatusValid_) {
    memcpy(s.ssid, wifiStatus_.ssid, sizeof(s.ssid));
    if (s.connected) {
      memcpy(s.ipv4, wifiStatus_.ipv4, sizeof(s.ipv4));
      s.rssiDbm = wifiStatus_.rssiDbm;
      s.channel = wifiStatus_.channel;
      s.connectedForMs = static_cast<uint32_t>(nowMs - wifiStatus_.connectedSinceMs);
    }
  }
  s.reconnectCount = p.reconnectCount;
  s.scanCount = p.scanCount;
  s.waitRemainingMs = p.waitRemainingMs;
  s.qualityKnown = quality_.known && s.connected;
  s.latencyMs = s.qualityKnown ? quality_.latencyMs : 0;
  s.lossPercent = s.qualityKnown ? quality_.lossPercent : 0;
  s.qualityAgeMs = s.qualityKnown ? static_cast<uint32_t>(nowMs - qualityMs_) : 0;
  s.internet = internet_;
  s.internetAgeMs = (internet_ == InternetState::Reachable ||
                     internet_ == InternetState::Unreachable)
                        ? static_cast<uint32_t>(nowMs - internetMs_)
                        : 0;
  s.mdnsActive = mdns_.started();
  s.timeSyncStarted = timeSyncStarted_;
  s.setupPhase = setupPhase_;
  if (setupPhase_ == SetupPhase::Active) {
    memcpy(s.setupSsid, setupSsid_, sizeof(s.setupSsid));
  }
  return s;
}

bool NetworkSupervisor::setMode(NetworkMode mode, int slot) {
  return policy_.setMode(mode, slot);
}

void NetworkSupervisor::requestScan() {
  policy_.requestScan();
}

bool NetworkSupervisor::requestInternetCheck() {
  if (wifi_.state() != WiFiState::StationConnected || internet_ == InternetState::Testing) {
    return false;
  }
  internetRequested_ = true;
  internet_ = InternetState::Testing;
  return true;
}

size_t NetworkSupervisor::lastScan(NetworkScanEntry* out, size_t capacity) const {
  size_t n = 0;
  while (out != nullptr && n < capacity && n < lastScanCount_) {
    out[n] = lastScan_[n];
    ++n;
  }
  return n;
}

uint32_t NetworkSupervisor::lastScanId() const {
  return lastScanId_;
}

NetworkQuality NetworkSupervisor::quality(uint8_t slot) const {
  return policy_.quality(slot);
}

bool NetworkSupervisor::lastScore(uint8_t slot, int16_t& score) const {
  NetworkCandidate c[NetworkPolicy::kMaxCandidates];
  const size_t n = policy_.candidates(c, NetworkPolicy::kMaxCandidates);
  for (size_t i = 0; i < n; ++i) {
    if (c[i].slot == slot) {
      score = c[i].score;
      return true;
    }
  }
  return false;
}

NetworkStore& NetworkSupervisor::store() {
  return store_;
}

const NetworkStore& NetworkSupervisor::store() const {
  return store_;
}

// WiFiManager::status() queries the driver; refresh it at most once a second
// unless the state changed.
void NetworkSupervisor::refreshWifiStatus(uint32_t nowMs, bool force) {
  if (!force && wifiStatusValid_ &&
      static_cast<uint32_t>(nowMs - wifiStatusMs_) < kStatusRefreshMs) {
    return;
  }
  wifiStatus_ = wifi_.status();
  wifiStatusValid_ = true;
  wifiStatusMs_ = nowMs;
}

// mDNS needs the TCP/IP stack and event loop, which WiFiManager has set up by
// the first connection. MdnsStarter decides when to try (and retries a
// failure with a growing delay while connected); these are the ESP-IDF calls.
namespace {

class EspMdnsSteps : public IMdnsSteps {
 public:
  bool init() override { return mdns_init() == ESP_OK; }
  // visionx.local, the generic _http._tcp service, and the discovery service
  // _visionx._tcp on the same port with TXT id=<deviceId>, api=<apiVersion>,
  // fw=<firmware>, so a companion can find the glasses and recognize this
  // device before it sends its stored pairing code. The mDNS component
  // copies the TXT strings.
  bool configure() override {
    char deviceId[kDeviceIdLength + 1];
    readDeviceId(deviceId);  // "" if the eFuse MAC is unreadable: the id item is left out
    char api[12];
    snprintf(api, sizeof(api), "%u", static_cast<unsigned>(config::kApiVersion));
    mdns_txt_item_t txt[3];
    size_t items = 0;
    if (deviceId[0] != '\0') {
      txt[items].key = "id";
      txt[items].value = deviceId;
      ++items;
    }
    txt[items].key = "api";
    txt[items].value = api;
    ++items;
    txt[items].key = "fw";
    txt[items].value = config::kFirmwareVersion;
    ++items;
    return mdns_hostname_set(config::kMdnsHostname) == ESP_OK &&
           mdns_instance_name_set("VisionX V1") == ESP_OK &&
           mdns_service_add(nullptr, "_http", "_tcp", config::kHttpPort, nullptr, 0) == ESP_OK &&
           mdns_service_add(nullptr, "_visionx", "_tcp", config::kHttpPort, txt, items) == ESP_OK;
  }
  void release() override { mdns_free(); }
};

}  // namespace

// SNTP in UTC (Arduino-ESP32 configTime(): lwIP SNTP in poll mode, the three
// config.h servers, TZ=UTC), started once per boot at the first station
// connection; it keeps polling (and retrying) on its own after that, across
// reconnects. The setup access point alone never starts it (no internet).
// The clock counts as valid only from 2024 on (WallClock.h).
void NetworkSupervisor::startTimeSync() {
  if (timeSyncStarted_ || wifi_.state() != WiFiState::StationConnected) {
    return;
  }
  configTime(0, 0, config::kNtpServer1, config::kNtpServer2, config::kNtpServer3);
  timeSyncStarted_ = true;
}

void NetworkSupervisor::startMdns(uint32_t nowMs) {
  EspMdnsSteps steps;
  mdns_.poll(nowMs, wifi_.state() == WiFiState::StationConnected, steps);
}

}  // namespace visionx

#endif  // ARDUINO_ARCH_ESP32
// END OF FILE: lib/NetworkSupervisor/NetworkSupervisor.cpp

// ================================================================================================
// FILE: lib/ApiBridge/ApiBridge.cpp
// ================================================================================================
// VisionX V1 - Module 19: ApiBridge, ESP32 implementation (FreeRTOS).
#if defined(ARDUINO_ARCH_ESP32)


#include <string.h>

#include "freertos/FreeRTOS.h"
#include "freertos/semphr.h"
#include "freertos/task.h"

namespace visionx {

namespace {

// Guards every field of the single ApiBridge. Held only for short copies.
portMUX_TYPE gBridgeLock = portMUX_INITIALIZER_UNLOCKED;

const uint32_t kSlotPollMs = 5;

}  // namespace

ApiBridge::ApiBridge()
    : done_(nullptr),
      callers_(nullptr),
      slotState_(SlotState::Free),
      eventHead_(0),
      eventCount_(0),
      droppedEvents_(0),
      bleHead_(0),
      bleCount_(0),
      wake_(nullptr),
      wakeContext_(nullptr) {
  memset(&slot_, 0, sizeof(slot_));
  memset(&response_, 0, sizeof(response_));
  memset(&snapshot_, 0, sizeof(snapshot_));
  memset(events_, 0, sizeof(events_));
  memset(bleEvents_, 0, sizeof(bleEvents_));
  memset(&activity_, 0, sizeof(activity_));
}

ApiBridge::~ApiBridge() {
  if (done_ != nullptr) {
    vSemaphoreDelete(static_cast<SemaphoreHandle_t>(done_));
    done_ = nullptr;
  }
  if (callers_ != nullptr) {
    vSemaphoreDelete(static_cast<SemaphoreHandle_t>(callers_));
    callers_ = nullptr;
  }
}

bool ApiBridge::begin() {
  if (done_ == nullptr) {
    done_ = xSemaphoreCreateBinary();
  }
  if (callers_ == nullptr) {
    callers_ = xSemaphoreCreateMutex();
  }
  return done_ != nullptr && callers_ != nullptr;
}

ApiStatus ApiBridge::call(const ApiRequest& request, ApiResponse& response, uint32_t timeoutMs) {
  if (done_ == nullptr || callers_ == nullptr) {
    return ApiStatus::Unavailable;
  }
  // The slot and the completion signal serve one caller at a time. Without
  // this, a second caller (1.3: BleLink next to HttpApi) could take the
  // owner's completion signal while draining a stale one, and the owner
  // would then wait out its whole timeout.
  const TickType_t start = xTaskGetTickCount();
  const TickType_t limit = pdMS_TO_TICKS(timeoutMs);
  SemaphoreHandle_t callers = static_cast<SemaphoreHandle_t>(callers_);
  if (xSemaphoreTake(callers, limit) != pdTRUE) {
    return ApiStatus::Timeout;
  }
  const ApiStatus status = callExclusive(request, response, start, limit);
  xSemaphoreGive(callers);
  return status;
}

bool ApiBridge::waitForLentBuffer(uint32_t timeoutMs) {
  const TickType_t start = xTaskGetTickCount();
  const TickType_t limit = pdMS_TO_TICKS(timeoutMs);
  for (;;) {
    portENTER_CRITICAL(&gBridgeLock);
    const bool abandoned = slotState_ == SlotState::Abandoned;
    portEXIT_CRITICAL(&gBridgeLock);
    if (!abandoned) {
      return true;
    }
    if (static_cast<TickType_t>(xTaskGetTickCount() - start) >= limit) {
      return false;
    }
    vTaskDelay(pdMS_TO_TICKS(kSlotPollMs));
  }
}

ApiStatus ApiBridge::callExclusive(const ApiRequest& request, ApiResponse& response,
                                   uint32_t start, uint32_t limit) {
  SemaphoreHandle_t done = static_cast<SemaphoreHandle_t>(done_);
  // A signal left over from an earlier call that read its response after
  // timing out; nobody gives while the slot is Free.
  xSemaphoreTake(done, 0);

  for (;;) {
    bool claimed = false;
    portENTER_CRITICAL(&gBridgeLock);
    if (slotState_ == SlotState::Free) {
      slot_ = request;
      slotState_ = SlotState::Pending;
      claimed = true;
    }
    portEXIT_CRITICAL(&gBridgeLock);
    if (claimed) {
      break;
    }
    // Only an abandoned request (still in the main loop's hands) can hold the slot.
    if (static_cast<TickType_t>(xTaskGetTickCount() - start) >= limit) {
      return ApiStatus::Timeout;
    }
    vTaskDelay(pdMS_TO_TICKS(kSlotPollMs));
  }

  for (;;) {
    const TickType_t spent = static_cast<TickType_t>(xTaskGetTickCount() - start);
    const TickType_t remaining = (spent < limit) ? static_cast<TickType_t>(limit - spent) : 0;
    if (xSemaphoreTake(done, remaining) != pdTRUE) {
      break;
    }
    bool mine = false;
    portENTER_CRITICAL(&gBridgeLock);
    if (slotState_ == SlotState::Done) {
      response = response_;
      slotState_ = SlotState::Free;
      mine = true;
    }
    portEXIT_CRITICAL(&gBridgeLock);
    if (mine) {
      return response.status;
    }
    // A late signal from an earlier call's deadline; keep waiting for ours.
  }

  bool completed = false;
  portENTER_CRITICAL(&gBridgeLock);
  if (slotState_ == SlotState::Done) {
    response = response_;  // completed right at the deadline
    slotState_ = SlotState::Free;
    completed = true;
  } else if (slotState_ == SlotState::Pending) {
    slotState_ = SlotState::Free;  // never taken: withdraw it
  } else if (slotState_ == SlotState::Taken) {
    slotState_ = SlotState::Abandoned;  // freed by complete()
  }
  portEXIT_CRITICAL(&gBridgeLock);
  if (completed) {
    xSemaphoreTake(done, 0);
    return response.status;
  }
  return ApiStatus::Timeout;
}

bool ApiBridge::readSnapshot(DeviceSnapshot& out) const {
  portENTER_CRITICAL(&gBridgeLock);
  out = snapshot_;
  portEXIT_CRITICAL(&gBridgeLock);
  return out.valid;
}

bool ApiBridge::takeEvent(ApiEvent& out) {
  bool taken = false;
  portENTER_CRITICAL(&gBridgeLock);
  if (eventCount_ != 0) {
    out = events_[eventHead_];
    eventHead_ = (eventHead_ + 1) % kApiEventQueueCapacity;
    --eventCount_;
    taken = true;
  }
  portEXIT_CRITICAL(&gBridgeLock);
  return taken;
}

void ApiBridge::setEventWake(WakeFunction function, void* context) {
  portENTER_CRITICAL(&gBridgeLock);
  wake_ = function;
  wakeContext_ = context;
  portEXIT_CRITICAL(&gBridgeLock);
}

void ApiBridge::noteRequest(uint32_t nowMs) {
  portENTER_CRITICAL(&gBridgeLock);
  activity_.requestSeen = true;
  activity_.lastRequestMs = nowMs;
  portEXIT_CRITICAL(&gBridgeLock);
}

void ApiBridge::setWebSocketClients(uint8_t count) {
  portENTER_CRITICAL(&gBridgeLock);
  activity_.webSocketClients = count;
  if (count == 0) {
    eventHead_ = 0;
    eventCount_ = 0;  // nobody to deliver to
  }
  portEXIT_CRITICAL(&gBridgeLock);
}

void ApiBridge::setBleClient(bool connected) {
  portENTER_CRITICAL(&gBridgeLock);
  activity_.bleClients = connected ? 1 : 0;
  if (!connected) {
    bleHead_ = 0;
    bleCount_ = 0;
  }
  portEXIT_CRITICAL(&gBridgeLock);
}

bool ApiBridge::takeBleEvent(ApiEvent& out) {
  bool taken = false;
  portENTER_CRITICAL(&gBridgeLock);
  if (bleCount_ != 0) {
    out = bleEvents_[bleHead_];
    bleHead_ = (bleHead_ + 1) % kApiBleEventQueueCapacity;
    --bleCount_;
    taken = true;
  }
  portEXIT_CRITICAL(&gBridgeLock);
  return taken;
}

ApiRequest* ApiBridge::takeRequest(bool allowCapture) {
  ApiRequest* request = nullptr;
  portENTER_CRITICAL(&gBridgeLock);
  if (slotState_ == SlotState::Pending &&
      (allowCapture || slot_.type != ApiRequestType::Capture)) {
    slotState_ = SlotState::Taken;
    request = &slot_;
  }
  portEXIT_CRITICAL(&gBridgeLock);
  return request;
}

void ApiBridge::complete(const ApiResponse& response) {
  bool signal = false;
  portENTER_CRITICAL(&gBridgeLock);
  if (slotState_ == SlotState::Taken) {
    response_ = response;
    slotState_ = SlotState::Done;
    signal = true;
  } else if (slotState_ == SlotState::Abandoned) {
    slotState_ = SlotState::Free;  // the caller gave up; its buffer is free again
  }
  portEXIT_CRITICAL(&gBridgeLock);
  if (signal && done_ != nullptr) {
    xSemaphoreGive(static_cast<SemaphoreHandle_t>(done_));
  }
}

void ApiBridge::publishSnapshot(const DeviceSnapshot& snapshot) {
  portENTER_CRITICAL(&gBridgeLock);
  snapshot_ = snapshot;
  snapshot_.valid = true;
  portEXIT_CRITICAL(&gBridgeLock);
}

void ApiBridge::postEvent(const ApiEvent& event) {
  WakeFunction wake = nullptr;
  void* context = nullptr;
  portENTER_CRITICAL(&gBridgeLock);
  if (activity_.webSocketClients != 0) {
    if (eventCount_ == kApiEventQueueCapacity) {
      eventHead_ = (eventHead_ + 1) % kApiEventQueueCapacity;  // drop the oldest
      --eventCount_;
      if (droppedEvents_ != UINT32_MAX) {
        ++droppedEvents_;
      }
    }
    events_[(eventHead_ + eventCount_) % kApiEventQueueCapacity] = event;
    ++eventCount_;
    wake = wake_;
    context = wakeContext_;
  }
  if (activity_.bleClients != 0) {
    if (bleCount_ == kApiBleEventQueueCapacity) {
      bleHead_ = (bleHead_ + 1) % kApiBleEventQueueCapacity;  // drop the oldest
      --bleCount_;
      if (droppedEvents_ != UINT32_MAX) {
        ++droppedEvents_;
      }
    }
    bleEvents_[(bleHead_ + bleCount_) % kApiBleEventQueueCapacity] = event;
    ++bleCount_;
  }
  portEXIT_CRITICAL(&gBridgeLock);
  if (wake != nullptr) {
    wake(context);
  }
}

ApiClientActivity ApiBridge::clientActivity() const {
  portENTER_CRITICAL(&gBridgeLock);
  const ApiClientActivity a = activity_;
  portEXIT_CRITICAL(&gBridgeLock);
  return a;
}

uint32_t ApiBridge::droppedEvents() const {
  portENTER_CRITICAL(&gBridgeLock);
  const uint32_t n = droppedEvents_;
  portEXIT_CRITICAL(&gBridgeLock);
  return n;
}

}  // namespace visionx

#endif  // ARDUINO_ARCH_ESP32
// END OF FILE: lib/ApiBridge/ApiBridge.cpp

// ================================================================================================
// FILE: lib/ApiFormat/Json.cpp
// ================================================================================================
// VisionX V1 - Module 20: JSON writer and reader. Pure C++11.

#include <string.h>

namespace visionx {

constexpr uint8_t JsonWriter::kMaxDepth;

// ============================ JsonWriter =====================================

JsonWriter::JsonWriter(char* buffer, size_t capacity)
    : buffer_(buffer),
      capacity_(capacity),
      length_(0),
      overflow_(buffer == nullptr || capacity == 0),
      depth_(0),
      afterKey_(false),
      hasItems_(0) {
  if (!overflow_) {
    buffer_[0] = '\0';
  }
}

void JsonWriter::rawChar(char c) {
  if (overflow_) {
    return;
  }
  if (length_ + 1 >= capacity_) {
    overflow_ = true;
    return;
  }
  buffer_[length_] = c;
  ++length_;
  buffer_[length_] = '\0';
}

void JsonWriter::raw(const char* text) {
  while (*text != '\0') {
    rawChar(*text);
    ++text;
  }
}

void JsonWriter::beforeValue() {
  if (afterKey_) {
    afterKey_ = false;
    return;
  }
  if (depth_ > 0) {
    const uint32_t bit = 1u << (depth_ - 1);
    if (hasItems_ & bit) {
      rawChar(',');
    }
    hasItems_ |= bit;
  }
}

void JsonWriter::beginObject() {
  beforeValue();
  rawChar('{');
  if (depth_ >= kMaxDepth) {
    overflow_ = true;
    return;
  }
  ++depth_;
  hasItems_ &= ~(1u << (depth_ - 1));
}

void JsonWriter::endObject() {
  rawChar('}');
  if (depth_ == 0) {
    overflow_ = true;
    return;
  }
  --depth_;
}

void JsonWriter::beginArray() {
  beforeValue();
  rawChar('[');
  if (depth_ >= kMaxDepth) {
    overflow_ = true;
    return;
  }
  ++depth_;
  hasItems_ &= ~(1u << (depth_ - 1));
}

void JsonWriter::endArray() {
  rawChar(']');
  if (depth_ == 0) {
    overflow_ = true;
    return;
  }
  --depth_;
}

void JsonWriter::key(const char* name) {
  beforeValue();
  writeQuoted(name != nullptr ? name : "");
  rawChar(':');
  afterKey_ = true;
}

void JsonWriter::string(const char* value) {
  if (value == nullptr) {
    null();
    return;
  }
  beforeValue();
  writeQuoted(value);
}

void JsonWriter::writeQuoted(const char* value) {
  rawChar('"');
  static const char kHex[] = "0123456789abcdef";
  for (const char* p = value; *p != '\0'; ++p) {
    const unsigned char c = static_cast<unsigned char>(*p);
    if (c == '"') {
      raw("\\\"");
    } else if (c == '\\') {
      raw("\\\\");
    } else if (c == '\n') {
      raw("\\n");
    } else if (c == '\r') {
      raw("\\r");
    } else if (c == '\t') {
      raw("\\t");
    } else if (c < 0x20 || c == 0x7F) {
      raw("\\u00");
      rawChar(kHex[c >> 4]);
      rawChar(kHex[c & 0x0F]);
    } else {
      rawChar(static_cast<char>(c));
    }
  }
  rawChar('"');
}

void JsonWriter::integer(int64_t value) {
  beforeValue();
  if (value < 0) {
    rawChar('-');
    // Negate in unsigned arithmetic so INT64_MIN is handled.
    const uint64_t magnitude = static_cast<uint64_t>(-(value + 1)) + 1u;
    char digits[21];
    size_t n = 0;
    uint64_t v = magnitude;
    do {
      digits[n++] = static_cast<char>('0' + v % 10);
      v /= 10;
    } while (v != 0);
    while (n > 0) {
      rawChar(digits[--n]);
    }
    return;
  }
  char digits[21];
  size_t n = 0;
  uint64_t v = static_cast<uint64_t>(value);
  do {
    digits[n++] = static_cast<char>('0' + v % 10);
    v /= 10;
  } while (v != 0);
  while (n > 0) {
    rawChar(digits[--n]);
  }
}

void JsonWriter::unsignedInteger(uint64_t value) {
  beforeValue();
  char digits[21];
  size_t n = 0;
  do {
    digits[n++] = static_cast<char>('0' + value % 10);
    value /= 10;
  } while (value != 0);
  while (n > 0) {
    rawChar(digits[--n]);
  }
}

void JsonWriter::boolean(bool value) {
  beforeValue();
  raw(value ? "true" : "false");
}

void JsonWriter::null() {
  beforeValue();
  raw("null");
}

void JsonWriter::fieldString(const char* name, const char* value) {
  key(name);
  string(value);
}

void JsonWriter::fieldInt(const char* name, int64_t value) {
  key(name);
  integer(value);
}

void JsonWriter::fieldUint(const char* name, uint64_t value) {
  key(name);
  unsignedInteger(value);
}

void JsonWriter::fieldBool(const char* name, bool value) {
  key(name);
  boolean(value);
}

void JsonWriter::fieldNull(const char* name) {
  key(name);
  null();
}

bool JsonWriter::ok() const {
  return !overflow_ && depth_ == 0 && !afterKey_;
}

size_t JsonWriter::length() const {
  return length_;
}

const char* JsonWriter::c_str() const {
  return (buffer_ != nullptr && capacity_ != 0) ? buffer_ : "";
}

// ============================ JsonReader =====================================

namespace {

const int kMaxNesting = 16;

struct Cursor {
  const char* p;
  const char* end;
};

void skipSpace(Cursor& c) {
  while (c.p < c.end && (*c.p == ' ' || *c.p == '\t' || *c.p == '\n' || *c.p == '\r')) {
    ++c.p;
  }
}

int hexValue(char h) {
  if (h >= '0' && h <= '9') return h - '0';
  if (h >= 'a' && h <= 'f') return h - 'a' + 10;
  if (h >= 'A' && h <= 'F') return h - 'A' + 10;
  return -1;
}

bool readHex4(Cursor& c, uint32_t& value) {
  if (c.end - c.p < 4) {
    return false;
  }
  value = 0;
  for (int i = 0; i < 4; ++i) {
    const int h = hexValue(c.p[i]);
    if (h < 0) {
      return false;
    }
    value = (value << 4) | static_cast<uint32_t>(h);
  }
  c.p += 4;
  return true;
}

// Appends one byte to out if there is room (keeps room for the terminator).
void putByte(char* out, size_t capacity, size_t& n, bool& truncated, char b) {
  if (out == nullptr || capacity == 0) {
    return;
  }
  if (n + 1 < capacity) {
    out[n++] = b;
  } else {
    truncated = true;
  }
}

void putCodePoint(char* out, size_t capacity, size_t& n, bool& truncated, uint32_t cp) {
  // Keep a multi-byte sequence whole: either all of it fits or none is written.
  char bytes[4];
  size_t len = 0;
  if (cp < 0x80) {
    bytes[len++] = static_cast<char>(cp);
  } else if (cp < 0x800) {
    bytes[len++] = static_cast<char>(0xC0 | (cp >> 6));
    bytes[len++] = static_cast<char>(0x80 | (cp & 0x3F));
  } else if (cp < 0x10000) {
    bytes[len++] = static_cast<char>(0xE0 | (cp >> 12));
    bytes[len++] = static_cast<char>(0x80 | ((cp >> 6) & 0x3F));
    bytes[len++] = static_cast<char>(0x80 | (cp & 0x3F));
  } else {
    bytes[len++] = static_cast<char>(0xF0 | (cp >> 18));
    bytes[len++] = static_cast<char>(0x80 | ((cp >> 12) & 0x3F));
    bytes[len++] = static_cast<char>(0x80 | ((cp >> 6) & 0x3F));
    bytes[len++] = static_cast<char>(0x80 | (cp & 0x3F));
  }
  if (out == nullptr || capacity == 0) {
    return;
  }
  if (n + len + 1 > capacity) {
    truncated = true;
    return;
  }
  for (size_t i = 0; i < len; ++i) {
    out[n++] = bytes[i];
  }
}

// Parses a string starting at '"'. With out == null the value is only skipped.
bool parseString(Cursor& c, char* out, size_t capacity, bool& truncated) {
  size_t n = 0;
  truncated = false;
  if (c.p >= c.end || *c.p != '"') {
    return false;
  }
  ++c.p;
  while (c.p < c.end) {
    const unsigned char ch = static_cast<unsigned char>(*c.p);
    if (ch == '"') {
      ++c.p;
      if (out != nullptr && capacity != 0) {
        out[n] = '\0';
      }
      return true;
    }
    if (ch < 0x20) {
      return false;  // unescaped control character
    }
    if (ch != '\\') {
      putByte(out, capacity, n, truncated, static_cast<char>(ch));
      ++c.p;
      continue;
    }
    ++c.p;
    if (c.p >= c.end) {
      return false;
    }
    const char e = *c.p;
    ++c.p;
    switch (e) {
      case '"': putByte(out, capacity, n, truncated, '"'); break;
      case '\\': putByte(out, capacity, n, truncated, '\\'); break;
      case '/': putByte(out, capacity, n, truncated, '/'); break;
      case 'b': putByte(out, capacity, n, truncated, '\b'); break;
      case 'f': putByte(out, capacity, n, truncated, '\f'); break;
      case 'n': putByte(out, capacity, n, truncated, '\n'); break;
      case 'r': putByte(out, capacity, n, truncated, '\r'); break;
      case 't': putByte(out, capacity, n, truncated, '\t'); break;
      case 'u': {
        uint32_t cp = 0;
        if (!readHex4(c, cp)) {
          return false;
        }
        if (cp >= 0xD800 && cp <= 0xDBFF) {
          // High surrogate: a low surrogate must follow.
          uint32_t low = 0;
          if (c.end - c.p >= 6 && c.p[0] == '\\' && c.p[1] == 'u') {
            Cursor probe = {c.p + 2, c.end};
            if (readHex4(probe, low) && low >= 0xDC00 && low <= 0xDFFF) {
              c.p = probe.p;
              cp = 0x10000 + ((cp - 0xD800) << 10) + (low - 0xDC00);
              putCodePoint(out, capacity, n, truncated, cp);
              break;
            }
          }
          putByte(out, capacity, n, truncated, '?');
        } else if (cp >= 0xDC00 && cp <= 0xDFFF) {
          putByte(out, capacity, n, truncated, '?');  // lone low surrogate
        } else {
          putCodePoint(out, capacity, n, truncated, cp);
        }
        break;
      }
      default:
        return false;
    }
  }
  return false;  // no closing quote
}

bool skipValue(Cursor& c, int nesting);

bool skipNumber(Cursor& c) {
  const char* start = c.p;
  if (c.p < c.end && *c.p == '-') {
    ++c.p;
  }
  bool digits = false;
  while (c.p < c.end && *c.p >= '0' && *c.p <= '9') {
    ++c.p;
    digits = true;
  }
  if (c.p < c.end && *c.p == '.') {
    ++c.p;
    while (c.p < c.end && *c.p >= '0' && *c.p <= '9') {
      ++c.p;
    }
  }
  if (c.p < c.end && (*c.p == 'e' || *c.p == 'E')) {
    ++c.p;
    if (c.p < c.end && (*c.p == '+' || *c.p == '-')) {
      ++c.p;
    }
    while (c.p < c.end && *c.p >= '0' && *c.p <= '9') {
      ++c.p;
    }
  }
  return digits && c.p != start;
}

bool skipLiteral(Cursor& c, const char* word) {
  const size_t n = strlen(word);
  if (static_cast<size_t>(c.end - c.p) < n || memcmp(c.p, word, n) != 0) {
    return false;
  }
  c.p += n;
  return true;
}

bool skipContainer(Cursor& c, char open, char close, int nesting) {
  if (nesting >= kMaxNesting) {
    return false;
  }
  ++c.p;  // open
  skipSpace(c);
  if (c.p < c.end && *c.p == close) {
    ++c.p;
    return true;
  }
  for (;;) {
    if (open == '{') {
      bool t = false;
      skipSpace(c);
      if (!parseString(c, nullptr, 0, t)) {
        return false;
      }
      skipSpace(c);
      if (c.p >= c.end || *c.p != ':') {
        return false;
      }
      ++c.p;
    }
    skipSpace(c);
    if (!skipValue(c, nesting + 1)) {
      return false;
    }
    skipSpace(c);
    if (c.p >= c.end) {
      return false;
    }
    if (*c.p == ',') {
      ++c.p;
      continue;
    }
    if (*c.p == close) {
      ++c.p;
      return true;
    }
    return false;
  }
}

bool skipValue(Cursor& c, int nesting) {
  skipSpace(c);
  if (c.p >= c.end) {
    return false;
  }
  bool t = false;
  switch (*c.p) {
    case '"': return parseString(c, nullptr, 0, t);
    case '{': return skipContainer(c, '{', '}', nesting);
    case '[': return skipContainer(c, '[', ']', nesting);
    case 't': return skipLiteral(c, "true");
    case 'f': return skipLiteral(c, "false");
    case 'n': return skipLiteral(c, "null");
    default: return skipNumber(c);
  }
}

// Positions `c` at the value of `key` in the top-level object.
bool findMember(const char* json, size_t length, const char* key, Cursor& c) {
  if (json == nullptr || key == nullptr) {
    return false;
  }
  c.p = json;
  c.end = json + length;
  skipSpace(c);
  if (c.p >= c.end || *c.p != '{') {
    return false;
  }
  ++c.p;
  skipSpace(c);
  if (c.p < c.end && *c.p == '}') {
    return false;
  }
  for (;;) {
    char name[48];
    bool truncated = false;
    skipSpace(c);
    if (!parseString(c, name, sizeof(name), truncated)) {
      return false;
    }
    skipSpace(c);
    if (c.p >= c.end || *c.p != ':') {
      return false;
    }
    ++c.p;
    skipSpace(c);
    if (!truncated && strcmp(name, key) == 0) {
      return c.p < c.end;
    }
    if (!skipValue(c, 1)) {
      return false;
    }
    skipSpace(c);
    if (c.p >= c.end) {
      return false;
    }
    if (*c.p == ',') {
      ++c.p;
      continue;
    }
    return false;  // '}' (key not found) or malformed
  }
}

}  // namespace

bool JsonReader::getString(const char* json, size_t length, const char* key, char* out,
                           size_t capacity, bool* truncated) {
  Cursor c;
  if (!findMember(json, length, key, c) || *c.p != '"') {
    return false;
  }
  bool t = false;
  if (!parseString(c, out, capacity, t)) {
    if (out != nullptr && capacity != 0) {
      out[0] = '\0';
    }
    return false;
  }
  if (truncated != nullptr) {
    *truncated = t;
  }
  return true;
}

bool JsonReader::getInt(const char* json, size_t length, const char* key, int64_t& out) {
  Cursor c;
  if (!findMember(json, length, key, c)) {
    return false;
  }
  bool negative = false;
  if (*c.p == '-') {
    negative = true;
    ++c.p;
  }
  if (c.p >= c.end || *c.p < '0' || *c.p > '9') {
    return false;
  }
  uint64_t value = 0;
  const uint64_t limit = negative ? 9223372036854775808ull : 9223372036854775807ull;
  while (c.p < c.end && *c.p >= '0' && *c.p <= '9') {
    const uint64_t digit = static_cast<uint64_t>(*c.p - '0');
    if (value > (limit - digit) / 10) {
      return false;  // out of range
    }
    value = value * 10 + digit;
    ++c.p;
  }
  if (c.p < c.end && (*c.p == '.' || *c.p == 'e' || *c.p == 'E')) {
    return false;  // not an integer
  }
  if (negative) {
    out = (value == 9223372036854775808ull) ? INT64_MIN : -static_cast<int64_t>(value);
  } else {
    out = static_cast<int64_t>(value);
  }
  return true;
}

bool JsonReader::getBool(const char* json, size_t length, const char* key, bool& out) {
  Cursor c;
  if (!findMember(json, length, key, c)) {
    return false;
  }
  if (skipLiteral(c, "true")) {
    out = true;
    return true;
  }
  if (skipLiteral(c, "false")) {
    out = false;
    return true;
  }
  return false;
}

}  // namespace visionx
// END OF FILE: lib/ApiFormat/Json.cpp

// ================================================================================================
// FILE: lib/ApiFormat/EnumNames.cpp
// ================================================================================================
// VisionX V1 - Module 20: enum names. Pure C++11.
//
// Every switch lists all enumerators without a default, so -Wall reports a
// new enumerator that has no name yet; values outside the enum fall through
// to "Unknown".

#include <string.h>

namespace visionx {

namespace {
const char kUnknown[] = "Unknown";
}  // namespace

const char* cameraStateName(CameraState v) {
  switch (v) {
    case CameraState::NotInitialized: return "NotInitialized";
    case CameraState::Ready: return "Ready";
    case CameraState::InitFailed: return "InitFailed";
    case CameraState::ModeError: return "ModeError";
  }
  return kUnknown;
}

const char* cameraErrorName(CameraError v) {
  switch (v) {
    case CameraError::None: return "None";
    case CameraError::NotReady: return "NotReady";
    case CameraError::PsramUnavailable: return "PsramUnavailable";
    case CameraError::DriverInitFailed: return "DriverInitFailed";
    case CameraError::DriverDeinitFailed: return "DriverDeinitFailed";
    case CameraError::FrameHeld: return "FrameHeld";
    case CameraError::CaptureFailed: return "CaptureFailed";
    case CameraError::InvalidFrame: return "InvalidFrame";
    case CameraError::NoFrame: return "NoFrame";
    case CameraError::ResolutionFailed: return "ResolutionFailed";
  }
  return kUnknown;
}

const char* storageStateName(StorageState v) {
  switch (v) {
    case StorageState::NotMounted: return "NotMounted";
    case StorageState::Ready: return "Ready";
    case StorageState::MediaError: return "MediaError";
  }
  return kUnknown;
}

const char* storageResultName(StorageResult v) {
  switch (v) {
    case StorageResult::Ok: return "Ok";
    case StorageResult::NotReady: return "NotReady";
    case StorageResult::InvalidArgument: return "InvalidArgument";
    case StorageResult::NotJpeg: return "NotJpeg";
    case StorageResult::InvalidName: return "InvalidName";
    case StorageResult::NotFound: return "NotFound";
    case StorageResult::InsufficientSpace: return "InsufficientSpace";
    case StorageResult::SequenceExhausted: return "SequenceExhausted";
    case StorageResult::BusInitFailed: return "BusInitFailed";
    case StorageResult::InUse: return "InUse";
    case StorageResult::MountFailed: return "MountFailed";
    case StorageResult::DirectoryError: return "DirectoryError";
    case StorageResult::MediaError: return "MediaError";
    case StorageResult::VerifyFailed: return "VerifyFailed";
    case StorageResult::IoError: return "IoError";
    case StorageResult::LimitReached: return "LimitReached";
  }
  return kUnknown;
}

const char* storageCardTypeName(StorageCardType v) {
  switch (v) {
    case StorageCardType::None: return "None";
    case StorageCardType::Mmc: return "Mmc";
    case StorageCardType::Sd: return "Sd";
    case StorageCardType::Sdhc: return "Sdhc";
    case StorageCardType::Unknown: return "Unknown";
  }
  return kUnknown;
}

const char* displayStateName(DisplayState v) {
  switch (v) {
    case DisplayState::NotInitialized: return "NotInitialized";
    case DisplayState::Ready: return "Ready";
    case DisplayState::InitFailed: return "InitFailed";
    case DisplayState::RenderFailed: return "RenderFailed";
  }
  return kUnknown;
}

const char* displayErrorName(DisplayError v) {
  switch (v) {
    case DisplayError::None: return "None";
    case DisplayError::NoBackend: return "NoBackend";
    case DisplayError::DeviceNotResponding: return "DeviceNotResponding";
    case DisplayError::InitFailed: return "InitFailed";
    case DisplayError::RenderFailed: return "RenderFailed";
  }
  return kUnknown;
}

const char* touchStateName(TouchState v) {
  switch (v) {
    case TouchState::NotInitialized: return "NotInitialized";
    case TouchState::Ready: return "Ready";
    case TouchState::InitFailed: return "InitFailed";
  }
  return kUnknown;
}

const char* touchErrorName(TouchError v) {
  switch (v) {
    case TouchError::None: return "None";
    case TouchError::NoInput: return "NoInput";
    case TouchError::InputConfigFailed: return "InputConfigFailed";
    case TouchError::UnsupportedOutputMode: return "UnsupportedOutputMode";
    case TouchError::InvalidConfiguration: return "InvalidConfiguration";
  }
  return kUnknown;
}

const char* gestureStateName(GestureState v) {
  switch (v) {
    case GestureState::NotInitialized: return "NotInitialized";
    case GestureState::Ready: return "Ready";
    case GestureState::InitFailed: return "InitFailed";
  }
  return kUnknown;
}

const char* gestureErrorName(GestureError v) {
  switch (v) {
    case GestureError::None: return "None";
    case GestureError::NoTouchManager: return "NoTouchManager";
    case GestureError::InvalidTiming: return "InvalidTiming";
  }
  return kUnknown;
}

const char* commResultName(CommResult v) {
  switch (v) {
    case CommResult::Ok: return "Ok";
    case CommResult::MessageComplete: return "MessageComplete";
    case CommResult::DuplicateIgnored: return "DuplicateIgnored";
    case CommResult::NotInitialized: return "NotInitialized";
    case CommResult::InvalidArgument: return "InvalidArgument";
    case CommResult::NoTransport: return "NoTransport";
    case CommResult::TransportNotReady: return "TransportNotReady";
    case CommResult::Busy: return "Busy";
    case CommResult::MessageTooLarge: return "MessageTooLarge";
    case CommResult::FrameTooLarge: return "FrameTooLarge";
    case CommResult::FrameTooShort: return "FrameTooShort";
    case CommResult::BadMagic: return "BadMagic";
    case CommResult::UnsupportedVersion: return "UnsupportedVersion";
    case CommResult::InvalidType: return "InvalidType";
    case CommResult::InvalidTransferId: return "InvalidTransferId";
    case CommResult::LengthMismatch: return "LengthMismatch";
    case CommResult::CrcMismatch: return "CrcMismatch";
    case CommResult::InvalidChunk: return "InvalidChunk";
    case CommResult::InconsistentTransfer: return "InconsistentTransfer";
    case CommResult::ReceiverBusy: return "ReceiverBusy";
    case CommResult::OutOfOrder: return "OutOfOrder";
    case CommResult::Timeout: return "Timeout";
    case CommResult::TransportFailed: return "TransportFailed";
    case CommResult::TransportLost: return "TransportLost";
    case CommResult::Cancelled: return "Cancelled";
  }
  return kUnknown;
}

const char* transitionResultName(TransitionResult v) {
  switch (v) {
    case TransitionResult::Accepted: return "Accepted";
    case TransitionResult::Ignored: return "Ignored";
    case TransitionResult::Rejected: return "Rejected";
    case TransitionResult::InvalidEvent: return "InvalidEvent";
  }
  return kUnknown;
}

const char* wifiStateName(WiFiState v) {
  switch (v) {
    case WiFiState::Stopped: return "Stopped";
    case WiFiState::StationIdle: return "StationIdle";
    case WiFiState::StationConnecting: return "StationConnecting";
    case WiFiState::StationConnected: return "StationConnected";
    case WiFiState::AccessPointStarting: return "AccessPointStarting";
    case WiFiState::AccessPointActive: return "AccessPointActive";
    case WiFiState::Failed: return "Failed";
  }
  return kUnknown;
}

const char* wifiErrorName(WiFiError v) {
  switch (v) {
    case WiFiError::None: return "None";
    case WiFiError::InvalidSsid: return "InvalidSsid";
    case WiFiError::InvalidPassphrase: return "InvalidPassphrase";
    case WiFiError::DriverInUse: return "DriverInUse";
    case WiFiError::ResourceInitFailed: return "ResourceInitFailed";
    case WiFiError::RadioStartFailed: return "RadioStartFailed";
    case WiFiError::ConfigRejected: return "ConfigRejected";
    case WiFiError::StationStartFailed: return "StationStartFailed";
    case WiFiError::AccessPointStartTimeout: return "AccessPointStartTimeout";
    case WiFiError::AccessPointStopped: return "AccessPointStopped";
    case WiFiError::ShutdownFailed: return "ShutdownFailed";
    case WiFiError::ScanFailed: return "ScanFailed";
  }
  return kUnknown;
}

const char* networkPolicyStateName(NetworkPolicyState v) {
  switch (v) {
    case NetworkPolicyState::NoNetworks: return "NoNetworks";
    case NetworkPolicyState::Waiting: return "Waiting";
    case NetworkPolicyState::Scanning: return "Scanning";
    case NetworkPolicyState::Connecting: return "Connecting";
    case NetworkPolicyState::Connected: return "Connected";
  }
  return kUnknown;
}

const char* internetStateName(InternetState v) {
  switch (v) {
    case InternetState::Unknown: return "Unknown";
    case InternetState::Testing: return "Testing";
    case InternetState::Reachable: return "Reachable";
    case InternetState::Unreachable: return "Unreachable";
  }
  return kUnknown;
}

const char* setupPhaseName(SetupPhase v) {
  switch (v) {
    case SetupPhase::Off: return "Off";
    case SetupPhase::Scanning: return "Scanning";
    case SetupPhase::Starting: return "Starting";
    case SetupPhase::Active: return "Active";
    case SetupPhase::Failed: return "Failed";
  }
  return kUnknown;
}

const char* networkModeName(NetworkMode v) {
  switch (v) {
    case NetworkMode::Automatic: return "automatic";
    case NetworkMode::PhonePriority: return "phonePriority";
    case NetworkMode::Manual: return "manual";
  }
  return kUnknown;
}

bool parseNetworkMode(const char* text, NetworkMode& out) {
  if (text == nullptr) {
    return false;
  }
  if (strcmp(text, "automatic") == 0 || strcmp(text, "auto") == 0) {
    out = NetworkMode::Automatic;
    return true;
  }
  if (strcmp(text, "phonePriority") == 0 || strcmp(text, "phone") == 0) {
    out = NetworkMode::PhonePriority;
    return true;
  }
  if (strcmp(text, "manual") == 0) {
    out = NetworkMode::Manual;
    return true;
  }
  return false;
}

const char* errorCodeName(ErrorSource source, uint16_t code) {
  // Codes come from uint8_t enums; anything larger is not one of their values.
  if (code > 0xFF) {
    return kUnknown;
  }
  const uint8_t c = static_cast<uint8_t>(code);
  switch (source) {
    case ErrorSource::Controller: return "";
    case ErrorSource::Display: return displayErrorName(static_cast<DisplayError>(c));
    case ErrorSource::Touch: return touchErrorName(static_cast<TouchError>(c));
    case ErrorSource::Gesture: return gestureErrorName(static_cast<GestureError>(c));
    case ErrorSource::Camera: return cameraErrorName(static_cast<CameraError>(c));
    case ErrorSource::Storage: return storageResultName(static_cast<StorageResult>(c));
    case ErrorSource::Communication: return commResultName(static_cast<CommResult>(c));
    case ErrorSource::StateMachine: return transitionResultName(static_cast<TransitionResult>(c));
  }
  return kUnknown;
}

const char* apiEventName(ApiEventType v) {
  switch (v) {
    case ApiEventType::WifiConnected: return "WIFI_CONNECTED";
    case ApiEventType::WifiDisconnected: return "WIFI_DISCONNECTED";
    case ApiEventType::CaptureComplete: return "CAPTURE_COMPLETE";
    case ApiEventType::CaptureFailed: return "CAPTURE_FAILED";
    case ApiEventType::AnalyzeMedia: return "ANALYZE_MEDIA";
    case ApiEventType::DisplayUpdate: return "DISPLAY_UPDATE";
    case ApiEventType::StorageError: return "STORAGE_ERROR";
    case ApiEventType::EncoderRotation: return "ENCODER_ROTATION";
    case ApiEventType::EncoderClick: return "ENCODER_CLICK";
    case ApiEventType::EncoderLongPress: return "ENCODER_LONG_PRESS";
    case ApiEventType::VideoStarted: return "VIDEO_STARTED";
    case ApiEventType::VideoComplete: return "VIDEO_COMPLETE";
    case ApiEventType::VideoFailed: return "VIDEO_FAILED";
    case ApiEventType::DisplayPageRequest: return "DISPLAY_PAGE_REQUEST";
    case ApiEventType::VideoStopping: return "VIDEO_STOPPING";
  }
  return kUnknown;
}

const char* apiEventSourceName(ApiEventSource v) {
  switch (v) {
    case ApiEventSource::Device: return "device";
    case ApiEventSource::Touch: return "touch";
    case ApiEventSource::Encoder: return "encoder";
    case ApiEventSource::Dashboard: return "dashboard";
    case ApiEventSource::Phone: return "phone";
  }
  return kUnknown;
}

ApiStatusError apiStatusError(ApiStatus v) {
  switch (v) {
    case ApiStatus::Busy:
      return {"409 Conflict", "Busy", "Device is busy"};
    case ApiStatus::Fault:
      return {"503 Service Unavailable", "Fault",
              "Device is in Fault; recover it with a 1 s touch hold or an encoder long press"};
    case ApiStatus::NotReady:
      return {"503 Service Unavailable", "StorageNotReady", "The microSD card is not ready"};
    case ApiStatus::NotFound:
      return {"404 Not Found", "NotFound", "Not found"};
    case ApiStatus::InvalidArgument:
      return {"400 Bad Request", "InvalidArgument", "Invalid argument"};
    case ApiStatus::CaptureFailed:
      return {"500 Internal Server Error", "CaptureFailed", "The camera returned no usable JPEG"};
    case ApiStatus::SaveFailed:
      return {"500 Internal Server Error", "SaveFailed",
              "The photo could not be saved; no new image exists"};
    case ApiStatus::StorageFull:
      return {"507 Insufficient Storage", "StorageFull", "The microSD card is full"};
    case ApiStatus::MediaError:
      return {"500 Internal Server Error", "MediaError", "The microSD card reported an I/O error"};
    case ApiStatus::NotAllowed:
      return {"409 Conflict", "NotAllowed", "Not possible in the device's current state"};
    case ApiStatus::Timeout:
      return {"504 Gateway Timeout", "Timeout", "The device did not finish the request in time"};
    case ApiStatus::Unavailable:
      return {"503 Service Unavailable", "Unavailable", "Not available"};
    case ApiStatus::RateLimited:
      return {"429 Too Many Requests", "TooManyRequests", "Asked again too soon; try later"};
    case ApiStatus::Ok:
      break;
  }
  return {"500 Internal Server Error", "Internal", "Unexpected result"};
}

}  // namespace visionx
// END OF FILE: lib/ApiFormat/EnumNames.cpp

// ================================================================================================
// FILE: lib/ApiFormat/ApiJson.cpp
// ================================================================================================
// VisionX V1 - Module 20: HTTP API JSON documents. Pure C++11.

#include <stdio.h>
#include <string.h>


namespace visionx {

namespace {

void writeWifi(JsonWriter& w, const NetworkStatus& n) {
  w.key("wifi");
  w.beginObject();
  w.fieldString("state", wifiStateName(n.wifiState));
  w.fieldBool("connected", n.connected);
  w.fieldString("ssid", n.ssid);
  w.fieldString("ipv4", n.ipv4);
  if (n.connected) {
    w.fieldInt("rssiDbm", n.rssiDbm);
    w.fieldUint("channel", n.channel);
    w.fieldUint("connectedForMs", n.connectedForMs);
  } else {
    w.fieldNull("rssiDbm");
    w.fieldNull("channel");
    w.fieldNull("connectedForMs");
  }
  w.fieldUint("reconnectCount", n.reconnectCount);
  w.fieldString("lastError", wifiErrorName(n.lastWifiError));
  w.endObject();
}

void writeSelection(JsonWriter& w, const NetworkStatus& n) {
  w.key("selection");
  w.beginObject();
  w.fieldString("mode", networkModeName(n.mode));
  if (n.manualSlot >= 0) {
    w.fieldInt("manualSlot", n.manualSlot);
  } else {
    w.fieldNull("manualSlot");
  }
  w.fieldString("policyState", networkPolicyStateName(n.policyState));
  w.fieldUint("savedCount", n.savedCount);
  if (n.currentSlot >= 0) {
    w.fieldInt("currentSlot", n.currentSlot);
  } else {
    w.fieldNull("currentSlot");
  }
  w.fieldUint("scanCount", n.scanCount);
  w.fieldUint("waitRemainingMs", n.waitRemainingMs);
  w.endObject();
}

void writeNetworkStatus(JsonWriter& w, const NetworkStatus& n) {
  writeWifi(w, n);
  writeSelection(w, n);

  w.key("gateway");
  w.beginObject();
  w.fieldBool("known", n.qualityKnown);
  if (n.qualityKnown) {
    w.fieldUint("latencyMs", n.latencyMs);
    w.fieldUint("lossPercent", n.lossPercent);
    w.fieldUint("ageMs", n.qualityAgeMs);
  } else {
    w.fieldNull("latencyMs");
    w.fieldNull("lossPercent");
    w.fieldNull("ageMs");
  }
  w.endObject();

  w.key("internet");
  w.beginObject();
  w.fieldString("state", internetStateName(n.internet));
  if (n.internet == InternetState::Reachable || n.internet == InternetState::Unreachable) {
    w.fieldUint("ageMs", n.internetAgeMs);
  } else {
    w.fieldNull("ageMs");
  }
  w.endObject();

  char host[40];
  snprintf(host, sizeof(host), "%s.local", config::kMdnsHostname);
  w.key("mdns");
  w.beginObject();
  w.fieldBool("active", n.mdnsActive);
  w.fieldString("hostname", host);
  w.endObject();

  w.key("setup");  // the setup network's passphrase is never sent
  w.beginObject();
  w.fieldString("phase", setupPhaseName(n.setupPhase));
  w.fieldString("ssid", n.setupSsid);
  w.endObject();
}

// "crc32", "crcOffset", "capturedAt", "timeValid" of one listed file
// (protocol v2). crc32/crcOffset are null when no MEDIA.IDX line matches the
// file; capturedAt is null (timeValid false) when the clock was not valid.
void writeMediaMeta(JsonWriter& w, const StorageMediaMeta& m) {
  if (m.crcKnown) {
    char crc[9];
    formatHex8(m.crc32, crc);
    w.fieldString("crc32", crc);
    w.fieldUint("crcOffset", m.crcOffset);
  } else {
    w.fieldNull("crc32");
    w.fieldNull("crcOffset");
  }
  if (m.capturedAtMs != 0) {
    w.fieldUint("capturedAt", m.capturedAtMs);
  } else {
    w.fieldNull("capturedAt");
  }
  w.fieldBool("timeValid", m.capturedAtMs != 0);
}

// {"valid":..,"epochMs":..|null}: the wall clock now, from the snapshot's
// reading at s.uptimeMs.
void writeTime(JsonWriter& w, const DeviceSnapshot* s, uint32_t nowMs) {
  w.key("time");
  w.beginObject();
  const bool valid = s != nullptr && s->valid && s->timeValid && s->epochMs != 0;
  w.fieldBool("valid", valid);
  if (valid) {
    w.fieldUint("epochMs", s->epochMs + static_cast<uint32_t>(nowMs - s->uptimeMs));
  } else {
    w.fieldNull("epochMs");
  }
  w.endObject();
}

void writeOptionalString(JsonWriter& w, const char* key, const char* value) {
  if (value != nullptr && value[0] != '\0') {
    w.fieldString(key, value);
  } else {
    w.fieldNull(key);
  }
}

void writeBootIdField(JsonWriter& w, const DeviceSnapshot* s) {
  if (s != nullptr && s->valid) {
    char boot[9];
    formatBootId(s->bootId, boot);
    w.fieldString("bootId", boot);
  } else {
    w.fieldNull("bootId");
  }
}

void writeCardIdField(JsonWriter& w, const DeviceSnapshot* s) {
  writeOptionalString(w, "cardId",
                      (s != nullptr && s->valid && s->storage.cardIdKnown) ? s->storage.cardId : "");
}

}  // namespace

void writeStatusJson(JsonWriter& w, const DeviceSnapshot& s, const ApiClientActivity& clients,
                     uint32_t nowMs) {
  w.beginObject();
  w.fieldUint("apiVersion", kApiVersion);

  w.key("device");
  w.beginObject();
  w.fieldString("state", StateMachine::stateName(s.state));
  w.fieldUint("uptimeMs", s.uptimeMs);
  w.fieldString("firmware", config::kFirmwareVersion);
  writeBootIdField(w, &s);
  w.fieldString("fault", (s.faultText != nullptr) ? s.faultText : "");
  w.fieldUint("photosSaved", s.photosSaved);
  w.fieldUint("captureFailures", s.captureFailures);
  w.fieldUint("saveFailures", s.saveFailures);
  w.fieldUint("requestsRejected", s.requestsRejected);
  if (s.lastPhotoSequence != 0) {
    w.fieldUint("lastPhotoId", s.lastPhotoSequence);
  } else {
    w.fieldNull("lastPhotoId");
  }
  if (s.lastVideoSequence != 0) {
    w.fieldUint("lastVideoId", s.lastVideoSequence);
  } else {
    w.fieldNull("lastVideoId");
  }
  w.key("recording");
  w.beginObject();
  w.fieldBool("active", s.state == OperatingState::Recording);
  w.fieldBool("stopping", s.state == OperatingState::Recording && s.recordingStopping);
  w.fieldUint("frames", s.storage.recordingFrames);
  w.fieldUint("elapsedMs", s.recordingElapsedMs);
  w.fieldUint("durationMs", s.recordingDurationMs);
  w.endObject();
  w.endObject();

  w.key("camera");
  w.beginObject();
  w.fieldString("state", cameraStateName(s.camera.state));
  w.fieldString("lastError", cameraErrorName(s.camera.lastError));
  w.fieldUint("captureFailures", s.camera.captureFailures);
  w.fieldUint("sensorPid", s.camera.sensorPid);
  w.endObject();

  w.key("storage");
  w.beginObject();
  w.fieldString("state", storageStateName(s.storage.state));
  w.fieldString("lastResult", storageResultName(s.storage.lastResult));
  w.fieldString("cardType", storageCardTypeName(s.storage.cardType));
  if (s.storage.capacityKnown) {
    w.fieldUint("totalBytes", s.storage.totalBytes);
    w.fieldUint("freeBytes", s.storage.freeBytes);
  } else {
    w.fieldNull("totalBytes");
    w.fieldNull("freeBytes");
  }
  if (s.storage.imageCountKnown) {
    w.fieldUint("imageCount", s.storage.imageCount);
  } else {
    w.fieldNull("imageCount");
  }
  w.fieldString("lastSavedName", s.storage.lastSavedName);
  if (s.storage.videoCountKnown) {
    w.fieldUint("videoCount", s.storage.videoCount);
  } else {
    w.fieldNull("videoCount");
  }
  writeCardIdField(w, &s);
  w.fieldBool("metadataReady", s.storage.metadataReady);
  w.fieldUint("metadataErrors", s.storage.metadataErrors);
  w.endObject();

  writeTime(w, &s, nowMs);

  w.key("display");
  w.beginObject();
  w.fieldString("state", displayStateName(s.display.state));
  w.fieldString("lastError", displayErrorName(s.display.lastError));
  w.fieldBool("panelFound", s.displayPanelFound);
  if (s.displayAddress != 0) {
    w.fieldUint("address", s.displayAddress);
  } else {
    w.fieldNull("address");
  }
  w.fieldUint("framesPresented", s.display.framesPresented);
  w.fieldUint("renderFailures", s.display.renderFailures);
  w.fieldUint("initFailures", s.display.initFailures);
  w.fieldUint("recoveryAttempts", s.display.recoveryAttempts);
  w.fieldUint("recoveries", s.display.recoveries);
  w.fieldUint("retryDelayMs", s.display.retryDelayMs);
  w.fieldBool("textPaged", s.displayTextPaged);
  w.fieldBool("imageShown", s.displayBitmapShown);
  if (s.displayWindow.answerId != 0) {
    w.key("answer");
    w.beginObject();
    w.fieldUint("id", s.displayWindow.answerId);
    w.fieldUint("page", s.displayWindowPage);
    w.fieldUint("pages", s.displayWindow.totalPages);
    w.endObject();
  } else {
    w.fieldNull("answer");
  }
  w.fieldUint("width", kDisplayBitmapWidth);
  w.fieldUint("height", config::kOledHeight);
  w.endObject();

  w.key("input");
  w.beginObject();
  w.key("touch");
  w.beginObject();
  w.fieldString("state", touchStateName(s.touch.state));
  w.fieldString("lastError", touchErrorName(s.touch.lastError));
  w.fieldBool("polarityProvisional", s.touch.polarityProvisional);
  w.fieldString("gestures", gestureStateName(s.gestureState));
  w.fieldUint("edgesReplayed", s.touch.edgesReplayed);
  w.fieldUint("edgeOverflows", s.touch.edgeOverflows);
  w.fieldUint("droppedEvents", s.touch.droppedEvents);
  w.fieldUint("rejectedGlitches", s.touch.rejectedGlitches);
  w.endObject();
  w.key("encoder");
  w.beginObject();
  w.fieldInt("position", s.encoderPosition);
  w.fieldBool("pressed", s.encoderPressed);
  w.endObject();
  w.endObject();

  w.key("analysis");
  w.beginObject();
  w.fieldBool("inFlight", s.analyzeInFlight);
  w.fieldUint("requests", s.analyzeRequests);
  w.fieldUint("ignoredWhileInFlight", s.analyzeIgnored);
  w.endObject();

  w.key("diagnostics");
  w.beginObject();
  const SystemDiagnostics& d = s.diagnostics;
  if (d.memoryValid) {
    w.fieldUint("internalHeapFreeBytes", d.internalHeapFreeBytes);
    w.fieldUint("internalHeapMinFreeBytes", d.internalHeapMinFreeBytes);
    w.fieldUint("internalLargestFreeBlockBytes", d.internalLargestFreeBlockBytes);
    w.fieldUint("psramFreeBytes", d.psramFreeBytes);
  } else {
    w.fieldNull("internalHeapFreeBytes");
    w.fieldNull("internalHeapMinFreeBytes");
    w.fieldNull("internalLargestFreeBlockBytes");
    w.fieldNull("psramFreeBytes");
  }
  w.key("stackFreeBytes");
  w.beginObject();
  const char* const stackNames[] = {"loop", "http", "ble"};
  const int32_t stackValues[] = {d.loopStackFreeBytes, d.httpStackFreeBytes, d.bleStackFreeBytes};
  for (size_t i = 0; i < 3; ++i) {
    if (d.memoryValid && stackValues[i] >= 0) {
      w.fieldUint(stackNames[i], static_cast<uint32_t>(stackValues[i]));
    } else {
      w.fieldNull(stackNames[i]);
    }
  }
  w.endObject();
  w.fieldUint("loopMaxMs", d.loopMaxMs);
  w.fieldUint("loopStalls", d.loopStalls);
  w.fieldUint("loopStallThresholdMs", d.loopStallThresholdMs);
  w.fieldBool("loopWatchdog", false);  // not enabled: see README (watchdog decision)
  w.endObject();

  w.key("network");
  w.beginObject();
  writeNetworkStatus(w, s.network);
  w.key("clients");
  w.beginObject();
  w.fieldUint("webSocket", clients.webSocketClients);
  if (clients.requestSeen) {
    w.fieldUint("lastRequestAgeMs", static_cast<uint32_t>(nowMs - clients.lastRequestMs));
  } else {
    w.fieldNull("lastRequestAgeMs");
  }
  w.fieldUint("bluetooth", clients.bleClients);  // 1.3: authenticated BLE client
  w.endObject();
  w.endObject();

  w.key("errors");
  w.beginObject();
  w.fieldUint("warnings", s.errorStats.warnings);
  w.fieldUint("errors", s.errorStats.errors);
  w.fieldUint("criticals", s.errorStats.criticals);
  w.key("recent");
  w.beginArray();
  const size_t n = (s.recentErrorCount < kApiRecentErrors) ? s.recentErrorCount : kApiRecentErrors;
  for (size_t i = 0; i < n; ++i) {
    const ErrorRecord& r = s.recentErrors[i];
    w.beginObject();
    w.fieldUint("sequence", r.sequence);
    w.fieldUint("timeMs", r.timeMs);
    w.fieldString("source", ErrorManager::sourceName(r.source));
    w.fieldString("severity", ErrorManager::severityName(r.severity));
    w.fieldString("event", ErrorManager::eventName(r.event));
    w.fieldUint("code", r.code);
    w.fieldString("codeName", errorCodeName(r.source, r.code));
    w.endObject();
  }
  w.endArray();
  w.endObject();

  w.endObject();
}

void writeNetworkJson(JsonWriter& w, const NetworkInfo& info, const NetworkStatus& status) {
  w.beginObject();
  w.fieldString("mode", networkModeName(info.mode));
  if (info.manualSlot >= 0) {
    w.fieldInt("manualSlot", info.manualSlot);
  } else {
    w.fieldNull("manualSlot");
  }
  writeNetworkStatus(w, status);

  w.key("saved");
  w.beginArray();
  const size_t saved = (info.savedCount < NetworkStore::kMaxNetworks) ? info.savedCount
                                                                      : NetworkStore::kMaxNetworks;
  for (size_t i = 0; i < saved; ++i) {
    const SavedNetwork& n = info.saved[i];
    w.beginObject();
    w.fieldUint("slot", n.slot);
    w.fieldString("ssid", n.ssid);
    w.fieldBool("phoneHotspot", n.phoneHotspot);
    w.fieldBool("open", n.open);
    w.fieldUint("successes", n.successes);
    w.fieldBool("current", status.currentSlot == static_cast<int>(n.slot));
    const NetworkQuality& q = info.savedQuality[i];
    if (q.known) {
      w.key("gateway");
      w.beginObject();
      w.fieldUint("latencyMs", q.latencyMs);
      w.fieldUint("lossPercent", q.lossPercent);
      w.endObject();
    } else {
      w.fieldNull("gateway");
    }
    if (info.savedScored[i]) {
      w.fieldInt("score", info.savedScore[i]);
    } else {
      w.fieldNull("score");
    }
    w.endObject();
  }
  w.endArray();

  w.key("scan");
  w.beginObject();
  w.fieldUint("id", info.scanId);
  w.key("networks");
  w.beginArray();
  const size_t scanned = (info.scanCount < NetworkSupervisor::kMaxScanEntries)
                             ? info.scanCount
                             : NetworkSupervisor::kMaxScanEntries;
  for (size_t i = 0; i < scanned; ++i) {
    const NetworkScanEntry& e = info.scan[i];
    char ssid[sizeof(e.ssid)];
    memcpy(ssid, e.ssid, sizeof(ssid));
    ssid[sizeof(ssid) - 1] = '\0';
    bool isSaved = false;
    for (size_t j = 0; j < saved; ++j) {
      if (strcmp(info.saved[j].ssid, ssid) == 0) {
        isSaved = true;
        break;
      }
    }
    w.beginObject();
    w.fieldString("ssid", ssid);
    w.fieldInt("rssiDbm", e.rssi);
    w.fieldUint("channel", e.channel);
    w.fieldBool("secured", e.secured);
    w.fieldBool("saved", isSaved);
    w.endObject();
  }
  w.endArray();
  w.endObject();
  w.endObject();
}

void writePhotoJson(JsonWriter& w, uint32_t sequence, const char* name, uint32_t sizeBytes,
                    const StorageMediaMeta& meta) {
  w.beginObject();
  w.fieldUint("id", sequence);
  w.fieldString("name", name);
  w.fieldUint("sizeBytes", sizeBytes);
  writeMediaMeta(w, meta);
  w.endObject();
}

namespace {

void writePageFields(JsonWriter& w, const ListPage& page) {
  if (page.before != 0) {
    w.fieldUint("before", page.before);
  } else {
    w.fieldNull("before");
  }
  if (page.afterMode) {
    w.fieldUint("after", page.after);
  } else {
    w.fieldNull("after");
  }
  w.fieldUint("limit", page.limit);
}

}  // namespace

const char* checkListPaging(MediaKind kind, bool hasBefore, bool beforeValid, uint32_t before,
                            bool hasAfter, bool afterValid, uint32_t after, ListPage& page) {
  const bool photo = kind == MediaKind::Photo;
  if (hasBefore && !beforeValid) {
    return photo ? "before must be a photo id (1-999999)" : "before must be a video id (1-999999)";
  }
  if (hasAfter && !afterValid) {
    return photo ? "after must be a photo id (0-999999)" : "after must be a video id (0-999999)";
  }
  if (hasBefore && hasAfter) {
    return "before and after cannot be combined";
  }
  page.before = hasBefore ? before : 0;
  page.afterMode = hasAfter;
  page.after = hasAfter ? after : 0;
  return nullptr;
}

void writePhotoListJson(JsonWriter& w, const StorageImageInfo* photos, size_t count,
                        uint32_t total, const ListPage& page, bool more) {
  w.beginObject();
  w.fieldUint("total", total);
  w.fieldUint("offset", 0);  // v1 compatibility: paging uses "before"
  writePageFields(w, page);
  w.fieldBool("more", more);
  w.key("photos");
  w.beginArray();
  for (size_t i = 0; photos != nullptr && i < count; ++i) {
    writePhotoJson(w, photos[i].sequence, photos[i].name, photos[i].sizeBytes, photos[i].meta);
  }
  w.endArray();
  w.endObject();
}

void writeVideoListJson(JsonWriter& w, const StorageVideoInfo* videos, size_t count,
                        uint32_t total, const ListPage& page, bool more) {
  w.beginObject();
  w.fieldUint("total", total);
  writePageFields(w, page);
  w.fieldBool("more", more);
  w.key("videos");
  w.beginArray();
  for (size_t i = 0; videos != nullptr && i < count; ++i) {
    const StorageVideoInfo& v = videos[i];
    w.beginObject();
    w.fieldUint("id", v.sequence);
    w.fieldString("name", v.name);
    w.fieldUint("sizeBytes", v.sizeBytes);
    w.fieldUint("width", v.width);
    w.fieldUint("height", v.height);
    w.fieldUint("frames", v.frames);
    w.fieldUint("durationMs", v.durationMs);
    w.fieldString("format", "avi-mjpeg");
    writeMediaMeta(w, v.meta);
    w.endObject();
  }
  w.endArray();
  w.endObject();
}

void writeEventJson(JsonWriter& w, const ApiEvent& e) {
  char text[kApiEventTextLength + 1];
  memcpy(text, e.text, sizeof(text));
  text[sizeof(text) - 1] = '\0';

  w.beginObject();
  w.fieldString("event", apiEventName(e.type));
  w.fieldUint("timeMs", e.timeMs);
  w.fieldString("source", apiEventSourceName(e.source));
  switch (e.type) {
    case ApiEventType::WifiConnected:
    case ApiEventType::WifiDisconnected:
      w.fieldString("ssid", text);
      break;
    case ApiEventType::CaptureComplete:
      w.key("photo");
      writePhotoJson(w, static_cast<uint32_t>(e.value0), text, static_cast<uint32_t>(e.value1),
                     e.media);
      break;
    case ApiEventType::CaptureFailed:
      w.fieldString("stage", e.value0 == 0 ? "camera" : "save");
      w.fieldString("code", e.value0 == 0 ? cameraErrorName(static_cast<CameraError>(e.code))
                                          : storageResultName(static_cast<StorageResult>(e.code)));
      break;
    case ApiEventType::AnalyzeMedia:
      if (e.value0 > 0) {
        w.fieldUint("photoId", static_cast<uint32_t>(e.value0));
      } else {
        w.fieldNull("photoId");
      }
      if (e.value1 > 0) {
        w.fieldUint("videoId", static_cast<uint32_t>(e.value1));
      } else {
        w.fieldNull("videoId");
      }
      w.fieldUint("requestId", static_cast<uint32_t>(e.value2 < 0 ? 0 : e.value2));
      {
        // Random per boot: deviceId + bootId + requestId names one request
        // across restarts.
        char bootId[9];
        formatBootId(static_cast<uint32_t>(e.value3), bootId);
        w.fieldString("bootId", bootId);
      }
      break;
    case ApiEventType::DisplayPageRequest:
      w.fieldUint("answerId", static_cast<uint32_t>(e.value0));
      w.fieldUint("page", static_cast<uint32_t>(e.value1 < 0 ? 0 : e.value1));
      w.fieldInt("direction", e.value2);
      break;
    case ApiEventType::VideoStopping:
      w.fieldUint("elapsedMs", static_cast<uint32_t>(e.value0 < 0 ? 0 : e.value0));
      break;
    case ApiEventType::DisplayUpdate:
      w.fieldBool("cleared", e.value1 != 0);
      w.fieldString("text", text);
      w.fieldUint("pages", static_cast<uint32_t>(e.value0 < 0 ? 0 : e.value0));
      break;
    case ApiEventType::StorageError:
      w.fieldString("code", storageResultName(static_cast<StorageResult>(e.code)));
      break;
    case ApiEventType::EncoderRotation:
      w.fieldInt("delta", e.value0);
      w.fieldInt("position", e.value1);
      break;
    case ApiEventType::EncoderClick:
    case ApiEventType::EncoderLongPress:
      break;
    case ApiEventType::VideoStarted:
      w.fieldUint("durationMs", static_cast<uint32_t>(e.value0));
      break;
    case ApiEventType::VideoComplete:
      w.key("video");
      w.beginObject();
      w.fieldUint("id", static_cast<uint32_t>(e.value0));
      w.fieldString("name", text);
      w.fieldUint("sizeBytes", static_cast<uint32_t>(e.value1));
      w.fieldUint("durationMs", static_cast<uint32_t>(e.value2));
      w.fieldUint("frames", static_cast<uint32_t>(e.value3));
      writeMediaMeta(w, e.media);
      w.endObject();
      break;
    case ApiEventType::VideoFailed:
      w.fieldString("stage", e.value0 == 0 ? "camera" : "storage");
      w.fieldString("code", e.value0 == 0 ? cameraErrorName(static_cast<CameraError>(e.code))
                                          : storageResultName(static_cast<StorageResult>(e.code)));
      break;
  }
  w.endObject();
}

const char* readTextPaging(const char* json, size_t length, TextPaging& paging) {
  memset(&paging, 0, sizeof(paging));
  int64_t answerId = 0;
  if (!JsonReader::getInt(json, length, "answerId", answerId)) {
    return nullptr;  // ordinary text
  }
  if (answerId < 1 || answerId > 0x7FFFFFFF) {
    return "answerId must be 1-2147483647";
  }
  int64_t first = 0;
  int64_t total = 0;
  int64_t page = 0;
  JsonReader::getInt(json, length, "firstPage", first);
  if (!JsonReader::getInt(json, length, "totalPages", total)) {
    return "totalPages is required with answerId";
  }
  if (!JsonReader::getInt(json, length, "page", page)) {
    page = first;
  }
  if (total < 1 || total > kApiMaxAnswerPages || first < 0 || first >= total || page < first ||
      page >= total) {
    return "firstPage <= page < totalPages <= 2000 is required";
  }
  bool manual = true;
  JsonReader::getBool(json, length, "manual", manual);
  paging.answerId = static_cast<uint32_t>(answerId);
  paging.firstPage = static_cast<uint16_t>(first);
  paging.totalPages = static_cast<uint16_t>(total);
  paging.initialPage = static_cast<uint16_t>(page);
  paging.manual = manual;
  return nullptr;
}

const char* readDisplayRequestId(const char* json, size_t length, uint32_t& requestId) {
  requestId = 0;
  int64_t value = 0;
  if (!JsonReader::getInt(json, length, "requestId", value)) {
    return nullptr;  // absent: not an answer to a known request
  }
  if (value < 1 || value > 0x7FFFFFFF) {
    return "requestId must be 1-2147483647";
  }
  requestId = static_cast<uint32_t>(value);
  return nullptr;
}

void formatBootId(uint32_t bootId, char (&out)[9]) {
  formatHex8(bootId, out);
}

void writeHelloJson(JsonWriter& w, uint32_t nowMs, const char* deviceId,
                    const DeviceSnapshot* snapshot) {
  w.beginObject();
  w.fieldString("event", "DEVICE_CONNECTED");
  w.fieldUint("timeMs", nowMs);
  w.fieldString("source", "device");
  w.fieldUint("apiVersion", kApiVersion);
  w.fieldString("firmware", config::kFirmwareVersion);
  writeOptionalString(w, "deviceId", deviceId);
  writeCardIdField(w, snapshot);
  writeBootIdField(w, snapshot);
  w.endObject();
}

void writeInfoFields(JsonWriter& w, bool paired, const char* deviceId,
                     const DeviceSnapshot* snapshot, uint32_t nowMs) {
  w.fieldString("name", "VisionX V1");
  w.fieldUint("apiVersion", kApiVersion);
  w.fieldString("firmware", config::kFirmwareVersion);
  w.fieldBool("authRequired", true);
  w.fieldBool("pairingCodeExists", paired);
  writeOptionalString(w, "deviceId", deviceId);
  writeCardIdField(w, snapshot);
  writeBootIdField(w, snapshot);
  w.fieldUint("displayWindowPages", kApiDisplayWindowPages);
  w.fieldUint("displayTextMaxBytes", kApiMaxTextLength);
  writeTime(w, snapshot, nowMs);
  w.key("features");
  w.beginArray();
  for (size_t i = 0; i < sizeof(kApiFeatures) / sizeof(kApiFeatures[0]); ++i) {
    w.string(kApiFeatures[i]);
  }
  w.endArray();
}

void writeErrorJson(JsonWriter& w, const char* code, const char* message) {
  w.beginObject();
  w.key("error");
  w.beginObject();
  w.fieldString("code", code);
  w.fieldString("message", message);
  w.endObject();
  w.endObject();
}

// ---- Small response documents ----

void writeInfoJson(JsonWriter& w, bool paired, const char* deviceId,
                   const DeviceSnapshot* snapshot, uint32_t nowMs) {
  w.beginObject();
  writeInfoFields(w, paired, deviceId, snapshot, nowMs);
  w.endObject();
}

void writeRootJson(JsonWriter& w) {
  w.beginObject();
  w.fieldString("name", "VisionX V1");
  w.fieldUint("apiVersion", kApiVersion);
  w.fieldString("info", "/api/info");
  w.endObject();
}

void writeCaptureJson(JsonWriter& w, uint32_t id, const char* name, uint32_t sizeBytes,
                      const StorageMediaMeta& meta) {
  w.beginObject();
  w.key("photo");
  writePhotoJson(w, id, name, sizeBytes, meta);
  w.endObject();
}

void writeDisplayResultJson(JsonWriter& w, bool cleared, uint32_t pages, bool truncatedOnDisplay) {
  w.beginObject();
  w.fieldBool("ok", true);
  w.fieldBool("cleared", cleared);
  w.fieldUint("pages", pages);
  w.fieldBool("truncatedOnDisplay", truncatedOnDisplay);
  w.endObject();
}

void writeBitmapResultJson(JsonWriter& w, uint32_t pages) {
  w.beginObject();
  w.fieldBool("ok", true);
  w.fieldUint("pages", pages);
  w.endObject();
}

void writeVideoStartJson(JsonWriter& w, uint32_t durationMs) {
  w.beginObject();
  w.fieldBool("recording", true);
  w.fieldUint("durationMs", durationMs);
  w.endObject();
}

void writeOkJson(JsonWriter& w) {
  w.beginObject();
  w.fieldBool("ok", true);
  w.endObject();
}

void writePairShowJson(JsonWriter& w, uint32_t shownForMs) {
  w.beginObject();
  w.fieldUint("shownForMs", shownForMs);
  w.endObject();
}

void writeNetworkModeJson(JsonWriter& w, NetworkMode mode, int64_t slot) {
  w.beginObject();
  w.fieldBool("ok", true);
  w.fieldString("mode", networkModeName(mode));
  if (mode == NetworkMode::Manual) {
    w.fieldInt("manualSlot", slot);
  } else {
    w.fieldNull("manualSlot");
  }
  w.endObject();
}

const ApiStatusError kErrorUnauthorized = {
    "401 Unauthorized", "Unauthorized",
    "Pair this dashboard: enter the pairing code shown on the glasses"};
const ApiStatusError kErrorTooManyAttempts = {
    "429 Too Many Requests", "TooManyAttempts",
    "Too many wrong pairing codes from this computer; try again later"};
const ApiStatusError kErrorNotPaired = {"503 Service Unavailable", "NotPaired",
                                        "The glasses have no pairing code yet"};
const ApiStatusError kErrorPairShownRecently = {
    "429 Too Many Requests", "TooManyRequests",
    "The code was shown moments ago; look at the glasses"};
const ApiStatusError kErrorStarting = {"503 Service Unavailable", "Starting",
                                       "The device is starting"};
const ApiStatusError kErrorRangeNotSatisfiable = {"416 Range Not Satisfiable",
                                                  "RangeNotSatisfiable",
                                                  "The range starts past the end of the file"};
const ApiStatusError kErrorPayloadTooLarge = {"413 Payload Too Large", "PayloadTooLarge",
                                              "The request body is too large"};
const ApiStatusError kErrorTextTooLong = {"413 Payload Too Large", "TextTooLong",
                                          "text is limited to 480 bytes"};
const ApiStatusError kErrorTextOnErrorScreen = {
    "409 Conflict", "ErrorScreenActive",
    "The OLED shows an error screen; text is shown after recovery"};

bool parseDisplayRequest(const char* body, size_t length, ApiRequest& request,
                         ApiStatusError& error) {
  request.type = ApiRequestType::ShowText;
  bool truncated = false;
  if (!JsonReader::getString(body, length, "text", request.text, sizeof(request.text),
                             &truncated)) {
    error = {"400 Bad Request", "InvalidArgument",
             "The body must be a JSON object with a \"text\" string"};
    return false;
  }
  if (truncated) {
    error = kErrorTextTooLong;
    return false;
  }
  int64_t duration = 0;
  if (JsonReader::getInt(body, length, "durationMs", duration) &&
      (duration < 0 || duration > static_cast<int64_t>(kApiMaxDisplayDurationMs))) {
    error = {"400 Bad Request", "InvalidArgument",
             "durationMs must be 0 (until replaced) to 600000"};
    return false;
  }
  const char* pagingError = readTextPaging(body, length, request.paging);
  if (pagingError != nullptr) {
    error = {"400 Bad Request", "InvalidArgument", pagingError};
    return false;
  }
  const char* requestIdError = readDisplayRequestId(body, length, request.requestId);
  if (requestIdError != nullptr) {
    error = {"400 Bad Request", "InvalidArgument", requestIdError};
    return false;
  }
  if (request.text[0] == '\0') {
    request.type = ApiRequestType::ClearText;
  }
  request.arg0 = static_cast<uint32_t>(duration);
  return true;
}

}  // namespace visionx
// END OF FILE: lib/ApiFormat/ApiJson.cpp

// ================================================================================================
// FILE: lib/ApiFormat/HttpRange.cpp
// ================================================================================================
// VisionX V1 - Range header parsing for the media downloads. Pure C++11.

namespace visionx {

namespace {

bool isSpace(char c) {
  return c == ' ' || c == '\t';
}

// Decimal digits [p, end) into out; false if empty, not digits, or more than
// 18 digits (well beyond any file size, and no overflow possible).
bool parseNumber(const char* p, const char* end, uint64_t& out) {
  if (p == end || end - p > 18) {
    return false;
  }
  uint64_t v = 0;
  for (; p != end; ++p) {
    if (*p < '0' || *p > '9') {
      return false;
    }
    v = v * 10 + static_cast<uint64_t>(*p - '0');
  }
  out = v;
  return true;
}

}  // namespace

ByteRangeRequest parseRangeHeader(const char* header, size_t length) {
  ByteRangeRequest none = {false, 0, false, 0};
  if (header == nullptr) {
    return none;
  }
  size_t n = 0;
  while (n < length && header[n] != '\0') {
    ++n;
  }
  const char* p = header;
  const char* end = header + n;
  while (p != end && isSpace(*p)) {
    ++p;
  }
  while (end != p && isSpace(end[-1])) {
    --end;
  }
  // The unit, case-insensitively (RFC 9110: range units are case-insensitive).
  const char unit[] = "bytes=";
  for (size_t i = 0; i < sizeof(unit) - 1; ++i, ++p) {
    if (p == end) {
      return none;
    }
    char c = *p;
    if (c >= 'A' && c <= 'Z') {
      c = static_cast<char>(c - 'A' + 'a');
    }
    if (c != unit[i]) {
      return none;
    }
  }
  const char* dash = p;
  while (dash != end && *dash != '-') {
    if (*dash == ',') {
      return none;  // several ranges
    }
    ++dash;
  }
  if (dash == end) {
    return none;
  }
  ByteRangeRequest r = {true, 0, false, 0};
  if (!parseNumber(p, dash, r.first)) {
    return none;  // includes the suffix form "bytes=-N"
  }
  const char* tail = dash + 1;
  if (tail == end) {
    return r;  // bytes=N-
  }
  if (!parseNumber(tail, end, r.last)) {
    return none;  // junk or a further range after a comma
  }
  r.hasLast = true;
  return r;
}

ByteRangeResult resolveByteRange(const ByteRangeRequest& request, uint32_t totalSize,
                                 uint32_t& first, uint32_t& last) {
  first = 0;
  last = 0;
  if (!request.present) {
    return ByteRangeResult::Full;
  }
  if (request.first >= totalSize || (request.hasLast && request.last < request.first)) {
    return ByteRangeResult::Unsatisfiable;
  }
  first = static_cast<uint32_t>(request.first);
  last = (request.hasLast && request.last < totalSize) ? static_cast<uint32_t>(request.last)
                                                        : totalSize - 1;
  return ByteRangeResult::Partial;
}

}  // namespace visionx
// END OF FILE: lib/ApiFormat/HttpRange.cpp

// ================================================================================================
// FILE: lib/DeviceAuth/DeviceAuth.cpp
// ================================================================================================
// VisionX V1 - Module 23: DeviceAuth. Pure C++11.

#include <string.h>


namespace visionx {

constexpr size_t DeviceAuth::kTokenLength;
constexpr size_t DeviceAuth::kFormattedLength;
constexpr size_t DeviceAuth::kMaxPresentedLength;
constexpr size_t DeviceAuth::kClientSlots;
constexpr uint8_t DeviceAuth::kFreeAttempts;
constexpr uint32_t DeviceAuth::kBaseLockoutMs;
constexpr uint32_t DeviceAuth::kMaxLockoutMs;

DeviceAuth::DeviceAuth(ITokenStorage* storage, IRandomSource* random)
    : storage_(storage), random_(random), hasToken_(false) {
  memset(token_, 0, sizeof(token_));
  memset(clients_, 0, sizeof(clients_));
}

DeviceAuth::~DeviceAuth() {
  secureZero(token_, sizeof(token_));
}

void DeviceAuth::begin() {
  hasToken_ = false;
  secureZero(token_, sizeof(token_));
  if (storage_ == nullptr) {
    return;
  }
  char loaded[kMaxPresentedLength + 1];
  memset(loaded, 0, sizeof(loaded));
  if (storage_->load(loaded, sizeof(loaded)) && isValidToken(loaded)) {
    memcpy(token_, loaded, kTokenLength);
    token_[kTokenLength] = '\0';
    hasToken_ = true;
  }
  secureZero(loaded, sizeof(loaded));
}

bool DeviceAuth::hasToken() const {
  return hasToken_;
}

void DeviceAuth::createToken(char (&out)[kTokenLength + 1]) {
  uint8_t bytes[kTokenLength];
  if (random_ != nullptr) {
    random_->fill(bytes, sizeof(bytes));
  } else {
    memset(bytes, 0, sizeof(bytes));
  }
  for (size_t i = 0; i < kTokenLength; ++i) {
    out[i] = readableCharacter(bytes[i]);  // 5 uniform bits per character
  }
  out[kTokenLength] = '\0';
  secureZero(bytes, sizeof(bytes));
}

bool DeviceAuth::persist(const char* token) {
  return storage_ != nullptr && isValidToken(token) && storage_->save(token);
}

bool DeviceAuth::apply(const char* token) {
  if (!isValidToken(token)) {
    return false;
  }
  memcpy(token_, token, kTokenLength);
  token_[kTokenLength] = '\0';
  hasToken_ = true;
  memset(clients_, 0, sizeof(clients_));
  return true;
}

bool DeviceAuth::formatted(char (&out)[kFormattedLength + 1]) const {
  if (!hasToken_) {
    return false;
  }
  size_t n = 0;
  for (size_t i = 0; i < kTokenLength; ++i) {
    if (i != 0 && i % 4 == 0) {
      out[n++] = '-';
    }
    out[n++] = token_[i];
  }
  out[n] = '\0';
  return true;
}

bool DeviceAuth::normalize(const char* presented, size_t length, char (&out)[kTokenLength + 1]) {
  if (presented == nullptr || length > kMaxPresentedLength) {
    return false;
  }
  size_t n = 0;
  for (size_t i = 0; i < length; ++i) {
    char c = presented[i];
    if (c == '-' || c == ' ') {
      continue;
    }
    if (c >= 'a' && c <= 'z') {
      c = static_cast<char>(c - 'a' + 'A');
    }
    if (n == kTokenLength || !isReadableCharacter(c)) {
      return false;
    }
    out[n++] = c;
  }
  out[n] = '\0';
  return n == kTokenLength;
}

bool DeviceAuth::isValidToken(const char* token) {
  if (token == nullptr) {
    return false;
  }
  for (size_t i = 0; i < kTokenLength; ++i) {
    if (!isReadableCharacter(token[i])) {
      return false;
    }
  }
  return token[kTokenLength] == '\0';
}

DeviceAuth::ClientRecord* DeviceAuth::recordFor(uint32_t clientId, uint32_t nowMs, bool create) {
  ClientRecord* oldest = &clients_[0];
  for (size_t i = 0; i < kClientSlots; ++i) {
    ClientRecord& r = clients_[i];
    if (r.used && r.clientId == clientId) {
      return &r;
    }
    if (!r.used) {
      oldest = &r;
    } else if (oldest->used &&
               static_cast<uint32_t>(nowMs - r.lastSeenMs) >
                   static_cast<uint32_t>(nowMs - oldest->lastSeenMs)) {
      oldest = &r;
    }
  }
  if (!create) {
    return nullptr;
  }
  // A free slot, or the least recently seen client. A client still locked
  // out is only replaced when every slot is in use.
  memset(oldest, 0, sizeof(*oldest));
  oldest->used = true;
  oldest->clientId = clientId;
  return oldest;
}

uint32_t DeviceAuth::retryAfterMs(uint32_t clientId, uint32_t nowMs) const {
  for (size_t i = 0; i < kClientSlots; ++i) {
    const ClientRecord& r = clients_[i];
    if (r.used && r.clientId == clientId && r.lockMs != 0) {
      const uint32_t elapsed = nowMs - r.lockStartMs;
      if (elapsed < r.lockMs) {
        return r.lockMs - elapsed;
      }
    }
  }
  return 0;
}

AuthCheck DeviceAuth::check(const char* presented, size_t length, uint32_t clientId,
                            uint32_t nowMs) {
  if (!hasToken_) {
    return AuthCheck::NoToken;
  }
  // An expired lockout is cleared, so its elapsed-time check cannot match
  // again when millis() wraps (every 49.7 days).
  ClientRecord* existing = recordFor(clientId, nowMs, false);
  if (existing != nullptr && existing->lockMs != 0 &&
      static_cast<uint32_t>(nowMs - existing->lockStartMs) >= existing->lockMs) {
    existing->lockMs = 0;
  }
  if (retryAfterMs(clientId, nowMs) != 0) {
    return AuthCheck::LockedOut;  // not compared while locked out
  }
  if (presented == nullptr || length == 0) {
    return AuthCheck::Missing;
  }
  char candidate[kTokenLength + 1];
  const bool wellFormed = normalize(presented, length, candidate);
  // Constant-time comparison over the full length.
  uint8_t diff = wellFormed ? 0 : 1;
  for (size_t i = 0; i < kTokenLength; ++i) {
    diff = static_cast<uint8_t>(diff | (static_cast<uint8_t>(wellFormed ? candidate[i] : 0) ^
                                        static_cast<uint8_t>(token_[i])));
  }
  secureZero(candidate, sizeof(candidate));

  if (diff == 0) {
    ClientRecord* r = recordFor(clientId, nowMs, false);
    if (r != nullptr) {
      memset(r, 0, sizeof(*r));
    }
    return AuthCheck::Ok;
  }
  ClientRecord* r = recordFor(clientId, nowMs, true);
  r->lastSeenMs = nowMs;
  if (r->failures != UINT8_MAX) {
    ++r->failures;
  }
  if (r->failures > kFreeAttempts) {
    const uint8_t steps = static_cast<uint8_t>(r->failures - kFreeAttempts - 1);
    uint32_t lockout = kBaseLockoutMs;
    for (uint8_t i = 0; i < steps && lockout < kMaxLockoutMs; ++i) {
      lockout *= 2;
    }
    if (lockout > kMaxLockoutMs) {
      lockout = kMaxLockoutMs;
    }
    r->lockStartMs = nowMs;
    r->lockMs = lockout;  // at least kBaseLockoutMs, so never 0 here
  }
  return AuthCheck::Invalid;
}

}  // namespace visionx
// END OF FILE: lib/DeviceAuth/DeviceAuth.cpp

// ================================================================================================
// FILE: lib/DeviceAuth/EspAuthStorage.cpp
// ================================================================================================
// VisionX V1 - Module 23: NVS token storage and hardware randomness (ESP32 only).
#if defined(ARDUINO_ARCH_ESP32)


#include <Preferences.h>

#include "freertos/FreeRTOS.h"

#include "esp_random.h"

namespace visionx {

namespace {
const char kAuthNamespace[] = "vx_auth";
const char kAuthKey[] = "token";
portMUX_TYPE gAuthLock = portMUX_INITIALIZER_UNLOCKED;
}  // namespace

void authLockEnter() {
  portENTER_CRITICAL(&gAuthLock);
}

void authLockExit() {
  portEXIT_CRITICAL(&gAuthLock);
}

bool PreferencesTokenStorage::load(char* out, size_t capacity) {
  Preferences prefs;
  if (!prefs.begin(kAuthNamespace, true)) {
    return false;  // namespace not created yet
  }
  const size_t n = prefs.getString(kAuthKey, out, capacity);
  prefs.end();
  return n > 0;
}

bool PreferencesTokenStorage::save(const char* token) {
  Preferences prefs;
  if (!prefs.begin(kAuthNamespace, false)) {
    return false;
  }
  const bool ok = prefs.putString(kAuthKey, token) > 0;
  prefs.end();
  return ok;
}

void EspRandomSource::fill(uint8_t* buffer, size_t length) {
  esp_fill_random(buffer, length);
}

}  // namespace visionx

#endif  // ARDUINO_ARCH_ESP32
// END OF FILE: lib/DeviceAuth/EspAuthStorage.cpp

// ================================================================================================
// FILE: lib/HttpApi/HttpApi.cpp
// ================================================================================================
// VisionX V1 - Module 21: HttpApi, ESP32 implementation (esp_http_server).
#if defined(ARDUINO_ARCH_ESP32)


#include <stdio.h>
#include <string.h>
#include <unistd.h>

#include "esp_http_server.h"
#include "esp_netif.h"
#include "esp_timer.h"
#include "freertos/FreeRTOS.h"
#include "lwip/sockets.h"

namespace visionx {

constexpr uint8_t HttpApi::kMaxWebSocketClients;
constexpr uint32_t HttpApi::kRequestTimeoutMs;
constexpr uint32_t HttpApi::kCaptureTimeoutMs;
constexpr uint32_t HttpApi::kAuthTimeoutMs;

namespace {

const size_t kChunkSize = 8192;
const size_t kJsonSize = 8192;  // a full 50-photo v2 listing is about 7 KB
const size_t kEventJsonSize = 512;
const size_t kBodySize = 1536;
const uint32_t kMaxListLimit = 50;
const uint32_t kDefaultListLimit = 12;
const char kPhotoUriPrefix[] = "/api/photos/";
const char kVideoUriPrefix[] = "/api/videos/";
const uint32_t kMaxVideoLimit = 20;
const uint32_t kDefaultVideoLimit = 10;

// Buffers of the server task. Handlers and queued work run in that one task,
// one at a time, so each buffer has a single user.
uint8_t gChunk[kChunkSize];
char gJson[kJsonSize];
char gEventJson[kEventJsonSize];
char gBody[kBodySize];
StorageImageInfo gPhotos[kMaxListLimit];
StorageVideoInfo gVideos[kMaxVideoLimit];
NetworkInfo gNetworkInfo;
DeviceSnapshot gSnapshot;
ApiRequest gRequest;
char gEtag[32];
char gDisposition[64];
char gContentRange[48];  // "bytes 4294967294-4294967294/4294967295"

char gRetryAfter[12];

HttpApi* gInstance = nullptr;  // for the server's close callback
portMUX_TYPE gWorkLock = portMUX_INITIALIZER_UNLOCKED;

uint32_t uptimeMs() {
  return static_cast<uint32_t>(esp_timer_get_time() / 1000);
}

bool parseUint(const char* s, uint32_t maxValue, uint32_t& out) {
  if (s == nullptr || *s == '\0') {
    return false;
  }
  uint64_t v = 0;
  for (const char* p = s; *p != '\0'; ++p) {
    if (*p < '0' || *p > '9') {
      return false;
    }
    v = v * 10 + static_cast<uint64_t>(*p - '0');
    if (v > maxValue) {
      return false;
    }
  }
  out = static_cast<uint32_t>(v);
  return true;
}

// The configured origin string matching the request's Origin header, or null.
const char* allowedOrigin(httpd_req_t* r) {
  char origin[96];
  if (httpd_req_get_hdr_value_str(r, "Origin", origin, sizeof(origin)) != ESP_OK) {
    return nullptr;
  }
  for (size_t i = 0; i < sizeof(config::kDashboardOrigins) / sizeof(config::kDashboardOrigins[0]);
       ++i) {
    if (strcmp(origin, config::kDashboardOrigins[i]) == 0) {
      return config::kDashboardOrigins[i];  // static string: safe for set_hdr
    }
  }
  return nullptr;
}

// No Origin (a non-browser client), a configured origin, or the device's own
// origin (Origin == "http://" + Host).
bool originAcceptable(httpd_req_t* r) {
  char origin[96];
  if (httpd_req_get_hdr_value_str(r, "Origin", origin, sizeof(origin)) != ESP_OK) {
    return httpd_req_get_hdr_value_len(r, "Origin") == 0;
  }
  if (allowedOrigin(r) != nullptr) {
    return true;
  }
  char host[64];
  if (httpd_req_get_hdr_value_str(r, "Host", host, sizeof(host)) != ESP_OK) {
    return false;
  }
  return strncmp(origin, "http://", 7) == 0 && strcmp(origin + 7, host) == 0;
}

void allowCors(httpd_req_t* r) {
  const char* origin = allowedOrigin(r);
  if (origin != nullptr) {
    httpd_resp_set_hdr(r, "Access-Control-Allow-Origin", origin);
  }
  httpd_resp_set_hdr(r, "Vary", "Origin");
}

// IPv4 address (lwIP byte order) of a socket address, IPv4-mapped IPv6
// included; 0 if it has none.
uint32_t ipv4Of(const struct sockaddr_storage& address) {
  uint32_t ip = 0;
  if (address.ss_family == AF_INET) {
    ip = reinterpret_cast<const struct sockaddr_in*>(&address)->sin_addr.s_addr;
  } else if (address.ss_family == AF_INET6) {
    memcpy(&ip, &reinterpret_cast<const struct sockaddr_in6*>(&address)->sin6_addr.s6_addr[12], 4);
  }
  return ip;
}

// The client's address: used only as the rate-limit key.
uint32_t peerIpv4(int fd) {
  struct sockaddr_storage address;
  socklen_t length = sizeof(address);
  if (getpeername(fd, reinterpret_cast<struct sockaddr*>(&address), &length) != 0) {
    return 0;
  }
  return ipv4Of(address);
}

// True only for a request that reached the device through the setup access
// point (the socket's local address is the AP interface's address). Joining
// that WPA2 network needs the passphrase shown on the glasses, which is what
// authorizes website provisioning.
bool viaSetupNetwork(httpd_req_t* r) {
  struct sockaddr_storage address;
  socklen_t length = sizeof(address);
  if (getsockname(httpd_req_to_sockfd(r), reinterpret_cast<struct sockaddr*>(&address),
                  &length) != 0) {
    return false;
  }
  const uint32_t local = ipv4Of(address);
  esp_netif_t* ap = esp_netif_get_handle_from_ifkey("WIFI_AP_DEF");
  esp_netif_ip_info_t info;
  return local != 0 && ap != nullptr && esp_netif_get_ip_info(ap, &info) == ESP_OK &&
         info.ip.addr == local;
}

esp_err_t sendError(httpd_req_t* r, const char* status, const char* code, const char* message) {
  char buffer[320];
  JsonWriter w(buffer, sizeof(buffer));
  writeErrorJson(w, code, message);
  allowCors(r);
  httpd_resp_set_status(r, status);
  httpd_resp_set_type(r, "application/json; charset=utf-8");
  httpd_resp_set_hdr(r, "Cache-Control", "no-store");
  const char* body = w.ok() ? w.c_str() : "{\"error\":{\"code\":\"Internal\",\"message\":\"\"}}";
  return httpd_resp_send(r, body, HTTPD_RESP_USE_STRLEN);
}

esp_err_t sendError(httpd_req_t* r, const ApiStatusError& e) {
  return sendError(r, e.httpStatus, e.code, e.message);
}

esp_err_t sendJson(httpd_req_t* r, const JsonWriter& w, const char* status = "200 OK") {
  if (!w.ok()) {
    return sendError(r, "500 Internal Server Error", "ResponseTooLarge",
                     "The response did not fit the device's buffer");
  }
  allowCors(r);
  httpd_resp_set_status(r, status);
  httpd_resp_set_type(r, "application/json; charset=utf-8");
  httpd_resp_set_hdr(r, "Cache-Control", "no-store");
  return httpd_resp_send(r, w.c_str(), static_cast<ssize_t>(w.length()));
}

// The error response for a bridge result that is not Ok.
esp_err_t sendStatusError(httpd_req_t* r, ApiStatus status) {
  const ApiStatusError e = apiStatusError(status);
  return sendError(r, e.httpStatus, e.code, e.message);
}

// Reads the whole request body into gBody (terminated). On failure the
// response has already been sent (or the connection is to be closed).
bool readBody(httpd_req_t* r, size_t& length, esp_err_t& result) {
  if (r->content_len >= kBodySize) {
    result = sendError(r, kErrorPayloadTooLarge);
    return false;
  }
  size_t got = 0;
  int timeouts = 0;
  while (got < r->content_len) {
    const int n = httpd_req_recv(r, gBody + got, r->content_len - got);
    if (n == HTTPD_SOCK_ERR_TIMEOUT && ++timeouts < 3) {
      continue;
    }
    if (n <= 0) {
      result = ESP_FAIL;  // the connection is closed
      return false;
    }
    got += static_cast<size_t>(n);
  }
  gBody[got] = '\0';
  length = got;
  return true;
}

void newRequest(ApiRequestType type) {
  memset(&gRequest, 0, sizeof(gRequest));
  gRequest.type = type;
}

}  // namespace

// Handlers (static members of a friend, so they can reach HttpApi's privates).
struct HttpApiAccess {
  static HttpApi* self(httpd_req_t* r) { return static_cast<HttpApi*>(r->user_ctx); }

  // True if the request carries the pairing code. Otherwise the 401 / 429 /
  // 503 response has been sent and the handler must return ESP_OK.
  static bool authorized(httpd_req_t* r) {
    HttpApi* api = self(r);
    char header[DeviceAuth::kMaxPresentedLength + 16];
    const char* token = nullptr;
    size_t length = 0;
    const esp_err_t got = httpd_req_get_hdr_value_str(r, "Authorization", header, sizeof(header));
    if (got == ESP_OK && strncmp(header, "Bearer ", 7) == 0) {
      token = header + 7;
      length = strlen(token);
    } else if (got == ESP_ERR_HTTPD_RESULT_TRUNC) {
      token = header;  // too long to be a pairing code: counted as wrong
      length = DeviceAuth::kMaxPresentedLength + 1;
    }
    const uint32_t client = peerIpv4(httpd_req_to_sockfd(r));
    const uint32_t now = uptimeMs();
    authLockEnter();
    const AuthCheck result = api->auth_.check(token, length, client, now);
    const uint32_t retryMs = api->auth_.retryAfterMs(client, now);
    authLockExit();
    secureZero(header, sizeof(header));

    switch (result) {
      case AuthCheck::Ok:
        api->bridge_.noteRequest(now);
        return true;
      case AuthCheck::LockedOut:
        snprintf(gRetryAfter, sizeof(gRetryAfter), "%lu",
                 static_cast<unsigned long>((retryMs + 999) / 1000));
        httpd_resp_set_hdr(r, "Retry-After", gRetryAfter);
        sendError(r, kErrorTooManyAttempts);
        return false;
      case AuthCheck::NoToken:
        sendError(r, kErrorNotPaired);
        return false;
      case AuthCheck::Missing:
      case AuthCheck::Invalid:
        break;
    }
    httpd_resp_set_hdr(r, "WWW-Authenticate", "Bearer realm=\"VisionX\"");
    sendError(r, kErrorUnauthorized);
    return false;
  }

  // Public: what a client needs before pairing (identity, versions, time,
  // features). No media, network or status data.
  static esp_err_t info(httpd_req_t* r) {
    HttpApi* api = self(r);
    authLockEnter();
    const bool paired = api->auth_.hasToken();
    authLockExit();
    char deviceId[kDeviceIdLength + 1];
    readDeviceId(deviceId);  // "" (null) if the eFuse MAC cannot be read
    const bool known = api->bridge_.readSnapshot(gSnapshot);
    JsonWriter w(gJson, sizeof(gJson));
    writeInfoJson(w, paired, deviceId, known ? &gSnapshot : nullptr, uptimeMs());
    return sendJson(r, w);
  }

  // Public (no pairing code needed): shows the EXISTING pairing code on the
  // OLED for VisionXController::kPairingCodeMs, so the wearer can type it
  // into the companion. The code itself is never part of any reply. The
  // main loop decides (Busy while recording; RateLimited within
  // kPairShowIntervalMs of the last time it was shown).
  static esp_err_t pairShow(httpd_req_t* r) {
    HttpApi* api = self(r);
    authLockEnter();
    const bool paired = api->auth_.hasToken();
    authLockExit();
    if (!paired) {
      return sendError(r, kErrorNotPaired);
    }
    newRequest(ApiRequestType::ShowPairingCode);
    ApiResponse response;
    const ApiStatus st = api->bridge_.call(gRequest, response, HttpApi::kRequestTimeoutMs);
    if (st == ApiStatus::RateLimited) {
      snprintf(gRetryAfter, sizeof(gRetryAfter), "%lu",
               static_cast<unsigned long>((response.value0 + 999) / 1000));
      httpd_resp_set_hdr(r, "Retry-After", gRetryAfter);
      return sendError(r, kErrorPairShownRecently);
    }
    if (st == ApiStatus::Unavailable) {
      return sendError(r, kErrorNotPaired);
    }
    if (st != ApiStatus::Ok) {
      return sendStatusError(r, st);  // Busy (recording), NotAllowed (error screen), Timeout
    }
    JsonWriter w(gJson, sizeof(gJson));
    writePairShowJson(w, response.value0);
    return sendJson(r, w, "202 Accepted");
  }

  static esp_err_t root(httpd_req_t* r) {
    JsonWriter w(gJson, sizeof(gJson));
    writeRootJson(w);
    return sendJson(r, w);
  }

  static esp_err_t status(httpd_req_t* r) {
    HttpApi* api = self(r);
    if (!authorized(r)) {
      return ESP_OK;
    }
    const uint32_t now = uptimeMs();
    if (!api->bridge_.readSnapshot(gSnapshot)) {
      return sendError(r, kErrorStarting);
    }
    JsonWriter w(gJson, sizeof(gJson));
    writeStatusJson(w, gSnapshot, api->bridge_.clientActivity(), now);
    return sendJson(r, w);
  }

  static esp_err_t network(httpd_req_t* r) {
    HttpApi* api = self(r);
    if (!authorized(r)) {
      return ESP_OK;
    }
    newRequest(ApiRequestType::GetNetwork);
    gRequest.buffer = &gNetworkInfo;
    gRequest.capacity = sizeof(gNetworkInfo);
    ApiResponse response;
    const ApiStatus st = api->bridge_.call(gRequest, response, HttpApi::kRequestTimeoutMs);
    if (st != ApiStatus::Ok) {
      return sendStatusError(r, st);
    }
    api->bridge_.readSnapshot(gSnapshot);
    JsonWriter w(gJson, sizeof(gJson));
    writeNetworkJson(w, gNetworkInfo, gSnapshot.network);
    return sendJson(r, w);
  }

  static esp_err_t networkMode(httpd_req_t* r) {
    HttpApi* api = self(r);
    if (!authorized(r)) {
      return ESP_OK;
    }
    size_t length = 0;
    esp_err_t result = ESP_OK;
    if (!readBody(r, length, result)) {
      return result;
    }
    char modeText[24];
    bool truncated = false;
    NetworkMode mode = NetworkMode::Automatic;
    if (!JsonReader::getString(gBody, length, "mode", modeText, sizeof(modeText), &truncated) ||
        truncated || !parseNetworkMode(modeText, mode)) {
      return sendError(r, "400 Bad Request", "InvalidArgument",
                       "mode must be \"automatic\", \"phonePriority\" or \"manual\"");
    }
    int64_t slot = -1;
    if (mode == NetworkMode::Manual &&
        (!JsonReader::getInt(gBody, length, "slot", slot) || slot < 0 ||
         slot >= static_cast<int64_t>(NetworkStore::kMaxNetworks))) {
      return sendError(r, "400 Bad Request", "InvalidArgument",
                       "manual mode needs \"slot\" (a saved network's slot number)");
    }
    newRequest(ApiRequestType::SetNetworkMode);
    gRequest.arg0 = static_cast<uint32_t>(mode);
    gRequest.arg1 = static_cast<uint32_t>(slot < 0 ? 0 : slot);
    ApiResponse response;
    const ApiStatus st = api->bridge_.call(gRequest, response, HttpApi::kRequestTimeoutMs);
    if (st != ApiStatus::Ok) {
      return sendStatusError(r, st);
    }
    JsonWriter w(gJson, sizeof(gJson));
    writeNetworkModeJson(w, mode, slot);
    return sendJson(r, w);
  }

  static esp_err_t simpleCommand(httpd_req_t* r, ApiRequestType type) {
    HttpApi* api = self(r);
    if (!authorized(r)) {
      return ESP_OK;
    }
    newRequest(type);
    ApiResponse response;
    const ApiStatus st = api->bridge_.call(gRequest, response, HttpApi::kRequestTimeoutMs);
    if (st != ApiStatus::Ok) {
      return sendStatusError(r, st);
    }
    JsonWriter w(gJson, sizeof(gJson));
    writeOkJson(w);
    return sendJson(r, w);
  }

  static esp_err_t networkScan(httpd_req_t* r) {
    return simpleCommand(r, ApiRequestType::StartScan);
  }

  static esp_err_t internetCheck(httpd_req_t* r) {
    return simpleCommand(r, ApiRequestType::InternetCheck);
  }

  // "before" and "after" of a listing (checkListPaging(), shared with BLE).
  // False when they are invalid: the 400 response was sent (`result`).
  static bool readPaging(httpd_req_t* r, const char* query, MediaKind kind, ListPage& page,
                         esp_err_t& result) {
    char value[16];
    bool hasBefore = false;
    bool hasAfter = false;
    uint32_t before = 0;
    uint32_t after = 0;
    bool beforeOk = true;
    bool afterOk = true;
    if (httpd_query_key_value(query, "before", value, sizeof(value)) == ESP_OK) {
      hasBefore = true;
      beforeOk = parseUint(value, StorageManager::kMaxSequence + 1, before);
    }
    if (httpd_query_key_value(query, "after", value, sizeof(value)) == ESP_OK) {
      hasAfter = true;
      afterOk = parseUint(value, StorageManager::kMaxSequence, after);
    }
    const char* error =
        checkListPaging(kind, hasBefore, beforeOk, before, hasAfter, afterOk, after, page);
    if (error != nullptr) {
      result = sendError(r, "400 Bad Request", "InvalidArgument", error);
      return false;
    }
    return true;
  }

  static esp_err_t photoList(httpd_req_t* r) {
    HttpApi* api = self(r);
    if (!authorized(r)) {
      return ESP_OK;
    }
    ListPage page = {0, false, 0, kDefaultListLimit};
    char query[96];
    if (httpd_req_get_url_query_str(r, query, sizeof(query)) == ESP_OK) {
      char value[16];
      esp_err_t sent = ESP_OK;
      if (!readPaging(r, query, MediaKind::Photo, page, sent)) {
        return sent;
      }
      uint32_t& limit = page.limit;
      if (httpd_query_key_value(query, "limit", value, sizeof(value)) == ESP_OK &&
          (!parseUint(value, kMaxListLimit, limit) || limit == 0)) {
        return sendError(r, "400 Bad Request", "InvalidArgument", "limit must be 1-50");
      }
      uint32_t offset = 0;
      if (httpd_query_key_value(query, "offset", value, sizeof(value)) == ESP_OK &&
          (!parseUint(value, 0xFFFFFFFFu, offset) || offset != 0)) {
        return sendError(r, "400 Bad Request", "InvalidArgument",
                         "Page with before=<last id>; only offset=0 is supported");
      }
    }
    newRequest(ApiRequestType::ListPhotos);
    gRequest.arg0 = page.before;
    gRequest.arg1 = page.limit;
    gRequest.arg2 = page.after;
    gRequest.option = page.afterMode;
    gRequest.buffer = gPhotos;
    gRequest.capacity = sizeof(gPhotos);
    ApiResponse response;
    const ApiStatus st = api->bridge_.call(gRequest, response, HttpApi::kRequestTimeoutMs);
    if (st != ApiStatus::Ok) {
      return sendStatusError(r, st);
    }
    const size_t count = (response.value0 < kMaxListLimit) ? response.value0 : kMaxListLimit;
    JsonWriter w(gJson, sizeof(gJson));
    writePhotoListJson(w, gPhotos, count, response.value1, page, response.value2 != 0);
    return sendJson(r, w);
  }

  // The numeric id after `prefix` in the URI (before any query); 0 if invalid.
  static uint32_t idFromUri(httpd_req_t* r, size_t prefixLength) {
    char idText[12];
    const char* p = r->uri + prefixLength;
    size_t n = 0;
    while (p[n] != '\0' && p[n] != '?' && n + 1 < sizeof(idText)) {
      idText[n] = p[n];
      ++n;
    }
    idText[n] = '\0';
    uint32_t id = 0;
    if ((p[n] != '\0' && p[n] != '?') || !parseUint(idText, StorageManager::kMaxSequence, id)) {
      return 0;
    }
    return id;
  }

  // Streams one stored file in kChunkSize blocks read by the main loop
  // (readType: ReadPhotoChunk or ReadVideoChunk), so the file is never held
  // in RAM. ETag "id-size" / If-None-Match -> 304. If the file changes or
  // cannot be read mid-way, the connection is closed (never a short body
  // that looks complete).
  //
  // Protocol v2: "Accept-Ranges: bytes"; one "Range: bytes=N-" or
  // "bytes=N-M" -> 206 with Content-Range, only those bytes, read with the
  // same chunk requests starting at N; a range that cannot be served -> 416
  // with "Content-Range: bytes */<size>"; anything else in Range is ignored
  // (200, whole file), and so is a Range whose If-Range is not the current
  // ETag. The body is sent with chunked transfer encoding
  // (esp_http_server's httpd_resp_send_chunk), never with Content-Length;
  // clients check sizeBytes, Content-Range and crc32 instead.
  static esp_err_t streamMedia(httpd_req_t* r, ApiRequestType readType, uint32_t id,
                               const char* contentType, const char* filePrefix,
                               const char* fileExt) {
    HttpApi* api = self(r);
    // A header that does not fit (e.g. many ranges) is treated as malformed.
    char rangeHeader[64];
    ByteRangeRequest range = {false, 0, false, 0};
    if (httpd_req_get_hdr_value_str(r, "Range", rangeHeader, sizeof(rangeHeader)) == ESP_OK) {
      range = parseRangeHeader(rangeHeader, sizeof(rangeHeader));
    }
    // The first read starts where the range does, so the bytes before it are
    // never read. A start past the end is answered InvalidArgument with the
    // file size, which is all a 416 needs.
    const uint32_t firstOffset =
        (range.present && range.first <= 0xFFFFFFFFull) ? static_cast<uint32_t>(range.first) : 0;
    newRequest(readType);
    gRequest.arg0 = id;
    gRequest.arg1 = range.present ? firstOffset : 0;
    gRequest.buffer = gChunk;
    gRequest.capacity = sizeof(gChunk);
    ApiResponse response;
    ApiStatus st = api->bridge_.call(gRequest, response, HttpApi::kRequestTimeoutMs);
    const bool pastEnd = range.present && st == ApiStatus::InvalidArgument &&
                         response.code == static_cast<uint8_t>(StorageResult::InvalidArgument) &&
                         response.value1 != 0 && gRequest.arg1 > response.value1;
    if (st != ApiStatus::Ok && !pastEnd) {
      return sendStatusError(r, st);
    }
    const uint32_t size = response.value1;
    snprintf(gEtag, sizeof(gEtag), "\"%lu-%lu\"", static_cast<unsigned long>(id),
             static_cast<unsigned long>(size));
    // If-Range (RFC 9110 13.1.5): a Range applies only while the file is still
    // the one the client started with; otherwise the whole file is sent.
    char ifRange[32];
    if (range.present &&
        httpd_req_get_hdr_value_str(r, "If-Range", ifRange, sizeof(ifRange)) != ESP_ERR_NOT_FOUND &&
        strcmp(ifRange, gEtag) != 0) {
      range.present = false;
    }
    uint32_t first = 0;
    uint32_t last = 0;
    const ByteRangeResult plan = (pastEnd && range.present)
                                     ? ByteRangeResult::Unsatisfiable
                                     : resolveByteRange(range, size, first, last);
    char ifNoneMatch[32];
    if (httpd_req_get_hdr_value_str(r, "If-None-Match", ifNoneMatch, sizeof(ifNoneMatch)) ==
            ESP_OK &&
        strcmp(ifNoneMatch, gEtag) == 0) {
      allowCors(r);
      httpd_resp_set_status(r, "304 Not Modified");
      httpd_resp_set_hdr(r, "ETag", gEtag);
      httpd_resp_set_hdr(r, "Cache-Control", "no-cache");
      httpd_resp_set_hdr(r, "Accept-Ranges", "bytes");
      return httpd_resp_send(r, nullptr, 0);
    }
    if (plan == ByteRangeResult::Unsatisfiable) {
      snprintf(gContentRange, sizeof(gContentRange), "bytes */%lu",
               static_cast<unsigned long>(size));
      httpd_resp_set_hdr(r, "Content-Range", gContentRange);
      httpd_resp_set_hdr(r, "Accept-Ranges", "bytes");
      httpd_resp_set_hdr(r, "Access-Control-Expose-Headers", "Content-Range, Accept-Ranges");
      return sendError(r, kErrorRangeNotSatisfiable);
    }

    snprintf(gDisposition, sizeof(gDisposition), "inline; filename=\"%s%06lu%s\"", filePrefix,
             static_cast<unsigned long>(id), fileExt);
    allowCors(r);
    httpd_resp_set_type(r, contentType);
    httpd_resp_set_hdr(r, "Cache-Control", "no-cache");
    httpd_resp_set_hdr(r, "ETag", gEtag);
    httpd_resp_set_hdr(r, "Content-Disposition", gDisposition);
    httpd_resp_set_hdr(r, "Accept-Ranges", "bytes");
    httpd_resp_set_hdr(r, "Access-Control-Expose-Headers",
                       "ETag, Content-Disposition, Content-Range, Accept-Ranges");

    // [offset, end): the bytes to send. The first read covered offset
    // gRequest.arg1 (0 for a whole file, N for a range).
    uint32_t offset = gRequest.arg1;
    uint32_t end = size;
    if (plan == ByteRangeResult::Partial) {
      end = last + 1;
      snprintf(gContentRange, sizeof(gContentRange), "bytes %lu-%lu/%lu",
               static_cast<unsigned long>(first), static_cast<unsigned long>(last),
               static_cast<unsigned long>(size));
      httpd_resp_set_status(r, "206 Partial Content");
      httpd_resp_set_hdr(r, "Content-Range", gContentRange);
      if (offset != first) {
        response.value0 = 0;  // cannot happen (the read started at `first`): read again
        offset = first;
      }
    } else if (offset != 0) {
      response.value0 = 0;  // a range that is ignored after all: the whole file from 0
      offset = 0;
    }
    uint32_t chunk = response.value0;
    for (;;) {
      if (chunk > end - offset) {
        chunk = end - offset;  // the read went past the range's last byte
      }
      if (chunk != 0) {
        if (httpd_resp_send_chunk(r, reinterpret_cast<const char*>(gChunk),
                                  static_cast<ssize_t>(chunk)) != ESP_OK) {
          return ESP_FAIL;  // the client went away
        }
        offset += chunk;
      }
      if (offset >= end) {
        break;
      }
      newRequest(readType);
      gRequest.arg0 = id;
      gRequest.arg1 = offset;
      gRequest.buffer = gChunk;
      gRequest.capacity = (end - offset < sizeof(gChunk)) ? end - offset : sizeof(gChunk);
      st = api->bridge_.call(gRequest, response, HttpApi::kRequestTimeoutMs);
      if (st != ApiStatus::Ok || response.value1 != size || response.value0 == 0) {
        return ESP_FAIL;  // the file changed or could not be read: close the connection
      }
      chunk = response.value0;
    }
    return httpd_resp_send_chunk(r, nullptr, 0);
  }

  static esp_err_t photo(httpd_req_t* r) {
    if (!authorized(r)) {
      return ESP_OK;
    }
    const uint32_t id = idFromUri(r, sizeof(kPhotoUriPrefix) - 1);
    if (id == 0) {
      return sendError(r, "400 Bad Request", "InvalidArgument",
                       "The photo id must be an integer 1-999999");
    }
    return streamMedia(r, ApiRequestType::ReadPhotoChunk, id, "image/jpeg", "IMG_", ".jpg");
  }

  // MJPEG in AVI (video/x-msvideo). VLC and ffmpeg play it; browsers do not,
  // so the dashboard decodes the frames itself.
  static esp_err_t video(httpd_req_t* r) {
    if (!authorized(r)) {
      return ESP_OK;
    }
    const uint32_t id = idFromUri(r, sizeof(kVideoUriPrefix) - 1);
    if (id == 0) {
      return sendError(r, "400 Bad Request", "InvalidArgument",
                       "The video id must be an integer 1-999999");
    }
    return streamMedia(r, ApiRequestType::ReadVideoChunk, id, "video/x-msvideo", "VID_", ".avi");
  }

  static esp_err_t videoList(httpd_req_t* r) {
    HttpApi* api = self(r);
    if (!authorized(r)) {
      return ESP_OK;
    }
    ListPage page = {0, false, 0, kDefaultVideoLimit};
    char query[96];
    if (httpd_req_get_url_query_str(r, query, sizeof(query)) == ESP_OK) {
      char value[16];
      esp_err_t sent = ESP_OK;
      if (!readPaging(r, query, MediaKind::Video, page, sent)) {
        return sent;
      }
      uint32_t& limit = page.limit;
      if (httpd_query_key_value(query, "limit", value, sizeof(value)) == ESP_OK &&
          (!parseUint(value, kMaxVideoLimit, limit) || limit == 0)) {
        return sendError(r, "400 Bad Request", "InvalidArgument", "limit must be 1-20");
      }
    }
    newRequest(ApiRequestType::ListVideos);
    gRequest.arg0 = page.before;
    gRequest.arg1 = page.limit;
    gRequest.arg2 = page.after;
    gRequest.option = page.afterMode;
    gRequest.buffer = gVideos;
    gRequest.capacity = sizeof(gVideos);
    ApiResponse response;
    const ApiStatus st = api->bridge_.call(gRequest, response, HttpApi::kRequestTimeoutMs);
    if (st != ApiStatus::Ok) {
      return sendStatusError(r, st);
    }
    const size_t count = (response.value0 < kMaxVideoLimit) ? response.value0 : kMaxVideoLimit;
    JsonWriter w(gJson, sizeof(gJson));
    writeVideoListJson(w, gVideos, count, response.value1, page, response.value2 != 0);
    return sendJson(r, w);
  }

  // {"durationMs": 1000-30000}; responds when recording has started (the
  // file is finalized later: VIDEO_COMPLETE / VIDEO_FAILED events, or poll
  // /api/status device.recording).
  static esp_err_t videoStart(httpd_req_t* r) {
    HttpApi* api = self(r);
    if (!authorized(r)) {
      return ESP_OK;
    }
    size_t length = 0;
    esp_err_t result = ESP_OK;
    if (!readBody(r, length, result)) {
      return result;
    }
    int64_t duration = config::kVideoDefaultDurationMs;
    if (length != 0 && JsonReader::getInt(gBody, length, "durationMs", duration) &&
        (duration < 1000 || duration > static_cast<int64_t>(config::kVideoMaxDurationMs))) {
      return sendError(r, "400 Bad Request", "InvalidArgument",
                       "durationMs must be 1000-30000");
    }
    newRequest(ApiRequestType::StartVideo);
    gRequest.arg0 = static_cast<uint32_t>(duration);
    ApiResponse response;
    const ApiStatus st = api->bridge_.call(gRequest, response, HttpApi::kRequestTimeoutMs);
    if (st != ApiStatus::Ok) {
      return sendStatusError(r, st);
    }
    JsonWriter w(gJson, sizeof(gJson));
    writeVideoStartJson(w, response.value0);
    return sendJson(r, w);
  }

  static esp_err_t videoStop(httpd_req_t* r) {
    return simpleCommand(r, ApiRequestType::StopVideo);
  }

  static esp_err_t capture(httpd_req_t* r) {
    HttpApi* api = self(r);
    if (!authorized(r)) {
      return ESP_OK;
    }
    newRequest(ApiRequestType::Capture);
    ApiResponse response;
    const ApiStatus st = api->bridge_.call(gRequest, response, HttpApi::kCaptureTimeoutMs);
    if (st == ApiStatus::Busy) {
      char message[64];
      const bool known = api->bridge_.readSnapshot(gSnapshot);
      snprintf(message, sizeof(message), "Device is busy (%s)",
               known ? StateMachine::stateName(gSnapshot.state) : "Unknown");
      return sendError(r, "409 Conflict", "Busy", message);
    }
    if (st != ApiStatus::Ok) {
      return sendStatusError(r, st);
    }
    response.name[sizeof(response.name) - 1] = '\0';
    JsonWriter w(gJson, sizeof(gJson));
    writeCaptureJson(w, response.value0, response.name, response.value1, response.media);
    return sendJson(r, w);
  }

  static esp_err_t display(httpd_req_t* r) {
    HttpApi* api = self(r);
    if (!authorized(r)) {
      return ESP_OK;
    }
    size_t length = 0;
    esp_err_t result = ESP_OK;
    if (!readBody(r, length, result)) {
      return result;
    }
    // Parsing is ApiFormat's parseDisplayRequest() (host-tested, also by the
    // Companion's contract fixtures in test_contract).
    newRequest(ApiRequestType::ShowText);
    ApiStatusError parseError;
    if (!parseDisplayRequest(gBody, length, gRequest, parseError)) {
      return sendError(r, parseError);
    }
    ApiResponse response;
    const ApiStatus st = api->bridge_.call(gRequest, response, HttpApi::kRequestTimeoutMs);
    if (st == ApiStatus::NotAllowed) {
      return sendError(r, kErrorTextOnErrorScreen);
    }
    if (st != ApiStatus::Ok) {
      return sendStatusError(r, st);
    }
    JsonWriter w(gJson, sizeof(gJson));
    writeDisplayResultJson(w, gRequest.type == ApiRequestType::ClearText, response.value0,
                           response.value1 != 0);
    return sendJson(r, w);
  }

  // Body: pages x 1024 bytes (128 x 64, page layout; see DisplayBackend.h),
  // Content-Type application/octet-stream. Query: pages=1..8, durationMs.
  static esp_err_t displayBitmap(httpd_req_t* r) {
    HttpApi* api = self(r);
    if (!authorized(r)) {
      return ESP_OK;
    }
    uint32_t pages = 0;
    uint32_t duration = 0;
    char query[64];
    char value[12];
    if (httpd_req_get_url_query_str(r, query, sizeof(query)) != ESP_OK ||
        httpd_query_key_value(query, "pages", value, sizeof(value)) != ESP_OK ||
        !parseUint(value, DisplayManager::kMaxBitmapPages, pages) || pages == 0) {
      return sendError(r, "400 Bad Request", "InvalidArgument", "pages must be 1-8");
    }
    if (httpd_query_key_value(query, "durationMs", value, sizeof(value)) == ESP_OK &&
        !parseUint(value, kApiMaxDisplayDurationMs, duration)) {
      return sendError(r, "400 Bad Request", "InvalidArgument",
                       "durationMs must be 0 (until replaced) to 600000");
    }
    const size_t expected = pages * kDisplayBitmapBytes;
    static_assert(sizeof(gChunk) >= DisplayManager::kMaxBitmapPages * kDisplayBitmapBytes,
                  "the photo chunk buffer also holds the largest image upload");
    if (r->content_len != expected) {
      return sendError(r, "400 Bad Request", "InvalidArgument",
                       "The body must be exactly pages x 1024 bytes");
    }
    // gChunk may still be lent to a photo/video chunk read that timed out;
    // the upload is written into it only once the main loop has let go.
    if (!api->bridge_.waitForLentBuffer(HttpApi::kRequestTimeoutMs)) {
      return sendStatusError(r, ApiStatus::Busy);
    }
    size_t got = 0;
    int timeouts = 0;
    while (got < expected) {
      const int n = httpd_req_recv(r, reinterpret_cast<char*>(gChunk) + got, expected - got);
      if (n == HTTPD_SOCK_ERR_TIMEOUT && ++timeouts < 3) {
        continue;
      }
      if (n <= 0) {
        return ESP_FAIL;
      }
      got += static_cast<size_t>(n);
    }
    newRequest(ApiRequestType::ShowBitmap);
    gRequest.arg0 = duration;
    gRequest.arg1 = pages;
    gRequest.buffer = gChunk;
    gRequest.capacity = sizeof(gChunk);
    ApiResponse response;
    const ApiStatus st = api->bridge_.call(gRequest, response, HttpApi::kRequestTimeoutMs);
    if (st == ApiStatus::NotAllowed) {
      return sendError(r, "409 Conflict", "ErrorScreenActive",
                       "The OLED shows an error screen; images are shown after recovery");
    }
    if (st != ApiStatus::Ok) {
      return sendStatusError(r, st);
    }
    JsonWriter w(gJson, sizeof(gJson));
    writeBitmapResultJson(w, response.value0);
    return sendJson(r, w);
  }

  // ---- Website provisioning (setup access point only) ----

  static bool setupAllowed(httpd_req_t* r) {
    if (viaSetupNetwork(r)) {
      return true;
    }
    sendError(r, "403 Forbidden", "SetupNetworkOnly",
              "Wi-Fi setup works only on the glasses' setup network");
    return false;
  }

  static esp_err_t setupPage(httpd_req_t* r) {
    if (!setupAllowed(r)) {
      return ESP_OK;
    }
    httpd_resp_set_type(r, "text/html; charset=utf-8");
    httpd_resp_set_hdr(r, "Cache-Control", "no-store");
    httpd_resp_set_hdr(r, "Content-Security-Policy",
                       "default-src 'none'; script-src 'unsafe-inline'; style-src 'unsafe-inline'; "
                       "connect-src 'self'; base-uri 'none'; form-action 'none'");
    return httpd_resp_send(r, kSetupPage, HTTPD_RESP_USE_STRLEN);
  }

  static esp_err_t setupState(httpd_req_t* r) {
    HttpApi* api = self(r);
    if (!setupAllowed(r)) {
      return ESP_OK;
    }
    newRequest(ApiRequestType::SetupState);
    gRequest.buffer = &gNetworkInfo;
    gRequest.capacity = sizeof(gNetworkInfo);
    ApiResponse response;
    const ApiStatus st = api->bridge_.call(gRequest, response, HttpApi::kRequestTimeoutMs);
    if (st != ApiStatus::Ok) {
      return sendStatusError(r, st);
    }
    api->bridge_.readSnapshot(gSnapshot);
    JsonWriter w(gJson, sizeof(gJson));
    writeNetworkJson(w, gNetworkInfo, gSnapshot.network);
    return sendJson(r, w);
  }

  // {"ssid": "...", "password": "...", "phoneHotspot": bool}. The body and
  // every copy of the password are wiped after the call.
  static esp_err_t setupAdd(httpd_req_t* r) {
    HttpApi* api = self(r);
    if (!setupAllowed(r)) {
      return ESP_OK;
    }
    size_t length = 0;
    esp_err_t result = ESP_OK;
    if (!readBody(r, length, result)) {
      return result;
    }
    newRequest(ApiRequestType::SetupAdd);
    bool ssidCut = false;
    bool passCut = false;
    const bool ssidOk = JsonReader::getString(gBody, length, "ssid", gRequest.text,
                                              NetworkStore::kMaxSsidLength + 2, &ssidCut);
    bool passOk = JsonReader::getString(gBody, length, "password",
                                        gRequest.text + kApiSetupPassOffset,
                                        NetworkStore::kMaxPassphraseLength + 2, &passCut);
    if (!passOk) {
      gRequest.text[kApiSetupPassOffset] = '\0';  // no password: an open network
      passOk = true;
    }
    bool phone = false;
    JsonReader::getBool(gBody, length, "phoneHotspot", phone);
    secureZero(gBody, sizeof(gBody));
    if (!ssidOk || ssidCut || passCut || !NetworkStore::isValidSsid(gRequest.text) ||
        !NetworkStore::isValidPassphrase(gRequest.text + kApiSetupPassOffset)) {
      secureZero(&gRequest, sizeof(gRequest));
      return sendError(r, "400 Bad Request", "InvalidArgument",
                       "Name: 1-32 characters. Password: empty, or 8-63 printable characters");
    }
    gRequest.arg0 = phone ? 1 : 0;
    ApiResponse response;
    const ApiStatus st = api->bridge_.call(gRequest, response, HttpApi::kRequestTimeoutMs);
    secureZero(&gRequest, sizeof(gRequest));
    if (st == ApiStatus::StorageFull) {
      return sendError(r, "409 Conflict", "Full", "Six networks are saved; forget one first");
    }
    if (st != ApiStatus::Ok) {
      return sendStatusError(r, st);
    }
    JsonWriter w(gJson, sizeof(gJson));
    w.beginObject();
    w.fieldBool("ok", true);
    w.fieldUint("slot", response.value0);
    w.fieldBool("savedForThisBootOnly", response.value1 != 0);
    w.endObject();
    return sendJson(r, w);
  }

  static esp_err_t setupDelete(httpd_req_t* r) {
    HttpApi* api = self(r);
    if (!setupAllowed(r)) {
      return ESP_OK;
    }
    size_t length = 0;
    esp_err_t result = ESP_OK;
    if (!readBody(r, length, result)) {
      return result;
    }
    int64_t slot = -1;
    if (!JsonReader::getInt(gBody, length, "slot", slot) || slot < 0 ||
        slot >= static_cast<int64_t>(NetworkStore::kMaxNetworks)) {
      return sendError(r, "400 Bad Request", "InvalidArgument", "slot must be 0-5");
    }
    newRequest(ApiRequestType::SetupDelete);
    gRequest.arg0 = static_cast<uint32_t>(slot);
    ApiResponse response;
    const ApiStatus st = api->bridge_.call(gRequest, response, HttpApi::kRequestTimeoutMs);
    if (st != ApiStatus::Ok) {
      return sendStatusError(r, st);
    }
    JsonWriter w(gJson, sizeof(gJson));
    w.beginObject();
    w.fieldBool("ok", true);
    w.endObject();
    return sendJson(r, w);
  }

  static esp_err_t setupCommand(httpd_req_t* r, ApiRequestType type) {
    HttpApi* api = self(r);
    if (!setupAllowed(r)) {
      return ESP_OK;
    }
    newRequest(type);
    ApiResponse response;
    const ApiStatus st = api->bridge_.call(gRequest, response, HttpApi::kRequestTimeoutMs);
    if (st != ApiStatus::Ok) {
      return sendStatusError(r, st);
    }
    JsonWriter w(gJson, sizeof(gJson));
    w.beginObject();
    w.fieldBool("ok", true);
    w.endObject();
    return sendJson(r, w);
  }

  static esp_err_t setupRescan(httpd_req_t* r) {
    return setupCommand(r, ApiRequestType::SetupRescan);
  }

  static esp_err_t setupFinish(httpd_req_t* r) {
    return setupCommand(r, ApiRequestType::SetupFinish);
  }

  // Authenticated (dashboard on the normal network): open the setup network.
  static esp_err_t networkSetup(httpd_req_t* r) {
    return simpleCommand(r, ApiRequestType::StartSetup);
  }

  static esp_err_t options(httpd_req_t* r) {
    allowCors(r);
    httpd_resp_set_status(r, "204 No Content");
    httpd_resp_set_hdr(r, "Access-Control-Allow-Methods", "GET, POST, OPTIONS");
    httpd_resp_set_hdr(r, "Access-Control-Allow-Headers",
                       "Authorization, Content-Type, If-None-Match, Range, If-Range");
    httpd_resp_set_hdr(r, "Access-Control-Allow-Private-Network", "true");
    httpd_resp_set_hdr(r, "Access-Control-Max-Age", "600");
    return httpd_resp_send(r, nullptr, 0);
  }

  static esp_err_t webSocket(httpd_req_t* r) {
    HttpApi* api = self(r);
    const int fd = httpd_req_to_sockfd(r);
    if (r->method == HTTP_GET) {
      if (!originAcceptable(r)) {
        httpd_sess_trigger_close(r->handle, fd);  // a page from an unknown origin
        return ESP_OK;
      }
      api->addClient(fd);  // handshake done; unauthenticated until the auth message
      return ESP_OK;
    }
    httpd_ws_frame_t frame;
    memset(&frame, 0, sizeof(frame));
    esp_err_t err = httpd_ws_recv_frame(r, &frame, 0);
    if (err != ESP_OK) {
      return err;
    }
    uint8_t payload[160];
    if (frame.len >= sizeof(payload)) {
      return ESP_FAIL;  // no client message of this API is that long
    }
    if (frame.len != 0) {
      frame.payload = payload;
      err = httpd_ws_recv_frame(r, &frame, frame.len);
      if (err != ESP_OK) {
        return err;
      }
    }
    payload[frame.len] = '\0';
    int slot = -1;
    for (uint8_t i = 0; i < HttpApi::kMaxWebSocketClients; ++i) {
      if (api->clientFds_[i] == fd) {
        slot = i;
      }
    }
    if (slot < 0) {
      return ESP_FAIL;
    }
    if (!api->authed_[slot]) {
      // The first message must be {"type":"auth","token":"<pairing code>"}.
      char token[DeviceAuth::kMaxPresentedLength + 1];
      bool truncated = false;
      const char* text = reinterpret_cast<const char*>(payload);
      const bool parsed = frame.type == HTTPD_WS_TYPE_TEXT &&
                          JsonReader::getString(text, frame.len, "token", token, sizeof(token),
                                                &truncated) &&
                          !truncated;
      const bool ok = parsed && api->authenticateClient(fd, token, strlen(token), peerIpv4(fd));
      secureZero(token, sizeof(token));
      secureZero(payload, sizeof(payload));
      if (!ok) {
        static const char kFailed[] = VISIONX_WS_AUTH_FAILED_JSON;
        httpd_ws_frame_t out;
        memset(&out, 0, sizeof(out));
        out.type = HTTPD_WS_TYPE_TEXT;
        out.payload = reinterpret_cast<uint8_t*>(const_cast<char*>(kFailed));
        out.len = sizeof(kFailed) - 1;
        httpd_ws_send_frame(r, &out);
        api->removeClient(fd);
        httpd_sess_trigger_close(r->handle, fd);
      }
      return ESP_OK;
    }
    if (frame.type == HTTPD_WS_TYPE_TEXT && frame.len == 4 && memcmp(payload, "ping", 4) == 0) {
      static const char kPong[] = VISIONX_WS_PONG_JSON;
      httpd_ws_frame_t out;
      memset(&out, 0, sizeof(out));
      out.type = HTTPD_WS_TYPE_TEXT;
      out.payload = reinterpret_cast<uint8_t*>(const_cast<char*>(kPong));
      out.len = sizeof(kPong) - 1;
      return httpd_ws_send_frame(r, &out);
    }
    return ESP_OK;
  }

  static void onClose(httpd_handle_t, int fd) {
    if (gInstance != nullptr) {
      gInstance->removeClient(fd);
    }
    close(fd);  // with a close callback the server leaves closing to it
  }

  static void wake(void* context) {
    static_cast<HttpApi*>(context)->queueWork();
  }

  static void work(void* context) {
    static_cast<HttpApi*>(context)->sendPending();
  }
};

HttpApi::HttpApi(ApiBridge& bridge, DeviceAuth& auth)
    : bridge_(bridge), auth_(auth), server_(nullptr), workQueued_(false), closeAllPending_(false) {
  for (uint8_t i = 0; i < kMaxWebSocketClients; ++i) {
    clientFds_[i] = -1;
    authed_[i] = false;
    authDeadlineMs_[i] = 0;
    helloPending_[i] = false;
  }
}

void HttpApi::prepare() {
  authLockEnter();
  const bool loaded = auth_.hasToken();
  authLockExit();
  if (!loaded) {
    auth_.begin();  // NVS read; nothing else uses DeviceAuth before the server starts
  }
}

// A pairing code must exist before the first protected request.
bool HttpApi::ensureToken() {
  authLockEnter();
  const bool exists = auth_.hasToken();
  authLockExit();
  if (exists) {
    return true;
  }
  char fresh[DeviceAuth::kTokenLength + 1];
  auth_.createToken(fresh);
  const bool saved = auth_.persist(fresh);  // even unsaved, it protects this boot
  authLockEnter();
  auth_.apply(fresh);
  authLockExit();
  secureZero(fresh, sizeof(fresh));
  return saved;
}

bool HttpApi::pairingCode(char (&out)[DeviceAuth::kFormattedLength + 1]) {
  authLockEnter();
  const bool ok = auth_.formatted(out);
  authLockExit();
  return ok;
}

bool HttpApi::rotateToken() {
  char fresh[DeviceAuth::kTokenLength + 1];
  auth_.createToken(fresh);
  if (!auth_.persist(fresh)) {
    secureZero(fresh, sizeof(fresh));
    return false;
  }
  authLockEnter();
  auth_.apply(fresh);
  authLockExit();
  secureZero(fresh, sizeof(fresh));
  portENTER_CRITICAL(&gWorkLock);
  closeAllPending_ = true;
  portEXIT_CRITICAL(&gWorkLock);
  queueWork();  // ends the WebSocket sessions in the server task
  return true;
}

HttpApi::~HttpApi() {
  end();
}

bool HttpApi::begin(uint16_t port) {
  if (server_ != nullptr) {
    return true;
  }
  httpd_config_t config = HTTPD_DEFAULT_CONFIG();
  config.server_port = port;
  config.core_id = 0;  // keep the Arduino loop (core 1) free
  config.stack_size = 8192;
  config.max_open_sockets = 7;
  config.max_uri_handlers = 32;
  config.max_resp_headers = 12;
  config.lru_purge_enable = true;
  config.recv_wait_timeout = 10;
  config.send_wait_timeout = 10;
  config.uri_match_fn = httpd_uri_match_wildcard;
  config.close_fn = &HttpApiAccess::onClose;

  ensureToken();  // before the first request can arrive
  httpd_handle_t handle = nullptr;
  if (httpd_start(&handle, &config) != ESP_OK) {
    return false;
  }

  struct Route {
    const char* uri;
    httpd_method_t method;
    esp_err_t (*handler)(httpd_req_t*);
    bool webSocket;
  };
  // Exact paths before the wildcard ones: the first match wins.
  const Route routes[] = {
      {"/", HTTP_GET, &HttpApiAccess::root, false},
      {"/api/info", HTTP_GET, &HttpApiAccess::info, false},
      {"/api/status", HTTP_GET, &HttpApiAccess::status, false},
      {"/api/network", HTTP_GET, &HttpApiAccess::network, false},
      {"/api/network/mode", HTTP_POST, &HttpApiAccess::networkMode, false},
      {"/api/network/scan", HTTP_POST, &HttpApiAccess::networkScan, false},
      {"/api/network/internet-check", HTTP_POST, &HttpApiAccess::internetCheck, false},
      {"/api/photos", HTTP_GET, &HttpApiAccess::photoList, false},
      {"/api/photos/*", HTTP_GET, &HttpApiAccess::photo, false},
      {"/api/videos", HTTP_GET, &HttpApiAccess::videoList, false},
      {"/api/videos/*", HTTP_GET, &HttpApiAccess::video, false},
      {"/api/video/start", HTTP_POST, &HttpApiAccess::videoStart, false},
      {"/api/video/stop", HTTP_POST, &HttpApiAccess::videoStop, false},
      {"/api/capture", HTTP_POST, &HttpApiAccess::capture, false},
      {"/api/display", HTTP_POST, &HttpApiAccess::display, false},
      {"/api/display/bitmap", HTTP_POST, &HttpApiAccess::displayBitmap, false},
      {"/api/pair/show", HTTP_POST, &HttpApiAccess::pairShow, false},
      {"/setup", HTTP_GET, &HttpApiAccess::setupPage, false},
      {"/api/setup/state", HTTP_GET, &HttpApiAccess::setupState, false},
      {"/api/setup/networks", HTTP_POST, &HttpApiAccess::setupAdd, false},
      {"/api/setup/delete", HTTP_POST, &HttpApiAccess::setupDelete, false},
      {"/api/setup/rescan", HTTP_POST, &HttpApiAccess::setupRescan, false},
      {"/api/setup/finish", HTTP_POST, &HttpApiAccess::setupFinish, false},
      {"/api/network/setup", HTTP_POST, &HttpApiAccess::networkSetup, false},
      {"/ws", HTTP_GET, &HttpApiAccess::webSocket, true},
      {"/*", HTTP_OPTIONS, &HttpApiAccess::options, false},
  };
  for (size_t i = 0; i < sizeof(routes) / sizeof(routes[0]); ++i) {
    httpd_uri_t uri;
    memset(&uri, 0, sizeof(uri));
    uri.uri = routes[i].uri;
    uri.method = routes[i].method;
    uri.handler = routes[i].handler;
    uri.user_ctx = this;
    uri.is_websocket = routes[i].webSocket;
    if (httpd_register_uri_handler(handle, &uri) != ESP_OK) {
      httpd_stop(handle);
      return false;
    }
  }
  server_ = handle;
  gInstance = this;
  bridge_.setEventWake(&HttpApiAccess::wake, this);
  return true;
}

bool HttpApi::running() const {
  return server_ != nullptr;
}

void HttpApi::end() {
  if (server_ == nullptr) {
    return;
  }
  bridge_.setEventWake(nullptr, nullptr);
  httpd_stop(static_cast<httpd_handle_t>(server_));
  server_ = nullptr;
  if (gInstance == this) {
    gInstance = nullptr;
  }
  for (uint8_t i = 0; i < kMaxWebSocketClients; ++i) {
    clientFds_[i] = -1;
    authed_[i] = false;
    helloPending_[i] = false;
  }
  bridge_.setWebSocketClients(0);
}

// Server task only (handshake handler). The client starts unauthenticated.
void HttpApi::addClient(int fd) {
  closeExpiredClients(uptimeMs());
  int freeSlot = -1;
  for (uint8_t i = 0; i < kMaxWebSocketClients; ++i) {
    if (clientFds_[i] == fd) {
      freeSlot = i;
      break;
    }
    if (clientFds_[i] < 0 && freeSlot < 0) {
      freeSlot = i;
    }
  }
  if (freeSlot < 0) {
    httpd_sess_trigger_close(static_cast<httpd_handle_t>(server_), fd);  // too many clients
    return;
  }
  clientFds_[freeSlot] = fd;
  authed_[freeSlot] = false;
  authDeadlineMs_[freeSlot] = uptimeMs() + kAuthTimeoutMs;
  helloPending_[freeSlot] = false;
}

// Server task only. True if the code is right; the client then gets the
// greeting and every following event.
bool HttpApi::authenticateClient(int fd, const char* token, size_t length, uint32_t clientId) {
  authLockEnter();
  const AuthCheck result = auth_.check(token, length, clientId, uptimeMs());
  authLockExit();
  if (result != AuthCheck::Ok) {
    return false;
  }
  for (uint8_t i = 0; i < kMaxWebSocketClients; ++i) {
    if (clientFds_[i] == fd) {
      authed_[i] = true;
      helloPending_[i] = true;
    }
  }
  bridge_.noteRequest(uptimeMs());
  publishClientCount();
  queueWork();
  return true;
}

// Server task only: unauthenticated clients past their deadline are closed.
void HttpApi::closeExpiredClients(uint32_t nowMs) {
  for (uint8_t i = 0; i < kMaxWebSocketClients; ++i) {
    if (clientFds_[i] >= 0 && !authed_[i] && timeReached(nowMs, authDeadlineMs_[i])) {
      const int fd = clientFds_[i];
      removeClient(fd);
      httpd_sess_trigger_close(static_cast<httpd_handle_t>(server_), fd);
    }
  }
}

// Server task only (close callback, failed sends).
void HttpApi::removeClient(int fd) {
  bool changed = false;
  for (uint8_t i = 0; i < kMaxWebSocketClients; ++i) {
    if (clientFds_[i] == fd) {
      changed = changed || authed_[i];
      clientFds_[i] = -1;
      authed_[i] = false;
      helloPending_[i] = false;
    }
  }
  if (changed) {
    publishClientCount();
  }
}

void HttpApi::publishClientCount() {
  uint8_t count = 0;
  for (uint8_t i = 0; i < kMaxWebSocketClients; ++i) {
    count = static_cast<uint8_t>(count + (clientFds_[i] >= 0 && authed_[i] ? 1 : 0));
  }
  bridge_.setWebSocketClients(count);
}

// Any task. At most one send job is queued at a time.
void HttpApi::queueWork() {
  void* server = server_;
  bool queue = false;
  portENTER_CRITICAL(&gWorkLock);
  if (server != nullptr && !workQueued_) {
    workQueued_ = true;
    queue = true;
  }
  portEXIT_CRITICAL(&gWorkLock);
  if (queue && httpd_queue_work(static_cast<httpd_handle_t>(server), &HttpApiAccess::work,
                                this) != ESP_OK) {
    portENTER_CRITICAL(&gWorkLock);
    workQueued_ = false;
    portEXIT_CRITICAL(&gWorkLock);
  }
}

// Server task (queued work): greetings for new clients, then every queued event.
void HttpApi::sendPending() {
  portENTER_CRITICAL(&gWorkLock);
  workQueued_ = false;  // events posted from now on queue another job
  const bool closeAll = closeAllPending_;
  closeAllPending_ = false;
  portEXIT_CRITICAL(&gWorkLock);
  if (server_ == nullptr) {
    return;
  }
  if (closeAll) {
    // The pairing code changed: every session must authenticate again.
    for (uint8_t i = 0; i < kMaxWebSocketClients; ++i) {
      const int fd = clientFds_[i];
      if (fd >= 0) {
        removeClient(fd);
        httpd_sess_trigger_close(static_cast<httpd_handle_t>(server_), fd);
      }
    }
  }
  closeExpiredClients(uptimeMs());
  for (uint8_t i = 0; i < kMaxWebSocketClients; ++i) {
    if (clientFds_[i] < 0 || !authed_[i] || !helloPending_[i]) {
      continue;
    }
    helloPending_[i] = false;
    JsonWriter w(gEventJson, sizeof(gEventJson));
    char deviceId[kDeviceIdLength + 1];
    readDeviceId(deviceId);
    const bool known = bridge_.readSnapshot(gSnapshot);  // server task: gSnapshot is its own
    writeHelloJson(w, uptimeMs(), deviceId, known ? &gSnapshot : nullptr);
    if (!w.ok()) {
      continue;
    }
    httpd_ws_frame_t frame;
    memset(&frame, 0, sizeof(frame));
    frame.type = HTTPD_WS_TYPE_TEXT;
    frame.payload = reinterpret_cast<uint8_t*>(gEventJson);
    frame.len = w.length();
    const int fd = clientFds_[i];
    if (httpd_ws_send_frame_async(static_cast<httpd_handle_t>(server_), fd, &frame) != ESP_OK) {
      removeClient(fd);
    }
  }
  ApiEvent event;
  while (bridge_.takeEvent(event)) {
    JsonWriter w(gEventJson, sizeof(gEventJson));
    writeEventJson(w, event);
    if (w.ok()) {
      sendToClients(w.c_str(), w.length());
    }
  }
}

void HttpApi::sendToClients(const char* text, size_t length) {
  httpd_handle_t server = static_cast<httpd_handle_t>(server_);
  for (uint8_t i = 0; i < kMaxWebSocketClients; ++i) {
    const int fd = clientFds_[i];
    if (fd < 0 || !authed_[i]) {
      continue;  // never send events before authentication
    }
    if (httpd_ws_get_fd_info(server, fd) != HTTPD_WS_CLIENT_WEBSOCKET) {
      removeClient(fd);
      continue;
    }
    httpd_ws_frame_t frame;
    memset(&frame, 0, sizeof(frame));
    frame.type = HTTPD_WS_TYPE_TEXT;
    frame.payload = reinterpret_cast<uint8_t*>(const_cast<char*>(text));
    frame.len = length;
    if (httpd_ws_send_frame_async(server, fd, &frame) != ESP_OK) {
      removeClient(fd);
      httpd_sess_trigger_close(server, fd);
    }
  }
}

}  // namespace visionx

#endif  // ARDUINO_ARCH_ESP32
// END OF FILE: lib/HttpApi/HttpApi.cpp

// ================================================================================================
// FILE: lib/BleLink/BleFraming.cpp
// ================================================================================================
// VisionX V1 - Module 24a: BLE message framing ("VXB2"). See BleFraming.h.

#include <string.h>

namespace visionx {
namespace ble {

Reassembler::Reassembler(uint8_t* buffer, size_t capacity)
    : buffer_(buffer),
      capacity_(capacity),
      length_(0),
      active_(false),
      counter_(0),
      nextIndex_(0),
      discarding_(false),
      discardCounter_(0) {}

void Reassembler::reset() {
  length_ = 0;
  active_ = false;
  nextIndex_ = 0;
  discarding_ = false;
}

void Reassembler::abandon() {
  if (active_) {
    const uint8_t counter = counter_;
    reset();
    discarding_ = true;
    discardCounter_ = counter;
  } else {
    reset();
  }
}

// Drops the partial message; later frames with this counter are Discarded.
FeedResult Reassembler::drop(FeedResult why, uint8_t counter) {
  reset();
  discarding_ = true;
  discardCounter_ = counter;
  return why;
}

FeedResult Reassembler::feed(const uint8_t* frame, size_t length) {
  if (frame == nullptr || length == 0) {
    abandon();
    return FeedResult::BadHeader;
  }
  const uint8_t head = frame[0];
  if ((head >> 4) != kFrameVersion) {
    abandon();
    return FeedResult::BadVersion;  // e.g. a version 1 sender
  }
  if (length < kFrameHeaderSize + 1 || (head & 0x0C) != 0) {
    abandon();
    return FeedResult::BadHeader;
  }
  const bool start = (head & kFlagStart) != 0;
  const bool end = (head & kFlagEnd) != 0;
  const uint8_t counter = frame[1];
  const uint32_t index = (static_cast<uint32_t>(frame[2]) << 8) | frame[3];
  if (start) {
    if (index != 0) {
      abandon();
      return FeedResult::BadHeader;
    }
    if (active_ && counter == counter_) {
      return drop(FeedResult::Duplicate, counter);  // this message's START again
    }
    reset();
    active_ = true;
    counter_ = counter;
  } else if (!active_) {
    if (discarding_ && counter == discardCounter_) {
      return FeedResult::Discarded;
    }
    discarding_ = true;  // its START is missing: the rest of it is discarded quietly
    discardCounter_ = counter;
    return FeedResult::OutOfSequence;
  } else if (counter != counter_) {
    abandon();
    return FeedResult::OutOfSequence;
  } else if (index > nextIndex_) {
    return drop(FeedResult::Missing, counter);
  } else if (index < nextIndex_) {
    return drop(FeedResult::Duplicate, counter);
  }
  const size_t payload = length - kFrameHeaderSize;
  if (payload > capacity_ - length_) {
    return drop(FeedResult::TooLarge, counter);
  }
  memcpy(buffer_ + length_, frame + kFrameHeaderSize, payload);
  length_ += payload;
  ++nextIndex_;
  if (end) {
    active_ = false;
    return FeedResult::Message;
  }
  return FeedResult::Partial;
}

size_t maxFrameForMtu(uint16_t mtu) {
  if (mtu < 23) {
    return kDefaultFrame;
  }
  const size_t payload = static_cast<size_t>(mtu) - 3;
  return payload < kMaxFrame ? payload : kMaxFrame;
}

size_t frameCount(size_t messageLength, size_t maxFrame) {
  if (messageLength == 0 || maxFrame <= kFrameHeaderSize) {
    return 0;
  }
  const size_t payload = maxFrame - kFrameHeaderSize;
  const size_t count = (messageLength + payload - 1) / payload;
  return count <= kMaxFragments ? count : 0;
}

size_t buildFrame(const uint8_t* message, size_t messageLength, size_t index, size_t maxFrame,
                  uint8_t counter, uint8_t* out, size_t outCapacity) {
  const size_t count = frameCount(messageLength, maxFrame);
  if (message == nullptr || out == nullptr || index >= count) {
    return 0;
  }
  const size_t payload = maxFrame - kFrameHeaderSize;
  const size_t offset = index * payload;
  const size_t n = (messageLength - offset < payload) ? messageLength - offset : payload;
  if (outCapacity < kFrameHeaderSize + n) {
    return 0;
  }
  uint8_t flags = 0;
  if (index == 0) {
    flags |= kFlagStart;
  }
  if (index + 1 == count) {
    flags |= kFlagEnd;
  }
  out[0] = static_cast<uint8_t>((kFrameVersion << 4) | flags);
  out[1] = counter;
  out[2] = static_cast<uint8_t>(index >> 8);
  out[3] = static_cast<uint8_t>(index & 0xFF);
  memcpy(out + kFrameHeaderSize, message + offset, n);
  return kFrameHeaderSize + n;
}

}  // namespace ble
}  // namespace visionx
// END OF FILE: lib/BleLink/BleFraming.cpp

// ================================================================================================
// FILE: lib/BleLink/BleTransfer.cpp
// ================================================================================================
// VisionX V1 - Module 24d: moving BleFraming frames through the link. See BleTransfer.h.

#include <string.h>


namespace visionx {
namespace ble {

SendReport sendFramedMessage(const uint8_t* message, size_t length, size_t maxFrame,
                             uint8_t counter, int attempts, uint8_t* frame, size_t frameCapacity,
                             IFrameSink& sink) {
  SendReport report = {SendResult::Invalid, frameCount(length, maxFrame), 0, 0};
  if (message == nullptr || report.frames == 0) {
    return report;
  }
  for (size_t i = 0; i < report.frames; ++i) {
    const size_t n = buildFrame(message, length, i, maxFrame, counter, frame, frameCapacity);
    if (n == 0) {
      report.result = SendResult::Invalid;
      return report;
    }
    bool sent = false;
    for (int attempt = 0; attempt < attempts && !sent; ++attempt) {
      if (!sink.linkUp()) {
        report.result = SendResult::LinkDown;
        return report;
      }
      sent = sink.sendFrame(frame, n);
      if (!sent) {
        sink.afterFailedAttempt();
      }
    }
    if (!sent) {
      report.result = sink.linkUp() ? SendResult::FrameFailed : SendResult::LinkDown;
      report.failedFrame = i;
      return report;
    }
    ++report.framesSent;
    if (i + 1 < report.frames) {
      sink.betweenFrames();
    }
  }
  report.result = SendResult::Sent;
  return report;
}

InboundWriter::InboundWriter() : dropped_(0) {
  scratch_.length = 0;
  scratch_.dropsBefore = 0;
}

bool InboundWriter::write(const uint8_t* data, size_t length, IInboundQueue& queue) {
  if (data == nullptr || length == 0 || length > sizeof(scratch_.data)) {
    dropped_.fetch_add(1, std::memory_order_relaxed);
    return false;
  }
  scratch_.length = static_cast<uint16_t>(length);
  scratch_.dropsBefore = dropped_.load(std::memory_order_relaxed);
  memcpy(scratch_.data, data, length);
  const bool queued = queue.tryPush(scratch_);
  secureZero(scratch_.data, length);
  if (!queued) {
    dropped_.fetch_add(1, std::memory_order_relaxed);
  }
  return queued;
}

InboundReader::InboundReader(uint8_t* buffer, size_t capacity)
    : reassembler_(buffer, capacity), seenDrops_(0) {}

// Counts only grow; compared as a wrapping difference.
bool InboundReader::newDrops(uint32_t dropped) {
  if (static_cast<int32_t>(dropped - seenDrops_) <= 0) {
    return false;
  }
  seenDrops_ = dropped;
  reassembler_.abandon();
  return true;
}

InboundResult InboundReader::take(const InboundFrame& frame) {
  InboundResult result;
  result.framesLost = newDrops(frame.dropsBefore);
  result.fed = reassembler_.feed(frame.data, frame.length);
  return result;
}

bool InboundReader::checkIdle(uint32_t droppedNow) {
  return newDrops(droppedNow);
}

void InboundReader::reset(uint32_t droppedNow) {
  reassembler_.reset();
  seenDrops_ = droppedNow;
}

}  // namespace ble
}  // namespace visionx
// END OF FILE: lib/BleLink/BleTransfer.cpp

// ================================================================================================
// FILE: lib/BleLink/BleSession.cpp
// ================================================================================================
// VisionX V1 - Module 24b: the BLE request protocol. See BleSession.h.

#include <stdio.h>
#include <stdlib.h>
#include <string.h>


namespace visionx {

namespace {

struct Reply {
  char* out;
  size_t capacity;
  int64_t id;
};

size_t finish(JsonWriter& w) {
  return w.ok() ? w.length() : 0;
}

size_t sendError(const Reply& r, int status, const char* code, const char* message,
                 uint32_t retryAfterMs = 0) {
  JsonWriter w(r.out, r.capacity);
  w.beginObject();
  w.fieldInt("id", r.id);
  w.fieldBool("ok", false);
  w.fieldInt("status", status);
  w.key("error");
  w.beginObject();
  w.fieldString("code", code);
  w.fieldString("message", message);
  w.endObject();
  if (retryAfterMs != 0) {
    w.fieldUint("retryAfterS", (retryAfterMs + 999) / 1000);
  }
  w.endObject();
  return finish(w);
}

size_t sendStatusError(const Reply& r, ApiStatus status) {
  const ApiStatusError e = apiStatusError(status);
  return sendError(r, atoi(e.httpStatus), e.code, e.message);
}

// {"id":..,"ok":true,"result": then the caller writes the result value.
void beginOk(JsonWriter& w, const Reply& r) {
  w.beginObject();
  w.fieldInt("id", r.id);
  w.fieldBool("ok", true);
  w.key("result");
}

// The same fields as GET /api/info (deviceId, cardId, bootId, time from the
// controller's snapshot; null before the first one), plus the BLE fields.
void writeInfo(JsonWriter& w, bool paired, const DeviceSnapshot* snapshot, uint32_t nowMs) {
  w.beginObject();
  writeInfoFields(w, paired, snapshot != nullptr ? snapshot->deviceId : nullptr, snapshot, nowMs);
  w.fieldString("transport", "ble");
  writeBleVersionFields(w);
  w.endObject();
}

}  // namespace

void writeBleVersionFields(JsonWriter& w) {
  w.fieldUint("protocol", kBleProtocolVersion);
  w.fieldUint("framing", ble::kFrameVersion);
}

BleSession::BleSession(IBleBackend& backend)
    : backend_(backend), authenticated_(false), tokenLength_(0) {
  memset(token_, 0, sizeof(token_));
  memset(&request_, 0, sizeof(request_));
  memset(photos_, 0, sizeof(photos_));
}

void BleSession::reset() {
  if (authenticated_) {
    backend_.setSubscribed(false);
  }
  authenticated_ = false;
  secureZero(token_, sizeof(token_));
  tokenLength_ = 0;
}

bool BleSession::stillAuthorized(uint32_t nowMs) {
  if (!authenticated_) {
    return false;
  }
  if (backend_.checkToken(token_, tokenLength_, nowMs) == AuthCheck::Ok) {
    return true;
  }
  reset();  // the code was replaced (`auth new`)
  return false;
}

size_t BleSession::handle(const char* request, size_t length, uint32_t nowMs, char* out,
                          size_t capacity, bool* justAuthenticated) {
  if (justAuthenticated != nullptr) {
    *justAuthenticated = false;
  }
  Reply r = {out, capacity, 0};
  int64_t id = 0;
  if (JsonReader::getInt(request, length, "id", id) && id >= 0 && id <= 0xFFFF) {
    r.id = id;
  }
  int64_t version = 0;
  if (!JsonReader::getInt(request, length, "v", version)) {
    return sendError(r, 400, "InvalidRequest", "A JSON object with \"v\", \"id\" and \"op\" is expected");
  }
  if (version != kBleProtocolVersion) {
    return sendError(r, 400, "UnsupportedVersion", "This firmware speaks BLE protocol version 1");
  }
  char op[16];
  bool cut = false;
  if (!JsonReader::getString(request, length, "op", op, sizeof(op), &cut) || cut) {
    return sendError(r, 400, "InvalidRequest", "\"op\" is missing");
  }

  // ---- before authentication ----
  if (strcmp(op, "info") == 0) {
    DeviceSnapshot snapshot;
    const bool known = backend_.readSnapshot(snapshot);
    JsonWriter w(out, capacity);
    beginOk(w, r);
    writeInfo(w, backend_.hasToken(), known ? &snapshot : nullptr, nowMs);
    w.endObject();
    return finish(w);
  }
  if (strcmp(op, "ping") == 0) {
    JsonWriter w(out, capacity);
    beginOk(w, r);
    w.beginObject();
    w.fieldBool("pong", true);
    w.endObject();
    w.endObject();
    return finish(w);
  }
  if (strcmp(op, "auth") == 0) {
    char token[DeviceAuth::kMaxPresentedLength + 1];
    bool tooLong = false;
    const bool present = JsonReader::getString(request, length, "token", token, sizeof(token), &tooLong);
    const size_t tokenLength = present && !tooLong ? strlen(token) : 0;
    const AuthCheck check = backend_.checkToken(token, tokenLength, nowMs);
    if (check == AuthCheck::Ok) {
      memcpy(token_, token, tokenLength + 1);
      tokenLength_ = tokenLength;
      secureZero(token, sizeof(token));
      if (!authenticated_) {
        authenticated_ = true;
        backend_.setSubscribed(true);
        if (justAuthenticated != nullptr) {
          *justAuthenticated = true;
        }
      }
      JsonWriter w(out, capacity);
      beginOk(w, r);
      w.beginObject();
      w.fieldBool("authenticated", true);
      w.endObject();
      w.endObject();
      return finish(w);
    }
    secureZero(token, sizeof(token));
    reset();
    switch (check) {
      case AuthCheck::LockedOut:
        return sendError(r, 429, "TooManyAttempts", "Too many wrong pairing codes",
                         backend_.retryAfterMs(nowMs));
      case AuthCheck::NoToken:
        return sendError(r, 503, "NotPaired", "The device has no pairing code yet");
      default:
        return sendError(r, 401, "Unauthorized",
                         "Pair this dashboard: enter the pairing code shown on the glasses");
    }
  }

  // ---- authenticated ----
  if (!stillAuthorized(nowMs)) {
    return sendError(r, 401, "Unauthorized",
                     "Pair this dashboard: enter the pairing code shown on the glasses");
  }

  if (strcmp(op, "status") == 0) {
    DeviceSnapshot snapshot;
    if (!backend_.readSnapshot(snapshot)) {
      return sendError(r, 503, "Starting", "The device is starting");
    }
    JsonWriter w(out, capacity);
    beginOk(w, r);
    writeStatusJson(w, snapshot, backend_.clientActivity(), nowMs);
    w.endObject();
    if (!w.ok()) {
      return sendError(r, 500, "ResponseTooLarge", "The response did not fit the device's buffer");
    }
    return w.length();
  }

  memset(&request_, 0, sizeof(request_));
  ApiResponse response;
  memset(&response, 0, sizeof(response));

  if (strcmp(op, "capture") == 0) {
    request_.type = ApiRequestType::Capture;
    const ApiStatus st = backend_.call(request_, response, kCaptureTimeoutMs);
    if (st == ApiStatus::Busy) {
      char message[64];
      DeviceSnapshot snapshot;
      const bool known = backend_.readSnapshot(snapshot);
      snprintf(message, sizeof(message), "Device is busy (%s)",
               known ? StateMachine::stateName(snapshot.state) : "Unknown");
      return sendError(r, 409, "Busy", message);
    }
    if (st != ApiStatus::Ok) {
      return sendStatusError(r, st);
    }
    response.name[sizeof(response.name) - 1] = '\0';
    JsonWriter w(out, capacity);
    beginOk(w, r);
    writeCaptureJson(w, response.value0, response.name, response.value1, response.media);
    w.endObject();
    return finish(w);
  }

  if (strcmp(op, "display") == 0) {
    bool truncated = false;
    if (!JsonReader::getString(request, length, "text", request_.text, sizeof(request_.text),
                               &truncated)) {
      return sendError(r, 400, "InvalidArgument", "\"text\" is required");
    }
    if (truncated) {
      return sendError(r, 413, "TextTooLong", "text is limited to 480 bytes");
    }
    int64_t duration = 0;
    if (JsonReader::getInt(request, length, "durationMs", duration) &&
        (duration < 0 || duration > static_cast<int64_t>(kApiMaxDisplayDurationMs))) {
      return sendError(r, 400, "InvalidArgument", "durationMs must be 0 (until replaced) to 600000");
    }
    const char* pagingError = readTextPaging(request, length, request_.paging);
    if (pagingError != nullptr) {
      return sendError(r, 400, "InvalidArgument", pagingError);
    }
    const char* requestIdError = readDisplayRequestId(request, length, request_.requestId);
    if (requestIdError != nullptr) {
      return sendError(r, 400, "InvalidArgument", requestIdError);
    }
    request_.type = request_.text[0] == '\0' ? ApiRequestType::ClearText : ApiRequestType::ShowText;
    request_.arg0 = static_cast<uint32_t>(duration);
    const ApiStatus st = backend_.call(request_, response, kRequestTimeoutMs);
    if (st == ApiStatus::NotAllowed) {
      return sendError(r, 409, "ErrorScreenActive",
                       "The OLED shows an error screen; text is shown after recovery");
    }
    if (st != ApiStatus::Ok) {
      return sendStatusError(r, st);
    }
    JsonWriter w(out, capacity);
    beginOk(w, r);
    writeDisplayResultJson(w, request_.type == ApiRequestType::ClearText, response.value0,
                           response.value1 != 0);
    w.endObject();
    return finish(w);
  }

  if (strcmp(op, "videoStart") == 0) {
    int64_t duration = config::kVideoDefaultDurationMs;
    if (JsonReader::getInt(request, length, "durationMs", duration) &&
        (duration < 1000 || duration > static_cast<int64_t>(config::kVideoMaxDurationMs))) {
      return sendError(r, 400, "InvalidArgument", "durationMs must be 1000-30000");
    }
    request_.type = ApiRequestType::StartVideo;
    request_.arg0 = static_cast<uint32_t>(duration);
    const ApiStatus st = backend_.call(request_, response, kRequestTimeoutMs);
    if (st != ApiStatus::Ok) {
      return sendStatusError(r, st);
    }
    JsonWriter w(out, capacity);
    beginOk(w, r);
    writeVideoStartJson(w, response.value0);
    w.endObject();
    return finish(w);
  }

  if (strcmp(op, "videoStop") == 0) {
    request_.type = ApiRequestType::StopVideo;
    const ApiStatus st = backend_.call(request_, response, kRequestTimeoutMs);
    if (st != ApiStatus::Ok) {
      return sendStatusError(r, st);
    }
    JsonWriter w(out, capacity);
    beginOk(w, r);
    w.beginObject();
    w.fieldBool("ok", true);
    w.endObject();
    w.endObject();
    return finish(w);
  }

  if (strcmp(op, "photos") == 0) {
    int64_t before = 0;
    int64_t after = 0;
    int64_t limit = static_cast<int64_t>(kBlePhotoListLimit);
    const bool hasBefore = JsonReader::getInt(request, length, "before", before);
    const bool hasAfter = JsonReader::getInt(request, length, "after", after);
    ListPage page;
    const char* pagingError = checkListPaging(
        MediaKind::Photo, hasBefore,
        before >= 0 && before <= static_cast<int64_t>(StorageManager::kMaxSequence) + 1,
        static_cast<uint32_t>(before), hasAfter,
        after >= 0 && after <= static_cast<int64_t>(StorageManager::kMaxSequence),
        static_cast<uint32_t>(after), page);
    if (pagingError != nullptr) {
      return sendError(r, 400, "InvalidArgument", pagingError);
    }
    if (JsonReader::getInt(request, length, "limit", limit) &&
        (limit < 1 || limit > static_cast<int64_t>(kBlePhotoListLimit))) {
      return sendError(r, 400, "InvalidArgument", "limit must be 1-10 over Bluetooth");
    }
    page.limit = static_cast<uint32_t>(limit);
    request_.type = ApiRequestType::ListPhotos;
    request_.arg0 = page.before;
    request_.arg1 = page.limit;
    request_.arg2 = page.after;
    request_.option = page.afterMode;
    request_.buffer = photos_;
    request_.capacity = sizeof(photos_);
    const ApiStatus st = backend_.call(request_, response, kRequestTimeoutMs);
    if (st != ApiStatus::Ok) {
      return sendStatusError(r, st);
    }
    const size_t count = response.value0 < kBlePhotoListLimit ? response.value0 : kBlePhotoListLimit;
    JsonWriter w(out, capacity);
    beginOk(w, r);
    writePhotoListJson(w, photos_, count, response.value1, page, response.value2 != 0);
    w.endObject();
    return finish(w);
  }

  return sendError(r, 400, "UnknownOperation", "Unknown op");
}

}  // namespace visionx
// END OF FILE: lib/BleLink/BleSession.cpp

// ================================================================================================
// FILE: lib/BleLink/BleStartup.cpp
// ================================================================================================
// VisionX V1 - Module 24c: BleLink start order. See BleStartup.h.

namespace visionx {

BleStartupResult runBleStartup(IBleStartupSteps& steps) {
  if (!steps.createWorker()) {
    return BleStartupResult::WorkerFailed;
  }
  if (!steps.startStack()) {
    steps.deleteWorker();
    return BleStartupResult::StackFailed;
  }
  if (!steps.buildService()) {
    steps.deleteWorker();
    return BleStartupResult::ServiceFailed;
  }
  steps.startAdvertising();
  return BleStartupResult::Started;
}

const char* bleStartupFailureText(BleStartupResult result) {
  switch (result) {
    case BleStartupResult::Started: return "";
    case BleStartupResult::WorkerFailed: return "worker task not created";
    case BleStartupResult::StackFailed: return "Bluetooth stack did not start";
    case BleStartupResult::ServiceFailed: return "GATT service not created";
  }
  return "unknown";
}

}  // namespace visionx
// END OF FILE: lib/BleLink/BleStartup.cpp

// ================================================================================================
// FILE: lib/BleLink/BleLink.cpp
// ================================================================================================
// VisionX V1 - Module 24: Bluetooth LE link (GATT server). See BleLink.h.
#if defined(ARDUINO_ARCH_ESP32)


#include <Arduino.h>
#include <BLE2902.h>
#include <BLEDevice.h>
#include <BLESecurity.h>
#include <BLEServer.h>
#include <BLEUtils.h>
#include <string.h>

#include <new>

#include "esp_bt_main.h"
#include "esp_heap_caps.h"
#include "freertos/FreeRTOS.h"
#include "freertos/queue.h"
#include "freertos/task.h"

namespace visionx {

namespace {

// Stable UUIDs (BLE_FIRMWARE_INTEGRATION.md in the companion project).
const char kServiceUuid[] = "06dacb59-9c74-4e1e-b56a-25455179ed5a";
const char kInfoUuid[] = "12eeae5a-9ed6-46d0-8c43-e27e7eb1910b";
const char kRequestUuid[] = "d49d89fc-1f3e-4322-8cdc-8bd157ad8102";
const char kResponseUuid[] = "01e1018a-01f9-42dd-815a-d7e837ef3c17";

// DeviceAuth lockout bookkeeping is per client; Bluetooth is one client.
const uint32_t kBleClientId = 0xFFFFFFFEu;

// Inbound and outbound frames share one limit (BleFraming kMaxFrame); the
// website writes at most maxFrameForMtu(info.mtu) bytes per frame.
constexpr UBaseType_t kQueueDepth = 6;
constexpr size_t kRequestCapacity = 1024;
constexpr size_t kResponseCapacity = 6144;  // a full status, like HttpApi's buffer
constexpr size_t kEventCapacity = 512;
constexpr uint32_t kPartialTimeoutMs = 3000;
constexpr uint32_t kWorkerStack = 8192;
constexpr uint32_t kPasskeyShowMs = 60000;
constexpr uint32_t kPairingResultShowMs = 4000;
constexpr int kNotifyRetries = 5;

ble::InboundWriter gInbound;  // BT task (callbacks are serialized)
ble::InboundFrame gWorkFrame;  // worker task
uint8_t gBleRequest[kRequestCapacity];
char gBleResponse[kResponseCapacity];
char gBleEvent[kEventCapacity];
DeviceSnapshot gHelloSnapshot;  // cardId / bootId for DEVICE_CONNECTED (BLE task only)
uint8_t gBleFrame[ble::kMaxFrame];  // one outbound frame, header included

BleLink* gBleLink = nullptr;
// Diagnostic counters of BleLink (see BleLink.h). Taken only by the worker
// task and status(), never by a Bluetooth callback.
portMUX_TYPE gStatsLock = portMUX_INITIALIZER_UNLOCKED;

volatile bool gNotifyFailed = false;
volatile bool gRestartAdvertising = false;

const char kFramingError[] =
    "{\"id\":0,\"ok\":false,\"status\":400,\"error\":{\"code\":\"FramingError\","
    "\"message\":\"A frame was malformed, missing, repeated, out of sequence or too large\"}}";
const char kFramesDropped[] =
    "{\"id\":0,\"ok\":false,\"status\":400,\"error\":{\"code\":\"FramingError\","
    "\"message\":\"Frames were lost (the glasses were busy); send the request again\"}}";

// The FreeRTOS queue of inbound frames, written without waiting.
class FrameQueue : public ble::IInboundQueue {
 public:
  explicit FrameQueue(QueueHandle_t queue) : queue_(queue) {}
  bool tryPush(const ble::InboundFrame& frame) override {
    return xQueueSend(queue_, &frame, 0) == pdTRUE;
  }

 private:
  QueueHandle_t queue_;
};

class Backend : public IBleBackend {
 public:
  Backend(ApiBridge& bridge, DeviceAuth& auth) : bridge_(bridge), auth_(auth) {}
  ApiStatus call(const ApiRequest& request, ApiResponse& response, uint32_t timeoutMs) override {
    return bridge_.call(request, response, timeoutMs);
  }
  bool readSnapshot(DeviceSnapshot& out) override { return bridge_.readSnapshot(out); }
  ApiClientActivity clientActivity() override { return bridge_.clientActivity(); }
  bool hasToken() override {
    authLockEnter();
    const bool has = auth_.hasToken();
    authLockExit();
    return has;
  }
  AuthCheck checkToken(const char* token, size_t length, uint32_t nowMs) override {
    authLockEnter();
    const AuthCheck result = auth_.check(token, length, kBleClientId, nowMs);
    authLockExit();
    return result;
  }
  uint32_t retryAfterMs(uint32_t nowMs) override {
    authLockEnter();
    const uint32_t ms = auth_.retryAfterMs(kBleClientId, nowMs);
    authLockExit();
    return ms;
  }
  void setSubscribed(bool subscribed) override { bridge_.setBleClient(subscribed); }

 private:
  ApiBridge& bridge_;
  DeviceAuth& auth_;
};

class ServerCallbacks : public BLEServerCallbacks {
  void onConnect(BLEServer*, esp_ble_gatts_cb_param_t* param) override {
    gBleLink->onConnect(param->connect.conn_id);
  }
  void onDisconnect(BLEServer*) override { gBleLink->onDisconnect(); }
  void onMtuChanged(BLEServer*, esp_ble_gatts_cb_param_t* param) override {
    gBleLink->onMtu(param->mtu.mtu);
  }
};

class RequestCallbacks : public BLECharacteristicCallbacks {
  void onWrite(BLECharacteristic* c) override {
    std::string value = c->getValue();
    gBleLink->onWrite(reinterpret_cast<const uint8_t*>(value.data()), value.length());
    secureZero(&value[0], value.length());  // may hold the pairing code
  }
};

// Info is built when a client reads it, on the Bluetooth task that answers
// the read: no other task writes the value, so a read never sees it change.
class InfoCallbacks : public BLECharacteristicCallbacks {
  void onRead(BLECharacteristic*) override { gBleLink->refreshInfo(); }
};

class ResponseCallbacks : public BLECharacteristicCallbacks {
  void onStatus(BLECharacteristic*, Status s, uint32_t) override {
    if (s == Status::ERROR_GATT) {
      gNotifyFailed = true;  // e.g. congested: the worker retries the frame
    }
  }
};

class SecurityCallbacks : public BLESecurityCallbacks {
  uint32_t onPassKeyRequest() override { return 0; }  // display-only: never asked
  void onPassKeyNotify(uint32_t passkey) override { gBleLink->onPasskey(passkey); }
  bool onSecurityRequest() override { return true; }
  bool onConfirmPIN(uint32_t) override { return false; }  // no numeric comparison
  void onAuthenticationComplete(esp_ble_auth_cmpl_t result) override {
    gBleLink->onPairingResult(result.success);
  }
};

ServerCallbacks gServerCallbacks;
RequestCallbacks gRequestCallbacks;
InfoCallbacks gInfoCallbacks;
ResponseCallbacks gResponseCallbacks;
SecurityCallbacks gSecurityCallbacks;
Backend* gBackend = nullptr;
BleSession* gSession = nullptr;

uint32_t freeInternalHeap() {
  return static_cast<uint32_t>(heap_caps_get_free_size(MALLOC_CAP_INTERNAL | MALLOC_CAP_8BIT));
}

}  // namespace

BleLink::BleLink(ApiBridge& bridge, DeviceAuth& auth)
    : bridge_(bridge),
      auth_(auth),
      queue_(nullptr),
      worker_(nullptr),
      server_(nullptr),
      response_(nullptr),
      info_(nullptr),
      started_(false),
      connected_(false),
      authenticated_(false),
      linkLost_(false),
      mtu_(23),
      passkey_(0),
      passkeyPending_(false),
      pairingResult_(-1),
      heapBefore_(0),
      heapAfter_(0),
      notStarted_("not started"),
      counter_(0),
      rxFramingErrors_(0),
      txAborted_(0),
      txLastFailedFrame_(0) {}

bool BleLink::begin() {
  if (started_) {
    return true;
  }
  if (!config::kBleEnabled) {
    notStarted_ = "disabled in config.h";
    return false;
  }
  heapBefore_ = freeInternalHeap();
  if (heapBefore_ < config::kBleMinFreeInternalHeap) {
    notStarted_ = "not enough free internal heap";
    return false;
  }
  queue_ = xQueueCreate(kQueueDepth, sizeof(ble::InboundFrame));
  gBackend = new (std::nothrow) Backend(bridge_, auth_);
  gSession = gBackend != nullptr ? new (std::nothrow) BleSession(*gBackend) : nullptr;
  if (queue_ == nullptr || gSession == nullptr) {
    releaseSession();
    notStarted_ = "allocation failed";
    heapAfter_ = freeInternalHeap();
    return false;
  }
  gBleLink = this;

  const BleStartupResult result = runBleStartup(*this);
  heapAfter_ = freeInternalHeap();
  if (result != BleStartupResult::Started) {
    releaseSession();
    notStarted_ = bleStartupFailureText(result);
    return false;
  }
  started_ = true;
  notStarted_ = "";
  return true;
}

bool BleLink::createWorker() {
  TaskHandle_t handle = nullptr;
  if (xTaskCreatePinnedToCore(&BleLink::workerEntry, "vx_ble", kWorkerStack, this, 1, &handle, 0) !=
      pdPASS) {
    return false;
  }
  worker_ = handle;
  return true;
}

// Only before the stack serves a client: the worker is then blocked on its
// empty queue and holds nothing.
void BleLink::deleteWorker() {
  if (worker_ != nullptr) {
    vTaskDelete(static_cast<TaskHandle_t>(worker_));
    worker_ = nullptr;
  }
}

// Frees what begin() allocated (after the worker is gone). The GATT
// callbacks check queue_ before using it.
void BleLink::releaseSession() {
  if (queue_ != nullptr) {
    QueueHandle_t queue = static_cast<QueueHandle_t>(queue_);
    queue_ = nullptr;
    vQueueDelete(queue);
  }
  delete gSession;
  gSession = nullptr;
  delete gBackend;
  gBackend = nullptr;
}

// BLEDevice::init() returns nothing and marks itself initialized before it
// starts the controller and Bluedroid, so the result is checked here.
bool BleLink::startStack() {
  BLEDevice::init(config::kBleDeviceName);
  return esp_bluedroid_get_status() == ESP_BLUEDROID_STATUS_ENABLED;
}

bool BleLink::buildService() {
  BLEDevice::setMTU(config::kBleMtu);
  BLEDevice::setEncryptionLevel(config::kBleRequireMitm ? ESP_BLE_SEC_ENCRYPT_MITM
                                                        : ESP_BLE_SEC_ENCRYPT);
  BLEDevice::setSecurityCallbacks(&gSecurityCallbacks);
  static BLESecurity security;
  security.setAuthenticationMode(config::kBleRequireMitm ? ESP_LE_AUTH_REQ_SC_MITM_BOND
                                                         : ESP_LE_AUTH_REQ_SC_BOND);
  security.setCapability(config::kBleRequireMitm ? ESP_IO_CAP_OUT : ESP_IO_CAP_NONE);
  security.setInitEncryptionKey(ESP_BLE_ENC_KEY_MASK | ESP_BLE_ID_KEY_MASK);
  security.setRespEncryptionKey(ESP_BLE_ENC_KEY_MASK | ESP_BLE_ID_KEY_MASK);
  security.setKeySize(16);

  const esp_gatt_perm_t readEnc =
      config::kBleRequireMitm ? ESP_GATT_PERM_READ_ENC_MITM : ESP_GATT_PERM_READ_ENCRYPTED;
  const esp_gatt_perm_t writeEnc =
      config::kBleRequireMitm ? ESP_GATT_PERM_WRITE_ENC_MITM : ESP_GATT_PERM_WRITE_ENCRYPTED;

  BLEServer* server = BLEDevice::createServer();
  if (server == nullptr) {
    return false;
  }
  server->setCallbacks(&gServerCallbacks);
  BLEService* service = server->createService(BLEUUID(kServiceUuid));
  if (service == nullptr) {
    return false;
  }

  BLECharacteristic* info =
      service->createCharacteristic(BLEUUID(kInfoUuid), BLECharacteristic::PROPERTY_READ);
  BLECharacteristic* request = service->createCharacteristic(
      BLEUUID(kRequestUuid),
      BLECharacteristic::PROPERTY_WRITE | BLECharacteristic::PROPERTY_WRITE_NR);
  BLECharacteristic* response =
      service->createCharacteristic(BLEUUID(kResponseUuid), BLECharacteristic::PROPERTY_NOTIFY);
  if (info == nullptr || request == nullptr || response == nullptr) {
    return false;
  }
  info->setAccessPermissions(ESP_GATT_PERM_READ);  // no secrets; readable before pairing
  info->setCallbacks(&gInfoCallbacks);
  request->setAccessPermissions(writeEnc);
  request->setCallbacks(&gRequestCallbacks);
  response->setAccessPermissions(readEnc);
  response->setCallbacks(&gResponseCallbacks);
  static BLE2902 cccd;
  cccd.setAccessPermissions(ESP_GATT_PERM_READ | writeEnc);
  response->addDescriptor(&cccd);

  service->start();
  server_ = server;
  response_ = response;
  info_ = info;
  refreshInfo();
  return true;
}

void BleLink::startAdvertising() {
  BLEAdvertising* advertising = BLEDevice::getAdvertising();
  advertising->addServiceUUID(BLEUUID(kServiceUuid));
  advertising->setScanResponse(true);
  BLEDevice::startAdvertising();
}

void BleLink::refreshInfo() {
  if (info_ == nullptr) {
    return;
  }
  char json[160];
  JsonWriter w(json, sizeof(json));
  w.beginObject();
  w.fieldString("service", "VisionX");
  w.fieldString("name", "VisionX V1");
  w.fieldString("firmware", config::kFirmwareVersion);
  writeBleVersionFields(w);
  w.fieldUint("mtu", mtu_);
  w.endObject();
  if (w.ok()) {
    static_cast<BLECharacteristic*>(info_)->setValue(
        reinterpret_cast<uint8_t*>(const_cast<char*>(w.c_str())), w.length());
  }
}

void BleLink::onConnect(uint16_t) {
  connected_ = true;
  mtu_ = 23;
}

void BleLink::onDisconnect() {
  connected_ = false;
  authenticated_ = false;
  linkLost_ = true;
  gRestartAdvertising = true;
}

void BleLink::onMtu(uint16_t mtu) {
  mtu_ = mtu;
}

// Never waits: a frame that does not fit is dropped and counted, and the
// worker abandons the message it belonged to (BleTransfer).
void BleLink::onWrite(const uint8_t* data, size_t length) {
  if (queue_ == nullptr) {
    return;
  }
  FrameQueue queue(static_cast<QueueHandle_t>(queue_));
  gInbound.write(data, length, queue);
}

void BleLink::onPasskey(uint32_t passkey) {
  passkey_ = passkey;
  passkeyPending_ = true;
}

void BleLink::onPairingResult(bool success) {
  pairingResult_ = success ? 1 : 0;
}

void BleLink::update(DisplayManager& display, uint32_t) {
  if (passkeyPending_) {
    passkeyPending_ = false;
    char text[48];
    snprintf(text, sizeof(text), "Bluetooth pairing\ncode: %06lu", static_cast<unsigned long>(passkey_));
    display.showText(text, kPasskeyShowMs);
  }
  const int8_t result = pairingResult_;
  if (result >= 0) {
    pairingResult_ = -1;
    display.showMessage(result == 1 ? "Bluetooth paired" : "Bluetooth pairing\nfailed",
                        kPairingResultShowMs);
  }
}

BleLinkStatus BleLink::status() const {
  BleLinkStatus s;
  s.started = started_;
  s.connected = connected_;
  s.authenticated = authenticated_;
  s.mtu = mtu_;
  s.freeHeapBefore = heapBefore_;
  s.freeHeapAfter = heapAfter_;
  s.notStartedReason = notStarted_;
  s.rxFramesDropped = gInbound.dropped();  // atomic
  portENTER_CRITICAL(&gStatsLock);
  s.rxFramingErrors = rxFramingErrors_;
  s.txMessagesAborted = txAborted_;
  s.txLastFailedFrame = txLastFailedFrame_;
  portEXIT_CRITICAL(&gStatsLock);
  return s;
}

void BleLink::workerEntry(void* self) {
  static_cast<BleLink*>(self)->worker();
}

// Notifications, one frame each. A frame that fails every attempt ends the
// message there (no continuation after a gap); the next message starts with
// a new counter and a START frame, which the website takes as a new message.
void BleLink::sendMessage(const char* message, size_t length) {
  if (!connected_ || response_ == nullptr || length == 0) {
    return;
  }
  class NotifySink : public ble::IFrameSink {
   public:
    NotifySink(BLECharacteristic* c, const volatile bool& connected) : c_(c), connected_(connected) {}
    bool linkUp() override { return connected_; }
    bool sendFrame(const uint8_t* frame, size_t length) override {
      gNotifyFailed = false;
      c_->setValue(const_cast<uint8_t*>(frame), length);
      c_->notify();
      return !gNotifyFailed;
    }
    void afterFailedAttempt() override { vTaskDelay(pdMS_TO_TICKS(20)); }  // congested: let the stack drain
    void betweenFrames() override { vTaskDelay(pdMS_TO_TICKS(2)); }

   private:
    BLECharacteristic* c_;
    const volatile bool& connected_;
  };
  NotifySink sink(static_cast<BLECharacteristic*>(response_), connected_);
  const ble::SendReport report = ble::sendFramedMessage(
      reinterpret_cast<const uint8_t*>(message), length, ble::maxFrameForMtu(mtu_), counter_++,
      kNotifyRetries, gBleFrame, sizeof(gBleFrame), sink);
  if (report.result == ble::SendResult::FrameFailed) {
    portENTER_CRITICAL(&gStatsLock);
    txLastFailedFrame_ = static_cast<uint16_t>(report.failedFrame);
    ++txAborted_;  // shown by main.cpp's log
    portEXIT_CRITICAL(&gStatsLock);
  }
}

void BleLink::worker() {
  ble::InboundReader inbound(gBleRequest, sizeof(gBleRequest));
  ble::Reassembler& reassembler = inbound.reassembler();
  uint32_t lastFrameMs = 0;
  for (;;) {
    if (linkLost_) {
      linkLost_ = false;
      gSession->reset();
      authenticated_ = false;
      xQueueReset(static_cast<QueueHandle_t>(queue_));
      inbound.reset(gInbound.dropped());
    }
    if (gRestartAdvertising) {
      gRestartAdvertising = false;
      vTaskDelay(pdMS_TO_TICKS(200));
      BLEDevice::startAdvertising();
    }

    if (xQueueReceive(static_cast<QueueHandle_t>(queue_), &gWorkFrame, pdMS_TO_TICKS(50)) == pdTRUE) {
      const uint32_t now = millis();
      lastFrameMs = now;
      const ble::InboundResult taken = inbound.take(gWorkFrame);
      secureZero(gWorkFrame.data, gWorkFrame.length);
      if (taken.framesLost) {
        sendMessage(kFramesDropped, sizeof(kFramesDropped) - 1);  // that request is lost
      }
      const ble::FeedResult fed = taken.fed;
      if (fed == ble::FeedResult::Message) {
        bool justAuthenticated = false;
        const size_t n = gSession->handle(reinterpret_cast<const char*>(reassembler.data()),
                                          reassembler.length(), now, gBleResponse,
                                          sizeof(gBleResponse), &justAuthenticated);
        secureZero(gBleRequest, sizeof(gBleRequest));
        authenticated_ = gSession->authenticated();
        sendMessage(gBleResponse, n);
        if (justAuthenticated) {
          JsonWriter w(gBleEvent, sizeof(gBleEvent));
          char deviceId[kDeviceIdLength + 1];
          readDeviceId(deviceId);  // "" (sent as null) if the eFuse MAC is unreadable
          const bool known = bridge_.readSnapshot(gHelloSnapshot);
          writeHelloJson(w, now, deviceId, known ? &gHelloSnapshot : nullptr);
          if (w.ok()) {
            sendMessage(w.c_str(), w.length());
          }
        }
      } else if (fed != ble::FeedResult::Partial && fed != ble::FeedResult::Discarded) {
        portENTER_CRITICAL(&gStatsLock);
        ++rxFramingErrors_;
        portEXIT_CRITICAL(&gStatsLock);
        if (!taken.framesLost) {  // one error for one loss
          sendMessage(kFramingError, sizeof(kFramingError) - 1);
        }
      }
    } else if (inbound.checkIdle(gInbound.dropped())) {
      sendMessage(kFramesDropped, sizeof(kFramesDropped) - 1);  // e.g. a lost last frame
    } else if (reassembler.inProgress() && millis() - lastFrameMs > kPartialTimeoutMs) {
      reassembler.abandon();  // the rest of the message never came
    }

    if (gSession->authenticated() && !gSession->revalidate(millis())) {
      authenticated_ = false;  // `auth new`: no more events; the next command gets 401
      static const char kRevoked[] =
          "{\"id\":0,\"ok\":false,\"status\":401,\"error\":{\"code\":\"Unauthorized\","
          "\"message\":\"The pairing code was replaced\"}}";
      sendMessage(kRevoked, sizeof(kRevoked) - 1);
    }
    ApiEvent event;
    while (gSession->authenticated() && connected_ && bridge_.takeBleEvent(event)) {
      JsonWriter w(gBleEvent, sizeof(gBleEvent));
      writeEventJson(w, event);
      if (w.ok()) {
        sendMessage(w.c_str(), w.length());
      }
    }
  }
}

}  // namespace visionx

#endif  // ARDUINO_ARCH_ESP32
// END OF FILE: lib/BleLink/BleLink.cpp

// ================================================================================================
// FILE: lib/DeviceConsole/DeviceConsole.cpp
// ================================================================================================
// VisionX V1 - Module 22: DeviceConsole, ESP32 implementation (USB CDC Serial).
#if defined(ARDUINO_ARCH_ESP32)


#include <Arduino.h>
#include <stdarg.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>


namespace visionx {

constexpr uint32_t DeviceConsole::kBaudRate;
constexpr size_t DeviceConsole::kLineLength;

namespace {

const uint32_t kScanWaitMs = 20000;
const size_t kOutputLine = 200;

DeviceSnapshot gConsoleSnapshot;  // main loop only (too large for the stack)
NetworkScanEntry gConsoleScan[NetworkSupervisor::kMaxScanEntries];

// SSIDs are printed byte for byte (UTF-8 passes through) except control
// characters, which become '?'.
void printableSsid(const char* ssid, char (&out)[34]) {
  size_t n = 0;
  for (; n < 32 && ssid[n] != '\0'; ++n) {
    const unsigned char c = static_cast<unsigned char>(ssid[n]);
    out[n] = (c < 0x20 || c == 0x7F) ? '?' : static_cast<char>(c);
  }
  out[n] = '\0';
}

bool parseSlot(const char* text, uint8_t& out) {
  if (text == nullptr || text[0] < '0' || text[0] > '9' || text[1] != '\0') {
    return false;
  }
  const int v = text[0] - '0';
  if (v >= static_cast<int>(NetworkStore::kMaxNetworks)) {
    return false;
  }
  out = static_cast<uint8_t>(v);
  return true;
}

bool parseIndex(const char* text, size_t& out) {
  if (text == nullptr || *text == '\0') {
    return false;
  }
  size_t v = 0;
  for (const char* p = text; *p != '\0'; ++p) {
    if (*p < '0' || *p > '9' || v > 1000) {
      return false;
    }
    v = v * 10 + static_cast<size_t>(*p - '0');
  }
  out = v;
  return true;
}

const char* storeResultText(NetworkStoreResult r) {
  switch (r) {
    case NetworkStoreResult::Ok: return "ok";
    case NetworkStoreResult::InvalidSsid: return "invalid SSID (1-32 bytes, no control characters)";
    case NetworkStoreResult::InvalidPassphrase:
      return "invalid password (8-63 printable ASCII characters, or empty for an open network)";
    case NetworkStoreResult::InvalidSlot: return "no network in that slot";
    case NetworkStoreResult::Full: return "all slots are used; delete one first ('wifi del <slot>')";
    case NetworkStoreResult::PersistFailed:
      return "changed for this session only: writing NVS failed";
    case NetworkStoreResult::NotLoaded: return "network storage is not loaded";
  }
  return "unknown result";
}

}  // namespace

DeviceConsole::DeviceConsole(NetworkSupervisor& network, ApiBridge& api, HttpApi& http)
    : network_(network),
      api_(api),
      http_(http),
      started_(false),
      mode_(InputMode::Command),
      lineLength_(0),
      lastWasCr_(false),
      pendingPhone_(false),
      pendingOpenAllowed_(false),
      passwordLength_(0),
      passwordTooLong_(false),
      waitingForScan_(false),
      scanIdBefore_(0),
      scanRequestMs_(0),
      droppedLines_(0) {
  memset(line_, 0, sizeof(line_));
  memset(pendingSsid_, 0, sizeof(pendingSsid_));
  memset(password_, 0, sizeof(password_));
}

void DeviceConsole::begin() {
  if (started_) {
    return;
  }
  Serial.begin(kBaudRate);
#if ARDUINO_USB_MODE && ARDUINO_USB_CDC_ON_BOOT
  Serial.setTxTimeoutMs(0);  // never wait for a host that is not reading
#endif
  started_ = true;
  print("\r\nVisionX V1 firmware %s. Type 'help' for commands.\r\n", config::kFirmwareVersion);
}

uint32_t DeviceConsole::droppedLines() const {
  return droppedLines_;
}

void DeviceConsole::write(const char* text, size_t length) {
  if (!started_ || length == 0) {
    return;
  }
  if (Serial.availableForWrite() < static_cast<int>(length)) {
    if (droppedLines_ != UINT32_MAX) {
      ++droppedLines_;
    }
    return;
  }
  Serial.write(reinterpret_cast<const uint8_t*>(text), length);
}

void DeviceConsole::print(const char* format, ...) {
  char buffer[kOutputLine];
  va_list args;
  va_start(args, format);
  const int n = vsnprintf(buffer, sizeof(buffer), format, args);
  va_end(args);
  if (n > 0) {
    write(buffer, (static_cast<size_t>(n) < sizeof(buffer)) ? static_cast<size_t>(n)
                                                              : sizeof(buffer) - 1);
  }
}

void DeviceConsole::log(const char* format, ...) {
  char buffer[kOutputLine];
  const uint32_t now = millis();
  int n = snprintf(buffer, sizeof(buffer), "[%6lu.%03lu] ", static_cast<unsigned long>(now / 1000),
                   static_cast<unsigned long>(now % 1000));
  if (n < 0) {
    return;
  }
  size_t used = static_cast<size_t>(n);
  va_list args;
  va_start(args, format);
  n = vsnprintf(buffer + used, sizeof(buffer) - used - 2, format, args);
  va_end(args);
  if (n < 0) {
    return;
  }
  used += (static_cast<size_t>(n) < sizeof(buffer) - used - 2) ? static_cast<size_t>(n)
                                                                : sizeof(buffer) - used - 3;
  buffer[used++] = '\r';
  buffer[used++] = '\n';
  write(buffer, used);
}

void DeviceConsole::prompt() {
  write("> ", 2);
}

void DeviceConsole::update(uint32_t nowMs) {
  if (!started_) {
    return;
  }
  while (Serial.available() > 0) {
    const int c = Serial.read();
    if (c < 0) {
      break;
    }
    if (c == '\r' || c == '\n') {
      if (c == '\n' && lastWasCr_) {
        lastWasCr_ = false;
        continue;  // the \n of a \r\n pair
      }
      lastWasCr_ = (c == '\r');
      write("\r\n", 2);
      handleLine(nowMs);
      return;  // at most one command per update
    }
    lastWasCr_ = false;
    if (c == 0x03) {  // Ctrl-C: cancel any input
      secureZero(password_, sizeof(password_));
      passwordLength_ = 0;
      passwordTooLong_ = false;
      lineLength_ = 0;
      mode_ = InputMode::Command;
      write("^C\r\n", 4);
      prompt();
      continue;
    }
    if (c == 0x08 || c == 0x7F) {  // backspace
      if (mode_ == InputMode::Password) {
        if (passwordLength_ > 0) {
          --passwordLength_;
          password_[passwordLength_] = '\0';
          write("\b \b", 3);
        }
      } else if (lineLength_ > 0) {
        --lineLength_;
        write("\b \b", 3);
      }
      continue;
    }
    if (c < 0x20) {
      continue;
    }
    if (mode_ == InputMode::Password) {
      if (passwordLength_ < NetworkStore::kMaxPassphraseLength) {
        password_[passwordLength_++] = static_cast<char>(c);
        password_[passwordLength_] = '\0';
        write("*", 1);
      } else {
        passwordTooLong_ = true;
      }
      continue;
    }
    if (lineLength_ < kLineLength) {
      line_[lineLength_++] = static_cast<char>(c);
      const char echo = static_cast<char>(c);
      write(&echo, 1);
    }
  }

  if (waitingForScan_) {
    if (network_.lastScanId() != scanIdBefore_) {
      waitingForScan_ = false;
      printScan();
      prompt();
    } else if (static_cast<uint32_t>(nowMs - scanRequestMs_) >= kScanWaitMs) {
      waitingForScan_ = false;
      print("No scan result yet (the device scans at most every 10 s, and not while it is "
            "joining a network). Try 'wifi scan' again.\r\n");
      prompt();
    }
  }
}

void DeviceConsole::handleLine(uint32_t nowMs) {
  if (mode_ == InputMode::Password) {
    finishAdd();
    prompt();
    return;
  }
  line_[lineLength_] = '\0';
  lineLength_ = 0;
  if (mode_ == InputMode::Ssid) {
    mode_ = InputMode::Command;
    if (!NetworkStore::isValidSsid(line_)) {
      print("Invalid SSID (1-32 bytes, no control characters).\r\n");
      prompt();
      return;
    }
    startAdd(line_, pendingPhone_, true);
    return;
  }
  if (mode_ == InputMode::ConfirmForgetAll) {
    mode_ = InputMode::Command;
    if (strcmp(line_, "yes") == 0) {
      const NetworkStoreResult r = network_.store().clearAll();
      print("Forget all networks: %s.\r\n", storeResultText(r));
    } else {
      print("Cancelled.\r\n");
    }
    prompt();
    return;
  }
  if (mode_ == InputMode::ConfirmNewToken) {
    mode_ = InputMode::Command;
    if (strcmp(line_, "yes") == 0) {
      if (http_.rotateToken()) {
        print("New pairing code created; every dashboard must pair again. 'auth show' prints it.\r\n");
        log("Pairing code replaced (console)");
      } else {
        print("Could not save a new pairing code; the old one stays valid.\r\n");
      }
    } else {
      print("Cancelled.\r\n");
    }
    prompt();
    return;
  }
  runCommand(line_, nowMs);
  if (mode_ == InputMode::Command && !waitingForScan_) {
    prompt();
  }
}

void DeviceConsole::runCommand(char* line, uint32_t nowMs) {
  char* rest = nullptr;
  char* command = strtok_r(line, " \t", &rest);
  if (command == nullptr) {
    return;
  }
  if (strcmp(command, "help") == 0) {
    print("Commands:\r\n"
          "  status | errors\r\n"
          "  wifi list | wifi scan | wifi check\r\n"
          "  wifi add <n> [phone]     save network <n> from 'wifi scan'\r\n"
          "  wifi add [phone]         type the SSID yourself\r\n"
          "  wifi del <slot> | wifi phone <slot> on|off | wifi forget-all\r\n"
          "  wifi mode auto | wifi mode phone | wifi mode manual <slot>\r\n"
          "  wifi setup | wifi setup stop   setup network + website (192.168.4.1/setup)\r\n"
          "  auth show | auth new       dashboard pairing code\r\n"
          "Passwords are never shown or logged. Ctrl-C cancels an entry.\r\n");
    return;
  }
  if (strcmp(command, "status") == 0) {
    printStatus(nowMs);
    return;
  }
  if (strcmp(command, "errors") == 0) {
    printErrors();
    return;
  }
  if (strcmp(command, "wifi") == 0) {
    wifiCommand(rest, nowMs);
    return;
  }
  if (strcmp(command, "auth") == 0) {
    authCommand(rest);
    return;
  }
  print("Unknown command '%s'. Type 'help'.\r\n", command);
}

void DeviceConsole::wifiCommand(char* args, uint32_t nowMs) {
  char* rest = nullptr;
  char* sub = strtok_r(args, " \t", &rest);
  char* arg1 = strtok_r(nullptr, " \t", &rest);
  char* arg2 = strtok_r(nullptr, " \t", &rest);
  NetworkStore& store = network_.store();

  if (sub == nullptr || strcmp(sub, "list") == 0) {
    printSaved();
    return;
  }
  if (strcmp(sub, "scan") == 0) {
    scanIdBefore_ = network_.lastScanId();
    scanRequestMs_ = nowMs;
    waitingForScan_ = true;
    network_.requestScan();
    print("Scanning...\r\n");
    return;
  }
  if (strcmp(sub, "add") == 0) {
    const bool phoneFirst = arg1 != nullptr && strcmp(arg1, "phone") == 0;
    size_t index = 0;
    if (arg1 == nullptr || phoneFirst) {
      pendingPhone_ = phoneFirst;
      mode_ = InputMode::Ssid;
      print("SSID (exactly as broadcast; Ctrl-C cancels): ");
      return;
    }
    if (!parseIndex(arg1, index)) {
      print("Usage: wifi add <n> [phone]   (n from 'wifi scan')\r\n");
      return;
    }
    const size_t n = network_.lastScan(gConsoleScan, NetworkSupervisor::kMaxScanEntries);
    if (index == 0 || index > n) {
      print("No network %u in the last scan; run 'wifi scan' first.\r\n",
            static_cast<unsigned>(index));
      return;
    }
    const NetworkScanEntry& e = gConsoleScan[index - 1];
    char ssid[sizeof(e.ssid)];
    memcpy(ssid, e.ssid, sizeof(ssid));
    ssid[sizeof(ssid) - 1] = '\0';
    if (ssid[0] == '\0') {
      print("That network hides its SSID; use 'wifi add' and type it.\r\n");
      return;
    }
    const bool phone = arg2 != nullptr && strcmp(arg2, "phone") == 0;
    startAdd(ssid, phone, !e.secured);
    return;
  }
  if (strcmp(sub, "del") == 0) {
    uint8_t slot = 0;
    if (!parseSlot(arg1, slot)) {
      print("Usage: wifi del <slot>   (slot from 'wifi list')\r\n");
      return;
    }
    print("Delete slot %u: %s.\r\n", slot, storeResultText(store.remove(slot)));
    return;
  }
  if (strcmp(sub, "phone") == 0) {
    uint8_t slot = 0;
    const bool on = arg2 != nullptr && strcmp(arg2, "on") == 0;
    const bool off = arg2 != nullptr && strcmp(arg2, "off") == 0;
    if (!parseSlot(arg1, slot) || (!on && !off)) {
      print("Usage: wifi phone <slot> on|off\r\n");
      return;
    }
    print("Phone hotspot flag: %s.\r\n", storeResultText(store.setPhoneHotspot(slot, on)));
    return;
  }
  if (strcmp(sub, "mode") == 0) {
    NetworkMode mode = NetworkMode::Automatic;
    if (!parseNetworkMode(arg1, mode)) {
      print("Usage: wifi mode auto | wifi mode phone | wifi mode manual <slot>\r\n");
      return;
    }
    uint8_t slot = 0;
    if (mode == NetworkMode::Manual && !parseSlot(arg2, slot)) {
      print("Usage: wifi mode manual <slot>\r\n");
      return;
    }
    if (!network_.setMode(mode, slot)) {
      print("Mode not changed.\r\n");
      return;
    }
    if (mode == NetworkMode::Manual) {
      print("Mode: manual (slot %u). Not saved across reboots.\r\n", slot);
    } else {
      print("Mode: %s. Not saved across reboots.\r\n", networkModeName(mode));
    }
    return;
  }
  if (strcmp(sub, "setup") == 0) {
    if (arg1 != nullptr && strcmp(arg1, "stop") == 0) {
      network_.stopSetup(nowMs);
      print("Setup network closing.\r\n");
    } else if (network_.startSetup(false, nowMs)) {
      print("Opening the setup network; its name follows in the log, its password is on the "
            "display.\r\n");
    } else {
      print("The setup network is already open ('wifi setup stop' closes it).\r\n");
    }
    return;
  }
  if (strcmp(sub, "check") == 0) {
    if (network_.requestInternetCheck()) {
      print("Internet test started; see 'status' in a few seconds.\r\n");
    } else {
      print("Not connected to Wi-Fi (or a test is already running).\r\n");
    }
    return;
  }
  if (strcmp(sub, "forget-all") == 0) {
    mode_ = InputMode::ConfirmForgetAll;
    print("Forget every saved network? Type 'yes' to confirm: ");
    return;
  }
  print("Unknown wifi command. Type 'help'.\r\n");
}

// The pairing code is printed only on this explicit request over USB (a
// person with the device in hand); the event log never contains it.
void DeviceConsole::authCommand(char* args) {
  char* rest = nullptr;
  char* sub = strtok_r(args, " \t", &rest);
  if (sub != nullptr && strcmp(sub, "show") == 0) {
    char code[DeviceAuth::kFormattedLength + 1];
    if (http_.pairingCode(code)) {
      print("Pairing code: %s\r\nEnter it in the dashboard's pairing box. Keep it private.\r\n", code);
      secureZero(code, sizeof(code));
    } else {
      print("No pairing code yet: it is created when the glasses first join Wi-Fi.\r\n");
    }
    return;
  }
  if (sub != nullptr && strcmp(sub, "new") == 0) {
    mode_ = InputMode::ConfirmNewToken;
    print("Replace the pairing code? Every paired dashboard stops working. Type 'yes': ");
    return;
  }
  print("Usage: auth show | auth new\r\n");
}

void DeviceConsole::startAdd(const char* ssid, bool phone, bool openAllowed) {
  memset(pendingSsid_, 0, sizeof(pendingSsid_));
  strncpy(pendingSsid_, ssid, NetworkStore::kMaxSsidLength);
  pendingPhone_ = phone;
  pendingOpenAllowed_ = openAllowed;
  secureZero(password_, sizeof(password_));
  passwordLength_ = 0;
  passwordTooLong_ = false;
  mode_ = InputMode::Password;
  char shown[34];
  printableSsid(pendingSsid_, shown);
  if (openAllowed) {
    print("Password for \"%s\" (not shown; Enter alone = open network): ", shown);
  } else {
    print("Password for \"%s\" (not shown): ", shown);
  }
}

void DeviceConsole::finishAdd() {
  mode_ = InputMode::Command;
  password_[passwordLength_] = '\0';
  const bool tooLong = passwordTooLong_;
  const bool empty = passwordLength_ == 0;
  NetworkStoreResult r = NetworkStoreResult::InvalidPassphrase;
  uint8_t slot = 0;
  if (!tooLong && !(empty && !pendingOpenAllowed_)) {
    r = network_.store().add(pendingSsid_, password_, pendingPhone_, &slot);
  }
  secureZero(password_, sizeof(password_));
  passwordLength_ = 0;
  passwordTooLong_ = false;

  char shown[34];
  printableSsid(pendingSsid_, shown);
  if (empty && !pendingOpenAllowed_) {
    print("\"%s\" is a secured network; a password is required. Nothing saved.\r\n", shown);
    return;
  }
  if (r == NetworkStoreResult::Ok || r == NetworkStoreResult::PersistFailed) {
    print("Saved \"%s\" in slot %u%s: %s. VisionX connects automatically.\r\n", shown, slot,
          pendingPhone_ ? " (phone hotspot)" : "", storeResultText(r));
    return;
  }
  print("Not saved: %s.\r\n", storeResultText(r));
}

void DeviceConsole::printSaved() {
  const NetworkStore& store = network_.store();
  const NetworkStatus status = network_.status(millis());
  print("Saved networks (%u of %u):\r\n", static_cast<unsigned>(store.count()),
        static_cast<unsigned>(NetworkStore::kMaxNetworks));
  for (uint8_t slot = 0; slot < NetworkStore::kMaxNetworks; ++slot) {
    SavedNetwork n;
    if (!store.get(slot, n)) {
      continue;
    }
    char shown[34];
    printableSsid(n.ssid, shown);
    print("  slot %u  \"%s\"%s%s, %u connection(s)%s\r\n", slot, shown,
          n.phoneHotspot ? "  [phone hotspot]" : "", n.open ? "  [open]" : "",
          static_cast<unsigned>(n.successes),
          (status.currentSlot == static_cast<int>(slot)) ? "  <- in use" : "");
  }
  if (status.mode == NetworkMode::Manual) {
    print("Mode: manual (slot %d)\r\n", status.manualSlot);
  } else {
    print("Mode: %s\r\n", networkModeName(status.mode));
  }
}

void DeviceConsole::printScan() {
  const size_t n = network_.lastScan(gConsoleScan, NetworkSupervisor::kMaxScanEntries);
  if (n == 0) {
    print("No networks found.\r\n");
    return;
  }
  const NetworkStore& store = network_.store();
  print("Visible networks (strongest first):\r\n");
  for (size_t i = 0; i < n; ++i) {
    const NetworkScanEntry& e = gConsoleScan[i];
    char ssid[sizeof(e.ssid)];
    memcpy(ssid, e.ssid, sizeof(ssid));
    ssid[sizeof(ssid) - 1] = '\0';
    char shown[34];
    printableSsid(ssid, shown);
    print("  %2u  %-32s %4d dBm  ch %2u  %s%s\r\n", static_cast<unsigned>(i + 1),
          shown[0] != '\0' ? shown : "(hidden)", e.rssi, e.channel, e.secured ? "secured" : "open",
          store.findSsid(ssid) >= 0 ? "  [saved]" : "");
  }
  print("Save one with: wifi add <number>   (add 'phone' for the phone hotspot)\r\n");
}

void DeviceConsole::printStatus(uint32_t nowMs) {
  const bool known = api_.readSnapshot(gConsoleSnapshot);
  const DeviceSnapshot& s = gConsoleSnapshot;
  const NetworkStatus n = network_.status(nowMs);
  print("VisionX V1 %s, up %lu s\r\n", config::kFirmwareVersion,
        static_cast<unsigned long>(nowMs / 1000));
  if (known) {
    print("State: %s%s%s\r\n", StateMachine::stateName(s.state),
          (s.faultText != nullptr && s.faultText[0] != '\0') ? "  fault: " : "",
          (s.faultText != nullptr) ? s.faultText : "");
    print("Camera: %s (PID 0x%02X), last error %s, %lu failed capture(s)\r\n",
          cameraStateName(s.camera.state), s.camera.sensorPid, cameraErrorName(s.camera.lastError),
          static_cast<unsigned long>(s.camera.captureFailures));
    if (s.storage.capacityKnown) {
      print("Storage: %s %s, %lu photo(s), %lu MB free of %lu MB, last %s\r\n",
            storageStateName(s.storage.state), storageCardTypeName(s.storage.cardType),
            static_cast<unsigned long>(s.storage.imageCount),
            static_cast<unsigned long>(s.storage.freeBytes / (1024ull * 1024ull)),
            static_cast<unsigned long>(s.storage.totalBytes / (1024ull * 1024ull)),
            s.storage.lastSavedName[0] != '\0' ? s.storage.lastSavedName : "-");
    } else {
      print("Storage: %s (last result %s)\r\n", storageStateName(s.storage.state),
            storageResultName(s.storage.lastResult));
    }
    if (s.displayPanelFound) {
      print("Display: %s, panel at 0x%02X\r\n", displayStateName(s.display.state),
            s.displayAddress);
    } else {
      print("Display: %s (%s), no panel found\r\n", displayStateName(s.display.state),
            displayErrorName(s.display.lastError));
    }
    print("Touch: %s%s, encoder position %ld\r\n", touchStateName(s.touch.state),
          s.touch.polarityProvisional ? " (polarity provisional)" : "",
          static_cast<long>(s.encoderPosition));
  } else {
    print("Device status not published yet.\r\n");
  }

  char shown[34];
  printableSsid(n.ssid, shown);
  if (n.connected) {
    print("Wi-Fi: connected to \"%s\", %s, %d dBm, channel %u, up %lu s, %lu reconnect(s)\r\n",
          shown, n.ipv4, n.rssiDbm, n.channel, static_cast<unsigned long>(n.connectedForMs / 1000),
          static_cast<unsigned long>(n.reconnectCount));
    print("Open http://%s/ or http://%s.local/\r\n", n.ipv4, config::kMdnsHostname);
  } else {
    print("Wi-Fi: %s%s%s%s, %u saved network(s)\r\n", wifiStateName(n.wifiState),
          shown[0] != '\0' ? " \"" : "", shown, shown[0] != '\0' ? "\"" : "", n.savedCount);
    if (n.savedCount == 0) {
      print("No network saved yet: run 'wifi scan', then 'wifi add <number>'.\r\n");
    }
  }
  if (n.mode == NetworkMode::Manual) {
    print("Selection: manual (slot %d), %s", n.manualSlot, networkPolicyStateName(n.policyState));
  } else {
    print("Selection: %s, %s", networkModeName(n.mode), networkPolicyStateName(n.policyState));
  }
  if (n.waitRemainingMs != 0) {
    print(", next scan in %lu s", static_cast<unsigned long>(n.waitRemainingMs / 1000));
  }
  print(", %lu scan(s)\r\n", static_cast<unsigned long>(n.scanCount));
  if (n.qualityKnown) {
    print("Gateway: %u ms, %u%% loss (%lu s ago)\r\n", n.latencyMs, n.lossPercent,
          static_cast<unsigned long>(n.qualityAgeMs / 1000));
  }
  print("Internet: %s\r\n", internetStateName(n.internet));
  const ApiClientActivity a = api_.clientActivity();
  if (a.requestSeen) {
    print("Dashboard: %u WebSocket client(s), last request %lu s ago\r\n", a.webSocketClients,
          static_cast<unsigned long>((nowMs - a.lastRequestMs) / 1000));
  } else {
    print("Dashboard: no request yet\r\n");
  }
  if (a.webSocketClients != 0 || api_.droppedEvents() != 0 || droppedLines_ != 0) {
    print("Dropped: %lu live event(s), %lu console line(s)\r\n",
          static_cast<unsigned long>(api_.droppedEvents()), static_cast<unsigned long>(droppedLines_));
  }
}

void DeviceConsole::printErrors() {
  if (!api_.readSnapshot(gConsoleSnapshot)) {
    print("Device status not published yet.\r\n");
    return;
  }
  const DeviceSnapshot& s = gConsoleSnapshot;
  print("Errors since boot: %lu warning(s), %lu error(s), %lu critical\r\n",
        static_cast<unsigned long>(s.errorStats.warnings),
        static_cast<unsigned long>(s.errorStats.errors),
        static_cast<unsigned long>(s.errorStats.criticals));
  for (uint8_t i = 0; i < s.recentErrorCount && i < kApiRecentErrors; ++i) {
    const ErrorRecord& r = s.recentErrors[i];
    print("  #%lu at %lu ms: %s %s %s (%s)\r\n", static_cast<unsigned long>(r.sequence),
          static_cast<unsigned long>(r.timeMs), ErrorManager::severityName(r.severity),
          ErrorManager::sourceName(r.source), ErrorManager::eventName(r.event),
          errorCodeName(r.source, r.code));
  }
}

}  // namespace visionx

#endif  // ARDUINO_ARCH_ESP32
// END OF FILE: lib/DeviceConsole/DeviceConsole.cpp

// ================================================================================================
// FILE: lib/VisionXController/VisionXController.cpp
// ================================================================================================
// VisionX V1 - Module 13: VisionXController. Pure C++11 orchestration; every
// hardware action goes through the owning manager's public API.

#include <stdio.h>
#include <string.h>


namespace visionx {

constexpr size_t VisionXController::kRxBufferSize;
constexpr uint32_t VisionXController::kSavedMessageMs;
constexpr uint32_t VisionXController::kHintMessageMs;
constexpr uint32_t VisionXController::kAnalyzeNoteMs;
constexpr uint32_t VisionXController::kPageRequestRetryMs;
constexpr uint32_t VisionXController::kRecordIndicatorMs;
constexpr uint32_t VisionXController::kNetworkMessageMs;
constexpr uint32_t VisionXController::kSnapshotIntervalMs;
constexpr uint32_t VisionXController::kEncoderLongPressMs;
constexpr uint32_t VisionXController::kPairingCodeMs;
constexpr uint32_t VisionXController::kPairShowIntervalMs;
constexpr uint32_t VisionXController::kLoopStallMs;
constexpr uint32_t VisionXController::kDiagnosticsIntervalMs;

namespace {

PhoneDeviceState toPhoneState(OperatingState state) {
  switch (state) {
    case OperatingState::Booting:
      return PhoneDeviceState::Starting;
    case OperatingState::Idle:
      return PhoneDeviceState::Ready;
    case OperatingState::Capturing:
      return PhoneDeviceState::Capturing;
    case OperatingState::Saving:
      return PhoneDeviceState::Saving;
    case OperatingState::Transferring:
      return PhoneDeviceState::Transferring;
    case OperatingState::Recording:
      return PhoneDeviceState::Capturing;  // phone protocol v1 has no recording state
    case OperatingState::Fault:
      return PhoneDeviceState::Fault;
    default:
      return PhoneDeviceState::Unknown;
  }
}

DisplayAvailability cameraAvailability(CameraState state) {
  switch (state) {
    case CameraState::Ready:
      return DisplayAvailability::Ready;
    case CameraState::InitFailed:
    case CameraState::ModeError:
      return DisplayAvailability::Failed;
    default:
      return DisplayAvailability::Unknown;
  }
}

const char* faultText(FaultReason reason) {
  switch (reason) {
    case FaultReason::CameraInit:
      return "Camera init failed";
    case FaultReason::StorageInit:
      return "Storage init failed";
    case FaultReason::StorageMedia:
      return "Storage card error";
    case FaultReason::StateMismatch:
      return "Internal state error";
    default:
      return "Fault";
  }
}

// HTTP status of a StorageManager result for a read or list request.
ApiStatus storageApiStatus(StorageResult result) {
  switch (result) {
    case StorageResult::Ok:
      return ApiStatus::Ok;
    case StorageResult::NotReady:
      return ApiStatus::NotReady;
    case StorageResult::NotFound:
    case StorageResult::InvalidName:
      return ApiStatus::NotFound;
    case StorageResult::InvalidArgument:
      return ApiStatus::InvalidArgument;
    case StorageResult::InsufficientSpace:
    case StorageResult::SequenceExhausted:
      return ApiStatus::StorageFull;
    default:
      return ApiStatus::MediaError;
  }
}

}  // namespace

VisionXController::VisionXController(const ControllerModules& modules)
    : m_(modules),
      started_(false),
      faultReason_(FaultReason::None),
      displayInitError_(DisplayError::None),
      touchInitError_(TouchError::None),
      gestureInitError_(GestureError::None),
      cameraInitError_(CameraError::None),
      storageInitResult_(StorageResult::Ok),
      lastCaptureError_(CameraError::None),
      lastSaveResult_(StorageResult::Ok),
      photosSaved_(0),
      captureFailures_(0),
      saveFailures_(0),
      requestsRejected_(0),
      responsesDropped_(0),
      unexpectedTransitions_(0),
      captureRanThisUpdate_(false),
      encoderPressActive_(false),
      encoderLongFired_(false),
      encoderPressStartMs_(0),
      encoderPressSuppressed_(false),
      encoderSampledSinceRecovery_(true),
      encoderReleaseTiming_(false),
      encoderReleaseSinceMs_(0),
      nowMs_(0),
      lastTransition_(TransitionResult::Accepted),
      completionPending_(false),
      completionId_(0),
      completionCode_(PhoneStatusCode::Failed),
      completionSequence_(0),
      completionSize_(0),
      responseLent_(false),
      linkWasReady_(false),
      lastLinkChanges_(0),
      viewValid_(false),
      lastView_(),
      lastViewState_(OperatingState::Booting),
      recordStartMs_(0),
      recordDurationMs_(0),
      recordNextFrameMs_(0),
      recordStopRequested_(false),
      recordCameraFailures_(0),
      recordSource_(ApiEventSource::Dashboard),
      recordIndicatorMs_(0),
      analyzeRequests_(0),
      answerPageRequests_(0),
      pageRequestSent_(false),
      pageRequestAnswer_(0),
      pageRequestPage_(0),
      pageRequestMs_(0),
      bootId_(0),
      analyzeInFlight_(false),
      analyzeSentMs_(0),
      analyzeIgnored_(0),
      pairShown_(false),
      pairShownMs_(0),
      loopTimed_(false),
      lastUpdateMs_(0),
      loopMaxMs_(0),
      loopStalls_(0),
      diagnosticsSource_(nullptr),
      wallClock_(nullptr),
      deviceId_(),
      diagnosticsRead_(false),
      diagnosticsMs_(0),
      diagnostics_(),
      httpStarted_(false),
      lastSnapshotMs_(0),
      snapshotValid_(false),
      lastPhotoSequence_(0),
      lastVideoSequence_(0),
      lastNote_(),
      snapshot_(),
      rxBuffer_() {
  diagnostics_.loopStackFreeBytes = -1;
  diagnostics_.httpStackFreeBytes = -1;
  diagnostics_.bleStackFreeBytes = -1;
}

void VisionXController::setBootId(uint32_t bootId) {
  bootId_ = bootId;
  m_.storage.setBootId(bootId);  // recorded in each MEDIA.IDX line
}

void VisionXController::setWallClock(IWallClock* clock) {
  wallClock_ = clock;
}

void VisionXController::setDeviceId(const char* deviceId) {
  memset(deviceId_, 0, sizeof(deviceId_));
  if (deviceId != nullptr) {
    strncpy(deviceId_, deviceId, sizeof(deviceId_) - 1);
  }
}

uint64_t VisionXController::captureTimeMs() {
  uint64_t ms = 0;
  if (wallClock_ == nullptr || !wallClock_->epochMs(ms)) {
    return 0;
  }
  return ms;
}

void VisionXController::setDiagnosticsSource(IDiagnosticsSource* source) {
  diagnosticsSource_ = source;
}

OperatingState VisionXController::begin(uint32_t nowMs) {
  if (started_) {
    return m_.states.state();  // startup runs once; recovery has its own path
  }
  started_ = true;
  nowMs_ = nowMs;  // timestamp for error records only; startup uses no timing of its own

  m_.console.begin();
  m_.http.prepare();  // stored pairing code
  if (!m_.api.begin()) {
    m_.console.log("ApiBridge could not start: the HTTP API will answer 503");
  }

  // Optional modules: their failure is recorded and shown, never fatal. A
  // missing or failed OLED is re-probed by DisplayManager itself (backoff
  // from config.h), and drawn as soon as it answers.
  m_.display.setRecoveryTiming(config::kOledRetryMinMs, config::kOledRetryMaxMs);
  displayInitError_ = m_.display.begin();  // NoBackend until the OLED adapter exists
  if (displayInitError_ != DisplayError::None) {
    report(ErrorSource::Display, ErrorSeverity::Warning, ErrorEvent::InitFailed,
           static_cast<uint16_t>(displayInitError_));
  }
  m_.display.showStartup("Starting");
  m_.encoder.begin();
  touchInitError_ = m_.touch.begin();
  if (touchInitError_ != TouchError::None) {
    report(ErrorSource::Touch, ErrorSeverity::Warning, ErrorEvent::InitFailed,
           static_cast<uint16_t>(touchInitError_));
  }
  gestureInitError_ = m_.gestures.begin();
  if (gestureInitError_ != GestureError::None) {
    report(ErrorSource::Gesture, ErrorSeverity::Warning, ErrorEvent::InitFailed,
           static_cast<uint16_t>(gestureInitError_));
  }
  // Communication core only: no transport exists, so the link stays down and
  // nothing is sent; no radio is started here.
  const CommResult commInit = m_.comm.begin(rxBuffer_, sizeof(rxBuffer_));
  if (commInit != CommResult::Ok) {
    report(ErrorSource::Communication, ErrorSeverity::Error, ErrorEvent::InitFailed,
           static_cast<uint16_t>(commInit));
  }
  m_.phone.resetSession();

  // Saved Wi-Fi networks; the radio starts with the first update().
  const NetworkStoreResult stored = m_.network.begin();
  const size_t savedNetworks = m_.network.store().count();
  m_.console.log("Wi-Fi: %u saved network(s)%s", static_cast<unsigned>(savedNetworks),
                 stored == NetworkStoreResult::Ok ? "" : " (network storage error)");
  if (savedNetworks == 0) {
    m_.console.log("No Wi-Fi network saved: type 'wifi scan', then 'wifi add <number>'");
  }

  startModules();
  m_.console.log("Startup: camera %s, storage %s, display %s (panel %s), touch %s -> %s",
                 cameraErrorName(cameraInitError_), storageResultName(storageInitResult_),
                 displayErrorName(displayInitError_), m_.oled.address() != 0 ? "found" : "none",
                 touchErrorName(touchInitError_), StateMachine::stateName(m_.states.state()));
  publishSnapshot(nowMs, true);
  return m_.states.state();
}

void VisionXController::update(uint32_t nowMs) {
  if (!started_) {
    return;
  }
  captureRanThisUpdate_ = false;
  nowMs_ = nowMs;
  measureLoop(nowMs);
  m_.console.update(nowMs);
  handleNetwork(nowMs);
  serviceRecording(nowMs);
  m_.encoder.update(nowMs);
  encoderSampledSinceRecovery_ = true;  // a recovery later in this update resets it
  m_.touch.update(nowMs);
  m_.gestures.update(nowMs);
  m_.comm.update(nowMs);
  checkLink();

  deliverPendingCompletion();
  receivePhoneMessage();
  handlePhoneAction();
  serviceApiRequest();
  checkAnalyzeWait(nowMs);  // after an answer in this update, before a new long press
  handleGesture();
  handleEncoder();
  pumpOutgoing(nowMs);

  refreshDisplay();
  m_.display.update(nowMs);
  publishSnapshot(nowMs, captureRanThisUpdate_);
}

ControllerStatus VisionXController::status() const {
  ControllerStatus s;
  s.started = started_;
  s.state = m_.states.state();
  s.faultReason = faultReason_;
  s.displayInitError = displayInitError_;
  s.touchInitError = touchInitError_;
  s.gestureInitError = gestureInitError_;
  s.cameraInitError = cameraInitError_;
  s.storageInitResult = storageInitResult_;
  s.lastCaptureError = lastCaptureError_;
  s.lastSaveResult = lastSaveResult_;
  s.photosSaved = photosSaved_;
  s.captureFailures = captureFailures_;
  s.saveFailures = saveFailures_;
  s.requestsRejected = requestsRejected_;
  s.responsesDropped = responsesDropped_;
  s.unexpectedTransitions = unexpectedTransitions_;
  s.phoneCompletionPending = completionPending_;
  s.httpRunning = m_.http.running();
  s.analyzeRequests = analyzeRequests_;
  s.answerPageRequests = answerPageRequests_;
  s.analyzeInFlight = analyzeInFlight_;
  s.analyzeInFlightId = analyzeInFlight_ ? analyzeRequests_ : 0;
  s.analyzeIgnored = analyzeIgnored_;
  s.bootId = bootId_;
  s.loopMaxMs = loopMaxMs_;
  s.loopStalls = loopStalls_;
  return s;
}

// The gap between two update() calls is one main-loop iteration (everything
// loop() runs). The first update() only starts the measurement: begin()'s
// blocking startup is not an iteration.
void VisionXController::measureLoop(uint32_t nowMs) {
  if (loopTimed_) {
    const uint32_t gap = nowMs - lastUpdateMs_;  // wrap-safe
    if (gap > loopMaxMs_) {
      loopMaxMs_ = gap;
    }
    if (gap > kLoopStallMs) {
      saturatingIncrement(loopStalls_);
    }
  }
  loopTimed_ = true;
  lastUpdateMs_ = nowMs;
}

// Essential modules for Idle: camera and storage (capture -> save is the
// product's core flow). Both are attempted so the status shows both results.
// CameraManager::begin() and StorageManager::begin() return at once when
// already Ready, so recovery can call this again safely.
bool VisionXController::startModules() {
  cameraInitError_ = m_.camera.begin();
  storageInitResult_ = m_.storage.begin();
  // Both failures are recorded; the fault reason names the first.
  if (cameraInitError_ != CameraError::None) {
    report(ErrorSource::Camera, ErrorSeverity::Critical, ErrorEvent::InitFailed,
           static_cast<uint16_t>(cameraInitError_));
  }
  if (storageInitResult_ != StorageResult::Ok) {
    report(ErrorSource::Storage, ErrorSeverity::Critical, ErrorEvent::InitFailed,
           static_cast<uint16_t>(storageInitResult_));
  }
  if (cameraInitError_ != CameraError::None) {
    enterFault(FaultReason::CameraInit);
    return false;
  }
  if (storageInitResult_ != StorageResult::Ok) {
    enterFault(FaultReason::StorageInit);
    return false;
  }
  if (!submit(SystemEvent::StartupCompleted)) {
    transitionRefused(SystemEvent::StartupCompleted, lastTransition_);
    enterFault(FaultReason::StateMismatch);
    return false;
  }
  faultReason_ = FaultReason::None;
  return true;
}

// Fault -> Booting -> startup again. Only from Fault and only through
// StateMachine's RecoveryRequested rule.
void VisionXController::handleRecovery() {
  if (m_.states.state() != OperatingState::Fault) {
    return;
  }
  if (!submit(SystemEvent::RecoveryRequested)) {
    // Fault + RecoveryRequested is Accepted in Module 10.
    transitionRefused(SystemEvent::RecoveryRequested, lastTransition_);
    return;
  }
  faultReason_ = FaultReason::None;
  // Whatever triggered this recovery, an encoder press made around it is not
  // a new request: ignore presses until a release is confirmed on a sample
  // taken after this point (the restart below blocks; see handleEncoder()).
  encoderPressSuppressed_ = true;
  encoderSampledSinceRecovery_ = false;
  encoderReleaseTiming_ = false;  // the release interval must begin after this point
  encoderPressActive_ = false;    // the press around the recovery never becomes a click
  encoderLongFired_ = false;
  m_.console.log("Recovery requested: restarting camera and storage");
  m_.display.clearError();
  m_.display.showStartup("Restarting");
  viewValid_ = false;  // the base screen is now Startup: redraw the status view on the next refresh
  startModules();
}

// FatalError is Accepted in every state except Fault, where it is Ignored
// (Module 10 table). Any other result means StateMachine did not enter Fault:
// the fault is then not recorded as active (counted and reported to
// ErrorManager instead), so status never claims a fault the state does not show.
void VisionXController::enterFault(FaultReason reason) {
  const TransitionResult result = m_.states.handleEvent(SystemEvent::FatalError);
  if (result != TransitionResult::Accepted && result != TransitionResult::Ignored) {
    transitionRefused(SystemEvent::FatalError, result);
    return;
  }
  faultReason_ = reason;
  uint16_t code = 0;
  if (reason == FaultReason::CameraInit) {
    code = static_cast<uint16_t>(cameraInitError_);
  } else if (reason == FaultReason::StorageInit) {
    code = static_cast<uint16_t>(storageInitResult_);
  } else if (reason == FaultReason::StorageMedia) {
    code = static_cast<uint16_t>(lastSaveResult_);
  }
  m_.display.showError(faultText(reason), code);  // code: the manager's own enum value
  m_.console.log("FAULT: %s (code %u). Recover with a 1 s touch hold or an encoder long press",
                 faultText(reason), static_cast<unsigned>(code));
}

// True only for Accepted. Ignored, Rejected and InvalidEvent all mean the
// state did not change; every caller treats false as "do not proceed".
bool VisionXController::submit(SystemEvent event) {
  lastTransition_ = m_.states.handleEvent(event);
  return lastTransition_ == TransitionResult::Accepted;
}

// With one frame buffer and CAMERA_GRAB_WHEN_EMPTY (CameraManager), the
// driver refills the buffer right after the previous frame was returned, so
// the frame waiting at a tap shows the scene from then (possibly minutes
// earlier), and after a recording it can still be QVGA. That frame is
// discarded and the next one taken; one of another size is refused
// (CameraManager.h: callers check frame().width after a resolution change).
CameraError VisionXController::captureFreshPhoto() {
  if (m_.camera.status().state == CameraState::ModeError) {
    // A restore after a recording failed: try once more, else refuse.
    const CameraError restored = m_.camera.setResolution(CameraResolution::Vga);
    if (restored != CameraError::None) {
      return restored;
    }
  }
  if (m_.camera.captureJpeg() == CameraError::None) {
    m_.camera.releaseFrame();
  }
  const CameraError error = m_.camera.captureJpeg();
  if (error != CameraError::None) {
    return error;
  }
  const CameraFrame frame = m_.camera.frame();
  if (frame.width != CameraManager::kPhotoWidth || frame.height != CameraManager::kPhotoHeight) {
    m_.camera.releaseFrame();
    return CameraError::InvalidFrame;
  }
  return CameraError::None;
}

// One complete capture -> save, synchronously. The frame is released exactly
// once, after saveJpeg() has returned (StorageManager only borrows it during
// the call). Success is reported only after StorageManager returned Ok.
VisionXController::CaptureOutcome VisionXController::runCapture(StorageImageInfo& saved,
                                                                ApiEventSource source) {
  if (!submit(SystemEvent::CaptureRequested)) {
    // A refusal leaves the state unchanged, so state() is the state the
    // request was made in. Outside Idle the refusal is expected (busy,
    // booting, Fault). Idle + CaptureRequested is Accepted in Module 10, so a
    // refusal there is a state-flow mismatch.
    if (m_.states.state() == OperatingState::Idle) {
      transitionRefused(SystemEvent::CaptureRequested, lastTransition_);
      enterFault(FaultReason::StateMismatch);
    } else {
      saturatingIncrement(requestsRejected_);
      m_.console.log("Capture refused (%s, from %s)", StateMachine::stateName(m_.states.state()),
                     apiEventSourceName(source));
    }
    return CaptureOutcome::Rejected;  // nothing captured; a phone request is completed as Failed
  }
  captureRanThisUpdate_ = true;
  lastCaptureError_ = captureFreshPhoto();
  if (lastCaptureError_ != CameraError::None) {
    saturatingIncrement(captureFailures_);
    report(ErrorSource::Camera, ErrorSeverity::Error, ErrorEvent::CaptureFailed,
           static_cast<uint16_t>(lastCaptureError_));
    if (!submit(SystemEvent::CaptureFailed)) {
      transitionRefused(SystemEvent::CaptureFailed, lastTransition_);
      enterFault(FaultReason::StateMismatch);
    }
    m_.display.showMessage("Capture failed", kSavedMessageMs);
    m_.console.log("Capture failed: %s", cameraErrorName(lastCaptureError_));
    postEvent(ApiEventType::CaptureFailed, source, 0, 0, static_cast<uint8_t>(lastCaptureError_),
              "");
    return CaptureOutcome::CaptureFailed;
  }
  if (!submit(SystemEvent::CaptureCompleted)) {
    m_.camera.releaseFrame();
    transitionRefused(SystemEvent::CaptureCompleted, lastTransition_);
    enterFault(FaultReason::StateMismatch);
    return CaptureOutcome::CaptureFailed;
  }

  const CameraFrame frame = m_.camera.frame();
  lastSaveResult_ = m_.storage.saveJpeg(frame.data, frame.length, &saved, captureTimeMs());
  m_.camera.releaseFrame();

  if (lastSaveResult_ == StorageResult::Ok) {
    saturatingIncrement(photosSaved_);
    if (!submit(SystemEvent::SaveCompleted)) {
      // The photo IS saved (StorageManager Ok) and is reported as saved; only
      // the state flow broke, so the controller also enters Fault.
      transitionRefused(SystemEvent::SaveCompleted, lastTransition_);
      enterFault(FaultReason::StateMismatch);
    }
    char text[kDisplayLineLength * 2 + 2];
    snprintf(text, sizeof(text), "Photo saved\n%s", saved.name);
    m_.display.showMessage(text, kSavedMessageMs);
    lastPhotoSequence_ = saved.sequence;
    m_.console.log("Saved %s (%lu bytes, from %s)", saved.name,
                   static_cast<unsigned long>(saved.sizeBytes), apiEventSourceName(source));
    postEvent(ApiEventType::CaptureComplete, source, static_cast<int32_t>(saved.sequence),
              static_cast<int32_t>(saved.sizeBytes), 0, saved.name, &saved.meta);
    return CaptureOutcome::Saved;
  }
  saturatingIncrement(saveFailures_);
  const bool mediaError = m_.storage.status().state == StorageState::MediaError;
  report(ErrorSource::Storage, mediaError ? ErrorSeverity::Critical : ErrorSeverity::Error,
         ErrorEvent::SaveFailed, static_cast<uint16_t>(lastSaveResult_));
  m_.console.log("Save failed: %s", storageResultName(lastSaveResult_));
  postEvent(ApiEventType::CaptureFailed, source, 1, 0, static_cast<uint8_t>(lastSaveResult_), "");
  postEvent(ApiEventType::StorageError, source, 0, 0, static_cast<uint8_t>(lastSaveResult_), "");
  if (!submit(SystemEvent::SaveFailed)) {
    transitionRefused(SystemEvent::SaveFailed, lastTransition_);
    enterFault(FaultReason::StateMismatch);
    return CaptureOutcome::SaveFailed;
  }
  // An ordinary save failure returns to Idle; a card error is fatal until a
  // recovery remounts the card (StorageManager stays in MediaError).
  if (mediaError) {
    enterFault(FaultReason::StorageMedia);
  } else {
    m_.display.showMessage("Save failed", kSavedMessageMs);
  }
  return CaptureOutcome::SaveFailed;
}

void VisionXController::requestLocalCapture(ApiEventSource source) {
  StorageImageInfo saved;
  runCapture(saved, source);  // a refusal (not Idle) is counted; no phone response for local requests
}

// Touch mapping (V1 controls, see README):
//   DoubleTap        take one photo (Idle); refused while recording or busy
//   LongPress (1 s)  Idle: start a video; Recording: stop and save it;
//                    Fault: recovery attempt
//   Tap, TripleTap   no action (reserved: future wake-up / sleep)
//   IncompleteHold   released between a tap and 1 s: no command, a hint only
// TouchGesture reports a DoubleTap only after the multi-tap gap has passed
// with no further press, so a triple tap never takes a photo. A LongPress is
// reported once per press, while the finger is still down, so the press that
// started a recording can never also stop it: stopping needs a release and a
// second, separate 1 s hold. One gesture per update; a capture that already
// ran in this update leaves the queue for the next one (photos are taken one
// at a time, each double tap exactly once).
void VisionXController::handleGesture() {
  GestureEvent gesture;
  if ((captureRanThisUpdate_ && m_.states.state() != OperatingState::Recording) ||
      !m_.gestures.popEvent(gesture)) {  // left queued for next update
    return;
  }
  switch (gesture.type) {
    case GestureType::DoubleTap:
      onTouchDoubleTap();
      break;
    case GestureType::LongPress:
      onTouchLongPress();
      break;
    case GestureType::Tap:
    case GestureType::TripleTap:
      // Reserved for a future wake-up (single) and sleep (triple): no V1 action.
      m_.console.log("Touch: %s (no action in V1)",
                     gesture.type == GestureType::Tap ? "single tap" : "triple tap");
      break;
    case GestureType::IncompleteHold:
      if (m_.states.state() == OperatingState::Idle) {
        m_.display.showMessage("Double tap: photo\nHold 1 s: video", kHintMessageMs);
      }
      break;
  }
}

void VisionXController::onTouchDoubleTap() {
  const OperatingState state = m_.states.state();
  if (state == OperatingState::Recording) {
    // Not queued for later: a photo after the video would surprise the wearer.
    saturatingIncrement(requestsRejected_);
    m_.console.log("Photo refused: recording (hold 1 s to stop)");
    showRecordingIndicator(nowMs_, true);
    return;
  }
  if (state == OperatingState::Fault) {
    saturatingIncrement(requestsRejected_);
    m_.console.log("Photo refused: Fault (hold the touch pad 1 s to recover)");
    return;  // the error screen stays; it already names the fault
  }
  if (state != OperatingState::Idle) {
    saturatingIncrement(requestsRejected_);
    m_.display.showMessage("Busy: photo\nnot taken", kSavedMessageMs);
    m_.console.log("Photo refused (%s, from touch)", StateMachine::stateName(state));
    return;
  }
  requestLocalCapture(ApiEventSource::Touch);
}

void VisionXController::onTouchLongPress() {
  const OperatingState state = m_.states.state();
  if (state == OperatingState::Fault) {
    handleRecovery();
    return;
  }
  if (state == OperatingState::Recording) {
    if (recordStopRequested_) {
      return;  // already finalizing
    }
    recordStopRequested_ = true;  // finalized by serviceRecording() in the next update
    m_.display.showMessage("Saving video...", 0);
    m_.console.log("Recording stop requested (touch)");
    postEvent(ApiEventType::VideoStopping, ApiEventSource::Touch,
              static_cast<int32_t>(nowMs_ - recordStartMs_), 0, 0, "");
    return;
  }
  if (state != OperatingState::Idle) {
    saturatingIncrement(requestsRejected_);
    m_.console.log("Recording refused (%s, from touch)", StateMachine::stateName(state));
    return;
  }
  const ApiStatus started = startRecording(kTouchRecordingMaxMs, ApiEventSource::Touch);
  if (started == ApiStatus::Ok) {
    return;
  }
  // failRecording() already reported a camera or storage failure on the
  // display; the refusals before it (card not ready, busy) are shown here.
  saturatingIncrement(requestsRejected_);
  if (started == ApiStatus::NotReady) {
    m_.display.showMessage("No video:\nSD card not ready", kSavedMessageMs);
  } else if (started == ApiStatus::Busy) {
    m_.display.showMessage("No video: busy", kSavedMessageMs);
  } else if (started == ApiStatus::StorageFull) {
    m_.display.showMessage("No video:\nSD card full", kSavedMessageMs);
  }
  m_.console.log("Recording from touch not started (%s)", apiStatusError(started).code);
}

// The pairing code on the OLED for kPairingCodeMs (POST /api/pair/show). The
// code goes to the display only: never into a reply, an event or the log.
// Ok, Unavailable (no code exists yet) or NotAllowed (the error screen is up).
ApiStatus VisionXController::showPairingCode() {
  char code[DeviceAuth::kFormattedLength + 1];
  if (!m_.http.pairingCode(code)) {
    m_.display.showMessage("No pairing code\nyet: join Wi-Fi\nfirst", kSavedMessageMs);
    return ApiStatus::Unavailable;
  }
  // "XXXX-XXXX-XXXX-XXXX-XXXX-XXXX": three groups per line.
  char text[64];
  snprintf(text, sizeof(text), "Pairing code\n%.14s\n%.14s", code, code + 15);
  const ViewResult shown = m_.display.showText(text, kPairingCodeMs);
  secureZero(code, sizeof(code));
  secureZero(text, sizeof(text));
  if (shown == ViewResult::ErrorScreenActive) {
    return ApiStatus::NotAllowed;
  }
  m_.console.log("Pairing code shown on the display for %lu s",
                 static_cast<unsigned long>(kPairingCodeMs / 1000));
  return ApiStatus::Ok;
}

// ANALYZE_MEDIA asks the companion to analyze the recent media with the
// active prompt; it chooses the photos and video itself (it keeps the synced
// library) and sends the answer back with POST /api/display. The event names
// the newest photo and video known here, and a request number that is new
// for every long press, so the companion can tell a repeated delivery from a
// new request, plus the per-boot random bootId, so deviceId + bootId +
// requestId names one request even across reboots. Nothing is analyzed on
// the glasses.
//
// In-flight guard: after a request is sent, further long presses send
// nothing ("Already analysing") until (a) POST /api/display carries this
// requestId, or any answer window (answerId != 0) arrives, (b) no companion
// is connected any more (no WebSocket and no Bluetooth client), or (c)
// kAnalyzeNoteMs (config::kAnalyzeTimeoutMs, 120 s) has passed.
void VisionXController::requestAnalyze(ApiEventSource source) {
  if (analyzeInFlight_) {
    saturatingIncrement(analyzeIgnored_);
    m_.display.showMessage("Already analysing", kHintMessageMs);
    m_.console.log("Analyze request not sent: request %lu is still in flight",
                   static_cast<unsigned long>(analyzeRequests_));
    return;
  }
  // The latest photo: the last one saved in this boot, else the highest
  // number found on the card. It must still exist (it may have been deleted).
  uint32_t sequence = lastPhotoSequence_;
  if (sequence == 0) {
    const StorageStatus storage = m_.storage.status();
    if (storage.state == StorageState::Ready && storage.imageCountKnown &&
        storage.imageCount > 0 && storage.nextSequence > 1) {
      sequence = storage.nextSequence - 1;
    }
  }
  if (sequence != 0) {
    char name[16];
    snprintf(name, sizeof(name), "IMG_%06lu.jpg", static_cast<unsigned long>(sequence));
    StorageImageInfo info;
    if (m_.storage.getImageInfo(name, info) != StorageResult::Ok) {
      sequence = 0;  // not on the card (or the card is not readable): no valid photo
    }
  }
  const ApiClientActivity clients = m_.api.clientActivity();
  if (clients.webSocketClients == 0 && clients.bleClients == 0) {
    // Nobody would receive the request: say so instead of waiting for an
    // answer that cannot come. Not counted as a request.
    m_.display.showMessage("AI: companion\nnot connected", kSavedMessageMs);
    m_.console.log("Analyze request not sent: no companion connected");
    return;
  }
  saturatingIncrement(analyzeRequests_);
  ApiEvent e;
  memset(&e, 0, sizeof(e));
  e.type = ApiEventType::AnalyzeMedia;
  e.source = source;
  e.timeMs = nowMs_;
  e.value0 = static_cast<int32_t>(sequence);
  e.value1 = static_cast<int32_t>(lastVideoSequence_);
  e.value2 = static_cast<int32_t>(analyzeRequests_);
  e.value3 = static_cast<int32_t>(bootId_);  // bit pattern; written as 8 hex digits
  m_.api.postEvent(e);
  analyzeInFlight_ = true;
  analyzeSentMs_ = nowMs_;
  // The companion replaces this with its progress and the answer; the limit
  // only clears it if no answer ever comes.
  m_.display.showMessage("AI request sent\nAnalyzing recent\nmedia...", kAnalyzeNoteMs);
  m_.console.log("Analyze request %lu sent (newest photo %lu, video %lu; %u client(s))",
                 static_cast<unsigned long>(analyzeRequests_), static_cast<unsigned long>(sequence),
                 static_cast<unsigned long>(lastVideoSequence_), clients.webSocketClients);
}

void VisionXController::endAnalyzeWait(const char* why) {
  if (!analyzeInFlight_) {
    return;
  }
  analyzeInFlight_ = false;
  m_.console.log("Analyze request %lu: %s", static_cast<unsigned long>(analyzeRequests_), why);
}

// Rules (b) and (c) of the in-flight guard; (a) is in serviceApiRequest().
void VisionXController::checkAnalyzeWait(uint32_t nowMs) {
  if (!analyzeInFlight_) {
    return;
  }
  const ApiClientActivity clients = m_.api.clientActivity();
  if (clients.webSocketClients == 0 && clients.bleClients == 0) {
    endAnalyzeWait("companion disconnected");
    m_.display.showMessage("AI: companion\ndisconnected", kSavedMessageMs);
  } else if (static_cast<uint32_t>(nowMs - analyzeSentMs_) >= kAnalyzeNoteMs) {
    endAnalyzeWait("no answer in time");
  }
}

// Encoder button: a click (released within kEncoderLongPressMs) does nothing
// in any state, Fault included (only the informational ENCODER_CLICK event):
// no photo, no recording, no analysis, no recovery. A double press is two
// clicks: nothing either. A long press (held kEncoderLongPressMs, decided
// once while still held) is a recovery attempt in Fault (so a missing or
// failed touch sensor cannot leave the device stuck there) and otherwise
// asks the companion to analyze the recent media (ANALYZE_MEDIA; the answer
// comes back as POST /api/display), subject to the in-flight guard
// (requestAnalyze()); holding longer never repeats it. Rotation pages through
// long text (onEncoderRotation): a positive delta (clockwise,
// QuadratureDecoder's + direction) scrolls down (later pages), a negative one
// up. Every action is also sent to the companion (ENCODER_* events).
// Everything here runs in the main loop; the encoder interrupt only feeds the
// quadrature decoder.
//
// After a recovery (touch- or encoder-triggered), presses are discarded until
// the controller has seen the button released for a full debounce interval
// that began after the recovery: on every encoder sample from the first one
// taken after the recovery, the raw AND the debounced level are released, for
// at least kButtonDebounceMs (wrap-safe, update() timestamps). Any pressed
// sample, and any press event, restarts that interval. Suppression ends only
// with the queue drained, so a press already reported is discarded, not
// replayed, and a discarded press never turns into a click on its release.
// Release events and fixed timeouts do not end the suppression: a stale
// release may be queued, one may be dropped by a full queue. Only sampled
// levels are known; a press and release entirely between two samples is not
// seen.
void VisionXController::handleEncoder() {
  // Watch every sample while suppressed, also in an update that ran a capture
  // (and therefore leaves the queue for the next update).
  if (encoderPressSuppressed_ &&
      (m_.encoder.buttonRawPressed() || m_.encoder.buttonPressed())) {
    encoderReleaseTiming_ = false;
  }
  // While recording the queue is still read, so a click can end the
  // recording (onEncoderClick) instead of becoming a photo afterwards.
  if (captureRanThisUpdate_ && m_.states.state() != OperatingState::Recording) {
    return;  // left queued for next update
  }
  // A long press is decided while the button is still held.
  if (encoderPressActive_ && !encoderLongFired_ && m_.encoder.buttonPressed() &&
      static_cast<uint32_t>(nowMs_ - encoderPressStartMs_) >= kEncoderLongPressMs) {
    encoderLongFired_ = true;
    onEncoderLongPress();
    return;
  }
  EncoderEvent event;
  while (m_.encoder.popEvent(event)) {
    if (event.type == EncoderEventType::Rotation) {
      onEncoderRotation(event.delta);
      continue;
    }
    if (event.type == EncoderEventType::ButtonPressed) {
      if (encoderPressSuppressed_) {
        encoderReleaseTiming_ = false;  // a press was reported: discard it, restart the interval
        continue;
      }
      encoderPressActive_ = true;
      encoderLongFired_ = false;
      encoderPressStartMs_ = event.timestampMs;
      continue;
    }
    // ButtonReleased: only a press taken above (not suppressed, no long press yet) counts.
    const bool pending = encoderPressActive_ && !encoderLongFired_;
    const uint32_t heldMs = static_cast<uint32_t>(event.timestampMs - encoderPressStartMs_);
    encoderPressActive_ = false;
    encoderLongFired_ = false;
    if (!pending) {
      continue;
    }
    if (heldMs >= kEncoderLongPressMs) {
      onEncoderLongPress();  // held long, but both events were processed only now
    } else {
      onEncoderClick();
    }
    return;  // at most one action per update; later events stay queued
  }
  // Queue drained: every press already reported has been discarded above.
  if (!encoderPressSuppressed_ || !encoderSampledSinceRecovery_) {
    return;  // no suppression, or no sample taken since the recovery yet
  }
  if (m_.encoder.buttonRawPressed() || m_.encoder.buttonPressed()) {
    encoderReleaseTiming_ = false;
  } else if (!encoderReleaseTiming_) {
    encoderReleaseTiming_ = true;  // first released sample after the recovery
    encoderReleaseSinceMs_ = nowMs_;
  } else {
    const uint32_t elapsed = nowMs_ - encoderReleaseSinceMs_;  // wrap-safe
    if (elapsed >= EncoderManager::kButtonDebounceMs) {
      encoderPressSuppressed_ = false;
      encoderReleaseTiming_ = false;
    }
  }
}

// Rotation pages through the text on the OLED: + (clockwise) = down to later
// pages, - = up. An AI answer is sent one window at a time; turning past the
// window's last (or first) page asks the companion for the next (previous)
// window with DISPLAY_PAGE_REQUEST. The same page is asked for at most once
// per kPageRequestRetryMs.
void VisionXController::onEncoderRotation(int32_t delta) {
  const ScrollResult scrolled = m_.display.scrollText(delta);
  postEvent(ApiEventType::EncoderRotation, ApiEventSource::Encoder, delta, m_.encoder.position(),
            0, "");
  if (scrolled != ScrollResult::AtFirst && scrolled != ScrollResult::AtLast) {
    return;
  }
  const TextPaging window = m_.display.textWindow();
  if (window.answerId == 0) {
    return;
  }
  const uint16_t current = m_.display.textWindowPage();
  int32_t wanted = 0;
  if (scrolled == ScrollResult::AtLast) {
    if (static_cast<uint32_t>(current) + 1 >= window.totalPages) {
      return;  // the last page of the whole answer
    }
    wanted = current + 1;
  } else {
    if (current == 0) {
      return;  // the first page of the whole answer
    }
    wanted = current - 1;
  }
  if (pageRequestSent_ && pageRequestAnswer_ == window.answerId &&
      pageRequestPage_ == static_cast<uint16_t>(wanted) &&
      static_cast<uint32_t>(nowMs_ - pageRequestMs_) < kPageRequestRetryMs) {
    return;  // asked for moments ago: wait for the answer
  }
  pageRequestSent_ = true;
  pageRequestAnswer_ = window.answerId;
  pageRequestPage_ = static_cast<uint16_t>(wanted);
  pageRequestMs_ = nowMs_;
  saturatingIncrement(answerPageRequests_);
  ApiEvent e;
  memset(&e, 0, sizeof(e));
  e.type = ApiEventType::DisplayPageRequest;
  e.source = ApiEventSource::Encoder;
  e.timeMs = nowMs_;
  e.value0 = static_cast<int32_t>(window.answerId);
  e.value1 = wanted;
  e.value2 = scrolled == ScrollResult::AtLast ? 1 : -1;
  m_.api.postEvent(e);
}

// No command in any state: the ENCODER_CLICK event is informational only.
// (Recovery from Fault is the encoder long press or the 1 s touch hold; a
// stray click must not start a blocking camera and card restart.)
void VisionXController::onEncoderClick() {
  postEvent(ApiEventType::EncoderClick, ApiEventSource::Encoder, 0, 0, 0, "");
}

void VisionXController::onEncoderLongPress() {
  postEvent(ApiEventType::EncoderLongPress, ApiEventSource::Encoder, 0, 0, 0, "");
  if (m_.states.state() == OperatingState::Fault) {
    handleRecovery();
    return;
  }
  requestAnalyze(ApiEventSource::Encoder);
}

// Any change of transport readiness, and any link CommunicationManager saw end
// (linkChanges: also a reconnect between two checks that leaves readiness
// looking unchanged), ends the logical phone session, so a new link must send
// Hello again.
void VisionXController::checkLink() {
  const CommStatus comm = m_.comm.status();
  const bool ready = comm.transportAttached && comm.transportReady;
  if (ready != linkWasReady_ || comm.linkChanges != lastLinkChanges_) {
    m_.phone.resetSession();
  }
  linkWasReady_ = ready;
  lastLinkChanges_ = comm.linkChanges;
}

void VisionXController::deliverPendingCompletion() {
  if (!completionPending_) {
    return;
  }
  const PhoneResult result = m_.phone.completeAction(completionId_, completionCode_,
                                                     completionSequence_, completionSize_);
  if (result != PhoneResult::QueueFull) {
    completionPending_ = false;  // queued, or the session was reset (WrongRequest)
  }
}

// One complete message per update. A QueueFull message is kept unreleased in
// CommunicationManager and offered again next time.
void VisionXController::receivePhoneMessage() {
  if (!m_.comm.hasMessage()) {
    return;
  }
  const CommMessage message = m_.comm.message();
  const PhoneMessageResult result = m_.phone.handleMessage(message.type, message.data,
                                                           message.length);
  if (result != PhoneMessageResult::QueueFull) {
    m_.comm.releaseMessage();
  }
}

// Decides the pending phone request. A decision that finds PhoneLink's queue
// full is simply retried on the next update (the request stays pending).
void VisionXController::handlePhoneAction() {
  if (completionPending_ || m_.phone.actionPhase() != PhoneActionPhase::AwaitingDecision) {
    return;
  }
  const PhoneAction action = m_.phone.action();
  switch (action.command) {
    case PhoneCommand::GetStatus:
      m_.phone.reportStatus(action.requestId, statusSnapshot());
      break;
    case PhoneCommand::SendPhoto:
      // StorageManager has no API to read a saved photo, so no transfer can
      // start: refuse honestly (not NotFound: existence was not checked).
      m_.phone.rejectAction(action.requestId, PhoneStatusCode::Unavailable);
      break;
    case PhoneCommand::CapturePhoto:
      handlePhoneCapture(action);
      break;
    default:
      m_.phone.rejectAction(action.requestId, PhoneStatusCode::NotAllowed);
      break;
  }
}

// Accepted is queued only when StateMachine would accept the capture; the
// capture then runs at once and its real outcome completes the request.
void VisionXController::handlePhoneCapture(const PhoneAction& action) {
  OperatingState next = m_.states.state();
  const TransitionResult allowed = m_.states.check(SystemEvent::CaptureRequested, &next);
  if (allowed != TransitionResult::Accepted) {
    const OperatingState state = m_.states.state();
    if (state == OperatingState::Idle) {
      // Idle + CaptureRequested is Accepted in Module 10, so this is a
      // state-flow mismatch, not a busy device. It is recorded only once the
      // NotAllowed reply is queued; with PhoneLink full the request stays
      // pending and is decided again, so the refusal is counted once.
      if (m_.phone.rejectAction(action.requestId, PhoneStatusCode::NotAllowed) == PhoneResult::Ok) {
        transitionRefused(SystemEvent::CaptureRequested, allowed);
        enterFault(FaultReason::StateMismatch);
      }
      return;
    }
    const PhoneStatusCode code =
        (state == OperatingState::Booting || state == OperatingState::Fault)
            ? PhoneStatusCode::NotAllowed
            : PhoneStatusCode::Busy;
    if (m_.phone.rejectAction(action.requestId, code) == PhoneResult::Ok) {
      saturatingIncrement(requestsRejected_);
    }
    return;
  }
  if (captureRanThisUpdate_) {
    return;  // one capture per update: stays AwaitingDecision, nothing accepted yet
  }
  if (m_.phone.acceptAction(action.requestId, 0) != PhoneResult::Ok) {
    return;  // no slot for Accepted: nothing started, decide again next update
  }
  StorageImageInfo saved;
  if (runCapture(saved, ApiEventSource::Phone) == CaptureOutcome::Saved) {
    completePhoneRequest(action.requestId, PhoneStatusCode::Completed, saved.sequence,
                         saved.sizeBytes);
  } else {
    completePhoneRequest(action.requestId, PhoneStatusCode::Failed, 0, 0);
  }
}

// Every accepted request gets its terminal response: if PhoneLink is full,
// the outcome is kept and delivered by deliverPendingCompletion().
void VisionXController::completePhoneRequest(uint16_t requestId, PhoneStatusCode code,
                                             uint32_t sequence, uint32_t sizeBytes) {
  if (m_.phone.completeAction(requestId, code, sequence, sizeBytes) != PhoneResult::QueueFull) {
    return;
  }
  completionPending_ = true;
  completionId_ = requestId;
  completionCode_ = code;
  completionSequence_ = sequence;
  completionSize_ = sizeBytes;
}

// PhoneLink lends one response; CommunicationManager borrows it until its
// outgoing state leaves Sending; only then is it released. Without a ready
// transport nothing is lent, so responses stay queued (never faked as sent).
void VisionXController::pumpOutgoing(uint32_t nowMs) {
  const CommStatus comm = m_.comm.status();
  if (responseLent_) {
    if (comm.outgoingState != CommOutgoingState::Sending) {
      m_.phone.releaseOutgoing();  // Sent (handed over, not delivered) or Failed
      responseLent_ = false;
    }
    return;
  }
  if (!comm.transportAttached || !comm.transportReady || !m_.phone.hasOutgoing() ||
      comm.outgoingState == CommOutgoingState::Sending) {
    return;
  }
  PhoneOutgoing out;
  if (m_.phone.lendOutgoing(out) != PhoneResult::Ok) {
    return;
  }
  const CommResult sent = m_.comm.send(out.type, out.data, out.length, nowMs);
  if (sent == CommResult::Ok) {
    responseLent_ = true;
  } else if (sent == CommResult::Busy || sent == CommResult::NoTransport ||
             sent == CommResult::TransportNotReady) {
    m_.phone.retryOutgoingLater();  // temporary: stays at the front
  } else {
    m_.phone.releaseOutgoing();  // permanent refusal for this response (e.g. FrameTooLarge)
    saturatingIncrement(responsesDropped_);
    report(ErrorSource::Communication, ErrorSeverity::Warning, ErrorEvent::ResponseDropped,
           static_cast<uint16_t>(sent), out.type);
  }
}

// Base status screen; showStatus() only when something shown changed.
void VisionXController::refreshDisplay() {
  const OperatingState state = m_.states.state();
  const NetworkStatus network = m_.network.status(nowMs_);
  const StorageState storageState = m_.storage.status().state;

  StatusView view;
  view.camera = cameraAvailability(m_.camera.status().state);
  if (storageState == StorageState::Ready) {
    view.storage = DisplayAvailability::Ready;
  } else if (storageState == StorageState::MediaError) {
    view.storage = DisplayAvailability::Failed;
  } else {
    view.storage = (storageInitResult_ != StorageResult::Ok) ? DisplayAvailability::Unavailable
                                                             : DisplayAvailability::Unknown;
  }
  // Link: the Wi-Fi connection the dashboard uses (Off when nothing is saved).
  if (network.savedCount == 0) {
    view.link = DisplayLinkState::Off;
  } else {
    view.link = network.connected ? DisplayLinkState::Connected : DisplayLinkState::Connecting;
  }
  // Note: the state, and the address to open while Idle and connected.
  char note[kDisplayLineLength + 1];
  if (network.connected && state == OperatingState::Idle) {
    snprintf(note, sizeof(note), "%s %s", StateMachine::stateName(state), network.ipv4);
  } else {
    snprintf(note, sizeof(note), "%s", StateMachine::stateName(state));
  }
  view.note = note;

  if (viewValid_ && state == lastViewState_ && view.camera == lastView_.camera &&
      view.storage == lastView_.storage && view.link == lastView_.link &&
      strcmp(note, lastNote_) == 0) {
    return;
  }
  m_.display.showStatus(view);  // copies the note
  lastView_ = view;
  lastView_.note = nullptr;  // `note` is local; lastNote_ keeps the text
  memcpy(lastNote_, note, sizeof(lastNote_));
  lastViewState_ = state;
  viewValid_ = true;
}

// ---- Video recording ----
// The state machine allows it only from Idle. The camera switches to QVGA,
// StorageManager writes the AVI incrementally, one frame per
// kVideoFrameIntervalMs in update() (captureJpeg() blocks for about one
// frame time), and the camera returns to VGA at the end in every case.
ApiStatus VisionXController::startRecording(uint32_t durationMs, ApiEventSource source) {
  const OperatingState state = m_.states.state();
  if (state == OperatingState::Fault) {
    return ApiStatus::Fault;
  }
  if (state != OperatingState::Idle || captureRanThisUpdate_) {
    return ApiStatus::Busy;
  }
  if (!m_.storage.isReady()) {
    return ApiStatus::NotReady;
  }
  const StorageStatus storage = m_.storage.status();
  if (storage.capacityKnown && storage.freeBytes < StorageManager::kMinFreeForVideo) {
    return ApiStatus::StorageFull;  // checked before the camera is switched
  }
  if (!submit(SystemEvent::RecordRequested)) {
    transitionRefused(SystemEvent::RecordRequested, lastTransition_);
    return ApiStatus::Busy;
  }
  const CameraError camera = m_.camera.setResolution(CameraResolution::Qvga);
  if (camera != CameraError::None) {
    failRecording(0, static_cast<uint8_t>(camera));
    return ApiStatus::CaptureFailed;
  }
  const StorageResult opened = m_.storage.beginVideo(config::kVideoWidth, config::kVideoHeight,
                                                      captureTimeMs());
  if (opened != StorageResult::Ok) {
    failRecording(1, static_cast<uint8_t>(opened));
    return storageApiStatus(opened);  // e.g. SequenceExhausted = StorageFull, as for photos
  }
  recordStartMs_ = nowMs_;
  recordDurationMs_ = durationMs;
  recordNextFrameMs_ = nowMs_;
  recordStopRequested_ = false;
  recordCameraFailures_ = 0;
  recordSource_ = source;
  captureRanThisUpdate_ = true;  // the camera is taken for this update
  showRecordingIndicator(nowMs_, true);
  m_.console.log("Recording started (%lu ms, from %s)", static_cast<unsigned long>(durationMs),
                 apiEventSourceName(source));
  postEvent(ApiEventType::VideoStarted, source, static_cast<int32_t>(durationMs), 0, 0, "");
  return ApiStatus::Ok;
}

void VisionXController::serviceRecording(uint32_t nowMs) {
  if (m_.states.state() != OperatingState::Recording) {
    return;
  }
  captureRanThisUpdate_ = true;  // no photo capture while recording
  const uint32_t elapsed = nowMs - recordStartMs_;
  if (recordStopRequested_ || elapsed >= recordDurationMs_ ||
      m_.storage.status().recordingFrames >= StorageManager::kMaxVideoFrames) {
    finishRecording(nowMs);
    return;
  }
  if (!recordStopRequested_) {
    showRecordingIndicator(nowMs, false);
  }
  if (!timeReached(nowMs, recordNextFrameMs_)) {
    return;
  }
  recordNextFrameMs_ += config::kVideoFrameIntervalMs;
  if (timeReached(nowMs, recordNextFrameMs_)) {
    recordNextFrameMs_ = nowMs + config::kVideoFrameIntervalMs;  // behind: do not catch up
  }
  const CameraError camera = m_.camera.captureJpeg();
  if (camera != CameraError::None) {
    if (++recordCameraFailures_ >= 3) {
      failRecording(0, static_cast<uint8_t>(camera));
    }
    return;
  }
  recordCameraFailures_ = 0;
  const CameraFrame frame = m_.camera.frame();
  StorageResult appended = StorageResult::Ok;
  // The first frame after the size change can still be VGA: skip it.
  if (frame.width == config::kVideoWidth && frame.height == config::kVideoHeight) {
    appended = m_.storage.appendVideoFrame(frame.data, frame.length);
  }
  m_.camera.releaseFrame();
  if (appended == StorageResult::LimitReached) {
    finishRecording(nowMs);
  } else if (appended != StorageResult::Ok && appended != StorageResult::NotJpeg) {
    failRecording(1, static_cast<uint8_t>(appended));
  }
}

void VisionXController::finishRecording(uint32_t nowMs) {
  StorageVideoInfo saved;
  const StorageResult result = m_.storage.finishVideo(nowMs - recordStartMs_, &saved);
  if (result != StorageResult::Ok) {
    failRecording(1, static_cast<uint8_t>(result));
    return;
  }
  // The video is saved whatever happens to the camera now; a failed return
  // to photo size is reported on its own (restorePhotoResolution).
  const bool cameraRestored = restorePhotoResolution();
  lastVideoSequence_ = saved.sequence;
  recordStopRequested_ = false;
  if (!submit(SystemEvent::RecordCompleted)) {
    transitionRefused(SystemEvent::RecordCompleted, lastTransition_);
    enterFault(FaultReason::StateMismatch);
  }
  char text[kDisplayLineLength * 2 + 2];
  snprintf(text, sizeof(text), cameraRestored ? "Video saved\n%s" : "Video saved\n%s\nCamera error",
           saved.name);
  m_.display.showMessage(text, kSavedMessageMs);
  m_.console.log("Saved %s: %lu frames, %lu ms, %lu bytes", saved.name,
                 static_cast<unsigned long>(saved.frames), static_cast<unsigned long>(saved.durationMs),
                 static_cast<unsigned long>(saved.sizeBytes));
  ApiEvent e;
  memset(&e, 0, sizeof(e));
  e.type = ApiEventType::VideoComplete;
  e.source = recordSource_;
  e.timeMs = nowMs_;
  e.value0 = static_cast<int32_t>(saved.sequence);
  e.value1 = static_cast<int32_t>(saved.sizeBytes);
  e.value2 = static_cast<int32_t>(saved.durationMs);
  e.value3 = static_cast<int32_t>(saved.frames);
  memcpy(e.text, saved.name, sizeof(saved.name));
  e.media = saved.meta;
  m_.api.postEvent(e);
}

// Back to photo size after a recording. A failure leaves the camera in
// ModeError (reported as camera.state, refuses captures): it is recorded and
// logged here, and captureFreshPhoto() tries again before the next photo.
bool VisionXController::restorePhotoResolution() {
  const CameraError error = m_.camera.setResolution(CameraResolution::Vga);
  if (error == CameraError::None) {
    return true;
  }
  report(ErrorSource::Camera, ErrorSeverity::Error, ErrorEvent::InitFailed,
         static_cast<uint16_t>(error));
  m_.console.log("Camera could not return to photo size (%s); photos are refused until it does",
                 cameraErrorName(error));
  return false;
}

// stage 0: camera (code CameraError), 1: storage (code StorageResult). No
// video file exists afterwards.
void VisionXController::failRecording(uint8_t stage, uint8_t code) {
  recordStopRequested_ = false;
  m_.storage.abortVideo();
  m_.camera.releaseFrame();  // NoFrame when none is held
  restorePhotoResolution();  // reported separately; photos stay refused while it fails
  if (!submit(SystemEvent::RecordFailed)) {
    transitionRefused(SystemEvent::RecordFailed, lastTransition_);
    enterFault(FaultReason::StateMismatch);
  }
  m_.console.log("Recording failed (%s: %s)", stage == 0 ? "camera" : "storage",
                 stage == 0 ? cameraErrorName(static_cast<CameraError>(code))
                            : storageResultName(static_cast<StorageResult>(code)));
  postEvent(ApiEventType::VideoFailed, recordSource_, stage, 0, code, "");
  if (stage == 1) {
    postEvent(ApiEventType::StorageError, recordSource_, 0, 0, code, "");
  }
  if (m_.storage.status().state == StorageState::MediaError) {
    lastSaveResult_ = StorageResult::MediaError;
    enterFault(FaultReason::StorageMedia);
  } else {
    m_.display.showMessage("Recording failed\nVideo not saved", kSavedMessageMs);
  }
}

// "REC 0:12" and how to stop, redrawn once per kRecordIndicatorMs (an OLED
// redraw takes I2C time from the frame loop, so not more often).
void VisionXController::showRecordingIndicator(uint32_t nowMs, bool force) {
  if (!force && static_cast<uint32_t>(nowMs - recordIndicatorMs_) < kRecordIndicatorMs) {
    return;
  }
  recordIndicatorMs_ = nowMs;
  const uint32_t seconds = (m_.states.state() == OperatingState::Recording)
                               ? static_cast<uint32_t>(nowMs - recordStartMs_) / 1000
                               : 0;
  char text[kDisplayLineLength * 3 + 3];
  snprintf(text, sizeof(text), "REC  %lu:%02lu\nRecording video\nHold 1 s to stop",
           static_cast<unsigned long>(seconds / 60), static_cast<unsigned long>(seconds % 60));
  m_.display.showMessage(text, 0);
}

// One network step; connection changes are logged, shown briefly and sent
// to the dashboard. The HTTP server starts after the first connection and
// keeps running across reconnects (it listens on every address).
void VisionXController::handleNetwork(uint32_t nowMs) {
  const NetworkEvent event = m_.network.update(nowMs);
  if (event.setupChanged) {
    onSetupChanged(nowMs);
  }
  if (event.type == NetworkEventType::None) {
    return;
  }
  if (event.type == NetworkEventType::Connected) {
    const NetworkStatus network = m_.network.status(nowMs);
    m_.console.log("Wi-Fi connected to \"%s\": %s, %d dBm", event.ssid, network.ipv4,
                   network.rssiDbm);
    if (!httpStarted_) {
      httpStarted_ = m_.http.begin(config::kHttpPort);
      if (httpStarted_) {
        m_.console.log("HTTP API: http://%s/ and http://%s.local/", network.ipv4,
                       config::kMdnsHostname);
      } else {
        m_.console.log("HTTP server could not start; retried on the next connection");
        report(ErrorSource::Controller, ErrorSeverity::Warning, ErrorEvent::InitFailed, 0);
      }
    }
    // "WiFi <ssid>" wraps over the first lines; the address follows on its own line.
    char text[64];
    snprintf(text, sizeof(text), "WiFi %s\n%s", event.ssid, network.ipv4);
    m_.display.showMessage(text, kNetworkMessageMs);  // refused while the error screen is up
    postEvent(ApiEventType::WifiConnected, ApiEventSource::Device, 0, 0, 0, event.ssid);
  } else if (event.type == NetworkEventType::Disconnected) {
    m_.console.log("Wi-Fi connection to \"%s\" lost; retrying", event.ssid);
    postEvent(ApiEventType::WifiDisconnected, ApiEventSource::Device, 0, 0, 0, event.ssid);
  } else if (event.type == NetworkEventType::ConnectFailed) {
    m_.console.log("Could not join \"%s\"", event.ssid);
  }
}

// The setup access point came up or went down. Its name and passphrase go
// to the OLED and the USB console only (local, physical access).
void VisionXController::onSetupChanged(uint32_t nowMs) {
  const SetupInfo setup = m_.network.setupInfo(nowMs);
  if (setup.phase == SetupPhase::Active) {
    if (!httpStarted_) {
      httpStarted_ = m_.http.begin(config::kHttpPort);
    }
    char text[96];
    snprintf(text, sizeof(text), "Wi-Fi setup\n%s\nPass %s\n192.168.4.1/setup", setup.ssid,
             setup.passphrase);
    m_.display.showText(text, 0);  // until setup ends
    secureZero(text, sizeof(text));
    // The password is shown on the OLED only: never in the log.
    m_.console.log("Setup network \"%s\" is open (WPA2; password on the display). Join it and "
                   "open http://192.168.4.1/setup",
                   setup.ssid);
    return;
  }
  m_.display.clearMessage();
  m_.console.log("Setup network closed; joining saved networks");
}

// At most one HTTP request per update. A dashboard capture follows exactly
// the same StateMachine flow as a touch or encoder capture, and counts as
// this update's one capture (it waits while another capture ran).
void VisionXController::serviceApiRequest() {
  ApiRequest* request = m_.api.takeRequest(!captureRanThisUpdate_);
  if (request != nullptr && request->type == ApiRequestType::StartVideo && captureRanThisUpdate_) {
    // takeRequest() only holds back photo captures; a recording also needs the camera.
    ApiResponse busy;
    memset(&busy, 0, sizeof(busy));
    busy.status = ApiStatus::Busy;
    m_.api.complete(busy);
    return;
  }
  if (request == nullptr) {
    return;
  }
  ApiResponse r;
  memset(&r, 0, sizeof(r));
  r.status = ApiStatus::Ok;

  switch (request->type) {
    case ApiRequestType::ListPhotos: {
      size_t capacity = (request->buffer != nullptr) ? request->capacity / sizeof(StorageImageInfo)
                                                     : 0;
      if (request->arg1 < capacity) {
        capacity = request->arg1;
      }
      size_t count = 0;
      bool more = false;
      // option = after mode (protocol v2): oldest first above arg2.
      const StorageResult result =
          request->option
              ? m_.storage.listImages(request->arg2, static_cast<StorageImageInfo*>(request->buffer),
                                      capacity, count, more)
              : m_.storage.listImagesBefore(request->arg0,
                                            static_cast<StorageImageInfo*>(request->buffer),
                                            capacity, count, more);
      r.status = storageApiStatus(result);
      r.code = static_cast<uint8_t>(result);
      if (result == StorageResult::Ok) {
        const StorageStatus storage = m_.storage.status();
        r.value0 = static_cast<uint32_t>(count);
        r.value1 = storage.imageCountKnown ? storage.imageCount : static_cast<uint32_t>(count);
        r.value2 = more ? 1 : 0;
      }
      break;
    }

    case ApiRequestType::ReadPhotoChunk: {
      size_t bytesRead = 0;
      uint32_t fileSize = 0;
      const StorageResult result = m_.storage.readImageChunk(
          request->arg0, request->arg1, static_cast<uint8_t*>(request->buffer), request->capacity,
          bytesRead, fileSize);
      r.status = storageApiStatus(result);
      r.code = static_cast<uint8_t>(result);
      r.value0 = static_cast<uint32_t>(bytesRead);
      r.value1 = fileSize;
      break;
    }

    case ApiRequestType::Capture: {
      const OperatingState state = m_.states.state();
      if (state == OperatingState::Fault) {
        r.status = ApiStatus::Fault;
        break;
      }
      if (state != OperatingState::Idle) {
        r.status = ApiStatus::Busy;
        break;
      }
      StorageImageInfo saved;
      switch (runCapture(saved, ApiEventSource::Dashboard)) {
        case CaptureOutcome::Saved:
          r.value0 = saved.sequence;
          r.value1 = saved.sizeBytes;
          memcpy(r.name, saved.name, sizeof(r.name));
          r.media = saved.meta;
          break;
        case CaptureOutcome::Rejected:
          r.status = (m_.states.state() == OperatingState::Fault) ? ApiStatus::Fault
                                                                   : ApiStatus::Busy;
          break;
        case CaptureOutcome::CaptureFailed:
          r.status = ApiStatus::CaptureFailed;
          r.code = static_cast<uint8_t>(lastCaptureError_);
          break;
        case CaptureOutcome::SaveFailed:
          r.code = static_cast<uint8_t>(lastSaveResult_);
          if (lastSaveResult_ == StorageResult::InsufficientSpace ||
              lastSaveResult_ == StorageResult::SequenceExhausted) {
            r.status = ApiStatus::StorageFull;
          } else if (lastSaveResult_ == StorageResult::MediaError) {
            r.status = ApiStatus::MediaError;
          } else if (lastSaveResult_ == StorageResult::NotReady) {
            r.status = ApiStatus::NotReady;
          } else {
            r.status = ApiStatus::SaveFailed;
          }
          break;
      }
      break;
    }

    case ApiRequestType::ShowText: {
      // The companion's answer to the request in flight (its requestId), or
      // any answer window: a new long press may send a request again.
      if (request->paging.answerId != 0) {
        endAnalyzeWait("answer arrived");
      } else if (request->requestId != 0 && request->requestId == analyzeRequests_) {
        endAnalyzeWait("companion replied");
      }
      const ViewResult result =
          (request->paging.answerId != 0)
              ? m_.display.showTextWindow(request->text, request->arg0, request->paging)
              : m_.display.showText(request->text, request->arg0);
      if (request->paging.answerId != 0) {
        pageRequestSent_ = false;  // the window asked for (or a new answer) arrived
      }
      if (result == ViewResult::ErrorScreenActive) {
        r.status = ApiStatus::NotAllowed;
        break;
      }
      if (result == ViewResult::InvalidArgument) {
        r.status = ApiStatus::InvalidArgument;
        break;
      }
      r.value0 = m_.display.textPageCount();
      r.value1 = (result == ViewResult::Truncated) ? 1 : 0;
      m_.console.log("Display text from the dashboard: %u bytes, %lu page(s)",
                     static_cast<unsigned>(strlen(request->text)),
                     static_cast<unsigned long>(r.value0));
      postEvent(ApiEventType::DisplayUpdate, ApiEventSource::Dashboard,
                static_cast<int32_t>(r.value0), 0, 0, request->text);
      break;
    }

    case ApiRequestType::ShowBitmap: {
      if (request->buffer == nullptr || request->arg1 == 0 ||
          request->capacity < request->arg1 * kDisplayBitmapBytes) {
        r.status = ApiStatus::InvalidArgument;
        break;
      }
      const ViewResult result = m_.display.showBitmapPages(
          static_cast<const uint8_t*>(request->buffer), request->arg1, request->arg0);
      if (result == ViewResult::ErrorScreenActive) {
        r.status = ApiStatus::NotAllowed;
        break;
      }
      if (result == ViewResult::InvalidArgument) {
        r.status = ApiStatus::InvalidArgument;
        break;
      }
      r.value0 = m_.display.textPageCount();
      r.value1 = (result == ViewResult::Truncated) ? 1 : 0;
      m_.console.log("Display image from the dashboard: %lu page(s)",
                     static_cast<unsigned long>(r.value0));
      postEvent(ApiEventType::DisplayUpdate, ApiEventSource::Dashboard,
                static_cast<int32_t>(r.value0), 0, 0, "[image]");
      break;
    }

    case ApiRequestType::ClearText:
      if (request->requestId != 0 && request->requestId == analyzeRequests_) {
        endAnalyzeWait("companion replied");
      }
      m_.display.clearMessage();
      postEvent(ApiEventType::DisplayUpdate, ApiEventSource::Dashboard, 0, 1, 0, "");
      break;

    case ApiRequestType::SetNetworkMode: {
      if (request->arg0 >= kNetworkModeCount) {
        r.status = ApiStatus::InvalidArgument;
        break;
      }
      const NetworkMode mode = static_cast<NetworkMode>(request->arg0);
      SavedNetwork saved;
      if (mode == NetworkMode::Manual &&
          (request->arg1 >= NetworkStore::kMaxNetworks ||
           !m_.network.store().get(static_cast<uint8_t>(request->arg1), saved))) {
        r.status = ApiStatus::NotFound;
        break;
      }
      if (!m_.network.setMode(mode, static_cast<int>(request->arg1))) {
        r.status = ApiStatus::InvalidArgument;
        break;
      }
      m_.console.log("Network mode set to %s by the dashboard", networkModeName(mode));
      break;
    }

    case ApiRequestType::StartScan:
      m_.network.requestScan();
      break;

    case ApiRequestType::InternetCheck:
      if (!m_.network.requestInternetCheck()) {
        r.status = ApiStatus::Unavailable;
      }
      break;

    case ApiRequestType::GetNetwork: {
      if (request->buffer == nullptr || request->capacity < sizeof(NetworkInfo)) {
        r.status = ApiStatus::InvalidArgument;
        break;
      }
      NetworkInfo& info = *static_cast<NetworkInfo*>(request->buffer);
      memset(&info, 0, sizeof(info));
      const NetworkStatus network = m_.network.status(nowMs_);
      info.mode = network.mode;
      info.manualSlot = network.manualSlot;
      for (uint8_t slot = 0; slot < NetworkStore::kMaxNetworks; ++slot) {
        if (m_.network.store().get(slot, info.saved[info.savedCount])) {
          info.savedQuality[info.savedCount] = m_.network.quality(slot);
          info.savedScored[info.savedCount] =
              m_.network.lastScore(slot, info.savedScore[info.savedCount]);
          ++info.savedCount;
        }
      }
      info.scanCount = static_cast<uint8_t>(
          m_.network.lastScan(info.scan, NetworkSupervisor::kMaxScanEntries));
      info.scanId = m_.network.lastScanId();
      break;
    }

    case ApiRequestType::StartVideo:
      r.status = startRecording(request->arg0, ApiEventSource::Dashboard);
      r.value0 = request->arg0;
      break;

    case ApiRequestType::StopVideo:
      if (m_.states.state() == OperatingState::Recording) {
        if (!recordStopRequested_) {
          recordStopRequested_ = true;  // finalized by the next update
          m_.display.showMessage("Saving video...", 0);
          postEvent(ApiEventType::VideoStopping, ApiEventSource::Dashboard,
                    static_cast<int32_t>(nowMs_ - recordStartMs_), 0, 0, "");
        }
      } else {
        r.status = ApiStatus::NotAllowed;
      }
      break;

    case ApiRequestType::ListVideos: {
      size_t capacity = (request->buffer != nullptr) ? request->capacity / sizeof(StorageVideoInfo)
                                                     : 0;
      if (request->arg1 < capacity) {
        capacity = request->arg1;
      }
      size_t count = 0;
      bool more = false;
      const StorageResult result =
          request->option
              ? m_.storage.listVideosAfter(request->arg2,
                                           static_cast<StorageVideoInfo*>(request->buffer), capacity,
                                           count, more)
              : m_.storage.listVideosBefore(request->arg0,
                                            static_cast<StorageVideoInfo*>(request->buffer),
                                            capacity, count, more);
      r.status = storageApiStatus(result);
      r.code = static_cast<uint8_t>(result);
      if (result == StorageResult::Ok) {
        const StorageStatus storage = m_.storage.status();
        r.value0 = static_cast<uint32_t>(count);
        r.value1 = storage.videoCountKnown ? storage.videoCount : static_cast<uint32_t>(count);
        r.value2 = more ? 1 : 0;
      }
      break;
    }

    case ApiRequestType::ReadVideoChunk: {
      size_t bytesRead = 0;
      uint32_t fileSize = 0;
      const StorageResult result = m_.storage.readVideoChunk(
          request->arg0, request->arg1, static_cast<uint8_t*>(request->buffer), request->capacity,
          bytesRead, fileSize);
      r.status = storageApiStatus(result);
      r.code = static_cast<uint8_t>(result);
      r.value0 = static_cast<uint32_t>(bytesRead);
      r.value1 = fileSize;
      break;
    }

    case ApiRequestType::StartSetup:
      if (!m_.network.startSetup(false, nowMs_)) {
        r.status = ApiStatus::Busy;  // already running
      } else {
        m_.console.log("Setup network requested from the dashboard");
      }
      break;

    case ApiRequestType::SetupState: {
      if (request->buffer == nullptr || request->capacity < sizeof(NetworkInfo)) {
        r.status = ApiStatus::InvalidArgument;
        break;
      }
      m_.network.noteSetupActivity(nowMs_);
      NetworkInfo& info = *static_cast<NetworkInfo*>(request->buffer);
      memset(&info, 0, sizeof(info));
      const NetworkStatus network = m_.network.status(nowMs_);
      info.mode = network.mode;
      info.manualSlot = network.manualSlot;
      for (uint8_t slot = 0; slot < NetworkStore::kMaxNetworks; ++slot) {
        if (m_.network.store().get(slot, info.saved[info.savedCount])) {
          ++info.savedCount;
        }
      }
      info.scanCount = static_cast<uint8_t>(
          m_.network.lastScan(info.scan, NetworkSupervisor::kMaxScanEntries));
      info.scanId = m_.network.lastScanId();
      break;
    }

    case ApiRequestType::SetupAdd: {
      m_.network.noteSetupActivity(nowMs_);
      uint8_t slot = 0;
      const NetworkStoreResult result = m_.network.store().add(
          request->text, request->text + kApiSetupPassOffset, request->arg0 != 0, &slot);
      secureZero(request->text, sizeof(request->text));  // the passphrase is in NVS now
      if (result == NetworkStoreResult::Ok || result == NetworkStoreResult::PersistFailed) {
        r.value0 = slot;
        r.value1 = (result == NetworkStoreResult::PersistFailed) ? 1 : 0;
        m_.console.log("Network saved from the setup page (slot %u)", slot);
      } else if (result == NetworkStoreResult::Full) {
        r.status = ApiStatus::StorageFull;
      } else {
        r.status = ApiStatus::InvalidArgument;
      }
      break;
    }

    case ApiRequestType::SetupDelete:
      m_.network.noteSetupActivity(nowMs_);
      if (request->arg0 >= NetworkStore::kMaxNetworks ||
          m_.network.store().remove(static_cast<uint8_t>(request->arg0)) ==
              NetworkStoreResult::InvalidSlot) {
        r.status = ApiStatus::NotFound;
      }
      break;

    case ApiRequestType::SetupRescan:
      m_.network.noteSetupActivity(nowMs_);
      m_.network.requestSetupRescan();
      break;

    case ApiRequestType::SetupFinish:
      m_.network.stopSetup(nowMs_);
      break;

    case ApiRequestType::ShowPairingCode: {
      if (m_.states.state() == OperatingState::Recording) {
        r.status = ApiStatus::Busy;
        break;
      }
      const uint32_t sinceShown = nowMs_ - pairShownMs_;  // wrap-safe
      if (pairShown_ && sinceShown < kPairShowIntervalMs) {
        r.status = ApiStatus::RateLimited;
        r.value0 = kPairShowIntervalMs - sinceShown;
        break;
      }
      r.status = showPairingCode();
      if (r.status == ApiStatus::Ok) {
        pairShown_ = true;
        pairShownMs_ = nowMs_;
        r.value0 = kPairingCodeMs;
      }
      break;
    }

    case ApiRequestType::None:
      r.status = ApiStatus::InvalidArgument;
      break;
  }
  m_.api.complete(r);
}

// The values GET /api/status and the console report, copied into ApiBridge
// every kSnapshotIntervalMs (and at once after a capture).
void VisionXController::publishSnapshot(uint32_t nowMs, bool force) {
  if (!force && snapshotValid_ &&
      static_cast<uint32_t>(nowMs - lastSnapshotMs_) < kSnapshotIntervalMs) {
    return;
  }
  DeviceSnapshot& s = snapshot_;
  memset(&s, 0, sizeof(s));
  s.uptimeMs = nowMs;
  memcpy(s.deviceId, deviceId_, sizeof(s.deviceId));
  s.bootId = bootId_;
  s.timeValid = wallClock_ != nullptr && wallClock_->epochMs(s.epochMs);
  if (!s.timeValid) {
    s.epochMs = 0;
  }
  s.state = m_.states.state();
  s.faultText = (s.state == OperatingState::Fault) ? faultText(faultReason_) : "";
  s.camera = m_.camera.status();
  s.storage = m_.storage.status();
  s.display = m_.display.status();
  s.displayAddress = m_.oled.address();
  s.displayPanelFound = s.displayAddress != 0;
  s.displayTextPaged = m_.display.textPaged();
  s.displayBitmapShown = m_.display.bitmapShown();
  s.touch = m_.touch.status();
  s.gestureState = m_.gestures.status().state;
  s.encoderPosition = m_.encoder.position();
  s.encoderPressed = m_.encoder.buttonPressed();
  s.errorStats = m_.errors.stats();
  const size_t count = m_.errors.count();
  const size_t recent = (count < kApiRecentErrors) ? count : kApiRecentErrors;
  for (size_t i = 0; i < recent; ++i) {
    m_.errors.get(count - 1 - i, s.recentErrors[i]);  // newest first
  }
  s.recentErrorCount = static_cast<uint8_t>(recent);
  s.network = m_.network.status(nowMs);
  s.photosSaved = photosSaved_;
  s.captureFailures = captureFailures_;
  s.saveFailures = saveFailures_;
  s.requestsRejected = requestsRejected_;
  s.lastPhotoSequence = lastPhotoSequence_;
  s.lastVideoSequence = lastVideoSequence_;
  if (s.state == OperatingState::Recording) {
    s.recordingElapsedMs = nowMs - recordStartMs_;
    s.recordingDurationMs = recordDurationMs_;
    s.recordingStopping = recordStopRequested_;
  }
  s.displayWindow = m_.display.textWindow();
  s.displayWindowPage = m_.display.textWindowPage();
  s.analyzeInFlight = analyzeInFlight_;
  s.analyzeRequests = analyzeRequests_;
  s.analyzeIgnored = analyzeIgnored_;
  if (diagnosticsSource_ != nullptr &&
      (!diagnosticsRead_ ||
       static_cast<uint32_t>(nowMs - diagnosticsMs_) >= kDiagnosticsIntervalMs)) {
    SystemDiagnostics fresh;
    memset(&fresh, 0, sizeof(fresh));
    fresh.loopStackFreeBytes = -1;
    fresh.httpStackFreeBytes = -1;
    fresh.bleStackFreeBytes = -1;
    diagnosticsSource_->read(fresh);
    diagnostics_ = fresh;
    diagnosticsRead_ = true;
    diagnosticsMs_ = nowMs;
  }
  s.diagnostics = diagnostics_;
  s.diagnostics.loopMaxMs = loopMaxMs_;
  s.diagnostics.loopStalls = loopStalls_;
  s.diagnostics.loopStallThresholdMs = kLoopStallMs;
  m_.api.publishSnapshot(s);
  lastSnapshotMs_ = nowMs;
  snapshotValid_ = true;
}

// Events go to the dashboard's WebSocket (dropped when none is connected).
void VisionXController::postEvent(ApiEventType type, ApiEventSource source, int32_t value0,
                                  int32_t value1, uint8_t code, const char* text,
                                  const StorageMediaMeta* media) {
  ApiEvent e;
  memset(&e, 0, sizeof(e));
  e.type = type;
  e.source = source;
  e.code = code;
  e.timeMs = nowMs_;
  e.value0 = value0;
  e.value1 = value1;
  if (text != nullptr) {
    size_t n = 0;
    while (n < kApiEventTextLength && text[n] != '\0') {
      ++n;
    }
    memcpy(e.text, text, n);
  }
  if (media != nullptr) {
    e.media = *media;
  }
  m_.api.postEvent(e);
}

// Only values the managers actually report; no battery or link data.
PhoneStatusSnapshot VisionXController::statusSnapshot() const {
  const StorageStatus storage = m_.storage.status();
  PhoneStatusSnapshot s;
  s.state = toPhoneState(m_.states.state());
  s.storageReady = storage.state == StorageState::Ready;
  s.capacityKnown = storage.capacityKnown;
  s.freeBytes = storage.freeBytes;
  s.imageCountKnown = storage.imageCountKnown;
  s.imageCount = storage.imageCount;
  return s;
}

// Diagnostics only: ErrorManager stores the record and never changes what the
// caller does next.
void VisionXController::report(ErrorSource source, ErrorSeverity severity, ErrorEvent event,
                               uint16_t code, uint16_t detail) {
  m_.errors.record(source, severity, event, code, detail, nowMs_);
}

// A refused event the controller's flow requires: counted in
// unexpectedTransitions and recorded once (code: the result, detail: the event).
void VisionXController::transitionRefused(SystemEvent event, TransitionResult result) {
  saturatingIncrement(unexpectedTransitions_);
  report(ErrorSource::StateMachine, ErrorSeverity::Critical, ErrorEvent::TransitionRefused,
         static_cast<uint16_t>(result), static_cast<uint16_t>(event));
}

}  // namespace visionx
// END OF FILE: lib/VisionXController/VisionXController.cpp

// ================================================================================================
// FILE: src/main.cpp
// ================================================================================================
// VisionX V1 - Module 15: main.cpp.
//
// The composition root: constructs every module once, wires them into
// VisionXController, and drives the controller from setup() and loop(). No
// application logic here. Every manager's begin()/update() is called by the
// controller, except BleLink (additive, 1.3), which this file starts after the
// controller and updates after it.
//
// Not constructed: BatteryManager (deferred, no source). No Wi-Fi network,
// password or key is compiled in: networks are added over the USB serial
// console and stored in NVS (DeviceConsole, NetworkStore).
#include <Arduino.h>
#include <sys/time.h>

#include "esp_heap_caps.h"
#include "esp_random.h"
#include "freertos/FreeRTOS.h"
#include "freertos/task.h"

namespace {

// Static storage: the controller and several modules keep references or
// pointers for the whole run. Objects in one file are constructed in
// declaration order, so everything below exists before the controller. None
// of these constructors touches hardware; that starts in controller.begin().

// SSD1306/SH1106 over I2C (config.h: controller, size and addresses are
// provisional until the panel is identified). Without a panel,
// DisplayManager::begin() reports DeviceNotResponding and nothing is drawn.
visionx::OledBackend oled;
visionx::DisplayManager display(&oled);
visionx::EncoderManager encoder;
visionx::GpioTouchInput touchInput;  // TTP223 on config::kTouchSignal
visionx::TouchManager touch(&touchInput, visionx::config::kTouchStableMs);

// Gesture timing from config.h (software starting values, see there). The
// settle time equals TouchManager's debounce, as TouchGesture requires.
visionx::GestureTiming touchTiming() {
  visionx::GestureTiming t;
  t.maxTapMs = visionx::config::kTouchMaxTapMs;
  t.tapGapMs = visionx::config::kTouchTapGapMs;
  t.longPressMs = visionx::config::kTouchLongPressMs;
  t.settleMs = visionx::config::kTouchStableMs;
  return t;
}
visionx::TouchGesture gestures(&touch, touchTiming());
visionx::CameraManager camera;
visionx::StorageManager storage;
// Phone protocol core: no transport is attached, so nothing is sent or
// received there and phone responses stay queued in PhoneLink. The dashboard
// uses the HTTP API instead.
visionx::CommunicationManager comm;
visionx::StateMachine states;
visionx::PhoneLink phone;
visionx::ErrorManager errors;

// Wi-Fi: radio (WiFiManager), saved networks in NVS (NetworkStore), link
// probe, and the supervisor that chooses and keeps the connection.
visionx::WiFiManager wifi;
visionx::PreferencesNetworkPersistence networkPersistence;
visionx::NetworkStore networkStore(&networkPersistence);
visionx::LinkProbe linkProbe;
visionx::NetworkSupervisor network(wifi, networkStore, linkProbe);

// HTTP/WebSocket API (its own task), its pairing code (NVS, hardware RNG)
// and the bridge to the main loop.
visionx::ApiBridge api;
visionx::PreferencesTokenStorage tokenStorage;
visionx::EspRandomSource randomSource;
visionx::DeviceAuth deviceAuth(&tokenStorage, &randomSource);
visionx::HttpApi http(api, deviceAuth);

// Bluetooth LE: the same requests as the HTTP API through ApiBridge (its own
// worker task), authenticated with the same pairing code. Media stay on Wi-Fi.
visionx::BleLink ble(api, deviceAuth);

// USB serial log, Wi-Fi provisioning and pairing console.
visionx::DeviceConsole console(network, api, http);

const visionx::ControllerModules modules = {display, encoder, touch,  gestures, camera,
                                            storage, comm,    states, phone,    errors,
                                            oled,    network, api,    http,     console};
visionx::VisionXController controller(modules);

// Memory and task-stack readings for GET /api/status (diagnostics), read by
// the controller from the main loop at most once a second. Stack values are
// high-water marks: bytes of the task's stack never used so far (ESP-IDF
// counts stacks in bytes). The HTTP server task ("httpd", esp_http_server)
// and the BLE worker ("vx_ble") are found by name; both are created and
// deleted only from this task, so a handle cannot go stale between the
// lookup and the read.
class EspDiagnostics : public visionx::IDiagnosticsSource {
 public:
  void read(visionx::SystemDiagnostics& d) override {
    d.memoryValid = true;
    d.internalHeapFreeBytes = heap_caps_get_free_size(MALLOC_CAP_INTERNAL);
    d.internalHeapMinFreeBytes = heap_caps_get_minimum_free_size(MALLOC_CAP_INTERNAL);
    d.internalLargestFreeBlockBytes = heap_caps_get_largest_free_block(MALLOC_CAP_INTERNAL);
    d.psramFreeBytes = heap_caps_get_free_size(MALLOC_CAP_SPIRAM);
    d.loopStackFreeBytes = static_cast<int32_t>(uxTaskGetStackHighWaterMark(nullptr));
    d.httpStackFreeBytes = stackFree("httpd");
    d.bleStackFreeBytes = stackFree("vx_ble");
  }

 private:
  static int32_t stackFree(const char* name) {
    TaskHandle_t task = xTaskGetHandle(name);
    return task != nullptr ? static_cast<int32_t>(uxTaskGetStackHighWaterMark(task)) : -1;
  }
};
EspDiagnostics diagnostics;

// UTC wall clock for capturedAt and the time fields (protocol v2). The system
// time is set only by SNTP (NetworkSupervisor calls configTime() once station
// Wi-Fi is up); before that it is near 1970 and reported as unknown. The
// controller calls this from the main loop.
class EspWallClock : public visionx::IWallClock {
 public:
  bool epochMs(uint64_t& epochMs) override {
    struct timeval tv;
    if (gettimeofday(&tv, nullptr) != 0) {
      return false;
    }
    epochMs = visionx::validEpochMs(static_cast<int64_t>(tv.tv_sec),
                                    static_cast<int64_t>(tv.tv_usec));
    return epochMs != 0;
  }
};
EspWallClock wallClock;

// Bluetooth LE starts once, after the HTTP server is running: the radio and
// the server are then up, so BleLink's internal-heap check sees their memory
// use. The controller starts the server on the first Wi-Fi connection, or when
// the setup network opens (10 s after boot with no saved network; after 5 min
// without a connection as recovery). If the server never starts, Bluetooth
// stays off: it is not started without that check, and never retried.
bool bleStartAttempted = false;

void startBluetoothOnce() {
  bleStartAttempted = true;
  const bool bleStarted = ble.begin();
  const visionx::BleLinkStatus s = ble.status();
  if (bleStarted) {
    console.log("Bluetooth LE on (\"%s\"): internal heap %lu -> %lu bytes",
                visionx::config::kBleDeviceName, static_cast<unsigned long>(s.freeHeapBefore),
                static_cast<unsigned long>(s.freeHeapAfter));
  } else {
    console.log("Bluetooth LE off: %s (internal heap %lu bytes)", s.notStartedReason,
                static_cast<unsigned long>(s.freeHeapBefore));
  }
}

// BLE transfer problems, logged when a count changes (from the main loop, so
// the Bluetooth and worker tasks never write to the serial port).
uint32_t bleDroppedLogged = 0;
uint32_t bleFramingLogged = 0;
uint32_t bleAbortedLogged = 0;

void logBluetoothProblems() {
  const visionx::BleLinkStatus s = ble.status();
  if (s.rxFramesDropped != bleDroppedLogged || s.rxFramingErrors != bleFramingLogged ||
      s.txMessagesAborted != bleAbortedLogged) {
    bleDroppedLogged = s.rxFramesDropped;
    bleFramingLogged = s.rxFramingErrors;
    bleAbortedLogged = s.txMessagesAborted;
    console.log("Bluetooth: %lu frames dropped, %lu framing errors, %lu messages not sent "
                "(last failed frame %u)",
                static_cast<unsigned long>(s.rxFramesDropped),
                static_cast<unsigned long>(s.rxFramingErrors),
                static_cast<unsigned long>(s.txMessagesAborted),
                static_cast<unsigned>(s.txLastFailedFrame));
  }
}

}  // namespace

// Loop-task watchdog: deliberately NOT enabled (enableLoopWDT() is not
// called). Arduino-ESP32 2.0.17 subscribes the loop task to the ESP-IDF task
// watchdog, whose timeout is fixed at 5 s with panic-reset in the prebuilt
// sdkconfig (CONFIG_ESP_TASK_WDT_TIMEOUT_S=5, CONFIG_ESP_TASK_WDT_PANIC=y).
// Raising it with esp_task_wdt_init() would also relax the idle-task check
// for core 0. Legitimate main-loop blocking has no proven bound below that:
// camera and card restart on Fault recovery, microSD directory scans that
// grow with the number of files (startup / recovery and every photo or video
// listing request), FAT free-space computation, and card write latency on a
// video finalize or photo save. A false trigger would reset the glasses in
// the middle of a recording. The loop's longest iteration and stall count
// are reported in GET /api/status (diagnostics) instead, to measure on
// hardware before a watchdog is considered (lib/VisionXController/README.md).
void setup() {
  // bootId: random per boot (esp_random(), the hardware RNG), drawn once.
  // Uniqueness across reboots is what matters (deviceId + bootId +
  // requestId names an analysis request). Before the radio starts ESP-IDF
  // documents the RNG output as pseudo-random, not cryptographic; that is
  // enough for an identifier and it is never used as a secret.
  controller.setBootId(esp_random());  // also the bootId of each MEDIA.IDX line
  controller.setDiagnosticsSource(&diagnostics);
  controller.setWallClock(&wallClock);
  char deviceId[visionx::kDeviceIdLength + 1];
  visionx::readDeviceId(deviceId);  // "" (reported as null) if the eFuse MAC is unreadable
  controller.setDeviceId(deviceId);
  controller.begin(millis());  // startup runs once; recovery is handled inside update()
  console.log("Bluetooth LE starts after the HTTP server");
}

void loop() {
  controller.update(millis());
  if (!bleStartAttempted && http.running()) {
    startBluetoothOnce();
  }
  ble.update(display, millis());  // pairing passkey on the OLED (main loop only); idle until started
  logBluetoothProblems();
}
// END OF FILE: src/main.cpp
