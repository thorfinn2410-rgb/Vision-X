// VisionX V1 - Module 15: main.cpp.
//
// The composition root: constructs every module once, wires them into
// VisionXController, and drives the controller from setup() and loop(). No
// application logic here. Every manager's begin()/update() is called by the
// controller, except BleLink (additive, 1.3), which this file starts after the
// controller and updates after it.
//
// Not constructed: BatteryManager (deferred, no source). No Wi-Fi network,
// password or key is compiled in: networks are added over the USB serial
// console and stored in NVS (DeviceConsole, NetworkStore).
#include <Arduino.h>
#include <sys/time.h>

#include "ApiBridge.h"
#include "BleLink.h"
#include "CameraManager.h"
#include "CommunicationManager.h"
#include "DeviceAuth.h"
#include "DeviceConsole.h"
#include "DeviceId.h"
#include "DisplayManager.h"
#include "EncoderManager.h"
#include "ErrorManager.h"
#include "EspAuthStorage.h"
#include "GpioTouchInput.h"
#include "HttpApi.h"
#include "LinkProbe.h"
#include "NetworkStore.h"
#include "NetworkSupervisor.h"
#include "OledBackend.h"
#include "PhoneLink.h"
#include "PreferencesNetworkPersistence.h"
#include "StateMachine.h"
#include "StorageManager.h"
#include "TouchGesture.h"
#include "TouchManager.h"
#include "VisionXController.h"
#include "WallClock.h"
#include "WiFiManager.h"
#include "config.h"
#include "esp_heap_caps.h"
#include "esp_random.h"
#include "freertos/FreeRTOS.h"
#include "freertos/task.h"

namespace {

// Static storage: the controller and several modules keep references or
// pointers for the whole run. Objects in one file are constructed in
// declaration order, so everything below exists before the controller. None
// of these constructors touches hardware; that starts in controller.begin().

// SSD1306/SH1106 over I2C (config.h: controller, size and addresses are
// provisional until the panel is identified). Without a panel,
// DisplayManager::begin() reports DeviceNotResponding and nothing is drawn.
visionx::OledBackend oled;
visionx::DisplayManager display(&oled);
visionx::EncoderManager encoder;
visionx::GpioTouchInput touchInput;  // TTP223 on config::kTouchSignal
visionx::TouchManager touch(&touchInput, visionx::config::kTouchStableMs);

// Gesture timing from config.h (software starting values, see there). The
// settle time equals TouchManager's debounce, as TouchGesture requires.
visionx::GestureTiming touchTiming() {
  visionx::GestureTiming t;
  t.maxTapMs = visionx::config::kTouchMaxTapMs;
  t.tapGapMs = visionx::config::kTouchTapGapMs;
  t.longPressMs = visionx::config::kTouchLongPressMs;
  t.settleMs = visionx::config::kTouchStableMs;
  return t;
}
visionx::TouchGesture gestures(&touch, touchTiming());
visionx::CameraManager camera;
visionx::StorageManager storage;
// Phone protocol core: no transport is attached, so nothing is sent or
// received there and phone responses stay queued in PhoneLink. The dashboard
// uses the HTTP API instead.
visionx::CommunicationManager comm;
visionx::StateMachine states;
visionx::PhoneLink phone;
visionx::ErrorManager errors;

// Wi-Fi: radio (WiFiManager), saved networks in NVS (NetworkStore), link
// probe, and the supervisor that chooses and keeps the connection.
visionx::WiFiManager wifi;
visionx::PreferencesNetworkPersistence networkPersistence;
visionx::NetworkStore networkStore(&networkPersistence);
visionx::LinkProbe linkProbe;
visionx::NetworkSupervisor network(wifi, networkStore, linkProbe);

// HTTP/WebSocket API (its own task), its pairing code (NVS, hardware RNG)
// and the bridge to the main loop.
visionx::ApiBridge api;
visionx::PreferencesTokenStorage tokenStorage;
visionx::EspRandomSource randomSource;
visionx::DeviceAuth deviceAuth(&tokenStorage, &randomSource);
visionx::HttpApi http(api, deviceAuth);

// Bluetooth LE: the same requests as the HTTP API through ApiBridge (its own
// worker task), authenticated with the same pairing code. Media stay on Wi-Fi.
visionx::BleLink ble(api, deviceAuth);

// USB serial log, Wi-Fi provisioning and pairing console.
visionx::DeviceConsole console(network, api, http);

const visionx::ControllerModules modules = {display, encoder, touch,  gestures, camera,
                                            storage, comm,    states, phone,    errors,
                                            oled,    network, api,    http,     console};
visionx::VisionXController controller(modules);

// Memory and task-stack readings for GET /api/status (diagnostics), read by
// the controller from the main loop at most once a second. Stack values are
// high-water marks: bytes of the task's stack never used so far (ESP-IDF
// counts stacks in bytes). The HTTP server task ("httpd", esp_http_server)
// and the BLE worker ("vx_ble") are found by name; both are created and
// deleted only from this task, so a handle cannot go stale between the
// lookup and the read.
class EspDiagnostics : public visionx::IDiagnosticsSource {
 public:
  void read(visionx::SystemDiagnostics& d) override {
    d.memoryValid = true;
    d.internalHeapFreeBytes = heap_caps_get_free_size(MALLOC_CAP_INTERNAL);
    d.internalHeapMinFreeBytes = heap_caps_get_minimum_free_size(MALLOC_CAP_INTERNAL);
    d.internalLargestFreeBlockBytes = heap_caps_get_largest_free_block(MALLOC_CAP_INTERNAL);
    d.psramFreeBytes = heap_caps_get_free_size(MALLOC_CAP_SPIRAM);
    d.loopStackFreeBytes = static_cast<int32_t>(uxTaskGetStackHighWaterMark(nullptr));
    d.httpStackFreeBytes = stackFree("httpd");
    d.bleStackFreeBytes = stackFree("vx_ble");
  }

 private:
  static int32_t stackFree(const char* name) {
    TaskHandle_t task = xTaskGetHandle(name);
    return task != nullptr ? static_cast<int32_t>(uxTaskGetStackHighWaterMark(task)) : -1;
  }
};
EspDiagnostics diagnostics;

// UTC wall clock for capturedAt and the time fields (protocol v2). The system
// time is set only by SNTP (NetworkSupervisor calls configTime() once station
// Wi-Fi is up); before that it is near 1970 and reported as unknown. The
// controller calls this from the main loop.
class EspWallClock : public visionx::IWallClock {
 public:
  bool epochMs(uint64_t& epochMs) override {
    struct timeval tv;
    if (gettimeofday(&tv, nullptr) != 0) {
      return false;
    }
    epochMs = visionx::validEpochMs(static_cast<int64_t>(tv.tv_sec),
                                    static_cast<int64_t>(tv.tv_usec));
    return epochMs != 0;
  }
};
EspWallClock wallClock;

// Bluetooth LE starts once, after the HTTP server is running: the radio and
// the server are then up, so BleLink's internal-heap check sees their memory
// use. The controller starts the server on the first Wi-Fi connection, or when
// the setup network opens (10 s after boot with no saved network; after 5 min
// without a connection as recovery). If the server never starts, Bluetooth
// stays off: it is not started without that check, and never retried.
bool bleStartAttempted = false;

void startBluetoothOnce() {
  bleStartAttempted = true;
  const bool bleStarted = ble.begin();
  const visionx::BleLinkStatus s = ble.status();
  if (bleStarted) {
    console.log("Bluetooth LE on (\"%s\"): internal heap %lu -> %lu bytes",
                visionx::config::kBleDeviceName, static_cast<unsigned long>(s.freeHeapBefore),
                static_cast<unsigned long>(s.freeHeapAfter));
  } else {
    console.log("Bluetooth LE off: %s (internal heap %lu bytes)", s.notStartedReason,
                static_cast<unsigned long>(s.freeHeapBefore));
  }
}

// BLE transfer problems, logged when a count changes (from the main loop, so
// the Bluetooth and worker tasks never write to the serial port).
uint32_t bleDroppedLogged = 0;
uint32_t bleFramingLogged = 0;
uint32_t bleAbortedLogged = 0;

void logBluetoothProblems() {
  const visionx::BleLinkStatus s = ble.status();
  if (s.rxFramesDropped != bleDroppedLogged || s.rxFramingErrors != bleFramingLogged ||
      s.txMessagesAborted != bleAbortedLogged) {
    bleDroppedLogged = s.rxFramesDropped;
    bleFramingLogged = s.rxFramingErrors;
    bleAbortedLogged = s.txMessagesAborted;
    console.log("Bluetooth: %lu frames dropped, %lu framing errors, %lu messages not sent "
                "(last failed frame %u)",
                static_cast<unsigned long>(s.rxFramesDropped),
                static_cast<unsigned long>(s.rxFramingErrors),
                static_cast<unsigned long>(s.txMessagesAborted),
                static_cast<unsigned>(s.txLastFailedFrame));
  }
}

}  // namespace

// Loop-task watchdog: deliberately NOT enabled (enableLoopWDT() is not
// called). Arduino-ESP32 2.0.17 subscribes the loop task to the ESP-IDF task
// watchdog, whose timeout is fixed at 5 s with panic-reset in the prebuilt
// sdkconfig (CONFIG_ESP_TASK_WDT_TIMEOUT_S=5, CONFIG_ESP_TASK_WDT_PANIC=y).
// Raising it with esp_task_wdt_init() would also relax the idle-task check
// for core 0. Legitimate main-loop blocking has no proven bound below that:
// camera and card restart on Fault recovery, microSD directory scans that
// grow with the number of files (startup / recovery and every photo or video
// listing request), FAT free-space computation, and card write latency on a
// video finalize or photo save. A false trigger would reset the glasses in
// the middle of a recording. The loop's longest iteration and stall count
// are reported in GET /api/status (diagnostics) instead, to measure on
// hardware before a watchdog is considered (lib/VisionXController/README.md).
void setup() {
  // bootId: random per boot (esp_random(), the hardware RNG), drawn once.
  // Uniqueness across reboots is what matters (deviceId + bootId +
  // requestId names an analysis request). Before the radio starts ESP-IDF
  // documents the RNG output as pseudo-random, not cryptographic; that is
  // enough for an identifier and it is never used as a secret.
  controller.setBootId(esp_random());  // also the bootId of each MEDIA.IDX line
  controller.setDiagnosticsSource(&diagnostics);
  controller.setWallClock(&wallClock);
  char deviceId[visionx::kDeviceIdLength + 1];
  visionx::readDeviceId(deviceId);  // "" (reported as null) if the eFuse MAC is unreadable
  controller.setDeviceId(deviceId);
  controller.begin(millis());  // startup runs once; recovery is handled inside update()
  console.log("Bluetooth LE starts after the HTTP server");
}

void loop() {
  controller.update(millis());
  if (!bleStartAttempted && http.running()) {
    startBluetoothOnce();
  }
  ble.update(display, millis());  // pairing passkey on the OLED (main loop only); idle until started
  logBluetoothProblems();
}
