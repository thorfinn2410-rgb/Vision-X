// VisionX V1 - mDNS start and retry. See MdnsStarter.h.
#include "MdnsStarter.h"

namespace visionx {

MdnsStarter::MdnsStarter()
    : started_(false),
      wasConnected_(false),
      lastAttemptMs_(0),
      waitMs_(0),
      backoffMs_(kFirstRetryMs),
      failures_(0) {}

void MdnsStarter::poll(uint32_t nowMs, bool connected, IMdnsSteps& steps) {
  if (started_) {
    return;
  }
  if (!connected) {
    wasConnected_ = false;
    return;
  }
  if (!wasConnected_) {
    wasConnected_ = true;  // a new connection: try now, with a fresh backoff
    waitMs_ = 0;
    backoffMs_ = kFirstRetryMs;
  } else if (static_cast<uint32_t>(nowMs - lastAttemptMs_) < waitMs_) {
    return;
  }
  lastAttemptMs_ = nowMs;
  if (steps.init()) {
    if (steps.configure()) {
      started_ = true;
      return;
    }
    steps.release();  // the next attempt starts from a fresh init
  }
  ++failures_;
  waitMs_ = backoffMs_;
  backoffMs_ = backoffMs_ >= kMaxRetryMs / 2 ? kMaxRetryMs : backoffMs_ * 2;
}

}  // namespace visionx
