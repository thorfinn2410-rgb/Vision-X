// Expected to FAIL to compile.
// EXPECT: camera PWDN and RESET must differ
#include "config.h"
using namespace visionx::config;
static_assert(CameraControlPinCheck<41, 41>::kPassed, "PWDN = RESET");
