// VisionX V1 - Module 7: WiFiManager, ESP32 implementation.
//
// Built for the ESP32 target only (ESP-IDF Wi-Fi APIs); a host build that
// includes WiFiManager.h does not compile this file. PlatformIO builds every
// source of a library once any of its headers is included.
//
// Uses only public ESP-IDF APIs (esp_wifi.h, esp_wifi_default.h, esp_netif.h,
// esp_event.h) of the IDF 4.4.7 bundled with Arduino-ESP32 2.0.17. The Arduino
// WiFi object is not used. Sequence for both modes: init (no NVS, RAM storage)
// -> set mode -> set config -> start, so the radio only ever starts with the
// requested configuration.
#if defined(ARDUINO_ARCH_ESP32)

#include "WiFiManager.h"
#include "Util.h"

#include <stdio.h>
#include <string.h>

#include "esp_err.h"
#include "esp_event.h"
#include "esp_netif.h"
#include "esp_wifi.h"
#include "esp_wifi_default.h"
#include "freertos/FreeRTOS.h"

namespace visionx {

constexpr size_t WiFiManager::kMaxSsidLength;
constexpr size_t WiFiManager::kMinPassphraseLength;
constexpr size_t WiFiManager::kMaxPassphraseLength;
constexpr uint32_t WiFiManager::kRetryIntervalMs;
constexpr uint32_t WiFiManager::kAttemptTimeoutMs;
constexpr uint32_t WiFiManager::kApStartTimeoutMs;
constexpr uint8_t WiFiManager::kApChannel;
constexpr uint8_t WiFiManager::kApMaxClients;
constexpr size_t WiFiManager::kMaxScanResults;
constexpr uint32_t WiFiManager::kScanTimeoutMs;

namespace {

// What the ESP-IDF event callbacks have reported for the current session.
// Written in the system event task, read by the main loop; always accessed
// under gLinkLock.
//
// Session correlation: events carry no session identifier. The default event
// loop delivers in posting order, and each successful esp_wifi_stop() of a
// started driver is assumed to post one STA_STOP or AP_STOP (unless that
// session's STOP already arrived). Before such a stop the manager reserves one
// pending STOP (reserveStopEvent(), atomic with the sessionStopSeen check).
// While pendingStops is non-zero, everything still queued belongs to an
// earlier session: START events are ignored and each STOP consumes the oldest
// reservation. The newest reservation is consumed exactly when the count
// reaches zero, which is how cancelStopReservation() knows whether its own
// reservation is still outstanding.
struct LinkRecord {
  bool staGate;             // this session's STA_START has arrived
  bool staAssociated;       // STA_CONNECTED, no later disconnect/stop
  bool staHasIp;            // STA_GOT_IP while associated, no later loss/disconnect/stop
  bool apStarted;           // this session's AP_START, no later AP_STOP
  bool apStopped;           // this session's AP stopped after it had started
  bool sessionStopSeen;     // this session's STA_STOP / AP_STOP has already arrived
  uint8_t lastReason;       // reason of the last STA_DISCONNECTED; 0 = none
  uint32_t staDisconnects;  // this session's STA_DISCONNECTED events (wraps)
  uint32_t pendingStops;    // reserved stop events not yet delivered
  bool newestReserved;      // the most recent reservation is still among them
  bool scanPending;         // startScan() started a scan; its SCAN_DONE has not arrived
  bool scanDone;            // that scan's SCAN_DONE arrived
  bool scanOk;              // ... and reported success
};

portMUX_TYPE gLinkLock = portMUX_INITIALIZER_UNLOCKED;
LinkRecord gLink = {false, false, false, false, false, false, 0, 0, 0, false, false, false, false};

// Driver scan records are copied here by takeScanResults() (main task only).
// Larger than kMaxScanResults so the strongest networks can be picked out.
const size_t kScanFetchLimit = 24;
wifi_ap_record_t gScanRecords[kScanFetchLimit];

// Main-task only (public methods are single-task): the manager holding Wi-Fi
// resources, and whether a destroyed manager left resources it could not
// release (then Wi-Fi stays blocked until reboot).
const WiFiManager* gOwner = nullptr;
bool gOrphaned = false;

LinkRecord readLink() {
  portENTER_CRITICAL(&gLinkLock);
  const LinkRecord copy = gLink;
  portEXIT_CRITICAL(&gLinkLock);
  return copy;
}

// Clears the session flags. The reservations (pendingStops, newestReserved)
// span sessions and are kept. Called only by the owning manager.
void resetLink() {
  portENTER_CRITICAL(&gLinkLock);
  gLink.staGate = false;
  gLink.staAssociated = false;
  gLink.staHasIp = false;
  gLink.apStarted = false;
  gLink.apStopped = false;
  gLink.sessionStopSeen = false;
  gLink.lastReason = 0;
  gLink.staDisconnects = 0;
  gLink.scanPending = false;
  gLink.scanDone = false;
  gLink.scanOk = false;
  portEXIT_CRITICAL(&gLinkLock);
}

// Under one lock: if this session's STOP has not arrived yet, reserve the STOP
// the coming esp_wifi_stop() will post. Returns whether a reservation was made.
bool reserveStopEvent() {
  portENTER_CRITICAL(&gLinkLock);
  const bool reserve = !gLink.sessionStopSeen;
  if (reserve) {
    ++gLink.pendingStops;
    gLink.newestReserved = true;
  }
  portEXIT_CRITICAL(&gLinkLock);
  return reserve;
}

// The stop failed: withdraw this operation's reservation if it is still
// outstanding. If a STOP already consumed it, nothing is withdrawn, so older
// sessions' reservations are never touched.
void cancelStopReservation() {
  portENTER_CRITICAL(&gLinkLock);
  if (gLink.newestReserved && gLink.pendingStops > 0) {
    --gLink.pendingStops;
    gLink.newestReserved = false;
  }
  portEXIT_CRITICAL(&gLinkLock);
}

// Event task, under gLinkLock: a STOP while reservations are outstanding
// belongs to an earlier session and consumes the oldest one.
bool consumeReservedStop() {
  if (gLink.pendingStops == 0) {
    return false;
  }
  --gLink.pendingStops;
  if (gLink.pendingStops == 0) {
    gLink.newestReserved = false;  // FIFO: the newest is consumed last
  }
  return true;
}

// Runs in the system event task: record only, no blocking calls.
void onNetworkEvent(void*, esp_event_base_t base, int32_t id, void* data) {
  portENTER_CRITICAL(&gLinkLock);
  if (base == WIFI_EVENT) {
    switch (id) {
      case WIFI_EVENT_STA_START:
        if (gLink.pendingStops == 0) {  // otherwise an earlier session's start
          gLink.staGate = true;
          gLink.staAssociated = false;
          gLink.staHasIp = false;
        }
        break;
      case WIFI_EVENT_STA_STOP:
        if (!consumeReservedStop()) {
          gLink.sessionStopSeen = true;  // this session's station stopped
        }
        gLink.staGate = false;
        gLink.staAssociated = false;
        gLink.staHasIp = false;
        break;
      case WIFI_EVENT_STA_CONNECTED:
        if (gLink.staGate) {
          gLink.staAssociated = true;
        }
        break;
      case WIFI_EVENT_STA_DISCONNECTED:
        if (gLink.staGate) {
          gLink.staAssociated = false;
          gLink.staHasIp = false;
          ++gLink.staDisconnects;
          gLink.lastReason =
              (data != nullptr) ? static_cast<const wifi_event_sta_disconnected_t*>(data)->reason : 0;
        }
        break;
      case WIFI_EVENT_SCAN_DONE:
        if (gLink.scanPending) {
          gLink.scanPending = false;
          gLink.scanDone = true;
          gLink.scanOk =
              data == nullptr || static_cast<const wifi_event_sta_scan_done_t*>(data)->status == 0;
        }
        break;
      case WIFI_EVENT_AP_START:
        if (gLink.pendingStops == 0) {
          gLink.apStarted = true;
        }
        break;
      case WIFI_EVENT_AP_STOP:
        if (!consumeReservedStop()) {
          gLink.sessionStopSeen = true;
          if (gLink.apStarted) {
            gLink.apStopped = true;  // this session's AP stopped without end()
          }
        }
        gLink.apStarted = false;
        break;
      default:
        break;
    }
  } else if (base == IP_EVENT) {
    if (id == IP_EVENT_STA_GOT_IP) {
      if (gLink.staGate && gLink.staAssociated) {
        gLink.staHasIp = true;
      }
    } else if (id == IP_EVENT_STA_LOST_IP) {
      gLink.staHasIp = false;
    }
  }
  portEXIT_CRITICAL(&gLinkLock);
}

bool isValidSsid(const char* ssid) {
  if (ssid == nullptr) {
    return false;
  }
  const size_t n = boundedLength(ssid, WiFiManager::kMaxSsidLength);
  return n >= 1 && n <= WiFiManager::kMaxSsidLength;
}

// "" is accepted only when allowOpen; otherwise 8-63 printable ASCII
// characters (the WPA2 passphrase format).
bool isValidPassphrase(const char* passphrase, bool allowOpen) {
  if (passphrase == nullptr) {
    return false;
  }
  const size_t n = boundedLength(passphrase, WiFiManager::kMaxPassphraseLength);
  if (n == 0) {
    return allowOpen;
  }
  if (n < WiFiManager::kMinPassphraseLength || n > WiFiManager::kMaxPassphraseLength) {
    return false;
  }
  for (size_t i = 0; i < n; ++i) {
    const unsigned char c = static_cast<unsigned char>(passphrase[i]);
    if (c < 0x20 || c > 0x7E) {
      return false;
    }
  }
  return true;
}

// Inputs are validated: ssidLen 1-32, passLen 0 or 8-63. The password field
// (64 bytes) stays zero-terminated; a 32-byte SSID fills its field exactly,
// as the driver's format allows.
void makeStationConfig(wifi_config_t& c, const char* ssid, size_t ssidLen, const char* pass,
                       size_t passLen) {
  memset(&c, 0, sizeof(c));
  memcpy(c.sta.ssid, ssid, ssidLen);
  memcpy(c.sta.password, pass, passLen);
  c.sta.scan_method = WIFI_ALL_CHANNEL_SCAN;
  c.sta.sort_method = WIFI_CONNECT_AP_BY_SIGNAL;
  c.sta.threshold.rssi = -127;
  // Open network only when no passphrase is given; otherwise WPA2-PSK minimum.
  c.sta.threshold.authmode = (passLen == 0) ? WIFI_AUTH_OPEN : WIFI_AUTH_WPA2_PSK;
  c.sta.pmf_cfg.capable = true;
  c.sta.pmf_cfg.required = false;
}

void makeAccessPointConfig(wifi_config_t& c, const char* ssid, size_t ssidLen, const char* pass,
                           size_t passLen) {
  memset(&c, 0, sizeof(c));
  memcpy(c.ap.ssid, ssid, ssidLen);
  c.ap.ssid_len = static_cast<uint8_t>(ssidLen);
  memcpy(c.ap.password, pass, passLen);
  c.ap.channel = WiFiManager::kApChannel;
  c.ap.authmode = WIFI_AUTH_WPA2_PSK;  // never open: passLen is 8-63
  c.ap.ssid_hidden = 0;
  c.ap.max_connection = WiFiManager::kApMaxClients;
  c.ap.beacon_interval = 100;
  c.ap.pairwise_cipher = WIFI_CIPHER_TYPE_CCMP;
  c.ap.ftm_responder = false;
}

bool readIpv4(void* netif, esp_netif_ip_info_t& info) {
  return netif != nullptr &&
         esp_netif_get_ip_info(static_cast<esp_netif_t*>(netif), &info) == ESP_OK &&
         info.ip.addr != 0;
}

void formatIpv4(const esp_netif_ip_info_t& info, char (&out)[16]) {
  if (esp_ip4addr_ntoa(&info.ip, out, sizeof(out)) == nullptr) {
    out[0] = '\0';
  }
}

// Unregisters one handler; the handle is cleared only on success, so a failed
// unregistration stays visible as an owned resource.
bool unregisterHandler(esp_event_base_t base, void*& handle) {
  if (handle == nullptr) {
    return true;
  }
  if (esp_event_handler_instance_unregister(base, ESP_EVENT_ANY_ID, handle) != ESP_OK) {
    return false;
  }
  handle = nullptr;
  return true;
}

}  // namespace

WiFiManager::WiFiManager()
    : state_(WiFiState::Stopped),
      mode_(WiFiLinkMode::Off),
      lastError_(WiFiError::None),
      lastDriverError_(0),
      driverInitialized_(false),
      radioStarted_(false),
      startConfirmed_(false),
      staNetif_(nullptr),
      apNetif_(nullptr),
      wifiEventHandler_(nullptr),
      ipEventHandler_(nullptr),
      attemptTimeKnown_(false),
      attemptOpen_(false),
      attemptBaseline_(0),
      lastAttemptMs_(0),
      reconnectAttempts_(0),
      retryStartFailures_(0),
      ssid_(),
      connectedSinceMs_(0),
      scanState_(WiFiScanState::Idle),
      scanTimeKnown_(false),
      scanStartMs_(0) {}

// Release order: radio stop -> driver de-init -> netifs -> handlers. A failed
// step stops the sequence: nothing the driver may still use is freed. The
// event handler uses only file-scope state, so a handler left registered
// never touches this object. Fail-stop: Wi-Fi stays blocked until reboot.
// An instance that owns nothing (never started, or refused with DriverInUse)
// touches no global state at all.
WiFiManager::~WiFiManager() {
  if (!ownsAnything()) {
    return;
  }
  int32_t ignored = 0;
  if (shutdownRadio(ignored) && releaseOwned()) {
    return;
  }
  gOrphaned = true;
  if (gOwner == this) {
    gOwner = nullptr;  // no pointer to a destroyed object; gOrphaned blocks others
  }
}

WiFiError WiFiManager::beginStation(const char* ssid, const char* passphrase) {
  if (!isValidSsid(ssid)) {
    return finish(WiFiError::InvalidSsid);  // only lastError changes
  }
  if (!isValidPassphrase(passphrase, true)) {
    return finish(WiFiError::InvalidPassphrase);
  }
  const size_t ssidLen = boundedLength(ssid, kMaxSsidLength);
  const size_t passLen = boundedLength(passphrase, kMaxPassphraseLength);

  WiFiError result = acquireShared();
  if (result != WiFiError::None) {
    return failStart(result);
  }
  int32_t err = 0;
  if (!shutdownRadio(err)) {  // replaces the current operation
    lastDriverError_ = err;
    return failStart(WiFiError::ShutdownFailed);
  }
  resetRetry();
  result = ensureNetif(true);
  if (result != WiFiError::None) {
    return failStart(result);
  }

  wifi_config_t config;
  makeStationConfig(config, ssid, ssidLen, passphrase, passLen);
  result = startDriver(true, &config);
  secureZero(&config, sizeof(config));  // the driver keeps its own copy
  if (result != WiFiError::None) {
    return failStart(result);
  }

  memset(ssid_, 0, sizeof(ssid_));
  memcpy(ssid_, ssid, ssidLen);  // shown in status(); the SSID is not secret
  attemptBaseline_ = readLink().staDisconnects;
  const esp_err_t connectErr = esp_wifi_connect();
  if (connectErr != ESP_OK) {
    lastDriverError_ = connectErr;
    return failStart(WiFiError::StationStartFailed);
  }
  attemptOpen_ = true;  // the first attempt; timed from the next update()
  lastDriverError_ = 0;
  state_ = WiFiState::StationConnecting;
  mode_ = WiFiLinkMode::Station;
  return finish(WiFiError::None);
}

WiFiError WiFiManager::beginAccessPoint(const char* ssid, const char* passphrase) {
  if (!isValidSsid(ssid)) {
    return finish(WiFiError::InvalidSsid);  // only lastError changes
  }
  if (!isValidPassphrase(passphrase, false)) {
    return finish(WiFiError::InvalidPassphrase);  // never an open access point
  }
  const size_t ssidLen = boundedLength(ssid, kMaxSsidLength);
  const size_t passLen = boundedLength(passphrase, kMaxPassphraseLength);

  WiFiError result = acquireShared();
  if (result != WiFiError::None) {
    return failStart(result);
  }
  int32_t err = 0;
  if (!shutdownRadio(err)) {  // replaces the current operation
    lastDriverError_ = err;
    return failStart(WiFiError::ShutdownFailed);
  }
  resetRetry();  // no station retry state in AP mode; the start timer restarts
  result = ensureNetif(false);
  if (result != WiFiError::None) {
    return failStart(result);
  }

  wifi_config_t config;
  makeAccessPointConfig(config, ssid, ssidLen, passphrase, passLen);
  result = startDriver(false, &config);  // config accepted before esp_wifi_start()
  secureZero(&config, sizeof(config));
  if (result != WiFiError::None) {
    return failStart(result);
  }

  memset(ssid_, 0, sizeof(ssid_));
  memcpy(ssid_, ssid, ssidLen);
  lastDriverError_ = 0;
  state_ = WiFiState::AccessPointStarting;  // Active once AP_START has arrived
  mode_ = WiFiLinkMode::AccessPoint;
  return finish(WiFiError::None);
}

void WiFiManager::update(uint32_t nowMs) {
  pollScan(nowMs);
  const bool apState =
      state_ == WiFiState::AccessPointStarting || state_ == WiFiState::AccessPointActive;
  const bool stationState =
      state_ == WiFiState::StationConnecting || state_ == WiFiState::StationConnected;
  if (!apState && !stationState) {
    return;
  }
  if (!attemptTimeKnown_) {
    lastAttemptMs_ = nowMs;  // the start was requested by beginStation/beginAccessPoint
    attemptTimeKnown_ = true;
  }
  const uint32_t elapsed = static_cast<uint32_t>(nowMs - lastAttemptMs_);

  if (apState) {
    const LinkRecord link = readLink();
    if (link.apStarted) {
      state_ = WiFiState::AccessPointActive;
    } else if (state_ == WiFiState::AccessPointActive || link.apStopped) {
      lastDriverError_ = 0;
      failStart(WiFiError::AccessPointStopped);  // radio shut down; state Failed
    } else if (elapsed >= kApStartTimeoutMs) {
      lastDriverError_ = 0;
      failStart(WiFiError::AccessPointStartTimeout);
    }
    return;
  }

  if (stationLinkUp()) {
    if (state_ != WiFiState::StationConnected) {
      connectedSinceMs_ = nowMs;
    }
    state_ = WiFiState::StationConnected;
    attemptOpen_ = false;
    // Once the last attempt is a full interval old, keep it exactly that old:
    // otherwise the difference grows until it wraps (after ~49.7 days
    // connected) and a later disconnect would wait instead of retrying at once.
    if (elapsed >= kRetryIntervalMs) {
      lastAttemptMs_ = nowMs - kRetryIntervalMs;
    }
    return;
  }
  state_ = WiFiState::StationConnecting;

  // An attempt has ended when the driver reported a disconnect after it began
  // (connection failure, or loss of an established connection).
  if (attemptOpen_ && readLink().staDisconnects != attemptBaseline_) {
    attemptOpen_ = false;
  }
  if (attemptOpen_) {
    if (elapsed >= kAttemptTimeoutMs) {
      // No result in time (e.g. associated but no DHCP lease): abandon it.
      // The next attempt follows after a full retry interval.
      esp_wifi_disconnect();
      attemptOpen_ = false;
      lastAttemptMs_ = nowMs;
    }
    return;
  }
  if (elapsed >= kRetryIntervalMs) {
    startAttempt(nowMs);
  }
}

WiFiError WiFiManager::end() {
  if (state_ == WiFiState::Stopped) {
    return finish(WiFiError::None);  // nothing running; radio untouched
  }
  resetRetry();
  int32_t err = 0;
  if (!shutdownRadio(err)) {
    lastDriverError_ = err;
    state_ = WiFiState::Failed;
    mode_ = radioStarted_ ? WiFiLinkMode::Unknown : WiFiLinkMode::Off;
    return finish(WiFiError::ShutdownFailed);
  }
  lastDriverError_ = 0;
  state_ = WiFiState::Stopped;
  mode_ = WiFiLinkMode::Off;
  return finish(WiFiError::None);
}

WiFiState WiFiManager::state() const {
  return state_;
}

bool WiFiManager::isConnected() const {
  return state_ == WiFiState::StationConnected;
}

bool WiFiManager::isAccessPointActive() const {
  return state_ == WiFiState::AccessPointActive;
}

WiFiStatus WiFiManager::status() const {
  WiFiStatus s;
  s.state = state_;
  s.mode = mode_;
  s.lastError = lastError_;
  s.lastDriverError = lastDriverError_;
  s.stationConnected = state_ == WiFiState::StationConnected;
  s.accessPointActive = state_ == WiFiState::AccessPointActive;
  s.resourcesHeld = ownsAnything();
  s.ipv4[0] = '\0';
  s.rssiDbm = 0;
  s.lastDisconnectReason = (mode_ == WiFiLinkMode::Station) ? readLink().lastReason : 0;
  s.reconnectAttempts = reconnectAttempts_;
  s.retryStartFailures = retryStartFailures_;
  const bool showSsid = state_ == WiFiState::StationConnecting ||
                        state_ == WiFiState::StationConnected ||
                        state_ == WiFiState::AccessPointStarting ||
                        state_ == WiFiState::AccessPointActive;
  memset(s.ssid, 0, sizeof(s.ssid));
  if (showSsid) {
    memcpy(s.ssid, ssid_, sizeof(s.ssid));
  }
  s.connectedSinceMs = (state_ == WiFiState::StationConnected) ? connectedSinceMs_ : 0;
  s.gatewayIpv4 = 0;
  s.channel = 0;

  esp_netif_ip_info_t info;
  if (state_ == WiFiState::StationConnected) {
    if (readIpv4(staNetif_, info)) {
      formatIpv4(info, s.ipv4);
      s.gatewayIpv4 = info.gw.addr;
    }
    wifi_ap_record_t ap;
    if (esp_wifi_sta_get_ap_info(&ap) == ESP_OK) {
      s.rssiDbm = ap.rssi;
      s.channel = ap.primary;
    }
  } else if (state_ == WiFiState::AccessPointActive) {
    if (readIpv4(apNetif_, info)) {
      formatIpv4(info, s.ipv4);
    }
  }
  return s;
}

WiFiError WiFiManager::finish(WiFiError result) {
  lastError_ = result;
  return result;
}

// A start or the AP failed: stop this object's radio again (if it has one)
// and report the original cause. lastDriverError_ keeps the failing step's
// code; if there was none, a failed shutdown's code is recorded. Mode Unknown
// if the radio could not be stopped. After DriverInUse this object owns no
// radio or driver, so only its own state changes.
WiFiError WiFiManager::failStart(WiFiError result) {
  resetRetry();
  int32_t shutdownError = 0;
  if (!shutdownRadio(shutdownError) && lastDriverError_ == 0) {
    lastDriverError_ = shutdownError;
  }
  state_ = WiFiState::Failed;
  mode_ = radioStarted_ ? WiFiLinkMode::Unknown : WiFiLinkMode::Off;
  return finish(result);
}

// Shared resources: the TCP/IP stack (esp_netif_init(), which the Arduino
// core also calls and which cannot be de-initialized) and the default event
// loop (created if missing, never deleted). Owned: the two event handler
// registrations, acquired as a pair: if the second fails, the first is
// unregistered again. Ownership (gOwner) is claimed before the first owned
// resource exists and given up only when this object owns nothing.
WiFiError WiFiManager::acquireShared() {
  if (gOrphaned || (gOwner != nullptr && gOwner != this)) {
    lastDriverError_ = 0;
    return WiFiError::DriverInUse;
  }
  esp_err_t err = esp_netif_init();
  if (err != ESP_OK) {
    lastDriverError_ = err;
    return WiFiError::ResourceInitFailed;
  }
  err = esp_event_loop_create_default();
  if (err != ESP_OK && err != ESP_ERR_INVALID_STATE) {  // INVALID_STATE: already exists
    lastDriverError_ = err;
    return WiFiError::ResourceInitFailed;
  }

  gOwner = this;
  const bool wifiRegisteredHere = wifiEventHandler_ == nullptr;
  if (wifiEventHandler_ == nullptr) {
    esp_event_handler_instance_t handle = nullptr;
    err = esp_event_handler_instance_register(WIFI_EVENT, ESP_EVENT_ANY_ID, &onNetworkEvent,
                                              nullptr, &handle);
    if (err != ESP_OK) {
      lastDriverError_ = err;
      releaseOwnershipIfIdle();
      return WiFiError::ResourceInitFailed;
    }
    wifiEventHandler_ = handle;
  }
  if (ipEventHandler_ == nullptr) {
    esp_event_handler_instance_t handle = nullptr;
    err = esp_event_handler_instance_register(IP_EVENT, ESP_EVENT_ANY_ID, &onNetworkEvent,
                                              nullptr, &handle);
    if (err != ESP_OK) {
      lastDriverError_ = err;  // the original error, even if the rollback fails
      if (wifiRegisteredHere) {
        unregisterHandler(WIFI_EVENT, wifiEventHandler_);  // on failure the handle stays owned
      }
      releaseOwnershipIfIdle();
      return WiFiError::ResourceInitFailed;
    }
    ipEventHandler_ = handle;
  }
  return WiFiError::None;
}

// Creates the default station or AP netif once: the steps of
// esp_netif_create_default_wifi_sta/ap() (which abort on failure), with
// error returns. IDF 4.4.7 (bundled library, disassembled): attaching first
// records the netif in wifi_default's internal table, then creates the
// driver glue, then esp_netif_attach() stores the glue in the netif before
// its post-attach step. esp_netif_destroy_default_wifi() reverses all of it
// (clears the table entry, unregisters the default handlers when no Wi-Fi
// netif is left, frees the glue, destroys the netif), so every failure after
// esp_netif_new() uses it; esp_netif_destroy() alone would leave a dangling
// table entry.
WiFiError WiFiManager::ensureNetif(bool station) {
  void*& slot = station ? staNetif_ : apNetif_;
  if (slot != nullptr) {
    return WiFiError::None;
  }
  const esp_netif_inherent_config_t* base =
      station ? ESP_NETIF_BASE_DEFAULT_WIFI_STA : ESP_NETIF_BASE_DEFAULT_WIFI_AP;
  if (esp_netif_get_handle_from_ifkey(base->if_key) != nullptr) {
    lastDriverError_ = 0;
    return WiFiError::DriverInUse;
  }
  esp_netif_config_t config;
  config.base = base;
  config.driver = nullptr;
  config.stack = station ? ESP_NETIF_NETSTACK_DEFAULT_WIFI_STA : ESP_NETIF_NETSTACK_DEFAULT_WIFI_AP;
  esp_netif_t* netif = esp_netif_new(&config);
  if (netif == nullptr) {
    lastDriverError_ = ESP_FAIL;
    return WiFiError::ResourceInitFailed;  // nothing attached yet
  }
  esp_err_t err = station ? esp_netif_attach_wifi_station(netif) : esp_netif_attach_wifi_ap(netif);
  if (err == ESP_OK) {
    err = station ? esp_wifi_set_default_wifi_sta_handlers()
                  : esp_wifi_set_default_wifi_ap_handlers();
  }
  if (err != ESP_OK) {
    esp_netif_destroy_default_wifi(netif);  // table entry, glue, handlers, netif
    lastDriverError_ = err;
    return WiFiError::ResourceInitFailed;
  }
  slot = netif;
  return WiFiError::None;
}

// Driver init (refused if another component already initialized it), RAM
// storage, mode, configuration, then start.
WiFiError WiFiManager::startDriver(bool station, void* config) {
  esp_err_t err;
  if (!driverInitialized_) {
    wifi_mode_t current;
    if (esp_wifi_get_mode(&current) != ESP_ERR_WIFI_NOT_INIT) {
      lastDriverError_ = 0;
      return WiFiError::DriverInUse;  // initialized by other code
    }
    wifi_init_config_t init = WIFI_INIT_CONFIG_DEFAULT();
    init.nvs_enable = 0;  // the driver neither loads nor saves Wi-Fi config in NVS
    err = esp_wifi_init(&init);
    if (err != ESP_OK) {
      lastDriverError_ = err;
      return WiFiError::RadioStartFailed;
    }
    driverInitialized_ = true;
  }
  err = esp_wifi_set_storage(WIFI_STORAGE_RAM);
  if (err != ESP_OK) {
    lastDriverError_ = err;
    return WiFiError::RadioStartFailed;
  }
  err = esp_wifi_set_mode(station ? WIFI_MODE_STA : WIFI_MODE_AP);
  if (err != ESP_OK) {
    lastDriverError_ = err;
    return WiFiError::RadioStartFailed;
  }
  err = esp_wifi_set_config(station ? WIFI_IF_STA : WIFI_IF_AP, static_cast<wifi_config_t*>(config));
  if (err != ESP_OK) {
    lastDriverError_ = err;
    return WiFiError::ConfigRejected;  // the radio was never started
  }
  resetLink();  // from here on only this session's events count
  radioStarted_ = true;  // set first, so a failed start is still stopped on clean-up
  startConfirmed_ = false;
  err = esp_wifi_start();
  if (err != ESP_OK) {
    lastDriverError_ = err;
    return WiFiError::RadioStartFailed;
  }
  startConfirmed_ = true;
  return WiFiError::None;
}

// Stops the radio and de-initializes the driver, if this object started them.
// Returns false (driverError set) if either step failed; the flags then still
// show what remains (radioStarted_: may be on; driverInitialized_: stopped
// but initialized), so the next call retries exactly that.
// Owns no radio or driver: returns true without touching anything, in
// particular not the shared event record, which may belong to another
// manager's session.
bool WiFiManager::shutdownRadio(int32_t& driverError) {
  driverError = 0;
  if (!radioStarted_ && !driverInitialized_) {
    return true;
  }
  if (radioStarted_) {
    // A confirmed start whose STOP has not arrived yet means this stop posts
    // one; reserve it before the call (atomically with the check), because the
    // event task may deliver it before the call returns.
    const bool reserved = startConfirmed_ && reserveStopEvent();
    const esp_err_t err = esp_wifi_stop();
    if (err != ESP_OK) {
      // Not stopped by this call (failure), or no driver to stop
      // (ESP_ERR_WIFI_NOT_INIT): either way no STOP event follows, so withdraw
      // this call's reservation if it is still outstanding.
      if (reserved) {
        cancelStopReservation();
      }
      if (err != ESP_ERR_WIFI_NOT_INIT) {
        driverError = err;
        return false;  // the radio may still be on
      }
      // No driver: nothing can be transmitting; treated as already stopped.
    }
    radioStarted_ = false;
    startConfirmed_ = false;
  }
  if (driverInitialized_) {
    // Radio stopped: overwrite the station credentials held by the driver
    // (best effort). The AP config is not overwritten: an empty AP config is
    // an open one, and it is freed with the driver anyway.
    wifi_mode_t current;
    if (esp_wifi_get_mode(&current) == ESP_OK && (current & WIFI_MODE_STA) != 0) {
      wifi_config_t empty;
      memset(&empty, 0, sizeof(empty));
      esp_wifi_set_config(WIFI_IF_STA, &empty);
    }
    const esp_err_t err = esp_wifi_deinit();
    if (err != ESP_OK && err != ESP_ERR_WIFI_NOT_INIT) {
      driverError = err;
      return false;  // radio stopped, driver still initialized
    }
    driverInitialized_ = false;
  }
  resetLink();  // this object's own session has ended
  scanState_ = WiFiScanState::Idle;  // a stopped radio has no scan
  scanTimeKnown_ = false;
  return true;
}

// Destructor only, after a successful shutdown (driver de-initialized):
// netifs, then handlers, then ownership. Returns false if a handler could not
// be unregistered (its handle is kept).
bool WiFiManager::releaseOwned() {
  if (staNetif_ != nullptr) {
    esp_netif_destroy_default_wifi(staNetif_);
    staNetif_ = nullptr;
  }
  if (apNetif_ != nullptr) {
    esp_netif_destroy_default_wifi(apNetif_);
    apNetif_ = nullptr;
  }
  const bool wifiOk = unregisterHandler(WIFI_EVENT, wifiEventHandler_);
  const bool ipOk = unregisterHandler(IP_EVENT, ipEventHandler_);
  releaseOwnershipIfIdle();
  return wifiOk && ipOk;
}

bool WiFiManager::ownsAnything() const {
  return driverInitialized_ || radioStarted_ || staNetif_ != nullptr || apNetif_ != nullptr ||
         wifiEventHandler_ != nullptr || ipEventHandler_ != nullptr;
}

void WiFiManager::releaseOwnershipIfIdle() {
  if (gOwner == this && !ownsAnything()) {
    gOwner = nullptr;
  }
}

void WiFiManager::resetRetry() {
  attemptTimeKnown_ = false;
  attemptOpen_ = false;
  attemptBaseline_ = 0;
  lastAttemptMs_ = 0;
  reconnectAttempts_ = 0;
  retryStartFailures_ = 0;
}

// One connect request. The timestamp and the disconnect baseline are taken
// before the call, so its outcome is attributed to this attempt and a
// rejected request also waits a full interval.
void WiFiManager::startAttempt(uint32_t nowMs) {
  saturatingIncrement(reconnectAttempts_);
  lastAttemptMs_ = nowMs;
  attemptBaseline_ = readLink().staDisconnects;
  if (esp_wifi_connect() == ESP_OK) {
    attemptOpen_ = true;
  } else {
    attemptOpen_ = false;
    saturatingIncrement(retryStartFailures_);
  }
}

// StationConnected: this session's events report association and an IPv4
// lease, AND the driver confirms the association now, AND the station netif
// holds a non-zero IPv4 address now. Event flags alone could be stale or
// still in flight; the synchronous queries alone could lag a disconnect.
bool WiFiManager::stationLinkUp() const {
  const LinkRecord link = readLink();
  if (!link.staGate || !link.staAssociated || !link.staHasIp) {
    return false;
  }
  wifi_ap_record_t ap;
  if (esp_wifi_sta_get_ap_info(&ap) != ESP_OK) {
    return false;
  }
  esp_netif_ip_info_t info;
  return readIpv4(staNetif_, info);
}

// Station started without a connection request, so the radio can scan.
WiFiError WiFiManager::startIdleStation() {
  WiFiError result = acquireShared();
  if (result != WiFiError::None) {
    return failStart(result);
  }
  int32_t err = 0;
  if (!shutdownRadio(err)) {
    lastDriverError_ = err;
    return failStart(WiFiError::ShutdownFailed);
  }
  resetRetry();
  result = ensureNetif(true);
  if (result != WiFiError::None) {
    return failStart(result);
  }
  wifi_config_t config;
  memset(&config, 0, sizeof(config));  // no SSID: the station never associates
  result = startDriver(true, &config);
  if (result != WiFiError::None) {
    return failStart(result);
  }
  lastDriverError_ = 0;
  memset(ssid_, 0, sizeof(ssid_));
  state_ = WiFiState::StationIdle;
  mode_ = WiFiLinkMode::Station;
  return WiFiError::None;
}

WiFiError WiFiManager::startScan() {
  if (scanState_ == WiFiScanState::Running) {
    return WiFiError::ScanFailed;
  }
  switch (state_) {
    case WiFiState::AccessPointStarting:
    case WiFiState::AccessPointActive:
      return WiFiError::ScanFailed;  // AP-only mode: the station interface is not running
    case WiFiState::Stopped:
    case WiFiState::Failed: {
      const WiFiError started = startIdleStation();
      if (started != WiFiError::None) {
        return started;
      }
      break;
    }
    case WiFiState::StationConnecting:
      // The driver cannot scan while it is still joining: abandon the attempt.
      esp_wifi_disconnect();
      attemptOpen_ = false;
      state_ = WiFiState::StationIdle;
      break;
    case WiFiState::StationIdle:
    case WiFiState::StationConnected:
      break;
  }

  portENTER_CRITICAL(&gLinkLock);
  gLink.scanPending = true;
  gLink.scanDone = false;
  gLink.scanOk = false;
  portEXIT_CRITICAL(&gLinkLock);

  wifi_scan_config_t scan;
  memset(&scan, 0, sizeof(scan));  // all channels, any SSID/BSSID
  scan.show_hidden = false;
  scan.scan_type = WIFI_SCAN_TYPE_ACTIVE;
  scan.scan_time.active.min = 60;   // ms per channel
  scan.scan_time.active.max = 150;
  if (esp_wifi_scan_start(&scan, false) != ESP_OK) {
    portENTER_CRITICAL(&gLinkLock);
    gLink.scanPending = false;
    portEXIT_CRITICAL(&gLinkLock);
    return WiFiError::ScanFailed;
  }
  scanState_ = WiFiScanState::Running;
  scanTimeKnown_ = false;  // timed from the next update()
  return WiFiError::None;
}

WiFiScanState WiFiManager::scanState() const {
  return scanState_;
}

size_t WiFiManager::takeScanResults(WiFiScanResult* out, size_t capacity) {
  if (scanState_ == WiFiScanState::Failed) {
    scanState_ = WiFiScanState::Idle;
    return 0;
  }
  if (scanState_ != WiFiScanState::Done) {
    return 0;
  }
  uint16_t fetched = static_cast<uint16_t>(kScanFetchLimit);
  if (esp_wifi_scan_get_ap_records(&fetched, gScanRecords) != ESP_OK) {
    fetched = 0;  // also frees the driver's list
  }
  scanState_ = WiFiScanState::Idle;
  portENTER_CRITICAL(&gLinkLock);
  gLink.scanDone = false;
  portEXIT_CRITICAL(&gLinkLock);

  // Strongest first (insertion sort over at most kScanFetchLimit records).
  for (uint16_t i = 1; i < fetched; ++i) {
    const wifi_ap_record_t key = gScanRecords[i];
    int j = static_cast<int>(i) - 1;
    while (j >= 0 && gScanRecords[j].rssi < key.rssi) {
      gScanRecords[j + 1] = gScanRecords[j];
      --j;
    }
    gScanRecords[j + 1] = key;
  }

  size_t limit = (capacity < kMaxScanResults) ? capacity : kMaxScanResults;
  if (out == nullptr) {
    limit = 0;
  }
  size_t n = 0;
  for (uint16_t i = 0; i < fetched && n < limit; ++i) {
    const wifi_ap_record_t& r = gScanRecords[i];
    WiFiScanResult& o = out[n];
    memset(o.ssid, 0, sizeof(o.ssid));
    memcpy(o.ssid, r.ssid, sizeof(o.ssid) - 1);  // r.ssid is 33 bytes, NUL-terminated
    o.rssi = r.rssi;
    o.channel = r.primary;
    o.secured = r.authmode != WIFI_AUTH_OPEN;
    ++n;
  }
  return n;
}

void WiFiManager::pollScan(uint32_t nowMs) {
  if (scanState_ != WiFiScanState::Running) {
    return;
  }
  if (!scanTimeKnown_) {
    scanStartMs_ = nowMs;
    scanTimeKnown_ = true;
  }
  const LinkRecord link = readLink();
  if (link.scanDone) {
    scanState_ = link.scanOk ? WiFiScanState::Done : WiFiScanState::Failed;
    return;
  }
  if (static_cast<uint32_t>(nowMs - scanStartMs_) >= kScanTimeoutMs) {
    cancelScan();
    scanState_ = WiFiScanState::Failed;
  }
}

void WiFiManager::cancelScan() {
  esp_wifi_scan_stop();
  portENTER_CRITICAL(&gLinkLock);
  gLink.scanPending = false;
  gLink.scanDone = false;
  portEXIT_CRITICAL(&gLinkLock);
}

}  // namespace visionx

#endif  // ARDUINO_ARCH_ESP32
