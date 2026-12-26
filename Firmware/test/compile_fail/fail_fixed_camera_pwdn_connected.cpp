// Expected to FAIL to compile.
// EXPECT: camera: PWDN is not connected on the XIAO ESP32-S3 Sense
#include "config.h"
using namespace visionx::config;
static_assert(FixedCameraMapCheck<41, kNoPin, 10, 40, 39, 48, 11, 12, 14, 16, 18, 17, 15, 38, 47, 13>::kPassed, "PWDN wired");
