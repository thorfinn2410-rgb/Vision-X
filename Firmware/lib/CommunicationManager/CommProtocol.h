// VisionX V1 - Module 9: VisionX frame protocol, version 1 (proposed).
//
// Pure C++11, no Arduino or ESP-IDF headers: the codec is independent of the
// radio that will carry it. Frame layout (all multi-byte fields big-endian):
//
//   offset size field
//    0     2    magic          'V' 'X' (0x56 0x58)
//    2     1    version        1
//    3     1    type           message type, 1-255 (0 is invalid); meaning defined by the
//                              caller (PhoneLink), not by this layer
//    4     2    transferId     1-65535 (0 is invalid); same for every chunk of one message
//    6     2    chunkIndex     0 .. chunkCount-1
//    8     2    chunkCount     1-65535
//   10     4    totalLength    message length in bytes (all chunks together)
//   14     2    payloadLength  bytes of payload in this frame
//   16     4    crc32          CRC-32 (IEEE 802.3) over bytes 0-15 and the payload
//   20     n    payload        payloadLength bytes
//
// A frame is exactly 20 + payloadLength bytes. The CRC detects accidental
// corruption only: it is not authentication, and the protocol provides no
// confidentiality.
#pragma once

#include <stddef.h>
#include <stdint.h>

namespace visionx {

// Results of the protocol layer and of CommunicationManager. Values from Ok to
// DuplicateIgnored are successes; everything after them is a failure.
enum class CommResult : uint8_t {
  Ok,                  // done / accepted
  MessageComplete,     // the frame completed an incoming message
  DuplicateIgnored,    // a repeated chunk or message, dropped without changing state
  // Usage
  NotInitialized,      // begin() has not succeeded
  InvalidArgument,     // null pointer with a non-zero length, zero capacity, nothing to cancel/release
  NoTransport,         // no transport attached
  TransportNotReady,   // the attached transport reports no usable link
  Busy,                // an outgoing transfer is already in progress
  MessageTooLarge,     // longer than the receive buffer, or needs more than 65535 chunks
  FrameTooLarge,       // the transport's frame capacity is too small, or shrank mid-transfer
  // Malformed frames (nothing changes)
  FrameTooShort,       // fewer than 20 bytes
  BadMagic,
  UnsupportedVersion,
  InvalidType,         // type 0
  InvalidTransferId,   // transferId 0
  LengthMismatch,      // frame length != 20 + payloadLength
  CrcMismatch,
  InvalidChunk,        // chunkCount 0, or chunkIndex >= chunkCount
  InconsistentTransfer,  // impossible lengths, or a chunk that does not fit its transfer
  // Transfer state
  ReceiverBusy,        // a completed message is waiting, or another transfer is in progress
  OutOfOrder,          // a chunk other than the next expected one
  Timeout,             // incoming transfer stalled, or outgoing transfer blocked too long
  TransportFailed,     // the transport rejected a frame permanently
  TransportLost,       // the link went away or was replaced (detach, not ready, new generation)
  Cancelled,           // the outgoing transfer was stopped by cancelSend()
};

inline bool isSuccess(CommResult r) {
  return r == CommResult::Ok || r == CommResult::MessageComplete ||
         r == CommResult::DuplicateIgnored;
}

namespace commproto {

constexpr uint8_t kMagic0 = 0x56;  // 'V'
constexpr uint8_t kMagic1 = 0x58;  // 'X'
constexpr uint8_t kVersion = 1;
constexpr size_t kHeaderSize = 20;
constexpr size_t kMaxPayload = 65535;  // payloadLength is 16 bits

// Decoded header fields (not a wire image: never copied to or from bytes).
struct FrameHeader {
  uint8_t type;
  uint16_t transferId;
  uint16_t chunkIndex;
  uint16_t chunkCount;
  uint32_t totalLength;
  uint16_t payloadLength;
};

// CRC-32 (IEEE 802.3, reflected polynomial 0xEDB88320). Start with
// crc32Begin(), feed any number of blocks, finish with crc32End().
uint32_t crc32Begin();
uint32_t crc32Update(uint32_t state, const uint8_t* data, size_t length);
uint32_t crc32End(uint32_t state);

// Writes header + payload into out. header.payloadLength must equal the
// payload size; payload may be null only when it is 0. The header must obey
// the same context-free rules decodeFrame() enforces (type and transferId
// non-zero, chunkIndex < chunkCount, consistent lengths). Returns the frame
// length, or 0 if any argument is invalid or out is too small (nothing
// written in that case).
size_t encodeFrame(const FrameHeader& header, const uint8_t* payload, uint8_t* out,
                   size_t outCapacity);

// Validates one complete frame of exactly length bytes (structure, CRC, and the
// rules that need no transfer context, see README) and decodes it. On Ok,
// payload points into frame (valid as long as frame is). On failure header
// and payload are unspecified.
CommResult decodeFrame(const uint8_t* frame, size_t length, FrameHeader& header,
                       const uint8_t*& payload);

// For byte-stream transports: from the first `available` bytes of a stream,
// reports the total length of the frame that starts there. Needs at least 16
// bytes (through payloadLength); checks magic and version only.
// Ok: frameLength set. FrameTooShort: read more bytes first. BadMagic /
// UnsupportedVersion: the stream is out of sync (the adapter must drop it).
CommResult frameLengthFromPrefix(const uint8_t* bytes, size_t available, size_t& frameLength);

}  // namespace commproto
}  // namespace visionx
