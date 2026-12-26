# TouchGesture (Module 5)

Turns `TouchManager`'s **TouchDown / TouchUp** events into the touch gestures of the V1 controls: **Tap**, **DoubleTap**, **TripleTap** and **LongPress**, plus **IncompleteHold**, which is no command.

```
TTP223 -> TouchManager (Module 4: GPIO, stability filter) -> TouchGesture (this module) -> controller
```

| Part | State |
|---|---|
| Source (`TouchGesture.h/.cpp`) | Rewritten for the V1 touch controls (2026-12-13): Tap / DoubleTap / TripleTap / LongPress / IncompleteHold; replaces the 1.4.0 Tap / Hold classifier |
| Compilation | Compiled for `xiao_esp32s3` on 2026-12-13 as part of the firmware |
| Automated tests | `test/native/test_touch_gesture` (25 tests: 5 TouchManager, 20 TouchGesture, with a `TouchManager` on a fake input): passed 2026-12-13 |
| Behaviour on hardware | **Not verified.** The timing values are software starting values, and the TTP223's polarity and output mode are not confirmed (see `docs/HARDWARE.md`) |

It has no hardware access: it uses only `TouchManager::popEvent()`, `isTouched()` and `status()`. It does no debouncing of its own; Module 4 does that. It is pure C++11, with no heap, no `delay()`, no interrupts and no Serial output.

What each gesture does is the controller's decision ([`lib/VisionXController/README.md`](../VisionXController/README.md)). In V1:

| Gesture | V1 action |
|---|---|
| Single tap (`Tap`) | none; reserved for a future wake-up |
| Double tap (`DoubleTap`) | capture one photo |
| Continuous 1 s hold (`LongPress`) | start or stop video recording |
| Triple tap (`TripleTap`) | none; reserved for a future sleep mode |
| `IncompleteHold` | none; the controller shows a hint |

## Timing

The values come from `include/config.h` (`kTouchMaxTapMs`, `kTouchTapGapMs`, `kTouchLongPressMs`, `kTouchStableMs`); `src/main.cpp` passes them in. `defaultTiming()` has the same values. A compile-time check in `config.h` rejects inconsistent values (debounce 20–100 ms, tap and gap above the debounce, long press longer than a tap).

| Value | Default | Meaning |
|---|---|---|
| `maxTapMs` | 250 ms | a tap's press lasts at most this long |
| `tapGapMs` | 300 ms | the next tap's press must start within this time of the previous release to continue the sequence |
| `longPressMs` | 1000 ms | a continuous press this long is a LongPress |
| `settleMs` | 20 ms | equal to TouchManager's debounce; lets a change still being debounced arrive before a time-based decision |

## Gestures

| Gesture | When | Reported |
|---|---|---|
| `Tap` | one press of at most `maxTapMs`, then no new press within `tapGapMs` | once the gap has passed (at release + `tapGapMs` + `settleMs`) |
| `DoubleTap` | two such presses, the second starting within `tapGapMs` of the first release | once the gap after the **second** release has passed with no third press |
| `TripleTap` | three such presses | once the gap after the third release has passed |
| `LongPress` | one press held `longPressMs` | once per press, **while still held** (at `longPressMs + settleMs`), or at the release if both events are processed only then |
| `IncompleteHold` | released after `maxTapMs` but before `longPressMs` | at the release |

- **A tap sequence is decided only when it can no longer grow.** So a triple tap never also produces a DoubleTap, and a double tap is reported about 320 ms (gap + settle) after its second release. That wait is the cost of never photographing on a triple tap.
- **Four or more taps** are discarded whole: no gesture, counted in `discardedSequences`.
- **A longer press cancels waiting taps.** A LongPress or IncompleteHold ends the sequence it interrupts without reporting it (counted in `cancelledSequences`). Tap, tap, hold gives only the LongPress. A tap sequence whose gap had already passed before the next press is complete and is reported first.
- **One LongPress per press.** Its release adds nothing, so the press that started a recording can never also stop it: stopping needs a release and then a second, separate 1 s hold.
- **Boundaries (tested):** a 250 ms press is a tap, 251 ms is not. A next press 300 ms after a release continues the sequence, 301 ms starts a new one. A 999 ms press is an IncompleteHold; a press released at exactly 1000 ms is one LongPress.
- A lost touch event (TouchManager's queue full, so a press without its TouchUp or a second TouchDown) also cancels the waiting sequence, so a damaged sequence never becomes a command.
- **Touch discontinuity (1.5.0).** After draining TouchManager's events, `update()` compares TouchManager's `droppedEvents` and `edgeOverflows` with the values it saw last (snapshotted in `begin()`). If either rose, events were lost or the interrupt edge log overflowed: the press in progress is abandoned and the waiting taps are cancelled, counted in `touchDiscontinuities`. No photo and no recording can come from that sequence; the next complete gesture works normally.

## Public API

```cpp
static GestureTiming defaultTiming();          // 250 / 300 / 1000 / 20 ms
explicit TouchGesture(TouchManager* touch, const GestureTiming& timing = defaultTiming());
GestureError begin();
void update(uint32_t nowMs);
bool popEvent(GestureEvent& event);
size_t discardQueued();                         // drop queued gestures, keep the press and waiting taps
GestureStatus status() const;                   // state, lastError, droppedEvents, ignoredTouchEvents,
                                                // discardedSequences, cancelledSequences,
                                                // touchDiscontinuities
bool idle() const;                              // no press in progress and no tap sequence waiting
bool pressPending() const;                      // a press in progress that has not become a LongPress
```

Main-loop order: `touch.update(now); gestures.update(now);`, then drain `popEvent()`. TouchGesture must be the only consumer of TouchManager's queue. Whenever `TouchManager::begin()` is called again, call `TouchGesture::begin()` as well (a TouchManager that is not Ready also cancels any waiting taps).

`begin()` rejects the timing (`InvalidTiming`) in these cases:
- `maxTapMs`, `tapGapMs` or `longPressMs` is 0 or above 60000;
- `settleMs` is below `kMinSettleMs` (20) or above 60000;
- `maxTapMs >= longPressMs`.

## Timing and robustness

- **Timestamps.** All durations come from `TouchEvent` timestamps: the time TouchManager *first observed* each level. The time `update()` ran is used only to decide that a gap or a hold has lasted long enough.
  - Differences are signed differences of `millis()` values, so they are correct across the wrap, and a `now` older than an event's timestamp counts as 0 elapsed (never as ~2^32 ms). Tests cover a double tap and a long press across 2^32, a short press across the wrap that must not become a LongPress, and an update time older than the press.
- **Late processing gives the same result.** If TouchManager runs every millisecond but TouchGesture only once at the end, the gestures are the same (test `late_gesture_update`).
- **Output timestamps.** A Tap, DoubleTap or TripleTap carries the release time of its last tap; an IncompleteHold its release time. A LongPress carries press start + `longPressMs`.
- **Queue.** The gesture queue holds 8. When it is full, the new gesture is dropped and counted in `droppedEvents`.
- **`ignoredTouchEvents`** counts:
  - a TouchDown during a press;
  - a TouchUp without a press;
  - a press whose TouchUp was lost upstream.

  None of these produces a gesture.
- **Polled input.** TouchManager samples the sensor from the main loop. A blocking step in the loop (an SD write, an OLED redraw) delays the sample, so a tap or gap can look longer than it was. Interrupt timestamps for the touch edges are planned as a separate change.
- **Disconnected sensor.** `GpioTouchInput` enables the internal pull resistor matching the configured polarity (pull-down for active-high). A floating input therefore reads as released and cannot invent presses. This is not verified on the board.

## Open points

- The 250 / 300 / 1000 ms values have not been tuned on the device. A TTP223 in its low-power mode can take up to about 220 ms to respond, which would leave little room inside a 250 ms tap: measure before relying on it.
- The TTP223 jumper settings (A/B pads: active-high momentary is the factory default) must be checked on the actual module before the polarity and output mode in `config.h` are marked verified. In toggle mode, every touch would flip the level, and a "tap" would look like a press that never ends.
