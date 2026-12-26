// Expected to FAIL to compile.
// EXPECT: microSD: SCK is fixed at GPIO7
#include "config.h"
using namespace visionx::config;
static_assert(FixedSdMapCheck<21, 42, 8, 9>::kPassed, "SCK moved");
