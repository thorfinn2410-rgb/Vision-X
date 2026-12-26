# Build, test and flash (firmware 1.5.0)

Everything up to section 6 runs on the Mac without the board.

**Only the owner flashes, by typing the commands in section 6.** Agents and scripts build and host-test only. They never run an upload, the serial monitor, or any esptool / espefuse command.

## 1. Toolchain (pinned; do not upgrade as part of a release)

| Item | Version | Where it is set |
|---|---|---|
| PlatformIO Core | 6.2.0 | `~/.platformio/penv/bin/pio` |
| Platform | `espressif32@6.9.0` | `platformio.ini` |
| Arduino-ESP32 | 2.0.17 (package `framework-arduinoespressif32` 3.20017.241212), on ESP-IDF 4.4 | by the platform |
| Compiler (target) | `toolchain-xtensa-esp32s3` 8.4.0+2021r2-patch5 (GCC 8.4.0) | by the platform |
| esptool | `tool-esptoolpy` 1.40501.0 (esptool 4.5.1) | by the platform; used only by the owner's upload |
| Board | `seeed_xiao_esp32s3`: 8 MB flash, QIO 80 MHz, upload 460800 baud | `platformio.ini`, the board JSON |
| Partitions | `default_8MB.csv`: nvs 0x9000 (20 KB), otadata 0xe000, app0 0x10000 (3,342,336 B), app1 0x340000, spiffs 0x670000, coredump 0x7f0000 | `platformio.ini` |
| Host compiler (native tests) | Apple clang 21.0.0, `-std=c++11 -Wall -Wextra -Werror` | `[env:native]` |
| Language | C++11 throughout | |

There are no `lib_deps`. Every library is in `lib/` or comes with the framework.

## 2. Firmware build

```sh
cd ~/Documents/VisionX-ESP32
~/.platformio/penv/bin/pio run -e xiao_esp32s3 -t clean   # optional; for release evidence
~/.platformio/penv/bin/pio run -e xiao_esp32s3
```

- **Expected:** `SUCCESS` and **0 compiler warnings** (`-Wall -Wextra`). Count warnings with `... 2>&1 | grep -c "warning:"`; the result must be 0.
- **Output:** `.pio/build/xiao_esp32s3/`, containing `firmware.bin`, `bootloader.bin`, `partitions.bin`, `firmware.elf` and `firmware.map`.
- **Include path:** the `-I include` flag in `platformio.ini` is required. Without it, the `lib/` modules pick up the toolchain's own `config.h`.

## 3. Host tests (native)

The Mac's default macOS 27 SDK fails to link the native test programs, so select the 26.5 SDK explicitly:

```sh
SDKROOT=/Library/Developer/CommandLineTools/SDKs/MacOSX26.5.sdk ~/.platformio/penv/bin/pio test -e native
# one suite:
SDKROOT=/Library/Developer/CommandLineTools/SDKs/MacOSX26.5.sdk ~/.platformio/penv/bin/pio test -e native -f native/test_contract
```

- **Expected:** every suite `PASSED`. On 2026-12-16 the count was 282/282 test cases in 20 suites.
- **Contract suite:** `test_contract` compares the firmware's JSON with `test/contract/device/*.json` byte for byte. It also replays the Companion's `/api/display` requests from `test/contract/companion/`.
  - To regenerate after an intended contract change, set `VISIONX_CONTRACT_WRITE=1`.
  - See `test/native/test_contract/README.md`.

## 4. Compile-time checks and the partition check

```sh
# config.h compile-time checks, with the host compiler and the ESP32-S3 compiler
sh test/compile_fail/run.sh c++ ~/.platformio/packages/toolchain-xtensa-esp32s3/bin/xtensa-esp32s3-elf-g++

# after a firmware build: the flash layout and the app's size against its slot
python3 -I tools/check_partitions.py
```

- **compile_fail:** each compiler is a *positional* argument; `CXX=` is ignored. Expected: `42 passed, 0 failed` per compiler.
- **check_partitions:** expected `all checks passed`.

## 5. Standalone single-file project

A generated single `main.cpp` that builds as its own PlatformIO project. It is for reading or sharing the firmware as one file; the release firmware is the one from section 2.

```sh
python3 -I tools/make_single_file.py ~/Documents/VisionX-ESP32 \
  ~/Documents/PlatformIO/Projects/VisionX-V1-Standalone/src/main.cpp kEventNames,noAction
cd ~/Documents/PlatformIO/Projects/VisionX-V1-Standalone
~/.platformio/penv/bin/pio run -t clean   # required: otherwise SCons may skip the regenerated main.cpp
~/.platformio/penv/bin/pio run
```

Expected: `SUCCESS` with 0 warnings, and RAM and flash within 0.1 % of the section 2 build.

## 6. Flashing: done by the owner only

### 6.1 Pre-flight backups

The last known-good image (the `pre-v1-final` tag, commit `3218ce0`) is kept in `~/Documents/VisionX-builds/`:

| File | Written at | Size |
|---|---|---|
| `pre-v1-final-3218ce0.bootloader.bin` | 0x0 | 15,104 B |
| `pre-v1-final-3218ce0.partitions.bin` | 0x8000 | 3,072 B |
| `pre-v1-final-3218ce0.bin` (app) | 0x10000 | 1,529,728 B |
| `pre-v1-final-3218ce0.standalone-main.cpp` | source of that build, single file | |
| `stage1a-touch-classifier.uncommitted.patch` | an older uncommitted change, for reference | |

Before flashing a new build:

1. Check that those files are present: `ls -l ~/Documents/VisionX-builds`.
2. Keep a copy of the image you are about to flash next to them, named after its commit:

```sh
cd ~/Documents/VisionX-ESP32
H=$(git rev-parse --short HEAD)
cp .pio/build/xiao_esp32s3/firmware.bin   ~/Documents/VisionX-builds/v1-complete-$H.bin
cp .pio/build/xiao_esp32s3/bootloader.bin ~/Documents/VisionX-builds/v1-complete-$H.bootloader.bin
cp .pio/build/xiao_esp32s3/partitions.bin ~/Documents/VisionX-builds/v1-complete-$H.partitions.bin
shasum -a 256 ~/Documents/VisionX-builds/*.bin
```

### 6.2 Flash and watch the boot (the owner types these)

```sh
cd ~/Documents/VisionX-ESP32
~/.platformio/penv/bin/pio run -e xiao_esp32s3 -t upload     # add --upload-port /dev/cu.usbmodemXXXX if asked
~/.platformio/penv/bin/pio device monitor                    # 115200 baud; Ctrl-C to leave
```

**What the upload writes.** It runs `esptool write_flash -z` with four images:

| Offset | Image |
|---|---|
| 0x0 | bootloader |
| 0x8000 | partition table |
| 0xe000 | `boot_app0.bin`, from the framework (selects app0) |
| 0x10000 | the app |

It **does not erase** anything else. The NVS partition (0x9000-0xDFFF) is not written, so the saved Wi-Fi networks and the pairing code survive, and every paired dashboard stays paired. The microSD card is not touched.

If the board is not detected, hold BOOT while plugging in USB, then upload again. That is the ROM download mode and changes nothing on the chip.

### 6.3 Going back to the previous image (the owner types this)

```sh
cd ~/Documents/VisionX-builds
~/.platformio/penv/bin/python ~/.platformio/packages/tool-esptoolpy/esptool.py \
  --chip esp32s3 --port /dev/cu.usbmodemXXXX --baud 460800 write_flash -z \
  0x0     pre-v1-final-3218ce0.bootloader.bin \
  0x8000  pre-v1-final-3218ce0.partitions.bin \
  0xe000  ~/.platformio/packages/framework-arduinoespressif32/tools/partitions/boot_app0.bin \
  0x10000 pre-v1-final-3218ce0.bin
```

These are the same four regions the normal upload writes, with the same NVS-preserving behaviour.

The previous image speaks protocol v1 (`apiVersion` 1). The files that 1.5.0 writes under `/VISIONX/VXMETA/` on the card are left in place.

## 7. Never done

- **No erasing:**
  - no `esptool.py erase_flash` or `erase_region`;
  - no `pio run -t erase`;
  - no `--erase-all` and no "erase flash before upload" options.
- **No NVS reset:**
  - no `nvs_flash_erase()` and no clearing of the NVS partition;
  - no `auth new` as part of a flash: it revokes every dashboard;
  - deleting or adding Wi-Fi networks is a normal user action (`wifi del` / `wifi add`), not a flashing step.
- **No eFuse operation of any kind:**
  - no `espefuse.py burn_*`;
  - no flash encryption or secure boot setup;
  - `docs/HARDWARE.md` mentions a read-only `espefuse.py summary` for GPIO3. It is not needed for V1 (GPIO3 is unused) and is never part of a flash.
- **No changes to the board setup:**
  - no change to the partition table;
  - no formatting of the microSD card;
  - no change to pin assignments or the TTP223 settings in `config.h` without a recorded hardware measurement (`docs/HARDWARE.md`).
- **No toolchain changes:** no framework, platform or toolchain upgrade during a release.
