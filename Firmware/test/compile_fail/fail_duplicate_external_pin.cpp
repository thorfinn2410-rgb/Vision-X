// Expected to FAIL to compile.
// EXPECT: external peripherals: GPIOs must be distinct
#include "config.h"
using namespace visionx::config;
static_assert(ExternalPinMapCheck<5, 6, 4, 2, 2, 44>::kPassed, "encoder DT = encoder CLK");
