#pragma once
// VisionX V1 - Module 22: DeviceConsole.
//
// The USB serial console (115200 baud, `pio device monitor`): a timestamped
// event log and a small command line for provisioning Wi-Fi networks and
// reading the device status. It is the only module that uses Serial.
//
//   help                         list the commands
//   status                       device, storage, camera, network summary
//   errors                       recent error records
//   wifi list                    saved networks (SSID and flags, never passphrases)
//   wifi scan                    scan and list visible networks with numbers
//   wifi add <n> [phone]         save network <n> from the last scan list; asks for the
//                                password without echoing it
//   wifi add                     type the SSID, then the password
//   wifi del <slot>              forget a saved network
//   wifi phone <slot> on|off     mark / unmark a saved network as the phone hotspot
//   wifi mode auto|phone         selection mode
//   wifi mode manual <slot>
//   wifi check                   internet reachability test (ping)
//   wifi setup [stop]            open (close) the WPA2 setup network for website provisioning
//   wifi forget-all              forget every network (asks for "yes")
//   auth show                    print the dashboard pairing code (explicit local request)
//   auth new                     replace the pairing code; every dashboard must pair
//                                again (asks for "yes")
//
// Passphrases are read character by character, echoed as '*', handed to
// NetworkStore and wiped from the console's buffers; they are never printed
// or logged. Prefer "wifi add <n>" for SSIDs with unusual characters (for
// example a phone hotspot named with a typographic apostrophe), so the
// exact SSID bytes come from the scan.
//
// Output never blocks: the TX timeout is 0 and a line that does not fit the
// USB buffer is dropped (droppedLines()). Input is polled in update().
// The definitions (DeviceConsole.cpp) are built for the ESP32 target only.

#include <stddef.h>
#include <stdint.h>

#include "ApiBridge.h"
#include "HttpApi.h"
#include "NetworkStore.h"
#include "NetworkSupervisor.h"

namespace visionx {

class DeviceConsole {
 public:
  static constexpr uint32_t kBaudRate = 115200;
  static constexpr size_t kLineLength = 96;

  DeviceConsole(NetworkSupervisor& network, ApiBridge& api, HttpApi& http);

  DeviceConsole(const DeviceConsole&) = delete;
  DeviceConsole& operator=(const DeviceConsole&) = delete;

  void begin();
  // Reads pending input and runs at most one command. Never blocks.
  void update(uint32_t nowMs);

  // One log line, prefixed with the uptime. Never pass a passphrase.
  void log(const char* format, ...) __attribute__((format(printf, 2, 3)));

  uint32_t droppedLines() const;

 private:
  enum class InputMode : uint8_t { Command, Ssid, Password, ConfirmForgetAll, ConfirmNewToken };

  void handleLine(uint32_t nowMs);
  void runCommand(char* line, uint32_t nowMs);
  void wifiCommand(char* args, uint32_t nowMs);
  void authCommand(char* args);
  void startAdd(const char* ssid, bool phone, bool openAllowed);
  void finishAdd();
  void printStatus(uint32_t nowMs);
  void printErrors();
  void printSaved();
  void printScan();
  void print(const char* format, ...) __attribute__((format(printf, 2, 3)));
  void write(const char* text, size_t length);
  void prompt();

  NetworkSupervisor& network_;
  ApiBridge& api_;
  HttpApi& http_;
  bool started_;
  InputMode mode_;
  char line_[kLineLength + 1];
  size_t lineLength_;
  bool lastWasCr_;
  char pendingSsid_[NetworkStore::kMaxSsidLength + 1];
  bool pendingPhone_;
  bool pendingOpenAllowed_;
  char password_[NetworkStore::kMaxPassphraseLength + 2];
  size_t passwordLength_;
  bool passwordTooLong_;
  bool waitingForScan_;
  uint32_t scanIdBefore_;
  uint32_t scanRequestMs_;
  uint32_t droppedLines_;
};

}  // namespace visionx
