// VisionX V1 - Module 19: ApiBridge, ESP32 implementation (FreeRTOS).
#if defined(ARDUINO_ARCH_ESP32)

#include "ApiBridge.h"

#include <string.h>

#include "freertos/FreeRTOS.h"
#include "freertos/semphr.h"
#include "freertos/task.h"

namespace visionx {

namespace {

// Guards every field of the single ApiBridge. Held only for short copies.
portMUX_TYPE gBridgeLock = portMUX_INITIALIZER_UNLOCKED;

const uint32_t kSlotPollMs = 5;

}  // namespace

ApiBridge::ApiBridge()
    : done_(nullptr),
      callers_(nullptr),
      slotState_(SlotState::Free),
      eventHead_(0),
      eventCount_(0),
      droppedEvents_(0),
      bleHead_(0),
      bleCount_(0),
      wake_(nullptr),
      wakeContext_(nullptr) {
  memset(&slot_, 0, sizeof(slot_));
  memset(&response_, 0, sizeof(response_));
  memset(&snapshot_, 0, sizeof(snapshot_));
  memset(events_, 0, sizeof(events_));
  memset(bleEvents_, 0, sizeof(bleEvents_));
  memset(&activity_, 0, sizeof(activity_));
}

ApiBridge::~ApiBridge() {
  if (done_ != nullptr) {
    vSemaphoreDelete(static_cast<SemaphoreHandle_t>(done_));
    done_ = nullptr;
  }
  if (callers_ != nullptr) {
    vSemaphoreDelete(static_cast<SemaphoreHandle_t>(callers_));
    callers_ = nullptr;
  }
}

bool ApiBridge::begin() {
  if (done_ == nullptr) {
    done_ = xSemaphoreCreateBinary();
  }
  if (callers_ == nullptr) {
    callers_ = xSemaphoreCreateMutex();
  }
  return done_ != nullptr && callers_ != nullptr;
}

ApiStatus ApiBridge::call(const ApiRequest& request, ApiResponse& response, uint32_t timeoutMs) {
  if (done_ == nullptr || callers_ == nullptr) {
    return ApiStatus::Unavailable;
  }
  // The slot and the completion signal serve one caller at a time. Without
  // this, a second caller (1.3: BleLink next to HttpApi) could take the
  // owner's completion signal while draining a stale one, and the owner
  // would then wait out its whole timeout.
  const TickType_t start = xTaskGetTickCount();
  const TickType_t limit = pdMS_TO_TICKS(timeoutMs);
  SemaphoreHandle_t callers = static_cast<SemaphoreHandle_t>(callers_);
  if (xSemaphoreTake(callers, limit) != pdTRUE) {
    return ApiStatus::Timeout;
  }
  const ApiStatus status = callExclusive(request, response, start, limit);
  xSemaphoreGive(callers);
  return status;
}

bool ApiBridge::waitForLentBuffer(uint32_t timeoutMs) {
  const TickType_t start = xTaskGetTickCount();
  const TickType_t limit = pdMS_TO_TICKS(timeoutMs);
  for (;;) {
    portENTER_CRITICAL(&gBridgeLock);
    const bool abandoned = slotState_ == SlotState::Abandoned;
    portEXIT_CRITICAL(&gBridgeLock);
    if (!abandoned) {
      return true;
    }
    if (static_cast<TickType_t>(xTaskGetTickCount() - start) >= limit) {
      return false;
    }
    vTaskDelay(pdMS_TO_TICKS(kSlotPollMs));
  }
}

ApiStatus ApiBridge::callExclusive(const ApiRequest& request, ApiResponse& response,
                                   uint32_t start, uint32_t limit) {
  SemaphoreHandle_t done = static_cast<SemaphoreHandle_t>(done_);
  // A signal left over from an earlier call that read its response after
  // timing out; nobody gives while the slot is Free.
  xSemaphoreTake(done, 0);

  for (;;) {
    bool claimed = false;
    portENTER_CRITICAL(&gBridgeLock);
    if (slotState_ == SlotState::Free) {
      slot_ = request;
      slotState_ = SlotState::Pending;
      claimed = true;
    }
    portEXIT_CRITICAL(&gBridgeLock);
    if (claimed) {
      break;
    }
    // Only an abandoned request (still in the main loop's hands) can hold the slot.
    if (static_cast<TickType_t>(xTaskGetTickCount() - start) >= limit) {
      return ApiStatus::Timeout;
    }
    vTaskDelay(pdMS_TO_TICKS(kSlotPollMs));
  }

  for (;;) {
    const TickType_t spent = static_cast<TickType_t>(xTaskGetTickCount() - start);
    const TickType_t remaining = (spent < limit) ? static_cast<TickType_t>(limit - spent) : 0;
    if (xSemaphoreTake(done, remaining) != pdTRUE) {
      break;
    }
    bool mine = false;
    portENTER_CRITICAL(&gBridgeLock);
    if (slotState_ == SlotState::Done) {
      response = response_;
      slotState_ = SlotState::Free;
      mine = true;
    }
    portEXIT_CRITICAL(&gBridgeLock);
    if (mine) {
      return response.status;
    }
    // A late signal from an earlier call's deadline; keep waiting for ours.
  }

  bool completed = false;
  portENTER_CRITICAL(&gBridgeLock);
  if (slotState_ == SlotState::Done) {
    response = response_;  // completed right at the deadline
    slotState_ = SlotState::Free;
    completed = true;
  } else if (slotState_ == SlotState::Pending) {
    slotState_ = SlotState::Free;  // never taken: withdraw it
  } else if (slotState_ == SlotState::Taken) {
    slotState_ = SlotState::Abandoned;  // freed by complete()
  }
  portEXIT_CRITICAL(&gBridgeLock);
  if (completed) {
    xSemaphoreTake(done, 0);
    return response.status;
  }
  return ApiStatus::Timeout;
}

bool ApiBridge::readSnapshot(DeviceSnapshot& out) const {
  portENTER_CRITICAL(&gBridgeLock);
  out = snapshot_;
  portEXIT_CRITICAL(&gBridgeLock);
  return out.valid;
}

bool ApiBridge::takeEvent(ApiEvent& out) {
  bool taken = false;
  portENTER_CRITICAL(&gBridgeLock);
  if (eventCount_ != 0) {
    out = events_[eventHead_];
    eventHead_ = (eventHead_ + 1) % kApiEventQueueCapacity;
    --eventCount_;
    taken = true;
  }
  portEXIT_CRITICAL(&gBridgeLock);
  return taken;
}

void ApiBridge::setEventWake(WakeFunction function, void* context) {
  portENTER_CRITICAL(&gBridgeLock);
  wake_ = function;
  wakeContext_ = context;
  portEXIT_CRITICAL(&gBridgeLock);
}

void ApiBridge::noteRequest(uint32_t nowMs) {
  portENTER_CRITICAL(&gBridgeLock);
  activity_.requestSeen = true;
  activity_.lastRequestMs = nowMs;
  portEXIT_CRITICAL(&gBridgeLock);
}

void ApiBridge::setWebSocketClients(uint8_t count) {
  portENTER_CRITICAL(&gBridgeLock);
  activity_.webSocketClients = count;
  if (count == 0) {
    eventHead_ = 0;
    eventCount_ = 0;  // nobody to deliver to
  }
  portEXIT_CRITICAL(&gBridgeLock);
}

void ApiBridge::setBleClient(bool connected) {
  portENTER_CRITICAL(&gBridgeLock);
  activity_.bleClients = connected ? 1 : 0;
  if (!connected) {
    bleHead_ = 0;
    bleCount_ = 0;
  }
  portEXIT_CRITICAL(&gBridgeLock);
}

bool ApiBridge::takeBleEvent(ApiEvent& out) {
  bool taken = false;
  portENTER_CRITICAL(&gBridgeLock);
  if (bleCount_ != 0) {
    out = bleEvents_[bleHead_];
    bleHead_ = (bleHead_ + 1) % kApiBleEventQueueCapacity;
    --bleCount_;
    taken = true;
  }
  portEXIT_CRITICAL(&gBridgeLock);
  return taken;
}

ApiRequest* ApiBridge::takeRequest(bool allowCapture) {
  ApiRequest* request = nullptr;
  portENTER_CRITICAL(&gBridgeLock);
  if (slotState_ == SlotState::Pending &&
      (allowCapture || slot_.type != ApiRequestType::Capture)) {
    slotState_ = SlotState::Taken;
    request = &slot_;
  }
  portEXIT_CRITICAL(&gBridgeLock);
  return request;
}

void ApiBridge::complete(const ApiResponse& response) {
  bool signal = false;
  portENTER_CRITICAL(&gBridgeLock);
  if (slotState_ == SlotState::Taken) {
    response_ = response;
    slotState_ = SlotState::Done;
    signal = true;
  } else if (slotState_ == SlotState::Abandoned) {
    slotState_ = SlotState::Free;  // the caller gave up; its buffer is free again
  }
  portEXIT_CRITICAL(&gBridgeLock);
  if (signal && done_ != nullptr) {
    xSemaphoreGive(static_cast<SemaphoreHandle_t>(done_));
  }
}

void ApiBridge::publishSnapshot(const DeviceSnapshot& snapshot) {
  portENTER_CRITICAL(&gBridgeLock);
  snapshot_ = snapshot;
  snapshot_.valid = true;
  portEXIT_CRITICAL(&gBridgeLock);
}

void ApiBridge::postEvent(const ApiEvent& event) {
  WakeFunction wake = nullptr;
  void* context = nullptr;
  portENTER_CRITICAL(&gBridgeLock);
  if (activity_.webSocketClients != 0) {
    if (eventCount_ == kApiEventQueueCapacity) {
      eventHead_ = (eventHead_ + 1) % kApiEventQueueCapacity;  // drop the oldest
      --eventCount_;
      if (droppedEvents_ != UINT32_MAX) {
        ++droppedEvents_;
      }
    }
    events_[(eventHead_ + eventCount_) % kApiEventQueueCapacity] = event;
    ++eventCount_;
    wake = wake_;
    context = wakeContext_;
  }
  if (activity_.bleClients != 0) {
    if (bleCount_ == kApiBleEventQueueCapacity) {
      bleHead_ = (bleHead_ + 1) % kApiBleEventQueueCapacity;  // drop the oldest
      --bleCount_;
      if (droppedEvents_ != UINT32_MAX) {
        ++droppedEvents_;
      }
    }
    bleEvents_[(bleHead_ + bleCount_) % kApiBleEventQueueCapacity] = event;
    ++bleCount_;
  }
  portEXIT_CRITICAL(&gBridgeLock);
  if (wake != nullptr) {
    wake(context);
  }
}

ApiClientActivity ApiBridge::clientActivity() const {
  portENTER_CRITICAL(&gBridgeLock);
  const ApiClientActivity a = activity_;
  portEXIT_CRITICAL(&gBridgeLock);
  return a;
}

uint32_t ApiBridge::droppedEvents() const {
  portENTER_CRITICAL(&gBridgeLock);
  const uint32_t n = droppedEvents_;
  portEXIT_CRITICAL(&gBridgeLock);
  return n;
}

}  // namespace visionx

#endif  // ARDUINO_ARCH_ESP32
