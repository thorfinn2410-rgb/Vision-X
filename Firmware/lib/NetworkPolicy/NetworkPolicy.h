#pragma once
// VisionX V1 - Module 17: NetworkPolicy.
//
// Decides which saved network to use and when: pure logic, no radio access.
// NetworkSupervisor feeds it the link state (from WiFiManager), scan results
// and link quality, and executes the single action update() returns
// (StartScan, Connect(slot), Stop).
//
//   NoNetworks  nothing saved: the radio is stopped.
//   Waiting     before the first scan, or backing off after every candidate
//               failed (5 s, 15 s, 30 s, 60 s, 120 s, then every 300 s).
//   Scanning    a scan is running.
//   Connecting  one candidate is being tried (at most kConnectTimeoutMs);
//               a failure moves on to the next candidate, then to Waiting.
//   Connected   associated with an IPv4 address.
//
// Stability rules:
// - A short drop is left to WiFiManager's own retry on the same network;
//   only after kLostGraceMs without the link is the area scanned again.
// - A working connection is never dropped for a slightly better one. A
//   background scan runs only when the mode asks for another network
//   (Manual / PhonePriority) or the current link is poor (RSSI below
//   kPoorRssi or smoothed packet loss of at least kPoorLossPercent), after
//   kMinDwellMs on the network. Its interval starts at kEvaluateIntervalMs
//   and doubles (up to kMaxEvaluateIntervalMs) each time it finds nothing
//   better, so a poor link that cannot be improved costs few scans.
// - In Automatic mode a switch needs a score margin of kSwitchScoreMargin
//   and at least kSwitchRssiMargin dB more signal, and no other automatic
//   switch for kSwitchCooldownMs (hysteresis against flapping between two
//   similar networks). Mode changes by the user are not delayed.
// - Gateway latency and loss are smoothed (each new probe counts 1/4), so
//   one bad probe cannot move the ranking much. Failed join attempts lower
//   a network's score and are forgotten after kFailureForgetMs.
// - Scans are at least kMinScanIntervalMs apart.
//
// What this measures: signal (RSSI), join history, and the round trip and
// loss to the local gateway. It does not measure internet throughput, so
// "best" means "most likely to give a stable local link", not "fastest".
//
// Pure C++11, no heap, no Serial output. Not thread-safe: one task.

#include <stddef.h>
#include <stdint.h>

#include "NetworkStore.h"

namespace visionx {

enum class NetworkMode : uint8_t {
  Automatic,      // best saved network by availability, history, signal and quality
  PhonePriority,  // a saved phone hotspot first, whenever one is visible
  Manual,         // only the one network the user selected
};
constexpr uint8_t kNetworkModeCount = 3;

// One visible access point (from a scan).
struct NetworkScanEntry {
  char ssid[33];
  int8_t rssi;  // dBm
  uint8_t channel;
  bool secured;  // false: an open network
};

// What NetworkSupervisor sees of the radio now.
enum class NetworkLinkObservation : uint8_t {
  Down,        // radio off, idle or scanning; no connection attempt running
  Connecting,  // a connection attempt (or WiFiManager's retry) is running
  Connected,   // associated with an IPv4 address
  Failed,      // the last start failed (WiFiManager state Failed)
};

enum class NetworkActionType : uint8_t { None, StartScan, Connect, Stop };

enum class NetworkEventType : uint8_t {
  None,
  Connected,      // eventSlot: the network now in use (also after a recovered drop)
  Disconnected,   // eventSlot: the network that was lost
  ConnectFailed,  // eventSlot: a candidate that could not be joined
};

struct NetworkAction {
  NetworkActionType type;
  uint8_t slot;  // Connect: the NetworkStore slot to join
  NetworkEventType event;
  uint8_t eventSlot;
};

enum class NetworkPolicyState : uint8_t { NoNetworks, Waiting, Scanning, Connecting, Connected };

struct NetworkQuality {
  bool known;
  uint16_t latencyMs;   // average round trip to the gateway
  uint8_t lossPercent;  // 0-100
};

// A ranked candidate from the last scan.
struct NetworkCandidate {
  uint8_t slot;
  int8_t rssi;
  int16_t score;
};

struct NetworkPolicyStatus {
  NetworkPolicyState state;
  NetworkMode mode;
  int8_t manualSlot;   // -1 when none
  int8_t currentSlot;  // network in use or being tried; -1 when none
  bool connected;
  uint32_t connectedSinceMs;  // valid while connected
  uint32_t reconnectCount;    // connections lost (saturating)
  uint32_t scanCount;         // scans started (saturating)
  uint32_t connectAttempts;   // Connect actions (saturating)
  uint32_t waitRemainingMs;   // Waiting: time until the next scan
  uint8_t candidateCount;     // candidates from the last scan
};

class NetworkPolicy {
 public:
  static constexpr size_t kMaxCandidates = 8;
  static constexpr uint32_t kConnectTimeoutMs = 20000;
  static constexpr uint32_t kScanTimeoutMs = 12000;
  static constexpr uint32_t kMinScanIntervalMs = 10000;
  static constexpr uint32_t kLostGraceMs = 20000;
  static constexpr uint32_t kEvaluateIntervalMs = 120000;
  static constexpr uint32_t kMaxEvaluateIntervalMs = 1800000;
  static constexpr uint32_t kSwitchCooldownMs = 600000;
  static constexpr uint32_t kFailureForgetMs = 1800000;
  static constexpr uint32_t kMinDwellMs = 60000;  // connected this long before a voluntary switch
  static constexpr int8_t kMinUsableRssi = -88;
  static constexpr int8_t kPoorRssi = -78;
  static constexpr int8_t kPhoneMinRssi = -80;
  static constexpr uint8_t kPoorLossPercent = 30;
  static constexpr int16_t kSwitchScoreMargin = 15;
  static constexpr int8_t kSwitchRssiMargin = 8;

  NetworkPolicy();

  NetworkPolicy(const NetworkPolicy&) = delete;
  NetworkPolicy& operator=(const NetworkPolicy&) = delete;

  // Manual needs a slot 0..kMaxNetworks-1 (whether it is saved is checked
  // at the next scan). Returns false and changes nothing otherwise. Any
  // change asks for a re-plan (a scan as soon as allowed).
  bool setMode(NetworkMode mode, int slot);
  NetworkMode mode() const;
  int manualSlot() const;

  // The user asked for a scan: re-plan as soon as allowed (also while
  // connected; a switch still follows the stability rules).
  void requestScan();

  // The radio was used for something else (the setup access point) and is
  // off now: forget the current connection and plan again at once. Mode,
  // history and counters are kept.
  void restart(uint32_t nowMs);

  // Results of the scan the last StartScan action started.
  void onScanResults(const NetworkStore& store, const NetworkScanEntry* entries, size_t count);
  void onScanFailed();

  // A new gateway probe of the network currently in use (smoothed in).
  void onQuality(const NetworkQuality& quality);
  // The smoothed quality recorded for a slot (known = false if none).
  NetworkQuality quality(uint8_t slot) const;

  // One step. currentRssi is used only while connected.
  NetworkAction update(const NetworkStore& store, NetworkLinkObservation link, int8_t currentRssi,
                       uint32_t nowMs);

  NetworkPolicyStatus status(uint32_t nowMs) const;
  size_t candidates(NetworkCandidate* out, size_t capacity) const;

  // Candidate ranking (also used by tests): every saved network present in
  // `entries` that the mode allows, strongest duplicate only, best first.
  // Open/secured must match what was saved (a saved secured network is never
  // joined as an open one). failures and quality may be null.
  static size_t rank(const NetworkStore& store, NetworkMode mode, int manualSlot,
                     const NetworkScanEntry* entries, size_t count, const uint8_t* failures,
                     const NetworkQuality* quality, NetworkCandidate* out, size_t capacity);

 private:
  NetworkAction beginScan(uint32_t nowMs, NetworkAction action);
  NetworkAction connectNext(uint32_t nowMs, NetworkAction action);
  NetworkAction enterWaiting(uint32_t nowMs, NetworkAction action);
  bool wantsEvaluation(const NetworkStore& store, int8_t currentRssi) const;
  bool shouldSwitch(const NetworkStore& store, int8_t currentRssi, const NetworkCandidate& best,
                    const NetworkCandidate* current, uint32_t nowMs) const;

  NetworkPolicyState state_;
  NetworkMode mode_;
  int8_t manualSlot_;
  int8_t currentSlot_;
  uint32_t knownRevision_;
  bool revisionKnown_;
  bool replanRequested_;

  bool scanInFlight_;
  bool scanResultsReady_;
  bool evaluating_;  // the running scan is a background evaluation while connected
  uint32_t scanStartMs_;
  bool scannedOnce_;
  uint32_t lastScanMs_;

  NetworkCandidate candidates_[kMaxCandidates];
  uint8_t candidateCount_;
  uint8_t nextCandidate_;
  uint32_t connectStartMs_;

  uint32_t connectedSinceMs_;
  bool lostValid_;
  uint32_t lostSinceMs_;
  uint32_t lastEvaluateMs_;
  uint32_t evaluateIntervalMs_;  // current background evaluation interval
  bool evaluatingPeriodic_;      // the running evaluation was not requested by the user
  bool switching_;               // the running Connect is a voluntary switch
  bool hasSwitched_;
  uint32_t lastSwitchMs_;

  uint32_t waitUntilMs_;
  uint8_t backoffIndex_;

  uint8_t failures_[NetworkStore::kMaxNetworks];  // failed attempts since the last success
  uint32_t lastFailureMs_[NetworkStore::kMaxNetworks];
  NetworkQuality quality_[NetworkStore::kMaxNetworks];

  uint32_t reconnectCount_;
  uint32_t scanCount_;
  uint32_t connectAttempts_;
};

}  // namespace visionx
