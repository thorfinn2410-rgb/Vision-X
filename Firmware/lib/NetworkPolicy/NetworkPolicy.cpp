// VisionX V1 - Module 17: NetworkPolicy. Pure C++11, no radio access.
#include "NetworkPolicy.h"
#include "Util.h"

#include <string.h>

namespace visionx {

constexpr size_t NetworkPolicy::kMaxCandidates;
constexpr uint32_t NetworkPolicy::kConnectTimeoutMs;
constexpr uint32_t NetworkPolicy::kScanTimeoutMs;
constexpr uint32_t NetworkPolicy::kMinScanIntervalMs;
constexpr uint32_t NetworkPolicy::kLostGraceMs;
constexpr uint32_t NetworkPolicy::kEvaluateIntervalMs;
constexpr uint32_t NetworkPolicy::kMaxEvaluateIntervalMs;
constexpr uint32_t NetworkPolicy::kSwitchCooldownMs;
constexpr uint32_t NetworkPolicy::kFailureForgetMs;
constexpr uint32_t NetworkPolicy::kMinDwellMs;
constexpr int8_t NetworkPolicy::kMinUsableRssi;
constexpr int8_t NetworkPolicy::kPoorRssi;
constexpr int8_t NetworkPolicy::kPhoneMinRssi;
constexpr uint8_t NetworkPolicy::kPoorLossPercent;
constexpr int16_t NetworkPolicy::kSwitchScoreMargin;
constexpr int8_t NetworkPolicy::kSwitchRssiMargin;

namespace {

const uint32_t kBackoffMs[] = {5000, 15000, 30000, 60000, 120000, 300000};
const uint8_t kBackoffSteps = sizeof(kBackoffMs) / sizeof(kBackoffMs[0]);

uint32_t since(uint32_t from, uint32_t now) {
  return static_cast<uint32_t>(now - from);
}

NetworkAction noAction() {
  NetworkAction a;
  a.type = NetworkActionType::None;
  a.slot = 0;
  a.event = NetworkEventType::None;
  a.eventSlot = 0;
  return a;
}

bool slotSaved(const NetworkStore& store, int slot) {
  SavedNetwork n;
  return slot >= 0 && store.get(static_cast<uint8_t>(slot), n);
}

int16_t candidateScore(const SavedNetwork& saved, int8_t rssi, NetworkMode mode, int recentSlot,
                       const uint8_t* failures, const NetworkQuality* quality) {
  int score = static_cast<int>(rssi) + 100;  // -100 dBm -> 0, -30 dBm -> 70
  if (score < 0) {
    score = 0;
  }
  if (mode == NetworkMode::PhonePriority && saved.phoneHotspot) {
    score += 100;
  }
  if (static_cast<int>(saved.slot) == recentSlot) {
    score += 10;  // most recently successful network
  }
  score += (saved.successes < 10) ? saved.successes : 10;
  if (failures != nullptr) {
    const uint8_t f = failures[saved.slot];
    score -= 15 * ((f < 3) ? f : 3);
  }
  if (quality != nullptr && quality[saved.slot].known) {
    score -= quality[saved.slot].lossPercent / 2;
    if (quality[saved.slot].latencyMs > 400) {
      score -= 10;
    } else if (quality[saved.slot].latencyMs > 150) {
      score -= 5;
    }
  }
  return static_cast<int16_t>(score);
}

// Keeps out[0..n) sorted by score (best first), one entry per slot.
void insertCandidate(NetworkCandidate* out, size_t capacity, size_t& n,
                     const NetworkCandidate& c) {
  for (size_t i = 0; i < n; ++i) {
    if (out[i].slot == c.slot) {
      if (out[i].score >= c.score) {
        return;  // the stronger duplicate is already listed
      }
      for (size_t j = i; j + 1 < n; ++j) {
        out[j] = out[j + 1];
      }
      --n;
      break;
    }
  }
  size_t pos = n;
  while (pos > 0 && out[pos - 1].score < c.score) {
    --pos;
  }
  if (pos >= capacity) {
    return;
  }
  const size_t last = (n < capacity) ? n : capacity - 1;
  for (size_t i = last; i > pos; --i) {
    out[i] = out[i - 1];
  }
  out[pos] = c;
  if (n < capacity) {
    ++n;
  }
}

}  // namespace

NetworkPolicy::NetworkPolicy()
    : state_(NetworkPolicyState::NoNetworks),
      mode_(NetworkMode::Automatic),
      manualSlot_(-1),
      currentSlot_(-1),
      knownRevision_(0),
      revisionKnown_(false),
      replanRequested_(false),
      scanInFlight_(false),
      scanResultsReady_(false),
      evaluating_(false),
      scanStartMs_(0),
      scannedOnce_(false),
      lastScanMs_(0),
      candidateCount_(0),
      nextCandidate_(0),
      connectStartMs_(0),
      connectedSinceMs_(0),
      lostValid_(false),
      lostSinceMs_(0),
      lastEvaluateMs_(0),
      evaluateIntervalMs_(kEvaluateIntervalMs),
      evaluatingPeriodic_(false),
      switching_(false),
      hasSwitched_(false),
      lastSwitchMs_(0),
      waitUntilMs_(0),
      backoffIndex_(0),
      reconnectCount_(0),
      scanCount_(0),
      connectAttempts_(0) {
  memset(candidates_, 0, sizeof(candidates_));
  memset(failures_, 0, sizeof(failures_));
  memset(lastFailureMs_, 0, sizeof(lastFailureMs_));
  memset(quality_, 0, sizeof(quality_));
}

bool NetworkPolicy::setMode(NetworkMode mode, int slot) {
  if (static_cast<uint8_t>(mode) >= kNetworkModeCount) {
    return false;
  }
  if (mode == NetworkMode::Manual &&
      (slot < 0 || slot >= static_cast<int>(NetworkStore::kMaxNetworks))) {
    return false;
  }
  mode_ = mode;
  manualSlot_ = (mode == NetworkMode::Manual) ? static_cast<int8_t>(slot) : -1;
  replanRequested_ = true;
  evaluateIntervalMs_ = kEvaluateIntervalMs;
  return true;
}

NetworkMode NetworkPolicy::mode() const {
  return mode_;
}

int NetworkPolicy::manualSlot() const {
  return manualSlot_;
}

void NetworkPolicy::requestScan() {
  replanRequested_ = true;
}

void NetworkPolicy::restart(uint32_t nowMs) {
  state_ = NetworkPolicyState::Waiting;
  waitUntilMs_ = nowMs;
  currentSlot_ = -1;
  lostValid_ = false;
  scanInFlight_ = false;
  scanResultsReady_ = false;
  evaluating_ = false;
  switching_ = false;
  replanRequested_ = true;
  backoffIndex_ = 0;
}

void NetworkPolicy::onScanResults(const NetworkStore& store, const NetworkScanEntry* entries,
                                  size_t count) {
  if (!scanInFlight_) {
    return;  // not a scan this policy asked for
  }
  scanInFlight_ = false;
  candidateCount_ = static_cast<uint8_t>(rank(store, mode_, manualSlot_, entries, count, failures_,
                                              quality_, candidates_, kMaxCandidates));
  scanResultsReady_ = true;
}

void NetworkPolicy::onScanFailed() {
  if (!scanInFlight_) {
    return;
  }
  scanInFlight_ = false;
  candidateCount_ = 0;
  scanResultsReady_ = true;
}

void NetworkPolicy::onQuality(const NetworkQuality& quality) {
  if (state_ != NetworkPolicyState::Connected || currentSlot_ < 0 || !quality.known) {
    return;
  }
  NetworkQuality& q = quality_[currentSlot_];
  if (!q.known) {
    q = quality;
    return;
  }
  // Exponential smoothing: the new probe counts 1/4.
  q.latencyMs = static_cast<uint16_t>((3u * q.latencyMs + quality.latencyMs + 2u) / 4u);
  q.lossPercent = static_cast<uint8_t>((3u * q.lossPercent + quality.lossPercent + 2u) / 4u);
}

NetworkQuality NetworkPolicy::quality(uint8_t slot) const {
  if (slot < NetworkStore::kMaxNetworks) {
    return quality_[slot];
  }
  NetworkQuality none;
  none.known = false;
  none.latencyMs = 0;
  none.lossPercent = 0;
  return none;
}

size_t NetworkPolicy::rank(const NetworkStore& store, NetworkMode mode, int manualSlot,
                           const NetworkScanEntry* entries, size_t count, const uint8_t* failures,
                           const NetworkQuality* quality, NetworkCandidate* out,
                           size_t capacity) {
  if (entries == nullptr || out == nullptr || capacity == 0) {
    return 0;
  }
  const int recent = store.mostRecentSuccess();
  size_t n = 0;
  for (size_t i = 0; i < count; ++i) {
    const NetworkScanEntry& e = entries[i];
    char ssid[sizeof(e.ssid)];
    memcpy(ssid, e.ssid, sizeof(ssid));
    ssid[sizeof(ssid) - 1] = '\0';
    const int slot = store.findSsid(ssid);
    if (slot < 0) {
      continue;  // never join a network without saved credentials
    }
    if (mode == NetworkMode::Manual && slot != manualSlot) {
      continue;
    }
    if (e.rssi < kMinUsableRssi) {
      continue;
    }
    SavedNetwork saved;
    if (!store.get(static_cast<uint8_t>(slot), saved)) {
      continue;
    }
    if (saved.open == e.secured) {
      continue;  // saved open but the AP is secured, or saved secured but the AP is open
    }
    NetworkCandidate c;
    c.slot = static_cast<uint8_t>(slot);
    c.rssi = e.rssi;
    c.score = candidateScore(saved, e.rssi, mode, recent, failures, quality);
    insertCandidate(out, capacity, n, c);
  }
  return n;
}

NetworkAction NetworkPolicy::update(const NetworkStore& store, NetworkLinkObservation link,
                                    int8_t currentRssi, uint32_t nowMs) {
  NetworkAction a = noAction();

  const uint32_t revision = store.revision();
  if (!revisionKnown_ || revision != knownRevision_) {
    if (revisionKnown_) {
      replanRequested_ = true;  // networks or flags changed
    }
    knownRevision_ = revision;
    revisionKnown_ = true;
  }

  // Old join failures stop counting against a network.
  for (size_t i = 0; i < NetworkStore::kMaxNetworks; ++i) {
    if (failures_[i] != 0 && since(lastFailureMs_[i], nowMs) >= kFailureForgetMs) {
      failures_[i] = 0;
    }
  }

  if (store.count() == 0) {
    if (state_ != NetworkPolicyState::NoNetworks) {
      if (state_ == NetworkPolicyState::Connected && currentSlot_ >= 0) {
        a.event = NetworkEventType::Disconnected;
        a.eventSlot = static_cast<uint8_t>(currentSlot_);
      }
      state_ = NetworkPolicyState::NoNetworks;
      scanInFlight_ = false;
      scanResultsReady_ = false;
      evaluating_ = false;
      candidateCount_ = 0;
      currentSlot_ = -1;
      lostValid_ = false;
      replanRequested_ = false;  // the removal itself is no reason to scan
    }
    // Nothing to join, but a user may scan to find a network to save.
    if (scanInFlight_) {
      if (since(scanStartMs_, nowMs) >= kScanTimeoutMs) {
        scanInFlight_ = false;
        a.type = NetworkActionType::Stop;
      }
      return a;
    }
    if (scanResultsReady_) {
      scanResultsReady_ = false;
      candidateCount_ = 0;
      a.type = NetworkActionType::Stop;  // radio off again after the scan
      return a;
    }
    if (replanRequested_ && (!scannedOnce_ || since(lastScanMs_, nowMs) >= kMinScanIntervalMs)) {
      replanRequested_ = false;
      scanInFlight_ = true;
      scanStartMs_ = nowMs;
      lastScanMs_ = nowMs;
      scannedOnce_ = true;
      saturatingIncrement(scanCount_);
      a.type = NetworkActionType::StartScan;
      return a;
    }
    if (link == NetworkLinkObservation::Connecting || link == NetworkLinkObservation::Connected) {
      a.type = NetworkActionType::Stop;
    }
    return a;
  }

  switch (state_) {
    case NetworkPolicyState::NoNetworks:
      backoffIndex_ = 0;
      return beginScan(nowMs, a);

    case NetworkPolicyState::Waiting:
      if (replanRequested_ || timeReached(nowMs, waitUntilMs_)) {
        return beginScan(nowMs, a);
      }
      return a;

    case NetworkPolicyState::Scanning:
      if (scanResultsReady_) {
        scanResultsReady_ = false;
        nextCandidate_ = 0;
        return connectNext(nowMs, a);  // Waiting when there is no candidate
      }
      if (scanInFlight_ && since(scanStartMs_, nowMs) >= kScanTimeoutMs) {
        scanInFlight_ = false;
        return enterWaiting(nowMs, a);
      }
      return a;

    case NetworkPolicyState::Connecting: {
      const uint8_t slot = static_cast<uint8_t>(currentSlot_);
      if (link == NetworkLinkObservation::Connected && slotSaved(store, currentSlot_)) {
        state_ = NetworkPolicyState::Connected;
        connectedSinceMs_ = nowMs;
        lostValid_ = false;
        lastEvaluateMs_ = nowMs;
        evaluateIntervalMs_ = kEvaluateIntervalMs;
        if (switching_) {
          hasSwitched_ = true;  // starts the cooldown against switching again
          lastSwitchMs_ = nowMs;
        }
        switching_ = false;
        backoffIndex_ = 0;
        failures_[slot] = 0;
        a.event = NetworkEventType::Connected;
        a.eventSlot = slot;
        return a;
      }
      if (link == NetworkLinkObservation::Failed || !slotSaved(store, currentSlot_) ||
          since(connectStartMs_, nowMs) >= kConnectTimeoutMs) {
        if (failures_[slot] != UINT8_MAX) {
          ++failures_[slot];
        }
        lastFailureMs_[slot] = nowMs;
        a.event = NetworkEventType::ConnectFailed;
        a.eventSlot = slot;
        return connectNext(nowMs, a);
      }
      return a;
    }

    case NetworkPolicyState::Connected:
      break;
  }

  // ---- Connected ----
  const uint8_t slot = static_cast<uint8_t>(currentSlot_);
  if (!slotSaved(store, currentSlot_)) {
    // The network in use was removed: leave it and plan again.
    a.event = NetworkEventType::Disconnected;
    a.eventSlot = slot;
    a.type = NetworkActionType::Stop;
    currentSlot_ = -1;
    lostValid_ = false;
    evaluating_ = false;
    scanInFlight_ = false;
    scanResultsReady_ = false;
    state_ = NetworkPolicyState::Waiting;
    waitUntilMs_ = nowMs;
    replanRequested_ = true;
    return a;
  }

  if (link != NetworkLinkObservation::Connected) {
    if (!lostValid_) {
      lostValid_ = true;
      lostSinceMs_ = nowMs;
      saturatingIncrement(reconnectCount_);
      a.event = NetworkEventType::Disconnected;
      a.eventSlot = slot;
      return a;
    }
    if (since(lostSinceMs_, nowMs) >= kLostGraceMs) {
      // WiFiManager's own retries did not bring it back: look around again.
      quality_[slot].known = false;
      lostValid_ = false;
      evaluating_ = false;
      scanInFlight_ = false;
      scanResultsReady_ = false;
      return beginScan(nowMs, a);
    }
    return a;
  }

  if (lostValid_) {
    lostValid_ = false;  // WiFiManager reconnected to the same network
    connectedSinceMs_ = nowMs;
    a.event = NetworkEventType::Connected;
    a.eventSlot = slot;
    return a;
  }

  if (scanResultsReady_) {
    scanResultsReady_ = false;
    if (evaluating_) {
      evaluating_ = false;
      if (candidateCount_ > 0) {
        const NetworkCandidate* current = nullptr;
        for (uint8_t i = 0; i < candidateCount_; ++i) {
          if (candidates_[i].slot == slot) {
            current = &candidates_[i];
            break;
          }
        }
        if (shouldSwitch(store, currentRssi, candidates_[0], current, nowMs)) {
          nextCandidate_ = 0;
          switching_ = true;
          return connectNext(nowMs, a);
        }
      }
      if (evaluatingPeriodic_) {
        // Nothing clearly better: look less often.
        evaluateIntervalMs_ = (evaluateIntervalMs_ >= kMaxEvaluateIntervalMs / 2)
                                  ? kMaxEvaluateIntervalMs
                                  : evaluateIntervalMs_ * 2;
      }
    }
    return a;
  }

  if (scanInFlight_) {
    if (since(scanStartMs_, nowMs) >= kScanTimeoutMs) {
      scanInFlight_ = false;
      evaluating_ = false;
    }
    return a;
  }

  const bool requested = replanRequested_;
  const bool periodic = since(lastEvaluateMs_, nowMs) >= evaluateIntervalMs_ &&
                        since(connectedSinceMs_, nowMs) >= kMinDwellMs &&
                        wantsEvaluation(store, currentRssi);
  if ((requested || periodic) &&
      (!scannedOnce_ || since(lastScanMs_, nowMs) >= kMinScanIntervalMs)) {
    replanRequested_ = false;
    lastEvaluateMs_ = nowMs;
    evaluating_ = true;
    evaluatingPeriodic_ = !requested;
    scanInFlight_ = true;
    scanResultsReady_ = false;
    scanStartMs_ = nowMs;
    lastScanMs_ = nowMs;
    scannedOnce_ = true;
    saturatingIncrement(scanCount_);
    a.type = NetworkActionType::StartScan;  // background scan; the connection stays up
  }
  return a;
}

NetworkPolicyStatus NetworkPolicy::status(uint32_t nowMs) const {
  NetworkPolicyStatus s;
  s.state = state_;
  s.mode = mode_;
  s.manualSlot = manualSlot_;
  s.currentSlot = currentSlot_;
  s.connected = state_ == NetworkPolicyState::Connected && !lostValid_;
  s.connectedSinceMs = s.connected ? connectedSinceMs_ : 0;
  s.reconnectCount = reconnectCount_;
  s.scanCount = scanCount_;
  s.connectAttempts = connectAttempts_;
  s.waitRemainingMs = (state_ == NetworkPolicyState::Waiting && !timeReached(nowMs, waitUntilMs_))
                          ? static_cast<uint32_t>(waitUntilMs_ - nowMs)
                          : 0;
  s.candidateCount = candidateCount_;
  return s;
}

size_t NetworkPolicy::candidates(NetworkCandidate* out, size_t capacity) const {
  size_t n = 0;
  while (out != nullptr && n < capacity && n < candidateCount_) {
    out[n] = candidates_[n];
    ++n;
  }
  return n;
}

NetworkAction NetworkPolicy::beginScan(uint32_t nowMs, NetworkAction a) {
  if (scannedOnce_ && since(lastScanMs_, nowMs) < kMinScanIntervalMs) {
    state_ = NetworkPolicyState::Waiting;  // too soon: wait for the minimum interval
    waitUntilMs_ = lastScanMs_ + kMinScanIntervalMs;
    currentSlot_ = -1;
    return a;
  }
  state_ = NetworkPolicyState::Scanning;
  replanRequested_ = false;
  switching_ = false;
  scanInFlight_ = true;
  scanResultsReady_ = false;
  evaluating_ = false;
  scanStartMs_ = nowMs;
  lastScanMs_ = nowMs;
  scannedOnce_ = true;
  currentSlot_ = -1;
  saturatingIncrement(scanCount_);
  a.type = NetworkActionType::StartScan;
  return a;
}

NetworkAction NetworkPolicy::connectNext(uint32_t nowMs, NetworkAction a) {
  if (nextCandidate_ < candidateCount_) {
    const NetworkCandidate c = candidates_[nextCandidate_];
    ++nextCandidate_;
    state_ = NetworkPolicyState::Connecting;
    currentSlot_ = static_cast<int8_t>(c.slot);
    connectStartMs_ = nowMs;
    lostValid_ = false;
    saturatingIncrement(connectAttempts_);
    a.type = NetworkActionType::Connect;
    a.slot = c.slot;
    return a;
  }
  return enterWaiting(nowMs, a);
}

NetworkAction NetworkPolicy::enterWaiting(uint32_t nowMs, NetworkAction a) {
  state_ = NetworkPolicyState::Waiting;
  currentSlot_ = -1;
  waitUntilMs_ = nowMs + kBackoffMs[backoffIndex_];
  if (backoffIndex_ + 1 < kBackoffSteps) {
    ++backoffIndex_;
  }
  a.type = NetworkActionType::Stop;  // radio off until the next scan
  return a;
}

bool NetworkPolicy::wantsEvaluation(const NetworkStore& store, int8_t currentRssi) const {
  const bool poor = currentRssi < kPoorRssi ||
                    (currentSlot_ >= 0 && quality_[currentSlot_].known &&
                     quality_[currentSlot_].lossPercent >= kPoorLossPercent);
  switch (mode_) {
    case NetworkMode::Manual:
      return currentSlot_ != manualSlot_;
    case NetworkMode::PhonePriority:
      return currentSlot_ < 0 || !store.isPhoneHotspot(static_cast<uint8_t>(currentSlot_)) || poor;
    case NetworkMode::Automatic:
      break;
  }
  return poor;
}

bool NetworkPolicy::shouldSwitch(const NetworkStore& store, int8_t currentRssi,
                                 const NetworkCandidate& best, const NetworkCandidate* current,
                                 uint32_t nowMs) const {
  if (currentSlot_ < 0 || best.slot == static_cast<uint8_t>(currentSlot_)) {
    return false;
  }
  if (mode_ == NetworkMode::Manual) {
    return best.slot == static_cast<uint8_t>(manualSlot_);
  }
  if (mode_ == NetworkMode::PhonePriority && store.isPhoneHotspot(best.slot) &&
      !store.isPhoneHotspot(static_cast<uint8_t>(currentSlot_)) && best.rssi >= kPhoneMinRssi) {
    return true;
  }
  // Automatic rule (also PhonePriority without a better phone): only away
  // from a poor link, and only to a clearly better one.
  const bool poor = currentRssi < kPoorRssi || (quality_[currentSlot_].known &&
                                                quality_[currentSlot_].lossPercent >= kPoorLossPercent);
  if (!poor) {
    return false;
  }
  if (hasSwitched_ && since(lastSwitchMs_, nowMs) < kSwitchCooldownMs) {
    return false;  // switched automatically not long ago: stay put for now
  }
  const int currentScore = (current != nullptr) ? current->score : static_cast<int>(currentRssi) + 100;
  return best.score >= currentScore + kSwitchScoreMargin &&
         static_cast<int>(best.rssi) >= static_cast<int>(currentRssi) + kSwitchRssiMargin;
}

}  // namespace visionx
