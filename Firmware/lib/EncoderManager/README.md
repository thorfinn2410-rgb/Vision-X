# EncoderManager (Module 3)

Turns the KY-040 rotary encoder into debounced application events: **rotation by whole detents**, **button pressed**, **button released**. Nothing else: no click, double-click, long-press, gesture or navigation logic; later modules (`VisionXController`, `StateMachine`) decide what the events mean.

```
KY-040 -> interrupt handler (CLK/DT pin reads, spinlock)
       -> QuadratureDecoder (pure transition + detent logic)
       -> EncoderManager::update() (position, button debounce, event queue)
       -> controller
```

| Part | State |
|---|---|
| Source (`QuadratureDecoder.h`, `EncoderManager.h/.cpp`) | Implemented |
| Static source inspection | Done |
| Compilation | Compiled for `xiao_esp32s3` on 2026-10-27, as part of the firmware: no warnings with `-Wall -Wextra` |
| Automated tests | `QuadratureDecoder` only: `test/native/test_quadrature` passed (2026-10-27). `EncoderManager` itself (GPIO, interrupts) has no host test |
| Physical encoder | **Not verified**; electrical behaviour is assumed (see "Assumptions") |

## Two layers

| File | Contents | Depends on |
|---|---|---|
| `QuadratureDecoder.h` | Transition direction, detent counting, bounds. Header-only | `<stdint.h>` only |
| `EncoderManager.h` | Public API and event types | `<stddef.h>`, `<stdint.h>`, `QuadratureDecoder.h` |
| `EncoderManager.cpp` | Pin setup and reads, interrupts, spinlock, sign convention, button debounce, position, event queue | `<Arduino.h>`, `config.h`; compiled only when `ARDUINO_ARCH_ESP32` is defined |

`QuadratureDecoder` is plain C++11 with no GPIO, interrupt or ESP32 code and no synchronization of its own. A host test can drive it directly with 2-bit samples: `reset(state)`, `onState(sample)`, `takeDetents()`, the static `transitionDirection(from, to)`, and `state()` / `pendingDetents()`.

The `ARDUINO_ARCH_ESP32` guard on `EncoderManager.cpp` exists because PlatformIO compiles every source of a library once any of its headers is included; without it, a host test that includes only the decoder would also compile the Arduino code. On the host, `EncoderManager` is declared but not defined. The button debounce and the queue are not separated from the hardware and need the target (or a further seam) to be tested.

## Signals and electrical assumptions

| Signal | Constant (`include/config.h`) | GPIO | Use |
|---|---|---|---|
| CLK | `config::kEncoderClk` | 2 | quadrature A; interrupt on every edge |
| DT | `config::kEncoderDt` | 1 | quadrature B; interrupt on every edge |
| SW | `config::kEncoderSw` | 44 | push button; polled in `update()` |

- All three are configured `INPUT_PULLUP`. No pin number is written in this module.
- GPIO44 is UART0 RX: this module never touches `Serial0`, and Module 1's build guard requires the USB CDC console.
- Assumed (unverified): CLK/DT rest high and pull to GND; SW is active-low.

## Public API

```cpp
EncoderManager();
~EncoderManager();
void begin();
void update(uint32_t nowMs);
bool popEvent(EncoderEvent& event);
bool buttonPressed() const;
int32_t position() const;
uint32_t droppedEventCount() const;
bool buttonRawPressed() const;  // read-only: raw (undebounced) level of the latest sample
```

All public methods are for the main loop; only the private interrupt handler runs in interrupt context. Not copyable.

```cpp
encoder.update(millis());
EncoderEvent e;
while (encoder.popEvent(e)) {
  if (e.type == EncoderEventType::Rotation) { /* e.delta detents */ }
  else if (e.type == EncoderEventType::ButtonPressed) { /* ... */ }
  else { /* ButtonReleased */ }
}
```

| Field | Rotation | ButtonPressed / ButtonReleased |
|---|---|---|
| `type` | `Rotation` | `ButtonPressed` / `ButtonReleased` |
| `delta` | net completed detents collected by that `update()`, never 0; positive = clockwise (assumed) | always 0 |
| `timestampMs` | `nowMs` of the `update()` that collected the detents | `nowMs` of the `update()` that recognized the debounced change |

## Rotation decoding (`QuadratureDecoder`)

A sample is `(CLK << 1) | DT`. `transitionDirection(from, to)` lists the cases explicitly:
- **+1**: `11 -> 01`, `01 -> 00`, `00 -> 10`, `10 -> 11` (the sequence `11 -> 01 -> 00 -> 10 -> 11`, CLK changing before DT).
- **-1**: the reverse steps `01 -> 11`, `00 -> 01`, `10 -> 00`, `11 -> 10`.
- **0**: unchanged, or both bits changed at once (`11 <-> 00`, `01 <-> 10`): invalid, direction unknown.

Detent rule (one detent = one full quadrature cycle, rest state `11`, threshold 2):
1. Each sample's direction is added to the transition sum (bounded to +/-8), and the sample becomes the current state, also after an invalid jump, so decoding resynchronizes on what the pins show.
2. On arrival at `11`: a sum of +2 or more counts one detent in the + direction, -2 or less one in the - direction; then the sum is reset to 0.

What this does and does not handle:
- A single transition never counts as a detent.
- Bounce, or a partial turn that returns to `11`, sums to 0 and counts nothing.
- A cycle still counts if at least two net transitions in one direction were seen before reaching `11`, i.e. up to two of its four transitions may be missed or replaced by an invalid jump. With fewer than two, the detent is lost; nothing recovers it.
- A stable input causes no interrupts and therefore no events.

Pending detents (counted, not yet taken by `update()`) are bounded to +/-1000. At the bound, further detents in the same direction are discarded until `update()` takes the count; a detent in the other direction is still counted. All arithmetic stays within these bounds.

Direction: positive = clockwise as seen from the shaft, **assumed** from the common KY-040 wiring. If the real encoder reports the opposite, flip `kReverseDirection` in `EncoderManager.cpp`, the only place the sign is applied.

## Interrupts, synchronization and lifecycle

- CLK and DT each have a CHANGE interrupt (`attachInterrupt`, Arduino-ESP32 2.0.17) calling the same static handler.
- The handler reads both pins, then, inside `portENTER_CRITICAL_ISR` / `portEXIT_CRITICAL_ISR`, reads the file-scope **active-manager pointer** and, if it is set, calls that manager's `decoder_.onState()`. Nothing else runs under the lock; no allocation, logging, waiting or queue access.
- `update()` calls `decoder_.takeDetents()` inside `portENTER_CRITICAL` / `portEXIT_CRITICAL`, so the 32-bit pending count is never torn or lost.
- Entering the lock disables interrupts on the current core, takes the spinlock against the other core, and calls an external function, so the compiler cannot keep shared values in registers across it. No `volatile` is used or needed.

| Moment | What happens |
|---|---|
| Construction | No hardware access, no interrupts. `update()` does nothing until `begin()`; `buttonPressed()` false, `position()` 0, queue empty. |
| `begin()` | Clears the active pointer if it points at this object (under the lock), detaches this object's interrupts if attached, configures the pins, resets the decoder to the current CLK/DT levels and sets the active pointer to this object (one locked section), takes the button level without an event, sets `position()` to 0, empties the queue, attaches the two interrupts. |
| `begin()` again | Same steps: never attaches twice. Queued events are discarded; `droppedEventCount()` is kept. |
| Destruction | Clears the active pointer if it points at this object (under the lock), then detaches the interrupts if attached. |

Why the pointer: `detachInterrupt()` stops new calls but is not shown to wait for a handler already running on the other core. Clearing the pointer under the spinlock is what guarantees safety: after that locked section, any handler either has finished, or takes the lock later and finds the pointer null, so it never touches an object that is being reset or destroyed. A handler that sampled the pins just before a `begin()` may apply that one sample after the reset: at most one transition (no detent by itself), and the next edge resynchronizes.

Limits:
- **One active manager.** `begin()` on a second instance makes it the active one; the first stops receiving edges, and destroying the first would detach the pins the second uses. The device has one encoder; create one manager.
- **IRAM.** The interrupt path is not placed in IRAM. That is valid because the project's Arduino-ESP32 configuration has `CONFIG_ARDUINO_ISR_IRAM` off, so the GPIO interrupt service is installed without the IRAM flag. `EncoderManager.cpp` stops the build with `#error` if that setting is ever turned on.

## Button

- Assumed active-low with the internal pull-up: `LOW` = pressed.
- Debounce in `update()`: a change of the raw level restarts the interval; the new level is accepted once it has stayed unchanged for 25 ms (`kButtonDebounceMs`, an initial software choice, not a measured property). Each accepted change gives exactly one event; a held button gives no repeats. `buttonPressed()` is the debounced level.
- Timing uses `uint32_t(nowMs - lastChange) >= 25`, correct across the `millis()` wrap.
- `buttonRawPressed()`: read-only view of the raw (undebounced) level that the latest `update()` sampled (true = pressed); false before `begin()`. It changes nothing. VisionXController uses it, with `buttonPressed()`, to time a release after a recovery. Only sampled levels are known: a press and release entirely between two `update()` calls is not seen.
- Held at `begin()`: `buttonPressed()` is true from the start; no event is produced for that press or for its release; events begin with the next full press. A `ButtonReleased` is therefore never reported without a preceding `ButtonPressed`.
- Polled, not interrupt-driven: a press shorter than the gap between consecutive `update()` calls can be missed, and recognition lags by up to 25 ms plus one loop period.

## Queue, position and counters

- Fixed FIFO ring of 16 events (`kEventQueueCapacity`); only main-loop code touches it, so it has no lock.
- Each `update()` adds at most one `Rotation` event (the net sum of detents since the previous call; nothing if that sum is 0) and at most one button event.
- Full queue: the **new** event is dropped, the queued ones are kept, and `droppedEventCount()` increases by one (saturating at `UINT32_MAX`). Drain the queue every loop.
- `position()` is the net detent count since `begin()`, saturating at `INT32_MIN` / `INT32_MAX`. It is updated even when the `Rotation` event is dropped, so after a drop or saturation the deltas a consumer received no longer add up to `position()`.

## Assumptions to confirm in the testing phase

1. KY-040 powered from 3V3; CLK/DT pulled up by the module or the internal pull-ups.
2. SW is active-low and works with the internal pull-up.
3. One detent per full quadrature cycle, resting at `11`.
4. Clockwise produces `11 -> 01 -> 00 -> 10 -> 11`.
5. 25 ms debounces the switch.
6. The handler keeps up with contact bounce and the fastest practical rotation.

## Outstanding

- Done (2026-10-27): compilation for the ESP32-S3 and of `QuadratureDecoder.h` on the host. PlatformIO did **not** put `include/` on the include path for `lib/`; `platformio.ini` now adds `-I include`.
- Done (2026-10-27): host tests of `QuadratureDecoder` (transitions, both directions, bounce, missed transitions, invalid jumps, both bounds).
- Tests on the target: debounce (including the `millis()` wrap), the queue, `begin()` / destruction lifecycle.
- On the board: direction, detents per click, button polarity and bounce, fast rotation.
- Integration with `VisionXController`.
