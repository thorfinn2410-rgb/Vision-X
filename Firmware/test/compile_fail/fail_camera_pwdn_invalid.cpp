// Expected to FAIL to compile.
// EXPECT: camera PWDN: must be kNoPin or a valid ESP32-S3 GPIO
#include "config.h"
using namespace visionx::config;
static_assert(CameraControlPinCheck<23, kNoPin>::kPassed, "PWDN on a GPIO that does not exist");
