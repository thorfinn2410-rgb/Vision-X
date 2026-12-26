"""Builds VisionX_V1.ino: the whole VisionX V1 firmware in one file.

Mechanical only. Each project file is copied verbatim, except:
  - `#pragma once` lines are dropped (one file: every header appears once);
  - `#include "X.h"` lines for the project's own headers are dropped (they are
    inlined above); framework includes are kept;
  - private (anonymous-namespace) names that more than one .cpp defines are
    renamed per file with #define/#undef around that file, so they do not
    collide in one translation unit. No logic line is edited.
Usage: python3 -I amalgamate.py <project_dir> <out_file> <rename,list>
"""
import pathlib
import re
import sys

root = pathlib.Path(sys.argv[1])
out_path = pathlib.Path(sys.argv[2])
renames = [n for n in sys.argv[3].split(",") if n] if len(sys.argv) > 3 else []

# Dependency order: every header after the headers it includes.
HEADERS = [
    "include/config.h",
    "lib/Common/Util.h", "lib/Common/DeviceId.h", "lib/Common/Crc32.h", "lib/Common/WallClock.h",
    "lib/VideoFormat/AviFormat.h",
    "lib/DisplayManager/DisplayBackend.h", "lib/DisplayManager/DisplayManager.h",
    "lib/OledDisplay/OledBackend.h",
    "lib/EncoderManager/QuadratureDecoder.h", "lib/EncoderManager/EncoderManager.h",
    "lib/TouchManager/TouchEdgeRing.h",
    "lib/TouchManager/TouchInput.h", "lib/TouchManager/GpioTouchInput.h",
    "lib/TouchManager/TouchManager.h",
    "lib/TouchGesture/TouchGesture.h",
    "lib/CameraManager/CameraManager.h",
    "lib/StorageManager/MediaIndex.h", "lib/StorageManager/StorageManager.h",
    "lib/CommunicationManager/CommProtocol.h", "lib/CommunicationManager/CommTransport.h",
    "lib/CommunicationManager/CommunicationManager.h",
    "lib/StateMachine/StateMachine.h",
    "lib/PhoneLink/PhoneLink.h",
    "lib/ErrorManager/ErrorManager.h",
    "lib/WiFiManager/WiFiManager.h",
    "lib/NetworkStore/NetworkStore.h", "lib/NetworkStore/PreferencesNetworkPersistence.h",
    "lib/NetworkPolicy/NetworkPolicy.h",
    "lib/NetworkSupervisor/LinkProbe.h", "lib/NetworkSupervisor/MdnsStarter.h",
    "lib/NetworkSupervisor/NetworkSupervisor.h",
    "lib/ApiBridge/ApiBridge.h",
    "lib/ApiFormat/Json.h", "lib/ApiFormat/EnumNames.h", "lib/ApiFormat/ApiJson.h",
    "lib/ApiFormat/HttpRange.h",
    "lib/DeviceAuth/DeviceAuth.h", "lib/DeviceAuth/EspAuthStorage.h",
    "lib/HttpApi/SetupPage.h", "lib/HttpApi/HttpApi.h",
    "lib/BleLink/BleFraming.h", "lib/BleLink/BleTransfer.h", "lib/BleLink/BleSession.h", "lib/BleLink/BleStartup.h",
    "lib/BleLink/BleLink.h",
    "lib/DeviceConsole/DeviceConsole.h",
    "lib/VisionXController/VisionXController.h",
]
SOURCES = [
    "lib/VideoFormat/AviFormat.cpp",
    "lib/DisplayManager/DisplayManager.cpp",
    "lib/OledDisplay/OledBackend.cpp",
    "lib/EncoderManager/EncoderManager.cpp",
    "lib/TouchManager/GpioTouchInput.cpp", "lib/TouchManager/TouchManager.cpp",
    "lib/TouchGesture/TouchGesture.cpp",
    "lib/CameraManager/CameraManager.cpp",
    "lib/StorageManager/MediaIndex.cpp", "lib/StorageManager/StorageManager.cpp",
    "lib/CommunicationManager/CommProtocol.cpp",
    "lib/CommunicationManager/CommunicationManager.cpp",
    "lib/StateMachine/StateMachine.cpp",
    "lib/PhoneLink/PhoneLink.cpp",
    "lib/ErrorManager/ErrorManager.cpp",
    "lib/WiFiManager/WiFiManager.cpp",
    "lib/NetworkStore/NetworkStore.cpp", "lib/NetworkStore/PreferencesNetworkPersistence.cpp",
    "lib/NetworkPolicy/NetworkPolicy.cpp",
    "lib/NetworkSupervisor/LinkProbe.cpp", "lib/NetworkSupervisor/MdnsStarter.cpp",
    "lib/NetworkSupervisor/NetworkSupervisor.cpp",
    "lib/ApiBridge/ApiBridge.cpp",
    "lib/ApiFormat/Json.cpp", "lib/ApiFormat/EnumNames.cpp", "lib/ApiFormat/ApiJson.cpp",
    "lib/ApiFormat/HttpRange.cpp",
    "lib/DeviceAuth/DeviceAuth.cpp", "lib/DeviceAuth/EspAuthStorage.cpp",
    "lib/HttpApi/HttpApi.cpp",
    "lib/BleLink/BleFraming.cpp", "lib/BleLink/BleTransfer.cpp", "lib/BleLink/BleSession.cpp", "lib/BleLink/BleStartup.cpp",
    "lib/BleLink/BleLink.cpp",
    "lib/DeviceConsole/DeviceConsole.cpp",
    "lib/VisionXController/VisionXController.cpp",
]
MAIN = "src/main.cpp"

local_headers = {pathlib.Path(h).name for h in HEADERS}
include_re = re.compile(r'^\s*#\s*include\s+"([^"]+)"\s*$')
pragma_re = re.compile(r"^\s*#\s*pragma\s+once\s*$")

dropped = []


def body(rel):
    lines = []
    for n, line in enumerate((root / rel).read_text().splitlines(), 1):
        m = include_re.match(line)
        if pragma_re.match(line) or (m and m.group(1) in local_headers):
            dropped.append((rel, n, line))
            continue
        lines.append(line)
    return "\n".join(lines) + "\n"


def module_of(rel):
    return pathlib.Path(rel).stem


def section(rel, wrap_renames):
    text = ""
    tag = module_of(rel)
    defs = [n for n in renames if re.search(r"\b%s\b" % re.escape(n), (root / rel).read_text())]
    text += "\n// " + "=" * 96 + "\n// FILE: " + rel + "\n// " + "=" * 96 + "\n"
    if wrap_renames:
        for n in defs:
            text += "#define %s %s_%s\n" % (n, tag, n)
    text += body(rel)
    if wrap_renames:
        for n in defs:
            text += "#undef %s\n" % n
    text += "// END OF FILE: " + rel + "\n"
    return text


out = """// VisionX V1 firmware - the complete firmware in ONE file.
// Seeed Studio XIAO ESP32-S3 Sense + OV2640, Arduino-ESP32 2.0.17.
//
// GENERATED from the VisionX-ESP32 project (the master copy; edit that, then
// regenerate). Every project file appears below verbatim, in dependency order,
// marked "FILE:". Only mechanical changes were made to combine them:
//   - `#pragma once` and `#include "<project header>"` lines removed;
//   - private names that more than one module defines in its anonymous
//     namespace (e.g. kEventNames, noAction) are renamed per module with
//     #define/#undef. Shared helpers have one definition (lib/Common/Util.h).
// BatteryManager (Module 11) is deferred and has no source. No Wi-Fi
// password is in this file: networks are added on the USB serial console.
//
// Arduino IDE: esp32 core 2.0.17, Board XIAO_ESP32S3, PSRAM "OPI PSRAM",
// USB CDC On Boot "Enabled", USB Mode "Hardware CDC and JTAG", Flash Size
// "8MB", Partition Scheme "Default with spiffs (3MB APP/1.5MB SPIFFS)"
// (default_8MB: two 3,342,336-byte app slots; the firmware is about 1.5 MB,
// too large for any 4 MB scheme). Erase All Flash: Disabled (keeps NVS).
"""
for h in HEADERS:
    out += section(h, False)
for s in SOURCES:
    out += section(s, True)
out += section(MAIN, False)
out_path.write_text(out)

# Self-check: every kept line of every file appears, in order, in the output.
all_files = HEADERS + SOURCES + [MAIN]
drop_set = {(r, n) for r, n, _ in dropped}
pos = 0
for rel in all_files:
    for n, line in enumerate((root / rel).read_text().splitlines(), 1):
        if (rel, n) in drop_set:
            continue
        i = out.find(line + "\n", pos)
        assert i >= 0, (rel, n, line)
        pos = i + len(line) + 1
print("files:", len(all_files), "dropped lines:", len(dropped), "renamed names:", renames)
print("output:", out_path, len(out.splitlines()), "lines", len(out.encode()), "bytes")
