// Expected to FAIL to compile.
// EXPECT: used by the board
#include "config.h"
using namespace visionx::config;
static_assert(ExternalPinCheck<21>::kPassed, "peripheral on microSD CS");
