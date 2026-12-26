// Expected to FAIL to compile.
// EXPECT: camera PWDN: GPIO is already assigned
#include "config.h"
using namespace visionx::config;
static_assert(CameraControlPinCheck<kI2cSda, kNoPin>::kPassed, "PWDN on I2C SDA");
