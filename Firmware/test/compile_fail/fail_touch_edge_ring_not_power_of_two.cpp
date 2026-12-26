// Expected to FAIL to compile.
// EXPECT: touch edge ring must be a power of two between 8 and 256
#include "config.h"
using namespace visionx::config;
static_assert(TouchEdgeRingCheck<48>::kPassed, "48 is not a power of two");
