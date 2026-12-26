# TouchManager (Module 4)

Turns the TTP223 capacitive touch sensor into a stable **touched / released** state and a queue of **TouchDown / TouchUp** events.

```
TTP223 SIG -> GPIO CHANGE interrupt -> edge log (TouchEdgeRing)  \
            -> level sample (fallback) ---------------------------> TouchManager -> TouchGesture (Module 5)
```

| Part | State |
|---|---|
| Source (`TouchManager.h/.cpp`, `TouchInput.h`, `GpioTouchInput.h/.cpp`) | Implemented; static source inspection only |
| Compilation | Compiled for `xiao_esp32s3` on 2026-10-27, as part of the firmware: no warnings with `-Wall -Wextra` |
| Automated tests | `test/native/test_touch_gesture` with a fake `ITouchInput`: passed (2026-10-27). Edge log, replay, overflow and stall tests added for 1.5.0: passed on the host (2026-12-16) |
| Interrupt edge log (1.5.0) | Build-verified only (2026-12-16): the handler links into IRAM; **not yet run on the board** |
| Physical sensor | **Not verified**: polarity, output mode and wiring are assumed (see "Assumptions") |

**Not** this module's job: tap, hold or any other gesture (Module 5); menus or application state; the display, camera, Wi-Fi, storage or phone link. It does not depend on `DisplayManager` or `EncoderManager`.

## Files

| File | Contents | Depends on |
|---|---|---|
| `TouchInput.h` | `ITouchInput`: `configure()`, `readLevelHigh()`, optional `popEdge()` / `edgeOverflows()` (default: no edge log) | nothing |
| `TouchEdgeRing.h` | Lock-free single-producer / single-consumer ring of (level, millis) edges; capacity `config::kTouchEdgeRing` (power of two, checked at compile time) | `<atomic>` only; host-tested |
| `TouchManager.h/.cpp` | Polarity/mode resolution, stability filter, state, event queue, status | `TouchInput.h`, `config.h`; **no Arduino** |
| `GpioTouchInput.h/.cpp` | `ITouchInput` on `config::kTouchSignal`: `pinMode` / `digitalRead`, plus a CHANGE interrupt that logs every edge into a static `TouchEdgeRing` | `<Arduino.h>`, ESP-IDF `esp_timer` / `hal/gpio_ll.h`, `config.h`; the `.cpp` is built only when `ARDUINO_ARCH_ESP32` is defined |

Because `TouchManager` reads the sensor only through `ITouchInput`, all of its logic (filtering, events, queue, start-up, re-initialization) can be tested on the host with a fake input. The `ARDUINO_ARCH_ESP32` guard keeps the GPIO adapter out of host builds (PlatformIO compiles every source of a library once any of its headers is included).

## Public API

```cpp
explicit TouchManager(ITouchInput* input, uint32_t stableMs = kDefaultStableMs);  // 20 ms
TouchError begin();
void update(uint32_t nowMs);
bool isTouched() const;
bool popEvent(TouchEvent& event);
TouchStatus status() const;
```

```cpp
GpioTouchInput touchInput;            // lives as long as the manager
TouchManager touch(&touchInput);
touch.begin();                        // TouchError::None on success
// every loop:
touch.update(millis());
TouchEvent e;
while (touch.popEvent(e)) {
  // e.type: TouchDown / TouchUp, e.timestampMs
}
```

| Call | Behaviour |
|---|---|
| `begin()` | Resolves polarity and output mode from `config.h`, configures the input, takes the current level as the stable state **without an event**, empties the queue. Returns `None` and enters `Ready`, or returns the cause and enters `InitFailed`. May be called again at any time: same steps, from a clean state; `droppedEvents` and `rejectedGlitches` are kept. |
| `update(nowMs)` | Only in `Ready`: replays the logged edges (at most `kMaxEdgesPerUpdate`), then one sample, filter. Never blocks. |
| `isTouched()` | Stable state; false unless `Ready`. |
| `popEvent(e)` | Oldest event, or false (and `e` untouched) if empty. |
| `status()` | `state`, `lastError`, `polarityProvisional`, `outputModeProvisional`, `droppedEvents`, `rejectedGlitches`, `edgeOverflows` (edge-log overflows seen, each followed by a resync), `edgesReplayed`. |

States: `NotInitialized` (before `begin()`), `Ready`, `InitFailed`. Errors from `begin()`: `NoInput` (null input), `UnsupportedOutputMode` (`config.h` says toggle mode), `InvalidConfiguration` (out-of-range value in `config.h`), `InputConfigFailed` (`configure()` returned false). Before `begin()` and after a failed one, `update()` does nothing, `isTouched()` is false and no events are produced.

## Filtering, events and timestamps

- A change of the sampled level starts (or restarts) the stability timer. The new level is accepted once it has stayed unchanged for `stableMs` (default 20 ms; 0 = accept in the same `update()`).
- Each accepted change queues exactly one event: `TouchDown` (touched) or `TouchUp` (released). A level that stays the same produces nothing more, so there are no duplicates.
- A change that reverts before it became stable is discarded and counted in `rejectedGlitches` (saturating). A steadily rising count suggests a floating or noisy input, for example a disconnected sensor.
- `timestampMs` = the `nowMs` of the `update()` at which the new level was **first seen**, not the later moment of acceptance. So a TouchDown/TouchUp pair spans the observed touch, delayed equally by the polling interval. Events are queued in order and their timestamps never decrease.
- Timing uses `uint32_t(nowMs - start) >= stableMs`, correct across the 49.7-day `millis()` wrap.
- With the edge log (the ESP32 build), timestamps are the **interrupt times** of the edges, so a slow main-loop iteration delays recognition but does not stretch a tap, a hold or the gap between taps. Without it (sampling only, e.g. host fakes without `popEdge()`), a change is dated by the `update()` that first sees it, and a touch shorter than the gap between `update()` calls can be missed.

## Interrupt edge log (1.5.0)

- `GpioTouchInput::configure()` detaches any earlier handler, sets the pin mode, empties the log and attaches `onTouchEdge` (CHANGE). The destructor detaches it. Re-running `begin()` therefore never attaches twice (`attachInterrupt` / `detachInterrupt` in Arduino-ESP32 2.0.17 add and remove a per-pin handler on the shared GPIO ISR service).
- `onTouchEdge()` is `IRAM_ATTR`. It reads the input register (`gpio_ll_get_level`, inlined), the time as `esp_timer_get_time() / 1000` (exactly Arduino's `millis()`; `esp_timer_get_time` is in IRAM, the 64-bit division is the ROM's `__udivdi3`) and pushes into the ring (forced inline). Checked in the linker output of the 1.5.0 build: the handler is in `.iram0.text` and calls only those two.
- Arduino-ESP32 2.0.17 allocates the GPIO interrupt without `ESP_INTR_FLAG_IRAM` (`CONFIG_ARDUINO_ISR_IRAM` is off), so while the flash cache is disabled (a flash write) the interrupt waits; such an edge is logged late, with the level at that moment. The sample in step 3 below still corrects the final level.
- `update()`:
  1. If the log's overflow count changed, edges were lost: count it in `edgeOverflows`, discard the log, take the **sampled** level as the stable state without an event, and (if touched) arm events only after the next release, exactly like `begin()`. Nothing that happened during the overflow can become an event. `TouchGesture` additionally cancels any waiting taps when it sees the overflow, so a damaged sequence never becomes a photo.
  2. Replay up to `kMaxEdgesPerUpdate` (= ring capacity) edges in order. Each edge first lets the previous level settle at the edge's own time (20 ms rule), then starts the new level at that time. A change that reverts within 20 ms is still rejected as a glitch. Edge times are clamped to `[pending change time, nowMs]`, so they never go backwards or into the future.
  3. Sample the level (the polled fallback): a change the log did not report is dated to this `update()`, as before.
- Timing rule unchanged: an event is timestamped at the first sample (here: the first edge) of the new level and accepted once that level has lasted `stableMs`.

**Start-up:** if the sensor reads touched at `begin()`, `isTouched()` is true but no `TouchDown` is produced, and its release produces no `TouchUp`; events start with the next full touch. Module 5 therefore never sees a `TouchUp` without its `TouchDown`.

## Queue

- Fixed FIFO ring of `config::kTouchEdgeRing + 2` events (`kEventQueueCapacity`, 34), main-loop only: a full edge log replayed in one `update()` cannot overflow it.
- Full: the **new** event is dropped, the queued ones are kept, and `droppedEvents` increases (saturating at `UINT32_MAX`). `TouchGesture` treats a rise of `droppedEvents` like an edge-log overflow (waiting taps cancelled). Drain the queue every loop.

## Polarity, output mode and wiring

`config.h` holds `kTouchSignal` (GPIO4), `kTouchPolarity` and `kTouchOutputMode`. Both settings are currently `Unverified`.

| `config.h` value | TouchManager uses | `status()` flag |
|---|---|---|
| `kTouchPolarity = ActiveHigh` / `ActiveLow` | that polarity | `polarityProvisional = false` |
| `kTouchPolarity = Unverified` (current) | **active-high** (provisional) | `polarityProvisional = true` |
| `kTouchOutputMode = Momentary` | momentary | `outputModeProvisional = false` |
| `kTouchOutputMode = Unverified` (current) | **momentary** (provisional) | `outputModeProvisional = true` |
| `kTouchOutputMode = Toggle` | refuses: `begin()` fails with `UnsupportedOutputMode` (a toggling output cannot be turned into touch/release events) | |

The provisional defaults are the TTP223 datasheet's factory setting (option pads A/AHLB and B/TOG open): active-high, momentary. They are a documented decision in `TouchManager.cpp` (`kProvisionalActiveHigh`), not a measurement. `config.h`'s comment says TouchManager must not assume a value while these are Unverified; this module makes the assumption explicit and reports it through `status()` rather than hiding it. Once the module is measured, set the values in `config.h` (Module 1) and the flags become false.

Wiring: the pin gets a weak internal pull towards the released level (pull-down for active-high, pull-up for active-low). The TTP223 drives its output push-pull (assumed), which overrides the pull; a disconnected SIG wire then reads as released instead of floating. Power the module from 3V3 so its output is a 3.3 V logic level.

## Assumptions to confirm in the testing phase

1. Polarity: output HIGH while touched (option pad A/AHLB open).
2. Output mode: momentary (option pad B/TOG open), not toggle.
3. Push-pull output, powered from 3V3; no pull resistor needed on GPIO4.
4. 20 ms rejects glitches without delaying touches noticeably. The TTP223 also filters internally and has its own response time.
5. The sensor finishes its power-on calibration before `begin()`; touching it during power-up can calibrate it wrongly (datasheet behaviour).

## Outstanding

- Done (2026-10-27): compilation for the target and the host. PlatformIO did **not** put `include/` on the include path for `lib/`; `platformio.ini` now adds `-I include`.
- Done (2026-10-27): host tests with a fake `ITouchInput` (filtering, glitches, start-up held touch, queue overflow, `begin()` errors). Not yet covered: re-initialization while touched, `millis()` wrap.
- On the board: polarity, output mode, wiring, response time; the interrupt edge log (edges logged, `edgeOverflows` stays 0 in normal use, taps unaffected by a slow loop iteration).
- Integration with `TouchGesture` (Module 5) and `VisionXController`.
