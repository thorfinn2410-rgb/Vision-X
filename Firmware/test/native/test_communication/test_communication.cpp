// Module 9 host tests: VisionX frame protocol v1 (CRC, encode/decode, frame
// rejections) and CommunicationManager (chunking, reassembly, duplicates,
// ordering, backpressure, timeouts, link loss) over a fake transport.
#include <string.h>
#include <unity.h>

#include "CommunicationManager.h"

using namespace visionx;
using namespace visionx::commproto;

void setUp() {}
void tearDown() {}

namespace {

// Test double only: records every frame handed over.
class FakeTransport : public ICommTransport {
 public:
  static constexpr size_t kMaxFrames = 32;
  static constexpr size_t kFrameBytes = 64;

  FakeTransport() : ready(true), generation(1), maxFrame(kFrameBytes), busy(false), fail(false),
                    count(0), lengths(), frames() {}

  bool isReady() const override { return ready; }
  uint32_t linkGeneration() const override { return generation; }
  size_t maxFrameSize() const override { return maxFrame; }
  TransportSendResult sendFrame(const uint8_t* frame, size_t length) override {
    if (busy) return TransportSendResult::Busy;
    if (fail) return TransportSendResult::Failed;
    TEST_ASSERT_TRUE(count < kMaxFrames);
    TEST_ASSERT_TRUE(length <= kFrameBytes);
    memcpy(frames[count], frame, length);
    lengths[count] = length;
    ++count;
    return TransportSendResult::Sent;
  }

  bool ready;
  uint32_t generation;
  size_t maxFrame;
  bool busy;
  bool fail;
  size_t count;
  size_t lengths[kMaxFrames];
  uint8_t frames[kMaxFrames][kFrameBytes];
};

FrameHeader header(uint8_t type, uint16_t id, uint16_t index, uint16_t count, uint32_t total,
                   uint16_t payloadLength) {
  FrameHeader h;
  h.type = type;
  h.transferId = id;
  h.chunkIndex = index;
  h.chunkCount = count;
  h.totalLength = total;
  h.payloadLength = payloadLength;
  return h;
}

const uint8_t kText[] = {'H', 'e', 'l', 'l', 'o', ' ', 'V', 'X', '!', '?'};

}  // namespace

// ---------------- Protocol codec ----------------

static void test_crc32_check_value() {
  const uint8_t check[] = {'1', '2', '3', '4', '5', '6', '7', '8', '9'};
  TEST_ASSERT_EQUAL_HEX32(0xCBF43926u, crc32End(crc32Update(crc32Begin(), check, sizeof(check))));
  // Feeding in pieces gives the same result.
  uint32_t s = crc32Begin();
  s = crc32Update(s, check, 4);
  s = crc32Update(s, check + 4, 5);
  TEST_ASSERT_EQUAL_HEX32(0xCBF43926u, crc32End(s));
  TEST_ASSERT_EQUAL_HEX32(0x00000000u, crc32End(crc32Update(crc32Begin(), check, 0)));
}

static void test_encode_layout_and_roundtrip() {
  uint8_t out[64];
  const FrameHeader h = header(7, 0x1234, 0, 1, 3, 3);
  const uint8_t payload[] = {0xAA, 0xBB, 0xCC};
  TEST_ASSERT_EQUAL_UINT(23, encodeFrame(h, payload, out, sizeof(out)));
  const uint8_t expectHeader[] = {0x56, 0x58, 1, 7, 0x12, 0x34, 0, 0, 0, 1, 0, 0, 0, 3, 0, 3};
  TEST_ASSERT_EQUAL_HEX8_ARRAY(expectHeader, out, 16);
  TEST_ASSERT_EQUAL_HEX8_ARRAY(payload, out + 20, 3);

  FrameHeader d;
  const uint8_t* p = nullptr;
  TEST_ASSERT_EQUAL(CommResult::Ok, decodeFrame(out, 23, d, p));
  TEST_ASSERT_EQUAL_UINT8(7, d.type);
  TEST_ASSERT_EQUAL_UINT16(0x1234, d.transferId);
  TEST_ASSERT_EQUAL_UINT16(0, d.chunkIndex);
  TEST_ASSERT_EQUAL_UINT16(1, d.chunkCount);
  TEST_ASSERT_EQUAL_UINT32(3, d.totalLength);
  TEST_ASSERT_EQUAL_UINT16(3, d.payloadLength);
  TEST_ASSERT_EQUAL_PTR(out + 20, p);

  size_t length = 0;
  TEST_ASSERT_EQUAL(CommResult::Ok, frameLengthFromPrefix(out, 16, length));
  TEST_ASSERT_EQUAL_UINT(23, length);
  TEST_ASSERT_EQUAL(CommResult::FrameTooShort, frameLengthFromPrefix(out, 15, length));
}

static void test_empty_message_frame() {
  uint8_t out[32];
  TEST_ASSERT_EQUAL_UINT(20, encodeFrame(header(1, 1, 0, 1, 0, 0), nullptr, out, sizeof(out)));
  FrameHeader d;
  const uint8_t* p = nullptr;
  TEST_ASSERT_EQUAL(CommResult::Ok, decodeFrame(out, 20, d, p));
  TEST_ASSERT_EQUAL_UINT32(0, d.totalLength);
}

static void test_encode_refuses_invalid_headers() {
  uint8_t out[64];
  memset(out, 0xEE, sizeof(out));
  const uint8_t payload[4] = {1, 2, 3, 4};
  TEST_ASSERT_EQUAL_UINT(0, encodeFrame(header(0, 1, 0, 1, 4, 4), payload, out, sizeof(out)));
  TEST_ASSERT_EQUAL_UINT(0, encodeFrame(header(1, 0, 0, 1, 4, 4), payload, out, sizeof(out)));
  TEST_ASSERT_EQUAL_UINT(0, encodeFrame(header(1, 1, 1, 1, 4, 4), payload, out, sizeof(out)));
  TEST_ASSERT_EQUAL_UINT(0, encodeFrame(header(1, 1, 0, 0, 4, 4), payload, out, sizeof(out)));
  TEST_ASSERT_EQUAL_UINT(0, encodeFrame(header(1, 1, 0, 1, 2, 4), payload, out, sizeof(out)));
  TEST_ASSERT_EQUAL_UINT(0, encodeFrame(header(1, 1, 0, 1, 4, 4), nullptr, out, sizeof(out)));
  TEST_ASSERT_EQUAL_UINT(0, encodeFrame(header(1, 1, 0, 1, 4, 4), payload, out, 23));
  TEST_ASSERT_EQUAL_UINT(0, encodeFrame(header(1, 1, 0, 1, 4, 4), payload, nullptr, 64));
  for (size_t i = 0; i < sizeof(out); ++i) {
    TEST_ASSERT_EQUAL_HEX8(0xEE, out[i]);  // nothing written on failure
  }
}

static void test_decode_rejections() {
  uint8_t good[64];
  const uint8_t payload[] = {9, 8, 7, 6};
  const size_t n = encodeFrame(header(2, 5, 0, 1, 4, 4), payload, good, sizeof(good));
  TEST_ASSERT_EQUAL_UINT(24, n);
  FrameHeader d;
  const uint8_t* p = nullptr;
  uint8_t f[64];

  TEST_ASSERT_EQUAL(CommResult::FrameTooShort, decodeFrame(good, 19, d, p));
  TEST_ASSERT_EQUAL(CommResult::FrameTooShort, decodeFrame(nullptr, 24, d, p));
  memcpy(f, good, n);
  f[1] = 'Y';
  TEST_ASSERT_EQUAL(CommResult::BadMagic, decodeFrame(f, n, d, p));
  memcpy(f, good, n);
  f[2] = 2;
  TEST_ASSERT_EQUAL(CommResult::UnsupportedVersion, decodeFrame(f, n, d, p));
  TEST_ASSERT_EQUAL(CommResult::LengthMismatch, decodeFrame(good, n - 1, d, p));
  memcpy(f, good, n);
  f[n] = 0;
  TEST_ASSERT_EQUAL(CommResult::LengthMismatch, decodeFrame(f, n + 1, d, p));
  memcpy(f, good, n);
  f[22] ^= 0x01;  // payload bit flip
  TEST_ASSERT_EQUAL(CommResult::CrcMismatch, decodeFrame(f, n, d, p));
  memcpy(f, good, n);
  f[5] ^= 0x01;  // header bit flip
  TEST_ASSERT_EQUAL(CommResult::CrcMismatch, decodeFrame(f, n, d, p));
}

// ---------------- CommunicationManager ----------------

static void test_begin_and_usage_errors() {
  CommunicationManager cm;
  uint8_t rx[16];
  TEST_ASSERT_EQUAL(CommResult::NotInitialized, cm.send(1, kText, 3, 0));
  TEST_ASSERT_EQUAL(CommResult::InvalidArgument, cm.begin(nullptr, 16));
  TEST_ASSERT_EQUAL(CommResult::InvalidArgument, cm.begin(rx, 0));
  TEST_ASSERT_FALSE(cm.status().initialized);
  TEST_ASSERT_EQUAL(CommResult::Ok, cm.begin(rx, sizeof(rx)));
  TEST_ASSERT_TRUE(cm.status().initialized);
  TEST_ASSERT_EQUAL(CommResult::NoTransport, cm.send(1, kText, 3, 0));
  TEST_ASSERT_EQUAL(CommResult::InvalidType, cm.send(0, kText, 3, 0));
  TEST_ASSERT_EQUAL(CommResult::InvalidArgument, cm.send(1, nullptr, 3, 0));
  TEST_ASSERT_EQUAL(CommResult::InvalidArgument, cm.cancelSend());
  TEST_ASSERT_EQUAL(CommResult::InvalidArgument, cm.releaseMessage());
  TEST_ASSERT_FALSE(cm.hasMessage());

  FakeTransport t;
  t.ready = false;
  cm.attachTransport(&t);
  TEST_ASSERT_TRUE(cm.status().transportAttached);
  TEST_ASSERT_FALSE(cm.status().transportReady);
  TEST_ASSERT_EQUAL(CommResult::TransportNotReady, cm.send(1, kText, 3, 0));
  t.maxFrame = kHeaderSize;  // no room for a payload byte
  t.ready = true;
  TEST_ASSERT_EQUAL(CommResult::FrameTooLarge, cm.send(1, kText, 3, 0));
  TEST_ASSERT_EQUAL(CommunicationManager::kMaxFrameSize, kHeaderSize + 1024);
}

static void test_chunked_send_and_loopback() {
  FakeTransport t;
  t.maxFrame = kHeaderSize + 4;  // 4 payload bytes per chunk
  CommunicationManager sender;
  uint8_t rxA[16];
  sender.begin(rxA, sizeof(rxA));
  sender.attachTransport(&t);
  TEST_ASSERT_EQUAL(CommResult::Ok, sender.send(9, kText, sizeof(kText), 100));
  TEST_ASSERT_EQUAL(CommOutgoingState::Sending, sender.status().outgoingState);
  TEST_ASSERT_EQUAL_UINT16(3, sender.status().outgoingChunkCount);
  TEST_ASSERT_EQUAL(CommResult::Busy, sender.send(9, kText, 1, 100));
  TEST_ASSERT_EQUAL_UINT(0, t.count);  // nothing is handed over before update()
  sender.update(110);
  TEST_ASSERT_EQUAL(CommOutgoingState::Sent, sender.status().outgoingState);
  TEST_ASSERT_EQUAL_UINT(3, t.count);
  TEST_ASSERT_EQUAL_UINT(24, t.lengths[0]);
  TEST_ASSERT_EQUAL_UINT(24, t.lengths[1]);
  TEST_ASSERT_EQUAL_UINT(22, t.lengths[2]);
  TEST_ASSERT_EQUAL_UINT32(3, sender.status().framesSent);
  TEST_ASSERT_EQUAL_UINT32(1, sender.status().messagesSent);

  FakeTransport rxLink;
  CommunicationManager receiver;
  uint8_t rxB[16];
  receiver.begin(rxB, sizeof(rxB));
  receiver.attachTransport(&rxLink);
  TEST_ASSERT_EQUAL(CommResult::Ok, receiver.receiveFrame(t.frames[0], t.lengths[0], 200));
  TEST_ASSERT_TRUE(receiver.status().incomingActive);
  TEST_ASSERT_EQUAL(CommResult::Ok, receiver.receiveFrame(t.frames[1], t.lengths[1], 201));
  TEST_ASSERT_EQUAL(CommResult::MessageComplete,
                    receiver.receiveFrame(t.frames[2], t.lengths[2], 202));
  TEST_ASSERT_TRUE(receiver.hasMessage());
  const CommMessage m = receiver.message();
  TEST_ASSERT_EQUAL_UINT8(9, m.type);
  TEST_ASSERT_EQUAL_UINT(sizeof(kText), m.length);
  TEST_ASSERT_EQUAL_HEX8_ARRAY(kText, m.data, sizeof(kText));
  TEST_ASSERT_EQUAL_UINT32(1, receiver.status().messagesReceived);

  // A repeat of the completed message's last chunk is a duplicate, not a new message.
  TEST_ASSERT_EQUAL(CommResult::ReceiverBusy,
                    receiver.receiveFrame(t.frames[2], t.lengths[2], 203));
  TEST_ASSERT_EQUAL(CommResult::Ok, receiver.releaseMessage());
  TEST_ASSERT_EQUAL(CommResult::DuplicateIgnored,
                    receiver.receiveFrame(t.frames[0], t.lengths[0], 204));
  TEST_ASSERT_FALSE(receiver.hasMessage());
  TEST_ASSERT_EQUAL(CommResult::InvalidArgument, receiver.releaseMessage());
}

static void test_empty_message_send() {
  FakeTransport t;
  CommunicationManager cm;
  uint8_t rx[8];
  cm.begin(rx, sizeof(rx));
  cm.attachTransport(&t);
  TEST_ASSERT_EQUAL(CommResult::Ok, cm.send(3, nullptr, 0, 0));
  cm.update(1);
  TEST_ASSERT_EQUAL(CommOutgoingState::Sent, cm.status().outgoingState);
  TEST_ASSERT_EQUAL_UINT(1, t.count);
  TEST_ASSERT_EQUAL_UINT(kHeaderSize, t.lengths[0]);

  FakeTransport link;
  CommunicationManager rxm;
  uint8_t buf[8];
  rxm.begin(buf, sizeof(buf));
  rxm.attachTransport(&link);
  TEST_ASSERT_EQUAL(CommResult::MessageComplete, rxm.receiveFrame(t.frames[0], t.lengths[0], 0));
  TEST_ASSERT_EQUAL_UINT(0, rxm.message().length);
  TEST_ASSERT_NULL(rxm.message().data);
}

static void test_frames_per_update_limit() {
  FakeTransport t;
  t.maxFrame = kHeaderSize + 1;  // one byte per chunk: 10 chunks
  CommunicationManager cm;
  uint8_t rx[8];
  cm.begin(rx, sizeof(rx));
  cm.attachTransport(&t);
  TEST_ASSERT_EQUAL(CommResult::Ok, cm.send(1, kText, sizeof(kText), 0));
  cm.update(1);
  TEST_ASSERT_EQUAL_UINT(CommunicationManager::kMaxFramesPerUpdate, t.count);
  TEST_ASSERT_EQUAL(CommOutgoingState::Sending, cm.status().outgoingState);
  cm.update(2);
  TEST_ASSERT_EQUAL_UINT(10, t.count);
  TEST_ASSERT_EQUAL(CommOutgoingState::Sent, cm.status().outgoingState);
}

static void test_backpressure_and_stall_timeout() {
  FakeTransport t;
  CommunicationManager cm;
  uint8_t rx[8];
  cm.begin(rx, sizeof(rx));
  cm.attachTransport(&t);
  t.busy = true;
  TEST_ASSERT_EQUAL(CommResult::Ok, cm.send(1, kText, 4, 1000));
  cm.update(1000 + CommunicationManager::kSendStallTimeoutMs - 1);
  TEST_ASSERT_EQUAL(CommOutgoingState::Sending, cm.status().outgoingState);
  t.busy = false;  // backpressure ends: the prepared frame goes out
  cm.update(1000 + CommunicationManager::kSendStallTimeoutMs);
  TEST_ASSERT_EQUAL(CommOutgoingState::Sent, cm.status().outgoingState);

  t.busy = true;
  TEST_ASSERT_EQUAL(CommResult::Ok, cm.send(1, kText, 4, 20000));
  cm.update(20000 + CommunicationManager::kSendStallTimeoutMs);
  TEST_ASSERT_EQUAL(CommOutgoingState::Failed, cm.status().outgoingState);
  TEST_ASSERT_EQUAL(CommResult::Timeout, cm.status().outgoingError);
}

static void test_transport_failure_and_cancel() {
  FakeTransport t;
  CommunicationManager cm;
  uint8_t rx[8];
  cm.begin(rx, sizeof(rx));
  cm.attachTransport(&t);
  t.fail = true;
  TEST_ASSERT_EQUAL(CommResult::Ok, cm.send(1, kText, 4, 0));
  cm.update(1);
  TEST_ASSERT_EQUAL(CommResult::TransportFailed, cm.status().outgoingError);
  t.fail = false;
  TEST_ASSERT_EQUAL(CommResult::Ok, cm.send(1, kText, 4, 2));
  TEST_ASSERT_EQUAL(CommResult::Ok, cm.cancelSend());
  TEST_ASSERT_EQUAL(CommOutgoingState::Failed, cm.status().outgoingState);
  TEST_ASSERT_EQUAL(CommResult::Cancelled, cm.status().outgoingError);
  cm.update(3);
  TEST_ASSERT_EQUAL_UINT(0, t.count);
  TEST_ASSERT_EQUAL_UINT32(2, cm.status().outgoingFailures);
}

static void test_link_loss_fails_outgoing_and_drops_incoming() {
  FakeTransport t;
  CommunicationManager cm;
  uint8_t rx[16];
  cm.begin(rx, sizeof(rx));
  cm.attachTransport(&t);
  t.busy = true;
  TEST_ASSERT_EQUAL(CommResult::Ok, cm.send(1, kText, 4, 0));
  uint8_t frame[64];
  const size_t n = encodeFrame(header(4, 77, 0, 2, 8, 4), kText, frame, sizeof(frame));
  TEST_ASSERT_EQUAL(CommResult::Ok, cm.receiveFrame(frame, n, 0));
  TEST_ASSERT_TRUE(cm.status().incomingActive);

  t.generation = 2;  // a new link replaced the old one
  cm.update(1);
  TEST_ASSERT_EQUAL(CommOutgoingState::Failed, cm.status().outgoingState);
  TEST_ASSERT_EQUAL(CommResult::TransportLost, cm.status().outgoingError);
  TEST_ASSERT_FALSE(cm.status().incomingActive);
  TEST_ASSERT_EQUAL(CommResult::TransportLost, cm.status().lastRejectReason);

  t.ready = false;
  cm.update(2);
  TEST_ASSERT_FALSE(cm.status().transportReady);
  TEST_ASSERT_EQUAL(CommResult::TransportNotReady, cm.receiveFrame(frame, n, 3));
  cm.attachTransport(nullptr);
  TEST_ASSERT_FALSE(cm.status().transportAttached);
  TEST_ASSERT_EQUAL(CommResult::NoTransport, cm.receiveFrame(frame, n, 4));
}

static void test_receive_ordering_and_limits() {
  FakeTransport t;
  CommunicationManager cm;
  uint8_t rx[8];
  cm.begin(rx, sizeof(rx));
  cm.attachTransport(&t);
  uint8_t f0[64], f1[64], f2[64], big[64];
  const size_t n0 = encodeFrame(header(4, 10, 0, 3, 6, 2), kText, f0, sizeof(f0));
  const size_t n1 = encodeFrame(header(4, 10, 1, 3, 6, 2), kText + 2, f1, sizeof(f1));
  const size_t n2 = encodeFrame(header(4, 10, 2, 3, 6, 2), kText + 4, f2, sizeof(f2));

  // A transfer that does not start at chunk 0 is refused.
  TEST_ASSERT_EQUAL(CommResult::OutOfOrder, cm.receiveFrame(f1, n1, 0));
  TEST_ASSERT_FALSE(cm.status().incomingActive);

  TEST_ASSERT_EQUAL(CommResult::Ok, cm.receiveFrame(f0, n0, 0));
  TEST_ASSERT_EQUAL(CommResult::DuplicateIgnored, cm.receiveFrame(f0, n0, 1));
  TEST_ASSERT_EQUAL_UINT32(1, cm.status().duplicatesIgnored);
  // Skipping chunk 1 aborts the transfer.
  TEST_ASSERT_EQUAL(CommResult::OutOfOrder, cm.receiveFrame(f2, n2, 2));
  TEST_ASSERT_FALSE(cm.status().incomingActive);
  TEST_ASSERT_EQUAL_UINT32(1, cm.status().incomingAborted);

  // Another transfer while one is active is refused without disturbing it.
  uint8_t other[64];
  const size_t no = encodeFrame(header(4, 11, 0, 1, 1, 1), kText, other, sizeof(other));
  TEST_ASSERT_EQUAL(CommResult::Ok, cm.receiveFrame(f0, n0, 3));
  TEST_ASSERT_EQUAL(CommResult::ReceiverBusy, cm.receiveFrame(other, no, 4));
  TEST_ASSERT_TRUE(cm.status().incomingActive);
  TEST_ASSERT_EQUAL(CommResult::Ok, cm.receiveFrame(f1, n1, 5));
  TEST_ASSERT_EQUAL(CommResult::MessageComplete, cm.receiveFrame(f2, n2, 6));
  TEST_ASSERT_EQUAL_HEX8_ARRAY(kText, cm.message().data, 6);
  cm.releaseMessage();

  // Larger than the 8-byte receive buffer.
  const size_t nb = encodeFrame(header(4, 12, 0, 1, 9, 9), kText, big, sizeof(big));
  TEST_ASSERT_EQUAL(CommResult::MessageTooLarge, cm.receiveFrame(big, nb, 7));

  // A corrupted frame is rejected and counted.
  f0[21] ^= 0xFF;
  TEST_ASSERT_EQUAL(CommResult::CrcMismatch, cm.receiveFrame(f0, n0, 8));
  TEST_ASSERT_EQUAL(CommResult::CrcMismatch, cm.status().lastRejectReason);
}

static void test_inconsistent_chunk_aborts() {
  FakeTransport t;
  CommunicationManager cm;
  uint8_t rx[16];
  cm.begin(rx, sizeof(rx));
  cm.attachTransport(&t);
  uint8_t f0[64], f1[64];
  const size_t n0 = encodeFrame(header(4, 20, 0, 2, 6, 3), kText, f0, sizeof(f0));
  const size_t n1 = encodeFrame(header(5, 20, 1, 2, 6, 3), kText + 3, f1, sizeof(f1));  // type changed
  TEST_ASSERT_EQUAL(CommResult::Ok, cm.receiveFrame(f0, n0, 0));
  TEST_ASSERT_EQUAL(CommResult::InconsistentTransfer, cm.receiveFrame(f1, n1, 1));
  TEST_ASSERT_FALSE(cm.status().incomingActive);

  // Last chunk shorter than the remaining length.
  uint8_t g0[64], g1[64];
  const size_t m0 = encodeFrame(header(4, 21, 0, 2, 6, 3), kText, g0, sizeof(g0));
  const size_t m1 = encodeFrame(header(4, 21, 1, 2, 6, 2), kText + 3, g1, sizeof(g1));
  TEST_ASSERT_EQUAL(CommResult::Ok, cm.receiveFrame(g0, m0, 2));
  TEST_ASSERT_EQUAL(CommResult::InconsistentTransfer, cm.receiveFrame(g1, m1, 3));
  TEST_ASSERT_FALSE(cm.hasMessage());
}

static void test_reassembly_timeout() {
  FakeTransport t;
  CommunicationManager cm;
  uint8_t rx[16];
  cm.begin(rx, sizeof(rx));
  cm.attachTransport(&t);
  uint8_t f0[64];
  const size_t n0 = encodeFrame(header(4, 30, 0, 2, 6, 3), kText, f0, sizeof(f0));
  TEST_ASSERT_EQUAL(CommResult::Ok, cm.receiveFrame(f0, n0, 1000));
  cm.update(1000 + CommunicationManager::kReassemblyTimeoutMs - 1);
  TEST_ASSERT_TRUE(cm.status().incomingActive);
  cm.update(1000 + CommunicationManager::kReassemblyTimeoutMs);
  TEST_ASSERT_FALSE(cm.status().incomingActive);
  TEST_ASSERT_EQUAL_UINT32(1, cm.status().incomingTimeouts);
  TEST_ASSERT_EQUAL(CommResult::Timeout, cm.status().lastRejectReason);
}

static void test_transfer_ids_increment() {
  FakeTransport t;
  CommunicationManager cm;
  uint8_t rx[8];
  cm.begin(rx, sizeof(rx));
  cm.attachTransport(&t);
  cm.send(1, kText, 1, 0);
  TEST_ASSERT_EQUAL_UINT16(1, cm.status().outgoingTransferId);
  cm.update(1);
  cm.send(1, kText, 1, 2);
  TEST_ASSERT_EQUAL_UINT16(2, cm.status().outgoingTransferId);
  cm.update(3);
  FrameHeader d;
  const uint8_t* p = nullptr;
  TEST_ASSERT_EQUAL(CommResult::Ok, decodeFrame(t.frames[1], t.lengths[1], d, p));
  TEST_ASSERT_EQUAL_UINT16(2, d.transferId);
}

static void test_link_changes_counter() {
  FakeTransport t;
  CommunicationManager cm;
  uint8_t rx[8];
  cm.begin(rx, sizeof(rx));
  TEST_ASSERT_EQUAL_UINT32(0, cm.status().linkChanges);
  cm.attachTransport(&t);  // a transport attached: the (empty) previous link ended
  const uint32_t base = cm.status().linkChanges;
  cm.update(1);
  TEST_ASSERT_EQUAL_UINT32(base, cm.status().linkChanges);  // same link
  t.generation = 2;  // reconnect while readiness stays true
  cm.update(2);
  TEST_ASSERT_TRUE(cm.status().transportReady);
  TEST_ASSERT_EQUAL_UINT32(base + 1, cm.status().linkChanges);
  t.ready = false;
  cm.update(3);
  TEST_ASSERT_EQUAL_UINT32(base + 2, cm.status().linkChanges);
  cm.begin(rx, sizeof(rx));  // not reset by begin()
  TEST_ASSERT_EQUAL_UINT32(base + 2, cm.status().linkChanges);
}

static void test_reconnect_discards_unconsumed_message() {
  FakeTransport t;
  CommunicationManager cm;
  uint8_t rx[16];
  cm.begin(rx, sizeof(rx));
  cm.attachTransport(&t);
  uint8_t f[64];
  const size_t n = encodeFrame(header(1, 40, 0, 1, 1, 1), kText, f, sizeof(f));  // old link's message
  TEST_ASSERT_EQUAL(CommResult::MessageComplete, cm.receiveFrame(f, n, 0));
  TEST_ASSERT_TRUE(cm.hasMessage());
  t.generation = 2;  // reconnect before the message was consumed; readiness stays true
  cm.update(1);
  TEST_ASSERT_FALSE(cm.hasMessage());  // never offered as a message of the new link
  TEST_ASSERT_EQUAL_UINT32(1, cm.status().staleMessagesDropped);
  TEST_ASSERT_EQUAL(CommResult::InvalidArgument, cm.releaseMessage());  // nothing left to release
  // A frame of the new link (even with the same transfer id) is accepted normally.
  TEST_ASSERT_EQUAL(CommResult::MessageComplete, cm.receiveFrame(f, n, 2));
  TEST_ASSERT_TRUE(cm.hasMessage());
  TEST_ASSERT_EQUAL_UINT8(1, cm.message().type);
}

static void test_frame_after_reconnect_replaces_old_message() {
  // The new link's first frame arrives before any update(): receiveFrame()
  // sees the new generation, discards the old message, then stores the new one.
  FakeTransport t;
  CommunicationManager cm;
  uint8_t rx[16];
  cm.begin(rx, sizeof(rx));
  cm.attachTransport(&t);
  uint8_t oldFrame[64], newFrame[64];
  const size_t no = encodeFrame(header(1, 7, 0, 1, 1, 1), kText, oldFrame, sizeof(oldFrame));
  const size_t nn = encodeFrame(header(2, 7, 0, 1, 1, 1), kText + 1, newFrame, sizeof(newFrame));
  TEST_ASSERT_EQUAL(CommResult::MessageComplete, cm.receiveFrame(oldFrame, no, 0));
  t.generation = 5;
  TEST_ASSERT_EQUAL(CommResult::MessageComplete, cm.receiveFrame(newFrame, nn, 1));
  TEST_ASSERT_EQUAL_UINT8(2, cm.message().type);
  TEST_ASSERT_EQUAL_HEX8(kText[1], cm.message().data[0]);
  TEST_ASSERT_EQUAL_UINT32(1, cm.status().staleMessagesDropped);
}

int main(int, char**) {
  UNITY_BEGIN();
  RUN_TEST(test_crc32_check_value);
  RUN_TEST(test_encode_layout_and_roundtrip);
  RUN_TEST(test_empty_message_frame);
  RUN_TEST(test_encode_refuses_invalid_headers);
  RUN_TEST(test_decode_rejections);
  RUN_TEST(test_begin_and_usage_errors);
  RUN_TEST(test_chunked_send_and_loopback);
  RUN_TEST(test_empty_message_send);
  RUN_TEST(test_frames_per_update_limit);
  RUN_TEST(test_backpressure_and_stall_timeout);
  RUN_TEST(test_transport_failure_and_cancel);
  RUN_TEST(test_link_loss_fails_outgoing_and_drops_incoming);
  RUN_TEST(test_receive_ordering_and_limits);
  RUN_TEST(test_inconsistent_chunk_aborts);
  RUN_TEST(test_reassembly_timeout);
  RUN_TEST(test_transfer_ids_increment);
  RUN_TEST(test_link_changes_counter);
  RUN_TEST(test_reconnect_discards_unconsumed_message);
  RUN_TEST(test_frame_after_reconnect_replaces_old_message);
  return UNITY_END();
}
