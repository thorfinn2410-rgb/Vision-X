// VisionX V1 - Module 3: EncoderManager, hardware adapter.
//
// Built for the ESP32 target only. PlatformIO compiles every source file of a
// library once any of its headers is included, so without this guard a host
// test that includes only QuadratureDecoder.h would also try to build this
// file and fail on <Arduino.h>.
#if defined(ARDUINO_ARCH_ESP32)

#include "EncoderManager.h"

#include <Arduino.h>

#include "config.h"

// The interrupt path (handleEdge, readQuadratureState, digitalRead and the
// QuadratureDecoder calls) is not placed in IRAM. That is correct only while
// Arduino-ESP32 installs its GPIO interrupt service without the IRAM flag,
// which is the case when CONFIG_ARDUINO_ISR_IRAM is off (the project's current
// configuration). Stop the build rather than run a flash-resident handler in
// IRAM mode.
#if defined(CONFIG_ARDUINO_ISR_IRAM) && CONFIG_ARDUINO_ISR_IRAM
#error "EncoderManager's interrupt path is not IRAM-safe; CONFIG_ARDUINO_ISR_IRAM must be off"
#endif

namespace visionx {

constexpr size_t EncoderManager::kEventQueueCapacity;
constexpr uint32_t EncoderManager::kButtonDebounceMs;

namespace {

// ---- Provisional hardware assumptions (confirm on the real encoder) ---------

constexpr uint8_t kClkPin = static_cast<uint8_t>(config::kEncoderClk);
constexpr uint8_t kDtPin = static_cast<uint8_t>(config::kEncoderDt);
constexpr uint8_t kSwPin = static_cast<uint8_t>(config::kEncoderSw);

// The push button pulls SW to GND: LOW = pressed, with the internal pull-up.
const int kButtonPressedLevel = LOW;

// The single place to flip the rotation sign if clockwise turns out negative.
const bool kReverseDirection = false;

// ---- Shared with the interrupt handler ---------------------------------------

// Guards gActiveEncoder and the active manager's decoder_ (portENTER_CRITICAL_ISR
// in the handler, portENTER_CRITICAL in main-loop code). Entering disables
// interrupts on the current core, takes the spinlock against the other core,
// and calls an external function, so no shared value is kept in a register
// across it.
portMUX_TYPE gEncoderLock = portMUX_INITIALIZER_UNLOCKED;

// The manager the handler feeds, or null. Read and written only under
// gEncoderLock. Clearing it under the lock is what guarantees that no handler
// touches a manager afterwards: a handler either finished its locked section
// before, or takes the lock later and finds null. That does not depend on when
// detachInterrupt() takes effect.
EncoderManager* gActiveEncoder = nullptr;

uint8_t readQuadratureState() {
  const uint8_t clk = (digitalRead(kClkPin) == HIGH) ? 1 : 0;
  const uint8_t dt = (digitalRead(kDtPin) == HIGH) ? 1 : 0;
  return static_cast<uint8_t>((clk << 1) | dt);
}

bool readButtonPressedLevel() {
  return digitalRead(kSwPin) == kButtonPressedLevel;
}

int32_t saturatingAdd(int32_t a, int32_t b) {
  const int64_t sum = static_cast<int64_t>(a) + static_cast<int64_t>(b);
  if (sum > INT32_MAX) {
    return INT32_MAX;
  }
  if (sum < INT32_MIN) {
    return INT32_MIN;
  }
  return static_cast<int32_t>(sum);
}

}  // namespace

EncoderManager::EncoderManager()
    : decoder_(),
      initialized_(false),
      interruptsAttached_(false),
      position_(0),
      buttonStable_(false),
      buttonRaw_(false),
      buttonRawChangeMs_(0),
      buttonEventsArmed_(false),
      queueHead_(0),
      queueCount_(0),
      droppedEvents_(0) {
  for (size_t i = 0; i < kEventQueueCapacity; ++i) {
    queue_[i].type = EncoderEventType::Rotation;
    queue_[i].delta = 0;
    queue_[i].timestampMs = 0;
  }
}

EncoderManager::~EncoderManager() {
  deactivate();
  detachInterrupts();
}

void EncoderManager::begin() {
  // First make sure no handler can use this object while it is reset.
  initialized_ = false;
  deactivate();
  detachInterrupts();

  pinMode(kClkPin, INPUT_PULLUP);
  pinMode(kDtPin, INPUT_PULLUP);
  pinMode(kSwPin, INPUT_PULLUP);

  // Start from the current levels so that the starting state is not a step,
  // and become the manager the handler feeds.
  const uint8_t state = readQuadratureState();
  portENTER_CRITICAL(&gEncoderLock);
  decoder_.reset(state);
  gActiveEncoder = this;
  portEXIT_CRITICAL(&gEncoderLock);
  position_ = 0;

  // Take the current button level as the debounced state, without an event.
  // If the button is already held, buttonPressed() is true, its release
  // produces no event, and events start with the next full press.
  const bool pressed = readButtonPressedLevel();
  buttonStable_ = pressed;
  buttonRaw_ = pressed;
  buttonRawChangeMs_ = 0;  // only read after a raw change has set it
  buttonEventsArmed_ = !pressed;

  queueHead_ = 0;
  queueCount_ = 0;

  attachInterrupt(kClkPin, &EncoderManager::handleEdge, CHANGE);
  attachInterrupt(kDtPin, &EncoderManager::handleEdge, CHANGE);
  interruptsAttached_ = true;
  initialized_ = true;
}

void EncoderManager::update(uint32_t nowMs) {
  if (!initialized_) {
    return;
  }

  // Rotation.
  portENTER_CRITICAL(&gEncoderLock);
  int32_t detents = decoder_.takeDetents();
  portEXIT_CRITICAL(&gEncoderLock);

  if (detents != 0) {
    if (kReverseDirection) {
      detents = -detents;  // |detents| <= QuadratureDecoder::kMaxPendingDetents
    }
    position_ = saturatingAdd(position_, detents);
    pushEvent(EncoderEventType::Rotation, detents, nowMs);
  }

  // Button: accept a new level once it has been unchanged for kButtonDebounceMs.
  const bool raw = readButtonPressedLevel();
  if (raw != buttonRaw_) {
    buttonRaw_ = raw;
    buttonRawChangeMs_ = nowMs;
  } else if (raw != buttonStable_ &&
             static_cast<uint32_t>(nowMs - buttonRawChangeMs_) >= kButtonDebounceMs) {
    buttonStable_ = raw;
    if (buttonEventsArmed_) {
      pushEvent(raw ? EncoderEventType::ButtonPressed : EncoderEventType::ButtonReleased, 0,
                nowMs);
    } else if (!raw) {
      buttonEventsArmed_ = true;  // the press held since begin() has ended
    }
  }
}

bool EncoderManager::popEvent(EncoderEvent& event) {
  if (queueCount_ == 0) {
    return false;
  }
  event = queue_[queueHead_];
  queueHead_ = (queueHead_ + 1) % kEventQueueCapacity;
  --queueCount_;
  return true;
}

bool EncoderManager::buttonPressed() const {
  return buttonStable_;
}

int32_t EncoderManager::position() const {
  return position_;
}

uint32_t EncoderManager::droppedEventCount() const {
  return droppedEvents_;
}

bool EncoderManager::buttonRawPressed() const {
  return initialized_ && buttonRaw_;
}

// Interrupt handler for CLK and DT edges: two pin reads, then, under the
// spinlock, one constant-time decoder step for the active manager (if any).
// No allocation, logging, waiting or queue access.
void EncoderManager::handleEdge() {
  const uint8_t state = readQuadratureState();
  portENTER_CRITICAL_ISR(&gEncoderLock);
  EncoderManager* const active = gActiveEncoder;
  if (active != nullptr) {
    active->decoder_.onState(state);
  }
  portEXIT_CRITICAL_ISR(&gEncoderLock);
}

void EncoderManager::deactivate() {
  portENTER_CRITICAL(&gEncoderLock);
  if (gActiveEncoder == this) {
    gActiveEncoder = nullptr;
  }
  portEXIT_CRITICAL(&gEncoderLock);
}

void EncoderManager::pushEvent(EncoderEventType type, int32_t delta, uint32_t timestampMs) {
  if (queueCount_ == kEventQueueCapacity) {
    // Full: keep the queued events, drop the new one.
    if (droppedEvents_ != UINT32_MAX) {
      ++droppedEvents_;
    }
    return;
  }
  const size_t tail = (queueHead_ + queueCount_) % kEventQueueCapacity;
  queue_[tail].type = type;
  queue_[tail].delta = delta;
  queue_[tail].timestampMs = timestampMs;
  ++queueCount_;
}

void EncoderManager::detachInterrupts() {
  if (interruptsAttached_) {
    detachInterrupt(kClkPin);
    detachInterrupt(kDtPin);
    interruptsAttached_ = false;
  }
}

}  // namespace visionx

#endif  // ARDUINO_ARCH_ESP32
