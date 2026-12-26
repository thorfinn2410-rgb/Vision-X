// Expected to FAIL to compile.
// EXPECT: used by the board
#include "config.h"
using namespace visionx::config;
static_assert(ExternalPinCheck<19>::kPassed, "peripheral on USB D-");
