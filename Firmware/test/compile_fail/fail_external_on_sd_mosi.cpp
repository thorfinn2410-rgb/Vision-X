// Expected to FAIL to compile.
// EXPECT: used by the board
#include "config.h"
using namespace visionx::config;
static_assert(ExternalPinMapCheck<5, 6, 4, 2, 1, 9>::kPassed, "encoder SW on microSD MOSI");
