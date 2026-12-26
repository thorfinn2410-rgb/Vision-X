// Module 1 on-board test: include/config.h built with the real ESP32-S3
// toolchain, cross-checked against the board variant's pins_arduino.h.
// Building it proves the header compiles for the target; running it on the
// board proves only that the firmware boots with these values, not the wiring.
#include <Arduino.h>
#include <unity.h>

#include "config.h"

using namespace visionx::config;

// The whole fixed camera map, checked with the target compiler (compile time).
// Written out independently of config.h's own FixedCameraMapCheck.
static_assert(kCameraPwdn == kNoPin && kCameraReset == kNoPin, "camera PWDN/RESET not connected");
static_assert(kCameraXclk == 10 && kCameraSiod == 40 && kCameraSioc == 39, "camera XCLK/SCCB");
static_assert(kCameraY9 == 48 && kCameraY8 == 11 && kCameraY7 == 12 && kCameraY6 == 14,
              "camera Y9-Y6");
static_assert(kCameraY5 == 16 && kCameraY4 == 18 && kCameraY3 == 17 && kCameraY2 == 15,
              "camera Y5-Y2");
static_assert(kCameraVsync == 38 && kCameraHref == 47 && kCameraPclk == 13,
              "camera VSYNC/HREF/PCLK");
static_assert(kSdCs == 21 && kSdSck == 7 && kSdMiso == 8 && kSdMosi == 9, "microSD map");

// Cross-checks against the Arduino variant for XIAO_ESP32S3 (compile time).
static_assert(kSdSck == SCK && kSdMiso == MISO && kSdMosi == MOSI,
              "microSD SPI pins differ from the board variant");
static_assert(kSdCs == LED_BUILTIN, "GPIO21 is both microSD CS and the user LED");
static_assert(kI2cSda == SDA && kI2cScl == SCL, "I2C pins differ from the board variant");
static_assert(kEncoderDt == D0 && kEncoderClk == D1 && kTouchSignal == D3 && kEncoderSw == D7,
              "header mapping differs from the board variant");
static_assert(D2 == 3 && D6 == 43, "excluded pins differ from the board variant");

void setUp() {}
void tearDown() {}

static void test_values_on_target() {
  TEST_ASSERT_EQUAL_INT(10, kCameraXclk);
  TEST_ASSERT_EQUAL_INT(21, kSdCs);
  TEST_ASSERT_FALSE(kBatterySenseEnabled);
  TEST_ASSERT_EQUAL_INT(27, kPinAssignmentCount);
  TEST_ASSERT_EQUAL_INT(24, kAssignedPinCount);
  TEST_ASSERT_FALSE(isAssigned(3));
  TEST_ASSERT_FALSE(isAssigned(43));
}

static void test_psram_present() {
  // The camera's frame buffers need the 8 MB PSRAM the board definition enables.
  TEST_ASSERT_TRUE(psramFound());
}

void setup() {
  delay(2000);  // let the USB CDC console attach
  UNITY_BEGIN();
  RUN_TEST(test_values_on_target);
  RUN_TEST(test_psram_present);
  UNITY_END();
}

void loop() {}
