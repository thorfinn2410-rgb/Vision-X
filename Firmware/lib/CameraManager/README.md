# CameraManager (Module 6)

Initializes the OV2640 camera through the `esp32-camera` driver bundled with Arduino-ESP32 2.0.17 (`espressif32@6.9.0`) and captures **JPEG** frames, one at a time, with explicit borrow/release ownership.

| Part | State |
|---|---|
| Source (`CameraManager.h/.cpp`) | Implemented; static source inspection only |
| Compilation | Compiled for `xiao_esp32s3` on 2026-10-27, as part of the firmware: no warnings with `-Wall -Wextra` |
| Automated tests | `test/native/test_camera_manager` (2026-11-03): frame-size changes, ModeError after a failed change, recovery by a later `setResolution()`, refusal while a frame is held. Built against a **fake** esp32-camera driver in that folder; the real driver and sensor are not exercised |
| Camera on the board | **Not verified**: sensor response, PSRAM, settings and image quality are unconfirmed |

**Not** this module's job: image processing or vision, saving to microSD, Wi-Fi or phone transfer, photo workflows. It does not depend on any other module except `config.h`. No Serial output.

## Public API

```cpp
CameraManager();                 // no hardware access
~CameraManager();                // returns a held frame, de-initializes if Ready
CameraError begin();
CameraError captureJpeg();
bool hasFrame() const;
CameraFrame frame() const;       // {data, length, width, height}; all zero/null when none
CameraError releaseFrame();
CameraError end();
CameraStatus status() const;     // state, lastError, lastDriverError, frameHeld, sensorPid, captureFailures
```

Not copyable: one object owns the driver. Call it from one task (the main loop).

```cpp
CameraManager camera;
if (camera.begin() == CameraError::None) {
  if (camera.captureJpeg() == CameraError::None) {
    const CameraFrame f = camera.frame();
    // read or copy f.data[0 .. f.length) here
    camera.releaseFrame();       // f.data is invalid from here on
  }
}
```

## Lifecycle

| Call | In state | Result |
|---|---|---|
| `begin()` | `NotInitialized` / `InitFailed` | No PSRAM: `PsramUnavailable`, state `InitFailed`. Driver init fails: `DriverInitFailed` (driver code in `status().lastDriverError`), state `InitFailed`. Otherwise `None`, state `Ready`, `sensorPid` read from the driver. |
| `begin()` | `Ready` / `ModeError` | `None`; nothing re-initialized |
| `end()` | frame held | `FrameHeld`; nothing changes (borrowed data is never invalidated silently) |
| `end()` | `Ready` or `ModeError`, no frame | `esp_camera_deinit()`; state `NotInitialized`; `DriverDeinitFailed` if the driver reported an error (state is `NotInitialized` anyway) |
| `end()` | `NotInitialized` / `InitFailed` | `None`; state `NotInitialized` |
| destructor | any | returns a held frame (its data becomes invalid), then de-initializes if `Ready` or `ModeError`. Release frames before destroying the manager. |

`begin()` may be retried after a failure; whether the driver releases everything after its own failed init is not verified. Retries are never automatic.

## Frame ownership

The driver owns every frame buffer. `CameraManager` borrows at most **one** at a time:

- `captureJpeg()` (only in `Ready`, only with no frame held):
  - asks the driver for a frame (`esp_camera_fb_get()`);
  - no frame: `CaptureFailed`;
  - a frame with null data, length below 2, a format other than JPEG, or not starting with the JPEG SOI marker `FF D8`: returned to the driver at once, `InvalidFrame`;
  - otherwise the frame is held and `frame()` describes it.
- While a frame is held, `captureJpeg()` returns `FrameHeld` and the held frame stays valid; `end()` returns `FrameHeld`.
- `releaseFrame()` returns it with `esp_camera_fb_return()`; `NoFrame` if none is held. Every acquired frame is returned exactly once, through the driver; nothing is freed with `free()` or `delete`.
- **Finish reading or copying the JPEG data before `releaseFrame()`.** `frame().data` must not be kept: it is valid only until `releaseFrame()`, `end()` (refused while held) or destruction.
- No copy of the image is made, and nothing is allocated outside the driver.

## Configuration (provisional starting values)

| Setting | Value | Source |
|---|---|---|
| Pins | `config::kCameraPwdn`, `kCameraReset` (both not connected), `kCameraXclk`, `kCameraSiod` / `kCameraSioc` (SCCB), `kCameraY9`..`kCameraY2` mapped to driver `pin_d7`..`pin_d0`, `kCameraVsync`, `kCameraHref`, `kCameraPclk` | `include/config.h` (Module 1) |
| XCLK | `config::kCameraXclkHz` = 20 MHz, LEDC timer 0 / channel 0 | `config.h`, provisional over the extension cable |
| Format | `PIXFORMAT_JPEG` | |
| Frame size | `FRAMESIZE_VGA` (640 x 480) | provisional |
| JPEG quality | 12 (`kJpegQuality`; driver scale 0-63, lower = better) | provisional |
| Frame buffers | 1 (`kFrameBufferCount`), `CAMERA_FB_IN_PSRAM` | memory-conservative |
| Grab mode | `CAMERA_GRAB_WHEN_EMPTY` | driver default |

Notes from the pinned driver and its configuration:
- SCCB uses the driver's own hardware I2C **port 1** (`CONFIG_SCCB_HARDWARE_I2C_PORT1`); the OLED driver must not use port 1.
- The framework boots even without PSRAM (`CONFIG_SPIRAM_IGNORE_NOTFOUND`), so `begin()` checks `psramFound()` and refuses to start without it rather than assume it.
- With one buffer and `GRAB_WHEN_EMPTY`, the driver refills the buffer after each release, so a frame can have been taken some time before `captureJpeg()` was called. A caller that needs a fresh image can capture, release and capture again.
- `captureJpeg()` blocks inside the driver until a frame is ready (normally one frame time; bounded by the driver's own timeout). There is no extra task, delay or retry loop in this module.

## Status

`status().lastError` is the result of the most recent `begin` / `captureJpeg` / `releaseFrame` / `end` call (`None` if it succeeded). `lastDriverError` keeps the `esp_err_t` of the last failed driver init or de-init (0 after a successful `begin()`). `captureFailures` counts `CaptureFailed` and `InvalidFrame` results (saturating). Capture is possible when `state == Ready` and `frameHeld` is false.

## Assumptions and outstanding work

1. The OV2640 answers on SCCB and reports PID `0x26`.
2. 20 MHz XCLK works over the extension cable.
3. PSRAM is present and initialized (8 MB octal on the board definition).
4. VGA at quality 12 gives usable images; the JPEG fits the driver's buffer.
5. LEDC timer 0 / channel 0 are not used by any other module.

Pending: on-board checks (init, PID, captures, image quality, timing, memory use); integration with `StorageManager` and `VisionXController`. A hardware seam for host tests does not exist yet.

## Changes in 1.2.0-dev (2026-10-30)

- `setResolution(Vga | Qvga)` uses esp32-camera `set_framesize`, in `Ready` or `ModeError` with no frame held. Video uses QVGA inside the VGA buffer allocated at `begin()`, so there is no extra PSRAM. VGA is restored after every recording.
- New error: `CameraError::ResolutionFailed`.
- A failed `set_framesize` enters state `ModeError`: the driver is still running but the frame size is unknown. `captureJpeg()` then returns `ResolutionFailed`; from `ModeError`, `setResolution()` always reprograms the sensor (no "already at this size" shortcut) and success returns to `Ready`. `end()`/`begin()` (recovery) also leave it.
- **Status:** not run on the board.
