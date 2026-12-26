// VisionX V1 - Module 6: CameraManager.
//
// Initializes the OV2640 through esp32-camera and captures JPEG frames. One
// frame at a time: captureJpeg() borrows a frame buffer from the driver,
// frame() gives read-only access to it, and releaseFrame() hands it back.
// The caller must finish reading or copying the data before releaseFrame().
//
// No image processing, storage, Wi-Fi or application logic; no Serial output,
// no extra heap (frames live in the driver's own PSRAM buffers). This header
// exposes no driver types. The implementation (CameraManager.cpp) is built for
// the ESP32 target only. Call every method from the main loop (one task).
#pragma once

#include <stddef.h>
#include <stdint.h>

namespace visionx {

enum class CameraState : uint8_t {
  NotInitialized,  // before begin(), or after end()
  Ready,           // driver initialized; captures possible
  InitFailed,      // the last begin() failed
  ModeError,       // driver running, but the last frame-size change failed: the
                   // size is unknown, no captures until setResolution() succeeds
};

enum class CameraError : uint8_t {
  None,
  NotReady,          // operation needs the Ready state
  PsramUnavailable,  // no PSRAM found; frame buffers are configured for PSRAM
  DriverInitFailed,  // esp_camera_init() failed (see status().lastDriverError)
  DriverDeinitFailed,  // esp_camera_deinit() failed; state is NotInitialized anyway
  FrameHeld,         // a frame is still held: release it first
  CaptureFailed,     // the driver returned no frame
  InvalidFrame,      // the driver returned a frame that is not a usable JPEG
  NoFrame,           // releaseFrame() without a held frame
  ResolutionFailed,  // the sensor refused the frame size
};

// Frame sizes this firmware uses. Photos are VGA; video uses QVGA so frames
// stay small (fewer bytes per frame on the card) inside the VGA buffer.
enum class CameraResolution : uint8_t { Vga, Qvga };

// Read-only view of the held frame. Valid only until releaseFrame(), end() or
// destruction; all fields are zero/null when no frame is held.
struct CameraFrame {
  const uint8_t* data;  // JPEG bytes, starting with the SOI marker FF D8
  size_t length;        // number of bytes at data
  uint16_t width;       // pixels
  uint16_t height;      // pixels
};

struct CameraStatus {
  CameraState state;
  CameraError lastError;    // result of the most recent begin/capture/release/end call
  int32_t lastDriverError;  // esp_err_t of the last failed driver init/deinit; 0 = none
  bool frameHeld;           // a frame is borrowed and not yet released
  uint16_t sensorPid;       // sensor product ID read after init (OV2640 = 0x26); 0 = unknown
  uint32_t captureFailures; // CaptureFailed + InvalidFrame results, saturating
};

class CameraManager {
 public:
  // Provisional starting settings, not validated on the device.
  static constexpr int kJpegQuality = 12;  // esp32-camera scale 0-63, lower = better
  static constexpr size_t kFrameBufferCount = 1;
  // Photo frame size (VGA, set in begin()); video switches to QVGA.
  static constexpr uint16_t kPhotoWidth = 640;
  static constexpr uint16_t kPhotoHeight = 480;

  // No hardware access.
  CameraManager();
  // Returns a frame that is still held (borrowed data becomes invalid) and
  // de-initializes the driver if this object initialized it.
  ~CameraManager();

  // One object owns the camera driver: no copies.
  CameraManager(const CameraManager&) = delete;
  CameraManager& operator=(const CameraManager&) = delete;

  // Checks for PSRAM, then initializes the driver: config.h camera pins and
  // XCLK, JPEG, VGA (640x480), quality kJpegQuality, kFrameBufferCount buffer
  // in PSRAM. Returns None and enters Ready, or the cause and enters
  // InitFailed. Already Ready: returns None and changes nothing. After a
  // failure it may be called again.
  CameraError begin();

  // Borrows the next frame from the driver. Only in Ready and with no frame
  // held (otherwise NotReady / FrameHeld, and the held frame stays valid).
  // Blocks inside the driver until a frame is available (bounded by the
  // driver's own timeout). On success, frame() describes it. A frame without
  // data, of zero length, not in JPEG format or not starting with FF D8 is
  // returned to the driver at once and reported as InvalidFrame.
  CameraError captureJpeg();

  bool hasFrame() const;
  CameraFrame frame() const;  // the held frame, or all zero/null

  // Returns the held frame to the driver; its data must not be used afterwards.
  CameraError releaseFrame();

  // De-initializes the driver. Refused with FrameHeld while a frame is held, so
  // borrowed data is never invalidated silently. Not Ready: returns None.
  CameraError end();

  // Changes the frame size at runtime (esp32-camera set_framesize). In Ready
  // or ModeError, with no frame held. Smaller than VGA only, so frames always
  // fit the buffer allocated at begin(). The next frame after a change can
  // still have the old size; callers check frame().width. A failure enters
  // ModeError (captureJpeg() then refuses); from ModeError the sensor is
  // always reprogrammed, and success returns to Ready.
  CameraError setResolution(CameraResolution resolution);
  CameraResolution resolution() const;

  CameraStatus status() const;

 private:
  CameraError finish(CameraError result);  // records lastError_, returns result

  CameraState state_;
  CameraError lastError_;
  int32_t lastDriverError_;
  uint16_t sensorPid_;
  uint32_t captureFailures_;
  void* heldFrame_;  // camera_fb_t* owned by the driver, or null
  CameraFrame frameView_;
  CameraResolution resolution_;
};

}  // namespace visionx
