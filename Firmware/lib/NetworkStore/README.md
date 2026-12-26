# NetworkStore (Module 16)

The saved Wi-Fi networks: up to 6 SSID + passphrase pairs, a "phone hotspot" flag, and a small history (most recent success, success count), stored as one checksummed record in NVS (namespace `vx_net`, key `table`) through `PreferencesNetworkPersistence`.

| Part | State |
|---|---|
| `NetworkStore.h/.cpp` | Pure C++11; host-tested: `test_network_store` 10/10 (2026-10-30) |
| `PreferencesNetworkPersistence.h/.cpp` | ESP32 only (Arduino Preferences); compiled, not run on the board |

## Rules

- SSID: 1–32 bytes, no control characters; UTF-8 accepted and compared byte for byte (a phone named `Nirupam’s F23` with a typographic apostrophe is a different SSID from `Nirupam's F23`). Add networks from a scan (`wifi add <n>`) so the bytes are exact.
- Passphrase: empty (open network) or 8–63 printable ASCII characters (WPA2 passphrase rules).
- Adding an SSID that is already saved replaces its passphrase and flag and keeps its slot and history.
- A missing, foreign or corrupted record loads as an empty table; nothing is written until the first change.
- Passphrases leave the class only through `copyPassphrase()` (used by NetworkSupervisor for the radio). `get()` returns SSID and flags only. Removed records and temporary copies are wiped with volatile writes.
- Failed connection attempts are not persisted (NetworkPolicy keeps them in RAM), so a network that is down does not wear the flash.

## Security limit

NVS is **not encrypted** on this board configuration: anyone with physical access can read the flash and the stored passphrases (the same as the Arduino WiFi library's own storage). Flash encryption would need eFuse changes, which this project does not make.
