// Expected to FAIL to compile.
// EXPECT: microSD: pins must not overlap the camera
#include "config.h"
using namespace visionx::config;
static_assert(SdPinCheck<10, 7, 8, 9>::kPassed, "CS on camera XCLK");
