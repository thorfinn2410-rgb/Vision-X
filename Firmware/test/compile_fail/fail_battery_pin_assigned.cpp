// Expected to FAIL to compile.
// EXPECT: battery sensing is deferred: no GPIO may be assigned
#include "config.h"
using namespace visionx::config;
static_assert(BatterySenseCheck<false, 1>::kPassed, "battery pin assigned");
