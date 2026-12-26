# Common

`Util.h` (header only): the single definition of helpers that were copied into several modules:
- `saturatingIncrement`
- big-endian `get16`/`get32`/`put16`/`put32`
- `secureZero` (volatile zeroing for buffers that held secrets)
- `boundedLength`
- `timeReached` (wrap-safe deadlines)
- `readableCharacter` / `isReadableCharacter` (the no-look-alike alphabet used by the pairing code and the setup passphrase)

`DeviceId.h` (1.5.0, header only): `formatDeviceId(mac, out)` gives `"vx-"` + 12 lowercase hex digits (pure C++11, host-tested in `test_api_format`); on the ESP32, `readDeviceId(out)` **reads** the factory base MAC with `esp_efuse_mac_get_default()` (never writes eFuses) and formats it. Used by `/api/info`, `DEVICE_CONNECTED` and the mDNS TXT `id`.

`Crc32.h` (protocol v2, header only, pure C++11): the one CRC-32 of the firmware, IEEE 802.3 / zlib (`crc32Begin`, `crc32Update`, `crc32End`, `crc32Of`; reflected polynomial `0xEDB88320`, init and final XOR `0xFFFFFFFF`, 16-entry nibble table in a function-local `static const`). `"123456789"` gives `0xCBF43926`, as Node's `zlib.crc32`. Moved here from CommunicationManager, which now delegates to it; StorageManager uses it for the photo and video `crc32`. The ESP32 ROM CRC is not used, so device and host run the same code. Host-tested in `test_media_index` (reference vectors, incremental = one pass) and `test_communication`.

`WallClock.h` (protocol v2, header only, pure C++11): `kValidEpochFromSeconds` (2024-01-01T00:00:00Z), `epochSecondsValid()` and `validEpochMs(seconds, micros)` (0 = not valid). main.cpp's `EspWallClock` reads `gettimeofday()` through it. Host-tested in `test_media_index`.
