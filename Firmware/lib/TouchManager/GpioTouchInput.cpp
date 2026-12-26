// VisionX V1 - Module 4: ESP32 GPIO implementation of ITouchInput.
//
// Built for the ESP32 target only, so that a host test which includes the
// TouchManager headers does not also compile Arduino code (PlatformIO builds
// every source of a library once any of its headers is included).
#if defined(ARDUINO_ARCH_ESP32)

#include "GpioTouchInput.h"

#include <Arduino.h>

#include "TouchEdgeRing.h"
#include "config.h"
#include "esp_attr.h"
#include "esp_timer.h"
#include "hal/gpio_ll.h"
#include "soc/gpio_struct.h"

namespace visionx {

namespace {

constexpr uint8_t kTouchPin = static_cast<uint8_t>(config::kTouchSignal);
constexpr gpio_num_t kTouchGpioNum = static_cast<gpio_num_t>(config::kTouchSignal);

// The edge log. Static storage, written only by onTouchEdge() (producer) and
// read only from the main loop through GpioTouchInput (consumer).
TouchEdgeRing<config::kTouchEdgeRing> gTouchEdges;

// GPIO interrupt handler (CHANGE on the touch pin). Everything it runs is in
// IRAM or ROM: the inlined register read of the input level (gpio_ll), the
// IDF timer (esp_timer_get_time, IRAM in ESP-IDF 4.4; the 64-bit division is
// the ROM's __udivdi3) and the forced-inline ring push. No allocation, lock,
// logging or waiting. The time is computed exactly as Arduino's millis().
//
// Arduino-ESP32 2.0.17 dispatches GPIO interrupts through its own
// __onPinInterrupt, which is IRAM-resident only with CONFIG_ARDUINO_ISR_IRAM
// (off here); the GPIO interrupt is then allocated without
// ESP_INTR_FLAG_IRAM and is held off while the flash cache is disabled
// (flash writes), so an edge during a flash write is logged late, with the
// level current at that moment. TouchManager's sampling covers that case.
void IRAM_ATTR onTouchEdge() {
  const bool high = gpio_ll_get_level(&GPIO, kTouchGpioNum) != 0;
  const uint32_t nowMs = static_cast<uint32_t>(esp_timer_get_time() / 1000ULL);
  gTouchEdges.push(high, nowMs);
}

}  // namespace

GpioTouchInput::GpioTouchInput() : attached_(false) {}

GpioTouchInput::~GpioTouchInput() {
  if (attached_) {
    detachInterrupt(kTouchPin);
    attached_ = false;
  }
}

// A weak internal pull towards the "released" level: the TTP223 drives its
// output push-pull, which overrides it, but a disconnected or broken SIG wire
// then reads as released instead of floating (a floating input would produce
// random taps). Polarity as TouchManager resolves it: active-high (the TTP223
// factory setting, also while config.h leaves it Unverified) pulls down;
// active-low pulls up.
bool GpioTouchInput::configure() {
  if (attached_) {
    detachInterrupt(kTouchPin);  // never attach twice
    attached_ = false;
  }
  pinMode(kTouchPin, config::kTouchPolarity == config::TouchPolarity::ActiveLow ? INPUT_PULLUP
                                                                                 : INPUT_PULLDOWN);
  gTouchEdges.discardAll();  // edges from before this configuration belong to nothing
  attachInterrupt(kTouchPin, &onTouchEdge, CHANGE);
  attached_ = true;
  return true;
}

bool GpioTouchInput::readLevelHigh() {
  return digitalRead(kTouchPin) == HIGH;
}

bool GpioTouchInput::popEdge(bool& levelHigh, uint32_t& timestampMs) {
  return gTouchEdges.pop(levelHigh, timestampMs);
}

uint32_t GpioTouchInput::edgeOverflows() const {
  return gTouchEdges.overflows();
}

}  // namespace visionx

#endif  // ARDUINO_ARCH_ESP32
