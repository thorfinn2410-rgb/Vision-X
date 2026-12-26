// Expected to FAIL to compile.
// EXPECT: microSD: CS is fixed at GPIO21
#include "config.h"
using namespace visionx::config;
static_assert(FixedSdMapCheck<41, 7, 8, 9>::kPassed, "CS moved");
