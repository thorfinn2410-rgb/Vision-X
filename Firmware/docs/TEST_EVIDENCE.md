# VisionX V1 test evidence (2026-12-16)

All results here are from **software only**: host tests, compiler checks, builds and
simulated end-to-end runs on a Mac.
- **No hardware test has been run.** Nothing has been flashed to the board.
- **The real Google Gemini API was not used by any test.** All AI traffic went to a
  local fake Gemini server (`scripts/fake-gemini.mjs`). See "Real API" below for one
  disclosed exception during development.
- Hardware verification is `HARDWARE_ACCEPTANCE.md`.

Every number below was re-run by the reviewer, independently of the implementing agents.
The runs were on the final trees just before the Part 5 commits. Detailed per-module
history is in `docs/TEST_LOG.md` (firmware) and `docs/TEST_MATRIX.md` (Companion).

## Environment

| Item | Version |
|---|---|
| macOS | 26.6, Command Line Tools 26.6 |
| PlatformIO Core | 6.2.0; platform `espressif32@6.9.0`, Arduino-ESP32 2.0.17 (ESP-IDF 4.4), xtensa GCC 8.4.0 |
| Host compiler | Apple clang 21, `-std=c++11 -Wall -Wextra -Werror` |
| Node.js | v26.13.1 (the project requires ≥ 20.19) |
| Companion test tools | Vitest 5, Playwright 1.64 (Chromium and WebKit), TypeScript 7, Vite 8 |

**Host-build workaround.** The CLT 26.6 linker cannot read the MacOSX 27.0 SDK's `.tbd`
stubs ("unknown architecture arm64e.x1"; even an empty program fails). The native tests
therefore run with `SDKROOT=/Library/Developer/CommandLineTools/SDKs/MacOSX26.5.sdk`,
set on the test command only. No system file was changed.

## Firmware (`VisionX-ESP32`, branch `feature/v1-complete`)

| Check | Command | Result |
|---|---|---|
| Native host tests | `SDKROOT=… pio test -e native` | **282/282** in 20 suites |
| Compile-time configuration checks | `sh test/compile_fail/run.sh c++ <xtensa g++>` | **42/42** |
| Clean target build | `pio run -e xiao_esp32s3 -t clean && pio run -e xiao_esp32s3` | SUCCESS, **0 warnings**. RAM 40.1 % (131,524 B), flash 46.4 % (1,551,449 B of 3,342,336 B) |
| Partition table | `python3 -I tools/check_partitions.py` | all checks passed |
| Standalone single-file export | `python3 -I tools/make_single_file.py … kEventNames,noAction`, then a clean `pio run` | 86 files → 22,909 lines. SUCCESS, **0 warnings**. RAM 40.1 % (131,508 B), flash 46.3 % (1,548,549 B) |
| Contract fixtures | `test_contract` (part of the native run) | 66 device documents match byte for byte. All 14 Companion display requests produce the expected lines and pages. Drift is detected: one changed byte fails with file and offset, one changed expected line fails with case and line |

**Progression of the native test count by part:**

| Touch classifier | Part 1 | Part 2 | Part 5 |
|---|---|---|---|
| 227 | 253 | 272 | 282 |

(From `docs/TEST_LOG.md`.)

**Mutation testing of the touch classifier.** Seven hand-made mutations, run during the
touch-classifier work, were each caught by at least one test. One mutation (unsigned
elapsed time) first survived; a test for it was added.

## Companion (`VisionX_V1_Companion`, branch `feature/v1-complete`)

| Check | Command | Result |
|---|---|---|
| Type check | `npm run typecheck` | clean |
| Unit and integration tests | `npm test` (three consecutive runs) | **320/320** in 19 files, all three runs |
| Production build | `npm run build` | OK (JS 394 kB, 118 kB gzip) |
| Browser end-to-end | `npm run e2e` (two consecutive runs) | **167/167** checks, both runs. Chromium, WebKit and a browser-closed background scenario, against the mock glasses and the fake Gemini |
| Contract, firmware → Companion | `node scripts/contract-sync.mjs --firmware ../VisionX-ESP32 --check` | in sync (66 fixtures + MANIFEST) |
| Contract, Companion → firmware | `node scripts/contract-fixtures.mjs --check` | up to date. `display_requests.json` is byte-identical in both repos |
| Hardware script, dry run | `test/hw-acceptance.test.js` | every check passes against the mock. Only GET requests are made. The pairing code appears nowhere in the output or report |

**Progression of the unit test count by part:**

| Baseline (`release/v1`) | Part 2 | Part 3 | Part 4 | Part 5 |
|---|---|---|---|---|
| 220 | 249 | 265 | 297 | 320 |

**Test guards.** Server tests cannot reach the network outside this computer and the
LAN: `test/setup.js` refuses `fetch()` to any other host. They also cannot use the real
macOS Keychain: `VISIONX_TEST_GUARD` makes `/usr/bin/security` refuse. A test proves
both guards.

## What the simulated end-to-end runs cover

`docs/TEST_MATRIX.md` (Companion) maps every reliability scenario to its tests. The
main journeys run through the real gateway code against the protocol-v2 mock glasses:

- **Photo journey:**
  - capture → `CAPTURE_COMPLETE` → automatic sync with size, CRC and structure checks;
  - `ANALYZE_MEDIA` → job → fake Gemini → summary-first OLED windows;
  - `DISPLAY_PAGE_REQUEST` paging to the last page and back.
- **Video journey:** recording → `VIDEO_COMPLETE` → sync → 8 frames in time order →
  answer on the OLED.
- **Failures and recovery:**
  - interrupted sync resumed with Range;
  - rejected key, Gemini down (503), quota;
  - corrupt media (bad CRC, cut JPEG/AVI), shown as a damaged badge;
  - duplicate `ANALYZE_MEDIA` gives "Already analysing";
  - OLED delivery failure, then re-send;
  - reboot during a job (new bootId);
  - wrong glasses at the remembered address;
  - Companion restart during a sync and during a job;
  - the glasses still starting (`bootId` null) do not get media keyed under "nocard".
- **Website:** all five sections, pairing through `pair/show` (202 and 429), manual
  selection → Analyze now, history re-send, unpair, old links, phone layout.

## Security checks on every commit

- Secret-pattern scan over diffs, untracked files and the built `dist/` (Google
  `AIza…`, OpenAI/Anthropic key shapes, PEM private keys, GitHub and Slack tokens). It
  found **0 real hits**; only one obviously fake test key matched. The scan patterns
  were themselves tested against a fake key.
- No `.env`, certificate or credential file was committed. `git diff --check` was clean.
- Reviewed by reading the code:
  - the ISR and lock-free ring;
  - the public `pair/show` route (it never returns the code);
  - every deletion site (only user-initiated removal of a Mac copy and the
    Companion's own temp files);
  - the Gemini key path (header only, redirects refused, never logged or returned);
  - the read-only hardware script (GET only).

## Real API

No test was designed to call Google Gemini, and the final test suites cannot reach it
(see Test guards).

**During Part 3 development, one test may have reached Google.** For part of the
session, `test/https.test.js` started the gateway with its default settings. Its
startup checks could have:
- read the stored Gemini key from the login Keychain;
- sent a keyless HEAD to Google;
- sent one model lookup with the key. A model lookup generates nothing and is not
  billed.

The leftover test state shows that no check ever completed (all saved statuses
"unknown"). It cannot prove that no request left the machine. The key could only have
gone to Google itself, over HTTPS. The test was fixed and both guards were added before
the Part 3 commit.

## Not verified (needs the hardware session)

- **Everything that needs the board:**
  - touch polarity, output mode and timing on a finger;
  - encoder direction;
  - OLED address, contrast and recovery;
  - SD metadata files on a real card;
  - CRCs of real files;
  - Range and SNTP on the device;
  - mDNS records;
  - Bluetooth;
  - memory and stack margins over time.
- **The real Gemini API:** response quality, latency, the format of real quota errors,
  and image input for the Gemini 3.x models.
- **Timing on real Wi-Fi:** sync latency after a capture, and window latency when
  paging.
