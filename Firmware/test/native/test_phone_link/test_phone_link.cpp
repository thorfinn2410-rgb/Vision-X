// Module 12 host tests: PhoneLink session, request validation, decisions,
// response encoding, the response queue and lending.
#include <unity.h>

#include "PhoneLink.h"

using namespace visionx;

void setUp() {}
void tearDown() {}

namespace {

const uint8_t kHello = static_cast<uint8_t>(PhoneMessageType::Hello);
const uint8_t kCommand = static_cast<uint8_t>(PhoneMessageType::CommandRequest);

PhoneMessageResult hello(PhoneLink& link, uint8_t version = PhoneLink::kProtocolVersion) {
  const uint8_t data[] = {version};
  return link.handleMessage(kHello, data, sizeof(data));
}

PhoneMessageResult command(PhoneLink& link, uint16_t id, PhoneCommand cmd) {
  const uint8_t data[] = {static_cast<uint8_t>(id >> 8), static_cast<uint8_t>(id),
                          static_cast<uint8_t>(cmd)};
  return link.handleMessage(kCommand, data, sizeof(data));
}

PhoneMessageResult sendPhoto(PhoneLink& link, uint16_t id, uint32_t sequence) {
  const uint8_t data[] = {static_cast<uint8_t>(id >> 8),        static_cast<uint8_t>(id),
                          static_cast<uint8_t>(PhoneCommand::SendPhoto),
                          static_cast<uint8_t>(sequence >> 24), static_cast<uint8_t>(sequence >> 16),
                          static_cast<uint8_t>(sequence >> 8),  static_cast<uint8_t>(sequence)};
  return link.handleMessage(kCommand, data, sizeof(data));
}

uint16_t be16(const uint8_t* p) {
  return static_cast<uint16_t>((p[0] << 8) | p[1]);
}

uint32_t be32(const uint8_t* p) {
  return (static_cast<uint32_t>(p[0]) << 24) | (static_cast<uint32_t>(p[1]) << 16) |
         (static_cast<uint32_t>(p[2]) << 8) | p[3];
}

// Takes the front response off the queue and returns a copy of it.
PhoneOutgoing take(PhoneLink& link, uint8_t* copy) {
  PhoneOutgoing out;
  TEST_ASSERT_EQUAL(PhoneResult::Ok, link.lendOutgoing(out));
  for (size_t i = 0; i < out.length; ++i) copy[i] = out.data[i];
  TEST_ASSERT_EQUAL(PhoneResult::Ok, link.releaseOutgoing());
  out.data = copy;
  return out;
}

void expectCommandResponse(PhoneLink& link, uint16_t id, PhoneCommand cmd, PhoneStatusCode code,
                           uint32_t sequence = 0, uint32_t size = 0) {
  uint8_t b[PhoneLink::kMaxResponseLength];
  const PhoneOutgoing out = take(link, b);
  TEST_ASSERT_EQUAL_UINT8(static_cast<uint8_t>(PhoneMessageType::CommandResponse), out.type);
  TEST_ASSERT_EQUAL_UINT(12, out.length);
  TEST_ASSERT_EQUAL_UINT16(id, be16(b));
  TEST_ASSERT_EQUAL_UINT8(static_cast<uint8_t>(cmd), b[2]);
  TEST_ASSERT_EQUAL_HEX8(static_cast<uint8_t>(code), b[3]);
  TEST_ASSERT_EQUAL_UINT32(sequence, be32(b + 4));
  TEST_ASSERT_EQUAL_UINT32(size, be32(b + 8));
}

void startSession(PhoneLink& link) {
  TEST_ASSERT_EQUAL(PhoneMessageResult::SessionStarted, hello(link));
  uint8_t b[PhoneLink::kMaxResponseLength];
  const PhoneOutgoing ack = take(link, b);
  TEST_ASSERT_EQUAL_UINT8(static_cast<uint8_t>(PhoneMessageType::HelloAck), ack.type);
  TEST_ASSERT_EQUAL_UINT(2, ack.length);
  TEST_ASSERT_EQUAL_UINT8(1, b[0]);
  TEST_ASSERT_EQUAL_HEX8(static_cast<uint8_t>(PhoneStatusCode::Accepted), b[1]);
}

}  // namespace

static void test_initial_state() {
  PhoneLink link;
  const PhoneLinkStatus s = link.status();
  TEST_ASSERT_EQUAL(PhoneSessionState::None, s.session);
  TEST_ASSERT_EQUAL(PhoneActionPhase::None, s.actionPhase);
  TEST_ASSERT_EQUAL_UINT8(0, s.queuedResponses);
  TEST_ASSERT_FALSE(link.hasOutgoing());
  PhoneOutgoing out;
  TEST_ASSERT_EQUAL(PhoneResult::NothingToLend, link.lendOutgoing(out));
  TEST_ASSERT_EQUAL(PhoneResult::NotLent, link.releaseOutgoing());
  TEST_ASSERT_EQUAL(PhoneResult::NotLent, link.retryOutgoingLater());
}

static void test_hello_variants() {
  PhoneLink link;
  TEST_ASSERT_EQUAL(PhoneMessageResult::Responded, hello(link, 2));
  uint8_t b[PhoneLink::kMaxResponseLength];
  take(link, b);
  TEST_ASSERT_EQUAL_HEX8(static_cast<uint8_t>(PhoneStatusCode::UnsupportedVersion), b[1]);
  TEST_ASSERT_EQUAL(PhoneSessionState::None, link.status().session);

  const uint8_t longHello[] = {1, 0};
  TEST_ASSERT_EQUAL(PhoneMessageResult::Responded, link.handleMessage(kHello, longHello, 2));
  take(link, b);
  TEST_ASSERT_EQUAL_HEX8(static_cast<uint8_t>(PhoneStatusCode::MalformedRequest), b[1]);
  TEST_ASSERT_EQUAL(PhoneSessionState::None, link.status().session);

  startSession(link);
  TEST_ASSERT_EQUAL(PhoneSessionState::Active, link.status().session);
}

static void test_command_needs_session() {
  PhoneLink link;
  TEST_ASSERT_EQUAL(PhoneMessageResult::Responded, command(link, 5, PhoneCommand::CapturePhoto));
  expectCommandResponse(link, 5, PhoneCommand::CapturePhoto, PhoneStatusCode::NoSession);
  TEST_ASSERT_EQUAL(PhoneActionPhase::None, link.actionPhase());
}

static void test_malformed_and_unknown_commands() {
  PhoneLink link;
  startSession(link);
  const uint8_t shortCmd[] = {0, 1};
  TEST_ASSERT_EQUAL(PhoneMessageResult::Responded, link.handleMessage(kCommand, shortCmd, 2));
  expectCommandResponse(link, 0, static_cast<PhoneCommand>(0), PhoneStatusCode::MalformedRequest);
  TEST_ASSERT_EQUAL(PhoneMessageResult::Responded, command(link, 0, PhoneCommand::GetStatus));
  expectCommandResponse(link, 0, PhoneCommand::GetStatus, PhoneStatusCode::MalformedRequest);
  const uint8_t captureWithArg[] = {0, 9, static_cast<uint8_t>(PhoneCommand::CapturePhoto), 0};
  TEST_ASSERT_EQUAL(PhoneMessageResult::Responded, link.handleMessage(kCommand, captureWithArg, 4));
  expectCommandResponse(link, 9, PhoneCommand::CapturePhoto, PhoneStatusCode::MalformedRequest);
  TEST_ASSERT_EQUAL(PhoneMessageResult::Responded, sendPhoto(link, 10, 0));
  expectCommandResponse(link, 10, PhoneCommand::SendPhoto, PhoneStatusCode::MalformedRequest);
  TEST_ASSERT_EQUAL(PhoneMessageResult::Responded,
                    sendPhoto(link, 11, PhoneLink::kMaxPhotoSequence + 1));
  expectCommandResponse(link, 11, PhoneCommand::SendPhoto, PhoneStatusCode::MalformedRequest);
  TEST_ASSERT_EQUAL(PhoneMessageResult::Responded,
                    command(link, 12, static_cast<PhoneCommand>(0x7F)));
  expectCommandResponse(link, 12, static_cast<PhoneCommand>(0x7F), PhoneStatusCode::UnknownCommand);
  TEST_ASSERT_EQUAL_UINT32(5, link.status().malformedRequests);
  TEST_ASSERT_EQUAL(PhoneActionPhase::None, link.actionPhase());
}

static void test_device_types_and_unknown_types_are_dropped() {
  PhoneLink link;
  startSession(link);
  const uint8_t x[] = {0};
  TEST_ASSERT_EQUAL(PhoneMessageResult::Dropped,
                    link.handleMessage(static_cast<uint8_t>(PhoneMessageType::CommandResponse), x, 1));
  TEST_ASSERT_EQUAL(PhoneMessageResult::Dropped, link.handleMessage(0x99, x, 1));
  TEST_ASSERT_EQUAL(PhoneMessageResult::InvalidArgument, link.handleMessage(kCommand, nullptr, 3));
  TEST_ASSERT_FALSE(link.hasOutgoing());
  TEST_ASSERT_EQUAL_UINT32(2, link.status().droppedMessages);
}

static void test_capture_accept_complete() {
  PhoneLink link;
  startSession(link);
  TEST_ASSERT_EQUAL(PhoneMessageResult::ActionReady, command(link, 42, PhoneCommand::CapturePhoto));
  TEST_ASSERT_EQUAL(PhoneActionPhase::AwaitingDecision, link.actionPhase());
  TEST_ASSERT_EQUAL_UINT16(42, link.action().requestId);
  TEST_ASSERT_EQUAL(PhoneCommand::CapturePhoto, link.action().command);
  TEST_ASSERT_EQUAL(PhoneResult::WrongRequest, link.acceptAction(41, 0));
  TEST_ASSERT_EQUAL(PhoneResult::WrongRequest, link.completeAction(42, PhoneStatusCode::Completed, 1, 1));
  TEST_ASSERT_EQUAL(PhoneResult::Ok, link.acceptAction(42, 0));
  TEST_ASSERT_EQUAL(PhoneActionPhase::InProgress, link.actionPhase());
  TEST_ASSERT_EQUAL(PhoneResult::InvalidArgument,
                    link.completeAction(42, PhoneStatusCode::Busy, 0, 0));
  TEST_ASSERT_EQUAL(PhoneResult::Ok, link.completeAction(42, PhoneStatusCode::Completed, 17, 51234));
  TEST_ASSERT_EQUAL(PhoneActionPhase::None, link.actionPhase());
  expectCommandResponse(link, 42, PhoneCommand::CapturePhoto, PhoneStatusCode::Accepted);
  expectCommandResponse(link, 42, PhoneCommand::CapturePhoto, PhoneStatusCode::Completed, 17, 51234);
  TEST_ASSERT_FALSE(link.hasOutgoing());
  // A repeat of the finished request is ignored, not executed again.
  TEST_ASSERT_EQUAL(PhoneMessageResult::Ignored, command(link, 42, PhoneCommand::CapturePhoto));
  TEST_ASSERT_FALSE(link.hasOutgoing());
}

static void test_second_request_while_pending_is_busy() {
  PhoneLink link;
  startSession(link);
  TEST_ASSERT_EQUAL(PhoneMessageResult::ActionReady, command(link, 1, PhoneCommand::CapturePhoto));
  TEST_ASSERT_EQUAL(PhoneMessageResult::Ignored, command(link, 1, PhoneCommand::CapturePhoto));
  TEST_ASSERT_EQUAL(PhoneMessageResult::Responded, command(link, 2, PhoneCommand::GetStatus));
  expectCommandResponse(link, 2, PhoneCommand::GetStatus, PhoneStatusCode::Busy);
  TEST_ASSERT_EQUAL_UINT16(1, link.action().requestId);
  TEST_ASSERT_EQUAL_UINT32(1, link.status().busyRejections);
}

static void test_reject_codes() {
  PhoneLink link;
  startSession(link);
  TEST_ASSERT_EQUAL(PhoneMessageResult::ActionReady, command(link, 7, PhoneCommand::CapturePhoto));
  TEST_ASSERT_EQUAL(PhoneResult::InvalidArgument, link.rejectAction(7, PhoneStatusCode::Failed));
  TEST_ASSERT_EQUAL(PhoneResult::InvalidArgument, link.rejectAction(7, PhoneStatusCode::Completed));
  TEST_ASSERT_EQUAL(PhoneActionPhase::AwaitingDecision, link.actionPhase());
  TEST_ASSERT_EQUAL(PhoneResult::Ok, link.rejectAction(7, PhoneStatusCode::NotAllowed));
  TEST_ASSERT_EQUAL(PhoneActionPhase::None, link.actionPhase());
  expectCommandResponse(link, 7, PhoneCommand::CapturePhoto, PhoneStatusCode::NotAllowed);

  TEST_ASSERT_EQUAL(PhoneMessageResult::ActionReady, sendPhoto(link, 8, 123));
  TEST_ASSERT_EQUAL_UINT32(123, link.action().sequence);
  TEST_ASSERT_EQUAL(PhoneResult::Ok, link.rejectAction(8, PhoneStatusCode::Unavailable));
  expectCommandResponse(link, 8, PhoneCommand::SendPhoto, PhoneStatusCode::Unavailable, 123, 0);
}

// The behaviour VisionXController relies on: a decision that finds the queue
// full changes nothing, so the same request can be decided again later.
static void test_full_queue_keeps_request_pending() {
  PhoneLink link;
  startSession(link);
  TEST_ASSERT_EQUAL(PhoneMessageResult::ActionReady, command(link, 1, PhoneCommand::CapturePhoto));
  // Fill all slots with Busy replies to other requests.
  for (uint16_t id = 100; id < 100 + PhoneLink::kResponseSlots; ++id) {
    TEST_ASSERT_EQUAL(PhoneMessageResult::Responded, command(link, id, PhoneCommand::GetStatus));
  }
  TEST_ASSERT_EQUAL_UINT8(PhoneLink::kResponseSlots, link.status().queuedResponses);
  TEST_ASSERT_EQUAL(PhoneMessageResult::QueueFull, command(link, 200, PhoneCommand::GetStatus));

  TEST_ASSERT_EQUAL(PhoneResult::QueueFull, link.rejectAction(1, PhoneStatusCode::NotAllowed));
  TEST_ASSERT_EQUAL(PhoneResult::QueueFull, link.acceptAction(1, 0));
  TEST_ASSERT_EQUAL(PhoneActionPhase::AwaitingDecision, link.actionPhase());
  TEST_ASSERT_EQUAL_UINT16(1, link.action().requestId);

  uint8_t b[PhoneLink::kMaxResponseLength];
  take(link, b);  // one slot frees up
  TEST_ASSERT_EQUAL(PhoneResult::Ok, link.rejectAction(1, PhoneStatusCode::NotAllowed));
  TEST_ASSERT_EQUAL(PhoneActionPhase::None, link.actionPhase());
}

static void test_completion_waits_for_slot() {
  PhoneLink link;
  startSession(link);
  TEST_ASSERT_EQUAL(PhoneMessageResult::ActionReady, command(link, 3, PhoneCommand::CapturePhoto));
  TEST_ASSERT_EQUAL(PhoneResult::Ok, link.acceptAction(3, 0));
  // Fill the remaining slots with Busy replies to other requests.
  for (uint16_t id = 10; link.status().queuedResponses < PhoneLink::kResponseSlots; ++id) {
    command(link, id, PhoneCommand::GetStatus);
  }
  TEST_ASSERT_EQUAL(PhoneResult::QueueFull, link.completeAction(3, PhoneStatusCode::Failed, 0, 0));
  TEST_ASSERT_EQUAL(PhoneActionPhase::InProgress, link.actionPhase());
  uint8_t b[PhoneLink::kMaxResponseLength];
  take(link, b);
  TEST_ASSERT_EQUAL(PhoneResult::Ok, link.completeAction(3, PhoneStatusCode::Failed, 0, 0));
}

static void test_status_report_encoding() {
  PhoneLink link;
  startSession(link);
  TEST_ASSERT_EQUAL(PhoneMessageResult::ActionReady, command(link, 0x0102, PhoneCommand::GetStatus));
  TEST_ASSERT_EQUAL(PhoneResult::WrongRequest, link.acceptAction(0x0102, 0));
  PhoneStatusSnapshot s;
  s.state = PhoneDeviceState::Ready;
  s.storageReady = true;
  s.capacityKnown = true;
  s.freeBytes = 10u * 1024u + 1023u;
  s.imageCountKnown = true;
  s.imageCount = 31;
  TEST_ASSERT_EQUAL(PhoneResult::Ok, link.reportStatus(0x0102, s));
  TEST_ASSERT_EQUAL(PhoneActionPhase::None, link.actionPhase());
  uint8_t b[PhoneLink::kMaxResponseLength];
  const PhoneOutgoing out = take(link, b);
  TEST_ASSERT_EQUAL_UINT8(static_cast<uint8_t>(PhoneMessageType::StatusReport), out.type);
  TEST_ASSERT_EQUAL_UINT(12, out.length);
  TEST_ASSERT_EQUAL_UINT16(0x0102, be16(b));
  TEST_ASSERT_EQUAL_UINT8(static_cast<uint8_t>(PhoneDeviceState::Ready), b[2]);
  TEST_ASSERT_EQUAL_HEX8(0x07, b[3]);
  TEST_ASSERT_EQUAL_UINT32(10, be32(b + 4));  // KiB, rounded down
  TEST_ASSERT_EQUAL_UINT32(31, be32(b + 8));

  // Unknown values are reported as unknown (flag clear, field 0).
  TEST_ASSERT_EQUAL(PhoneMessageResult::ActionReady, command(link, 9, PhoneCommand::GetStatus));
  s.storageReady = false;
  s.capacityKnown = false;
  s.imageCountKnown = false;
  TEST_ASSERT_EQUAL(PhoneResult::Ok, link.reportStatus(9, s));
  take(link, b);
  TEST_ASSERT_EQUAL_HEX8(0x00, b[3]);
  TEST_ASSERT_EQUAL_UINT32(0, be32(b + 4));
  TEST_ASSERT_EQUAL_UINT32(0, be32(b + 8));
}

static void test_lending_and_retry() {
  PhoneLink link;
  TEST_ASSERT_EQUAL(PhoneMessageResult::SessionStarted, hello(link));
  PhoneOutgoing out;
  TEST_ASSERT_EQUAL(PhoneResult::Ok, link.lendOutgoing(out));
  TEST_ASSERT_FALSE(link.hasOutgoing());
  TEST_ASSERT_EQUAL(PhoneResult::AlreadyLent, link.lendOutgoing(out));
  TEST_ASSERT_EQUAL(PhoneResult::Ok, link.retryOutgoingLater());
  TEST_ASSERT_TRUE(link.hasOutgoing());  // still at the front
  TEST_ASSERT_EQUAL(PhoneResult::Ok, link.lendOutgoing(out));
  TEST_ASSERT_EQUAL(PhoneResult::Ok, link.releaseOutgoing());
  TEST_ASSERT_FALSE(link.hasOutgoing());
}

static void test_reset_keeps_lent_response_but_never_resends_it() {
  PhoneLink link;
  startSession(link);
  TEST_ASSERT_EQUAL(PhoneMessageResult::ActionReady, command(link, 5, PhoneCommand::CapturePhoto));
  TEST_ASSERT_EQUAL(PhoneResult::Ok, link.acceptAction(5, 0));
  PhoneOutgoing out;
  TEST_ASSERT_EQUAL(PhoneResult::Ok, link.lendOutgoing(out));
  const uint8_t* lentData = out.data;
  link.resetSession();
  TEST_ASSERT_EQUAL(PhoneSessionState::None, link.status().session);
  TEST_ASSERT_EQUAL(PhoneActionPhase::None, link.actionPhase());
  TEST_ASSERT_TRUE(link.status().responseLent);
  TEST_ASSERT_EQUAL_UINT16(5, be16(lentData));  // memory still valid
  // The outcome of the reset session's request is refused.
  TEST_ASSERT_EQUAL(PhoneResult::WrongRequest, link.completeAction(5, PhoneStatusCode::Completed, 1, 1));
  // A retry of the stale response drops it instead of keeping it.
  TEST_ASSERT_EQUAL(PhoneResult::Ok, link.retryOutgoingLater());
  TEST_ASSERT_FALSE(link.hasOutgoing());
  TEST_ASSERT_EQUAL_UINT8(0, link.status().queuedResponses);
}

static void test_new_hello_restarts_session_even_when_full() {
  PhoneLink link;
  startSession(link);
  for (uint16_t id = 1; id <= PhoneLink::kResponseSlots; ++id) {
    command(link, id, static_cast<PhoneCommand>(0x7F));  // UnknownCommand replies
  }
  TEST_ASSERT_EQUAL(PhoneMessageResult::QueueFull, command(link, 50, PhoneCommand::GetStatus));
  TEST_ASSERT_EQUAL(PhoneMessageResult::SessionStarted, hello(link));
  TEST_ASSERT_EQUAL_UINT8(1, link.status().queuedResponses);  // only the new HelloAck
  uint8_t b[PhoneLink::kMaxResponseLength];
  const PhoneOutgoing ack = take(link, b);
  TEST_ASSERT_EQUAL_UINT8(static_cast<uint8_t>(PhoneMessageType::HelloAck), ack.type);
}

int main(int, char**) {
  UNITY_BEGIN();
  RUN_TEST(test_initial_state);
  RUN_TEST(test_hello_variants);
  RUN_TEST(test_command_needs_session);
  RUN_TEST(test_malformed_and_unknown_commands);
  RUN_TEST(test_device_types_and_unknown_types_are_dropped);
  RUN_TEST(test_capture_accept_complete);
  RUN_TEST(test_second_request_while_pending_is_busy);
  RUN_TEST(test_reject_codes);
  RUN_TEST(test_full_queue_keeps_request_pending);
  RUN_TEST(test_completion_waits_for_slot);
  RUN_TEST(test_status_report_encoding);
  RUN_TEST(test_lending_and_retry);
  RUN_TEST(test_reset_keeps_lent_response_but_never_resends_it);
  RUN_TEST(test_new_hello_restarts_session_even_when_full);
  return UNITY_END();
}
