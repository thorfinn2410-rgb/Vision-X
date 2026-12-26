// VisionX V1 - Module 6: CameraManager, ESP32 implementation.
//
// Built for the ESP32 target only (esp32-camera and PSRAM APIs); a host build
// that includes CameraManager.h does not compile this file. PlatformIO builds
// every source of a library once any of its headers is included.
#if defined(ARDUINO_ARCH_ESP32)

#include "CameraManager.h"
#include "Util.h"

#include <Arduino.h>
#include <string.h>

#include "config.h"
#include "esp_camera.h"

namespace visionx {

constexpr int CameraManager::kJpegQuality;
constexpr size_t CameraManager::kFrameBufferCount;
constexpr uint16_t CameraManager::kPhotoWidth;
constexpr uint16_t CameraManager::kPhotoHeight;

namespace {

// esp32-camera configuration from config.h. The Y9..Y2 data lines map to the
// driver's D7..D0. SCCB uses the driver's own I2C port (port 1 in this
// framework's configuration); XCLK uses LEDC timer 0 / channel 0.
camera_config_t makeCameraConfig() {
  camera_config_t c;
  memset(&c, 0, sizeof(c));  // every field not set below is 0 / its default
  c.pin_pwdn = config::kCameraPwdn;
  c.pin_reset = config::kCameraReset;
  c.pin_xclk = config::kCameraXclk;
  c.pin_sccb_sda = config::kCameraSiod;
  c.pin_sccb_scl = config::kCameraSioc;
  c.pin_d7 = config::kCameraY9;
  c.pin_d6 = config::kCameraY8;
  c.pin_d5 = config::kCameraY7;
  c.pin_d4 = config::kCameraY6;
  c.pin_d3 = config::kCameraY5;
  c.pin_d2 = config::kCameraY4;
  c.pin_d1 = config::kCameraY3;
  c.pin_d0 = config::kCameraY2;
  c.pin_vsync = config::kCameraVsync;
  c.pin_href = config::kCameraHref;
  c.pin_pclk = config::kCameraPclk;
  c.xclk_freq_hz = static_cast<int>(config::kCameraXclkHz);
  c.ledc_timer = LEDC_TIMER_0;
  c.ledc_channel = LEDC_CHANNEL_0;
  c.pixel_format = PIXFORMAT_JPEG;
  c.frame_size = FRAMESIZE_VGA;
  c.jpeg_quality = CameraManager::kJpegQuality;
  c.fb_count = CameraManager::kFrameBufferCount;
  c.fb_location = CAMERA_FB_IN_PSRAM;
  c.grab_mode = CAMERA_GRAB_WHEN_EMPTY;
  return c;
}

bool isUsableJpeg(const camera_fb_t* fb) {
  return fb->buf != nullptr && fb->len >= 2 && fb->format == PIXFORMAT_JPEG &&
         fb->buf[0] == 0xFF && fb->buf[1] == 0xD8;
}

CameraFrame emptyFrame() {
  CameraFrame f;
  f.data = nullptr;
  f.length = 0;
  f.width = 0;
  f.height = 0;
  return f;
}

}  // namespace

CameraManager::CameraManager()
    : state_(CameraState::NotInitialized),
      lastError_(CameraError::None),
      lastDriverError_(0),
      sensorPid_(0),
      captureFailures_(0),
      heldFrame_(nullptr),
      frameView_(emptyFrame()),
      resolution_(CameraResolution::Vga) {}

CameraManager::~CameraManager() {
  if (heldFrame_ != nullptr) {
    esp_camera_fb_return(static_cast<camera_fb_t*>(heldFrame_));
    heldFrame_ = nullptr;
    frameView_ = emptyFrame();
  }
  if (state_ == CameraState::Ready || state_ == CameraState::ModeError) {
    esp_camera_deinit();
    state_ = CameraState::NotInitialized;
  }
}

CameraError CameraManager::begin() {
  if (state_ == CameraState::Ready || state_ == CameraState::ModeError) {
    return finish(CameraError::None);  // already initialized: no second init
  }

  sensorPid_ = 0;
  if (!psramFound()) {
    state_ = CameraState::InitFailed;
    return finish(CameraError::PsramUnavailable);
  }

  const camera_config_t cameraConfig = makeCameraConfig();
  const esp_err_t err = esp_camera_init(&cameraConfig);
  if (err != ESP_OK) {
    lastDriverError_ = static_cast<int32_t>(err);
    state_ = CameraState::InitFailed;
    return finish(CameraError::DriverInitFailed);
  }

  const sensor_t* sensor = esp_camera_sensor_get();
  sensorPid_ = (sensor != nullptr) ? sensor->id.PID : 0;
  resolution_ = CameraResolution::Vga;
  lastDriverError_ = 0;
  state_ = CameraState::Ready;
  return finish(CameraError::None);
}

CameraError CameraManager::captureJpeg() {
  if (state_ == CameraState::ModeError) {
    return finish(CameraError::ResolutionFailed);  // frame size unknown
  }
  if (state_ != CameraState::Ready) {
    return finish(CameraError::NotReady);
  }
  if (heldFrame_ != nullptr) {
    return finish(CameraError::FrameHeld);  // the held frame stays valid
  }

  camera_fb_t* fb = esp_camera_fb_get();
  if (fb == nullptr) {
    saturatingIncrement(captureFailures_);
    return finish(CameraError::CaptureFailed);
  }
  if (!isUsableJpeg(fb)) {
    esp_camera_fb_return(fb);  // never expose it; return it exactly once
    saturatingIncrement(captureFailures_);
    return finish(CameraError::InvalidFrame);
  }

  heldFrame_ = fb;
  frameView_.data = fb->buf;
  frameView_.length = fb->len;
  frameView_.width = static_cast<uint16_t>(fb->width);
  frameView_.height = static_cast<uint16_t>(fb->height);
  return finish(CameraError::None);
}

bool CameraManager::hasFrame() const {
  return heldFrame_ != nullptr;
}

CameraFrame CameraManager::frame() const {
  return frameView_;
}

CameraError CameraManager::releaseFrame() {
  if (heldFrame_ == nullptr) {
    return finish(CameraError::NoFrame);
  }
  esp_camera_fb_return(static_cast<camera_fb_t*>(heldFrame_));
  heldFrame_ = nullptr;
  frameView_ = emptyFrame();
  return finish(CameraError::None);
}

CameraError CameraManager::end() {
  if (heldFrame_ != nullptr) {
    return finish(CameraError::FrameHeld);
  }
  if (state_ != CameraState::Ready && state_ != CameraState::ModeError) {
    state_ = CameraState::NotInitialized;
    return finish(CameraError::None);
  }
  const esp_err_t err = esp_camera_deinit();
  state_ = CameraState::NotInitialized;
  sensorPid_ = 0;
  if (err != ESP_OK) {
    lastDriverError_ = static_cast<int32_t>(err);
    return finish(CameraError::DriverDeinitFailed);
  }
  return finish(CameraError::None);
}

CameraError CameraManager::setResolution(CameraResolution resolution) {
  if (state_ != CameraState::Ready && state_ != CameraState::ModeError) {
    return finish(CameraError::NotReady);
  }
  if (heldFrame_ != nullptr) {
    return finish(CameraError::FrameHeld);
  }
  if (state_ == CameraState::Ready && resolution == resolution_) {
    return finish(CameraError::None);
  }
  sensor_t* sensor = esp_camera_sensor_get();
  const framesize_t size = (resolution == CameraResolution::Qvga) ? FRAMESIZE_QVGA : FRAMESIZE_VGA;
  if (sensor == nullptr || sensor->set_framesize == nullptr || sensor->set_framesize(sensor, size) != 0) {
    state_ = CameraState::ModeError;  // which size the sensor now has is not known
    return finish(CameraError::ResolutionFailed);
  }
  resolution_ = resolution;
  state_ = CameraState::Ready;
  return finish(CameraError::None);
}

CameraResolution CameraManager::resolution() const {
  return resolution_;
}

CameraStatus CameraManager::status() const {
  CameraStatus s;
  s.state = state_;
  s.lastError = lastError_;
  s.lastDriverError = lastDriverError_;
  s.frameHeld = heldFrame_ != nullptr;
  s.sensorPid = sensorPid_;
  s.captureFailures = captureFailures_;
  return s;
}

CameraError CameraManager::finish(CameraError result) {
  lastError_ = result;
  return result;
}

}  // namespace visionx

#endif  // ARDUINO_ARCH_ESP32
