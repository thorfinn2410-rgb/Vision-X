# CommunicationManager (Module 9)

The transport-independent message layer of VisionX:
- splits outgoing messages into frames of the proposed **VisionX protocol v1**;
- reassembles incoming frames into complete messages;
- tracks one outgoing and one incoming transfer, applies timeouts and reports errors.

| Part | State |
|---|---|
| Protocol codec (`CommProtocol.h/.cpp`) | Implemented; static source inspection only |
| Message core (`CommunicationManager.h/.cpp`) | Implemented; static source inspection only |
| Transport interface (`CommTransport.h`) | Defined; **no implementation exists** |
| Concrete transport (BLE / Wi-Fi) | **Not decided, not implemented** |
| Compilation | Compiled for `xiao_esp32s3` on 2026-10-27, as part of the firmware: no warnings with `-Wall -Wextra` |
| Host tests | `test/native/test_communication` (codec, CRC-32, chunking, reassembly, duplicates, ordering, backpressure, timeouts, link loss) over a test-only fake transport: passed (2026-10-27) |
| End-to-end transfer | **Not possible yet** (no transport); never tried |

**Not** this module's job:
- Radio lifecycle: Wi-Fi is owned by WiFiManager (Module 7); BLE is not assigned yet.
- Pairing, authentication, command meanings, what to send when: PhoneLink (Module 12) and VisionXController (Module 13).
- Capturing images or reading files: CameraManager and StorageManager.

No Arduino or ESP-IDF headers, no heap, no tasks, no Serial output, and no payload is ever logged.

## Transport decision: pending

`docs/ARCHITECTURE.md` leaves the link open ("BLE and/or Wi-Fi; decided later"), and no module or document records a choice. This module therefore **does not pick one**. It defines `ICommTransport` and works with whatever implements it. Options for the decision:

| Option | Notes |
|---|---|
| Wi-Fi + TCP or WebSocket (lwIP sockets / ESP-IDF components) | Must sit on top of WiFiManager, which owns the radio and refuses other `WiFi` lifecycle users. The adapter must not start or stop Wi-Fi. A stream transport needs `frameLengthFromPrefix()` to cut frames. |
| BLE (the framework bundles the Bluedroid-based `BLE` library) | Not assigned to any module yet. Frame size follows the negotiated MTU (`maxFrameSize()`). Service and characteristic layout are not defined. |
| Both | One adapter per link, one attached at a time (`attachTransport` replaces). |

Pending until then: the adapter itself, its frame-size figure, how it marshals library callbacks into the main loop, and **confidentiality/authentication**. This protocol has none, so it is only as private as the link (BLE pairing/encryption, WPA2 plus TLS, ...). Nothing here should be described as secure before that decision.

## Wire format: VisionX protocol v1 (proposed)

All multi-byte fields are **big-endian**. Frames are built and parsed byte by byte; no C++ struct is ever copied to or from the wire.

| Offset | Size | Field | Rule |
|---|---|---|---|
| 0 | 2 | magic | `0x56 0x58` ("VX") |
| 2 | 1 | version | `1`; anything else is rejected (`UnsupportedVersion`) |
| 3 | 1 | type | 1-255; 0 is invalid. Meaning belongs to the caller (PhoneLink); this layer keeps no registry |
| 4 | 2 | transferId | 1-65535; 0 is invalid. Same value in every chunk of one message |
| 6 | 2 | chunkIndex | 0 … chunkCount − 1 |
| 8 | 2 | chunkCount | 1-65535 |
| 10 | 4 | totalLength | message length in bytes |
| 14 | 2 | payloadLength | bytes of payload in this frame |
| 16 | 4 | crc32 | CRC-32 (IEEE 802.3: reflected poly `0xEDB88320`, init and final XOR `0xFFFFFFFF`) over **bytes 0-15 followed by the payload** |
| 20 | n | payload | `payloadLength` bytes |

Each frame is exactly `20 + payloadLength` bytes. `decodeFrame()` checks, in this order:
1. at least 20 bytes;
2. magic, then version;
3. exact length;
4. CRC (only then are the remaining fields trusted);
5. type ≠ 0 and transferId ≠ 0;
6. chunkCount ≥ 1 and chunkIndex < chunkCount;
7. lengths:
   - an empty message is exactly one chunk with an empty payload;
   - otherwise each chunk carries ≥ 1 byte, payloadLength ≤ totalLength, and totalLength ≥ chunkCount.

No delimiter scanning: the length is always known from the header.

`encodeFrame()` enforces the same rules 5-7 (one shared check) together with its pointer and capacity checks, all before writing. On any violation it returns 0 and leaves the output buffer untouched, so the encoder never produces a frame the decoder would reject.

**Chunk sizes.** A v1 sender makes every chunk full except the last (this implementation does). A v1 receiver does **not** require equal chunk sizes: it accepts any in-order sequence in which every chunk has ≥ 1 byte (except the empty message), every chunk leaves room for ≥ 1 byte per remaining chunk, and the last chunk completes `totalLength` exactly. Offsets therefore come from the bytes received so far, never from `chunkIndex × size`.

**CRC limits:** CRC-32 detects accidental corruption (all burst errors up to 32 bits, most others). It is **not** authentication: anyone can compute it, and it gives no protection against deliberate modification.

**Versioning:** a receiver accepts only versions it implements, and v1 accepts only 1. Any layout change needs a new version number.

## Chunking and limits

- **Sending:** the chunk payload size is fixed at `send()` time as `min(transport.maxFrameSize(), kMaxFrameSize) − 20`, where `kMaxFrameSize` = 1044, so 1-1024 bytes. Every chunk is full except the last, and an empty message is one empty chunk. At most 65,535 chunks: about 64 MiB at 1,024-byte chunks, about 14 MiB with a 247-byte BLE MTU. Longer messages give `MessageTooLarge`. If the transport cannot carry at least 21 bytes: `FrameTooLarge`. No BLE MTU is assumed.
- **Receiving:** at most `rxCapacity` bytes per message (the buffer given to `begin()`); a longer `totalLength` is rejected on its first chunk with `MessageTooLarge`. Frame size is not otherwise limited by the receiver.
- **Arithmetic:** all lengths and offsets are range-checked before use. The receive offset never exceeds `totalLength ≤ rxCapacity`, and the send offset is below `65535 × 1024`.

## Reassembly (incoming)

One transfer at a time, into the caller's buffer. Chunks must arrive **in order**, as the candidate links (BLE GATT, TCP, WebSocket) deliver them.

| Situation | Result | State |
|---|---|---|
| malformed frame (any `decodeFrame` error) | that error | unchanged |
| a completed message is still pending | `ReceiverBusy` | unchanged (the pending message is never overwritten) |
| no transfer active, `transferId` = last completed one on this link | `DuplicateIgnored` | unchanged |
| no transfer active, chunkIndex ≠ 0 | `OutOfOrder` | unchanged |
| no transfer active, totalLength > rxCapacity | `MessageTooLarge` | unchanged |
| no transfer active, chunk 0 | `Ok` / `MessageComplete` | transfer starts |
| active, different transferId | `ReceiverBusy` | active transfer untouched (no overlapping transfers) |
| active, type / totalLength / chunkCount differ | `InconsistentTransfer` | transfer dropped |
| active, chunkIndex below the next expected | `DuplicateIgnored` | unchanged (content not compared) |
| active, chunkIndex above the next expected | `OutOfOrder` | transfer dropped (a chunk was lost) |
| next chunk does not fit: the last chunk must fill exactly; earlier chunks must leave ≥ 1 byte per remaining chunk | `InconsistentTransfer` | transfer dropped |
| next chunk fits | `Ok`, or `MessageComplete` for the last | stored |

- No byte is written outside `rxBuffer[0 .. totalLength)`.
- A message is exposed only after its last chunk filled it exactly.
- A partial transfer is dropped after `kReassemblyTimeoutMs` (5 s) without a new chunk, checked in `update()` with wrap-safe `uint32_t(now − last)`. It is also dropped when the link changes.
- **Duplicate detection:** only the most recently completed `transferId` per link is remembered. A sender must not reuse the id of its previous message on the same link. Detection restarts with every new link, because a peer may restart its ids.

**Completed message ownership:** `hasMessage()`, then `message()` returns `{type, transferId, data, length}`, with `data` pointing into the caller's receive buffer. It stays valid until `releaseMessage()`, `end()` or `begin()`, or until its link ends (see **Link changes**), and must not be held across another call into CommunicationManager. No receive overwrites it while it is pending: further frames get `ReceiverBusy`. Consume it promptly; the sender's frames are refused meanwhile.

## Outgoing transfers

- `send(type, data, length, nowMs)` validates and accepts the message: `Ok` and state `Sending`. Only one at a time: another `send()` while sending gets `Busy`, and the active transfer is untouched.
- **Buffer borrow:** `data` is not copied as a whole. It must stay valid and unchanged until the state leaves `Sending`, that is `Sent`, `Failed`, or `cancelSend()`. Each chunk is copied into a 1,044-byte internal frame buffer when its frame is built, and that buffer is what the transport receives. Camera frames and file data never need a second full-size copy, but the caller must keep a camera frame or file buffer until the transfer ends.
- `update()` hands up to 8 frames per call to the transport, in order:

  | Transport answer | Effect |
  |---|---|
  | `Sent` | next chunk |
  | `Busy` | the same frame is offered again on the next `update()`; no spinning. After `kSendStallTimeoutMs` (5 s) without progress the transfer fails with `Timeout` |
  | `Failed` | the transfer fails with `TransportFailed` |
  | frame bigger than the current `maxFrameSize()` | the transfer fails with `FrameTooLarge` |

- **States:** `Sending` → `Sent` when **every frame was taken by the transport**. That is local hand-over, **not delivery**: v1 has no acknowledgement or retransmission, so end-to-end receipt is never claimed. Any failure → `Failed`, with the reason in `outgoingError`; the borrow ends there too.
- Transfer ids count 1 … 65535, then wrap to 1.

## Transport contract (`ICommTransport`)

| Method | Contract |
|---|---|
| `isReady()` | a peer link exists now |
| `linkGeneration()` | changes whenever a new link replaces the old one (e.g. a connect counter) |
| `maxFrameSize()` | largest complete frame one `sendFrame()` may carry on this link |
| `sendFrame(frame, length)` | `Sent` (taken; copied or transmitted before returning, pointer not kept), `Busy` (nothing taken, try later), `Failed` (permanent for this link) |

Incoming data is pushed by the adapter with `receiveFrame(frame, length, nowMs)`, one complete frame per call, from the main loop. A stream transport cuts frames with `commproto::frameLengthFromPrefix()`. On `BadMagic`/`UnsupportedVersion` the stream is out of sync and the adapter must drop the connection.

- **Ownership:** `attachTransport(t)` does not take ownership; `t` must outlive the attachment. `attachTransport(nullptr)` detaches.
- **Link changes:** attaching a different transport, a changed `linkGeneration()`, or `isReady()` going false all end the old link, and each one increments `status().linkChanges` (wraps; not reset by `begin()`), so a caller can see a reconnect that happened between two of its checks. An outgoing transfer fails with `TransportLost` (its borrow ends), a partial incoming transfer is dropped, and duplicate tracking restarts. A completed message not yet consumed is discarded too (counted in `status().staleMessagesDropped`; the buffer is not cleared, only overwritten by a later accepted frame). So nothing from an old link, whether part of a transfer or a finished message, is handed to the caller as data from the new link. **Adapter contract:** report a new `linkGeneration()` for every new connection, and never deliver data received on an old connection after reporting the new value; CommunicationManager can only separate links by that value.
- **Without a transport:** `send()` returns `NoTransport` or `TransportNotReady`, and `receiveFrame()` rejects the frame the same way.

## Public API

```cpp
CommunicationManager();                                   // no hardware access
CommResult begin(uint8_t* rxBuffer, size_t rxCapacity);   // caller-owned receive buffer (borrowed until end())
void end();
void attachTransport(ICommTransport* transport);          // not owned; nullptr detaches
CommResult send(uint8_t type, const uint8_t* data, size_t length, uint32_t nowMs);
CommResult cancelSend();
CommResult receiveFrame(const uint8_t* frame, size_t length, uint32_t nowMs);
void update(uint32_t nowMs);                               // every loop
bool hasMessage() const;
CommMessage message() const;
CommResult releaseMessage();
CommStatus status() const;
```

Not copyable. **Not thread-safe:** one task (the main loop). A transport adapter whose library calls back from other tasks must queue events and feed them in from the main loop.

`begin()` resets both transfers, the pending message and the counters, and ends a borrow without failing it. `end()` does the same and also detaches the transport. Both keep nothing that points into caller memory.

### Results (`CommResult`)

Successes: `Ok`, `MessageComplete`, `DuplicateIgnored` (`isSuccess()`). Failures:

| Group | Values |
|---|---|
| Usage | `NotInitialized`, `InvalidArgument` (also `cancelSend()` / `releaseMessage()` with nothing to cancel or release), `NoTransport`, `TransportNotReady`, `Busy`, `MessageTooLarge`, `FrameTooLarge` |
| Malformed frames | `FrameTooShort`, `BadMagic`, `UnsupportedVersion`, `InvalidType`, `InvalidTransferId`, `LengthMismatch`, `CrcMismatch`, `InvalidChunk`, `InconsistentTransfer` |
| Transfer state | `ReceiverBusy`, `OutOfOrder`, `Timeout`, `TransportFailed`, `TransportLost`, `Cancelled` |

### Status (`CommStatus`)

Every field is set on every call.

| Field | Meaning |
|---|---|
| `initialized`, `transportAttached`, `transportReady` | as of the last check |
| `outgoingState`, `outgoingError`, `outgoingTransferId`, `outgoingChunksSent`, `outgoingChunkCount` | outgoing transfer |
| `incomingActive`, `incomingTransferId`, `incomingChunksReceived`, `incomingChunkCount` | incoming transfer |
| `messagePending` | a completed message waits; the receive buffer is full |
| `lastRejectReason` | last rejected frame or dropped transfer |
| `framesSent`, `framesReceived`, `framesRejected`, `duplicatesIgnored`, `messagesSent`, `messagesReceived`, `incomingAborted`, `incomingTimeouts`, `outgoingFailures` | counters; saturating; reset by `begin()` |

## Memory

| Item | Size | Lifetime |
|---|---|---|
| Object | about 1.1 KB, mostly the 1,044-byte frame buffer | — |
| Receive buffer | caller-owned, size of the largest accepted incoming message | `begin()` … `end()` |
| Outgoing data | borrowed, never copied as a whole | while `Sending` |

There are no heap allocations and no per-frame allocation. The CRC uses a 16-entry table (64 bytes). PSRAM buffers are fine for this layer (plain CPU copies); whether a concrete transport accepts PSRAM pointers is that adapter's concern.

## Integration

- **WiFiManager (7):** a future Wi-Fi adapter uses the network WiFiManager provides. It never starts, stops or reconfigures Wi-Fi, and never uses the Arduino `WiFi` lifecycle. A Wi-Fi connection does not by itself provide a server, socket or peer.
- **StorageManager (8) / CameraManager (6):** VisionXController passes their buffers (camera frame, or file data it read) to `send()` and keeps them valid until `Sent`/`Failed`. This module never touches them.
- **PhoneLink (12):** defines message types and payload formats, pairing and session rules on top of this layer.
- **VisionXController (13):** calls `update()` every loop, consumes messages, decides what to send.

## Remaining limitations and open points

1. No transport, so no end-to-end path yet. The decision and the adapter are pending (see above).
2. No acknowledgement or retransmission; `Sent` is local only. If reliability is needed it must be specified, in PhoneLink or a protocol v2.
3. No confidentiality or authentication in the protocol; this depends on the chosen link.
4. One incoming and one outgoing transfer at a time. A pending completed message blocks reception until it is released.
5. In-order delivery is required; a lost chunk drops the transfer (`OutOfOrder`), and recovery is the sender's business.
6. Duplicate detection covers only the immediately preceding message per link, and duplicate chunk content is not compared.
7. The protocol is a proposal; the phone side must implement the same layout.
8. Timeouts (5 s / 5 s) and 8 frames per update are untuned.

Pending: transport decision and adapter; on-device and end-to-end tests.

## 1.5.0 (2026-12-16)

The CRC-32 table and loop moved to `lib/Common/Crc32.h` (shared with StorageManager's media CRCs). `commproto::crc32Begin/Update/End` keep their signatures and delegate to it; the wire format is unchanged and `test_communication` passes unchanged.
