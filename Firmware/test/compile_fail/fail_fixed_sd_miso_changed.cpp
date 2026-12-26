// Expected to FAIL to compile.
// EXPECT: microSD: MISO is fixed at GPIO8
#include "config.h"
using namespace visionx::config;
static_assert(FixedSdMapCheck<21, 7, 42, 9>::kPassed, "MISO moved");
