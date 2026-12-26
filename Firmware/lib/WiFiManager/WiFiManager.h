// VisionX V1 - Module 7: WiFiManager.
//
// Owns the Wi-Fi radio through the public ESP-IDF APIs bundled with the
// pinned framework (esp_wifi, esp_netif, esp_event): station mode (join an
// existing network, non-blocking reconnection driven by update()) or a WPA2
// access point, never both. Reports state, SSID, IPv4 address, gateway, RSSI
// and connection uptime, and runs non-blocking scans for NetworkSupervisor
// (Module 18), which decides which saved network to join.
//
// The access point is configured (SSID, WPA2 passphrase, auth mode) before the
// radio is started, so no open or default AP is ever started. The driver is
// initialized without NVS, with RAM configuration storage.
//
// No HTTP, WebSocket, BLE, phone protocol or file transfer; no Serial output,
// no delay(), no tasks of its own. Credentials are copied into the driver
// configuration only and never retained by this object or shown in the
// status. This header exposes no ESP-IDF types. The implementation
// (WiFiManager.cpp) is built for the ESP32 target only.
//
// Threading: call every method from one task (the main loop). ESP-IDF event
// callbacks run in the system event task and only update a small,
// spinlock-protected record that update() and status() read.
//
// Ownership: one WiFiManager at a time may own Wi-Fi, and no other code may
// initialize the Wi-Fi driver, create the default Wi-Fi netifs or use the
// Arduino WiFi object's lifecycle (WiFi.mode/begin/softAP); such conflicts are
// detected where possible and refused with DriverInUse. If a manager is
// destroyed while the driver could not be shut down, Wi-Fi stays blocked
// (DriverInUse for every later manager) until reboot.
#pragma once

#include <stddef.h>
#include <stdint.h>

namespace visionx {

enum class WiFiLinkMode : uint8_t {
  Off,          // radio not running
  Station,
  AccessPoint,
  Unknown,      // stopping the radio failed: it may still be on; call end()
};

enum class WiFiState : uint8_t {
  Stopped,              // nothing started, or after a successful end()
  StationIdle,          // station started without a connection request (for scanning)
  StationConnecting,    // station started and a connection requested; not connected
  StationConnected,     // associated AND an IPv4 address obtained (see update())
  AccessPointStarting,  // AP configured and started; the driver's start event not seen yet
  AccessPointActive,    // the driver reported the AP as started, and no stop since
  Failed,               // a start, the AP or a shutdown failed (see lastError, mode)
};

enum class WiFiError : uint8_t {
  None,
  InvalidSsid,              // null, empty or longer than kMaxSsidLength
  InvalidPassphrase,        // null, wrong length, or a character outside printable ASCII
  DriverInUse,              // another manager or other code owns (or blocked) Wi-Fi resources
  ResourceInitFailed,       // TCP/IP stack, event loop, handler or netif set-up failed
  RadioStartFailed,         // driver init, storage, mode or start failed
  ConfigRejected,           // the driver rejected the station / AP configuration
  StationStartFailed,       // the driver rejected the first connect request
  AccessPointStartTimeout,  // no AP start event within kApStartTimeoutMs (set by update())
  AccessPointStopped,       // the AP stopped without end() (set by update())
  ShutdownFailed,           // stopping or de-initializing the driver failed
  ScanFailed,               // startScan(): not possible in this state, or the driver refused it
};

enum class WiFiScanState : uint8_t {
  Idle,     // no scan requested, or the results were taken
  Running,  // started; the driver's scan-done event has not arrived yet
  Done,     // results ready for takeScanResults()
  Failed,   // the driver reported a failed scan, or no result within kScanTimeoutMs
};

// One access point found by a scan. Never contains a passphrase.
struct WiFiScanResult {
  char ssid[33];   // exact SSID bytes, NUL-terminated ("" for a hidden network)
  int8_t rssi;     // dBm
  uint8_t channel;
  bool secured;    // false: open network
};

// Snapshot for diagnostics. Never contains an SSID or passphrase.
struct WiFiStatus {
  WiFiState state;
  WiFiLinkMode mode;
  WiFiError lastError;           // see WiFiManager::status()
  char ssid[33];                 // station: network joined / being joined; AP: own SSID; else ""
  uint32_t connectedSinceMs;     // update() time StationConnected began; valid while connected
  uint32_t gatewayIpv4;          // station gateway (lwIP byte order); 0 = unknown
  uint8_t channel;               // while StationConnected; 0 otherwise
  int32_t lastDriverError;       // esp_err_t behind the last failure; 0 = none
  bool stationConnected;         // state == StationConnected (as of the last update())
  bool accessPointActive;        // state == AccessPointActive (as of the last update())
  bool resourcesHeld;            // this manager holds Wi-Fi resources (blocks other managers)
  char ipv4[16];                 // "a.b.c.d" of the active interface, otherwise ""
  int8_t rssiDbm;                // while StationConnected; 0 otherwise or if unavailable
  uint8_t lastDisconnectReason;  // station: wifi_err_reason_t of the last disconnect; 0 = none
  uint32_t reconnectAttempts;    // connect requests started by update(), saturating
  uint32_t retryStartFailures;   // of those, rejected by the driver, saturating
};

class WiFiManager {
 public:
  static constexpr size_t kMaxSsidLength = 32;          // bytes, without terminator
  static constexpr size_t kMinPassphraseLength = 8;     // WPA2 passphrase
  static constexpr size_t kMaxPassphraseLength = 63;    // WPA2 passphrase (64-hex PSK not supported)
  static constexpr uint32_t kRetryIntervalMs = 5000;    // minimum time between station attempts
  static constexpr uint32_t kAttemptTimeoutMs = 20000;  // an attempt still open after this is abandoned
  static constexpr uint32_t kApStartTimeoutMs = 5000;   // AP start event must arrive within this
  static constexpr uint8_t kApChannel = 1;
  static constexpr uint8_t kApMaxClients = 4;
  static constexpr size_t kMaxScanResults = 16;
  static constexpr uint32_t kScanTimeoutMs = 10000;

  // No hardware access.
  WiFiManager();
  // Stops the radio, de-initializes the driver and releases owned netifs and
  // event handlers. If any of that fails, nothing more is freed and Wi-Fi is
  // blocked for later managers until reboot (fail-stop; see README).
  ~WiFiManager();

  // One object owns the Wi-Fi subsystem: no copies.
  WiFiManager(const WiFiManager&) = delete;
  WiFiManager& operator=(const WiFiManager&) = delete;

  // Joins a network. ssid: 1-32 bytes. passphrase: "" = open network,
  // otherwise 8-63 printable ASCII characters (WPA2-PSK or better). Strings
  // are read only during the call. Invalid input: returns the error (recorded
  // as lastError) and changes nothing else. Valid input: always replaces the
  // current operation (the radio is stopped first), starts the station and
  // requests a connection, then returns without waiting. None means the
  // driver accepted the request (state StationConnecting), not that the
  // device is connected.
  WiFiError beginStation(const char* ssid, const char* passphrase);

  // Starts a WPA2-PSK access point (channel kApChannel, at most kApMaxClients
  // clients, SSID visible). passphrase: 8-63 printable ASCII characters; no
  // open access point. Same validation and replacement rules as
  // beginStation(). The configuration is accepted by the driver before the
  // radio starts. None: state AccessPointStarting; update() reports
  // AccessPointActive once the driver's AP start event has arrived, or fails
  // with AccessPointStartTimeout after kApStartTimeoutMs.
  WiFiError beginAccessPoint(const char* ssid, const char* passphrase);

  // Call every loop. Never waits. Station: follows the connection and starts
  // a retry at most every kRetryIntervalMs while not connected. AP: Starting
  // -> Active on the start event; a start timeout or an AP stop shuts the
  // radio down and enters Failed with AccessPointStartTimeout /
  // AccessPointStopped. Does nothing when Stopped or Failed.
  void update(uint32_t nowMs);

  // Stops and de-initializes the driver and clears retry state. Safe to call
  // repeatedly: Stopped returns None without touching the radio.
  // ShutdownFailed: state Failed, mode Unknown (radio may be on) or Off
  // (stopped, de-init failed); calling end() again retries. Netifs and event
  // handlers stay owned until destruction.
  WiFiError end();

  // Starts a non-blocking scan of all channels. From Stopped or Failed, the
  // station is first started without a connection (state StationIdle). A
  // connection attempt in progress (StationConnecting) is abandoned first
  // (StationIdle); a connected station keeps its connection while scanning.
  // Refused (ScanFailed, nothing changed) in access point mode or while a
  // scan is running. Does not change lastError unless starting the station
  // fails. update() reports the end of the scan through scanState().
  WiFiError startScan();
  WiFiScanState scanState() const;
  // Copies up to `capacity` (at most kMaxScanResults) results, strongest
  // first, frees the driver's list and returns the scan state to Idle.
  // Returns 0 unless scanState() is Done.
  size_t takeScanResults(WiFiScanResult* out, size_t capacity);

  WiFiState state() const;
  bool isConnected() const;          // state == StationConnected
  bool isAccessPointActive() const;  // state == AccessPointActive

  // Reads addresses and RSSI from the driver; never starts, retries or
  // changes anything. lastError: the result of the most recent
  // beginStation / beginAccessPoint / end call, or the AP failure update()
  // detected after it.
  WiFiStatus status() const;

 private:
  WiFiError finish(WiFiError result);     // records lastError_, returns result
  WiFiError failStart(WiFiError result);  // shut down, Failed; keeps the original driver error
  WiFiError acquireShared();
  WiFiError ensureNetif(bool station);
  WiFiError startDriver(bool station, void* config);
  bool shutdownRadio(int32_t& driverError);
  bool releaseOwned();
  bool ownsAnything() const;
  void releaseOwnershipIfIdle();
  void resetRetry();
  void startAttempt(uint32_t nowMs);
  bool stationLinkUp() const;
  void pollScan(uint32_t nowMs);
  void cancelScan();
  WiFiError startIdleStation();

  WiFiState state_;
  WiFiLinkMode mode_;
  WiFiError lastError_;
  int32_t lastDriverError_;

  // Resources owned by this object (shared ones are never torn down).
  bool driverInitialized_;   // esp_wifi_init() succeeded; esp_wifi_deinit() pending
  bool radioStarted_;        // esp_wifi_start() was called; esp_wifi_stop() pending
  bool startConfirmed_;      // that esp_wifi_start() returned ESP_OK (a stop event will follow a stop)
  void* staNetif_;           // esp_netif_t*, created here, or null
  void* apNetif_;            // esp_netif_t*, created here, or null
  void* wifiEventHandler_;   // esp_event_handler_instance_t, or null
  void* ipEventHandler_;     // esp_event_handler_instance_t, or null

  // Timing reference (station attempts; AP start timeout) and station retry state.
  bool attemptTimeKnown_;      // lastAttemptMs_ holds a real timestamp
  bool attemptOpen_;           // a connect request has not ended yet
  uint32_t attemptBaseline_;   // disconnect-event count when the attempt started
  uint32_t lastAttemptMs_;
  uint32_t reconnectAttempts_;
  uint32_t retryStartFailures_;

  // Status details (not secret).
  char ssid_[33];
  uint32_t connectedSinceMs_;

  // Scan state (see startScan()).
  WiFiScanState scanState_;
  bool scanTimeKnown_;
  uint32_t scanStartMs_;
};

}  // namespace visionx
