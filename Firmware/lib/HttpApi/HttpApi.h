#pragma once
// VisionX V1 - Module 21: HttpApi.
//
// The VisionX HTTP API v1 and WebSocket endpoint (API.md in the dashboard
// project), served by ESP-IDF's esp_http_server on config::kHttpPort:
//
//   GET  /                            device banner
//   GET  /api/status                  device, camera, storage, display, input, network, errors
//   GET  /api/network                 saved networks (no passphrases), last scan, mode
//   POST /api/network/mode            {"mode":"automatic"|"phonePriority"|"manual","slot":n}
//   POST /api/network/scan            scan now (still subject to the minimum scan interval)
//   POST /api/network/internet-check  ping test to the internet
//   GET  /api/photos?before=&limit=   photo list, newest first
//   GET  /api/photos/{id}             the JPEG, streamed from the card in 8 KB chunks
//   GET  /api/videos?before=&limit=   video list (MJPEG AVI), newest first, with metadata
//   GET  /api/videos/{id}             the AVI file, streamed in 8 KB chunks
//   POST /api/video/start             {"durationMs":n}: start a bounded recording
//   POST /api/video/stop              end the recording early
//   POST /api/display/bitmap          image pages for scripts the OLED font lacks
//   POST /api/capture                 take a photo (through the controller)
//   POST /api/display                 {"text":"...","durationMs":n[,"requestId":n]}: text on the OLED
//   POST /api/pair/show               public: show the pairing code on the OLED (never returned)
//   POST /api/network/setup           open the WPA2 setup network (website provisioning)
//   GET  /setup, /api/setup/state     setup page and its data   } only through the setup
//   POST /api/setup/networks|delete|rescan|finish                 } access point itself
//   GET  /ws                          WebSocket: device events
//   OPTIONS /*                        CORS preflight
//
// Authentication (DeviceAuth, Module 23): every endpoint except GET /,
// GET /api/info, POST /api/pair/show and OPTIONS needs "Authorization: Bearer <pairing code>".
// Wrong codes are rate-limited per client IP (401, then 429 with
// Retry-After). A WebSocket client must send {"type":"auth","token":"..."}
// within kAuthTimeoutMs after the handshake; until then it receives nothing
// and it is closed if the code is wrong or missing. The code never appears in
// a URL, a log line or an error message.
//
// CORS: only the origins in config::kDashboardOrigins get
// Access-Control-Allow-Origin (same-origin pages need none). CORS is not
// authentication. No endpoint accepts or returns a Wi-Fi passphrase.
//
// Handlers run in the server's own task and never call a manager: they read
// ApiBridge's snapshot or hand a request to the main loop through ApiBridge.
// The server task is pinned to core 0; the Arduino loop runs on core 1.
// The definitions (HttpApi.cpp) are built for the ESP32 target only.

#include <stddef.h>
#include <stdint.h>

#include "ApiBridge.h"
#include "DeviceAuth.h"

namespace visionx {

class HttpApi {
 public:
  static constexpr uint8_t kMaxWebSocketClients = 4;
  static constexpr uint32_t kRequestTimeoutMs = 5000;
  static constexpr uint32_t kCaptureTimeoutMs = 18000;
  static constexpr uint32_t kAuthTimeoutMs = 5000;  // WebSocket: time to send the auth message

  HttpApi(ApiBridge& bridge, DeviceAuth& auth);
  ~HttpApi();

  HttpApi(const HttpApi&) = delete;
  HttpApi& operator=(const HttpApi&) = delete;

  // Starts the server (needs the TCP/IP stack, which WiFiManager starts).
  // True if it is running. Calling it again while running returns true.
  bool begin(uint16_t port);
  bool running() const;
  void end();

  // Main loop. Loads the stored pairing code (call once at startup). begin()
  // creates one if none exists: by then Wi-Fi is on, so the hardware RNG is
  // a true random source.
  void prepare();
  // The pairing code grouped for display; false if none exists yet.
  bool pairingCode(char (&out)[DeviceAuth::kFormattedLength + 1]);
  // Replaces the pairing code (saved to NVS first) and closes every
  // WebSocket session, so every paired dashboard must pair again. False if
  // the new code could not be saved (the old one stays valid).
  bool rotateToken();

 private:
  friend struct HttpApiAccess;

  void addClient(int fd);
  void removeClient(int fd);
  bool authenticateClient(int fd, const char* token, size_t length, uint32_t clientId);
  void closeExpiredClients(uint32_t nowMs);
  bool ensureToken();
  void publishClientCount();
  void queueWork();
  void sendPending();
  void sendToClients(const char* text, size_t length);

  ApiBridge& bridge_;
  DeviceAuth& auth_;
  void* server_;  // httpd_handle_t
  int clientFds_[kMaxWebSocketClients];
  bool authed_[kMaxWebSocketClients];          // sent a valid pairing code
  uint32_t authDeadlineMs_[kMaxWebSocketClients];
  bool helloPending_[kMaxWebSocketClients];
  bool workQueued_;
  bool closeAllPending_;  // rotateToken(): end every session in the server task
};

}  // namespace visionx
