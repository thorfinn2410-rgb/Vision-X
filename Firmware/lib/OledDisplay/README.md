# OledBackend (Module 2b)

`IDisplayBackend` for a 128-pixel-wide I2C OLED: SSD1306 (default) or SH1106 (`config::kOledController`), 64 or 32 pixels high (`config::kOledHeight`). Uses Arduino `Wire` (I2C port 0) on the config.h SDA/SCL pins at `kI2cHz`; the camera's SCCB uses its own port.

- `begin()` probes 0x3C, then 0x3D, initializes the first that acknowledges, clears the panel and turns it on. No panel: `NotResponding` (DisplayManager reports `DeviceNotResponding`; the device keeps working).
- `present()` draws the 4 × 21 text frame with a built-in 5×7 font. On a 64-pixel panel each text line uses every second page; only those 4 pages are written (≈512 bytes, ≈50 ms at 100 kHz, blocking the main loop).
- Every transfer is bounded by the Wire timeout (20 ms).
- **Contrast (1.5.0):** `config::kOledContrast` (command 0x81), default 0x7F instead of the common 0xCF, checked at compile time to 0x10..0xFF. A **secondary** heat measure only: a hot panel is first a wiring or supply question (3V3, no short on VCC/GND), not something contrast fixes.
- **Recovery (1.5.0):** `DisplayManager` calls `begin()` again after a failure, with backoff 1 s → 30 s and at most one attempt per loop iteration. One attempt is one probe of each address (a missing panel answers with a NACK or the Wire timeout) and, if found, the init sequence and a cleared panel.

**Provisional:** the module's controller, size and address are not identified. If the picture is shifted by 2 columns, the controller is an SH1106; if it is garbled or doubled, check `kOledHeight`. Compiled; not run on the board.
