// VisionX V1 - Module 9: VisionX frame protocol v1 codec. Pure C++11.
#include "CommProtocol.h"
#include "Crc32.h"
#include "Util.h"

#include <string.h>

namespace visionx {
namespace commproto {

namespace {

// CRC over header bytes 0-15 and the payload.
uint32_t frameCrc(const uint8_t* header, const uint8_t* payload, size_t payloadLength) {
  uint32_t state = crc32Begin();
  state = crc32Update(state, header, 16);
  state = crc32Update(state, payload, payloadLength);
  return crc32End(state);
}

// The v1 rules that need no transfer context, shared by encoder and decoder:
// type and transferId non-zero, chunkIndex < chunkCount, and every chunk
// carries at least one byte except the single chunk of an empty message.
// Chunk sizes may differ (no equal-size rule).
CommResult checkHeaderFields(const FrameHeader& header) {
  if (header.type == 0) {
    return CommResult::InvalidType;
  }
  if (header.transferId == 0) {
    return CommResult::InvalidTransferId;
  }
  if (header.chunkCount == 0 || header.chunkIndex >= header.chunkCount) {
    return CommResult::InvalidChunk;
  }
  if (header.totalLength == 0) {
    if (header.chunkCount != 1 || header.payloadLength != 0) {
      return CommResult::InconsistentTransfer;
    }
  } else if (header.payloadLength == 0 || header.payloadLength > header.totalLength ||
             header.totalLength < header.chunkCount) {
    return CommResult::InconsistentTransfer;
  }
  return CommResult::Ok;
}

}  // namespace

// The shared implementation (lib/Common/Crc32.h), kept under the v1 names.
uint32_t crc32Begin() {
  return visionx::crc32Begin();
}

uint32_t crc32Update(uint32_t state, const uint8_t* data, size_t length) {
  return visionx::crc32Update(state, data, length);
}

uint32_t crc32End(uint32_t state) {
  return visionx::crc32End(state);
}

size_t encodeFrame(const FrameHeader& header, const uint8_t* payload, uint8_t* out,
                   size_t outCapacity) {
  // Every check before the first write: on failure out is untouched.
  if (out == nullptr || (payload == nullptr && header.payloadLength != 0)) {
    return 0;
  }
  if (checkHeaderFields(header) != CommResult::Ok) {
    return 0;  // a frame decodeFrame() would reject is never produced
  }
  const size_t frameLength = kHeaderSize + static_cast<size_t>(header.payloadLength);
  if (frameLength > outCapacity) {
    return 0;
  }
  out[0] = kMagic0;
  out[1] = kMagic1;
  out[2] = kVersion;
  out[3] = header.type;
  put16(out + 4, header.transferId);
  put16(out + 6, header.chunkIndex);
  put16(out + 8, header.chunkCount);
  put32(out + 10, header.totalLength);
  put16(out + 14, header.payloadLength);
  if (header.payloadLength != 0) {
    memcpy(out + kHeaderSize, payload, header.payloadLength);
  }
  put32(out + 16, frameCrc(out, out + kHeaderSize, header.payloadLength));
  return frameLength;
}

CommResult decodeFrame(const uint8_t* frame, size_t length, FrameHeader& header,
                       const uint8_t*& payload) {
  if (frame == nullptr || length < kHeaderSize) {
    return CommResult::FrameTooShort;
  }
  if (frame[0] != kMagic0 || frame[1] != kMagic1) {
    return CommResult::BadMagic;
  }
  if (frame[2] != kVersion) {
    return CommResult::UnsupportedVersion;
  }
  header.type = frame[3];
  header.transferId = get16(frame + 4);
  header.chunkIndex = get16(frame + 6);
  header.chunkCount = get16(frame + 8);
  header.totalLength = get32(frame + 10);
  header.payloadLength = get16(frame + 14);
  // Exact length first, so the CRC never reads beyond the frame.
  if (length - kHeaderSize != static_cast<size_t>(header.payloadLength)) {
    return CommResult::LengthMismatch;
  }
  payload = frame + kHeaderSize;
  if (frameCrc(frame, payload, header.payloadLength) != get32(frame + 16)) {
    return CommResult::CrcMismatch;
  }
  return checkHeaderFields(header);
}

CommResult frameLengthFromPrefix(const uint8_t* bytes, size_t available, size_t& frameLength) {
  if (bytes == nullptr || available < 16) {
    return CommResult::FrameTooShort;
  }
  if (bytes[0] != kMagic0 || bytes[1] != kMagic1) {
    return CommResult::BadMagic;
  }
  if (bytes[2] != kVersion) {
    return CommResult::UnsupportedVersion;
  }
  frameLength = kHeaderSize + static_cast<size_t>(get16(bytes + 14));
  return CommResult::Ok;
}

}  // namespace commproto
}  // namespace visionx
