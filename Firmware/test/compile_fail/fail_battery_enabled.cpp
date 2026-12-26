// Expected to FAIL to compile.
// EXPECT: battery sensing is deferred until
#include "config.h"
using namespace visionx::config;
static_assert(BatterySenseCheck<true, kNoPin>::kPassed, "battery enabled");
