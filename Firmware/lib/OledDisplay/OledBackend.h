#pragma once
// VisionX V1 - Module 2b: I2C OLED backend for DisplayManager.
//
// Draws DisplayManager's 4 x 21 text frame on a 128-pixel-wide SSD1306 or
// SH1106 panel (config::kOledController, kOledHeight; both PROVISIONAL until
// the module is identified). Uses the Arduino Wire library on I2C port 0 with
// the config.h SDA/SCL pins and clock; the camera's SCCB bus uses its own
// port, so the two never share a controller.
//
// begin() probes config::kOledAddressPrimary, then kOledAddressSecondary,
// initializes the first that acknowledges and clears the panel. Every I2C
// transfer is bounded by the Wire timeout (kI2cTimeoutMs); an absent panel
// gives NotResponding without waiting further.
//
// Drawing: 5x7 ASCII font in 6-pixel cells (21 characters = 126 pixels).
// On a 64-pixel panel each text line uses every second 8-pixel page (pages 0,
// 2, 4, 6) for readability; on a 32-pixel panel pages 0-3. Only those pages
// are rewritten by present(): about 512 bytes, roughly 50 ms at 100 kHz,
// during which the main loop is blocked.
//
// The definitions (OledBackend.cpp) are built for the ESP32 target only.

#include <stdint.h>

#include "DisplayBackend.h"

namespace visionx {

class OledBackend : public IDisplayBackend {
 public:
  static constexpr uint16_t kI2cTimeoutMs = 20;

  OledBackend();

  OledBackend(const OledBackend&) = delete;
  OledBackend& operator=(const OledBackend&) = delete;

  DisplayBackendResult begin() override;
  DisplayBackendResult present(const DisplayFrame& frame) override;
  // 128 x 64 image in page layout (kDisplayBitmapBytes). A 32-pixel panel
  // shows the top half. About 1 KB over I2C (~100 ms at 100 kHz).
  DisplayBackendResult presentBitmap(const uint8_t* pixels, size_t length) override;

  // I2C address of the panel found by the last successful begin(); 0 = none.
  uint8_t address() const;

  // Panel power (controller command 0xAF on / 0xAE off). The display RAM is
  // kept while off, and present() still writes it, so the content is current
  // when the panel is switched on again. Failed when no panel was found.
  DisplayBackendResult setPanelOn(bool on);

 private:
  DisplayBackendResult sendCommands(const uint8_t* commands, uint8_t count);
  DisplayBackendResult writePage(uint8_t page, const uint8_t* columns);
  bool probe(uint8_t address);

  bool wireStarted_;
  uint8_t address_;
};

}  // namespace visionx
