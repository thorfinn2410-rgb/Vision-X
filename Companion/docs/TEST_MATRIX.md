# Reliability test matrix (Companion)

This table maps each reliability scenario to the tests that cover it. Everything here runs against the **mock device** (`mock/mockDevice.js`) and the **fake Gemini API** (`scripts/fake-gemini.mjs`). No real glasses, Gemini API, Keychain or `.env` is involved: the guards in `test/setup.js` refuse them. The checks on the real glasses are in [HARDWARE_ACCEPTANCE_COMPANION.md](HARDWARE_ACCEPTANCE_COMPANION.md) and `scripts/hw-acceptance.mjs`.

Where each test lives:

- **Integration**: `npm test`, server project (`test/*.test.js`). A real gateway runs against the mock device on 127.0.0.1.
- **Unit (UI)**: `npm test`, web project (`src/**/*.test.tsx`).
- **E2E**: `npm run e2e`, which is `scripts/e2e-mock.mjs`. It drives the built website in Chromium and WebKit against the mock device. The "failures" checks run once, in Chromium.
- **Contract**: `test/contract.test.js`, which checks the generated `test/fixtures/contract/display_requests.json`.

| Scenario | Integration | Unit (UI) | E2E (what the user sees) |
|---|---|---|---|
| Photo journey | `sync.test.js`: "photo journey: capture → CAPTURE_COMPLETE → automatic sync → verified original under the v2 key…"; "AI journey: capture → sync → ANALYZE_MEDIA → job → Gemini → summary-first OLED windows…" | Media Library grid and viewer tests | "capture confirmed by device", "the gateway library holds the card's files", "library photo viewer with metadata", "run answer paged onto the OLED, summary first" |
| Video journey | `sync.test.js`: "pauses downloads while the glasses record and resumes afterwards"; `avi.test.js` "AVI parser"; `jobs.test.js` "media selection" (video frames) | Media Library video viewer | "video start/stop, VIDEO_COMPLETE event shown", "video frames from the gateway play", "run sends 3 photos + 8 labelled video frames" |
| Interrupted sync (the connection drops mid-download, then Range resume) | `sync.test.js`: "photo journey: … a cut transfer resumes after a reconnect, without duplicates"; "keeps the queue across a restart and resumes the transfer with Range"; `library.test.js` "serves files with Range…" | n/a | n/a (no visible state beyond the counters) |
| Gemini auth failure | `jobs.test.js`: "auth failure: "AI error: key rejected" with the requestId, the guard is cleared and the auth status says failed"; `ai.test.js` "key check: GET models/{model}…" | `sections.test.tsx`: "shows Gemini down and a rejected key as problems, each with one full stop" | **failures:** "a rejected key shows "Rejected" in the API key status row", "the API key row links to the AI settings", "the wearer sees "AI error: key rejected" on the OLED", "AI History shows why the glasses request failed" |
| Gemini down / 503 | `jobs.test.js`: "503 then success: one retry…"; "Gemini down (503 on the request and its retry): failed AiUnavailable, a short OLED note, the provider status says unavailable"; `ai.test.js` "retries once, only for 503/504 and a short Retry-After" | `sections.test.tsx`: "shows Gemini down and a rejected key as problems…" | n/a |
| Quota | `jobs.test.js`: "quota: no retry, "AI error: quota used up"" | n/a | n/a |
| Corrupt media: bad CRC | `sync.test.js`: "rejects a copy whose CRC-32 differs, retries it, and never overwrites a verified original" | n/a | n/a |
| Corrupt media: bad JPEG / AVI structure | `sync.test.js`: "a photo the card itself holds damaged (CRC ok, no JPEG end marker)…", "a video the card itself holds damaged (CRC ok, too few valid frames)…", "v1 (no CRC): a structure failure is retried…"; `avi.test.js`: "skips and counts invalid frames…", "rejects a finalized file that was cut short…"; `jobs.test.js` "skips damaged items…" | `sections.test.tsx`: "sorts oldest first, filters by kind and shows only damaged items on request", "explains a damaged file and that AI requests skip it" | **failures:** "a photo damaged on the card shows the "Damaged: JPEG cut short" badge", "the viewer explains the card's own file is damaged" |
| Duplicate ANALYZE_MEDIA | `jobs.test.js`: "a repeated ANALYZE_MEDIA is ignored; a new one while a job runs gets "Already analysing" with its requestId…"; `background.test.js`: "drops a duplicated event" | n/a | n/a |
| OLED delivery failure, then re-send | `jobs.test.js`: "OLED delivery failure: deliveryFailed keeps the full answer; re-send shows it with the requestId" | `sections.test.tsx` (AI History job detail with a deliveryFailed job) | **failures:** "an answer the OLED refused is listed as not shown, answer kept", "the job offers "Send to glasses again" with the answer kept", ""Send to glasses again" shows it once the OLED works again, summary first", "the job is then marked shown on the glasses"; also ""Send to glasses again" shows the answer again" (both engines) |
| Long answers paged to the last page | `sync.test.js`: "AI journey: … paging to the last page"; `units.test.js`: "many pages: paging works across the whole stream, to the last page", "windows: forward starts at the page…", "window size: displayWindowPages (v2) or 6, never above the 480-byte text limit" | OLED test preview pages | "device-font preview pages (firmware layout)". Contract: the `long-answer-*` cases in `display_requests.json` |
| Device reboot mid-job (new bootId) | `jobs.test.js`: "a reboot during a job (new bootId): the answer is still shown; requestIds from 1 again are new requests, not duplicates" | n/a | n/a |
| Wrong glasses at the remembered address | `sync.test.js`: "never sends the remembered code to other glasses at the same address", "a live session that finds other glasses after a reconnect stops sending the code" | `sections.test.tsx`: "shows the wrong-glasses state and leads to pairing" | **failures:** "other glasses at the address show "Wrong glasses" in the status rows", "the Pairing panel explains the wrong glasses", "the paired glasses back at the address reconnect by themselves" |
| Companion restart mid-sync | `sync.test.js`: "keeps the queue across a restart and resumes the transfer with Range", "IP changes, reconnects and gateway restarts create no duplicates"; `library.test.js`: "does not download again after a restart (no duplicates)"; `background.test.js`: "resumes after a gateway restart (e.g. login) from the stored credential" | n/a | "background: the reopened website is paired without asking for the code" |
| Companion restart mid-job | `jobs.test.js`: "a Companion restart during a job: the job is marked interrupted (never re-run) and the next long press works"; `background.test.js`: "marks jobs that were running when the gateway stopped as interrupted" | n/a | n/a |

## Contract tests

| Direction | Test |
|---|---|
| Companion to firmware: the exact `/api/display` bodies | `contract.test.js`: "the committed fixture equals the generator's current output", plus the check that a real glasses job's display request equals the fixture builders' output. `display_requests.json` is generated by `scripts/contract-fixtures.mjs` from `server/oled/text.js` and the job delivery builders in `server/ai/jobs.js`. |
| Firmware to Companion: device responses and events | The firmware's recorded files are in `test/fixtures/contract/device/` (66 fixtures + `MANIFEST.json`), copied with `node scripts/contract-sync.mjs --firmware ~/Documents/VisionX-ESP32`. `contract.test.js` "contract: device fixtures (firmware → Companion)" covers: the manifest and event names; `/api/info` through `parseInfo`; `/api/status` through the status snapshot; every error body; the mock's `/api/display` replies against the firmware's; and the real gateway against a server that answers only with the recorded files (pair/show 202, DEVICE_CONNECTED, status cache, listing with `before=`/`after=` and every v2 item field, CAPTURE_COMPLETE, VIDEO_STARTED/COMPLETE, ANALYZE_MEDIA dedupe key and requestId, DISPLAY_PAGE_REQUEST forward and back). `src/transport/ble/contract.test.ts` covers the recorded Bluetooth answers through `BLETransport`, and every HTTP error body through `errorFromResponse`. |
| Display reply `pages` (paged pages only, 0 for one screen) | `sections.test.tsx`: "counts a short text as one screen although the firmware reports pages 0 (PROTOCOL.md 6.6)"; `contract.test.js`: "the mock device answers POST /api/display exactly as the firmware recorded" |
| Hardware acceptance script | `hw-acceptance.test.js`: dry run against the mock checks that every check passes, only GET requests are made, and the code is in neither the output nor the report; a damaged photo fails; the source has no other method |

## What changed in Part 5

- **Gateway stop:** jobs still running when the gateway stops are now recorded as `failed` / `Interrupted`, the same as after a crash. Before, they were recorded as `cancelled`, which reads as if the user had cancelled them. Once stopped, the gateway sends no OLED note for them.
- **Mock device:**
  - The display window is 7 pages, as firmware 1.5.0 reports.
  - ANALYZE_MEDIA carries `bootId`.
  - A reboot restarts `requestId` at 1.
  - New `POST /__mock/control` endpoint (MOCK_CONTROL=1 only), which the e2e failure checks use. It can make the OLED fail, add a damaged photo, change the deviceId and drop the event sockets.
- **Status rows:** the Overview status rows no longer print a double full stop when an error detail already ends with one.
- **OLED test panel:** text replies and DISPLAY_UPDATE events are shown as screens = max(pages, 1). Before, a text that fits one screen read "0 pages". The mock device now counts `pages` the way the firmware does.
- **Shared structure check:** the library's JPEG/AVI structure check is exported (`checkFileStructure`) so that `scripts/hw-acceptance.mjs` uses the same code.
