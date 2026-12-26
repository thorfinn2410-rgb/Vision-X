// VisionX V1 - Module 24a: BLE message framing ("VXB2"). See BleFraming.h.
#include "BleFraming.h"

#include <string.h>

namespace visionx {
namespace ble {

Reassembler::Reassembler(uint8_t* buffer, size_t capacity)
    : buffer_(buffer),
      capacity_(capacity),
      length_(0),
      active_(false),
      counter_(0),
      nextIndex_(0),
      discarding_(false),
      discardCounter_(0) {}

void Reassembler::reset() {
  length_ = 0;
  active_ = false;
  nextIndex_ = 0;
  discarding_ = false;
}

void Reassembler::abandon() {
  if (active_) {
    const uint8_t counter = counter_;
    reset();
    discarding_ = true;
    discardCounter_ = counter;
  } else {
    reset();
  }
}

// Drops the partial message; later frames with this counter are Discarded.
FeedResult Reassembler::drop(FeedResult why, uint8_t counter) {
  reset();
  discarding_ = true;
  discardCounter_ = counter;
  return why;
}

FeedResult Reassembler::feed(const uint8_t* frame, size_t length) {
  if (frame == nullptr || length == 0) {
    abandon();
    return FeedResult::BadHeader;
  }
  const uint8_t head = frame[0];
  if ((head >> 4) != kFrameVersion) {
    abandon();
    return FeedResult::BadVersion;  // e.g. a version 1 sender
  }
  if (length < kFrameHeaderSize + 1 || (head & 0x0C) != 0) {
    abandon();
    return FeedResult::BadHeader;
  }
  const bool start = (head & kFlagStart) != 0;
  const bool end = (head & kFlagEnd) != 0;
  const uint8_t counter = frame[1];
  const uint32_t index = (static_cast<uint32_t>(frame[2]) << 8) | frame[3];
  if (start) {
    if (index != 0) {
      abandon();
      return FeedResult::BadHeader;
    }
    if (active_ && counter == counter_) {
      return drop(FeedResult::Duplicate, counter);  // this message's START again
    }
    reset();
    active_ = true;
    counter_ = counter;
  } else if (!active_) {
    if (discarding_ && counter == discardCounter_) {
      return FeedResult::Discarded;
    }
    discarding_ = true;  // its START is missing: the rest of it is discarded quietly
    discardCounter_ = counter;
    return FeedResult::OutOfSequence;
  } else if (counter != counter_) {
    abandon();
    return FeedResult::OutOfSequence;
  } else if (index > nextIndex_) {
    return drop(FeedResult::Missing, counter);
  } else if (index < nextIndex_) {
    return drop(FeedResult::Duplicate, counter);
  }
  const size_t payload = length - kFrameHeaderSize;
  if (payload > capacity_ - length_) {
    return drop(FeedResult::TooLarge, counter);
  }
  memcpy(buffer_ + length_, frame + kFrameHeaderSize, payload);
  length_ += payload;
  ++nextIndex_;
  if (end) {
    active_ = false;
    return FeedResult::Message;
  }
  return FeedResult::Partial;
}

size_t maxFrameForMtu(uint16_t mtu) {
  if (mtu < 23) {
    return kDefaultFrame;
  }
  const size_t payload = static_cast<size_t>(mtu) - 3;
  return payload < kMaxFrame ? payload : kMaxFrame;
}

size_t frameCount(size_t messageLength, size_t maxFrame) {
  if (messageLength == 0 || maxFrame <= kFrameHeaderSize) {
    return 0;
  }
  const size_t payload = maxFrame - kFrameHeaderSize;
  const size_t count = (messageLength + payload - 1) / payload;
  return count <= kMaxFragments ? count : 0;
}

size_t buildFrame(const uint8_t* message, size_t messageLength, size_t index, size_t maxFrame,
                  uint8_t counter, uint8_t* out, size_t outCapacity) {
  const size_t count = frameCount(messageLength, maxFrame);
  if (message == nullptr || out == nullptr || index >= count) {
    return 0;
  }
  const size_t payload = maxFrame - kFrameHeaderSize;
  const size_t offset = index * payload;
  const size_t n = (messageLength - offset < payload) ? messageLength - offset : payload;
  if (outCapacity < kFrameHeaderSize + n) {
    return 0;
  }
  uint8_t flags = 0;
  if (index == 0) {
    flags |= kFlagStart;
  }
  if (index + 1 == count) {
    flags |= kFlagEnd;
  }
  out[0] = static_cast<uint8_t>((kFrameVersion << 4) | flags);
  out[1] = counter;
  out[2] = static_cast<uint8_t>(index >> 8);
  out[3] = static_cast<uint8_t>(index & 0xFF);
  memcpy(out + kFrameHeaderSize, message + offset, n);
  return kFrameHeaderSize + n;
}

}  // namespace ble
}  // namespace visionx
