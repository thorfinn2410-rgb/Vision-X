// Expected to FAIL to compile.
// EXPECT: camera: XCLK is fixed at GPIO10
#include "config.h"
using namespace visionx::config;
static_assert(FixedCameraMapCheck<kNoPin, kNoPin, 41, 40, 39, 48, 11, 12, 14, 16, 18, 17, 15, 38, 47, 13>::kPassed, "XCLK moved");
