#pragma once
// VisionX V1 - mDNS start and retry (pure C++11).
//
// mDNS (visionx.local, _http._tcp) is started once, while Wi-Fi is
// connected. A failed attempt is retried from the main loop, without
// waiting there: 2 s after the failure, then 4, 8, ... up to 60 s between
// attempts, for as long as the connection lasts. A new connection tries at
// once. An attempt initializes the responder only when none exists: a
// responder whose setup failed half-way is released before the next try, and
// one that was set up completely is never initialized again (it follows
// later IP changes and reconnections on its own).

#include <stdint.h>

namespace visionx {

class IMdnsSteps {
 public:
  virtual ~IMdnsSteps() {}
  virtual bool init() = 0;       // create the responder
  virtual bool configure() = 0;  // hostname, instance name, HTTP service
  virtual void release() = 0;    // free a responder (after a failed configure)
};

class MdnsStarter {
 public:
  static constexpr uint32_t kFirstRetryMs = 2000;
  static constexpr uint32_t kMaxRetryMs = 60000;

  MdnsStarter();

  // Main loop. Makes at most one attempt per call, only when connected, not
  // started and the retry time has come.
  void poll(uint32_t nowMs, bool connected, IMdnsSteps& steps);

  bool started() const { return started_; }
  uint32_t failures() const { return failures_; }  // failed attempts since boot
  uint32_t retryDelayMs() const { return waitMs_; }  // before the next attempt

 private:
  bool started_;
  bool wasConnected_;
  uint32_t lastAttemptMs_;
  uint32_t waitMs_;     // since lastAttemptMs_
  uint32_t backoffMs_;  // the wait after the next failure
  uint32_t failures_;
};

}  // namespace visionx
