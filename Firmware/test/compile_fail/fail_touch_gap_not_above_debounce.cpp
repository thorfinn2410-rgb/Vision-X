// Expected to FAIL to compile.
// EXPECT: touch tap gap must be above the debounce
#include "config.h"
using namespace visionx::config;
static_assert(TouchTimingCheck<250, 20, 1000, 20>::kPassed, "gap equals debounce");
