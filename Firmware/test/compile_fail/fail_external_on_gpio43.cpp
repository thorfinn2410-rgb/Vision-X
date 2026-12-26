// Expected to FAIL to compile.
// EXPECT: GPIO3 and GPIO43 are deliberately left unused
#include "config.h"
using namespace visionx::config;
static_assert(ExternalPinMapCheck<5, 6, 4, 2, 1, 43>::kPassed, "encoder SW on GPIO43");
