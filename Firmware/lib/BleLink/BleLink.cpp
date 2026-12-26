// VisionX V1 - Module 24: Bluetooth LE link (GATT server). See BleLink.h.
#if defined(ARDUINO_ARCH_ESP32)

#include "BleLink.h"

#include <Arduino.h>
#include <BLE2902.h>
#include <BLEDevice.h>
#include <BLESecurity.h>
#include <BLEServer.h>
#include <BLEUtils.h>
#include <string.h>

#include <new>

#include "ApiJson.h"
#include "BleFraming.h"
#include "BleSession.h"
#include "BleTransfer.h"
#include "DeviceId.h"
#include "EspAuthStorage.h"
#include "Json.h"
#include "Util.h"
#include "config.h"
#include "esp_bt_main.h"
#include "esp_heap_caps.h"
#include "freertos/FreeRTOS.h"
#include "freertos/queue.h"
#include "freertos/task.h"

namespace visionx {

namespace {

// Stable UUIDs (BLE_FIRMWARE_INTEGRATION.md in the companion project).
const char kServiceUuid[] = "06dacb59-9c74-4e1e-b56a-25455179ed5a";
const char kInfoUuid[] = "12eeae5a-9ed6-46d0-8c43-e27e7eb1910b";
const char kRequestUuid[] = "d49d89fc-1f3e-4322-8cdc-8bd157ad8102";
const char kResponseUuid[] = "01e1018a-01f9-42dd-815a-d7e837ef3c17";

// DeviceAuth lockout bookkeeping is per client; Bluetooth is one client.
const uint32_t kBleClientId = 0xFFFFFFFEu;

// Inbound and outbound frames share one limit (BleFraming kMaxFrame); the
// website writes at most maxFrameForMtu(info.mtu) bytes per frame.
constexpr UBaseType_t kQueueDepth = 6;
constexpr size_t kRequestCapacity = 1024;
constexpr size_t kResponseCapacity = 6144;  // a full status, like HttpApi's buffer
constexpr size_t kEventCapacity = 512;
constexpr uint32_t kPartialTimeoutMs = 3000;
constexpr uint32_t kWorkerStack = 8192;
constexpr uint32_t kPasskeyShowMs = 60000;
constexpr uint32_t kPairingResultShowMs = 4000;
constexpr int kNotifyRetries = 5;

ble::InboundWriter gInbound;  // BT task (callbacks are serialized)
ble::InboundFrame gWorkFrame;  // worker task
uint8_t gBleRequest[kRequestCapacity];
char gBleResponse[kResponseCapacity];
char gBleEvent[kEventCapacity];
DeviceSnapshot gHelloSnapshot;  // cardId / bootId for DEVICE_CONNECTED (BLE task only)
uint8_t gBleFrame[ble::kMaxFrame];  // one outbound frame, header included

BleLink* gBleLink = nullptr;
// Diagnostic counters of BleLink (see BleLink.h). Taken only by the worker
// task and status(), never by a Bluetooth callback.
portMUX_TYPE gStatsLock = portMUX_INITIALIZER_UNLOCKED;

volatile bool gNotifyFailed = false;
volatile bool gRestartAdvertising = false;

const char kFramingError[] =
    "{\"id\":0,\"ok\":false,\"status\":400,\"error\":{\"code\":\"FramingError\","
    "\"message\":\"A frame was malformed, missing, repeated, out of sequence or too large\"}}";
const char kFramesDropped[] =
    "{\"id\":0,\"ok\":false,\"status\":400,\"error\":{\"code\":\"FramingError\","
    "\"message\":\"Frames were lost (the glasses were busy); send the request again\"}}";

// The FreeRTOS queue of inbound frames, written without waiting.
class FrameQueue : public ble::IInboundQueue {
 public:
  explicit FrameQueue(QueueHandle_t queue) : queue_(queue) {}
  bool tryPush(const ble::InboundFrame& frame) override {
    return xQueueSend(queue_, &frame, 0) == pdTRUE;
  }

 private:
  QueueHandle_t queue_;
};

class Backend : public IBleBackend {
 public:
  Backend(ApiBridge& bridge, DeviceAuth& auth) : bridge_(bridge), auth_(auth) {}
  ApiStatus call(const ApiRequest& request, ApiResponse& response, uint32_t timeoutMs) override {
    return bridge_.call(request, response, timeoutMs);
  }
  bool readSnapshot(DeviceSnapshot& out) override { return bridge_.readSnapshot(out); }
  ApiClientActivity clientActivity() override { return bridge_.clientActivity(); }
  bool hasToken() override {
    authLockEnter();
    const bool has = auth_.hasToken();
    authLockExit();
    return has;
  }
  AuthCheck checkToken(const char* token, size_t length, uint32_t nowMs) override {
    authLockEnter();
    const AuthCheck result = auth_.check(token, length, kBleClientId, nowMs);
    authLockExit();
    return result;
  }
  uint32_t retryAfterMs(uint32_t nowMs) override {
    authLockEnter();
    const uint32_t ms = auth_.retryAfterMs(kBleClientId, nowMs);
    authLockExit();
    return ms;
  }
  void setSubscribed(bool subscribed) override { bridge_.setBleClient(subscribed); }

 private:
  ApiBridge& bridge_;
  DeviceAuth& auth_;
};

class ServerCallbacks : public BLEServerCallbacks {
  void onConnect(BLEServer*, esp_ble_gatts_cb_param_t* param) override {
    gBleLink->onConnect(param->connect.conn_id);
  }
  void onDisconnect(BLEServer*) override { gBleLink->onDisconnect(); }
  void onMtuChanged(BLEServer*, esp_ble_gatts_cb_param_t* param) override {
    gBleLink->onMtu(param->mtu.mtu);
  }
};

class RequestCallbacks : public BLECharacteristicCallbacks {
  void onWrite(BLECharacteristic* c) override {
    std::string value = c->getValue();
    gBleLink->onWrite(reinterpret_cast<const uint8_t*>(value.data()), value.length());
    secureZero(&value[0], value.length());  // may hold the pairing code
  }
};

// Info is built when a client reads it, on the Bluetooth task that answers
// the read: no other task writes the value, so a read never sees it change.
class InfoCallbacks : public BLECharacteristicCallbacks {
  void onRead(BLECharacteristic*) override { gBleLink->refreshInfo(); }
};

class ResponseCallbacks : public BLECharacteristicCallbacks {
  void onStatus(BLECharacteristic*, Status s, uint32_t) override {
    if (s == Status::ERROR_GATT) {
      gNotifyFailed = true;  // e.g. congested: the worker retries the frame
    }
  }
};

class SecurityCallbacks : public BLESecurityCallbacks {
  uint32_t onPassKeyRequest() override { return 0; }  // display-only: never asked
  void onPassKeyNotify(uint32_t passkey) override { gBleLink->onPasskey(passkey); }
  bool onSecurityRequest() override { return true; }
  bool onConfirmPIN(uint32_t) override { return false; }  // no numeric comparison
  void onAuthenticationComplete(esp_ble_auth_cmpl_t result) override {
    gBleLink->onPairingResult(result.success);
  }
};

ServerCallbacks gServerCallbacks;
RequestCallbacks gRequestCallbacks;
InfoCallbacks gInfoCallbacks;
ResponseCallbacks gResponseCallbacks;
SecurityCallbacks gSecurityCallbacks;
Backend* gBackend = nullptr;
BleSession* gSession = nullptr;

uint32_t freeInternalHeap() {
  return static_cast<uint32_t>(heap_caps_get_free_size(MALLOC_CAP_INTERNAL | MALLOC_CAP_8BIT));
}

}  // namespace

BleLink::BleLink(ApiBridge& bridge, DeviceAuth& auth)
    : bridge_(bridge),
      auth_(auth),
      queue_(nullptr),
      worker_(nullptr),
      server_(nullptr),
      response_(nullptr),
      info_(nullptr),
      started_(false),
      connected_(false),
      authenticated_(false),
      linkLost_(false),
      mtu_(23),
      passkey_(0),
      passkeyPending_(false),
      pairingResult_(-1),
      heapBefore_(0),
      heapAfter_(0),
      notStarted_("not started"),
      counter_(0),
      rxFramingErrors_(0),
      txAborted_(0),
      txLastFailedFrame_(0) {}

bool BleLink::begin() {
  if (started_) {
    return true;
  }
  if (!config::kBleEnabled) {
    notStarted_ = "disabled in config.h";
    return false;
  }
  heapBefore_ = freeInternalHeap();
  if (heapBefore_ < config::kBleMinFreeInternalHeap) {
    notStarted_ = "not enough free internal heap";
    return false;
  }
  queue_ = xQueueCreate(kQueueDepth, sizeof(ble::InboundFrame));
  gBackend = new (std::nothrow) Backend(bridge_, auth_);
  gSession = gBackend != nullptr ? new (std::nothrow) BleSession(*gBackend) : nullptr;
  if (queue_ == nullptr || gSession == nullptr) {
    releaseSession();
    notStarted_ = "allocation failed";
    heapAfter_ = freeInternalHeap();
    return false;
  }
  gBleLink = this;

  const BleStartupResult result = runBleStartup(*this);
  heapAfter_ = freeInternalHeap();
  if (result != BleStartupResult::Started) {
    releaseSession();
    notStarted_ = bleStartupFailureText(result);
    return false;
  }
  started_ = true;
  notStarted_ = "";
  return true;
}

bool BleLink::createWorker() {
  TaskHandle_t handle = nullptr;
  if (xTaskCreatePinnedToCore(&BleLink::workerEntry, "vx_ble", kWorkerStack, this, 1, &handle, 0) !=
      pdPASS) {
    return false;
  }
  worker_ = handle;
  return true;
}

// Only before the stack serves a client: the worker is then blocked on its
// empty queue and holds nothing.
void BleLink::deleteWorker() {
  if (worker_ != nullptr) {
    vTaskDelete(static_cast<TaskHandle_t>(worker_));
    worker_ = nullptr;
  }
}

// Frees what begin() allocated (after the worker is gone). The GATT
// callbacks check queue_ before using it.
void BleLink::releaseSession() {
  if (queue_ != nullptr) {
    QueueHandle_t queue = static_cast<QueueHandle_t>(queue_);
    queue_ = nullptr;
    vQueueDelete(queue);
  }
  delete gSession;
  gSession = nullptr;
  delete gBackend;
  gBackend = nullptr;
}

// BLEDevice::init() returns nothing and marks itself initialized before it
// starts the controller and Bluedroid, so the result is checked here.
bool BleLink::startStack() {
  BLEDevice::init(config::kBleDeviceName);
  return esp_bluedroid_get_status() == ESP_BLUEDROID_STATUS_ENABLED;
}

bool BleLink::buildService() {
  BLEDevice::setMTU(config::kBleMtu);
  BLEDevice::setEncryptionLevel(config::kBleRequireMitm ? ESP_BLE_SEC_ENCRYPT_MITM
                                                        : ESP_BLE_SEC_ENCRYPT);
  BLEDevice::setSecurityCallbacks(&gSecurityCallbacks);
  static BLESecurity security;
  security.setAuthenticationMode(config::kBleRequireMitm ? ESP_LE_AUTH_REQ_SC_MITM_BOND
                                                         : ESP_LE_AUTH_REQ_SC_BOND);
  security.setCapability(config::kBleRequireMitm ? ESP_IO_CAP_OUT : ESP_IO_CAP_NONE);
  security.setInitEncryptionKey(ESP_BLE_ENC_KEY_MASK | ESP_BLE_ID_KEY_MASK);
  security.setRespEncryptionKey(ESP_BLE_ENC_KEY_MASK | ESP_BLE_ID_KEY_MASK);
  security.setKeySize(16);

  const esp_gatt_perm_t readEnc =
      config::kBleRequireMitm ? ESP_GATT_PERM_READ_ENC_MITM : ESP_GATT_PERM_READ_ENCRYPTED;
  const esp_gatt_perm_t writeEnc =
      config::kBleRequireMitm ? ESP_GATT_PERM_WRITE_ENC_MITM : ESP_GATT_PERM_WRITE_ENCRYPTED;

  BLEServer* server = BLEDevice::createServer();
  if (server == nullptr) {
    return false;
  }
  server->setCallbacks(&gServerCallbacks);
  BLEService* service = server->createService(BLEUUID(kServiceUuid));
  if (service == nullptr) {
    return false;
  }

  BLECharacteristic* info =
      service->createCharacteristic(BLEUUID(kInfoUuid), BLECharacteristic::PROPERTY_READ);
  BLECharacteristic* request = service->createCharacteristic(
      BLEUUID(kRequestUuid),
      BLECharacteristic::PROPERTY_WRITE | BLECharacteristic::PROPERTY_WRITE_NR);
  BLECharacteristic* response =
      service->createCharacteristic(BLEUUID(kResponseUuid), BLECharacteristic::PROPERTY_NOTIFY);
  if (info == nullptr || request == nullptr || response == nullptr) {
    return false;
  }
  info->setAccessPermissions(ESP_GATT_PERM_READ);  // no secrets; readable before pairing
  info->setCallbacks(&gInfoCallbacks);
  request->setAccessPermissions(writeEnc);
  request->setCallbacks(&gRequestCallbacks);
  response->setAccessPermissions(readEnc);
  response->setCallbacks(&gResponseCallbacks);
  static BLE2902 cccd;
  cccd.setAccessPermissions(ESP_GATT_PERM_READ | writeEnc);
  response->addDescriptor(&cccd);

  service->start();
  server_ = server;
  response_ = response;
  info_ = info;
  refreshInfo();
  return true;
}

void BleLink::startAdvertising() {
  BLEAdvertising* advertising = BLEDevice::getAdvertising();
  advertising->addServiceUUID(BLEUUID(kServiceUuid));
  advertising->setScanResponse(true);
  BLEDevice::startAdvertising();
}

void BleLink::refreshInfo() {
  if (info_ == nullptr) {
    return;
  }
  char json[160];
  JsonWriter w(json, sizeof(json));
  w.beginObject();
  w.fieldString("service", "VisionX");
  w.fieldString("name", "VisionX V1");
  w.fieldString("firmware", config::kFirmwareVersion);
  writeBleVersionFields(w);
  w.fieldUint("mtu", mtu_);
  w.endObject();
  if (w.ok()) {
    static_cast<BLECharacteristic*>(info_)->setValue(
        reinterpret_cast<uint8_t*>(const_cast<char*>(w.c_str())), w.length());
  }
}

void BleLink::onConnect(uint16_t) {
  connected_ = true;
  mtu_ = 23;
}

void BleLink::onDisconnect() {
  connected_ = false;
  authenticated_ = false;
  linkLost_ = true;
  gRestartAdvertising = true;
}

void BleLink::onMtu(uint16_t mtu) {
  mtu_ = mtu;
}

// Never waits: a frame that does not fit is dropped and counted, and the
// worker abandons the message it belonged to (BleTransfer).
void BleLink::onWrite(const uint8_t* data, size_t length) {
  if (queue_ == nullptr) {
    return;
  }
  FrameQueue queue(static_cast<QueueHandle_t>(queue_));
  gInbound.write(data, length, queue);
}

void BleLink::onPasskey(uint32_t passkey) {
  passkey_ = passkey;
  passkeyPending_ = true;
}

void BleLink::onPairingResult(bool success) {
  pairingResult_ = success ? 1 : 0;
}

void BleLink::update(DisplayManager& display, uint32_t) {
  if (passkeyPending_) {
    passkeyPending_ = false;
    char text[48];
    snprintf(text, sizeof(text), "Bluetooth pairing\ncode: %06lu", static_cast<unsigned long>(passkey_));
    display.showText(text, kPasskeyShowMs);
  }
  const int8_t result = pairingResult_;
  if (result >= 0) {
    pairingResult_ = -1;
    display.showMessage(result == 1 ? "Bluetooth paired" : "Bluetooth pairing\nfailed",
                        kPairingResultShowMs);
  }
}

BleLinkStatus BleLink::status() const {
  BleLinkStatus s;
  s.started = started_;
  s.connected = connected_;
  s.authenticated = authenticated_;
  s.mtu = mtu_;
  s.freeHeapBefore = heapBefore_;
  s.freeHeapAfter = heapAfter_;
  s.notStartedReason = notStarted_;
  s.rxFramesDropped = gInbound.dropped();  // atomic
  portENTER_CRITICAL(&gStatsLock);
  s.rxFramingErrors = rxFramingErrors_;
  s.txMessagesAborted = txAborted_;
  s.txLastFailedFrame = txLastFailedFrame_;
  portEXIT_CRITICAL(&gStatsLock);
  return s;
}

void BleLink::workerEntry(void* self) {
  static_cast<BleLink*>(self)->worker();
}

// Notifications, one frame each. A frame that fails every attempt ends the
// message there (no continuation after a gap); the next message starts with
// a new counter and a START frame, which the website takes as a new message.
void BleLink::sendMessage(const char* message, size_t length) {
  if (!connected_ || response_ == nullptr || length == 0) {
    return;
  }
  class NotifySink : public ble::IFrameSink {
   public:
    NotifySink(BLECharacteristic* c, const volatile bool& connected) : c_(c), connected_(connected) {}
    bool linkUp() override { return connected_; }
    bool sendFrame(const uint8_t* frame, size_t length) override {
      gNotifyFailed = false;
      c_->setValue(const_cast<uint8_t*>(frame), length);
      c_->notify();
      return !gNotifyFailed;
    }
    void afterFailedAttempt() override { vTaskDelay(pdMS_TO_TICKS(20)); }  // congested: let the stack drain
    void betweenFrames() override { vTaskDelay(pdMS_TO_TICKS(2)); }

   private:
    BLECharacteristic* c_;
    const volatile bool& connected_;
  };
  NotifySink sink(static_cast<BLECharacteristic*>(response_), connected_);
  const ble::SendReport report = ble::sendFramedMessage(
      reinterpret_cast<const uint8_t*>(message), length, ble::maxFrameForMtu(mtu_), counter_++,
      kNotifyRetries, gBleFrame, sizeof(gBleFrame), sink);
  if (report.result == ble::SendResult::FrameFailed) {
    portENTER_CRITICAL(&gStatsLock);
    txLastFailedFrame_ = static_cast<uint16_t>(report.failedFrame);
    ++txAborted_;  // shown by main.cpp's log
    portEXIT_CRITICAL(&gStatsLock);
  }
}

void BleLink::worker() {
  ble::InboundReader inbound(gBleRequest, sizeof(gBleRequest));
  ble::Reassembler& reassembler = inbound.reassembler();
  uint32_t lastFrameMs = 0;
  for (;;) {
    if (linkLost_) {
      linkLost_ = false;
      gSession->reset();
      authenticated_ = false;
      xQueueReset(static_cast<QueueHandle_t>(queue_));
      inbound.reset(gInbound.dropped());
    }
    if (gRestartAdvertising) {
      gRestartAdvertising = false;
      vTaskDelay(pdMS_TO_TICKS(200));
      BLEDevice::startAdvertising();
    }

    if (xQueueReceive(static_cast<QueueHandle_t>(queue_), &gWorkFrame, pdMS_TO_TICKS(50)) == pdTRUE) {
      const uint32_t now = millis();
      lastFrameMs = now;
      const ble::InboundResult taken = inbound.take(gWorkFrame);
      secureZero(gWorkFrame.data, gWorkFrame.length);
      if (taken.framesLost) {
        sendMessage(kFramesDropped, sizeof(kFramesDropped) - 1);  // that request is lost
      }
      const ble::FeedResult fed = taken.fed;
      if (fed == ble::FeedResult::Message) {
        bool justAuthenticated = false;
        const size_t n = gSession->handle(reinterpret_cast<const char*>(reassembler.data()),
                                          reassembler.length(), now, gBleResponse,
                                          sizeof(gBleResponse), &justAuthenticated);
        secureZero(gBleRequest, sizeof(gBleRequest));
        authenticated_ = gSession->authenticated();
        sendMessage(gBleResponse, n);
        if (justAuthenticated) {
          JsonWriter w(gBleEvent, sizeof(gBleEvent));
          char deviceId[kDeviceIdLength + 1];
          readDeviceId(deviceId);  // "" (sent as null) if the eFuse MAC is unreadable
          const bool known = bridge_.readSnapshot(gHelloSnapshot);
          writeHelloJson(w, now, deviceId, known ? &gHelloSnapshot : nullptr);
          if (w.ok()) {
            sendMessage(w.c_str(), w.length());
          }
        }
      } else if (fed != ble::FeedResult::Partial && fed != ble::FeedResult::Discarded) {
        portENTER_CRITICAL(&gStatsLock);
        ++rxFramingErrors_;
        portEXIT_CRITICAL(&gStatsLock);
        if (!taken.framesLost) {  // one error for one loss
          sendMessage(kFramingError, sizeof(kFramingError) - 1);
        }
      }
    } else if (inbound.checkIdle(gInbound.dropped())) {
      sendMessage(kFramesDropped, sizeof(kFramesDropped) - 1);  // e.g. a lost last frame
    } else if (reassembler.inProgress() && millis() - lastFrameMs > kPartialTimeoutMs) {
      reassembler.abandon();  // the rest of the message never came
    }

    if (gSession->authenticated() && !gSession->revalidate(millis())) {
      authenticated_ = false;  // `auth new`: no more events; the next command gets 401
      static const char kRevoked[] =
          "{\"id\":0,\"ok\":false,\"status\":401,\"error\":{\"code\":\"Unauthorized\","
          "\"message\":\"The pairing code was replaced\"}}";
      sendMessage(kRevoked, sizeof(kRevoked) - 1);
    }
    ApiEvent event;
    while (gSession->authenticated() && connected_ && bridge_.takeBleEvent(event)) {
      JsonWriter w(gBleEvent, sizeof(gBleEvent));
      writeEventJson(w, event);
      if (w.ok()) {
        sendMessage(w.c_str(), w.length());
      }
    }
  }
}

}  // namespace visionx

#endif  // ARDUINO_ARCH_ESP32
