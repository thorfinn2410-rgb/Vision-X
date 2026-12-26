# PhoneLink (Module 12)

The phone-facing protocol (**VisionX Phone Protocol v1, proposed**) and the logical phone session.

PhoneLink:
- parses complete messages that VisionXController takes from CommunicationManager;
- turns valid commands into **one pending action** for the controller;
- builds the small control responses that the controller hands back to CommunicationManager.

It never executes anything.

| Part | State |
|---|---|
| Source (`PhoneLink.h/.cpp`) | Implemented |
| Compilation | Compiled for `xiao_esp32s3` on 2026-10-27, as part of the firmware: no warnings with `-Wall -Wextra` |
| Host tests | `test/native/test_phone_link`: passed (2026-10-27) |
| Transport (BLE / Wi-Fi) | **Not decided**; no adapter exists (Module 9) |
| Phone application | **Does not exist**; the protocol has never been exercised by a peer |
| Controller integration | Done (Module 13); compiled into the firmware |
| Sending a stored photo | **Blocked at integration**: StorageManager (Module 8) has no file-read API |

**Not** this module's job:
- Framing, chunking, CRC, link state: CommunicationManager.
- Deciding whether a command may run, and running it: VisionXController, with StateMachine and the managers.
- Radios: WiFiManager, or a future BLE owner.
- Battery: BatteryManager is deferred, so nothing battery-related is reported.

Pure C++11, no Arduino/ESP-IDF headers, no heap, no mutable global state, no Serial output; payloads are never logged.

## Security: none in this layer

The Hello handshake only says "this peer speaks protocol v1". It is **not authentication**: anyone who reaches the link can send it.

There is no encryption, pairing, key or password here. CommunicationManager's CRC detects corruption only. Confidentiality and peer identity must come from the transport that is still to be chosen (for example BLE pairing with encryption, or WPA2 plus TLS). Until then the link must be treated as open.

## Protocol v1

Each PhoneLink message is one CommunicationManager message. Its 1-byte type is the frame `type`, and the payload below is the message body. There is no second framing layer, and the outer frame already carries length, transfer id and CRC.

Multi-byte fields are **big-endian**. Every length is exact (no trailing bytes allowed).

### Message types

| Value | Name | Direction | Payload |
|---|---|---|---|
| 0x00 | (invalid) | — | rejected by CommunicationManager |
| 0x01 | Hello | phone → device | 1 byte |
| 0x02 | HelloAck | device → phone | 2 bytes |
| 0x10 | CommandRequest | phone → device | 3 or 7 bytes |
| 0x11 | CommandResponse | device → phone | 12 bytes |
| 0x12 | StatusReport | device → phone | 12 bytes |
| 0x20 | PhotoData | device → phone | raw JPEG bytes (whole file), sent by the controller |

Any other type, and any device → phone type arriving from the phone, is **dropped without a reply** (`Dropped`, counted). Not replying avoids answer loops.

### Payloads

**Hello** (1 byte): `version` u8, which must be 1.

**HelloAck** (2 bytes): `version` u8 (= 1), `status` u8:
- `Accepted`: session started;
- `MalformedRequest`: the length was not 1;
- `UnsupportedVersion`: the version was not 1.

**CommandRequest**: `requestId` u16 (1-65535, chosen by the phone), `command` u8, then arguments:

| command | Value | Arguments | Total length |
|---|---|---|---|
| CapturePhoto | 0x01 | none | 3 |
| GetStatus | 0x02 | none | 3 |
| SendPhoto | 0x03 | `sequence` u32, 1-999999 (the number in `IMG_nnnnnn.jpg`) | 7 |

There are no paths or names on the wire. A photo is only ever identified by its sequence number, and the controller turns that into StorageManager's validated name.

**CommandResponse** (12 bytes):

| Offset | Size | Field | Meaning |
|---|---|---|---|
| 0 | 2 | requestId | echoed (0 if it could not be read or was 0) |
| 2 | 1 | command | echoed |
| 3 | 1 | status | status code (below) |
| 4 | 4 | sequence | photo number where relevant, else 0 |
| 8 | 4 | sizeBytes | photo size in bytes where relevant, else 0 |

**StatusReport** (12 bytes):

| Offset | Size | Field | Meaning |
|---|---|---|---|
| 0 | 2 | requestId | of the GetStatus request |
| 2 | 1 | deviceState | 0 Unknown, 1 Starting, 2 Ready, 3 Capturing, 4 Saving, 5 Transferring, 6 Fault |
| 3 | 1 | flags | bit 0 storage ready, bit 1 capacity known, bit 2 image count known; other bits 0 |
| 4 | 4 | freeKiB | free storage in KiB (0xFFFFFFFF = more than that) if bit 1, else 0 |
| 8 | 4 | imageCount | if bit 2, else 0 |

There are no battery fields (BatteryManager is deferred) and no radio fields; nothing is invented.

**PhotoData:** the photo's raw JPEG bytes, sent by the controller with `CommunicationManager::send(0x20, buffer, length)` straight from the photo buffer (not copied into PhoneLink). It is announced by the preceding `Accepted` response, which carries the sequence and size. Only one transfer runs at a time.

### Status codes

| Value | Name | Used for |
|---|---|---|
| 0x01 | Accepted | valid request taken on; the outcome follows later |
| 0x02 | Completed | the operation finished (meaning below) |
| 0x10 | Failed | an accepted operation failed |
| 0x20 | MalformedRequest | wrong length, requestId 0, sequence 0 or above 999999, bad Hello |
| 0x21 | UnknownCommand | command byte not in the table |
| 0x22 | NoSession | command before a successful Hello on this link |
| 0x23 | Busy | another request is still pending, or the controller is busy |
| 0x24 | NotAllowed | not possible in the device's current state |
| 0x25 | NotFound | the requested photo does not exist |
| 0x26 | Unavailable | a needed resource (camera, storage, link) is not available |
| 0x27 | UnsupportedVersion | Hello with a version other than 1 |

## Session

| State | Meaning |
|---|---|
| `None` | no valid Hello on the current link (initial; after `resetSession()`) |
| `Active` | a valid Hello arrived on the current link |

- A valid Hello gives `Active` and queues HelloAck `Accepted`.
- A **repeated valid Hello restarts the session** exactly like `resetSession()` followed by a new start:
  - the pending request is dropped, and a late outcome for it is refused with `WrongRequest` and never sent;
  - every response still queued for the previous session is discarded, except one currently lent to CommunicationManager, which keeps its memory until released and is never offered again;
  - duplicate tracking restarts;
  - the new HelloAck is queued in a free slot (never the lent one) and is the first response of the new session.
- A malformed Hello or one with a wrong version gets an error HelloAck and **does not change the session**.
- Commands outside `Active` get `NoSession`.
- **Link changes:** the controller must call `resetSession()` whenever CommunicationManager's link changes or goes away (link generation, readiness). That clears the session, the pending request and every queued response, except one that is currently lent (see below). Data from an old link therefore never counts on a new one: a reconnecting phone must send Hello again.
- No timeouts: a session lasts until reset or a new Hello.

## Requests and outcomes

There is at most **one pending request**. There is no queue of commands.

| Incoming CommandRequest | Result |
|---|---|
| shorter than 3 bytes | `MalformedRequest` (requestId 0) |
| requestId 0 | `MalformedRequest` |
| no session | `NoSession` |
| same requestId as the pending request, or as the last finished one | **Ignored**, no reply: its answer is or was already queued |
| another request is pending | `Busy` |
| wrong length for the command, or invalid sequence | `MalformedRequest` |
| unknown command | `UnknownCommand` |
| valid | pending request, phase `AwaitingDecision`; `handleMessage()` returns `ActionReady` |

The phone must use a new requestId for every new request within a session. Only the most recent finished id is remembered.

The controller then drives the request:

| Command | Controller calls | Responses queued |
|---|---|---|
| CapturePhoto | `acceptAction(id, 0)`, later `completeAction(id, Completed, savedSequence, sizeBytes)` or `completeAction(id, Failed, 0, 0)`; or `rejectAction(id, code)` | Accepted, then Completed/Failed; or the reject code |
| SendPhoto | `acceptAction(id, fileSize)`, then sends PhotoData, then `completeAction(id, Completed or Failed, sequence, bytes)`; or `rejectAction(id, NotFound / Busy / ...)` | Accepted (sequence, size), then Completed/Failed; or the reject code |
| GetStatus | `reportStatus(id, snapshot)`, or `rejectAction(id, code)` | StatusReport, or the reject code |

- **Allowed codes:** `rejectAction` accepts only Busy / NotAllowed / NotFound / Unavailable, and `completeAction` only Completed / Failed. Anything else gives `InvalidArgument`.
- **Correlation:** the id and phase must match, so an outcome for an old, unknown or already-finished request gives `WrongRequest` and sends nothing. A full queue gives `QueueFull`; nothing changes and the call can be repeated.
- **Accepted is not Completed.** A parsed request is not an executed one. Completed for CapturePhoto means the controller saw the photo saved (StorageManager `Ok`). Completed for SendPhoto means **every frame of PhotoData was handed to the transport** (CommunicationManager `Sent`). That is **not proof that the phone received it**: v1 has no end-to-end acknowledgement.

## Outgoing responses and buffer ownership

CommunicationManager borrows `send()` buffers until the transfer leaves `Sending`. So PhoneLink keeps responses in **4 fixed slots of 16 bytes**, served first in, first out, and lends only the front one.

1. `hasOutgoing()`, then `lendOutgoing(out)`. `out.data` points into PhoneLink and stays valid and unchanged until step 3.
2. `comm.send(out.type, out.data, out.length, now)`.
3. Then one of:
   - `releaseOutgoing()`, once `comm.status().outgoingState` is no longer `Sending` (Sent or Failed). Use the same call if `send()` refused and the response should be dropped.
   - `retryOutgoingLater()`, if `send()` refused it (`Busy`, `TransportNotReady`) and it should stay at the front.

New responses go to free slots and never overwrite a lent one. `resetSession()` keeps a lent response's memory intact and marks it, so it is dropped rather than offered again when released or retried.

**Backpressure:** `handleMessage()` needs a free slot. When all 4 are taken it returns `QueueFull` **without looking at the message**. The controller keeps the CommunicationManager message unreleased and offers it again later, which also makes CommunicationManager refuse new frames meanwhile.

**Exception:** a *valid* Hello (exactly 1 byte, version 1) is processed even with a full queue. Its session restart discards all queued responses except a lent one, so its HelloAck always fits and never overwrites a borrowed buffer. A malformed or wrong-version Hello still gets `QueueFull` when the queue is full, and nothing changes.

**Ordering:** CommunicationManager has one outgoing transfer at a time. The controller must hand over the queued `Accepted` response before sending PhotoData.

`handleMessage()` reads the incoming payload only during the call. `action()` returns a copy. No pointer into caller memory is kept.

## API

```cpp
PhoneLink();                                            // session None, nothing queued
void resetSession();                                     // link change / reset
PhoneMessageResult handleMessage(uint8_t type, const uint8_t* data, size_t length);
PhoneAction action() const;                              // {requestId, command, sequence}
PhoneActionPhase actionPhase() const;                    // None / AwaitingDecision / InProgress
PhoneResult acceptAction(uint16_t requestId, uint32_t sizeBytes);
PhoneResult rejectAction(uint16_t requestId, PhoneStatusCode code);
PhoneResult completeAction(uint16_t requestId, PhoneStatusCode code, uint32_t sequence, uint32_t sizeBytes);
PhoneResult reportStatus(uint16_t requestId, const PhoneStatusSnapshot& snapshot);
bool hasOutgoing() const;
PhoneResult lendOutgoing(PhoneOutgoing& out);
PhoneResult releaseOutgoing();
PhoneResult retryOutgoingLater();
PhoneLinkStatus status() const;   // session, phase, pending id, queue, counters
```

`handleMessage` results: `SessionStarted`, `ActionReady`, `Responded`, `Ignored`, `Dropped`, `QueueFull`, `InvalidArgument` (null data with a length).

Controller-call results: `Ok`, `InvalidArgument`, `WrongRequest`, `QueueFull`, `NothingToLend`, `AlreadyLent`, `NotLent`.

Not copyable; single task.

## Intended use by VisionXController (Module 13, not implemented)

1. When `comm.hasMessage()`: `phone.handleMessage(m.type, m.data, m.length)`. On anything but `QueueFull`, `comm.releaseMessage()`.
2. On `ActionReady`:
   - map the action to a StateMachine event: CapturePhoto → `CaptureRequested`, SendPhoto → `TransferRequested`;
   - check it with `check()`/`handleEvent()`;
   - then `acceptAction` and start the work, or `rejectAction(NotAllowed / Busy / ...)`;
   - for GetStatus, build a `PhoneStatusSnapshot` from the managers' `status()` and call `reportStatus`.
3. When the real operation ends, call `completeAction` with the real result.
4. Every loop, move queued responses to CommunicationManager (lend → send → release / retry).
5. On a link change from CommunicationManager, call `resetSession()`.

## Open points and limitations

1. **Stored-photo transfer is blocked at integration.** StorageManager has no API to read a saved file, so the controller cannot load an `IMG_nnnnnn.jpg` to send. It needs a small read API in Module 8, a separate change not made here. PhoneLink's SendPhoto validation and responses are ready.
2. Transport and security are undecided (see above).
3. There is no photo listing command. The phone learns sequence numbers from CapturePhoto `Completed` responses. Listing could use StorageManager's paging later.
4. Whether a phone "take photo" should also send the photo is not decided. It can be done as CapturePhoto followed by SendPhoto.
5. There is no delivery acknowledgement for PhotoData (v1 of both layers).
6. The protocol is a proposal; the phone app must implement this layout.

Pending: transport; phone app; interoperability tests.
