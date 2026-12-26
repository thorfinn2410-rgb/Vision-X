// VisionX V1 - Module 18: NetworkSupervisor, ESP32 implementation.
//
// Built for the ESP32 target only (mDNS); host tests cover NetworkPolicy and
// NetworkStore, which hold all of the decisions.
#if defined(ARDUINO_ARCH_ESP32)

#include "NetworkSupervisor.h"
#include "Util.h"

#include <Arduino.h>  // configTime() (esp32-hal-time.c)
#include <stdio.h>
#include <string.h>

#include "Util.h"
#include "config.h"
#include "DeviceId.h"
#include "esp_random.h"
#include "esp_system.h"
#include "mdns.h"

namespace visionx {

constexpr uint32_t NetworkSupervisor::kStatusRefreshMs;
constexpr uint32_t NetworkSupervisor::kQualityIntervalMs;
constexpr uint32_t NetworkSupervisor::kFirstQualityDelayMs;
constexpr uint8_t NetworkSupervisor::kGatewayPings;
constexpr uint8_t NetworkSupervisor::kInternetPings;
constexpr size_t NetworkSupervisor::kMaxScanEntries;
constexpr uint32_t NetworkSupervisor::kSetupAutoStartMs;
constexpr uint32_t NetworkSupervisor::kRecoverySetupAfterMs;
constexpr uint32_t NetworkSupervisor::kRecoverySetupWindowMs;
constexpr uint32_t NetworkSupervisor::kSetupIdleTimeoutMs;
constexpr uint32_t NetworkSupervisor::kSetupFailedHoldMs;

namespace {

// 8.8.8.8 (a public DNS resolver that answers ping) in lwIP byte order;
// every byte is the same, so the order does not matter.
const uint32_t kInternetTargetIpv4 = 0x08080808u;
// Treated as the RSSI while connected but the driver did not report one.
const int8_t kUnknownRssi = -60;

NetworkLinkObservation observe(WiFiState state) {
  switch (state) {
    case WiFiState::StationConnected:
      return NetworkLinkObservation::Connected;
    case WiFiState::StationConnecting:
      return NetworkLinkObservation::Connecting;
    case WiFiState::Failed:
      return NetworkLinkObservation::Failed;
    default:
      return NetworkLinkObservation::Down;
  }
}

}  // namespace

NetworkSupervisor::NetworkSupervisor(WiFiManager& wifi, NetworkStore& store, LinkProbe& probe)
    : wifi_(wifi),
      store_(store),
      probe_(probe),
      policy_(),
      scanStarted_(false),
      lastScanCount_(0),
      lastScanId_(0),
      wifiStatus_(),
      wifiStatusValid_(false),
      wifiStatusMs_(0),
      lastWifiState_(WiFiState::Stopped),
      probeKind_(ProbeKind::None),
      nextQualityMs_(0),
      quality_(),
      qualityMs_(0),
      internetRequested_(false),
      internet_(InternetState::Unknown),
      internetMs_(0),
      mdns_(),
      timeSyncStarted_(false),
      setupPhase_(SetupPhase::Off),
      setupAutomatic_(false),
      setupRescan_(false),
      setupEventPending_(false),
      setupPhaseMs_(0),
      setupActivityMs_(0),
      lastConnectedMs_(0),
      setupEndedMs_(0),
      setupEverEnded_(false) {
  memset(setupSsid_, 0, sizeof(setupSsid_));
  memset(setupPassphrase_, 0, sizeof(setupPassphrase_));
  memset(lastScan_, 0, sizeof(lastScan_));
  quality_.known = false;
  quality_.latencyMs = 0;
  quality_.lossPercent = 0;
}

NetworkStoreResult NetworkSupervisor::begin() {
  return store_.begin();
}

NetworkEvent NetworkSupervisor::update(uint32_t nowMs) {
  NetworkEvent event;
  event.type = NetworkEventType::None;
  event.slot = 0;
  event.ssid[0] = '\0';
  event.setupChanged = false;

  wifi_.update(nowMs);
  if (wifi_.state() == WiFiState::StationConnected) {
    lastConnectedMs_ = nowMs;
  }

  // Website provisioning owns the radio while it runs.
  if (setupPhase_ == SetupPhase::Off) {
    checkAutomaticSetup(nowMs);
  }
  if (setupPhase_ != SetupPhase::Off) {
    updateSetup(nowMs, event);
    event.setupChanged = setupEventPending_;
    setupEventPending_ = false;
    return event;
  }
  if (setupEventPending_) {
    event.setupChanged = true;  // setup just ended
    setupEventPending_ = false;
  }

  bool produced = false;
  if (collectScan(produced)) {
    if (produced) {
      policy_.onScanResults(store_, lastScan_, lastScanCount_);
    } else {
      policy_.onScanFailed();
    }
  }

  const WiFiState wifiState = wifi_.state();
  refreshWifiStatus(nowMs, wifiState != lastWifiState_);
  lastWifiState_ = wifiState;
  int8_t rssi = kUnknownRssi;
  if (wifiState == WiFiState::StationConnected && wifiStatus_.rssiDbm != 0) {
    rssi = wifiStatus_.rssiDbm;
  }

  const NetworkAction action = policy_.update(store_, observe(wifiState), rssi, nowMs);
  switch (action.type) {
    case NetworkActionType::StartScan:
      if (wifi_.startScan() == WiFiError::None) {
        scanStarted_ = true;
      } else {
        policy_.onScanFailed();
      }
      break;
    case NetworkActionType::Connect: {
      SavedNetwork saved;
      char passphrase[NetworkStore::kMaxPassphraseLength + 1];
      if (store_.get(action.slot, saved) && store_.copyPassphrase(action.slot, passphrase)) {
        wifi_.beginStation(saved.ssid, passphrase);  // a failure shows as WiFiState::Failed
      }
      secureZero(passphrase, sizeof(passphrase));
      scanStarted_ = false;  // a restarted radio has no scan
      break;
    }
    case NetworkActionType::Stop:
      wifi_.end();
      scanStarted_ = false;
      break;
    case NetworkActionType::None:
      break;
  }
  if (action.type != NetworkActionType::None) {
    refreshWifiStatus(nowMs, true);
    lastWifiState_ = wifi_.state();
  }

  if (action.event != NetworkEventType::None) {
    event.type = action.event;
    event.slot = action.eventSlot;
    SavedNetwork saved;
    if (store_.get(action.eventSlot, saved)) {
      memcpy(event.ssid, saved.ssid, sizeof(event.ssid));
    }
    if (action.event == NetworkEventType::Connected) {
      store_.recordSuccess(action.eventSlot);
      quality_.known = false;
      internet_ = InternetState::Unknown;
      nextQualityMs_ = nowMs + kFirstQualityDelayMs;
    } else if (action.event == NetworkEventType::Disconnected) {
      quality_.known = false;
    }
  }

  startMdns(nowMs);
  startTimeSync();
  handleProbe(nowMs);
  return event;
}

// Takes the results of the scan this object started, if it has ended (or
// vanished with a radio restart). produced: lastScan_ holds new results.
bool NetworkSupervisor::collectScan(bool& produced) {
  produced = false;
  if (!scanStarted_) {
    return false;
  }
  const WiFiScanState scan = wifi_.scanState();
  if (scan == WiFiScanState::Running) {
    return false;
  }
  scanStarted_ = false;
  if (scan != WiFiScanState::Done) {
    wifi_.takeScanResults(nullptr, 0);  // Failed -> Idle
    return true;
  }
  WiFiScanResult raw[kMaxScanEntries];
  const size_t n = wifi_.takeScanResults(raw, kMaxScanEntries);
  for (size_t i = 0; i < n; ++i) {
    memcpy(lastScan_[i].ssid, raw[i].ssid, sizeof(lastScan_[i].ssid));
    lastScan_[i].rssi = raw[i].rssi;
    lastScan_[i].channel = raw[i].channel;
    lastScan_[i].secured = raw[i].secured;
  }
  lastScanCount_ = static_cast<uint8_t>(n);
  ++lastScanId_;
  produced = true;
  return true;
}

// ---- Website provisioning ----

void NetworkSupervisor::checkAutomaticSetup(uint32_t nowMs) {
  if (store_.count() == 0) {
    // Nothing to join: open the setup network once after boot (not again
    // after the user closed it).
    if (!setupEverEnded_ && nowMs >= kSetupAutoStartMs) {
      startSetup(true, nowMs);
    }
    return;
  }
  // Recovery: no saved network has worked for a while.
  if (wifi_.state() == WiFiState::StationConnected) {
    return;
  }
  const bool waitedEnough = static_cast<uint32_t>(nowMs - lastConnectedMs_) >= kRecoverySetupAfterMs;
  const bool notTooSoon =
      !setupEverEnded_ || static_cast<uint32_t>(nowMs - setupEndedMs_) >= kRecoverySetupAfterMs;
  if (waitedEnough && notTooSoon) {
    startSetup(true, nowMs);
  }
}

bool NetworkSupervisor::startSetup(bool automatic, uint32_t nowMs) {
  if (setupPhase_ != SetupPhase::Off) {
    return false;
  }
  uint8_t mac[6] = {0, 0, 0, 0, 0, 0};
  esp_read_mac(mac, ESP_MAC_WIFI_SOFTAP);
  snprintf(setupSsid_, sizeof(setupSsid_), "VisionX-Setup-%02X%02X", mac[4], mac[5]);
  secureZero(setupPassphrase_, sizeof(setupPassphrase_));  // made once the radio is on
  setupAutomatic_ = automatic;
  setupRescan_ = false;
  setupPhase_ = SetupPhase::Scanning;
  setupPhaseMs_ = nowMs;
  setupActivityMs_ = nowMs;
  scanStarted_ = false;
  wifi_.end();  // station off; startScan() brings the station up idle
  return true;
}

void NetworkSupervisor::stopSetup(uint32_t nowMs) {
  if (setupPhase_ == SetupPhase::Off) {
    return;
  }
  wifi_.end();
  scanStarted_ = false;
  setupPhase_ = SetupPhase::Off;
  secureZero(setupPassphrase_, sizeof(setupPassphrase_));
  setupEndedMs_ = nowMs;
  setupEverEnded_ = true;
  setupEventPending_ = true;
  lastConnectedMs_ = nowMs;  // the recovery timer starts again
  policy_.restart(nowMs);
}

void NetworkSupervisor::requestSetupRescan() {
  if (setupPhase_ == SetupPhase::Active) {
    setupRescan_ = true;
  }
}

void NetworkSupervisor::noteSetupActivity(uint32_t nowMs) {
  setupActivityMs_ = nowMs;
}

SetupInfo NetworkSupervisor::setupInfo(uint32_t nowMs) const {
  SetupInfo info;
  memset(&info, 0, sizeof(info));
  info.phase = setupPhase_;
  info.automatic = setupAutomatic_;
  if (setupPhase_ == SetupPhase::Off) {
    return info;
  }
  memcpy(info.ssid, setupSsid_, sizeof(info.ssid));
  memcpy(info.passphrase, setupPassphrase_, sizeof(info.passphrase));
  if (store_.count() != 0) {
    const uint32_t limit = setupAutomatic_ ? kRecoverySetupWindowMs : kSetupIdleTimeoutMs;
    const uint32_t idle = static_cast<uint32_t>(nowMs - setupActivityMs_);
    info.remainingMs = (idle < limit) ? limit - idle : 0;
  }
  return info;
}

void NetworkSupervisor::updateSetup(uint32_t nowMs, NetworkEvent& event) {
  (void)event;
  const uint32_t inPhase = static_cast<uint32_t>(nowMs - setupPhaseMs_);
  switch (setupPhase_) {
    case SetupPhase::Scanning: {
      if (!scanStarted_) {
        if (wifi_.startScan() == WiFiError::None) {
          scanStarted_ = true;
        } else {
          setupPhase_ = SetupPhase::Starting;  // no list; the page still allows typing an SSID
          setupPhaseMs_ = nowMs;
        }
        return;
      }
      bool produced = false;
      if (collectScan(produced) || inPhase >= WiFiManager::kScanTimeoutMs + 2000) {
        setupPhase_ = SetupPhase::Starting;
        setupPhaseMs_ = nowMs;
      }
      return;
    }
    case SetupPhase::Starting: {
      const WiFiState state = wifi_.state();
      if (state == WiFiState::AccessPointActive) {
        setupPhase_ = SetupPhase::Active;
        setupPhaseMs_ = nowMs;
        setupEventPending_ = true;  // show the credentials
        return;
      }
      if (state != WiFiState::AccessPointStarting) {
        if (state == WiFiState::Failed && inPhase > 0) {
          setupPhase_ = SetupPhase::Failed;
          setupPhaseMs_ = nowMs;
          return;
        }
        if (setupPassphrase_[0] == '\0') {
          // The radio has been on for the scan, so the hardware RNG is a true source.
          uint8_t random[12];
          esp_fill_random(random, sizeof(random));
          size_t n = 0;
          for (size_t i = 0; i < sizeof(random); ++i) {
            if (i != 0 && i % 4 == 0) {
              setupPassphrase_[n++] = '-';
            }
            setupPassphrase_[n++] = readableCharacter(random[i]);
          }
          setupPassphrase_[n] = '\0';
          secureZero(random, sizeof(random));
        }
        if (wifi_.beginAccessPoint(setupSsid_, setupPassphrase_) != WiFiError::None) {
          setupPhase_ = SetupPhase::Failed;
          setupPhaseMs_ = nowMs;
        }
        return;
      }
      if (inPhase >= WiFiManager::kApStartTimeoutMs + 2000) {
        setupPhase_ = SetupPhase::Failed;
        setupPhaseMs_ = nowMs;
      }
      return;
    }
    case SetupPhase::Active:
      if (setupRescan_) {
        setupRescan_ = false;
        wifi_.end();  // the access point returns with the same name and passphrase
        scanStarted_ = false;
        setupPhase_ = SetupPhase::Scanning;
        setupPhaseMs_ = nowMs;
        return;
      }
      if (wifi_.state() != WiFiState::AccessPointActive) {
        setupPhase_ = SetupPhase::Failed;
        setupPhaseMs_ = nowMs;
        return;
      }
      if (store_.count() != 0) {
        const uint32_t limit = setupAutomatic_ ? kRecoverySetupWindowMs : kSetupIdleTimeoutMs;
        if (static_cast<uint32_t>(nowMs - setupActivityMs_) >= limit) {
          stopSetup(nowMs);
        }
      }
      return;
    case SetupPhase::Failed:
      if (inPhase >= kSetupFailedHoldMs) {
        stopSetup(nowMs);
      }
      return;
    case SetupPhase::Off:
      return;
  }
}

void NetworkSupervisor::handleProbe(uint32_t nowMs) {
  LinkProbeResult result;
  if (probe_.takeResult(result, nowMs)) {
    const uint8_t lost = static_cast<uint8_t>(result.sent - result.received);
    const uint8_t lossPercent =
        (result.sent != 0) ? static_cast<uint8_t>((lost * 100u) / result.sent) : 100;
    if (probeKind_ == ProbeKind::Gateway) {
      quality_.known = true;
      quality_.latencyMs = result.averageMs;
      quality_.lossPercent = lossPercent;
      qualityMs_ = nowMs;
      policy_.onQuality(quality_);
    } else if (probeKind_ == ProbeKind::Internet) {
      internet_ = (result.received != 0) ? InternetState::Reachable : InternetState::Unreachable;
      internetMs_ = nowMs;
    }
    probeKind_ = ProbeKind::None;
  }

  const bool connected = wifi_.state() == WiFiState::StationConnected;
  if (!connected) {
    if (internet_ == InternetState::Testing && !probe_.running()) {
      internet_ = InternetState::Unknown;  // the link went away before the test ran
    }
    internetRequested_ = false;
    return;
  }
  if (probe_.running()) {
    return;
  }
  if (internetRequested_) {
    internetRequested_ = false;
    if (probe_.start(kInternetTargetIpv4, kInternetPings, nowMs)) {
      probeKind_ = ProbeKind::Internet;
    } else {
      internet_ = InternetState::Unknown;
    }
    return;
  }
  if (timeReached(nowMs, nextQualityMs_) && wifiStatus_.gatewayIpv4 != 0) {
    nextQualityMs_ = nowMs + kQualityIntervalMs;
    if (probe_.start(wifiStatus_.gatewayIpv4, kGatewayPings, nowMs)) {
      probeKind_ = ProbeKind::Gateway;
    }
  }
}

NetworkStatus NetworkSupervisor::status(uint32_t nowMs) const {
  const NetworkPolicyStatus p = policy_.status(nowMs);
  NetworkStatus s;
  memset(&s, 0, sizeof(s));
  s.storeLoaded = store_.loaded();
  s.savedCount = static_cast<uint8_t>(store_.count());
  s.mode = p.mode;
  s.manualSlot = p.manualSlot;
  s.policyState = p.state;
  s.wifiState = wifi_.state();
  s.lastWifiError = wifiStatusValid_ ? wifiStatus_.lastError : WiFiError::None;
  s.connected = s.wifiState == WiFiState::StationConnected;
  s.currentSlot = p.currentSlot;
  if (wifiStatusValid_) {
    memcpy(s.ssid, wifiStatus_.ssid, sizeof(s.ssid));
    if (s.connected) {
      memcpy(s.ipv4, wifiStatus_.ipv4, sizeof(s.ipv4));
      s.rssiDbm = wifiStatus_.rssiDbm;
      s.channel = wifiStatus_.channel;
      s.connectedForMs = static_cast<uint32_t>(nowMs - wifiStatus_.connectedSinceMs);
    }
  }
  s.reconnectCount = p.reconnectCount;
  s.scanCount = p.scanCount;
  s.waitRemainingMs = p.waitRemainingMs;
  s.qualityKnown = quality_.known && s.connected;
  s.latencyMs = s.qualityKnown ? quality_.latencyMs : 0;
  s.lossPercent = s.qualityKnown ? quality_.lossPercent : 0;
  s.qualityAgeMs = s.qualityKnown ? static_cast<uint32_t>(nowMs - qualityMs_) : 0;
  s.internet = internet_;
  s.internetAgeMs = (internet_ == InternetState::Reachable ||
                     internet_ == InternetState::Unreachable)
                        ? static_cast<uint32_t>(nowMs - internetMs_)
                        : 0;
  s.mdnsActive = mdns_.started();
  s.timeSyncStarted = timeSyncStarted_;
  s.setupPhase = setupPhase_;
  if (setupPhase_ == SetupPhase::Active) {
    memcpy(s.setupSsid, setupSsid_, sizeof(s.setupSsid));
  }
  return s;
}

bool NetworkSupervisor::setMode(NetworkMode mode, int slot) {
  return policy_.setMode(mode, slot);
}

void NetworkSupervisor::requestScan() {
  policy_.requestScan();
}

bool NetworkSupervisor::requestInternetCheck() {
  if (wifi_.state() != WiFiState::StationConnected || internet_ == InternetState::Testing) {
    return false;
  }
  internetRequested_ = true;
  internet_ = InternetState::Testing;
  return true;
}

size_t NetworkSupervisor::lastScan(NetworkScanEntry* out, size_t capacity) const {
  size_t n = 0;
  while (out != nullptr && n < capacity && n < lastScanCount_) {
    out[n] = lastScan_[n];
    ++n;
  }
  return n;
}

uint32_t NetworkSupervisor::lastScanId() const {
  return lastScanId_;
}

NetworkQuality NetworkSupervisor::quality(uint8_t slot) const {
  return policy_.quality(slot);
}

bool NetworkSupervisor::lastScore(uint8_t slot, int16_t& score) const {
  NetworkCandidate c[NetworkPolicy::kMaxCandidates];
  const size_t n = policy_.candidates(c, NetworkPolicy::kMaxCandidates);
  for (size_t i = 0; i < n; ++i) {
    if (c[i].slot == slot) {
      score = c[i].score;
      return true;
    }
  }
  return false;
}

NetworkStore& NetworkSupervisor::store() {
  return store_;
}

const NetworkStore& NetworkSupervisor::store() const {
  return store_;
}

// WiFiManager::status() queries the driver; refresh it at most once a second
// unless the state changed.
void NetworkSupervisor::refreshWifiStatus(uint32_t nowMs, bool force) {
  if (!force && wifiStatusValid_ &&
      static_cast<uint32_t>(nowMs - wifiStatusMs_) < kStatusRefreshMs) {
    return;
  }
  wifiStatus_ = wifi_.status();
  wifiStatusValid_ = true;
  wifiStatusMs_ = nowMs;
}

// mDNS needs the TCP/IP stack and event loop, which WiFiManager has set up by
// the first connection. MdnsStarter decides when to try (and retries a
// failure with a growing delay while connected); these are the ESP-IDF calls.
namespace {

class EspMdnsSteps : public IMdnsSteps {
 public:
  bool init() override { return mdns_init() == ESP_OK; }
  // visionx.local, the generic _http._tcp service, and the discovery service
  // _visionx._tcp on the same port with TXT id=<deviceId>, api=<apiVersion>,
  // fw=<firmware>, so a companion can find the glasses and recognize this
  // device before it sends its stored pairing code. The mDNS component
  // copies the TXT strings.
  bool configure() override {
    char deviceId[kDeviceIdLength + 1];
    readDeviceId(deviceId);  // "" if the eFuse MAC is unreadable: the id item is left out
    char api[12];
    snprintf(api, sizeof(api), "%u", static_cast<unsigned>(config::kApiVersion));
    mdns_txt_item_t txt[3];
    size_t items = 0;
    if (deviceId[0] != '\0') {
      txt[items].key = "id";
      txt[items].value = deviceId;
      ++items;
    }
    txt[items].key = "api";
    txt[items].value = api;
    ++items;
    txt[items].key = "fw";
    txt[items].value = config::kFirmwareVersion;
    ++items;
    return mdns_hostname_set(config::kMdnsHostname) == ESP_OK &&
           mdns_instance_name_set("VisionX V1") == ESP_OK &&
           mdns_service_add(nullptr, "_http", "_tcp", config::kHttpPort, nullptr, 0) == ESP_OK &&
           mdns_service_add(nullptr, "_visionx", "_tcp", config::kHttpPort, txt, items) == ESP_OK;
  }
  void release() override { mdns_free(); }
};

}  // namespace

// SNTP in UTC (Arduino-ESP32 configTime(): lwIP SNTP in poll mode, the three
// config.h servers, TZ=UTC), started once per boot at the first station
// connection; it keeps polling (and retrying) on its own after that, across
// reconnects. The setup access point alone never starts it (no internet).
// The clock counts as valid only from 2024 on (WallClock.h).
void NetworkSupervisor::startTimeSync() {
  if (timeSyncStarted_ || wifi_.state() != WiFiState::StationConnected) {
    return;
  }
  configTime(0, 0, config::kNtpServer1, config::kNtpServer2, config::kNtpServer3);
  timeSyncStarted_ = true;
}

void NetworkSupervisor::startMdns(uint32_t nowMs) {
  EspMdnsSteps steps;
  mdns_.poll(nowMs, wifi_.state() == WiFiState::StationConnected, steps);
}

}  // namespace visionx

#endif  // ARDUINO_ARCH_ESP32
