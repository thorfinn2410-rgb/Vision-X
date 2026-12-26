// Expected to FAIL to compile.
// EXPECT: camera: every signal pin must be a valid ESP32-S3 GPIO
#include "config.h"
using namespace visionx::config;
static_assert(CameraPinCheck<kNoPin, kNoPin, 10, 40, 39, 48, 11, 12, 14, 16, 18, 17, 15, 38, 47, kNoPin>::kPassed, "PCLK unassigned");
