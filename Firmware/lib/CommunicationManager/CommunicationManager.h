// VisionX V1 - Module 9: CommunicationManager.
//
// Transport-independent message layer: splits outgoing messages into VisionX
// protocol v1 frames (CommProtocol.h), reassembles incoming frames into
// messages, tracks both transfers, applies timeouts and reports errors. The
// link itself is an ICommTransport supplied by the caller; which link VisionX
// uses (BLE and/or Wi-Fi) is not decided, and no transport exists yet.
//
// One outgoing and one incoming message at a time. No acknowledgements or
// retransmission: "Sent" means every frame was handed to the transport, not
// that the peer received it. No authentication or encryption (the CRC only
// detects accidental corruption).
//
// Pure C++11 (no Arduino/ESP-IDF headers), no heap, no tasks, no Serial
// output. Not thread-safe: call every method from one task (the main loop).
#pragma once

#include <stddef.h>
#include <stdint.h>

#include "CommProtocol.h"
#include "CommTransport.h"

namespace visionx {

enum class CommOutgoingState : uint8_t {
  Idle,     // nothing submitted since begin()
  Sending,  // frames still to hand over; the caller's buffer is borrowed
  Sent,     // every frame was taken by the transport (not proof of delivery)
  Failed,   // stopped; see outgoingError
};

// A completed incoming message. data points into the receive buffer given to
// begin(). The message is discarded (hasMessage() false) when the link it
// arrived on ends: a new linkGeneration(), readiness lost, or the transport
// attached/replaced/detached, so a message from an old link is never handed
// to the caller as one from the current link. The buffer is not cleared then;
// it is overwritten only by a later accepted frame. So read data at once and
// do not keep the pointer across another call into this object; it is also
// invalid after releaseMessage(), end() or begin().
struct CommMessage {
  uint8_t type;
  uint16_t transferId;
  const uint8_t* data;  // null when length is 0
  size_t length;
};

struct CommStatus {
  bool initialized;
  bool transportAttached;
  bool transportReady;              // as of the last update()/send()/receiveFrame() check
  CommOutgoingState outgoingState;
  CommResult outgoingError;         // why the last outgoing transfer failed; Ok otherwise
  uint16_t outgoingTransferId;      // 0 = none yet
  uint16_t outgoingChunksSent;
  uint16_t outgoingChunkCount;
  bool incomingActive;              // a message is being reassembled
  uint16_t incomingTransferId;      // 0 when not active
  uint16_t incomingChunksReceived;
  uint16_t incomingChunkCount;
  bool messagePending;              // a completed message waits for releaseMessage()
  CommResult lastRejectReason;      // last frame or transfer that was rejected/aborted; Ok = none
  uint32_t framesSent;              // all counters saturate
  uint32_t framesReceived;          // frames accepted into a transfer
  uint32_t framesRejected;
  uint32_t duplicatesIgnored;
  uint32_t messagesSent;
  uint32_t messagesReceived;
  uint32_t incomingAborted;         // transfers dropped (inconsistent, out of order, link lost)
  uint32_t incomingTimeouts;
  uint32_t outgoingFailures;
  // Links that ended (new linkGeneration(), ready -> not ready, transport
  // attached/replaced/detached). Wraps; not reset by begin(), so a caller can
  // compare it with its last value to see a reconnect that happened between
  // two of its checks even when transportReady looks unchanged.
  uint32_t linkChanges;
  // Completed messages discarded unconsumed because their link ended (saturates).
  uint32_t staleMessagesDropped;
};

class CommunicationManager {
 public:
  static constexpr size_t kMaxFrameSize = commproto::kHeaderSize + 1024;  // internal frame buffer
  static constexpr uint32_t kReassemblyTimeoutMs = 5000;  // incoming: max gap between chunks
  static constexpr uint32_t kSendStallTimeoutMs = 5000;   // outgoing: max time without progress
  static constexpr uint8_t kMaxFramesPerUpdate = 8;       // outgoing frames handed over per update()

  CommunicationManager();

  // One object owns its transfer state: no copies.
  CommunicationManager(const CommunicationManager&) = delete;
  CommunicationManager& operator=(const CommunicationManager&) = delete;

  // rxBuffer/rxCapacity: caller-owned storage for incoming messages (borrowed
  // until end()); rxCapacity is the largest incoming message accepted. Resets
  // all transfer state and counters; keeps an attached transport.
  CommResult begin(uint8_t* rxBuffer, size_t rxCapacity);

  // Ends the outgoing transfer (state Idle, borrow ended), drops incoming
  // state and the pending message, detaches the transport and releases
  // rxBuffer. begin() likewise ends a borrow (state Idle, not Failed).
  void end();

  // Attaches (or replaces) the transport; nullptr detaches. The transport is
  // not owned and must outlive its attachment. Any change of transport cancels
  // an outgoing transfer (TransportLost) and drops a partial incoming one.
  void attachTransport(ICommTransport* transport);

  // Submits a message. Ok = accepted (state Sending); frames are handed to the
  // transport by update(). data is BORROWED: it must stay valid and unchanged
  // while status().outgoingState == Sending (until Sent, Failed or
  // cancelSend()). The chunk size is fixed here from the transport's
  // maxFrameSize() (at most kMaxFrameSize). length 0 sends an empty message.
  CommResult send(uint8_t type, const uint8_t* data, size_t length, uint32_t nowMs);

  // Stops an outgoing transfer (state Failed, Cancelled); ends the borrow.
  // The peer may have received some chunks; it discards them on its own timeout.
  CommResult cancelSend();

  // Delivers one complete incoming frame (from the transport adapter, main
  // loop). The frame is only read during the call. Returns Ok (chunk stored),
  // MessageComplete, DuplicateIgnored, or the rejection reason.
  CommResult receiveFrame(const uint8_t* frame, size_t length, uint32_t nowMs);

  // Call every loop: follows the link, expires a stalled incoming transfer,
  // and hands up to kMaxFramesPerUpdate outgoing frames to the transport.
  void update(uint32_t nowMs);

  bool hasMessage() const;
  CommMessage message() const;   // all zero/null when none
  CommResult releaseMessage();   // frees the receive buffer for the next message

  CommStatus status() const;

 private:
  void checkLink();
  void handleLinkLost();
  void abortIncoming(CommResult reason);
  void failOutgoing(CommResult reason);
  void pumpOutgoing(uint32_t nowMs);
  void resetTransfers();
  CommResult reject(CommResult reason);

  bool initialized_;
  ICommTransport* transport_;
  bool transportReady_;
  bool generationKnown_;
  uint32_t generation_;

  // Receive side.
  uint8_t* rxBuffer_;
  size_t rxCapacity_;
  bool incomingActive_;
  uint8_t incomingType_;
  uint16_t incomingId_;
  uint16_t incomingCount_;
  uint16_t incomingNext_;    // next expected chunk index
  uint32_t incomingTotal_;
  size_t incomingReceived_;  // bytes stored so far
  uint32_t lastRxMs_;
  bool messagePending_;
  uint8_t pendingType_;
  uint16_t pendingId_;
  size_t pendingLength_;
  bool lastCompletedValid_;  // duplicate detection within the current link
  uint16_t lastCompletedId_;

  // Send side.
  CommOutgoingState outgoingState_;
  CommResult outgoingError_;
  const uint8_t* txData_;    // borrowed while Sending
  size_t txLength_;
  uint8_t txType_;
  uint16_t txId_;
  uint16_t txChunkCount_;
  uint16_t txChunksSent_;
  size_t txChunkPayload_;
  uint32_t lastTxProgressMs_;
  uint16_t nextTransferId_;
  bool framePrepared_;       // frameBuffer_ holds chunk txChunksSent_
  size_t frameLength_;
  uint8_t frameBuffer_[kMaxFrameSize];

  // Diagnostics.
  CommResult lastRejectReason_;
  uint32_t framesSent_;
  uint32_t framesReceived_;
  uint32_t framesRejected_;
  uint32_t duplicatesIgnored_;
  uint32_t messagesSent_;
  uint32_t messagesReceived_;
  uint32_t incomingAborted_;
  uint32_t incomingTimeouts_;
  uint32_t outgoingFailures_;
  uint32_t linkChanges_;
  uint32_t staleMessagesDropped_;
};

}  // namespace visionx
