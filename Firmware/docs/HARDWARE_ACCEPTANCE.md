# VisionX V1 hardware acceptance checklist (consolidated)

Firmware 1.5.0 (protocol v2) with the Mac Companion. **Status: not run.**

So far every V1 behaviour has passed host tests, builds and simulated end-to-end runs
only (see `TEST_EVIDENCE.md`). This checklist is how it becomes hardware-verified.

- It is one session, in this order. The order puts the critical path first: double tap
  → photo → microSD → automatic Mac sync → AI request → real AI answer → OLED summary →
  full answer → encoder paging.
- Each step names where its detailed instructions and expected observations are:
  - **HW-n:** `docs/HARDWARE.md`, section "Hardware acceptance checks" (firmware repo);
  - **C-n:** `docs/HARDWARE_ACCEPTANCE_COMPANION.md` (Companion repo);
  - **Script:** `node scripts/hw-acceptance.mjs` (Companion repo). It is read-only:
    it sends only GET requests and listens to events.

Record PASS / FAIL / SKIPPED, the time, and anything unexpected in the results table
at the end. Stop at the first unexpected result in Part A.

## Safety rules for the whole session

- **Only you flash.** Follow `docs/BUILD_AND_FLASH.md` section 6. The normal upload
  writes the bootloader, partition table, boot selector and app. It keeps NVS, so
  saved Wi-Fi networks and the pairing code survive.
- **Never during this session:**
  - erase flash, reset NVS or run `auth new`;
  - run any `espefuse` write command;
  - format the microSD card;
  - change pins, `kTouchPolarity` or `kTouchOutputMode` without a recorded measurement.
- **Back up before flashing.** The pre-V1 images are in `~/Documents/VisionX-builds/`
  (`pre-v1-final-3218ce0*`). The rollback command is in `BUILD_AND_FLASH.md`.
- **External modules use 3V3, never 5 V.** If the OLED gets hot, unplug it and check
  its wiring before going on (`HARDWARE.md`, "Power notes").
- **Keep the pairing code out of shell history and logs.** Enter it with `read -rs T`
  (no echo), then use `$T` in the `curl` commands of `HARDWARE.md`. The acceptance
  script asks for it without echo, or reads `VISIONX_CODE`.
- **Check C-5 is billed.** It sends real photos to Google Gemini with your own key.
  Run it only when you decide to. Every other check works without a Gemini key.

## Preparation

1. Build and host-test the firmware (`BUILD_AND_FLASH.md` sections 2–5). Save the
   current images as described there, then flash (section 6). Keep the USB console
   open: `pio device monitor`.
2. The microSD card is FAT32 and holds at least 3 photos and 1 video (older files are
   fine; they list with `crc32: null`).
3. Start the Companion: `npm run build && npm start`, then open http://localhost:8000
   (`docs/START.md` in the Companion repo).

## Part A: bring-up (stop at the first failure)

| # | Check | Where | Pass when |
|---|---|---|---|
| A1 | Boot | HW-1 | No panic, watchdog or brownout. Camera Ready, display Ready at 0x3C/0x3D, storage Ok. Record the OLED address |
| A2 | **TTP223 polarity and output mode, by meter on GPIO4** | HW-5 | The module is active-high and momentary. **If not, stop:** touch behaviour depends on it. Report the measurement before changing anything |
| A3 | Wi-Fi | HW-2 | `Wi-Fi connected …`, OLED shows SSID and IP, `network.wifi.connected` true |
| A4 | mDNS | HW-3 | `visionx.local` resolves. `_visionx._tcp` TXT `id` = `/api/info` `deviceId`, `api=2`, `fw=1.5.0` |
| A5 | Read-only protocol check | Script (automatic part) | All automatic checks pass. Covers info and status, features, 7-page window, listing with `after=`, newest photo and video downloaded with size, CRC-32 and structure checked, and a Range request. Keep the report |

## Part B: the critical path

| # | Check | Where | Pass when |
|---|---|---|---|
| B1 | Pairing code on the OLED | HW-4, C-1 | **Show code on glasses** lights the code for 60 s. It is never in the response or the log. 429 within 15 s. Pairing from the website succeeds and survives a browser restart |
| B2 | Double tap → photo | HW-6 (×20) | 20 taps give 20 photos. OLED `Photo saved`. `CAPTURE_COMPLETE` from touch with a crc32. Touch overflow and drop counters stay 0 |
| B3 | Automatic Mac sync | C-2 steps 1–3 | The new photo is synced and verified (`CRC-32 ok` in the log) within 10 s on home Wi-Fi. Record the time |
| B4 | Integrity | C-3, HW-14 | Viewer CRC-32 = listed crc32 = zlib CRC of the downloaded file. Overview shows Damaged 0, Failed 0 |
| B5 | AI request from the encoder (**billed, your consent**) | HW-12, C-5 | Long press shows `AI request sent`, and one job goes queued → … → done. Record the total time. A second press while the job runs shows `Already analysing` and creates no second job |
| B6 | Summary first, then the full answer | C-6 | `Summary` page(s), then `Full answer`. The text matches AI History |
| B7 | Encoder paging to the last page | HW-11, C-7 | Clockwise = later pages. The next window arrives within about 1 s past page 7. The last page matches the end of the answer. Turning back returns to page 1 |
| B8 | Send to glasses again | C-8 | The answer shows again from `Summary`, with no new Gemini request |

## Part C: the remaining gestures and recording

| # | Check | Where | Pass when |
|---|---|---|---|
| C1 | Single tap | HW-7 | Log `single tap (no action in V1)`; nothing else happens |
| C2 | Triple tap | HW-8 | Log `triple tap (no action in V1)`; no photo |
| C3 | 4+ taps | HW-9, C-2 step 5 | No photo, no OLED change, nothing new in the Media Library |
| C4 | 1 s hold: start and stop recording | HW-10, C-2 step 4 | Start, `REC` screen, stop, `Video saved`, `VIDEO_COMPLETE` with crcOffset 224. The video syncs and plays. Record the time to synced. Also: stops by itself at 30 s; a double tap while recording is refused |
| C5 | Guided script steps | Script `--guided` | Each guided gesture's expected event is seen (or not seen) within the timeout. OLED questions answered y |

## Part D: media metadata, time and transfer

| # | Check | Where | Pass when |
|---|---|---|---|
| D1 | Card ID and media index | HW-13 | `cardId` is 16 hex and the same in info and status. `metadataReady` true. `MEDIA.IDX` has one line per new file. Same ID after a reboot; a different ID on another card |
| D2 | Range and resume | HW-15 | 206 with the right `Content-Range`. 416 `bytes */size` past the end. A resumed download's CRC matches |
| D3 | Network time | HW-16 | `capturedAt` null before Wi-Fi. Valid within about 1 min with internet, within a few seconds of the Mac's clock |

## Part E: resilience and the rest

| # | Check | Where | Pass when |
|---|---|---|---|
| E1 | OLED unplug and replug | HW-17 | The device keeps working while the OLED is gone. `retryDelayMs` rises 1 s → 30 s. Replugging restores the same page, `recoveries` +1 |
| E2 | Companion restart during a sync | C-9 | The download resumes from the saved byte, verifies, and appears once. A job interrupted by the restart is marked failed (Interrupted) |
| E3 | Wrong glasses (needs a second pair; otherwise SKIPPED) | C-4 | "Wrong glasses" is shown. The code is never sent to them. The Companion reconnects to the right glasses by itself |
| E4 | Bluetooth LE | HW-19 | Passkey on the OLED, then info, auth and `DEVICE_CONNECTED`. `CAPTURE_COMPLETE` arrives over BLE while Wi-Fi stays up |
| E5 | Diagnostics after 1 h | HW-18 | Heap, PSRAM and the three stack values are not near 0. Loop stalls are explained. `errors.recent` is reviewed |
| E6 | No regressions | HW-20 | Fault entry and recovery, Wi-Fi reconnect, downloads behave as in 1.4.0 |

## Results

| # | Result | Time / value | Notes |
|---|---|---|---|
| A1 | | OLED address: | |
| A2 | | polarity: · mode: | |
| A3 | | | |
| A4 | | | |
| A5 | | report file: | |
| B1 | | | |
| B2 | | photos: /20 | |
| B3 | | sync time: s | |
| B4 | | | |
| B5 | | job time: s | |
| B6 | | | |
| B7 | | | |
| B8 | | | |
| C1 | | | |
| C2 | | | |
| C3 | | | |
| C4 | | video sync time: s | |
| C5 | | | |
| D1 | | cardId: | |
| D2 | | | |
| D3 | | | |
| E1 | | | |
| E2 | | | |
| E3 | | | |
| E4 | | | |
| E5 | | | |
| E6 | | | |

Date: ____ · Firmware: 1.5.0 (commit ____) · Companion commit: ____ · Tester: ____

## After the session

- Copy the results into `docs/TEST_LOG.md` (firmware) as a dated hardware entry.
- Mark the properties you measured as Verified in `docs/HARDWARE.md`, with the
  measurement as evidence. Do this especially for A2 (TTP223), the OLED address,
  encoder direction and the card.
- If the Gemini key should not stay: **Connection & AI Settings → AI provider → Remove
  key**.
- The Companion never deletes anything on the card. Remove test photos only if you
  want to, on the card itself.
