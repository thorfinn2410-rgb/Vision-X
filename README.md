# VisionX

VisionX is an experimental smart-glasses platform built around the Seeed Studio XIAO ESP32-S3 Sense. The project combines embedded firmware, camera hardware, a display interface, input controls, and a companion software application.

## Project Overview

VisionX is designed to explore an extensible smart-glasses system with camera capture, device interaction, connectivity, and AI-assisted capabilities.

### Hardware

The current hardware design includes:

- Seeed Studio XIAO ESP32-S3 Sense
- OV2640 camera
- 0.96-inch I2C OLED display
- microSD storage
- Rotary encoder
- TTP223 touch sensor

Hardware configuration may change as development progresses.

## Repository Structure

| Directory | Description |
|---|---|
| `Firmware/` | Embedded firmware and device-side functionality |
| `Companion/` | Companion application and local gateway |
| `Standalone/` | Standalone project components |

Refer to the README files inside each directory for component-specific documentation and setup instructions.

## Development Status

VisionX is an experimental project under active development.

- Firmware build and host-side tests have been performed.
- Physical hardware acceptance testing is not yet complete.
- Companion integration tests include simulated devices and mocked external services.
- Real-device and real-network integration still require validation.
- Firmware and Companion protocol documentation need reconciliation before full compatibility can be claimed.

Features and compatibility may change between versions.

## Requirements

Development requirements vary by component. Consult the documentation inside `Firmware/`, `Companion/`, and `Standalone/` before building or running individual components.

## Configuration and Security

- Do not commit API keys, passwords, private certificates, or personal credentials.
- Use local environment configuration for secrets.
- Provide your own API credentials where an external AI service is required.
- Review third-party dependency licences before redistribution.

## Contributing

Contributions, bug reports, and suggestions are welcome.

Please review the relevant component documentation before making changes. Contributions should include appropriate tests and documentation where applicable.

## Licence

This project is licensed under the Apache License, Version 2.0.

See the [LICENSE](LICENSE) file for the full licence text.

---

VisionX is an experimental hardware and software project. Use and modify it at your own discretion.
