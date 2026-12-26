#pragma once
// VisionX V1 - Module 24a: BLE message framing ("VXB2", framing version 2).
//
// A GATT write or notification carries one frame; frames carry pieces of one
// message (UTF-8 JSON). The companion website implements the same rules
// (src/transport/ble/framing.ts); both are tested with the same vectors.
//
//   byte 0     (version << 4) | flags   version 2; flags: bit 0 START, bit 1 END;
//                                       bits 2-3 reserved (0)
//   byte 1     message counter          the same in every frame of one message
//   bytes 2-3  fragment index           big-endian; 0 in the START frame, then
//                                       +1 per frame (at most 65,536 frames)
//   4..n       payload                  at least 1 byte
//
// A message is the payloads from a START frame (index 0) to the next END
// frame, with consecutive indices (one frame can be both START and END).
// The receiver drops the partial message on: a continuation without its
// START or with another counter (OutOfSequence), an index ahead of the next
// one (Missing: a fragment was lost or arrives late), an index behind it or a
// repeated START (Duplicate), a reserved bit or a START with index != 0
// (BadHeader), another version, or a message longer than its buffer. Later
// frames of a message dropped this way are Discarded quietly (one error per
// message, not one per frame), until the next START.
//
// Version 1 (2-byte header, no index) is not accepted: it cannot show a lost
// middle frame. The Info characteristic reports "framing":2 so the website
// can refuse a firmware with another framing. Pure C++11, no heap.

#include <stddef.h>
#include <stdint.h>

namespace visionx {
namespace ble {

constexpr uint8_t kFrameVersion = 2;
constexpr uint8_t kFlagStart = 0x01;
constexpr uint8_t kFlagEnd = 0x02;
constexpr size_t kFrameHeaderSize = 4;
constexpr size_t kMaxFragments = 65536;  // 16-bit fragment index
// A frame is one ATT attribute value: at most 512 bytes (Bluetooth Core,
// Vol 3 Part F 3.2.9) and at most ATT_MTU - 3 in one write or notification.
// Both directions use the same limit, header included.
constexpr size_t kMaxFrame = 512;
constexpr size_t kDefaultFrame = 20;  // ATT_MTU 23, before any exchange

// The largest frame for a negotiated ATT_MTU: min(mtu - 3, kMaxFrame), or
// kDefaultFrame for an MTU below the 23-byte minimum.
size_t maxFrameForMtu(uint16_t mtu);

enum class FeedResult : uint8_t {
  Partial,        // stored; more frames follow
  Message,        // a complete message is in data()/length()
  BadHeader,      // shorter than 5 bytes, a reserved bit set, or a START with index != 0
  BadVersion,
  OutOfSequence,  // a continuation without its START, or another counter
  Missing,        // an index ahead of the next one: a fragment was lost or is late
  Duplicate,      // an index behind the next one, or the START of the message again
  TooLarge,       // the message does not fit the buffer
  Discarded,      // a later frame of a message already dropped (no new error)
};

class Reassembler {
 public:
  Reassembler(uint8_t* buffer, size_t capacity);

  FeedResult feed(const uint8_t* frame, size_t length);
  // The last complete message (valid after Message until the next feed()).
  const uint8_t* data() const { return buffer_; }
  size_t length() const { return length_; }
  bool inProgress() const { return active_; }
  // Forgets everything, including which message was dropped.
  void reset();
  // Drops the partial message (frames of it were lost elsewhere, e.g. a full
  // queue); its later frames are Discarded.
  void abandon();

 private:
  FeedResult drop(FeedResult why, uint8_t counter);

  uint8_t* buffer_;
  size_t capacity_;
  size_t length_;
  bool active_;
  uint8_t counter_;
  uint32_t nextIndex_;
  bool discarding_;
  uint8_t discardCounter_;
};

// Frames needed for a message with frames of at most maxFrame bytes;
// 0 when the message is empty, maxFrame leaves no room for payload, or the
// message would need more than kMaxFragments frames.
size_t frameCount(size_t messageLength, size_t maxFrame);

// Writes frame `index` of the message into out and returns its length, or 0
// if the arguments are invalid or out is too small.
size_t buildFrame(const uint8_t* message, size_t messageLength, size_t index, size_t maxFrame,
                  uint8_t counter, uint8_t* out, size_t outCapacity);

}  // namespace ble
}  // namespace visionx
