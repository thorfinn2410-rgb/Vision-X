# NetworkPolicy (Module 17)

Pure decision logic for the multi-network Wi-Fi: which saved network to join, when to scan, when to give up and when (rarely) to switch. NetworkSupervisor feeds it the link state, scan results and link quality and executes the one action `update()` returns: `StartScan`, `Connect(slot)` or `Stop`.

Host-tested: `test_network_policy` 12/12 (2026-10-30). No radio access, no heap, no Serial output.

## Ranking (`rank()`)

Only saved networks that are visible, at least -88 dBm, and whose security matches what was saved (a saved secured network is never joined as an open one, and the reverse) are candidates. Score = RSSI + 100, +100 for a phone hotspot in PhonePriority mode, +10 for the most recently successful network, + up to 10 for past successes, −15 per recent failure (max 3), − half the gateway loss percentage, −5 / −10 for latency over 150 / 400 ms. Manual mode lists only the selected network.

## Behaviour

| Situation | Result |
|---|---|
| No saved network | radio off; scans only when the user asks (provisioning) |
| Saved networks, not connected | scan, then try candidates best first (20 s each), then back off 5, 15, 30, 60, 120, 300 s |
| Connected, link drops | WiFiManager retries the same network; after 20 s without it, scan again |
| Connected, link good | never scans on its own |
| Connected, link poor (< -78 dBm or ≥ 30 % loss) | background scan at most every 120 s after 60 s connected; switch only for +15 score **and** +8 dB |
| PhonePriority, not on the phone | background scan; switch to a phone hotspot of at least -80 dBm |
| Manual, not on the chosen network | background scan; switch when it is visible |
| Mode change, network added/removed, user scan | re-plan at once (still ≥ 10 s between scans) |

Throughput is not measured (it would cost hotspot data). The thresholds are software starting values, not measured on this device.

## Changes in 1.2.0-dev (2026-10-30)

- **Smoothed quality:** gateway latency and loss are averaged per network; each new probe counts 1/4.
- **Switch cooldown:** no second automatic switch for 10 min (`kSwitchCooldownMs`). Mode changes by the user are not delayed.
- **Scan backoff:** the background evaluation interval doubles from 2 to 30 min when a scan finds nothing better.
- **Failure decay:** join failures are forgotten after 30 min.
- **`restart()`:** used after website setup.
- **What "best" means:** signal, history and gateway quality. Throughput is **not** measured, so nothing here claims the fastest network.
- **Tests:** `test_network_policy` 16/16 (4 new).
