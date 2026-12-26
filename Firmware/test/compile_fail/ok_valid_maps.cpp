// Expected to COMPILE: the same check templates accept the production map
// and another valid arrangement, so the failures above are specific.
#include "config.h"
using namespace visionx::config;
static_assert(ExternalPinMapCheck<kI2cSda, kI2cScl, kTouchSignal, kEncoderClk, kEncoderDt, kEncoderSw>::kPassed, "production");
static_assert(ExternalPinMapCheck<1, 2, 4, 5, 6, 44>::kPassed, "permutation");
static_assert(SdPinCheck<kSdCs, kSdSck, kSdMiso, kSdMosi>::kPassed, "sd");
static_assert(BatterySenseCheck<false, kNoPin>::kPassed, "battery");
static_assert(FixedCameraMapCheck<kNoPin, kNoPin, 10, 40, 39, 48, 11, 12, 14, 16, 18, 17, 15, 38, 47, 13>::kPassed, "fixed camera");
static_assert(FixedSdMapCheck<21, 7, 8, 9>::kPassed, "fixed sd");
// Control pins: unconnected, or on GPIOs nothing else uses, are accepted.
static_assert(CameraControlPinCheck<kNoPin, kNoPin>::kPassed, "control pins unconnected");
static_assert(CameraControlPinCheck<41, 42>::kPassed, "control pins on free GPIOs");
// New edge-ring and OLED settings: boundary values are accepted.
static_assert(TouchEdgeRingCheck<8>::kPassed, "smallest edge ring");
static_assert(TouchEdgeRingCheck<256>::kPassed, "largest edge ring");
static_assert(OledSettingsCheck<0x10, 100, 100>::kPassed, "lowest OLED settings");
static_assert(OledSettingsCheck<0xFF, 1000, 600000>::kPassed, "highest OLED settings");
