// Expected to FAIL to compile.
// EXPECT: camera: Y2 is fixed at GPIO15
#include "config.h"
using namespace visionx::config;
static_assert(FixedCameraMapCheck<kNoPin, kNoPin, 10, 40, 39, 48, 11, 12, 14, 16, 18, 17, 41, 38, 47, 13>::kPassed, "Y2 moved");
