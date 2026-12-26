# WiFiManager (Module 7)

Owns the Wi-Fi radio through the **public ESP-IDF APIs** bundled with Arduino-ESP32 2.0.17 (`espressif32@6.9.0`, ESP-IDF 4.4.7): `esp_wifi.h`, `esp_wifi_default.h`, `esp_netif.h`, `esp_event.h`. Two modes, mutually exclusive:
- **Station**: joins an existing network and reconnects without blocking.
- **WPA2 access point**: a secured local network.

Reports state, IPv4 address and RSSI.

| Part | State |
|---|---|
| Source (`WiFiManager.h/.cpp`) | Station and secured AP implemented; static source inspection only |
| Compilation | Compiled for `xiao_esp32s3` on 2026-10-27 in a separate scratch build: no warnings with `-Wall -Wextra`. It is **not part of the firmware** (no transport uses it, and `main.cpp` does not construct it) |
| Automated tests | **Not performed** (no hardware seam; it can only be exercised on the target) |
| Wi-Fi on the board | **Not verified**: no connection, reconnection or access point has been tried |

**Not** this module's job: HTTP or WebSocket servers, REST APIs, cloud services, BLE, phone pairing or protocols, file transfers, microSD, camera streaming, captive portals, DHCP or static-IP settings, simultaneous station + AP. Those belong to Modules 9 and 12. It depends on no other module (not even `config.h`: there are no Wi-Fi settings there). No Serial output, no `delay()`, no tasks of its own.

The class is `visionx::WiFiManager`; the namespace keeps it apart from third-party libraries with a global class of the same name.

## Why ESP-IDF instead of the Arduino `WiFi` object

In the pinned framework, `WiFi.mode(WIFI_AP)` initializes, sets the mode **and starts** the radio in one call. `WiFi.softAP()` applies the requested SSID and passphrase only afterwards. The AP therefore first goes on the air with the configuration the driver already had: one stored in NVS by earlier firmware, or the ESP-IDF default, which is an open network. No public Arduino call can configure the AP before the radio starts.

ESP-IDF documents the order `esp_wifi_init` -> `esp_wifi_set_mode` -> `esp_wifi_set_config` -> `esp_wifi_start`. In it, `set_config` is accepted once the interface is enabled by `set_mode`, and only `esp_wifi_start` starts the AP ("create soft-AP control block and start soft-AP", `esp_wifi.h`). This module uses that order for both modes and does **not** use the Arduino `WiFi` object at all, so the two lifecycles are never mixed.

## Public API

```cpp
WiFiManager();                                              // no hardware access
~WiFiManager();                                             // stop radio, release owned resources (or fail-stop)
WiFiError beginStation(const char* ssid, const char* passphrase);
WiFiError beginAccessPoint(const char* ssid, const char* passphrase);
void update(uint32_t nowMs);                                // every loop
WiFiError end();
bool isConnected() const;                                   // state == StationConnected
bool isAccessPointActive() const;                           // state == AccessPointActive
WiFiStatus status() const;
```

Not copyable (copy constructor and copy assignment deleted). Call everything from **one task** (the main loop).

```cpp
WiFiManager wifi;

void setup() {
  // credentials come from the caller at runtime (never from source code)
  if (wifi.beginStation(ssid, passphrase) != WiFiError::None) { /* see status().lastError */ }
}

void loop() {
  wifi.update(millis());
  if (wifi.isConnected()) { /* later modules may use the network */ }
}
```

**API changes in this revision** (no other code uses this module yet):
- Errors `AccessPointStartTimeout` and `AccessPointStopped` added.
- `WiFiStatus.resourcesHeld` added.
- Constant `kApStartTimeoutMs` added.
- `lastError` can now also be set by `update()`, for those two AP failures.

## States, modes and errors

| State | Meaning |
|---|---|
| `Stopped` | Nothing started, or after a successful `end()`: radio stopped and driver de-initialized (netifs and handlers may still be held, see `resourcesHeld`) |
| `StationConnecting` | Station started, connection requested; not (or no longer) connected |
| `StationConnected` | See the exact definition below |
| `AccessPointStarting` | AP configured and `esp_wifi_start()` succeeded; this session's `WIFI_EVENT_AP_START` has not been observed yet |
| `AccessPointActive` | This session's `WIFI_EVENT_AP_START` observed and no `AP_STOP` since |
| `Failed` | A start, the AP, or a shutdown failed; see `lastError`, `lastDriverError` and `mode` |

| Mode | Meaning |
|---|---|
| `Off` | The radio is not running. After `ShutdownFailed` with mode `Off`, the radio was stopped but the driver could not be de-initialized |
| `Station` / `AccessPoint` | In the corresponding states |
| `Unknown` | `esp_wifi_stop()` failed: the radio **may still be on**. Only with state `Failed`; `end()` or a new start retries |

| Error | Cause (`lastDriverError` holds the `esp_err_t` where one exists) |
|---|---|
| `InvalidSsid` | null, empty, or more than 32 bytes |
| `InvalidPassphrase` | null; wrong length; a character outside printable ASCII; empty for an access point |
| `DriverInUse` | another `WiFiManager` holds the Wi-Fi resources; a destroyed manager left resources it could not release (blocked until reboot); the Wi-Fi driver was initialized by other code; or a default Wi-Fi netif (`WIFI_STA_DEF` / `WIFI_AP_DEF`) exists that this object did not create |
| `ResourceInitFailed` | `esp_netif_init`, `esp_event_loop_create_default`, event handler registration, or netif creation / attachment / default handlers failed |
| `RadioStartFailed` | `esp_wifi_init`, `esp_wifi_set_storage`, `esp_wifi_set_mode` or `esp_wifi_start` failed |
| `ConfigRejected` | `esp_wifi_set_config` rejected the configuration (the radio had not been started) |
| `StationStartFailed` | `esp_wifi_connect` rejected the first connect request |
| `AccessPointStartTimeout` | set by `update()`: no AP start event within `kApStartTimeoutMs` (5000 ms) of the first `update()` after `beginAccessPoint()`; the radio is shut down |
| `AccessPointStopped` | set by `update()`: the AP stopped without `end()` (after it had started); the radio is shut down |
| `ShutdownFailed` | `esp_wifi_stop` or `esp_wifi_deinit` failed |

**`lastError`** holds the result of the most recent `beginStation` / `beginAccessPoint` / `end` call, or the AP failure that `update()` detected after it. It is kept until the next of those. Invalid input changes `lastError` and nothing else. `status()` never changes it.

**`lastDriverError`** is set by the failing driver step and kept through the clean-up. If the failure itself has no `esp_err_t` (the AP failures, `DriverInUse`), a failed clean-up shutdown's code is recorded instead. It is reset to 0 by a successful start or `end()`, and validation errors do not change it.

## Lifecycle

| Call | Result |
|---|---|
| `beginStation()` / `beginAccessPoint()` with invalid input | Returns the error (recorded as `lastError`). **Nothing else changes**: the radio is not touched, a running mode keeps running. |
| valid input | Always replaces the current operation. Shared resources are acquired, the radio is stopped and the driver de-initialized, and retry state is cleared. Then the netif is ensured, the driver initialized, the configuration applied and the radio started (station: also `esp_wifi_connect`). The call returns without waiting for a connection or the AP start event. |
| any start step fails | The radio is stopped and the driver de-initialized again (attempted). State `Failed`, mode `Off`, or `Unknown` if the radio could not be stopped. The original error is returned. |
| AP start timeout / AP stopped (in `update()`) | Same clean-up as a failed start; state `Failed`, `lastError` `AccessPointStartTimeout` / `AccessPointStopped`. `isAccessPointActive()` is false from then on. |
| `end()` in `Stopped` | `None`; nothing is touched. Repeated calls are safe. |
| `end()` otherwise | Retry state cleared, `esp_wifi_stop` and `esp_wifi_deinit`: `Stopped` / `Off` / `None`, or `Failed` / `ShutdownFailed` with the mode as above. The flags keep exactly what remains, so the next `end()` or start retries only that. Netifs and event handlers stay owned. |
| destructor | See "Destruction and fail-stop" |

A repeated start with the same arguments drops the current connection or AP and starts again. Every start re-initializes the driver, so each start begins from a known driver state.

## Resource ownership

| Resource | Owner | Treatment |
|---|---|---|
| TCP/IP stack (`esp_netif_init`) | shared: the Arduino core also calls it (`esp32-hal-time.c`, `configTime`) | called before use; never de-initialized (ESP-IDF does not support it) |
| Default event loop | shared | `esp_event_loop_create_default()`; `ESP_ERR_INVALID_STATE` (already exists) accepted; never deleted |
| Event handler registrations (`WIFI_EVENT`, `IP_EVENT`) | this object | registered as a pair on the first start (see below), unregistered in the destructor |
| Station / AP netifs (`WIFI_STA_DEF`, `WIFI_AP_DEF`) | this object | created on first use of the mode; kept while the object lives; destroyed in the destructor, only after the driver was de-initialized |
| Wi-Fi driver (`esp_wifi_init`/`deinit`) and radio (`start`/`stop`) | this object | per start; released by every shutdown |

`status().resourcesHeld` is true while this object holds any owned resource. A second `WiFiManager` gets `DriverInUse` until the first has released everything (normally: until it is destroyed).

**Handler registration is transactional.**
- Ownership is claimed before the first handler is registered.
- If the IP handler fails to register, the Wi-Fi handler registered in the same call is unregistered again, and ownership is given up only if the object then owns nothing.
- If that unregistration also fails, the handle and ownership are kept (`resourcesHeld` true) and the original error is reported. No callback is ever registered while no manager owns it, so a second manager can never register a duplicate that would count every event twice.
- A later start by the same object registers only what is missing.

**Netif creation and its failure clean-up.** The steps are those of `esp_netif_create_default_wifi_sta/ap()`, which abort on failure, but with error returns: `esp_netif_new`, `esp_netif_attach_wifi_station/ap`, then `esp_wifi_set_default_wifi_*_handlers`.

The bundled library was read with `nm` / `objdump`; there is no C source on disk. It shows:
- `esp_netif_attach_wifi` first stores the netif in wifi_default's internal table `s_wifi_netifs[if]`, then creates the driver glue (`esp_wifi_create_if_driver`), then calls `esp_netif_attach`.
- `esp_netif_attach` stores the glue in the netif before its post-attach step.
- `esp_netif_destroy_default_wifi()` calls `esp_wifi_clear_default_wifi_driver_and_handlers()`, then `esp_netif_destroy()`. The clear step:
  - clears the matching table entry;
  - unregisters the default handlers when no Wi-Fi netif is left;
  - resets the driver config;
  - destroys the glue, which unregisters the receive callback, clears its own table and frees it; `NULL` is accepted.

So every failure after `esp_netif_new()` is undone with `esp_netif_destroy_default_wifi()`. This leaves no stale internal pointer for the default Wi-Fi handlers. (`esp_netif_destroy()` alone would leave the table entry dangling.)

**Integration rule:** no other code may initialize the Wi-Fi driver or use the Arduino `WiFi` object's lifecycle (`WiFi.mode`, `WiFi.begin`, `WiFi.softAP`, ...). If such code runs first, its driver or netifs are detected and the start is refused with `DriverInUse`. If it runs *after* this module, it is **not** detected. Later modules (9, 12) must use the network through lwIP sockets or ESP-IDF components on top of this manager.

### Destruction and fail-stop

The destructor releases in order: stop the radio, de-initialize the driver, destroy the netifs, unregister the handlers, give up ownership. The first failure stops the sequence:

| Situation | Released | Kept |
|---|---|---|
| radio may still be running (`esp_wifi_stop` failed) | nothing | driver, netifs, handlers |
| radio stopped, driver still initialized (`esp_wifi_deinit` failed) | radio | driver, netifs, handlers (the driver's glue may still refer to the netifs) |
| driver de-initialized, a handler could not be unregistered | radio, driver, netifs, the other handler | that handler |
| everything released | all owned resources; ownership given up | shared TCP/IP stack and default event loop (never torn down) |

An instance that owns nothing has nothing to release. That covers one never started, and one whose start was refused with `DriverInUse`: such an instance does not stop any radio, reset the shared event record or change ownership, so it cannot disturb the manager that does own Wi-Fi.

In every case except the last, the destructor cannot report the failure. So it sets a global **fail-stop** flag and clears the owner pointer, so nothing points at the destroyed object. From then on every `WiFiManager` gets `DriverInUse` until reboot: a new manager must not start against a driver that may still run, or register duplicate handlers.

What remains is safe to leave. The event callback uses only file-scope state, never the destroyed object, and the netifs are not freed while the driver may use them. This is a deliberate fail-stop limitation.

## Station mode

**Configuration.** SSID, passphrase, all-channel scan, strongest AP first, PMF capable (not required). The authentication threshold is set explicitly: `WIFI_AUTH_WPA2_PSK` with a passphrase, `WIFI_AUTH_OPEN` only for an empty one. WPA3-SAE networks are joined only through WPA2/WPA3 transition mode; this is not verified.

**What `StationConnected` means.** All of the following hold, checked by `update()`:
1. For the current session, the driver's events have reported `WIFI_EVENT_STA_CONNECTED` and then `IP_EVENT_STA_GOT_IP`, with no `STA_DISCONNECTED`, `STA_STOP` or `STA_LOST_IP` since.
2. `esp_wifi_sta_get_ap_info()` succeeds now (the driver itself confirms the association).
3. `esp_netif_get_ip_info()` reports a non-zero IPv4 address for the station netif now.

(1) catches a disconnect immediately. The netif address can survive a disconnect until the IP-lost timer runs, so (3) alone is not enough. (2) and (3) protect against event flags that are stale or still in flight. `isConnected()` and `status().stationConnected` show the result of the last `update()`.

**Retry policy** (`update(nowMs)`):
- An *attempt* is one `esp_wifi_connect()`. It ends when a `STA_DISCONNECTED` event arrives after it began (failure, or loss of an established connection), or when it succeeds.
- No new attempt while one is open. When none is open and at least `kRetryIntervalMs` (5000 ms) has passed since the last attempt started, one new attempt is made.
- An attempt still open after `kAttemptTimeoutMs` (20000 ms) is abandoned with `esp_wifi_disconnect()`, for example when associated but no DHCP lease arrives. The next attempt follows a full interval later.
- A lost connection is retried at once if the last attempt is at least 5 s old, otherwise when the interval completes; a flapping link cannot cause a rapid loop.
- The time and the disconnect-count baseline are taken before each `esp_wifi_connect()`. A rejected request increments `retryStartFailures` and also waits a full interval. Time comparisons use `uint32_t(nowMs - lastAttemptMs)`, which survives the `millis()` wrap. The counters saturate and are reset by every start and `end()`.
- ESP-IDF does not reconnect by itself, and this module does not set `failure_retry_cnt`, so all reconnection is this policy.
- No backoff, no give-up limit: a wrong passphrase or absent network retries every 5 s or so until `end()` or a new start. The cause is in `lastDisconnectReason` (`wifi_err_reason_t`, e.g. 201 no AP found, 202 auth fail, 15 4-way handshake timeout).
- Reconnection is neither instantaneous nor guaranteed.
- A station stop the manager did not request (not expected from ESP-IDF) is not handled as a separate failure. The station then stays `StationConnecting`, and its connect requests show up in `retryStartFailures`.

## Access point mode

**Configuration**, applied with `esp_wifi_set_config(WIFI_IF_AP, ...)` after `esp_wifi_set_mode(WIFI_MODE_AP)` and **before** `esp_wifi_start()`:
- the caller's SSID with an explicit `ssid_len`;
- the passphrase;
- `authmode = WIFI_AUTH_WPA2_PSK`, `pairwise_cipher = CCMP`;
- channel `kApChannel` (1), at most `kApMaxClients` (4) clients, visible SSID, beacon interval 100 TU, FTM responder off.

If the driver rejects the configuration (`ConfigRejected`), `esp_wifi_start()` is never called.

**No open or default AP.**
- The passphrase must be 8-63 printable ASCII characters, so an open AP is never requested.
- The driver is initialized with `nvs_enable = 0`, so it does not load an AP configuration stored by earlier firmware.
- The radio starts only after the requested configuration was accepted.
- Shutdown never writes an empty (open) AP configuration.

**State machine** (`update()`, never waiting):
- `AccessPointStarting`: becomes `AccessPointActive` when this session's `AP_START` has arrived. Without one within `kApStartTimeoutMs` (5000 ms, timed from the first `update()` after `beginAccessPoint()`), the radio is shut down: `Failed`, `AccessPointStartTimeout`.
- `AccessPointActive`: an `AP_STOP` of this session (not requested through `end()` or a new start) shuts the radio down: `Failed`, `AccessPointStopped`. The same applies if the AP started and stopped between two `update()` calls. It never returns to `AccessPointStarting`.

**Address and Internet.** IPv4 is the AP netif's address from the default AP netif configuration (normally `192.168.4.1`, with the default DHCP server). It is reported only while `AccessPointActive` and non-zero. An active AP only means devices can join the local network. **It does not give the device or its clients Internet access.**

## Credentials and persistence

- Validation happens before anything touches the radio; nothing is truncated:
  - SSID: 1-32 bytes. It is read with a bounded loop: at most 33 bytes, so a string must be readable up to its terminator or 33 bytes.
  - Passphrase: `""` (open network, station only) or 8-63 printable ASCII characters. At most 64 bytes are read.
- Not supported: 64-hex-digit raw PSKs, Enterprise (802.1X), WEP, WPA(1)-only networks, WPA3-only AP, hidden networks, BSSID/channel selection, multiple saved networks, combined station + AP.
- **This object retains no credentials.** They are copied into a stack `wifi_config_t` that is wiped (volatile writes) right after `esp_wifi_set_config()`. The caller may wipe its own buffers after the call.
- The **driver** holds its own RAM copy while initialized. Shutdown overwrites the station configuration after stopping the radio (best effort), then de-initializes the driver. Whether freed driver memory is cleared is unknown (binary library). The AP configuration is not overwritten, because an empty AP configuration is an open one.
- **Persistence:** the driver is initialized with `nvs_enable = 0` (`wifi_init_config_t`) and `esp_wifi_set_storage(WIFI_STORAGE_RAM)`, the two documented ESP-IDF controls. Per their contract, configurations are neither loaded from nor saved to NVS. The driver is a binary library, so this rests on the API contract, not on inspected code.
- Wi-Fi configurations saved in NVS by earlier firmware (for example the old project) are no longer read, but they are **not erased**. Erasing them would touch unrelated persistent storage and is a separate, deliberate maintenance step.
- Nothing is logged, put into `WiFiStatus` or written to files by this module. `lastDisconnectReason` and `lastDriverError` contain no credentials.

## Status

`status()` only reads (event record under the spinlock, `esp_netif_get_ip_info`, `esp_wifi_sta_get_ap_info`); it never starts, retries or changes a mode. Every field is set on every call.

| Field | Meaning |
|---|---|
| `state`, `mode`, `lastError`, `lastDriverError` | as above |
| `stationConnected` / `accessPointActive` | `state == StationConnected` / `state == AccessPointActive` (as of the last `update()`) |
| `resourcesHeld` | this object holds any owned resource (driver, radio, netif, handler); stays true after `end()` until destruction |
| `ipv4` | station netif address while `StationConnected`, AP netif address while `AccessPointActive`, read at the call; `""` otherwise, when the address is 0.0.0.0, or when the query fails. Fixed `char[16]` (`esp_ip4addr_ntoa`) |
| `rssiDbm` | from `esp_wifi_sta_get_ap_info()` while `StationConnected`; 0 otherwise or if the query fails |
| `lastDisconnectReason` | in mode `Station`: the reason of the current session's last disconnect; 0 otherwise |
| `reconnectAttempts`, `retryStartFailures` | see the retry policy |

All mode-specific values come from the current session. The event record's session flags are reset before each `esp_wifi_start()` and after each shutdown, and address and RSSI are read only in the matching state, so values from an earlier connection or mode cannot appear.

## Concurrency and event correlation

- ESP-IDF calls `onNetworkEvent()` in the system event task. It only updates a small file-scope record under a `portMUX` spinlock: no allocation, no driver calls, no blocking. `update()` and `status()` copy the record under the same lock.
- The record is file-scope rather than a member, so a late callback never touches a destroyed object.
- The ownership pointer and the fail-stop flag are touched only by the public methods, which must run in one task, so they need no lock. The public methods are not synchronized against each other.
- **Ownership rule for the shared record.** Only the owning manager changes the event record:
  - `resetLink()` runs only at the start of its own session (in `startDriver()`) and after its own stop/de-init (in `shutdownRadio()`);
  - `shutdownRadio()` returns at once, touching nothing, when the object has no radio or driver;
  - consequently `failStart()` after `DriverInUse`, and the destructor of an instance that owns nothing, change only that instance's own state.

**Session correlation.** ESP-IDF events carry **no session identifier**, so this module does not pretend they do. It relies on two documented properties:
- the default event loop delivers events in posting order;
- `esp_wifi_stop()` of a started driver posts one `STA_STOP` or `AP_STOP`.

Before stopping a driver whose start returned `ESP_OK`, the manager **reserves** one pending STOP (`reserveStopEvent()`). The check "has this session's STOP already arrived?" and the increment happen under one spinlock section, so the event task cannot slip in between. The reservation is made before the call, because the event task may deliver the STOP before `esp_wifi_stop()` returns.

If the stop fails, or returns `ESP_ERR_WIFI_NOT_INIT` (no driver, so no STOP can follow; the radio is then treated as already stopped), `cancelStopReservation()` withdraws **only this operation's** reservation, and only if it is still outstanding. Stops are consumed oldest first, and the newest reservation (this one) is consumed exactly when the count reaches zero; a flag records whether it still is. So a failed stop never removes an older session's reservation, and a reservation that a STOP already consumed is not withdrawn twice.

While `pendingStops` is non-zero, every queued event belongs to an earlier session:
- `STA_START` and `AP_START` are ignored;
- the next STOP decrements the counter instead of counting as a stop of the current session.

`CONNECTED`, `DISCONNECTED` and `GOT_IP` count only after this session's `STA_START`. So a delayed `STA_START`, `STA_CONNECTED`, `STA_DISCONNECTED` or `AP_START` from a previous session cannot open the new session, and a delayed `AP_STOP` cannot be mistaken for the new AP stopping.

**Residual race** (documented, not removed):
- The scheme depends on ESP-IDF posting exactly one STOP per successful stop of a started driver. That is not verified on the binary.
- The one known source of a false reservation, a failed stop, is withdrawn as described above.
- If no STOP were posted after a successful stop, the next session's START would be ignored. The station would then never report connected, and the AP would fail with `AccessPointStartTimeout`, for every later session until reboot. This is a fail-safe direction: never a false "connected" or "active".
- If an extra STOP were posted, it is delivered before the next session's START (posting order), where it finds no session flag set to clear.
- For the station, the synchronous checks in `StationConnected` remain the final guard. For the AP, no public synchronous "AP started" query exists in this API, so `AccessPointActive` relies on the event record.

## Non-blocking design

The module never waits: no `delay()`, no polling loop, no retry on every call. The ESP-IDF calls take their own execution time, notably driver init/de-init on every start, `end()` and the AP failure clean-up inside `update()`; that time is not measured.

## Remaining uncertainties (source level; nothing verified on hardware)

1. `esp_event_loop_create_default()` returning `ESP_ERR_INVALID_STATE` when the loop exists is ESP-IDF's documented behaviour (programming guide), but it is not listed in this header's comment. Any other error is treated as failure.
2. Calling `esp_wifi_connect()` directly after `esp_wifi_start()` returns, rather than from the `STA_START` handler, is what the Arduino framework itself does (`WiFi.mode()` then `WiFi.begin()`). ESP-IDF examples use the handler.
3. The event-correlation assumption above (one STOP per stop of a started driver). If `esp_wifi_start()` returned an error but still posted a START, a later STOP is not counted as pending. It is then delivered before the next START and only clears flags that are already clear.
4. An abandoned station attempt's own disconnect event, if delivered more than 5 s late, would end the following attempt early. That only costs one retry interval.
5. `WIFI_INIT_CONFIG_DEFAULT()` uses designated initializers. The framework compiles the same macro in C++ (`WiFiGeneric.cpp`). Compiled on 2026-10-27 in a scratch build (WiFiManager is not part of the firmware): no warning with `-Wall -Wextra`. The driver buffer settings are the sdkconfig defaults, not the Arduino `WiFi` library's adjusted ones; their memory use is not measured.
6. The netif clean-up analysis comes from the bundled library's symbols and disassembly, not from C source. `esp_wifi_set_default_wifi_*_handlers()` failing part-way may leave some default handlers registered until no Wi-Fi netif is left.
7. A late-starting Arduino `WiFi` user is not detected (see Integration rule).
8. 5 s retry, 20 s attempt timeout and 5 s AP start timeout are untuned starting values.
9. The XIAO's antenna and RF behaviour are untested.

Pending: compilation for the ESP32-S3; on-board checks (join a test network, wrong passphrase, router off/on, IPv4 and RSSI, AP join with the passphrase, AP never visible as open, AP start timeout path, mode switching, repeated starts, `end()`); integration with `CommunicationManager`.

## Changes in 1.1.0-dev (2026-10-30)

- **Part of the firmware now**: NetworkSupervisor (Module 18) drives it.
- New state `StationIdle`: station started without a connection request, used for scanning.
- `startScan()` / `scanState()` / `takeScanResults()`: non-blocking all-channel active scan (60–150 ms per channel), results strongest first (at most 16), `kScanTimeoutMs` 10 s. From `Stopped`/`Failed` the station is started idle first; a connection attempt in progress is abandoned first; a connected station keeps its connection while scanning. Refused in AP mode.
- `WiFiStatus` adds `ssid` (never a passphrase), `connectedSinceMs`, `gatewayIpv4`, `channel`; `state()` accessor.
- Compiled into the firmware with 0 warnings; still **not run on the board**.
