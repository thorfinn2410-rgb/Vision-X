// Expected to FAIL to compile.
// EXPECT: used by the board
#include "config.h"
using namespace visionx::config;
static_assert(ExternalPinCheck<10>::kPassed, "peripheral on camera XCLK");
