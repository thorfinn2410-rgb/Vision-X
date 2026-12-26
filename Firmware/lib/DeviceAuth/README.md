# DeviceAuth (Module 23)

The API pairing code and the check of presented codes.

- **Token:** 24 characters from `23456789ABCDEFGHJKLMNPQRSTUVWXYZ`, which is 120 bits from the hardware RNG (`EspRandomSource`, `esp_fill_random`). It is created by `HttpApi::begin()` the first time the server starts. At that point Wi-Fi is on, so the RNG is a true random source.
- **Storage:** NVS namespace `vx_auth`, key `token` (`PreferencesTokenStorage`). It is not encrypted (see the security note in the project README).
- **Format:** shown as `XXXX-XXXX-XXXX-XXXX-XXXX-XXXX`. Checks ignore case, dashes and spaces.
- **Check:** constant-time over the full length. Each client IP gets 5 free wrong attempts. After that it is locked out for 30 s, doubling up to 10 min. Locked-out clients' codes are not compared. A correct code clears the client's record. The table holds 8 clients and replaces the one seen least recently.
- **Rotation:** `createToken()`, then `persist()`, then `apply()`. The new code is saved before it replaces the old one, so a failed NVS write keeps the old code valid.
- **Thread safety:** pure C++11 and not thread-safe by itself. HttpApi holds a spinlock around every RAM operation and never holds it during NVS writes.
- **Exposure:** the code never appears in a URL, a log line or an error response. It is shown on the OLED when asked with `POST /api/pair/show` (1.5.0, below) and on the USB console with the explicit command `auth show` (a touch hold records video; it does not show the code).

Host-tested: `test_device_auth` 7/7 (2026-10-30).

## Changes in 1.3.0-dev, final audit (2026-11-02)

- A lockout is stored as its start and length and checked as elapsed time (`now - start < length`, unsigned). The absolute deadline it replaces was compared with a signed difference and read as "not reached" again 2^31 ms (about 24.8 days) after it passed, locking the client out again for up to that long, even with the right code. Bluetooth always uses one client id, so one old lockout would have blocked BLE pairing. An expired lockout is cleared at the next check. Regression test: `test_expired_lockout_survives_millis_wraparound`.

## Showing the code on the glasses (1.5.0)

`POST /api/pair/show` (HttpApi, public) makes the glasses draw the pairing code on the OLED for 60 s; the companion then asks the wearer to type it in. The HTTP reply carries only `{"shownForMs":60000}`, never the code. Limits: 409 while recording, 503 `NotPaired` while no code exists, 429 with `Retry-After` if asked again within 15 s. Anyone on the network can make the code appear, but only someone who can see the glasses' display can read it; brute force is still limited by the lockout above. `auth show` on the USB console remains the fallback.
