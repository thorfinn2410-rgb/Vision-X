#pragma once
// VisionX V1 - Module 18: NetworkSupervisor.
//
// Runs the multi-network Wi-Fi behaviour: executes NetworkPolicy's decisions
// with WiFiManager (scan, join a saved network, stop), takes passphrases from
// NetworkStore only to hand them to the radio, measures link quality with
// LinkProbe (gateway ping every kQualityIntervalMs; internet ping only on
// request), records successful connections, and starts mDNS
// (config::kMdnsHostname + ".local", HTTP service on config::kHttpPort) after
// the first connection.
//
// It owns no radio code itself (WiFiManager does) and makes no decisions
// itself (NetworkPolicy does). Four conditions are kept apart:
//   Wi-Fi connected    status().connected (associated with an IPv4 address)
//   gateway reachable  status().qualityKnown / lossPercent
//   internet reachable status().internet, only after requestInternetCheck()
//   laptop / AI        not known here: HttpApi reports dashboard clients;
//                      only the dashboard can reach the AI backend.
//
// Never blocks, except inside WiFiManager calls that restart the driver
// (beginStation / startScan from Stopped), which take a few hundred
// milliseconds. Not thread-safe: one task (the main loop).

#include <stddef.h>
#include <stdint.h>

#include "LinkProbe.h"
#include "MdnsStarter.h"
#include "NetworkPolicy.h"
#include "NetworkStore.h"
#include "WiFiManager.h"

namespace visionx {

enum class InternetState : uint8_t { Unknown, Testing, Reachable, Unreachable };

// Website provisioning through a temporary WPA2 access point.
enum class SetupPhase : uint8_t {
  Off,
  Scanning,  // the station scans once so the setup page can list networks
  Starting,  // access point configured and started; not reported active yet
  Active,    // access point up; the setup page is served on 192.168.4.1
  Failed,    // the access point could not start (setup ends shortly)
};

struct SetupInfo {
  SetupPhase phase;
  bool automatic;           // started by the device (no network saved, or recovery)
  char ssid[33];            // "VisionX-Setup-XXXX"
  char passphrase[16];      // "XXXX-XXXX-XXXX": for the OLED and USB console only
  uint32_t remainingMs;     // until the setup network closes on its own; 0 = no limit
};

struct NetworkStatus {
  bool storeLoaded;
  uint8_t savedCount;
  NetworkMode mode;
  int8_t manualSlot;
  NetworkPolicyState policyState;
  WiFiState wifiState;
  WiFiError lastWifiError;
  bool connected;               // Wi-Fi associated with an IPv4 address
  int8_t currentSlot;           // network in use or being tried; -1 when none
  char ssid[33];                // "" when none; never a passphrase
  char ipv4[16];                // "" unless connected
  int8_t rssiDbm;               // 0 unless connected
  uint8_t channel;              // 0 unless connected
  uint32_t connectedForMs;      // 0 unless connected
  uint32_t reconnectCount;      // connections lost since boot
  uint32_t scanCount;
  uint32_t waitRemainingMs;     // backing off: time until the next scan
  bool qualityKnown;            // a gateway probe finished on the current connection
  uint16_t latencyMs;
  uint8_t lossPercent;
  uint32_t qualityAgeMs;
  InternetState internet;
  uint32_t internetAgeMs;       // since the last finished internet test; 0 if none
  bool mdnsActive;
  bool timeSyncStarted;         // SNTP started (once, at the first station connection)
  SetupPhase setupPhase;        // website provisioning (setup access point)
  char setupSsid[33];           // "" unless the setup network is up (never the passphrase)
};

struct NetworkEvent {
  NetworkEventType type;
  uint8_t slot;
  char ssid[33];
  bool setupChanged;  // the setup access point came up or went down
};

class NetworkSupervisor {
 public:
  static constexpr uint32_t kStatusRefreshMs = 1000;
  static constexpr uint32_t kQualityIntervalMs = 30000;
  static constexpr uint32_t kFirstQualityDelayMs = 3000;
  static constexpr uint8_t kGatewayPings = 4;
  static constexpr uint8_t kInternetPings = 3;
  static constexpr size_t kMaxScanEntries = WiFiManager::kMaxScanResults;
  static constexpr uint32_t kSetupAutoStartMs = 10000;       // no network saved: after boot
  static constexpr uint32_t kRecoverySetupAfterMs = 300000;  // saved networks unreachable this long
  static constexpr uint32_t kRecoverySetupWindowMs = 300000; // automatic setup network lifetime
  static constexpr uint32_t kSetupIdleTimeoutMs = 900000;    // requested setup without activity
  static constexpr uint32_t kSetupFailedHoldMs = 10000;

  NetworkSupervisor(WiFiManager& wifi, NetworkStore& store, LinkProbe& probe);

  NetworkSupervisor(const NetworkSupervisor&) = delete;
  NetworkSupervisor& operator=(const NetworkSupervisor&) = delete;

  // Loads the saved networks. The radio starts with the first update().
  NetworkStoreResult begin();

  // Call every loop. Returns what happened to the connection in this call.
  NetworkEvent update(uint32_t nowMs);

  NetworkStatus status(uint32_t nowMs) const;

  bool setMode(NetworkMode mode, int slot);
  void requestScan();
  // False (nothing requested) when not connected or a test is running.
  bool requestInternetCheck();

  // The last scan's visible networks (saved or not), strongest first.
  size_t lastScan(NetworkScanEntry* out, size_t capacity) const;
  uint32_t lastScanId() const;  // increments whenever new results are stored
  // Per saved network: smoothed gateway quality, and the score from the last
  // scan ranking (false when the network was not a candidate).
  NetworkQuality quality(uint8_t slot) const;
  bool lastScore(uint8_t slot, int16_t& score) const;

  NetworkStore& store();
  const NetworkStore& store() const;

  // ---- Website provisioning ----
  // Starts the setup access point: one scan (for the page's network list),
  // then a WPA2 AP named "VisionX-Setup-XXXX" (last MAC bytes) with a new
  // random passphrase. Station mode stops meanwhile; local capture and
  // storage keep working. False if setup is already running.
  bool startSetup(bool automatic, uint32_t nowMs);
  // Ends setup and returns to station mode (plans a connection at once).
  void stopSetup(uint32_t nowMs);
  // Scans again (the access point is off for a few seconds, then returns
  // with the same name and passphrase).
  void requestSetupRescan();
  void noteSetupActivity(uint32_t nowMs);
  SetupInfo setupInfo(uint32_t nowMs) const;

 private:
  enum class ProbeKind : uint8_t { None, Gateway, Internet };

  void refreshWifiStatus(uint32_t nowMs, bool force);
  void startMdns(uint32_t nowMs);  // MdnsStarter: at most one attempt per update
  void startTimeSync();            // SNTP once station Wi-Fi is up (ESP32 build)
  void handleProbe(uint32_t nowMs);
  bool collectScan(bool& produced);  // true when the scan this object started has ended
  void updateSetup(uint32_t nowMs, NetworkEvent& event);
  void checkAutomaticSetup(uint32_t nowMs);

  WiFiManager& wifi_;
  NetworkStore& store_;
  LinkProbe& probe_;
  NetworkPolicy policy_;

  bool scanStarted_;
  NetworkScanEntry lastScan_[kMaxScanEntries];
  uint8_t lastScanCount_;
  uint32_t lastScanId_;

  WiFiStatus wifiStatus_;
  bool wifiStatusValid_;
  uint32_t wifiStatusMs_;
  WiFiState lastWifiState_;

  ProbeKind probeKind_;
  uint32_t nextQualityMs_;
  NetworkQuality quality_;
  uint32_t qualityMs_;
  bool internetRequested_;
  InternetState internet_;
  uint32_t internetMs_;
  MdnsStarter mdns_;
  bool timeSyncStarted_;

  // Setup access point.
  SetupPhase setupPhase_;
  bool setupAutomatic_;
  bool setupRescan_;
  bool setupEventPending_;
  uint32_t setupPhaseMs_;      // when the current phase began
  uint32_t setupActivityMs_;   // last setup page request (or start)
  uint32_t lastConnectedMs_;   // last time Wi-Fi was connected (or boot)
  uint32_t setupEndedMs_;
  bool setupEverEnded_;
  char setupSsid_[33];
  char setupPassphrase_[16];
};

}  // namespace visionx
