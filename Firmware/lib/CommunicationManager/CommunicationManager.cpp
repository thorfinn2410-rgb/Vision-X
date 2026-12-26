// VisionX V1 - Module 9: CommunicationManager. Pure C++11, no hardware access.
#include "CommunicationManager.h"
#include "Util.h"

#include <string.h>

namespace visionx {

constexpr size_t CommunicationManager::kMaxFrameSize;
constexpr uint32_t CommunicationManager::kReassemblyTimeoutMs;
constexpr uint32_t CommunicationManager::kSendStallTimeoutMs;
constexpr uint8_t CommunicationManager::kMaxFramesPerUpdate;


CommunicationManager::CommunicationManager()
    : initialized_(false),
      transport_(nullptr),
      transportReady_(false),
      generationKnown_(false),
      generation_(0),
      rxBuffer_(nullptr),
      rxCapacity_(0),
      incomingActive_(false),
      incomingType_(0),
      incomingId_(0),
      incomingCount_(0),
      incomingNext_(0),
      incomingTotal_(0),
      incomingReceived_(0),
      lastRxMs_(0),
      messagePending_(false),
      pendingType_(0),
      pendingId_(0),
      pendingLength_(0),
      lastCompletedValid_(false),
      lastCompletedId_(0),
      outgoingState_(CommOutgoingState::Idle),
      outgoingError_(CommResult::Ok),
      txData_(nullptr),
      txLength_(0),
      txType_(0),
      txId_(0),
      txChunkCount_(0),
      txChunksSent_(0),
      txChunkPayload_(0),
      lastTxProgressMs_(0),
      nextTransferId_(1),
      framePrepared_(false),
      frameLength_(0),
      frameBuffer_(),
      lastRejectReason_(CommResult::Ok),
      framesSent_(0),
      framesReceived_(0),
      framesRejected_(0),
      duplicatesIgnored_(0),
      messagesSent_(0),
      messagesReceived_(0),
      incomingAborted_(0),
      incomingTimeouts_(0),
      outgoingFailures_(0),
      linkChanges_(0),
      staleMessagesDropped_(0) {}

CommResult CommunicationManager::begin(uint8_t* rxBuffer, size_t rxCapacity) {
  resetTransfers();
  lastRejectReason_ = CommResult::Ok;
  framesSent_ = 0;
  framesReceived_ = 0;
  framesRejected_ = 0;
  duplicatesIgnored_ = 0;
  messagesSent_ = 0;
  messagesReceived_ = 0;
  incomingAborted_ = 0;
  incomingTimeouts_ = 0;
  outgoingFailures_ = 0;
  staleMessagesDropped_ = 0;  // linkChanges_ is deliberately not reset (see CommStatus)
  nextTransferId_ = 1;
  if (rxBuffer == nullptr || rxCapacity == 0) {
    initialized_ = false;
    rxBuffer_ = nullptr;
    rxCapacity_ = 0;
    return CommResult::InvalidArgument;
  }
  rxBuffer_ = rxBuffer;
  rxCapacity_ = rxCapacity;
  initialized_ = true;
  generationKnown_ = false;  // take the current link as the baseline
  checkLink();
  return CommResult::Ok;
}

void CommunicationManager::end() {
  resetTransfers();
  transport_ = nullptr;
  transportReady_ = false;
  generationKnown_ = false;
  rxBuffer_ = nullptr;
  rxCapacity_ = 0;
  initialized_ = false;
}

void CommunicationManager::attachTransport(ICommTransport* transport) {
  if (transport == transport_) {
    return;
  }
  handleLinkLost();  // nothing of the previous link carries over
  transport_ = transport;
  transportReady_ = false;
  generationKnown_ = false;
  checkLink();
}

CommResult CommunicationManager::send(uint8_t type, const uint8_t* data, size_t length,
                                      uint32_t nowMs) {
  if (!initialized_) {
    return CommResult::NotInitialized;
  }
  if (type == 0) {
    return CommResult::InvalidType;
  }
  if (data == nullptr && length != 0) {
    return CommResult::InvalidArgument;
  }
  if (outgoingState_ == CommOutgoingState::Sending) {
    return CommResult::Busy;  // the active transfer is untouched
  }
  checkLink();
  if (transport_ == nullptr) {
    return CommResult::NoTransport;
  }
  if (!transportReady_) {
    return CommResult::TransportNotReady;
  }

  size_t maxFrame = transport_->maxFrameSize();
  if (maxFrame > kMaxFrameSize) {
    maxFrame = kMaxFrameSize;
  }
  if (maxFrame <= commproto::kHeaderSize) {
    return CommResult::FrameTooLarge;  // not even one payload byte fits
  }
  const size_t chunkPayload = maxFrame - commproto::kHeaderSize;  // 1-1024
  const size_t chunks = (length == 0) ? 1 : (length - 1) / chunkPayload + 1;
  if (chunks > 0xFFFFu) {
    return CommResult::MessageTooLarge;  // chunkCount is 16 bits
  }
  // Hence length <= 65535 * 1024 bytes, which also fits the 32-bit totalLength.

  txData_ = data;
  txLength_ = length;
  txType_ = type;
  txId_ = nextTransferId_;
  nextTransferId_ = (nextTransferId_ == 0xFFFFu) ? 1 : static_cast<uint16_t>(nextTransferId_ + 1);
  txChunkCount_ = static_cast<uint16_t>(chunks);
  txChunksSent_ = 0;
  txChunkPayload_ = chunkPayload;
  lastTxProgressMs_ = nowMs;
  framePrepared_ = false;
  frameLength_ = 0;
  outgoingError_ = CommResult::Ok;
  outgoingState_ = CommOutgoingState::Sending;
  return CommResult::Ok;
}

CommResult CommunicationManager::cancelSend() {
  if (outgoingState_ != CommOutgoingState::Sending) {
    return CommResult::InvalidArgument;  // nothing in progress
  }
  failOutgoing(CommResult::Cancelled);
  return CommResult::Ok;
}

CommResult CommunicationManager::receiveFrame(const uint8_t* frame, size_t length,
                                              uint32_t nowMs) {
  if (!initialized_) {
    return reject(CommResult::NotInitialized);
  }
  checkLink();
  if (transport_ == nullptr) {
    return reject(CommResult::NoTransport);
  }
  if (!transportReady_) {
    return reject(CommResult::TransportNotReady);
  }

  // Everything that needs no transfer context is checked before any state changes.
  commproto::FrameHeader h;
  const uint8_t* payload = nullptr;
  const CommResult decoded = commproto::decodeFrame(frame, length, h, payload);
  if (decoded != CommResult::Ok) {
    return reject(decoded);
  }
  if (messagePending_) {
    return reject(CommResult::ReceiverBusy);  // the pending message is never overwritten
  }

  if (incomingActive_) {
    if (h.transferId != incomingId_) {
      return reject(CommResult::ReceiverBusy);  // the active transfer is not disturbed
    }
    if (h.type != incomingType_ || h.totalLength != incomingTotal_ ||
        h.chunkCount != incomingCount_) {
      abortIncoming(CommResult::InconsistentTransfer);
      return reject(CommResult::InconsistentTransfer);
    }
    if (h.chunkIndex < incomingNext_) {
      saturatingIncrement(duplicatesIgnored_);  // already stored; content not compared
      return CommResult::DuplicateIgnored;
    }
    if (h.chunkIndex > incomingNext_) {
      abortIncoming(CommResult::OutOfOrder);  // a chunk was lost: cannot complete in order
      return reject(CommResult::OutOfOrder);
    }
  } else {
    if (lastCompletedValid_ && h.transferId == lastCompletedId_) {
      saturatingIncrement(duplicatesIgnored_);  // repeat of the message just completed
      return CommResult::DuplicateIgnored;
    }
    if (h.chunkIndex != 0) {
      return reject(CommResult::OutOfOrder);  // start of the transfer was missed
    }
    if (static_cast<uint64_t>(h.totalLength) > static_cast<uint64_t>(rxCapacity_)) {
      return reject(CommResult::MessageTooLarge);
    }
    incomingActive_ = true;
    incomingType_ = h.type;
    incomingId_ = h.transferId;
    incomingCount_ = h.chunkCount;
    incomingTotal_ = h.totalLength;
    incomingNext_ = 0;
    incomingReceived_ = 0;
  }

  // h.chunkIndex == incomingNext_. incomingReceived_ <= incomingTotal_ <= rxCapacity_.
  const size_t remaining = static_cast<size_t>(incomingTotal_) - incomingReceived_;
  const size_t chunkLength = h.payloadLength;
  const bool last = static_cast<uint32_t>(h.chunkIndex) + 1u == h.chunkCount;
  const size_t chunksAfter =
      static_cast<size_t>(h.chunkCount) - static_cast<size_t>(h.chunkIndex) - 1u;
  const bool fits = last ? (chunkLength == remaining)
                         : (chunkLength <= remaining && remaining - chunkLength >= chunksAfter);
  if (!fits) {
    abortIncoming(CommResult::InconsistentTransfer);
    return reject(CommResult::InconsistentTransfer);
  }
  if (chunkLength != 0) {
    memcpy(rxBuffer_ + incomingReceived_, payload, chunkLength);
  }
  incomingReceived_ += chunkLength;
  ++incomingNext_;
  lastRxMs_ = nowMs;
  saturatingIncrement(framesReceived_);
  if (!last) {
    return CommResult::Ok;
  }

  messagePending_ = true;
  pendingType_ = incomingType_;
  pendingId_ = incomingId_;
  pendingLength_ = incomingReceived_;
  lastCompletedValid_ = true;
  lastCompletedId_ = incomingId_;
  incomingActive_ = false;
  incomingType_ = 0;
  incomingId_ = 0;
  incomingCount_ = 0;
  incomingNext_ = 0;
  incomingTotal_ = 0;
  incomingReceived_ = 0;
  saturatingIncrement(messagesReceived_);
  return CommResult::MessageComplete;
}

void CommunicationManager::update(uint32_t nowMs) {
  if (!initialized_) {
    return;
  }
  checkLink();
  if (incomingActive_ && static_cast<uint32_t>(nowMs - lastRxMs_) >= kReassemblyTimeoutMs) {
    abortIncoming(CommResult::Timeout);
  }
  pumpOutgoing(nowMs);
}

bool CommunicationManager::hasMessage() const {
  return messagePending_;
}

CommMessage CommunicationManager::message() const {
  CommMessage m;
  m.type = messagePending_ ? pendingType_ : 0;
  m.transferId = messagePending_ ? pendingId_ : 0;
  m.length = messagePending_ ? pendingLength_ : 0;
  m.data = (messagePending_ && pendingLength_ != 0) ? rxBuffer_ : nullptr;
  return m;
}

CommResult CommunicationManager::releaseMessage() {
  if (!messagePending_) {
    return CommResult::InvalidArgument;  // nothing to release
  }
  messagePending_ = false;
  pendingType_ = 0;
  pendingId_ = 0;
  pendingLength_ = 0;
  return CommResult::Ok;
}

CommStatus CommunicationManager::status() const {
  CommStatus s;
  s.initialized = initialized_;
  s.transportAttached = transport_ != nullptr;
  s.transportReady = transport_ != nullptr && transportReady_;
  s.outgoingState = outgoingState_;
  s.outgoingError = outgoingError_;
  s.outgoingTransferId = txId_;
  s.outgoingChunksSent = txChunksSent_;
  s.outgoingChunkCount = txChunkCount_;
  s.incomingActive = incomingActive_;
  s.incomingTransferId = incomingId_;
  s.incomingChunksReceived = incomingNext_;
  s.incomingChunkCount = incomingCount_;
  s.messagePending = messagePending_;
  s.lastRejectReason = lastRejectReason_;
  s.framesSent = framesSent_;
  s.framesReceived = framesReceived_;
  s.framesRejected = framesRejected_;
  s.duplicatesIgnored = duplicatesIgnored_;
  s.messagesSent = messagesSent_;
  s.messagesReceived = messagesReceived_;
  s.incomingAborted = incomingAborted_;
  s.incomingTimeouts = incomingTimeouts_;
  s.outgoingFailures = outgoingFailures_;
  s.linkChanges = linkChanges_;
  s.staleMessagesDropped = staleMessagesDropped_;
  return s;
}

// Polls the transport. A different linkGeneration(), or ready -> not ready,
// ends the previous link: its transfers are dropped.
void CommunicationManager::checkLink() {
  if (transport_ == nullptr) {
    transportReady_ = false;
    return;
  }
  const bool ready = transport_->isReady();
  const uint32_t generation = transport_->linkGeneration();
  if ((generationKnown_ && generation != generation_) || (transportReady_ && !ready)) {
    handleLinkLost();
  }
  generation_ = generation;
  generationKnown_ = true;
  transportReady_ = ready;
}

// The link this state belongs to is gone: an outgoing transfer fails, a
// partial incoming one is dropped, a completed message not yet consumed is
// discarded (it came from the old link and must not reach the new session),
// and duplicate detection restarts (the peer may restart its transfer ids).
// The receive buffer itself is not cleared; see CommMessage.
void CommunicationManager::handleLinkLost() {
  ++linkChanges_;  // wraps; callers compare for inequality only
  if (outgoingState_ == CommOutgoingState::Sending) {
    failOutgoing(CommResult::TransportLost);
  }
  if (incomingActive_) {
    abortIncoming(CommResult::TransportLost);
  }
  if (messagePending_) {
    messagePending_ = false;
    pendingType_ = 0;
    pendingId_ = 0;
    pendingLength_ = 0;
    lastRejectReason_ = CommResult::TransportLost;
    saturatingIncrement(staleMessagesDropped_);
  }
  lastCompletedValid_ = false;
  lastCompletedId_ = 0;
}

void CommunicationManager::abortIncoming(CommResult reason) {
  incomingActive_ = false;
  incomingType_ = 0;
  incomingId_ = 0;
  incomingCount_ = 0;
  incomingNext_ = 0;
  incomingTotal_ = 0;
  incomingReceived_ = 0;
  lastRejectReason_ = reason;
  if (reason == CommResult::Timeout) {
    saturatingIncrement(incomingTimeouts_);
  } else {
    saturatingIncrement(incomingAborted_);
  }
}

// Ends the borrow of the caller's buffer.
void CommunicationManager::failOutgoing(CommResult reason) {
  outgoingState_ = CommOutgoingState::Failed;
  outgoingError_ = reason;
  txData_ = nullptr;
  txLength_ = 0;
  framePrepared_ = false;
  frameLength_ = 0;
  saturatingIncrement(outgoingFailures_);
}

// Hands frames to the transport in order, at most kMaxFramesPerUpdate per
// call. A frame the transport refuses with Busy stays prepared and is offered
// again on the next update(); after kSendStallTimeoutMs without progress the
// transfer fails.
void CommunicationManager::pumpOutgoing(uint32_t nowMs) {
  if (outgoingState_ != CommOutgoingState::Sending) {
    return;
  }
  if (transport_ == nullptr || !transportReady_) {
    failOutgoing(CommResult::TransportLost);
    return;
  }
  for (uint8_t sentNow = 0; sentNow < kMaxFramesPerUpdate; ++sentNow) {
    if (!framePrepared_) {
      // txChunksSent_ < txChunkCount_ <= 65535 and txChunkPayload_ <= 1024,
      // so the offset fits easily and is <= txLength_.
      const size_t offset = static_cast<size_t>(txChunksSent_) * txChunkPayload_;
      const size_t remaining = txLength_ - offset;
      const size_t chunkLength = (remaining < txChunkPayload_) ? remaining : txChunkPayload_;
      commproto::FrameHeader h;
      h.type = txType_;
      h.transferId = txId_;
      h.chunkIndex = txChunksSent_;
      h.chunkCount = txChunkCount_;
      h.totalLength = static_cast<uint32_t>(txLength_);
      h.payloadLength = static_cast<uint16_t>(chunkLength);
      frameLength_ = commproto::encodeFrame(h, (chunkLength != 0) ? txData_ + offset : nullptr,
                                            frameBuffer_, sizeof(frameBuffer_));
      if (frameLength_ == 0) {
        failOutgoing(CommResult::FrameTooLarge);
        return;
      }
      framePrepared_ = true;
    }
    if (frameLength_ > transport_->maxFrameSize()) {
      failOutgoing(CommResult::FrameTooLarge);  // the link's capacity shrank mid-transfer
      return;
    }
    const TransportSendResult result = transport_->sendFrame(frameBuffer_, frameLength_);
    if (result == TransportSendResult::Busy) {
      if (static_cast<uint32_t>(nowMs - lastTxProgressMs_) >= kSendStallTimeoutMs) {
        failOutgoing(CommResult::Timeout);
      }
      return;
    }
    if (result != TransportSendResult::Sent) {
      failOutgoing(CommResult::TransportFailed);
      return;
    }
    framePrepared_ = false;
    ++txChunksSent_;
    lastTxProgressMs_ = nowMs;
    saturatingIncrement(framesSent_);
    if (txChunksSent_ == txChunkCount_) {
      outgoingState_ = CommOutgoingState::Sent;  // handed over, not confirmed delivered
      txData_ = nullptr;
      txLength_ = 0;
      saturatingIncrement(messagesSent_);
      return;
    }
  }
}

// Clears both transfers and the pending message (counters are kept).
void CommunicationManager::resetTransfers() {
  outgoingState_ = CommOutgoingState::Idle;
  outgoingError_ = CommResult::Ok;
  txData_ = nullptr;
  txLength_ = 0;
  txType_ = 0;
  txId_ = 0;
  txChunkCount_ = 0;
  txChunksSent_ = 0;
  txChunkPayload_ = 0;
  lastTxProgressMs_ = 0;
  framePrepared_ = false;
  frameLength_ = 0;
  incomingActive_ = false;
  incomingType_ = 0;
  incomingId_ = 0;
  incomingCount_ = 0;
  incomingNext_ = 0;
  incomingTotal_ = 0;
  incomingReceived_ = 0;
  lastRxMs_ = 0;
  messagePending_ = false;
  pendingType_ = 0;
  pendingId_ = 0;
  pendingLength_ = 0;
  lastCompletedValid_ = false;
  lastCompletedId_ = 0;
}

CommResult CommunicationManager::reject(CommResult reason) {
  saturatingIncrement(framesRejected_);
  lastRejectReason_ = reason;
  return reason;
}

}  // namespace visionx
