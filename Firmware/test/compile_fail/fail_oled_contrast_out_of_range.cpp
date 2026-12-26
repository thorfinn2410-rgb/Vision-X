// Expected to FAIL to compile.
// EXPECT: OLED contrast must be 0x10..0xFF
#include "config.h"
using namespace visionx::config;
static_assert(OledSettingsCheck<0x100, 1000, 30000>::kPassed, "contrast above 0xFF");
