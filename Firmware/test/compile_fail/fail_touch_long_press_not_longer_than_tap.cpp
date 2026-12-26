// Expected to FAIL to compile.
// EXPECT: touch long press must be longer than a tap
#include "config.h"
using namespace visionx::config;
static_assert(TouchTimingCheck<250, 300, 250, 20>::kPassed, "long press equals tap");
