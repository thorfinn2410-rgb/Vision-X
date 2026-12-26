// Expected to FAIL to compile.
// EXPECT: not a valid ESP32-S3 GPIO
#include "config.h"
using namespace visionx::config;
static_assert(ExternalPinCheck<23>::kPassed, "GPIO23 does not exist");
