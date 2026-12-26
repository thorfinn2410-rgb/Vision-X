// Expected to FAIL to compile.
// EXPECT: camera: signal pins must be distinct
#include "config.h"
using namespace visionx::config;
static_assert(CameraPinCheck<kNoPin, kNoPin, 10, 40, 39, 48, 11, 11, 14, 16, 18, 17, 15, 38, 47, 13>::kPassed, "Y7 = Y8");
