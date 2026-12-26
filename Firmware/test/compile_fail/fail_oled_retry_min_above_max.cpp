// Expected to FAIL to compile.
// EXPECT: OLED retry delays must satisfy 100 ms <= min <= max <= 600000 ms
#include "config.h"
using namespace visionx::config;
static_assert(OledSettingsCheck<0x7F, 30000, 1000>::kPassed, "min above max");
