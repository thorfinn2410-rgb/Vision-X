// VisionX V1 - Module 12: PhoneLink.
//
// The phone-facing protocol ("VisionX Phone Protocol v1", proposed; see README)
// and the logical phone session. PhoneLink parses complete messages that
// VisionXController takes from CommunicationManager, turns valid commands into
// one pending action for the controller, and builds the small control
// responses the controller hands back to CommunicationManager. It never
// executes anything: no camera, storage, state machine or radio calls.
//
// The session is a protocol handshake only: NOT authentication, no
// encryption, no pairing. Which transport carries it is not decided.
//
// Pure C++11: no Arduino/ESP-IDF headers, no heap, no mutable global state, no
// Serial output. Not thread-safe: one task (the main loop / controller).
#pragma once

#include <stddef.h>
#include <stdint.h>

namespace visionx {

// Message types (the CommunicationManager frame's 1-byte type field).
enum class PhoneMessageType : uint8_t {
  Hello = 0x01,            // phone -> device: start a session
  HelloAck = 0x02,         // device -> phone
  CommandRequest = 0x10,   // phone -> device
  CommandResponse = 0x11,  // device -> phone
  StatusReport = 0x12,     // device -> phone: answer to GetStatus
  PhotoData = 0x20,        // device -> phone: raw JPEG bytes (sent by the controller)
};

enum class PhoneCommand : uint8_t {
  CapturePhoto = 0x01,  // no arguments
  GetStatus = 0x02,     // no arguments
  SendPhoto = 0x03,     // argument: photo sequence number (1-999999)
};

// Status codes in HelloAck and CommandResponse.
enum class PhoneStatusCode : uint8_t {
  Accepted = 0x01,            // valid and taken on; the outcome follows later
  Completed = 0x02,           // the operation finished (see README for what that means)
  Failed = 0x10,              // the accepted operation failed
  MalformedRequest = 0x20,    // wrong length, request id 0, invalid argument value
  UnknownCommand = 0x21,
  NoSession = 0x22,           // a command before a successful Hello
  Busy = 0x23,                // another request is still pending, or the device is busy
  NotAllowed = 0x24,          // not possible in the device's current state
  NotFound = 0x25,            // the requested photo does not exist
  Unavailable = 0x26,         // a needed resource (storage, camera, link) is not available
  UnsupportedVersion = 0x27,  // Hello with a protocol version other than 1
};

// Device state as reported to the phone (the controller maps its own state).
enum class PhoneDeviceState : uint8_t {
  Unknown = 0,
  Starting = 1,
  Ready = 2,
  Capturing = 3,
  Saving = 4,
  Transferring = 5,
  Fault = 6,
};

enum class PhoneSessionState : uint8_t {
  None,    // no valid Hello on the current link
  Active,  // a valid Hello was received on the current link
};

enum class PhoneActionPhase : uint8_t {
  None,              // no pending request
  AwaitingDecision,  // a validated request waits for acceptAction/rejectAction/reportStatus
  InProgress,        // accepted; waits for completeAction
};

// What handleMessage() did.
enum class PhoneMessageResult : uint8_t {
  SessionStarted,   // valid Hello: session Active, HelloAck queued
  ActionReady,      // a validated command is pending (see action())
  Responded,        // handled here; a response was queued (rejection, bad Hello, ...)
  Ignored,          // a repeat of the pending or the last finished request; nothing queued
  Dropped,          // unknown type or a device->phone type; nothing queued
  QueueFull,        // NOT processed: no response slot free; offer the message again later
  InvalidArgument,  // null data with a non-zero length
};

// Results of the controller-facing calls.
enum class PhoneResult : uint8_t {
  Ok,
  InvalidArgument,  // bad status code for this call, or null pointer
  WrongRequest,     // no matching pending request in the required phase
  QueueFull,        // no response slot free; nothing changed, try again later
  NothingToLend,    // no queued response
  AlreadyLent,      // the front response is already lent out
  NotLent,          // no response is lent out
};

// A validated phone request, handed to the controller.
struct PhoneAction {
  uint16_t requestId;    // 1-65535, chosen by the phone
  PhoneCommand command;
  uint32_t sequence;     // SendPhoto: photo number 1-999999; otherwise 0
};

// Status for a GetStatus request, filled in by the controller from the
// managers' own status. Nothing here is invented by PhoneLink; battery is not
// reported (BatteryManager is deferred).
struct PhoneStatusSnapshot {
  PhoneDeviceState state;
  bool storageReady;
  bool capacityKnown;
  uint64_t freeBytes;      // used only if capacityKnown
  bool imageCountKnown;
  uint32_t imageCount;     // used only if imageCountKnown
};

// A queued response, lent to the caller for CommunicationManager::send().
struct PhoneOutgoing {
  uint8_t type;          // PhoneMessageType value
  const uint8_t* data;   // points into PhoneLink; valid until releaseOutgoing()/retryOutgoingLater()
  size_t length;
};

struct PhoneLinkStatus {
  PhoneSessionState session;
  PhoneActionPhase actionPhase;
  uint16_t pendingRequestId;  // 0 when none
  uint8_t queuedResponses;    // including a lent one
  bool responseLent;
  uint32_t messagesHandled;   // all counters saturate
  uint32_t malformedRequests;
  uint32_t droppedMessages;
  uint32_t busyRejections;
  uint32_t duplicatesIgnored;
};

class PhoneLink {
 public:
  static constexpr uint8_t kProtocolVersion = 1;
  static constexpr uint32_t kMaxPhotoSequence = 999999;  // StorageManager::kMaxSequence
  static constexpr uint8_t kResponseSlots = 4;
  static constexpr size_t kMaxResponseLength = 16;

  // Session None, nothing queued.
  PhoneLink();

  // One object owns its session and response buffers: no copies.
  PhoneLink(const PhoneLink&) = delete;
  PhoneLink& operator=(const PhoneLink&) = delete;

  // Ends the logical session: call whenever the underlying link changes or
  // goes away (CommunicationManager link generation / readiness), and to reset.
  // Drops the pending request and every queued response, except one that is
  // currently lent (its memory stays valid until released; it is never
  // offered again).
  void resetSession();

  // Processes one complete incoming message (from CommunicationManager::message();
  // data is only read during the call). Needs a free response slot; otherwise
  // returns QueueFull without looking at the message, so the caller can keep
  // it and try again.
  PhoneMessageResult handleMessage(uint8_t type, const uint8_t* data, size_t length);

  // The pending request (phase AwaitingDecision or InProgress); all zero when none.
  PhoneAction action() const;
  PhoneActionPhase actionPhase() const;

  // Decisions on a request in AwaitingDecision (CapturePhoto / SendPhoto):
  // acceptAction queues Accepted (sizeBytes: SendPhoto size in bytes, else 0)
  // and moves to InProgress; rejectAction queues Busy / NotAllowed / NotFound /
  // Unavailable and ends the request.
  PhoneResult acceptAction(uint16_t requestId, uint32_t sizeBytes);
  PhoneResult rejectAction(uint16_t requestId, PhoneStatusCode code);

  // Outcome of an InProgress request: code Completed or Failed. CapturePhoto
  // Completed: sequence/sizeBytes of the saved photo. SendPhoto Completed: all
  // bytes handed to CommunicationManager (not proof of delivery).
  PhoneResult completeAction(uint16_t requestId, PhoneStatusCode code, uint32_t sequence,
                             uint32_t sizeBytes);

  // Answer to a GetStatus request in AwaitingDecision: queues StatusReport.
  PhoneResult reportStatus(uint16_t requestId, const PhoneStatusSnapshot& snapshot);

  // Outgoing responses, oldest first. lendOutgoing() hands out the front one
  // for CommunicationManager::send(); its data stays valid and unchanged until
  // releaseOutgoing() (done: sent, failed or abandoned; call once
  // CommunicationManager's outgoing state has left Sending, or when send()
  // refused it and it should be dropped) or retryOutgoingLater() (send()
  // refused it; it stays at the front, unless the session was reset).
  bool hasOutgoing() const;
  PhoneResult lendOutgoing(PhoneOutgoing& out);
  PhoneResult releaseOutgoing();
  PhoneResult retryOutgoingLater();

  PhoneLinkStatus status() const;

 private:
  struct Slot {
    uint8_t type;
    uint8_t length;
    uint8_t bytes[kMaxResponseLength];
  };

  bool queueFull() const;
  Slot* pushSlot(PhoneMessageType type, uint8_t length);
  void queueHelloAck(PhoneStatusCode code);
  void queueCommandResponse(uint16_t requestId, uint8_t command, PhoneStatusCode code,
                            uint32_t sequence, uint32_t sizeBytes);
  void finishAction();
  PhoneMessageResult handleHello(const uint8_t* data, size_t length);
  PhoneMessageResult handleCommand(const uint8_t* data, size_t length);
  PhoneMessageResult respondToCommand(uint16_t requestId, uint8_t command, PhoneStatusCode code);

  PhoneSessionState session_;
  PhoneActionPhase phase_;
  PhoneAction action_;
  bool lastFinishedValid_;
  uint16_t lastFinishedId_;

  Slot slots_[kResponseSlots];
  uint8_t head_;
  uint8_t count_;
  bool lent_;
  bool lentStale_;  // the lent response belongs to a reset session: drop on release/retry

  uint32_t messagesHandled_;
  uint32_t malformedRequests_;
  uint32_t droppedMessages_;
  uint32_t busyRejections_;
  uint32_t duplicatesIgnored_;
};

}  // namespace visionx
