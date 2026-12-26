// Host tests: CameraManager's frame-size changes and ModeError recovery,
// against the fake esp32-camera driver in this folder (esp_camera.h,
// Arduino.h). CameraManager.cpp is built for the ESP32 only, so it is
// compiled here with the target macro set; the driver itself is not tested.
#include <string.h>
#include <unity.h>

#include "config.h"  // first, without the target macro: its board guards are for firmware builds
#define ARDUINO_ARCH_ESP32 1
#include "../../../lib/CameraManager/CameraManager.cpp"

using namespace visionx;

namespace {

// ---- fake driver ----
bool gPsram = true;
bool gInitialized = false;
framesize_t gSize = FRAMESIZE_VGA;
int gSetCalls = 0;
int gSetFailuresLeft = 0;  // set_framesize fails this many times
int gFbGets = 0;
bool gFbOut = false;
uint8_t gJpeg[4] = {0xFF, 0xD8, 0xFF, 0xD9};
camera_fb_t gFb;

int fakeSetFramesize(sensor_t*, framesize_t size) {
  ++gSetCalls;
  if (gSetFailuresLeft > 0) {
    --gSetFailuresLeft;
    return -1;  // the sensor's size is then unknown (here: unchanged)
  }
  gSize = size;
  return 0;
}

sensor_t gSensor = {{0x26}, &fakeSetFramesize};

void resetFake() {
  gPsram = true;
  gInitialized = false;
  gSize = FRAMESIZE_VGA;
  gSetCalls = 0;
  gSetFailuresLeft = 0;
  gFbGets = 0;
  gFbOut = false;
}

}  // namespace

bool psramFound() { return gPsram; }

esp_err_t esp_camera_init(const camera_config_t* config) {
  gInitialized = true;
  gSize = config->frame_size;
  return ESP_OK;
}

esp_err_t esp_camera_deinit() {
  gInitialized = false;
  return ESP_OK;
}

sensor_t* esp_camera_sensor_get() { return gInitialized ? &gSensor : nullptr; }

camera_fb_t* esp_camera_fb_get() {
  ++gFbGets;
  TEST_ASSERT_FALSE(gFbOut);  // one buffer
  gFbOut = true;
  gFb.buf = gJpeg;
  gFb.len = sizeof(gJpeg);
  gFb.width = gSize == FRAMESIZE_VGA ? 640 : 320;
  gFb.height = gSize == FRAMESIZE_VGA ? 480 : 240;
  gFb.format = PIXFORMAT_JPEG;
  return &gFb;
}

void esp_camera_fb_return(camera_fb_t*) {
  TEST_ASSERT_TRUE(gFbOut);
  gFbOut = false;
}

void setUp() { resetFake(); }
void tearDown() {}

namespace {

void captureAndCheck(CameraManager& camera, uint16_t width, uint16_t height) {
  TEST_ASSERT_TRUE(camera.captureJpeg() == CameraError::None);
  TEST_ASSERT_EQUAL_UINT16(width, camera.frame().width);
  TEST_ASSERT_EQUAL_UINT16(height, camera.frame().height);
  TEST_ASSERT_TRUE(camera.releaseFrame() == CameraError::None);
}

}  // namespace

void test_video_size_and_back_to_photo_size() {
  CameraManager camera;
  TEST_ASSERT_TRUE(camera.begin() == CameraError::None);
  TEST_ASSERT_TRUE(camera.status().state == CameraState::Ready);
  captureAndCheck(camera, 640, 480);
  TEST_ASSERT_TRUE(camera.setResolution(CameraResolution::Qvga) == CameraError::None);
  captureAndCheck(camera, 320, 240);
  TEST_ASSERT_TRUE(camera.setResolution(CameraResolution::Vga) == CameraError::None);
  TEST_ASSERT_TRUE(camera.resolution() == CameraResolution::Vga);
  captureAndCheck(camera, 640, 480);
  TEST_ASSERT_EQUAL_INT(2, gSetCalls);
  TEST_ASSERT_TRUE(camera.setResolution(CameraResolution::Vga) == CameraError::None);
  TEST_ASSERT_EQUAL_INT(2, gSetCalls);  // already VGA and Ready: no sensor write
}

void test_failed_restore_refuses_photos_until_a_retry_succeeds() {
  CameraManager camera;
  TEST_ASSERT_TRUE(camera.begin() == CameraError::None);
  TEST_ASSERT_TRUE(camera.setResolution(CameraResolution::Qvga) == CameraError::None);
  // The restore after a recording fails.
  gSetFailuresLeft = 1;
  TEST_ASSERT_TRUE(camera.setResolution(CameraResolution::Vga) == CameraError::ResolutionFailed);
  TEST_ASSERT_TRUE(camera.status().state == CameraState::ModeError);
  TEST_ASSERT_TRUE(camera.status().lastError == CameraError::ResolutionFailed);
  // No capture at an unknown size; the driver is not even asked.
  const int gets = gFbGets;
  TEST_ASSERT_TRUE(camera.captureJpeg() == CameraError::ResolutionFailed);
  TEST_ASSERT_EQUAL_INT(gets, gFbGets);
  TEST_ASSERT_FALSE(camera.hasFrame());
  // The retry (captureFreshPhoto) succeeds: Ready, VGA, photos work again.
  TEST_ASSERT_TRUE(camera.setResolution(CameraResolution::Vga) == CameraError::None);
  TEST_ASSERT_TRUE(camera.status().state == CameraState::Ready);
  TEST_ASSERT_TRUE(camera.resolution() == CameraResolution::Vga);
  captureAndCheck(camera, 640, 480);
}

void test_mode_error_always_reprograms_the_sensor() {
  CameraManager camera;
  TEST_ASSERT_TRUE(camera.begin() == CameraError::None);
  // VGA -> QVGA fails: the recorded size is still VGA, but the sensor's is unknown.
  gSetFailuresLeft = 1;
  TEST_ASSERT_TRUE(camera.setResolution(CameraResolution::Qvga) == CameraError::ResolutionFailed);
  TEST_ASSERT_TRUE(camera.status().state == CameraState::ModeError);
  const int calls = gSetCalls;
  TEST_ASSERT_TRUE(camera.setResolution(CameraResolution::Vga) == CameraError::None);
  TEST_ASSERT_EQUAL_INT(calls + 1, gSetCalls);  // not skipped as "already VGA"
  TEST_ASSERT_TRUE(camera.status().state == CameraState::Ready);
  captureAndCheck(camera, 640, 480);
}

void test_repeated_restore_failures_stay_in_mode_error() {
  CameraManager camera;
  TEST_ASSERT_TRUE(camera.begin() == CameraError::None);
  TEST_ASSERT_TRUE(camera.setResolution(CameraResolution::Qvga) == CameraError::None);
  gSetFailuresLeft = 3;
  for (int i = 0; i < 3; ++i) {
    TEST_ASSERT_TRUE(camera.setResolution(CameraResolution::Vga) == CameraError::ResolutionFailed);
    TEST_ASSERT_TRUE(camera.status().state == CameraState::ModeError);
    TEST_ASSERT_TRUE(camera.captureJpeg() == CameraError::ResolutionFailed);
  }
  TEST_ASSERT_TRUE(camera.setResolution(CameraResolution::Vga) == CameraError::None);
  captureAndCheck(camera, 640, 480);
}

void test_resolution_change_refused_while_a_frame_is_held() {
  CameraManager camera;
  TEST_ASSERT_TRUE(camera.begin() == CameraError::None);
  TEST_ASSERT_TRUE(camera.captureJpeg() == CameraError::None);
  TEST_ASSERT_TRUE(camera.setResolution(CameraResolution::Qvga) == CameraError::FrameHeld);
  TEST_ASSERT_TRUE(camera.status().state == CameraState::Ready);
  TEST_ASSERT_EQUAL_INT(0, gSetCalls);
  TEST_ASSERT_TRUE(camera.releaseFrame() == CameraError::None);
}

int main(int, char**) {
  UNITY_BEGIN();
  RUN_TEST(test_video_size_and_back_to_photo_size);
  RUN_TEST(test_failed_restore_refuses_photos_until_a_retry_succeeds);
  RUN_TEST(test_mode_error_always_reprograms_the_sensor);
  RUN_TEST(test_repeated_restore_failures_stay_in_mode_error);
  RUN_TEST(test_resolution_change_refused_while_a_frame_is_held);
  return UNITY_END();
}
