#pragma once
// VisionX V1 - Module 18: LinkProbe.
//
// A small ICMP echo ("ping") probe through ESP-IDF's ping session API, used by
// NetworkSupervisor to measure the gateway's round-trip time and packet loss,
// and, only when asked, internet reachability. One probe at a time; a few
// 64-byte packets per probe, so the data cost on a phone hotspot is
// negligible. ICMP can be blocked by a network, so "no reply" means "not
// reachable by ping", not proof that nothing else works.
//
// The ping session runs in its own ESP-IDF task; its callbacks only update a
// spinlock-protected record that takeResult() reads. Call the public methods
// from one task (the main loop). The definitions (LinkProbe.cpp) are built
// for the ESP32 target only.

#include <stdint.h>

namespace visionx {

struct LinkProbeResult {
  uint32_t targetIpv4;  // lwIP byte order
  uint8_t sent;
  uint8_t received;
  uint16_t averageMs;   // average round trip of the replies; 0 when none
};

class LinkProbe {
 public:
  static constexpr uint8_t kMaxCount = 10;
  static constexpr uint32_t kIntervalMs = 200;
  static constexpr uint32_t kReplyTimeoutMs = 1000;

  LinkProbe();
  ~LinkProbe();  // stops and deletes a running session

  LinkProbe(const LinkProbe&) = delete;
  LinkProbe& operator=(const LinkProbe&) = delete;

  // Starts `count` (1-kMaxCount) echo requests to targetIpv4 (lwIP byte
  // order, non-zero). False if a probe is running or the session could not
  // be created.
  bool start(uint32_t targetIpv4, uint8_t count, uint32_t nowMs);
  bool running() const;

  // True once per probe, when it has finished (or was abandoned because the
  // session never reported its end; then every request counts as lost).
  bool takeResult(LinkProbeResult& out, uint32_t nowMs);

 private:
  void stopSession();

  void* session_;  // esp_ping_handle_t
  bool active_;
  uint32_t target_;
  uint8_t count_;
  uint32_t startMs_;
};

}  // namespace visionx
