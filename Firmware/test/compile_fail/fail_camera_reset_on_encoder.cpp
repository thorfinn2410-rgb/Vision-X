// Expected to FAIL to compile.
// EXPECT: camera RESET: GPIO is already assigned
#include "config.h"
using namespace visionx::config;
static_assert(CameraControlPinCheck<kNoPin, kEncoderSw>::kPassed, "RESET on the encoder button");
