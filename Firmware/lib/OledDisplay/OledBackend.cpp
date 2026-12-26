// VisionX V1 - Module 2b: I2C OLED backend, ESP32 implementation.
//
// Built for the ESP32 target only (Arduino Wire), so host tests that include
// DisplayManager headers never compile it.
#if defined(ARDUINO_ARCH_ESP32)

#include "OledBackend.h"

#include <Arduino.h>
#include <Wire.h>
#include <string.h>

#include "config.h"

namespace visionx {

constexpr uint16_t OledBackend::kI2cTimeoutMs;

namespace {

const uint8_t kControlCommands = 0x00;  // Co = 0, D/C# = 0: a stream of commands
const uint8_t kControlData = 0x40;      // Co = 0, D/C# = 1: a stream of display data
const uint8_t kDataBytesPerWrite = 16;  // well inside the Wire buffer
const uint8_t kCellWidth = 6;           // 5 font columns + 1 blank column
const uint8_t kSh1106ColumnOffset = 2;  // SH1106 RAM is 132 columns wide, centred

// Classic 5x7 font, ASCII 0x20-0x7E, 5 column bytes per glyph (bit 0 = top row).
const uint8_t kFont5x7[95][5] = {
    {0x00, 0x00, 0x00, 0x00, 0x00},  // ' '
    {0x00, 0x00, 0x5F, 0x00, 0x00},  // '!'
    {0x00, 0x07, 0x00, 0x07, 0x00},  // '"'
    {0x14, 0x7F, 0x14, 0x7F, 0x14},  // '#'
    {0x24, 0x2A, 0x7F, 0x2A, 0x12},  // '$'
    {0x23, 0x13, 0x08, 0x64, 0x62},  // '%'
    {0x36, 0x49, 0x55, 0x22, 0x50},  // '&'
    {0x00, 0x05, 0x03, 0x00, 0x00},  // '''
    {0x00, 0x1C, 0x22, 0x41, 0x00},  // '('
    {0x00, 0x41, 0x22, 0x1C, 0x00},  // ')'
    {0x08, 0x2A, 0x1C, 0x2A, 0x08},  // '*'
    {0x08, 0x08, 0x3E, 0x08, 0x08},  // '+'
    {0x00, 0x50, 0x30, 0x00, 0x00},  // ','
    {0x08, 0x08, 0x08, 0x08, 0x08},  // '-'
    {0x00, 0x60, 0x60, 0x00, 0x00},  // '.'
    {0x20, 0x10, 0x08, 0x04, 0x02},  // '/'
    {0x3E, 0x51, 0x49, 0x45, 0x3E},  // '0'
    {0x00, 0x42, 0x7F, 0x40, 0x00},  // '1'
    {0x42, 0x61, 0x51, 0x49, 0x46},  // '2'
    {0x21, 0x41, 0x45, 0x4B, 0x31},  // '3'
    {0x18, 0x14, 0x12, 0x7F, 0x10},  // '4'
    {0x27, 0x45, 0x45, 0x45, 0x39},  // '5'
    {0x3C, 0x4A, 0x49, 0x49, 0x30},  // '6'
    {0x01, 0x71, 0x09, 0x05, 0x03},  // '7'
    {0x36, 0x49, 0x49, 0x49, 0x36},  // '8'
    {0x06, 0x49, 0x49, 0x29, 0x1E},  // '9'
    {0x00, 0x36, 0x36, 0x00, 0x00},  // ':'
    {0x00, 0x56, 0x36, 0x00, 0x00},  // ';'
    {0x08, 0x14, 0x22, 0x41, 0x00},  // '<'
    {0x14, 0x14, 0x14, 0x14, 0x14},  // '='
    {0x00, 0x41, 0x22, 0x14, 0x08},  // '>'
    {0x02, 0x01, 0x51, 0x09, 0x06},  // '?'
    {0x32, 0x49, 0x79, 0x41, 0x3E},  // '@'
    {0x7E, 0x11, 0x11, 0x11, 0x7E},  // 'A'
    {0x7F, 0x49, 0x49, 0x49, 0x36},  // 'B'
    {0x3E, 0x41, 0x41, 0x41, 0x22},  // 'C'
    {0x7F, 0x41, 0x41, 0x22, 0x1C},  // 'D'
    {0x7F, 0x49, 0x49, 0x49, 0x41},  // 'E'
    {0x7F, 0x09, 0x09, 0x09, 0x01},  // 'F'
    {0x3E, 0x41, 0x49, 0x49, 0x7A},  // 'G'
    {0x7F, 0x08, 0x08, 0x08, 0x7F},  // 'H'
    {0x00, 0x41, 0x7F, 0x41, 0x00},  // 'I'
    {0x20, 0x40, 0x41, 0x3F, 0x01},  // 'J'
    {0x7F, 0x08, 0x14, 0x22, 0x41},  // 'K'
    {0x7F, 0x40, 0x40, 0x40, 0x40},  // 'L'
    {0x7F, 0x02, 0x0C, 0x02, 0x7F},  // 'M'
    {0x7F, 0x04, 0x08, 0x10, 0x7F},  // 'N'
    {0x3E, 0x41, 0x41, 0x41, 0x3E},  // 'O'
    {0x7F, 0x09, 0x09, 0x09, 0x06},  // 'P'
    {0x3E, 0x41, 0x51, 0x21, 0x5E},  // 'Q'
    {0x7F, 0x09, 0x19, 0x29, 0x46},  // 'R'
    {0x46, 0x49, 0x49, 0x49, 0x31},  // 'S'
    {0x01, 0x01, 0x7F, 0x01, 0x01},  // 'T'
    {0x3F, 0x40, 0x40, 0x40, 0x3F},  // 'U'
    {0x1F, 0x20, 0x40, 0x20, 0x1F},  // 'V'
    {0x3F, 0x40, 0x38, 0x40, 0x3F},  // 'W'
    {0x63, 0x14, 0x08, 0x14, 0x63},  // 'X'
    {0x07, 0x08, 0x70, 0x08, 0x07},  // 'Y'
    {0x61, 0x51, 0x49, 0x45, 0x43},  // 'Z'
    {0x00, 0x7F, 0x41, 0x41, 0x00},  // '['
    {0x02, 0x04, 0x08, 0x10, 0x20},  // '\'
    {0x00, 0x41, 0x41, 0x7F, 0x00},  // ']'
    {0x04, 0x02, 0x01, 0x02, 0x04},  // '^'
    {0x40, 0x40, 0x40, 0x40, 0x40},  // '_'
    {0x00, 0x01, 0x02, 0x04, 0x00},  // '`'
    {0x20, 0x54, 0x54, 0x54, 0x78},  // 'a'
    {0x7F, 0x48, 0x44, 0x44, 0x38},  // 'b'
    {0x38, 0x44, 0x44, 0x44, 0x20},  // 'c'
    {0x38, 0x44, 0x44, 0x48, 0x7F},  // 'd'
    {0x38, 0x54, 0x54, 0x54, 0x18},  // 'e'
    {0x08, 0x7E, 0x09, 0x01, 0x02},  // 'f'
    {0x0C, 0x52, 0x52, 0x52, 0x3E},  // 'g'
    {0x7F, 0x08, 0x04, 0x04, 0x78},  // 'h'
    {0x00, 0x44, 0x7D, 0x40, 0x00},  // 'i'
    {0x20, 0x40, 0x44, 0x3D, 0x00},  // 'j'
    {0x7F, 0x10, 0x28, 0x44, 0x00},  // 'k'
    {0x00, 0x41, 0x7F, 0x40, 0x00},  // 'l'
    {0x7C, 0x04, 0x18, 0x04, 0x78},  // 'm'
    {0x7C, 0x08, 0x04, 0x04, 0x78},  // 'n'
    {0x38, 0x44, 0x44, 0x44, 0x38},  // 'o'
    {0x7C, 0x14, 0x14, 0x14, 0x08},  // 'p'
    {0x08, 0x14, 0x14, 0x18, 0x7C},  // 'q'
    {0x7C, 0x08, 0x04, 0x04, 0x08},  // 'r'
    {0x48, 0x54, 0x54, 0x54, 0x20},  // 's'
    {0x04, 0x3F, 0x44, 0x40, 0x20},  // 't'
    {0x3C, 0x40, 0x40, 0x20, 0x7C},  // 'u'
    {0x1C, 0x20, 0x40, 0x20, 0x1C},  // 'v'
    {0x3C, 0x40, 0x30, 0x40, 0x3C},  // 'w'
    {0x44, 0x28, 0x10, 0x28, 0x44},  // 'x'
    {0x0C, 0x50, 0x50, 0x50, 0x3C},  // 'y'
    {0x44, 0x64, 0x54, 0x4C, 0x44},  // 'z'
    {0x00, 0x08, 0x36, 0x41, 0x00},  // '{'
    {0x00, 0x00, 0x7F, 0x00, 0x00},  // '|'
    {0x00, 0x41, 0x36, 0x08, 0x00},  // '}'
    {0x08, 0x04, 0x08, 0x10, 0x08},  // '~'
};
static_assert(sizeof(kFont5x7) == 95 * 5, "one glyph per printable ASCII character");

uint8_t pageForLine(size_t line) {
  return (config::kOledHeight == 64) ? static_cast<uint8_t>(line * 2) : static_cast<uint8_t>(line);
}

uint8_t pageCount() {
  return static_cast<uint8_t>(config::kOledHeight / 8);
}

// Wire's endTransmission(): 0 ok, 2 address NACK, others data NACK / bus errors.
DisplayBackendResult mapWireResult(uint8_t result) {
  if (result == 0) {
    return DisplayBackendResult::Ok;
  }
  return (result == 2) ? DisplayBackendResult::NotResponding : DisplayBackendResult::Failed;
}

}  // namespace

OledBackend::OledBackend() : wireStarted_(false), address_(0) {}

uint8_t OledBackend::address() const {
  return address_;
}

bool OledBackend::probe(uint8_t address) {
  Wire.beginTransmission(address);
  return Wire.endTransmission() == 0;
}

DisplayBackendResult OledBackend::begin() {
  address_ = 0;
  if (!wireStarted_) {
    if (!Wire.begin(static_cast<int>(config::kI2cSda), static_cast<int>(config::kI2cScl),
                    config::kI2cHz)) {
      return DisplayBackendResult::Failed;
    }
    Wire.setTimeOut(kI2cTimeoutMs);
    wireStarted_ = true;
  }
  uint8_t found = 0;
  if (probe(config::kOledAddressPrimary)) {
    found = config::kOledAddressPrimary;
  } else if (probe(config::kOledAddressSecondary)) {
    found = config::kOledAddressSecondary;
  } else {
    return DisplayBackendResult::NotResponding;
  }
  address_ = found;

  const bool sh1106 = config::kOledController == config::OledController::Sh1106;
  const uint8_t comPins = (config::kOledHeight == 64) ? 0x12 : 0x02;
  const uint8_t common[] = {
      0xAE,                                            // display off
      0xD5, 0x80,                                      // clock divide / oscillator
      0xA8, static_cast<uint8_t>(config::kOledHeight - 1),  // multiplex ratio
      0xD3, 0x00,                                      // display offset 0
      0x40,                                            // start line 0
      0xA1,                                            // segment remap (column 127 = SEG0)
      0xC8,                                            // COM scan direction: remapped
      0xDA, comPins,                                   // COM pin configuration
      0x81, static_cast<uint8_t>(config::kOledContrast),  // contrast (config.h)
      0xD9, 0xF1,                                      // pre-charge period
      0xDB, 0x40,                                      // VCOMH deselect level
      0xA4,                                            // display follows RAM
      0xA6,                                            // normal (not inverted)
  };
  DisplayBackendResult r = sendCommands(common, static_cast<uint8_t>(sizeof(common)));
  if (r != DisplayBackendResult::Ok) {
    address_ = 0;
    return r;
  }
  if (sh1106) {
    const uint8_t pump[] = {0xAD, 0x8B};  // SH1106: DC-DC converter on
    r = sendCommands(pump, static_cast<uint8_t>(sizeof(pump)));
  } else {
    const uint8_t pump[] = {0x8D, 0x14, 0x20, 0x02};  // SSD1306: charge pump on; page addressing
    r = sendCommands(pump, static_cast<uint8_t>(sizeof(pump)));
  }
  if (r != DisplayBackendResult::Ok) {
    address_ = 0;
    return r;
  }

  uint8_t blank[config::kOledWidth];
  memset(blank, 0, sizeof(blank));
  for (uint8_t page = 0; page < pageCount(); ++page) {
    r = writePage(page, blank);
    if (r != DisplayBackendResult::Ok) {
      address_ = 0;
      return r;
    }
  }
  const uint8_t on[] = {0xAF};
  r = sendCommands(on, 1);
  if (r != DisplayBackendResult::Ok) {
    address_ = 0;
  }
  return r;
}

DisplayBackendResult OledBackend::present(const DisplayFrame& frame) {
  if (address_ == 0) {
    return DisplayBackendResult::Failed;
  }
  uint8_t columns[config::kOledWidth];
  for (size_t line = 0; line < kDisplayLineCount; ++line) {
    memset(columns, 0, sizeof(columns));
    const char* text = frame.lines[line];
    for (size_t i = 0; i < kDisplayLineLength && text[i] != '\0'; ++i) {
      const unsigned char c = static_cast<unsigned char>(text[i]);
      const uint8_t glyph = (c >= 0x20 && c <= 0x7E) ? static_cast<uint8_t>(c - 0x20)
                                                     : static_cast<uint8_t>('?' - 0x20);
      const size_t x = i * kCellWidth;
      for (size_t col = 0; col < 5 && x + col < sizeof(columns); ++col) {
        columns[x + col] = kFont5x7[glyph][col];
      }
    }
    const DisplayBackendResult r = writePage(pageForLine(line), columns);
    if (r != DisplayBackendResult::Ok) {
      return r;  // not completely delivered: never report Ok
    }
  }
  return DisplayBackendResult::Ok;
}

DisplayBackendResult OledBackend::presentBitmap(const uint8_t* pixels, size_t length) {
  if (address_ == 0 || pixels == nullptr || length != kDisplayBitmapBytes) {
    return DisplayBackendResult::Failed;
  }
  for (uint8_t page = 0; page < pageCount(); ++page) {
    const DisplayBackendResult r = writePage(page, pixels + page * config::kOledWidth);
    if (r != DisplayBackendResult::Ok) {
      return r;
    }
  }
  return DisplayBackendResult::Ok;
}

DisplayBackendResult OledBackend::setPanelOn(bool on) {
  if (address_ == 0) {
    return DisplayBackendResult::Failed;
  }
  const uint8_t command[] = {static_cast<uint8_t>(on ? 0xAF : 0xAE)};
  return sendCommands(command, 1);
}

DisplayBackendResult OledBackend::sendCommands(const uint8_t* commands, uint8_t count) {
  Wire.beginTransmission(address_);
  Wire.write(kControlCommands);
  Wire.write(commands, count);
  return mapWireResult(Wire.endTransmission());
}

// Page addressing works on both controllers: page, then column low/high nibble.
DisplayBackendResult OledBackend::writePage(uint8_t page, const uint8_t* columns) {
  const uint8_t offset =
      (config::kOledController == config::OledController::Sh1106) ? kSh1106ColumnOffset : 0;
  const uint8_t position[] = {
      static_cast<uint8_t>(0xB0 | (page & 0x07)),
      static_cast<uint8_t>(0x00 | (offset & 0x0F)),
      static_cast<uint8_t>(0x10 | (offset >> 4)),
  };
  DisplayBackendResult r = sendCommands(position, static_cast<uint8_t>(sizeof(position)));
  if (r != DisplayBackendResult::Ok) {
    return r;
  }
  for (size_t start = 0; start < config::kOledWidth; start += kDataBytesPerWrite) {
    Wire.beginTransmission(address_);
    Wire.write(kControlData);
    Wire.write(columns + start, kDataBytesPerWrite);
    r = mapWireResult(Wire.endTransmission());
    if (r != DisplayBackendResult::Ok) {
      return r;
    }
  }
  return DisplayBackendResult::Ok;
}

}  // namespace visionx

#endif  // ARDUINO_ARCH_ESP32
