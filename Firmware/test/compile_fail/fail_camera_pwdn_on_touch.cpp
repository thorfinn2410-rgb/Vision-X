// Expected to FAIL to compile.
// EXPECT: camera PWDN: GPIO is already assigned
#include "config.h"
using namespace visionx::config;
static_assert(CameraControlPinCheck<kTouchSignal, kNoPin>::kPassed, "PWDN on the TTP223 pin");
