# src/

`main.cpp` (Module 15): construction, `setup()`, `loop()`, wiring only. Constructs every module once in static storage (including WiFiManager, NetworkStore with its NVS persistence, LinkProbe, NetworkSupervisor, ApiBridge, HttpApi, DeviceConsole and the OLED backend) and hands them to VisionXController. No credentials are compiled in. Compiled and linked for `xiao_esp32s3` (2026-10-30, 0 warnings); not flashed or run on the board.
