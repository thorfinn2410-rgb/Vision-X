# BatteryManager (Module 11)

Battery-voltage measurement and battery-status reporting.

Status: Deferred — hardware readiness gate not met; implementation intentionally withheld.

| Part | State |
|---|---|
| Source | **Deferred: not implemented, deliberately.** No ADC code, no status values |
| Reason | The hardware-readiness gate is not met (below) |
| `config.h` | `kBatterySenseEnabled = false`, `kBatterySensePin = kNoPin`; `BatterySenseCheck` refuses any other value at compile time |

Nothing in the firmware reads a battery voltage. No module may present a battery voltage or percentage until this module exists on a verified circuit.

## Readiness gate (checked 2026-10-25, repository evidence only)

Inspected: `include/config.h` (battery section, encoder pin note, `BatterySenseCheck`), `docs/HARDWARE.md` (Battery; "Why encoder DT is on GPIO1"; peripherals table), `docs/TEST_LOG.md` (hardware bring-up checks), `docs/ARCHITECTURE.md`, `README.md`, and the pinned board variant `variants/XIAO_ESP32S3/pins_arduino.h`.

| Required fact | Repository evidence | Status |
|---|---|---|
| Battery chemistry, nominal and maximum voltage, cell count | Only "Seeed recommends a rechargeable 3.7 V lithium cell"; the actual cell is unspecified. TEST_LOG: "Battery specification: not run" | **Missing** |
| Sensing circuit exists | `config.h` and HARDWARE.md: "The board has no battery-sense circuit". The Seeed wiki says there is no battery GPIO on this board, and the Plus's `ADC_BAT` (GPIO10) is the camera XCLK on the Sense | **Missing (no circuit)** |
| ADC GPIO for sensing | None assigned (`kNoPin`). All ADC1 header pins GPIO1-6 are assigned or excluded; GPIO1 (A0) now carries encoder DT. GPIO7-9 are microSD, GPIO10 is camera XCLK. ADC2 cannot be relied on while Wi-Fi is active | **Missing; needs a pin reallocation** |
| Divider topology and resistor values | "Not decided" (HARDWARE.md) | **Missing** |
| Filtering / protection | "Not decided" | **Missing** |
| ADC input stays within safe limits over the battery range | Cannot be established without the divider and the cell's maximum voltage | **Missing** |
| Conversion formula | None | **Missing** |
| Calibration measurements / tolerances | None recorded | **Missing** |
| Circuit physically verified | No wiring, no measurement recorded | **Missing** |

## Why these are prerequisites

- Without the divider ratio there is no way to turn an ADC reading into a battery voltage. Any multiplier would be invented, and a plausible-looking wrong voltage is worse than none.
- Without the cell's maximum voltage and the divider, nobody can confirm the ADC pin stays inside the ESP32-S3's input limits. A wrong guess risks damaging the pin.
- Without a pin, the code would read a GPIO that already belongs to the encoder, touch, I2C, camera or microSD.
- Without the chemistry and a product decision, voltage thresholds or a percentage would be borrowed from another battery. Voltage is not a linear measure of charge.

## Minimum evidence to unblock

1. **Battery:** label or datasheet giving chemistry, cell count, nominal / full-charge / cut-off voltage, and whether it has a protection circuit. Record it in `docs/HARDWARE.md`.
2. **Circuit design:** divider resistor values and tolerance, topology (BAT+ to divider to ADC pin, ground reference), optional filter capacitor, and whether the divider is switched to avoid constant drain. Show that the ADC node stays within the chosen attenuation's range at full charge.
3. **Pin decision:** an ADC1-capable GPIO, freed by a deliberate reallocation (e.g. moving a peripheral, or revisiting GPIO3 after the eFuse check). Applied in `config.h`, where `kBatterySenseEnabled`/`kBatterySensePin` and `BatterySenseCheck` must be changed deliberately.
4. **Physical verification:** the divider built as documented, with at least two reference measurements recorded in `docs/TEST_LOG.md` (multimeter battery voltage vs ADC-node voltage).
5. **Product decision (optional):** whether to report only voltage, or also low/critical thresholds. A percentage needs a justified model for the chosen cell.

Once 1-4 are recorded, the module can be implemented. Plan:
- ADC1 one-shot reading through the pinned framework's calibrated millivolt API, keeping raw counts, ADC-node millivolts and battery millivolts separate;
- a bounded small average;
- explicit validity and error status;
- no percentage unless item 5 justifies one.

Not done (by design): no ADC code, no `config.h` change, no build, no hardware interaction.
