// VisionX V1 - Module 22: DeviceConsole, ESP32 implementation (USB CDC Serial).
#if defined(ARDUINO_ARCH_ESP32)

#include "DeviceConsole.h"
#include "Util.h"

#include <Arduino.h>
#include <stdarg.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#include "EnumNames.h"
#include "config.h"

namespace visionx {

constexpr uint32_t DeviceConsole::kBaudRate;
constexpr size_t DeviceConsole::kLineLength;

namespace {

const uint32_t kScanWaitMs = 20000;
const size_t kOutputLine = 200;

DeviceSnapshot gConsoleSnapshot;  // main loop only (too large for the stack)
NetworkScanEntry gConsoleScan[NetworkSupervisor::kMaxScanEntries];

// SSIDs are printed byte for byte (UTF-8 passes through) except control
// characters, which become '?'.
void printableSsid(const char* ssid, char (&out)[34]) {
  size_t n = 0;
  for (; n < 32 && ssid[n] != '\0'; ++n) {
    const unsigned char c = static_cast<unsigned char>(ssid[n]);
    out[n] = (c < 0x20 || c == 0x7F) ? '?' : static_cast<char>(c);
  }
  out[n] = '\0';
}

bool parseSlot(const char* text, uint8_t& out) {
  if (text == nullptr || text[0] < '0' || text[0] > '9' || text[1] != '\0') {
    return false;
  }
  const int v = text[0] - '0';
  if (v >= static_cast<int>(NetworkStore::kMaxNetworks)) {
    return false;
  }
  out = static_cast<uint8_t>(v);
  return true;
}

bool parseIndex(const char* text, size_t& out) {
  if (text == nullptr || *text == '\0') {
    return false;
  }
  size_t v = 0;
  for (const char* p = text; *p != '\0'; ++p) {
    if (*p < '0' || *p > '9' || v > 1000) {
      return false;
    }
    v = v * 10 + static_cast<size_t>(*p - '0');
  }
  out = v;
  return true;
}

const char* storeResultText(NetworkStoreResult r) {
  switch (r) {
    case NetworkStoreResult::Ok: return "ok";
    case NetworkStoreResult::InvalidSsid: return "invalid SSID (1-32 bytes, no control characters)";
    case NetworkStoreResult::InvalidPassphrase:
      return "invalid password (8-63 printable ASCII characters, or empty for an open network)";
    case NetworkStoreResult::InvalidSlot: return "no network in that slot";
    case NetworkStoreResult::Full: return "all slots are used; delete one first ('wifi del <slot>')";
    case NetworkStoreResult::PersistFailed:
      return "changed for this session only: writing NVS failed";
    case NetworkStoreResult::NotLoaded: return "network storage is not loaded";
  }
  return "unknown result";
}

}  // namespace

DeviceConsole::DeviceConsole(NetworkSupervisor& network, ApiBridge& api, HttpApi& http)
    : network_(network),
      api_(api),
      http_(http),
      started_(false),
      mode_(InputMode::Command),
      lineLength_(0),
      lastWasCr_(false),
      pendingPhone_(false),
      pendingOpenAllowed_(false),
      passwordLength_(0),
      passwordTooLong_(false),
      waitingForScan_(false),
      scanIdBefore_(0),
      scanRequestMs_(0),
      droppedLines_(0) {
  memset(line_, 0, sizeof(line_));
  memset(pendingSsid_, 0, sizeof(pendingSsid_));
  memset(password_, 0, sizeof(password_));
}

void DeviceConsole::begin() {
  if (started_) {
    return;
  }
  Serial.begin(kBaudRate);
#if ARDUINO_USB_MODE && ARDUINO_USB_CDC_ON_BOOT
  Serial.setTxTimeoutMs(0);  // never wait for a host that is not reading
#endif
  started_ = true;
  print("\r\nVisionX V1 firmware %s. Type 'help' for commands.\r\n", config::kFirmwareVersion);
}

uint32_t DeviceConsole::droppedLines() const {
  return droppedLines_;
}

void DeviceConsole::write(const char* text, size_t length) {
  if (!started_ || length == 0) {
    return;
  }
  if (Serial.availableForWrite() < static_cast<int>(length)) {
    if (droppedLines_ != UINT32_MAX) {
      ++droppedLines_;
    }
    return;
  }
  Serial.write(reinterpret_cast<const uint8_t*>(text), length);
}

void DeviceConsole::print(const char* format, ...) {
  char buffer[kOutputLine];
  va_list args;
  va_start(args, format);
  const int n = vsnprintf(buffer, sizeof(buffer), format, args);
  va_end(args);
  if (n > 0) {
    write(buffer, (static_cast<size_t>(n) < sizeof(buffer)) ? static_cast<size_t>(n)
                                                              : sizeof(buffer) - 1);
  }
}

void DeviceConsole::log(const char* format, ...) {
  char buffer[kOutputLine];
  const uint32_t now = millis();
  int n = snprintf(buffer, sizeof(buffer), "[%6lu.%03lu] ", static_cast<unsigned long>(now / 1000),
                   static_cast<unsigned long>(now % 1000));
  if (n < 0) {
    return;
  }
  size_t used = static_cast<size_t>(n);
  va_list args;
  va_start(args, format);
  n = vsnprintf(buffer + used, sizeof(buffer) - used - 2, format, args);
  va_end(args);
  if (n < 0) {
    return;
  }
  used += (static_cast<size_t>(n) < sizeof(buffer) - used - 2) ? static_cast<size_t>(n)
                                                                : sizeof(buffer) - used - 3;
  buffer[used++] = '\r';
  buffer[used++] = '\n';
  write(buffer, used);
}

void DeviceConsole::prompt() {
  write("> ", 2);
}

void DeviceConsole::update(uint32_t nowMs) {
  if (!started_) {
    return;
  }
  while (Serial.available() > 0) {
    const int c = Serial.read();
    if (c < 0) {
      break;
    }
    if (c == '\r' || c == '\n') {
      if (c == '\n' && lastWasCr_) {
        lastWasCr_ = false;
        continue;  // the \n of a \r\n pair
      }
      lastWasCr_ = (c == '\r');
      write("\r\n", 2);
      handleLine(nowMs);
      return;  // at most one command per update
    }
    lastWasCr_ = false;
    if (c == 0x03) {  // Ctrl-C: cancel any input
      secureZero(password_, sizeof(password_));
      passwordLength_ = 0;
      passwordTooLong_ = false;
      lineLength_ = 0;
      mode_ = InputMode::Command;
      write("^C\r\n", 4);
      prompt();
      continue;
    }
    if (c == 0x08 || c == 0x7F) {  // backspace
      if (mode_ == InputMode::Password) {
        if (passwordLength_ > 0) {
          --passwordLength_;
          password_[passwordLength_] = '\0';
          write("\b \b", 3);
        }
      } else if (lineLength_ > 0) {
        --lineLength_;
        write("\b \b", 3);
      }
      continue;
    }
    if (c < 0x20) {
      continue;
    }
    if (mode_ == InputMode::Password) {
      if (passwordLength_ < NetworkStore::kMaxPassphraseLength) {
        password_[passwordLength_++] = static_cast<char>(c);
        password_[passwordLength_] = '\0';
        write("*", 1);
      } else {
        passwordTooLong_ = true;
      }
      continue;
    }
    if (lineLength_ < kLineLength) {
      line_[lineLength_++] = static_cast<char>(c);
      const char echo = static_cast<char>(c);
      write(&echo, 1);
    }
  }

  if (waitingForScan_) {
    if (network_.lastScanId() != scanIdBefore_) {
      waitingForScan_ = false;
      printScan();
      prompt();
    } else if (static_cast<uint32_t>(nowMs - scanRequestMs_) >= kScanWaitMs) {
      waitingForScan_ = false;
      print("No scan result yet (the device scans at most every 10 s, and not while it is "
            "joining a network). Try 'wifi scan' again.\r\n");
      prompt();
    }
  }
}

void DeviceConsole::handleLine(uint32_t nowMs) {
  if (mode_ == InputMode::Password) {
    finishAdd();
    prompt();
    return;
  }
  line_[lineLength_] = '\0';
  lineLength_ = 0;
  if (mode_ == InputMode::Ssid) {
    mode_ = InputMode::Command;
    if (!NetworkStore::isValidSsid(line_)) {
      print("Invalid SSID (1-32 bytes, no control characters).\r\n");
      prompt();
      return;
    }
    startAdd(line_, pendingPhone_, true);
    return;
  }
  if (mode_ == InputMode::ConfirmForgetAll) {
    mode_ = InputMode::Command;
    if (strcmp(line_, "yes") == 0) {
      const NetworkStoreResult r = network_.store().clearAll();
      print("Forget all networks: %s.\r\n", storeResultText(r));
    } else {
      print("Cancelled.\r\n");
    }
    prompt();
    return;
  }
  if (mode_ == InputMode::ConfirmNewToken) {
    mode_ = InputMode::Command;
    if (strcmp(line_, "yes") == 0) {
      if (http_.rotateToken()) {
        print("New pairing code created; every dashboard must pair again. 'auth show' prints it.\r\n");
        log("Pairing code replaced (console)");
      } else {
        print("Could not save a new pairing code; the old one stays valid.\r\n");
      }
    } else {
      print("Cancelled.\r\n");
    }
    prompt();
    return;
  }
  runCommand(line_, nowMs);
  if (mode_ == InputMode::Command && !waitingForScan_) {
    prompt();
  }
}

void DeviceConsole::runCommand(char* line, uint32_t nowMs) {
  char* rest = nullptr;
  char* command = strtok_r(line, " \t", &rest);
  if (command == nullptr) {
    return;
  }
  if (strcmp(command, "help") == 0) {
    print("Commands:\r\n"
          "  status | errors\r\n"
          "  wifi list | wifi scan | wifi check\r\n"
          "  wifi add <n> [phone]     save network <n> from 'wifi scan'\r\n"
          "  wifi add [phone]         type the SSID yourself\r\n"
          "  wifi del <slot> | wifi phone <slot> on|off | wifi forget-all\r\n"
          "  wifi mode auto | wifi mode phone | wifi mode manual <slot>\r\n"
          "  wifi setup | wifi setup stop   setup network + website (192.168.4.1/setup)\r\n"
          "  auth show | auth new       dashboard pairing code\r\n"
          "Passwords are never shown or logged. Ctrl-C cancels an entry.\r\n");
    return;
  }
  if (strcmp(command, "status") == 0) {
    printStatus(nowMs);
    return;
  }
  if (strcmp(command, "errors") == 0) {
    printErrors();
    return;
  }
  if (strcmp(command, "wifi") == 0) {
    wifiCommand(rest, nowMs);
    return;
  }
  if (strcmp(command, "auth") == 0) {
    authCommand(rest);
    return;
  }
  print("Unknown command '%s'. Type 'help'.\r\n", command);
}

void DeviceConsole::wifiCommand(char* args, uint32_t nowMs) {
  char* rest = nullptr;
  char* sub = strtok_r(args, " \t", &rest);
  char* arg1 = strtok_r(nullptr, " \t", &rest);
  char* arg2 = strtok_r(nullptr, " \t", &rest);
  NetworkStore& store = network_.store();

  if (sub == nullptr || strcmp(sub, "list") == 0) {
    printSaved();
    return;
  }
  if (strcmp(sub, "scan") == 0) {
    scanIdBefore_ = network_.lastScanId();
    scanRequestMs_ = nowMs;
    waitingForScan_ = true;
    network_.requestScan();
    print("Scanning...\r\n");
    return;
  }
  if (strcmp(sub, "add") == 0) {
    const bool phoneFirst = arg1 != nullptr && strcmp(arg1, "phone") == 0;
    size_t index = 0;
    if (arg1 == nullptr || phoneFirst) {
      pendingPhone_ = phoneFirst;
      mode_ = InputMode::Ssid;
      print("SSID (exactly as broadcast; Ctrl-C cancels): ");
      return;
    }
    if (!parseIndex(arg1, index)) {
      print("Usage: wifi add <n> [phone]   (n from 'wifi scan')\r\n");
      return;
    }
    const size_t n = network_.lastScan(gConsoleScan, NetworkSupervisor::kMaxScanEntries);
    if (index == 0 || index > n) {
      print("No network %u in the last scan; run 'wifi scan' first.\r\n",
            static_cast<unsigned>(index));
      return;
    }
    const NetworkScanEntry& e = gConsoleScan[index - 1];
    char ssid[sizeof(e.ssid)];
    memcpy(ssid, e.ssid, sizeof(ssid));
    ssid[sizeof(ssid) - 1] = '\0';
    if (ssid[0] == '\0') {
      print("That network hides its SSID; use 'wifi add' and type it.\r\n");
      return;
    }
    const bool phone = arg2 != nullptr && strcmp(arg2, "phone") == 0;
    startAdd(ssid, phone, !e.secured);
    return;
  }
  if (strcmp(sub, "del") == 0) {
    uint8_t slot = 0;
    if (!parseSlot(arg1, slot)) {
      print("Usage: wifi del <slot>   (slot from 'wifi list')\r\n");
      return;
    }
    print("Delete slot %u: %s.\r\n", slot, storeResultText(store.remove(slot)));
    return;
  }
  if (strcmp(sub, "phone") == 0) {
    uint8_t slot = 0;
    const bool on = arg2 != nullptr && strcmp(arg2, "on") == 0;
    const bool off = arg2 != nullptr && strcmp(arg2, "off") == 0;
    if (!parseSlot(arg1, slot) || (!on && !off)) {
      print("Usage: wifi phone <slot> on|off\r\n");
      return;
    }
    print("Phone hotspot flag: %s.\r\n", storeResultText(store.setPhoneHotspot(slot, on)));
    return;
  }
  if (strcmp(sub, "mode") == 0) {
    NetworkMode mode = NetworkMode::Automatic;
    if (!parseNetworkMode(arg1, mode)) {
      print("Usage: wifi mode auto | wifi mode phone | wifi mode manual <slot>\r\n");
      return;
    }
    uint8_t slot = 0;
    if (mode == NetworkMode::Manual && !parseSlot(arg2, slot)) {
      print("Usage: wifi mode manual <slot>\r\n");
      return;
    }
    if (!network_.setMode(mode, slot)) {
      print("Mode not changed.\r\n");
      return;
    }
    if (mode == NetworkMode::Manual) {
      print("Mode: manual (slot %u). Not saved across reboots.\r\n", slot);
    } else {
      print("Mode: %s. Not saved across reboots.\r\n", networkModeName(mode));
    }
    return;
  }
  if (strcmp(sub, "setup") == 0) {
    if (arg1 != nullptr && strcmp(arg1, "stop") == 0) {
      network_.stopSetup(nowMs);
      print("Setup network closing.\r\n");
    } else if (network_.startSetup(false, nowMs)) {
      print("Opening the setup network; its name follows in the log, its password is on the "
            "display.\r\n");
    } else {
      print("The setup network is already open ('wifi setup stop' closes it).\r\n");
    }
    return;
  }
  if (strcmp(sub, "check") == 0) {
    if (network_.requestInternetCheck()) {
      print("Internet test started; see 'status' in a few seconds.\r\n");
    } else {
      print("Not connected to Wi-Fi (or a test is already running).\r\n");
    }
    return;
  }
  if (strcmp(sub, "forget-all") == 0) {
    mode_ = InputMode::ConfirmForgetAll;
    print("Forget every saved network? Type 'yes' to confirm: ");
    return;
  }
  print("Unknown wifi command. Type 'help'.\r\n");
}

// The pairing code is printed only on this explicit request over USB (a
// person with the device in hand); the event log never contains it.
void DeviceConsole::authCommand(char* args) {
  char* rest = nullptr;
  char* sub = strtok_r(args, " \t", &rest);
  if (sub != nullptr && strcmp(sub, "show") == 0) {
    char code[DeviceAuth::kFormattedLength + 1];
    if (http_.pairingCode(code)) {
      print("Pairing code: %s\r\nEnter it in the dashboard's pairing box. Keep it private.\r\n", code);
      secureZero(code, sizeof(code));
    } else {
      print("No pairing code yet: it is created when the glasses first join Wi-Fi.\r\n");
    }
    return;
  }
  if (sub != nullptr && strcmp(sub, "new") == 0) {
    mode_ = InputMode::ConfirmNewToken;
    print("Replace the pairing code? Every paired dashboard stops working. Type 'yes': ");
    return;
  }
  print("Usage: auth show | auth new\r\n");
}

void DeviceConsole::startAdd(const char* ssid, bool phone, bool openAllowed) {
  memset(pendingSsid_, 0, sizeof(pendingSsid_));
  strncpy(pendingSsid_, ssid, NetworkStore::kMaxSsidLength);
  pendingPhone_ = phone;
  pendingOpenAllowed_ = openAllowed;
  secureZero(password_, sizeof(password_));
  passwordLength_ = 0;
  passwordTooLong_ = false;
  mode_ = InputMode::Password;
  char shown[34];
  printableSsid(pendingSsid_, shown);
  if (openAllowed) {
    print("Password for \"%s\" (not shown; Enter alone = open network): ", shown);
  } else {
    print("Password for \"%s\" (not shown): ", shown);
  }
}

void DeviceConsole::finishAdd() {
  mode_ = InputMode::Command;
  password_[passwordLength_] = '\0';
  const bool tooLong = passwordTooLong_;
  const bool empty = passwordLength_ == 0;
  NetworkStoreResult r = NetworkStoreResult::InvalidPassphrase;
  uint8_t slot = 0;
  if (!tooLong && !(empty && !pendingOpenAllowed_)) {
    r = network_.store().add(pendingSsid_, password_, pendingPhone_, &slot);
  }
  secureZero(password_, sizeof(password_));
  passwordLength_ = 0;
  passwordTooLong_ = false;

  char shown[34];
  printableSsid(pendingSsid_, shown);
  if (empty && !pendingOpenAllowed_) {
    print("\"%s\" is a secured network; a password is required. Nothing saved.\r\n", shown);
    return;
  }
  if (r == NetworkStoreResult::Ok || r == NetworkStoreResult::PersistFailed) {
    print("Saved \"%s\" in slot %u%s: %s. VisionX connects automatically.\r\n", shown, slot,
          pendingPhone_ ? " (phone hotspot)" : "", storeResultText(r));
    return;
  }
  print("Not saved: %s.\r\n", storeResultText(r));
}

void DeviceConsole::printSaved() {
  const NetworkStore& store = network_.store();
  const NetworkStatus status = network_.status(millis());
  print("Saved networks (%u of %u):\r\n", static_cast<unsigned>(store.count()),
        static_cast<unsigned>(NetworkStore::kMaxNetworks));
  for (uint8_t slot = 0; slot < NetworkStore::kMaxNetworks; ++slot) {
    SavedNetwork n;
    if (!store.get(slot, n)) {
      continue;
    }
    char shown[34];
    printableSsid(n.ssid, shown);
    print("  slot %u  \"%s\"%s%s, %u connection(s)%s\r\n", slot, shown,
          n.phoneHotspot ? "  [phone hotspot]" : "", n.open ? "  [open]" : "",
          static_cast<unsigned>(n.successes),
          (status.currentSlot == static_cast<int>(slot)) ? "  <- in use" : "");
  }
  if (status.mode == NetworkMode::Manual) {
    print("Mode: manual (slot %d)\r\n", status.manualSlot);
  } else {
    print("Mode: %s\r\n", networkModeName(status.mode));
  }
}

void DeviceConsole::printScan() {
  const size_t n = network_.lastScan(gConsoleScan, NetworkSupervisor::kMaxScanEntries);
  if (n == 0) {
    print("No networks found.\r\n");
    return;
  }
  const NetworkStore& store = network_.store();
  print("Visible networks (strongest first):\r\n");
  for (size_t i = 0; i < n; ++i) {
    const NetworkScanEntry& e = gConsoleScan[i];
    char ssid[sizeof(e.ssid)];
    memcpy(ssid, e.ssid, sizeof(ssid));
    ssid[sizeof(ssid) - 1] = '\0';
    char shown[34];
    printableSsid(ssid, shown);
    print("  %2u  %-32s %4d dBm  ch %2u  %s%s\r\n", static_cast<unsigned>(i + 1),
          shown[0] != '\0' ? shown : "(hidden)", e.rssi, e.channel, e.secured ? "secured" : "open",
          store.findSsid(ssid) >= 0 ? "  [saved]" : "");
  }
  print("Save one with: wifi add <number>   (add 'phone' for the phone hotspot)\r\n");
}

void DeviceConsole::printStatus(uint32_t nowMs) {
  const bool known = api_.readSnapshot(gConsoleSnapshot);
  const DeviceSnapshot& s = gConsoleSnapshot;
  const NetworkStatus n = network_.status(nowMs);
  print("VisionX V1 %s, up %lu s\r\n", config::kFirmwareVersion,
        static_cast<unsigned long>(nowMs / 1000));
  if (known) {
    print("State: %s%s%s\r\n", StateMachine::stateName(s.state),
          (s.faultText != nullptr && s.faultText[0] != '\0') ? "  fault: " : "",
          (s.faultText != nullptr) ? s.faultText : "");
    print("Camera: %s (PID 0x%02X), last error %s, %lu failed capture(s)\r\n",
          cameraStateName(s.camera.state), s.camera.sensorPid, cameraErrorName(s.camera.lastError),
          static_cast<unsigned long>(s.camera.captureFailures));
    if (s.storage.capacityKnown) {
      print("Storage: %s %s, %lu photo(s), %lu MB free of %lu MB, last %s\r\n",
            storageStateName(s.storage.state), storageCardTypeName(s.storage.cardType),
            static_cast<unsigned long>(s.storage.imageCount),
            static_cast<unsigned long>(s.storage.freeBytes / (1024ull * 1024ull)),
            static_cast<unsigned long>(s.storage.totalBytes / (1024ull * 1024ull)),
            s.storage.lastSavedName[0] != '\0' ? s.storage.lastSavedName : "-");
    } else {
      print("Storage: %s (last result %s)\r\n", storageStateName(s.storage.state),
            storageResultName(s.storage.lastResult));
    }
    if (s.displayPanelFound) {
      print("Display: %s, panel at 0x%02X\r\n", displayStateName(s.display.state),
            s.displayAddress);
    } else {
      print("Display: %s (%s), no panel found\r\n", displayStateName(s.display.state),
            displayErrorName(s.display.lastError));
    }
    print("Touch: %s%s, encoder position %ld\r\n", touchStateName(s.touch.state),
          s.touch.polarityProvisional ? " (polarity provisional)" : "",
          static_cast<long>(s.encoderPosition));
  } else {
    print("Device status not published yet.\r\n");
  }

  char shown[34];
  printableSsid(n.ssid, shown);
  if (n.connected) {
    print("Wi-Fi: connected to \"%s\", %s, %d dBm, channel %u, up %lu s, %lu reconnect(s)\r\n",
          shown, n.ipv4, n.rssiDbm, n.channel, static_cast<unsigned long>(n.connectedForMs / 1000),
          static_cast<unsigned long>(n.reconnectCount));
    print("Open http://%s/ or http://%s.local/\r\n", n.ipv4, config::kMdnsHostname);
  } else {
    print("Wi-Fi: %s%s%s%s, %u saved network(s)\r\n", wifiStateName(n.wifiState),
          shown[0] != '\0' ? " \"" : "", shown, shown[0] != '\0' ? "\"" : "", n.savedCount);
    if (n.savedCount == 0) {
      print("No network saved yet: run 'wifi scan', then 'wifi add <number>'.\r\n");
    }
  }
  if (n.mode == NetworkMode::Manual) {
    print("Selection: manual (slot %d), %s", n.manualSlot, networkPolicyStateName(n.policyState));
  } else {
    print("Selection: %s, %s", networkModeName(n.mode), networkPolicyStateName(n.policyState));
  }
  if (n.waitRemainingMs != 0) {
    print(", next scan in %lu s", static_cast<unsigned long>(n.waitRemainingMs / 1000));
  }
  print(", %lu scan(s)\r\n", static_cast<unsigned long>(n.scanCount));
  if (n.qualityKnown) {
    print("Gateway: %u ms, %u%% loss (%lu s ago)\r\n", n.latencyMs, n.lossPercent,
          static_cast<unsigned long>(n.qualityAgeMs / 1000));
  }
  print("Internet: %s\r\n", internetStateName(n.internet));
  const ApiClientActivity a = api_.clientActivity();
  if (a.requestSeen) {
    print("Dashboard: %u WebSocket client(s), last request %lu s ago\r\n", a.webSocketClients,
          static_cast<unsigned long>((nowMs - a.lastRequestMs) / 1000));
  } else {
    print("Dashboard: no request yet\r\n");
  }
  if (a.webSocketClients != 0 || api_.droppedEvents() != 0 || droppedLines_ != 0) {
    print("Dropped: %lu live event(s), %lu console line(s)\r\n",
          static_cast<unsigned long>(api_.droppedEvents()), static_cast<unsigned long>(droppedLines_));
  }
}

void DeviceConsole::printErrors() {
  if (!api_.readSnapshot(gConsoleSnapshot)) {
    print("Device status not published yet.\r\n");
    return;
  }
  const DeviceSnapshot& s = gConsoleSnapshot;
  print("Errors since boot: %lu warning(s), %lu error(s), %lu critical\r\n",
        static_cast<unsigned long>(s.errorStats.warnings),
        static_cast<unsigned long>(s.errorStats.errors),
        static_cast<unsigned long>(s.errorStats.criticals));
  for (uint8_t i = 0; i < s.recentErrorCount && i < kApiRecentErrors; ++i) {
    const ErrorRecord& r = s.recentErrors[i];
    print("  #%lu at %lu ms: %s %s %s (%s)\r\n", static_cast<unsigned long>(r.sequence),
          static_cast<unsigned long>(r.timeMs), ErrorManager::severityName(r.severity),
          ErrorManager::sourceName(r.source), ErrorManager::eventName(r.event),
          errorCodeName(r.source, r.code));
  }
}

}  // namespace visionx

#endif  // ARDUINO_ARCH_ESP32
