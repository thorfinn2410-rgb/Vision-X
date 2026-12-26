// Module 1 host tests: include/config.h values and pin classification.
// The compile-time checks themselves are exercised by test/compile_fail.
#include <unity.h>

#include "config.h"

using namespace visionx::config;

void setUp() {}
void tearDown() {}

static void test_camera_pins_match_board() {
  TEST_ASSERT_EQUAL_INT(kNoPin, kCameraPwdn);
  TEST_ASSERT_EQUAL_INT(kNoPin, kCameraReset);
  TEST_ASSERT_EQUAL_INT(10, kCameraXclk);
  TEST_ASSERT_EQUAL_INT(40, kCameraSiod);
  TEST_ASSERT_EQUAL_INT(39, kCameraSioc);
  TEST_ASSERT_EQUAL_INT(48, kCameraY9);
  TEST_ASSERT_EQUAL_INT(11, kCameraY8);
  TEST_ASSERT_EQUAL_INT(12, kCameraY7);
  TEST_ASSERT_EQUAL_INT(14, kCameraY6);
  TEST_ASSERT_EQUAL_INT(16, kCameraY5);
  TEST_ASSERT_EQUAL_INT(18, kCameraY4);
  TEST_ASSERT_EQUAL_INT(17, kCameraY3);
  TEST_ASSERT_EQUAL_INT(15, kCameraY2);
  TEST_ASSERT_EQUAL_INT(38, kCameraVsync);
  TEST_ASSERT_EQUAL_INT(47, kCameraHref);
  TEST_ASSERT_EQUAL_INT(13, kCameraPclk);
  TEST_ASSERT_EQUAL_UINT32(20000000u, kCameraXclkHz);
}

static void test_sd_pins_match_board() {
  TEST_ASSERT_EQUAL_INT(21, kSdCs);
  TEST_ASSERT_EQUAL_INT(7, kSdSck);
  TEST_ASSERT_EQUAL_INT(8, kSdMiso);
  TEST_ASSERT_EQUAL_INT(9, kSdMosi);
  TEST_ASSERT_EQUAL_UINT32(4000000u, kSdSpiHz);
}

static void test_external_pins_match_reviewed_map() {
  TEST_ASSERT_EQUAL_INT(5, kI2cSda);
  TEST_ASSERT_EQUAL_INT(6, kI2cScl);
  TEST_ASSERT_EQUAL_UINT32(100000u, kI2cHz);
  TEST_ASSERT_EQUAL_INT(4, kTouchSignal);
  TEST_ASSERT_EQUAL_INT(2, kEncoderClk);
  TEST_ASSERT_EQUAL_INT(1, kEncoderDt);
  TEST_ASSERT_EQUAL_INT(44, kEncoderSw);
}

static void test_touch_behaviour_is_unverified() {
  TEST_ASSERT_TRUE(kTouchPolarity == TouchPolarity::Unverified);
  TEST_ASSERT_TRUE(kTouchOutputMode == TouchOutputMode::Unverified);
}

static void test_battery_sense_is_deferred() {
  TEST_ASSERT_FALSE(kBatterySenseEnabled);
  TEST_ASSERT_EQUAL_INT(kNoPin, kBatterySensePin);
  TEST_ASSERT_FALSE(isAssigned(kBatterySensePin));
}

static void test_no_pin_is_never_a_gpio() {
  TEST_ASSERT_FALSE(isChipGpio(kNoPin));
  TEST_ASSERT_FALSE(isExternalPeripheralGpio(kNoPin));
  TEST_ASSERT_FALSE(isBoardReservedGpio(kNoPin));
  TEST_ASSERT_FALSE(isAssigned(kNoPin));
}

static void test_chip_gpio_range() {
  for (Gpio g = -5; g <= 60; ++g) {
    const bool expected = (g >= 0 && g <= 21) || (g >= 26 && g <= 48);
    TEST_ASSERT_EQUAL_MESSAGE(expected, isChipGpio(g), "isChipGpio");
  }
}

static void test_external_peripheral_pins_are_exactly_the_free_header_pins() {
  // After the board's own use and the GPIO3/GPIO43 exclusions, only these remain.
  for (Gpio g = -5; g <= 60; ++g) {
    const bool expected = g == 1 || g == 2 || g == 4 || g == 5 || g == 6 || g == 44;
    TEST_ASSERT_EQUAL_MESSAGE(expected, isExternalPeripheralGpio(g), "isExternalPeripheralGpio");
  }
}

static void test_board_reserved_pins() {
  const Gpio reserved[] = {0,  7,  8,  9,  10, 11, 12, 13, 14, 15, 16, 17, 18, 19, 20,
                           21, 26, 27, 28, 29, 30, 31, 32, 33, 34, 35, 36, 37, 38, 39,
                           40, 41, 42, 45, 46, 47, 48};
  for (unsigned i = 0; i < sizeof(reserved) / sizeof(reserved[0]); ++i) {
    TEST_ASSERT_TRUE_MESSAGE(isBoardReservedGpio(reserved[i]), "expected board-reserved");
  }
  const Gpio notReserved[] = {1, 2, 3, 4, 5, 6, 43, 44};
  for (unsigned i = 0; i < sizeof(notReserved) / sizeof(notReserved[0]); ++i) {
    TEST_ASSERT_FALSE_MESSAGE(isBoardReservedGpio(notReserved[i]), "expected not board-reserved");
  }
}

static void test_gpio3_and_gpio43_stay_unassigned() {
  TEST_ASSERT_TRUE(isExcludedHeaderGpio(3));
  TEST_ASSERT_TRUE(isExcludedHeaderGpio(43));
  TEST_ASSERT_FALSE(isAssigned(3));
  TEST_ASSERT_FALSE(isAssigned(43));
}

static void test_pin_assignments_are_distinct_and_complete() {
  // 2 camera control + 14 camera signal + 4 microSD + 6 external + 1 battery
  TEST_ASSERT_EQUAL_INT(27, kPinAssignmentCount);
  // PWDN, RESET and the battery pin are kNoPin today.
  TEST_ASSERT_EQUAL_INT(24, kAssignedPinCount);
  for (int i = 0; i < kPinAssignmentCount; ++i) {
    if (kPinAssignments[i] == kNoPin) continue;
    TEST_ASSERT_TRUE(isChipGpio(kPinAssignments[i]));
    for (int j = i + 1; j < kPinAssignmentCount; ++j) {
      TEST_ASSERT_NOT_EQUAL(kPinAssignments[i], kPinAssignments[j]);
    }
  }
  const Gpio external[] = {kI2cSda, kI2cScl, kTouchSignal, kEncoderClk, kEncoderDt, kEncoderSw};
  for (unsigned i = 0; i < sizeof(external) / sizeof(external[0]); ++i) {
    TEST_ASSERT_TRUE(isAssigned(external[i]));
    TEST_ASSERT_TRUE(isExternalPeripheralGpio(external[i]));
  }
}

static void test_helpers_detect_duplicates() {
  TEST_ASSERT_TRUE(allDistinct(1, 2, 4, 5, 6, 44));
  TEST_ASSERT_FALSE(allDistinct(1, 2, 4, 5, 6, 1));
  const Gpio dup[] = {7, 8, 9, 8};
  TEST_ASSERT_FALSE(listDistinct(dup, 4));
  TEST_ASSERT_TRUE(listDistinct(dup, 3));
  const Gpio optional[] = {kNoPin, kNoPin, 4, kNoPin, 5};
  TEST_ASSERT_TRUE(listDistinctIgnoringNoPin(optional, 5));
  TEST_ASSERT_EQUAL_INT(2, countAssigned(optional, 5));
  const Gpio optionalDup[] = {kNoPin, 4, kNoPin, 4};
  TEST_ASSERT_FALSE(listDistinctIgnoringNoPin(optionalDup, 4));
  const Gpio invalid[] = {kNoPin, 23};
  TEST_ASSERT_FALSE(listValidOrNoPin(invalid, 2));
}

static void test_camera_control_pins_cannot_reuse_assigned_gpios() {
  // Every assigned GPIO is refused for PWDN/RESET; kNoPin and free GPIOs are not.
  // (PWDN and RESET are kNoPin, so every assigned entry belongs to something else.)
  for (int i = 0; i < kPinAssignmentCount; ++i) {
    if (kPinAssignments[i] == kNoPin) continue;
    TEST_ASSERT_TRUE(isAssignedExceptCameraControl(kPinAssignments[i]));
  }
  TEST_ASSERT_EQUAL_INT(1, countOf(kPinAssignments, kPinAssignmentCount, kTouchSignal));
  TEST_ASSERT_EQUAL_INT(3, countOf(kPinAssignments, kPinAssignmentCount, kNoPin));
  TEST_ASSERT_FALSE(isAssignedExceptCameraControl(kNoPin));
  TEST_ASSERT_FALSE(isAssignedExceptCameraControl(3));
  TEST_ASSERT_FALSE(isAssignedExceptCameraControl(41));
}

int main(int, char**) {
  UNITY_BEGIN();
  RUN_TEST(test_camera_pins_match_board);
  RUN_TEST(test_sd_pins_match_board);
  RUN_TEST(test_external_pins_match_reviewed_map);
  RUN_TEST(test_touch_behaviour_is_unverified);
  RUN_TEST(test_battery_sense_is_deferred);
  RUN_TEST(test_no_pin_is_never_a_gpio);
  RUN_TEST(test_chip_gpio_range);
  RUN_TEST(test_external_peripheral_pins_are_exactly_the_free_header_pins);
  RUN_TEST(test_board_reserved_pins);
  RUN_TEST(test_gpio3_and_gpio43_stay_unassigned);
  RUN_TEST(test_pin_assignments_are_distinct_and_complete);
  RUN_TEST(test_helpers_detect_duplicates);
  RUN_TEST(test_camera_control_pins_cannot_reuse_assigned_gpios);
  return UNITY_END();
}
