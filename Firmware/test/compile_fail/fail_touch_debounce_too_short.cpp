// Expected to FAIL to compile.
// EXPECT: touch debounce must be 20..100 ms
#include "config.h"
using namespace visionx::config;
static_assert(TouchTimingCheck<250, 300, 1000, 5>::kPassed, "5 ms debounce");
