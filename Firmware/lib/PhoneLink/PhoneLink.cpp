// VisionX V1 - Module 12: PhoneLink. Pure C++11, no hardware or manager calls.
#include "PhoneLink.h"
#include "Util.h"

#include <string.h>

namespace visionx {

constexpr uint8_t PhoneLink::kProtocolVersion;
constexpr uint32_t PhoneLink::kMaxPhotoSequence;
constexpr uint8_t PhoneLink::kResponseSlots;
constexpr size_t PhoneLink::kMaxResponseLength;

namespace {

// Payload sizes (bytes) of VisionX Phone Protocol v1; see README.
const size_t kHelloLength = 1;
const size_t kHelloAckLength = 2;
const size_t kCommandHeaderLength = 3;  // requestId (2) + command (1)
const size_t kSendPhotoLength = 7;      // header + sequence (4)
const uint8_t kCommandResponseLength = 12;
const uint8_t kStatusReportLength = 12;

// StatusReport flag bits.
const uint8_t kFlagStorageReady = 0x01;
const uint8_t kFlagCapacityKnown = 0x02;
const uint8_t kFlagImageCountKnown = 0x04;

PhoneAction noAction() {
  PhoneAction a;
  a.requestId = 0;
  a.command = static_cast<PhoneCommand>(0);
  a.sequence = 0;
  return a;
}

bool isRejectCode(PhoneStatusCode code) {
  return code == PhoneStatusCode::Busy || code == PhoneStatusCode::NotAllowed ||
         code == PhoneStatusCode::NotFound || code == PhoneStatusCode::Unavailable;
}

}  // namespace

PhoneLink::PhoneLink()
    : session_(PhoneSessionState::None),
      phase_(PhoneActionPhase::None),
      action_(noAction()),
      lastFinishedValid_(false),
      lastFinishedId_(0),
      slots_(),
      head_(0),
      count_(0),
      lent_(false),
      lentStale_(false),
      messagesHandled_(0),
      malformedRequests_(0),
      droppedMessages_(0),
      busyRejections_(0),
      duplicatesIgnored_(0) {}

void PhoneLink::resetSession() {
  session_ = PhoneSessionState::None;
  phase_ = PhoneActionPhase::None;
  action_ = noAction();
  lastFinishedValid_ = false;
  lastFinishedId_ = 0;
  if (lent_) {
    count_ = 1;  // keep only the lent response: its memory may still be read
    lentStale_ = true;
  } else {
    head_ = 0;
    count_ = 0;
  }
}

PhoneMessageResult PhoneLink::handleMessage(uint8_t type, const uint8_t* data, size_t length) {
  if (data == nullptr && length != 0) {
    return PhoneMessageResult::InvalidArgument;
  }
  // A valid Hello (exact length and version; data is non-null here) restarts
  // the session even with a full queue: the reset discards the old responses
  // and leaves at most the lent slot in use, so its HelloAck always fits.
  // Everything else needs a free slot for its possible reply.
  const bool validHello = type == static_cast<uint8_t>(PhoneMessageType::Hello) &&
                          length == kHelloLength && data[0] == kProtocolVersion;
  if (!validHello && queueFull()) {
    return PhoneMessageResult::QueueFull;  // not looked at; nothing changed
  }
  saturatingIncrement(messagesHandled_);
  if (type == static_cast<uint8_t>(PhoneMessageType::Hello)) {
    return handleHello(data, length);
  }
  if (type == static_cast<uint8_t>(PhoneMessageType::CommandRequest)) {
    return handleCommand(data, length);
  }
  // Unknown types and device->phone types are never answered (no echo loops).
  saturatingIncrement(droppedMessages_);
  return PhoneMessageResult::Dropped;
}

PhoneAction PhoneLink::action() const {
  return action_;
}

PhoneActionPhase PhoneLink::actionPhase() const {
  return phase_;
}

PhoneResult PhoneLink::acceptAction(uint16_t requestId, uint32_t sizeBytes) {
  if (phase_ != PhoneActionPhase::AwaitingDecision || requestId != action_.requestId ||
      action_.command == PhoneCommand::GetStatus) {
    return PhoneResult::WrongRequest;  // GetStatus is answered with reportStatus()
  }
  if (queueFull()) {
    return PhoneResult::QueueFull;
  }
  queueCommandResponse(requestId, static_cast<uint8_t>(action_.command), PhoneStatusCode::Accepted,
                       action_.sequence, sizeBytes);
  phase_ = PhoneActionPhase::InProgress;
  return PhoneResult::Ok;
}

PhoneResult PhoneLink::rejectAction(uint16_t requestId, PhoneStatusCode code) {
  if (!isRejectCode(code)) {
    return PhoneResult::InvalidArgument;
  }
  if (phase_ != PhoneActionPhase::AwaitingDecision || requestId != action_.requestId) {
    return PhoneResult::WrongRequest;
  }
  if (queueFull()) {
    return PhoneResult::QueueFull;
  }
  queueCommandResponse(requestId, static_cast<uint8_t>(action_.command), code, action_.sequence, 0);
  if (code == PhoneStatusCode::Busy) {
    saturatingIncrement(busyRejections_);
  }
  finishAction();
  return PhoneResult::Ok;
}

PhoneResult PhoneLink::completeAction(uint16_t requestId, PhoneStatusCode code, uint32_t sequence,
                                      uint32_t sizeBytes) {
  if (code != PhoneStatusCode::Completed && code != PhoneStatusCode::Failed) {
    return PhoneResult::InvalidArgument;
  }
  if (phase_ != PhoneActionPhase::InProgress || requestId != action_.requestId) {
    return PhoneResult::WrongRequest;  // stale or unknown request: nothing is sent
  }
  if (queueFull()) {
    return PhoneResult::QueueFull;
  }
  queueCommandResponse(requestId, static_cast<uint8_t>(action_.command), code, sequence, sizeBytes);
  finishAction();
  return PhoneResult::Ok;
}

PhoneResult PhoneLink::reportStatus(uint16_t requestId, const PhoneStatusSnapshot& snapshot) {
  if (phase_ != PhoneActionPhase::AwaitingDecision || requestId != action_.requestId ||
      action_.command != PhoneCommand::GetStatus) {
    return PhoneResult::WrongRequest;
  }
  if (queueFull()) {
    return PhoneResult::QueueFull;
  }
  uint8_t flags = 0;
  uint32_t freeKiB = 0;
  uint32_t imageCount = 0;
  if (snapshot.storageReady) {
    flags = static_cast<uint8_t>(flags | kFlagStorageReady);
  }
  if (snapshot.capacityKnown) {
    flags = static_cast<uint8_t>(flags | kFlagCapacityKnown);
    const uint64_t kib = snapshot.freeBytes / 1024u;
    freeKiB = (kib > 0xFFFFFFFFull) ? 0xFFFFFFFFu : static_cast<uint32_t>(kib);
  }
  if (snapshot.imageCountKnown) {
    flags = static_cast<uint8_t>(flags | kFlagImageCountKnown);
    imageCount = snapshot.imageCount;
  }
  Slot* slot = pushSlot(PhoneMessageType::StatusReport, kStatusReportLength);
  put16(slot->bytes, requestId);
  slot->bytes[2] = static_cast<uint8_t>(snapshot.state);
  slot->bytes[3] = flags;
  put32(slot->bytes + 4, freeKiB);
  put32(slot->bytes + 8, imageCount);
  finishAction();
  return PhoneResult::Ok;
}

bool PhoneLink::hasOutgoing() const {
  return count_ != 0 && !lent_;
}

PhoneResult PhoneLink::lendOutgoing(PhoneOutgoing& out) {
  if (lent_) {
    return PhoneResult::AlreadyLent;
  }
  if (count_ == 0) {
    return PhoneResult::NothingToLend;
  }
  const Slot& front = slots_[head_];
  out.type = front.type;
  out.data = front.bytes;
  out.length = front.length;
  lent_ = true;
  return PhoneResult::Ok;
}

PhoneResult PhoneLink::releaseOutgoing() {
  if (!lent_) {
    return PhoneResult::NotLent;
  }
  head_ = static_cast<uint8_t>((head_ + 1) % kResponseSlots);
  --count_;
  lent_ = false;
  lentStale_ = false;
  return PhoneResult::Ok;
}

PhoneResult PhoneLink::retryOutgoingLater() {
  if (!lent_) {
    return PhoneResult::NotLent;
  }
  if (lentStale_) {
    return releaseOutgoing();  // belongs to a reset session: never offered again
  }
  lent_ = false;
  return PhoneResult::Ok;
}

PhoneLinkStatus PhoneLink::status() const {
  PhoneLinkStatus s;
  s.session = session_;
  s.actionPhase = phase_;
  s.pendingRequestId = (phase_ != PhoneActionPhase::None) ? action_.requestId : 0;
  s.queuedResponses = count_;
  s.responseLent = lent_;
  s.messagesHandled = messagesHandled_;
  s.malformedRequests = malformedRequests_;
  s.droppedMessages = droppedMessages_;
  s.busyRejections = busyRejections_;
  s.duplicatesIgnored = duplicatesIgnored_;
  return s;
}

bool PhoneLink::queueFull() const {
  return count_ >= kResponseSlots;
}

// Callers check queueFull() first.
PhoneLink::Slot* PhoneLink::pushSlot(PhoneMessageType type, uint8_t length) {
  Slot* slot = &slots_[(head_ + count_) % kResponseSlots];
  memset(slot->bytes, 0, sizeof(slot->bytes));
  slot->type = static_cast<uint8_t>(type);
  slot->length = length;
  ++count_;
  return slot;
}

void PhoneLink::queueHelloAck(PhoneStatusCode code) {
  Slot* slot = pushSlot(PhoneMessageType::HelloAck, static_cast<uint8_t>(kHelloAckLength));
  slot->bytes[0] = kProtocolVersion;
  slot->bytes[1] = static_cast<uint8_t>(code);
}

void PhoneLink::queueCommandResponse(uint16_t requestId, uint8_t command, PhoneStatusCode code,
                                     uint32_t sequence, uint32_t sizeBytes) {
  Slot* slot = pushSlot(PhoneMessageType::CommandResponse, kCommandResponseLength);
  put16(slot->bytes, requestId);
  slot->bytes[2] = command;
  slot->bytes[3] = static_cast<uint8_t>(code);
  put32(slot->bytes + 4, sequence);
  put32(slot->bytes + 8, sizeBytes);
}

void PhoneLink::finishAction() {
  lastFinishedValid_ = true;
  lastFinishedId_ = action_.requestId;
  phase_ = PhoneActionPhase::None;
  action_ = noAction();
}

// Hello: exactly 1 byte, the protocol version. A valid Hello always starts a
// fresh session: resetSession() drops the previous session's pending request
// and queued responses (a lent one keeps its memory and is marked stale), so
// nothing from before can be sent after the new HelloAck.
PhoneMessageResult PhoneLink::handleHello(const uint8_t* data, size_t length) {
  if (length != kHelloLength) {
    saturatingIncrement(malformedRequests_);
    queueHelloAck(PhoneStatusCode::MalformedRequest);
    return PhoneMessageResult::Responded;  // session unchanged
  }
  if (data[0] != kProtocolVersion) {
    queueHelloAck(PhoneStatusCode::UnsupportedVersion);
    return PhoneMessageResult::Responded;  // session unchanged
  }
  resetSession();  // afterwards at most the lent slot is in use: room for the ack
  session_ = PhoneSessionState::Active;
  queueHelloAck(PhoneStatusCode::Accepted);
  return PhoneMessageResult::SessionStarted;
}

// CommandRequest: requestId (u16, non-zero), command (u8), then arguments.
// Every check happens before the pending request is set.
PhoneMessageResult PhoneLink::handleCommand(const uint8_t* data, size_t length) {
  if (length < kCommandHeaderLength) {
    saturatingIncrement(malformedRequests_);
    return respondToCommand(0, 0, PhoneStatusCode::MalformedRequest);
  }
  const uint16_t requestId = get16(data);
  const uint8_t command = data[2];
  if (requestId == 0) {
    saturatingIncrement(malformedRequests_);
    return respondToCommand(0, command, PhoneStatusCode::MalformedRequest);
  }
  if (session_ != PhoneSessionState::Active) {
    return respondToCommand(requestId, command, PhoneStatusCode::NoSession);
  }
  if ((phase_ != PhoneActionPhase::None && requestId == action_.requestId) ||
      (lastFinishedValid_ && requestId == lastFinishedId_)) {
    saturatingIncrement(duplicatesIgnored_);  // a repeat: its answer is or was already queued
    return PhoneMessageResult::Ignored;
  }
  if (phase_ != PhoneActionPhase::None) {
    saturatingIncrement(busyRejections_);
    return respondToCommand(requestId, command, PhoneStatusCode::Busy);
  }

  uint32_t sequence = 0;
  if (command == static_cast<uint8_t>(PhoneCommand::CapturePhoto) ||
      command == static_cast<uint8_t>(PhoneCommand::GetStatus)) {
    if (length != kCommandHeaderLength) {
      saturatingIncrement(malformedRequests_);
      return respondToCommand(requestId, command, PhoneStatusCode::MalformedRequest);
    }
  } else if (command == static_cast<uint8_t>(PhoneCommand::SendPhoto)) {
    if (length != kSendPhotoLength) {
      saturatingIncrement(malformedRequests_);
      return respondToCommand(requestId, command, PhoneStatusCode::MalformedRequest);
    }
    sequence = get32(data + kCommandHeaderLength);
    if (sequence == 0 || sequence > kMaxPhotoSequence) {
      saturatingIncrement(malformedRequests_);
      return respondToCommand(requestId, command, PhoneStatusCode::MalformedRequest);
    }
  } else {
    return respondToCommand(requestId, command, PhoneStatusCode::UnknownCommand);
  }

  action_.requestId = requestId;
  action_.command = static_cast<PhoneCommand>(command);
  action_.sequence = sequence;
  phase_ = PhoneActionPhase::AwaitingDecision;
  return PhoneMessageResult::ActionReady;
}

PhoneMessageResult PhoneLink::respondToCommand(uint16_t requestId, uint8_t command,
                                               PhoneStatusCode code) {
  queueCommandResponse(requestId, command, code, 0, 0);
  return PhoneMessageResult::Responded;
}

}  // namespace visionx
