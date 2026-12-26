// VisionX V1 - Module 18: LinkProbe, ESP32 implementation (ESP-IDF ping).
#if defined(ARDUINO_ARCH_ESP32)

#include "LinkProbe.h"

#include <string.h>

#include "freertos/FreeRTOS.h"
#include "lwip/ip_addr.h"
#include "ping/ping_sock.h"

namespace visionx {

constexpr uint8_t LinkProbe::kMaxCount;
constexpr uint32_t LinkProbe::kIntervalMs;
constexpr uint32_t LinkProbe::kReplyTimeoutMs;

namespace {

// Written by the ping task's callbacks, read by the main loop; always under gProbeLock.
struct ProbeRecord {
  bool finished;
  uint32_t sent;
  uint32_t received;
  uint32_t totalMs;
};

portMUX_TYPE gProbeLock = portMUX_INITIALIZER_UNLOCKED;
ProbeRecord gProbe = {false, 0, 0, 0};

void onPingSuccess(esp_ping_handle_t handle, void*) {
  uint32_t gapMs = 0;
  esp_ping_get_profile(handle, ESP_PING_PROF_TIMEGAP, &gapMs, sizeof(gapMs));
  portENTER_CRITICAL(&gProbeLock);
  ++gProbe.received;
  gProbe.totalMs += gapMs;
  portEXIT_CRITICAL(&gProbeLock);
}

void onPingTimeout(esp_ping_handle_t, void*) {}

void onPingEnd(esp_ping_handle_t handle, void*) {
  uint32_t sent = 0;
  esp_ping_get_profile(handle, ESP_PING_PROF_REQUEST, &sent, sizeof(sent));
  portENTER_CRITICAL(&gProbeLock);
  gProbe.sent = sent;
  gProbe.finished = true;
  portEXIT_CRITICAL(&gProbeLock);
}

uint8_t clampCount(uint32_t v) {
  return static_cast<uint8_t>(v > 255 ? 255 : v);
}

}  // namespace

LinkProbe::LinkProbe() : session_(nullptr), active_(false), target_(0), count_(0), startMs_(0) {}

LinkProbe::~LinkProbe() {
  stopSession();
}

bool LinkProbe::start(uint32_t targetIpv4, uint8_t count, uint32_t nowMs) {
  if (active_ || targetIpv4 == 0 || count == 0) {
    return false;
  }
  if (count > kMaxCount) {
    count = kMaxCount;
  }
  portENTER_CRITICAL(&gProbeLock);
  gProbe.finished = false;
  gProbe.sent = 0;
  gProbe.received = 0;
  gProbe.totalMs = 0;
  portEXIT_CRITICAL(&gProbeLock);

  esp_ping_config_t config = ESP_PING_DEFAULT_CONFIG();
  ip_addr_set_ip4_u32(&config.target_addr, targetIpv4);
  config.count = count;
  config.interval_ms = kIntervalMs;
  config.timeout_ms = kReplyTimeoutMs;
  config.task_stack_size = 3072;

  esp_ping_callbacks_t callbacks;
  memset(&callbacks, 0, sizeof(callbacks));
  callbacks.cb_args = nullptr;
  callbacks.on_ping_success = onPingSuccess;
  callbacks.on_ping_timeout = onPingTimeout;
  callbacks.on_ping_end = onPingEnd;

  esp_ping_handle_t handle = nullptr;
  if (esp_ping_new_session(&config, &callbacks, &handle) != ESP_OK) {
    return false;
  }
  if (esp_ping_start(handle) != ESP_OK) {
    esp_ping_delete_session(handle);
    return false;
  }
  session_ = handle;
  active_ = true;
  target_ = targetIpv4;
  count_ = count;
  startMs_ = nowMs;
  return true;
}

bool LinkProbe::running() const {
  return active_;
}

bool LinkProbe::takeResult(LinkProbeResult& out, uint32_t nowMs) {
  if (!active_) {
    return false;
  }
  portENTER_CRITICAL(&gProbeLock);
  const ProbeRecord r = gProbe;
  portEXIT_CRITICAL(&gProbeLock);

  // Every request is sent within count * interval and answered or timed out
  // one reply timeout later; a session that has not ended well after that is
  // abandoned.
  const uint32_t limitMs = count_ * kIntervalMs + kReplyTimeoutMs + 3000;
  const bool overdue = static_cast<uint32_t>(nowMs - startMs_) >= limitMs;
  if (!r.finished && !overdue) {
    return false;
  }
  stopSession();
  out.targetIpv4 = target_;
  out.sent = r.finished ? clampCount(r.sent) : count_;
  out.received = clampCount(r.received);
  out.averageMs = (r.received != 0) ? static_cast<uint16_t>(r.totalMs / r.received) : 0;
  if (out.received > out.sent) {
    out.received = out.sent;
  }
  return true;
}

void LinkProbe::stopSession() {
  if (session_ != nullptr) {
    esp_ping_handle_t handle = static_cast<esp_ping_handle_t>(session_);
    esp_ping_stop(handle);
    esp_ping_delete_session(handle);
    session_ = nullptr;
  }
  active_ = false;
}

}  // namespace visionx

#endif  // ARDUINO_ARCH_ESP32
