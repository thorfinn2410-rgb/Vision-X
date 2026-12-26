// Expected to FAIL to compile.
// EXPECT: microSD: MOSI is fixed at GPIO9
#include "config.h"
using namespace visionx::config;
static_assert(FixedSdMapCheck<21, 7, 8, 42>::kPassed, "MOSI moved");
