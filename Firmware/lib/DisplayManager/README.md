# DisplayManager (Module 2)

The UI layer for the 0.96" I2C OLED: it decides **what** the screen shows and **when** it must be redrawn, and hands finished text frames to a hardware backend.

```
other modules -> DisplayManager -> IDisplayBackend (OLED driver) -> physical OLED
```

## Status

| Part | State |
|---|---|
| Manager core (`DisplayManager.h/.cpp`) | Implemented; static source review only |
| Backend interface (`DisplayBackend.h`) | Implemented |
| Concrete OLED backend | **Not written**: controller, resolution, I2C address and font are not identified |
| Compilation | Compiled for `xiao_esp32s3` on 2026-10-27, as part of the firmware: no warnings with `-Wall -Wextra` |
| Host tests | `test/native/test_display_manager`, against a fake backend: passed (2026-10-27) |
| Hardware check | **Not done** (no backend, no panel) |

Until a backend exists, `begin()` returns `NoBackend` and nothing is drawn. The manager never claims a display exists or works without one.

Not this module's job: GPIO or I2C setup (the backend's, using Module 1's `config::kI2cSda`, `kI2cScl`, `kI2cHz`), camera, storage, Wi-Fi, input, battery, phone link, or application state.

## Public API

```cpp
explicit DisplayManager(IDisplayBackend* backend);  // not owned; may be null
DisplayError begin();
void update(uint32_t nowMs);
DisplayStatus status() const;
ViewResult showStartup(const char* detail);
ViewResult showStatus(const StatusView& view);
ViewResult showMessage(const char* text, uint32_t durationMs);
ViewResult showError(const char* text, uint16_t code);
void clearError();
void clear();
void invalidate();
```

Copying is disabled (one manager per display). Only `begin()` and `update()` call the backend; every other method only changes stored state.

```cpp
FutureOledBackend oled;            // to be written once the OLED is identified
DisplayManager display(&oled);
display.showStartup("Booting");    // views may be set before begin()
if (display.begin() != DisplayError::None) { /* report; may call begin() again later */ }
// every loop:
display.update(millis());
```

## Logical frame

`DisplayFrame` is 4 lines x 21 characters, each line NUL-terminated (22 bytes per line, 88 bytes in all). Every frame is zeroed before it is filled, so all bytes are deterministic. This is a **logical** format sized for a 128-pixel-wide panel with a 6x8 font; it is not known to fit the real panel. If it does not, the frame size must be revisited; the backend must not report `Ok` for a clipped draw.

## Screens and priority

**Error > message > base screen (startup or status) > blank.** One private function, `visibleScreen()`, applies this rule for both drawing and `status().screen`.

| Call | Shows | Text limit |
|---|---|---|
| `showStartup(detail)` | `VisionX V1` / `Starting...` / (empty) / detail. Null detail = none | 21 characters |
| `showStatus(view)` | `VisionX V1` / `Cam:<a>  SD:<a>` / `Link:<state>` / note | note 21 characters |
| `showMessage(text, ms)` | text, over the base screen | 4 lines x 21 |
| `showError(text, code)` | `ERROR` or `ERROR <code>` (code 0 = no number) / text | 3 lines x 21 |
| `clearError()` | the base screen again, or blank | |
| `clear()` | blank: base screen, message and error removed | |

`StatusView` fields: `camera`, `storage` (`DisplayAvailability`: `Unknown` `?`, `Ready` `OK`, `Unavailable` `--`, `Failed` `ERR`), `link` (`DisplayLinkState`: `Unknown` `?`, `Off`, `Connecting`, `Connected`) and an optional `note` (null = none). Before any `showStatus()`, all fields are `Unknown`. There is no battery field: battery sensing is deferred, so no level is ever shown. C++11 aggregates cannot have defaults, so callers set every field, e.g. `StatusView v = {DisplayAvailability::Unknown, DisplayAvailability::Unknown, DisplayLinkState::Unknown, nullptr};`.

Interactions:
- `showError()` replaces any message, and any earlier error. The error stays until `clearError()` or `clear()`.
- `showMessage()` while the error is shown returns `ErrorScreenActive`; the message is not stored or queued.
- `showStartup()` / `showStatus()` while a message or error is shown update the stored base screen, which appears when the overlay ends.

## Message expiration

- The duration starts at the **first `update()` after** an accepted `showMessage()`; a new message restarts it. `durationMs == 0` means no automatic expiry.
- Expiry is `uint32_t(nowMs - start) >= durationMs`, which is correct across the 49.7-day `millis()` wrap. Assumptions: `durationMs` is below 2^32 ms, and `update()` is called at least once per 2^32 ms while a message is shown.
- The timer runs in every state, including `NotInitialized` and `InitFailed`, without touching the backend, so a message can expire before it was ever drawn.

## State and error reporting

`status().state` is the current operating state; `status().lastError` is the cause of the most recent failure.

`begin()` (also the return value):

| Backend | State | `lastError` |
|---|---|---|
| none (null) | `InitFailed` | `NoBackend` |
| `NotResponding` | `InitFailed` | `DeviceNotResponding` |
| `Failed` or unknown value | `InitFailed` | `InitFailed` |
| `Ok` | `Ready` | `None`; the selected view is drawn on the next `update()` |

`update()` drawing (only in `Ready` or `RenderFailed`, at most one `present()`):

| `present()` | State | `lastError` | Counters / cache |
|---|---|---|---|
| `Ok` | `Ready` | unchanged | `framesPresented` +1; frame cached |
| `NotResponding` | `RenderFailed` | `DeviceNotResponding` | `renderFailures` +1; cache invalidated |
| `Failed` or unknown value | `RenderFailed` | `RenderFailed` | `renderFailures` +1; cache invalidated |

`lastError` is reset only by a successful `begin()`. A successful `present()` after a failure returns the state to `Ready` but keeps `lastError`, so diagnostics still see the earlier failure. `Ready` means the backend accepted the data; it does not prove that the pixels are visible or correct.

`ViewResult` (show* calls): `Accepted` / `Truncated` (stored; text cut to fit), `InvalidArgument` (null text for `showMessage`/`showError`, or an out-of-range enum in `showStatus`), `ErrorScreenActive`. The last two change nothing.

## Forced redraw and recovery

- `update()` composes a frame only if a view changed or `invalidate()` is pending, and skips `present()` if the frame equals the cached one (unless forced).
- `invalidate()` forces one `present()` even for an unchanged frame. The request is kept until an `update()` in `Ready` or `RenderFailed` attempts a present, and is then cleared whatever the result.
- **Automatic recovery (1.5.0; replaces "no automatic retry" and "the caller decides").** See the next section.

## Automatic recovery (1.5.0)

After `RenderFailed` (for example the panel stopped acknowledging: `DeviceNotResponding`) or a failed `begin()` (`InitFailed`, including a panel missing at boot), `update()` itself re-probes and re-initializes the panel, without blocking:

- Each failure schedules one recovery attempt after a delay that starts at `recoveryMinMs` (1 s) and doubles after every failed attempt, up to `recoveryMaxMs` (30 s). `VisionXController` sets them from `config::kOledRetryMinMs` / `kOledRetryMaxMs` with `setRecoveryTiming()`; the defaults are the same values.
- An attempt is one `begin()` of the backend (a bounded I2C probe and init sequence). At most **one backend call per `update()`**: an `update()` that makes an attempt draws nothing.
- On success: `Ready`, the delay resets to the minimum, `recoveries` +1, and the **next** `update()` redraws the current view (the selected screen, message, paged text or answer window, which never left RAM).
- While the panel cannot draw, answer windows and paged text are not expired or advanced, so the answer and its position survive an outage; ordinary timed messages still expire on time.
- `status()` adds `initFailures` (failed `begin()`s, including attempts), `recoveryAttempts`, `recoveries` and `retryDelayMs` (the current backoff). They appear in `GET /api/status` under `display`.

Host tests (`test_display_manager`): the 1 s → 2 s → … → 30 s schedule with one attempt per `update()`, redraw on the following `update()`, a boot-time failure being retried, and an answer window kept through an outage. Not verified on a real panel (hot-unplug and re-plug of the OLED is a pending hardware check).

## Memory and text

- Fixed storage only: about 200 bytes of view text, one cached 88-byte frame, and one 88-byte frame on the stack during `update()`. No heap, `String`, `std::string`, containers, Serial output or delays.
- Text is copied during the call; caller pointers are never kept.
- Printable ASCII (0x20-0x7E) is kept; any other byte is shown as `?`. `'\n'` breaks lines in messages and errors only; in one-line texts it is shown as `?`.
- Caller text is read only up to the view's capacity plus one byte: at most 22 bytes for one-line text, 89 for a message, 67 for error text. Internal line lengths are measured with a bounded loop, never `strlen()`.
- Public type names carry a `Display` prefix so they cannot collide with other modules' types.

## Deferred

The concrete OLED backend, once the hardware is identified:
1. Controller IC (for example SSD1306 or SH1106; init sequence and column offset differ).
2. Resolution (for example 128x64 or 128x32).
3. I2C address, found by scanning the bus at bring-up.
4. A font that shows 21 characters per line and 4 lines.
5. VCC/GND pin order and operation at 3.3 V.

Known limitation for that backend: a full 128x64 frame is about 1 KB, roughly 90 ms of bus time at the provisional 100 kHz clock, during which `update()` blocks. Options once the panel is verified: 400 kHz, or sending only changed rows.

Done: compilation for the ESP32-S3 and the host; host tests against a fake backend. Pending: an OLED backend and checks on the real panel.

## Changes in 1.1.0-dev (2026-10-30)

- `showText(text, durationMs)`: word-wrapped text (words longer than a line are split). Up to 4 lines: an ordinary message. Longer: paged, 3 lines + `-- p/n --` indicator, up to 24 lines (8 pages), pages turn every `kTextPageMs` (4 s); `scrollText(pages)` moves between pages (the encoder uses it). Same priority and timing rules as `showMessage()`.
- `clearMessage()`, `textPaged()`, `textPageCount()`.
- Backend: `OledBackend` (`lib/OledDisplay`) is now wired in `main.cpp`.
- Host-tested: `test_display_text` 5/5 in addition to `test_display_manager` 10/10.

## Changes in 1.2.0-dev (2026-10-30)

- **`foldText()`:** every text view now decodes UTF-8.
  - Typographic punctuation and accented Latin letters become ASCII.
  - Combining marks are dropped (Latin, Devanagari and Telugu vowel signs and virama).
  - Every other character becomes one `?`, instead of one per byte. Malformed bytes give `?`.
  - Input reads stay bounded.
- **`showBitmapPages()`:** 1–8 full-screen 128 × 64 images (8 KB static), paged and scrolled like text, drawn through the new `IDisplayBackend::presentBitmap()`. The default implementation fails, so text-only backends keep working.
- **Why Hindi and Telugu are not rendered on the device:** they need shaping (reordered vowel signs, conjuncts) that a per-character 5 × 7 font cannot do correctly. The dashboard shapes them with the computer's fonts and sends image pages.
- **Tests:** `test_display_text` 11/11 (Hindi, Telugu and English strings).
