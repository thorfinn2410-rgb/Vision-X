# NetworkSupervisor + LinkProbe (Module 18)

NetworkSupervisor runs the multi-network Wi-Fi on the main loop: it executes NetworkPolicy's actions with WiFiManager, hands a passphrase from NetworkStore to `beginStation()` (and wipes its copy), records successful connections, starts mDNS (`visionx.local`, `_http._tcp` on port 80) while connected (`MdnsStarter`, host-tested: only marked active when `mdns_init`, the hostname, the instance name and the service all succeed; otherwise the responder is freed and the attempt is repeated from the main loop, without waiting, 2 s later, then 4, 8, … up to every 60 s while the connection lasts; a new connection tries at once; a started responder is never initialized again), and measures link quality with LinkProbe.

LinkProbe sends ICMP echo requests through ESP-IDF's ping session (its own task; callbacks only update a spinlocked record): 4 pings to the gateway every 30 s while connected, and 3 pings to 8.8.8.8 only when the user asks for an internet check. A network that blocks ICMP reports "unreachable" even if other traffic works.

The four conditions are kept apart: Wi-Fi connected (here), gateway quality (here), internet reachable (here, on demand), laptop reachable (HttpApi client activity + the dashboard's own polling) and AI backend reachable (dashboard only).

| Part | State |
|---|---|
| Source | ESP32 only; compiled into the firmware (2026-10-30, 0 warnings) |
| Host tests | none (the decisions it executes are host-tested in NetworkPolicy) |
| Board | **not run**: no connection, scan, ping or mDNS has been tried |

Blocking: `beginStation()` and a scan from a stopped radio re-initialize the Wi-Fi driver (a few hundred ms in the main loop). Everything else is non-blocking.

## Changes in 1.2.0-dev (2026-10-30)

- **Website provisioning:** setup mode on WiFiManager's existing WPA2 AP (never open, never STA+AP).
  - Phases: Scanning, Starting, Active, Failed.
  - SSID `VisionX-Setup-XXXX` (MAC). The passphrase is 12 random readable characters, made after the scan so the RNG runs with the radio on.
- **When it starts:**
  - `wifi setup` / `POST /api/network/setup`
  - automatically 10 s after boot when no network is saved
  - as recovery after 5 min without a connection (5 min window, then station mode again)
  - A requested setup closes after 15 min without page activity (if any network is saved).
- **Display:** the credentials go to the OLED only; the USB log names the network but not its password (since 1.3.0-dev). `status()` reports the phase and SSID, never the passphrase.
- **Refactor:** `collectScan()` is shared by normal operation and setup.
- **Reporting:** `quality(slot)` and `lastScore(slot)` feed `/api/network`.
- **Status:** compiled; **not run on the board**.

## mDNS service record (1.5.0)

- Next to the hostname `visionx.local` and `_http._tcp` (both unchanged), the device advertises **`_visionx._tcp`** on `config::kHttpPort` with TXT records `id=<deviceId>` (`vx-` + factory base MAC; left out if the eFuse MAC cannot be read), `api=<config::kApiVersion>` (2 since protocol v2) and `fw=1.5.0` (`config::kFirmwareVersion`). A companion can find VisionX glasses by service type and tell several apart by `id` without opening a connection.
- Registered in `configure()` with `mdns_service_add()` (ESP-IDF 4.4 mDNS, bundled with the pinned framework). Compiled; **not run on the board** (to check with `dns-sd -B _visionx._tcp` / `dns-sd -L`).

## SNTP and protocol v2 (1.5.0, 2026-12-16)

- **SNTP:** at the first `StationConnected` of a boot, `update()` calls Arduino's `configTime(0, 0, config::kNtpServer1..3)` once (`pool.ntp.org`, `time.google.com`, `time.cloudflare.com`; UTC; lwIP SNTP in poll mode, which keeps re-synchronising on its own across reconnects). Never from the setup access point. `NetworkStatus.timeSyncStarted` reports it. The controller treats the time as valid only from 2024-01-01 (Common/WallClock.h) and never invents one. Threading: `configTime()` runs on the main loop like the other Wi-Fi calls; the sdkconfig of the pinned framework has `CONFIG_LWIP_TCPIP_CORE_LOCKING` off (the SNTP API calls are the usual Arduino-ESP32 practice) and `CONFIG_LWIP_SNTP_MAX_SERVERS` = 3. Compiled; **not run on the board**.
- The mDNS TXT `api` now reads `2` (`config::kApiVersion`).
