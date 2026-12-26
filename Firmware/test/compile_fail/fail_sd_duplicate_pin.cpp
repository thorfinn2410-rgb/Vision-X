// Expected to FAIL to compile.
// EXPECT: microSD: pins must be distinct
#include "config.h"
using namespace visionx::config;
static_assert(SdPinCheck<21, 7, 8, 8>::kPassed, "MOSI = MISO");
