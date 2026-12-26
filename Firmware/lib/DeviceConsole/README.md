# DeviceConsole (Module 22)

USB serial console (115200 baud, `pio device monitor`): timestamped event log and Wi-Fi provisioning. The only module that uses `Serial`.

| Command | Effect |
|---|---|
| `help`, `status`, `errors` | information |
| `wifi list` | saved networks (SSID, slot, flags, connections; never passphrases) |
| `wifi scan` | scan and list visible networks with numbers |
| `wifi add <n> [phone]` | save network `<n>` from the last scan; the password is typed blind (echoed as `*`) |
| `wifi add [phone]` | type the SSID yourself, then the password |
| `wifi del <slot>`, `wifi phone <slot> on/off`, `wifi forget-all` | manage saved networks |
| `wifi mode auto/phone`, `wifi mode manual <slot>` | selection mode (not saved across reboots) |
| `wifi check` | internet reachability ping |

Passwords are never printed or logged; the console's copies are wiped after use. Output never blocks (TX timeout 0; lines that do not fit the USB buffer are dropped and counted). At most one command runs per main-loop update.

Compiled (2026-10-30); not run on the board.

## Changes in 1.2.0-dev (2026-10-30)

- `auth show` prints the pairing code (explicit local request only; never in the log).
- `auth new` replaces the code after a typed `yes`.
- `wifi setup` / `wifi setup stop` open and close the setup network.
- `status` reports dropped live events and console lines.
