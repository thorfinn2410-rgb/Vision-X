#pragma once
// VisionX V1 - Module 24: Bluetooth LE link (GATT server).
//
// An additive transport next to Wi-Fi. It serves BleSession requests (status,
// capture, OLED text, video start/stop, photo list) through the same
// ApiBridge as the HTTP API, so the controller handles a Bluetooth command
// exactly like an HTTP one. Media files are not transferred over BLE.
//
// GATT service 06dacb59-9c74-4e1e-b56a-25455179ed5a:
//   Info     12eeae5a-9ed6-46d0-8c43-e27e7eb1910b  read (no encryption): JSON
//            {"name","firmware","protocol","framing","mtu","service":"VisionX"}
//            (protocol: BleSession JSON version; framing: BleFraming version)
//   Request  d49d89fc-1f3e-4322-8cdc-8bd157ad8102  write: BleFraming frames
//   Response 01e1018a-01f9-42dd-815a-d7e837ef3c17  notify: BleFraming frames
//            (responses and events)
// Request and Response require an encrypted link (with MITM protection when
// config::kBleRequireMitm): the passkey is shown on the OLED.
//
// Threads: Bluedroid callbacks only copy data into a queue, set flags, or
// (Info reads) refresh the Info value they are about to send; a worker task
// (core 0, low priority) reassembles, handles requests (blocking on
// ApiBridge like the HTTP task does) and sends notifications; the main loop
// calls update() to show pairing passkeys on the OLED. One client at a time.
// Built for the ESP32 target only.

#include <stddef.h>
#include <stdint.h>

#include "ApiBridge.h"
#include "BleStartup.h"
#include "DeviceAuth.h"
#include "DisplayManager.h"

namespace visionx {

struct BleLinkStatus {
  bool started;           // GATT server running
  bool connected;         // a central is connected
  bool authenticated;     // it presented the pairing code
  uint16_t mtu;           // negotiated ATT MTU (23 until changed)
  uint32_t freeHeapBefore;  // internal heap before BLE init (bytes)
  uint32_t freeHeapAfter;   // after init
  const char* notStartedReason;  // static string; "" when started
  // Diagnostics since boot (BleTransfer).
  uint32_t rxFramesDropped;    // written frames not queued (queue full or bad length)
  uint32_t rxFramingErrors;    // messages refused by the reassembler
  uint32_t txMessagesAborted;  // messages ended early: a frame failed every attempt
  uint16_t txLastFailedFrame;  // index of the last frame that failed
};

class BleLink : private IBleStartupSteps {
 public:
  BleLink(ApiBridge& bridge, DeviceAuth& auth);

  BleLink(const BleLink&) = delete;
  BleLink& operator=(const BleLink&) = delete;

  // Main loop, once, after the controller started the HTTP server (main.cpp
  // waits for HttpApi::running(), so Wi-Fi is up too).
  // Starts nothing (and returns false) when disabled in config.h or when the
  // free internal heap is below config::kBleMinFreeInternalHeap. Otherwise
  // runs BleStartup's order (worker, stack, service, advertising last) and
  // undoes the worker and allocations if a step fails; status() then says
  // which step.
  bool begin();
  // Main loop: shows a pending pairing passkey or pairing result on the OLED.
  void update(DisplayManager& display, uint32_t nowMs);
  BleLinkStatus status() const;

  // Called by the GATT callbacks and the worker (implementation details).
  void onConnect(uint16_t connId);
  void onDisconnect();
  void onMtu(uint16_t mtu);
  void onWrite(const uint8_t* data, size_t length);
  void onPasskey(uint32_t passkey);
  void onPairingResult(bool success);
  // Info value with the current MTU: in begin(), then on the Bluetooth task
  // when a client reads it.
  void refreshInfo();

 private:
  static void workerEntry(void* self);
  void worker();
  void sendMessage(const char* message, size_t length);

  // IBleStartupSteps
  bool createWorker() override;
  void deleteWorker() override;
  bool startStack() override;
  bool buildService() override;
  void startAdvertising() override;
  void releaseSession();

  ApiBridge& bridge_;
  DeviceAuth& auth_;
  void* queue_;      // QueueHandle_t of inbound frames
  void* worker_;     // TaskHandle_t of the request worker
  void* server_;     // BLEServer*
  void* response_;   // BLECharacteristic* (notify)
  void* info_;       // BLECharacteristic* (read)
  volatile bool started_;
  volatile bool connected_;
  volatile bool authenticated_;
  volatile bool linkLost_;  // the worker must reset the session
  volatile uint16_t mtu_;
  volatile uint32_t passkey_;  // 0 = none pending
  volatile bool passkeyPending_;
  volatile int8_t pairingResult_;  // -1 none, 0 failed, 1 ok
  uint32_t heapBefore_;
  uint32_t heapAfter_;
  const char* notStarted_;
  uint8_t counter_;
  // Written by the worker task, copied by status(); always under gStatsLock
  // (BleLink.cpp), so a snapshot never pairs an abort count with another
  // abort's frame index.
  uint32_t rxFramingErrors_;
  uint32_t txAborted_;
  uint16_t txLastFailedFrame_;
};

}  // namespace visionx
