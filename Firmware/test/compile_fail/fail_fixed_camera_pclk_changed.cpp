// Expected to FAIL to compile.
// EXPECT: camera: PCLK is fixed at GPIO13
#include "config.h"
using namespace visionx::config;
static_assert(FixedCameraMapCheck<kNoPin, kNoPin, 10, 40, 39, 48, 11, 12, 14, 16, 18, 17, 15, 38, 47, 42>::kPassed, "PCLK moved");
