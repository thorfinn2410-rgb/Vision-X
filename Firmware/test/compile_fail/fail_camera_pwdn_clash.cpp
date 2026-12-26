// Expected to FAIL to compile.
// EXPECT: camera: PWDN/RESET must be kNoPin or a distinct valid GPIO
#include "config.h"
using namespace visionx::config;
static_assert(CameraPinCheck<10, kNoPin, 10, 40, 39, 48, 11, 12, 14, 16, 18, 17, 15, 38, 47, 13>::kPassed, "PWDN = XCLK");
