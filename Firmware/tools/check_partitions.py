#!/usr/bin/env python3
"""Release check for the flash layout (run after `pio run -e xiao_esp32s3`).

Checks that:
  1. platformio.ini selects default_8MB.csv for the firmware environment;
  2. the board file has 8 MB of flash;
  3. the built firmware.bin fits the app slot of that table, with a margin;
  4. the single-file generator's header names the same 8 MB scheme (and no
     4 MB one).

Usage: python3 -I tools/check_partitions.py [project_dir]
Exit code 0 when every check passes.
"""
import configparser
import csv
import json
import pathlib
import sys

root = pathlib.Path(sys.argv[1] if len(sys.argv) > 1 else ".").resolve()
home = pathlib.Path.home() / ".platformio"
failures = []


def check(ok, text):
    print(("PASS  " if ok else "FAIL  ") + text)
    if not ok:
        failures.append(text)


ini = configparser.ConfigParser(inline_comment_prefixes=(";",))
ini.read(root / "platformio.ini")
env = ini["env:xiao_esp32s3"]
table = env.get("board_build.partitions", "").strip()
check(table == "default_8MB.csv", f"platformio.ini partition table is default_8MB.csv (found {table or 'none'})")

board = json.loads((home / "platforms/espressif32/boards" / f"{env['board'].strip()}.json").read_text())
check(board["upload"]["flash_size"] == "8MB", f"board flash size is 8MB (found {board['upload']['flash_size']})")

csv_path = home / "packages/framework-arduinoespressif32/tools/partitions" / table
apps = []
for row in csv.reader(line for line in csv_path.read_text().splitlines() if line.strip() and not line.startswith("#")):
    name, kind, _sub, _offset, size = (c.strip() for c in row[:5])
    if kind == "app":
        apps.append((name, int(size, 0)))
slot = min(size for _, size in apps) if apps else 0
check(bool(apps), f"{table} has app slots: {', '.join(f'{n} {s:,} B' for n, s in apps)}")

firmware = root / ".pio/build/xiao_esp32s3/firmware.bin"
if firmware.exists():
    size = firmware.stat().st_size
    check(size <= slot * 0.9, f"firmware.bin {size:,} B fits the {slot:,} B app slot with 10 % margin ({100 * size / slot:.1f} % used)")
else:
    check(False, "firmware.bin exists (run `pio run -e xiao_esp32s3` first)")

generator = (root / "tools/make_single_file.py").read_text()
check("default_8MB" in generator and "4MB with spiffs" not in generator,
      "export header names the 8 MB scheme and no 4 MB scheme")

print(f"\n{len(failures)} check(s) failed" if failures else "\nall partition checks passed")
sys.exit(1 if failures else 0)
