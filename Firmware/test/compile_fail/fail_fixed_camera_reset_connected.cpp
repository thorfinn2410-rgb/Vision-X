// Expected to FAIL to compile.
// EXPECT: camera: RESET is not connected on the XIAO ESP32-S3 Sense
#include "config.h"
using namespace visionx::config;
static_assert(FixedCameraMapCheck<kNoPin, 42, 10, 40, 39, 48, 11, 12, 14, 16, 18, 17, 15, 38, 47, 13>::kPassed, "RESET wired");
