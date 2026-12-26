// VisionX V1 - Module 4: raw input boundary for TouchManager.
//
// TouchManager contains no hardware access; it reads the sensor through this
// interface. GpioTouchInput implements it on the ESP32; a host test can supply
// a fake.
#pragma once

#include <stdint.h>

namespace visionx {

class ITouchInput {
 public:
  // Prepares the input (pin mode; on the ESP32 also the edge interrupt).
  // Returns false if it cannot be used.
  virtual bool configure() = 0;
  // Current electrical level of the sensor output: true = HIGH. Must be
  // non-blocking and must not depend on polarity; TouchManager applies it.
  virtual bool readLevelHigh() = 0;

  // Optional edge log: level changes recorded with their own time (by an
  // interrupt on the ESP32), oldest first, so that a press and a release that
  // happen while the main loop is blocked are still timed correctly. Moves
  // the oldest recorded edge into levelHigh / timestampMs (same millisecond
  // clock as TouchManager::update()) and returns true, or returns false when
  // none is recorded. An entry may repeat the previous level (TouchManager
  // ignores it). Inputs without an edge log keep this default; TouchManager
  // then relies on sampling alone.
  virtual bool popEdge(bool& levelHigh, uint32_t& timestampMs) {
    (void)levelHigh;
    (void)timestampMs;
    return false;
  }
  // Edges lost because the log was full, since start (saturating). A change
  // means the edge log no longer describes everything that happened.
  virtual uint32_t edgeOverflows() const { return 0; }

 protected:
  ~ITouchInput() {}
};

}  // namespace visionx
