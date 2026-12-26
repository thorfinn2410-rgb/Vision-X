// VisionX V1 - Module 4: ESP32 GPIO implementation of ITouchInput.
//
// Reads the TTP223 SIG output on config::kTouchSignal. A CHANGE interrupt
// (IRAM_ATTR handler) logs every level change with its millis() time in a
// lock-free TouchEdgeRing of config::kTouchEdgeRing entries; TouchManager
// replays that log every loop, so taps are timed correctly even while the
// main loop is blocked. readLevelHigh() stays available as the polled
// fallback. The definitions in GpioTouchInput.cpp are built for the ESP32
// target only; on the host this class is declared but not defined (use a
// fake ITouchInput there).
//
// One instance per device (one touch pin): the interrupt handler writes a
// single static ring, never an object, so no handler can reach a destroyed
// object. configure() detaches before it reconfigures and attaches once; the
// destructor detaches.
#pragma once

#include "TouchInput.h"

namespace visionx {

class GpioTouchInput : public ITouchInput {
 public:
  GpioTouchInput();
  ~GpioTouchInput();

  GpioTouchInput(const GpioTouchInput&) = delete;
  GpioTouchInput& operator=(const GpioTouchInput&) = delete;

  // Detaches the edge interrupt if attached; sets the pin to INPUT with a
  // weak pull towards the released level (pull-down for active-high,
  // pull-up for active-low), so a disconnected sensor reads as released;
  // drops every logged edge; attaches the CHANGE interrupt. The TTP223
  // drives its output push-pull, which overrides the pull. Always returns
  // true; a digital input cannot be probed for a connected sensor.
  bool configure() override;
  bool readLevelHigh() override;
  bool popEdge(bool& levelHigh, uint32_t& timestampMs) override;
  uint32_t edgeOverflows() const override;

 private:
  bool attached_;
};

}  // namespace visionx
