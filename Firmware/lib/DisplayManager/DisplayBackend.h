// VisionX V1 - Module 2: interface between DisplayManager and the OLED driver.
//
// DisplayManager decides *what* is shown and hands the backend one finished
// text frame; the backend decides *how* to draw it (controller commands, font,
// pixel layout). The OLED's controller, resolution, address and font are not
// yet identified, so no backend exists yet (see README.md in this folder).
#pragma once

#include <stddef.h>
#include <stdint.h>

namespace visionx {

// The screen is a fixed grid of text lines. This is a logical format, not a
// statement about the panel: it was sized for a 128-pixel-wide panel with a
// 6x8-pixel font (21 x 6 = 126 px wide, 4 x 8 = 32 px high), but the real panel
// and font are unknown.
constexpr size_t kDisplayLineCount = 4;
constexpr size_t kDisplayLineLength = 21;  // characters per line, excluding the NUL

// One complete screen. DisplayManager zeroes every byte before filling it, so
// each line is NUL-terminated, holds only printable ASCII (0x20-0x7E), and the
// bytes after the terminator are zero.
struct DisplayFrame {
  char lines[kDisplayLineCount][kDisplayLineLength + 1];
};

// One full-screen 1-bit image, 128 x 64 pixels, in the controller's page
// layout: 8 pages of 128 column bytes, page p holds rows 8p..8p+7, bit 0 is
// the top row. Used for text the device cannot render itself (Hindi, Telugu),
// which the dashboard shapes and rasterizes with the computer's fonts.
constexpr size_t kDisplayBitmapWidth = 128;
constexpr size_t kDisplayBitmapHeight = 64;
constexpr size_t kDisplayBitmapBytes = kDisplayBitmapWidth * kDisplayBitmapHeight / 8;  // 1024

enum class DisplayBackendResult : uint8_t {
  Ok,             // the operation completed as the contract below requires
  NotResponding,  // the expected device did not acknowledge communication
  Failed,         // the operation failed for any other reason
};

// Implemented by the hardware adapter once the OLED is identified.
//
// begin()          Probe and initialize the device and clear the panel. Uses
//                  bounded operations only and never waits indefinitely for an
//                  absent device. May be called again to re-initialize.
// present(frame)   Draw the whole frame. Called only after begin() returned Ok.
//                  Must not keep a pointer or reference to `frame` after
//                  returning. Must not return Ok when it knows the frame was
//                  not completely delivered (for example because it would be
//                  clipped). Ok means the data reached the controller; it does
//                  not prove that the pixels are visibly correct.
//
// DisplayManager does not own the backend; the backend must outlive it. The
// destructor is protected and non-virtual because nothing deletes a backend
// through this interface.
class IDisplayBackend {
 public:
  virtual DisplayBackendResult begin() = 0;
  virtual DisplayBackendResult present(const DisplayFrame& frame) = 0;
  // Draws one kDisplayBitmapBytes image (layout above). Same rules as
  // present(). Backends that cannot draw images keep this default.
  virtual DisplayBackendResult presentBitmap(const uint8_t* pixels, size_t length) {
    (void)pixels;
    (void)length;
    return DisplayBackendResult::Failed;
  }

 protected:
  ~IDisplayBackend() {}
};

}  // namespace visionx
