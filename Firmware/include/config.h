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
#pragma once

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
