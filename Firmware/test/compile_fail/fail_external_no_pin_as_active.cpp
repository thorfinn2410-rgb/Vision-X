// Expected to FAIL to compile.
// EXPECT: not a valid ESP32-S3 GPIO
#include "config.h"
using namespace visionx::config;
static_assert(ExternalPinMapCheck<5, 6, kNoPin, 2, 1, 44>::kPassed, "touch left unassigned");
