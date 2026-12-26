// VisionX V1 - Module 24d: moving BleFraming frames through the link. See BleTransfer.h.
#include "BleTransfer.h"

#include <string.h>

#include "Util.h"

namespace visionx {
namespace ble {

SendReport sendFramedMessage(const uint8_t* message, size_t length, size_t maxFrame,
                             uint8_t counter, int attempts, uint8_t* frame, size_t frameCapacity,
                             IFrameSink& sink) {
  SendReport report = {SendResult::Invalid, frameCount(length, maxFrame), 0, 0};
  if (message == nullptr || report.frames == 0) {
    return report;
  }
  for (size_t i = 0; i < report.frames; ++i) {
    const size_t n = buildFrame(message, length, i, maxFrame, counter, frame, frameCapacity);
    if (n == 0) {
      report.result = SendResult::Invalid;
      return report;
    }
    bool sent = false;
    for (int attempt = 0; attempt < attempts && !sent; ++attempt) {
      if (!sink.linkUp()) {
        report.result = SendResult::LinkDown;
        return report;
      }
      sent = sink.sendFrame(frame, n);
      if (!sent) {
        sink.afterFailedAttempt();
      }
    }
    if (!sent) {
      report.result = sink.linkUp() ? SendResult::FrameFailed : SendResult::LinkDown;
      report.failedFrame = i;
      return report;
    }
    ++report.framesSent;
    if (i + 1 < report.frames) {
      sink.betweenFrames();
    }
  }
  report.result = SendResult::Sent;
  return report;
}

InboundWriter::InboundWriter() : dropped_(0) {
  scratch_.length = 0;
  scratch_.dropsBefore = 0;
}

bool InboundWriter::write(const uint8_t* data, size_t length, IInboundQueue& queue) {
  if (data == nullptr || length == 0 || length > sizeof(scratch_.data)) {
    dropped_.fetch_add(1, std::memory_order_relaxed);
    return false;
  }
  scratch_.length = static_cast<uint16_t>(length);
  scratch_.dropsBefore = dropped_.load(std::memory_order_relaxed);
  memcpy(scratch_.data, data, length);
  const bool queued = queue.tryPush(scratch_);
  secureZero(scratch_.data, length);
  if (!queued) {
    dropped_.fetch_add(1, std::memory_order_relaxed);
  }
  return queued;
}

InboundReader::InboundReader(uint8_t* buffer, size_t capacity)
    : reassembler_(buffer, capacity), seenDrops_(0) {}

// Counts only grow; compared as a wrapping difference.
bool InboundReader::newDrops(uint32_t dropped) {
  if (static_cast<int32_t>(dropped - seenDrops_) <= 0) {
    return false;
  }
  seenDrops_ = dropped;
  reassembler_.abandon();
  return true;
}

InboundResult InboundReader::take(const InboundFrame& frame) {
  InboundResult result;
  result.framesLost = newDrops(frame.dropsBefore);
  result.fed = reassembler_.feed(frame.data, frame.length);
  return result;
}

bool InboundReader::checkIdle(uint32_t droppedNow) {
  return newDrops(droppedNow);
}

void InboundReader::reset(uint32_t droppedNow) {
  reassembler_.reset();
  seenDrops_ = droppedNow;
}

}  // namespace ble
}  // namespace visionx
