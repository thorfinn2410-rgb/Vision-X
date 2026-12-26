// Host tests: BLE framing (VXB2), frame transfer and the BLE request protocol (BleSession)
// against a fake backend. The framing vector is shared with the companion
// website's tests (src/transport/ble/ble.test.ts).
#include <string.h>
#include <unity.h>

#include <atomic>
#include <thread>

#include "BleFraming.h"
#include "BleSession.h"
#include "BleStartup.h"
#include "BleTransfer.h"

using namespace visionx;

namespace {

const char kToken[] = "ABCD2345EFGH6789JKLMNPQR";

class FakeBackend : public IBleBackend {
 public:
  ApiStatus next = ApiStatus::Ok;
  ApiResponse reply;
  ApiRequest last;
  int calls = 0;
  uint32_t lastTimeout = 0;
  bool subscribed = false;
  bool locked = false;
  const char* valid = kToken;
  DeviceSnapshot snapshot;

  FakeBackend() {
    memset(&reply, 0, sizeof(reply));
    memset(&last, 0, sizeof(last));
    memset(&snapshot, 0, sizeof(snapshot));
    snapshot.valid = true;
    snapshot.state = OperatingState::Idle;
  }
  ApiStatus call(const ApiRequest& request, ApiResponse& response, uint32_t timeoutMs) override {
    last = request;
    lastTimeout = timeoutMs;
    ++calls;
    response = reply;
    return next;
  }
  bool readSnapshot(DeviceSnapshot& out) override {
    out = snapshot;
    return true;
  }
  ApiClientActivity clientActivity() override {
    ApiClientActivity a;
    memset(&a, 0, sizeof(a));
    a.bleClients = subscribed ? 1 : 0;
    return a;
  }
  bool hasToken() override { return true; }
  AuthCheck checkToken(const char* token, size_t length, uint32_t) override {
    if (locked) return AuthCheck::LockedOut;
    if (length == 0) return AuthCheck::Missing;
    return (length == strlen(valid) && memcmp(token, valid, length) == 0) ? AuthCheck::Ok
                                                                           : AuthCheck::Invalid;
  }
  uint32_t retryAfterMs(uint32_t) override { return 30000; }
  void setSubscribed(bool on) override { subscribed = on; }
};

char out[6144];

size_t run(BleSession& s, const char* request, bool* authed = nullptr) {
  memset(out, 0, sizeof(out));
  return s.handle(request, strlen(request), 1000, out, sizeof(out), authed);
}

void authenticate(BleSession& s) {
  bool authed = false;
  run(s, "{\"v\":1,\"id\":1,\"op\":\"auth\",\"token\":\"ABCD2345EFGH6789JKLMNPQR\"}", &authed);
  TEST_ASSERT_TRUE(authed);
}

}  // namespace

// ---- framing ----------------------------------------------------------------

void test_shared_vector_splits_into_two_frames() {
  const char msg[] = "{\"v\":1,\"id\":1,\"op\":\"ping\"}";  // 26 bytes
  const size_t len = strlen(msg);
  TEST_ASSERT_EQUAL_UINT32(2, ble::frameCount(len, 20));
  uint8_t f[32];
  size_t n = ble::buildFrame(reinterpret_cast<const uint8_t*>(msg), len, 0, 20, 7, f, sizeof(f));
  TEST_ASSERT_EQUAL_UINT32(20, n);
  TEST_ASSERT_EQUAL_HEX8(0x21, f[0]);  // version 2, START
  TEST_ASSERT_EQUAL_HEX8(0x07, f[1]);
  TEST_ASSERT_EQUAL_HEX8(0x00, f[2]);  // fragment 0
  TEST_ASSERT_EQUAL_HEX8(0x00, f[3]);
  TEST_ASSERT_EQUAL_MEMORY(msg, f + 4, 16);
  n = ble::buildFrame(reinterpret_cast<const uint8_t*>(msg), len, 1, 20, 7, f, sizeof(f));
  TEST_ASSERT_EQUAL_UINT32(14, n);
  TEST_ASSERT_EQUAL_HEX8(0x22, f[0]);  // END
  TEST_ASSERT_EQUAL_HEX8(0x07, f[1]);
  TEST_ASSERT_EQUAL_HEX8(0x00, f[2]);  // fragment 1
  TEST_ASSERT_EQUAL_HEX8(0x01, f[3]);
  TEST_ASSERT_EQUAL_MEMORY(msg + 16, f + 4, 10);
  TEST_ASSERT_EQUAL_UINT32(1, ble::frameCount(5, 20));
  TEST_ASSERT_EQUAL_UINT32(0, ble::frameCount(0, 20));
  TEST_ASSERT_EQUAL_UINT32(0, ble::frameCount(5, 4));
  TEST_ASSERT_EQUAL_UINT32(65536, ble::frameCount(65536, 5));  // the 16-bit index limit
  TEST_ASSERT_EQUAL_UINT32(0, ble::frameCount(65537, 5));
}

void test_reassembler_round_trip_at_many_frame_sizes() {
  char msg[700];
  for (size_t i = 0; i < sizeof(msg); ++i) msg[i] = static_cast<char>('a' + i % 26);
  uint8_t buffer[1024];
  for (size_t maxFrame = 5; maxFrame <= 262; maxFrame += 37) {
    ble::Reassembler r(buffer, sizeof(buffer));
    const size_t count = ble::frameCount(sizeof(msg), maxFrame);
    ble::FeedResult last = ble::FeedResult::Partial;
    for (size_t i = 0; i < count; ++i) {
      uint8_t f[300];
      const size_t n = ble::buildFrame(reinterpret_cast<const uint8_t*>(msg), sizeof(msg), i,
                                       maxFrame, 3, f, sizeof(f));
      last = r.feed(f, n);
      TEST_ASSERT_TRUE(i + 1 == count ? last == ble::FeedResult::Message
                                      : last == ble::FeedResult::Partial);
    }
    TEST_ASSERT_EQUAL_UINT32(sizeof(msg), r.length());
    TEST_ASSERT_EQUAL_MEMORY(msg, r.data(), sizeof(msg));
  }
}

// Inbound and outbound frames share one limit: min(ATT_MTU - 3, 512), so a
// frame built for the largest MTU (517) is still an accepted inbound frame.
void test_frame_limit_follows_mtu_and_att_maximum() {
  TEST_ASSERT_EQUAL_UINT32(20, ble::maxFrameForMtu(0));
  TEST_ASSERT_EQUAL_UINT32(20, ble::maxFrameForMtu(22));
  TEST_ASSERT_EQUAL_UINT32(20, ble::maxFrameForMtu(23));
  TEST_ASSERT_EQUAL_UINT32(182, ble::maxFrameForMtu(185));
  TEST_ASSERT_EQUAL_UINT32(512, ble::maxFrameForMtu(515));
  TEST_ASSERT_EQUAL_UINT32(512, ble::maxFrameForMtu(517));
  TEST_ASSERT_EQUAL_UINT32(512, ble::maxFrameForMtu(0xFFFF));
  TEST_ASSERT_EQUAL_UINT32(512, ble::kMaxFrame);

  char msg[1500];
  for (size_t i = 0; i < sizeof(msg); ++i) msg[i] = static_cast<char>('A' + i % 26);
  const size_t maxFrame = ble::maxFrameForMtu(517);
  const size_t count = ble::frameCount(sizeof(msg), maxFrame);
  TEST_ASSERT_EQUAL_UINT32(3, count);  // 508 payload bytes per frame
  uint8_t buffer[2048];
  ble::Reassembler r(buffer, sizeof(buffer));
  for (size_t i = 0; i < count; ++i) {
    uint8_t f[ble::kMaxFrame];
    const size_t n = ble::buildFrame(reinterpret_cast<const uint8_t*>(msg), sizeof(msg), i, maxFrame,
                                     9, f, sizeof(f));
    TEST_ASSERT_TRUE(n > 0 && n <= ble::kMaxFrame);
    TEST_ASSERT_EQUAL_UINT32(i + 1 < count ? 512 : 1500 - 2 * 508 + 4, n);
    r.feed(f, n);
  }
  TEST_ASSERT_EQUAL_UINT32(sizeof(msg), r.length());
  TEST_ASSERT_EQUAL_MEMORY(msg, r.data(), sizeof(msg));
}

void test_reassembler_rejects_bad_frames() {
  uint8_t buffer[8];
  ble::Reassembler r(buffer, sizeof(buffer));
  const uint8_t shortFrame[] = {0x23, 0x01, 0x00, 0x00};
  TEST_ASSERT_TRUE(r.feed(shortFrame, sizeof(shortFrame)) == ble::FeedResult::BadHeader);
  const uint8_t v1[] = {0x13, 0x01, 'x'};  // the old 2-byte header
  TEST_ASSERT_TRUE(r.feed(v1, sizeof(v1)) == ble::FeedResult::BadVersion);
  const uint8_t v1Long[] = {0x13, 0x01, 'x', 'y', 'z'};
  TEST_ASSERT_TRUE(r.feed(v1Long, sizeof(v1Long)) == ble::FeedResult::BadVersion);
  const uint8_t reserved[] = {0x27, 0x01, 0x00, 0x00, 'x'};
  TEST_ASSERT_TRUE(r.feed(reserved, sizeof(reserved)) == ble::FeedResult::BadHeader);
  const uint8_t startNotZero[] = {0x23, 0x01, 0x00, 0x01, 'x'};
  TEST_ASSERT_TRUE(r.feed(startNotZero, sizeof(startNotZero)) == ble::FeedResult::BadHeader);
  const uint8_t big[] = {0x23, 0x01, 0x00, 0x00, '1', '2', '3', '4', '5', '6', '7', '8', '9'};
  TEST_ASSERT_TRUE(r.feed(big, sizeof(big)) == ble::FeedResult::TooLarge);
  const uint8_t whole[] = {0x23, 0x09, 0x00, 0x00, 'o', 'k'};
  TEST_ASSERT_TRUE(r.feed(whole, sizeof(whole)) == ble::FeedResult::Message);
  TEST_ASSERT_EQUAL_UINT32(2, r.length());
}

// Frames of a 4-fragment message "aabbccdd" (counter c), fragment i.
void fragment(uint8_t c, uint16_t i, uint8_t out[6]) {
  out[0] = static_cast<uint8_t>(0x20 | (i == 0 ? 0x01 : 0) | (i == 3 ? 0x02 : 0));
  out[1] = c;
  out[2] = static_cast<uint8_t>(i >> 8);
  out[3] = static_cast<uint8_t>(i & 0xFF);
  out[4] = out[5] = static_cast<uint8_t>('a' + i);
}

ble::FeedResult feedFragment(ble::Reassembler& r, uint8_t c, uint16_t i) {
  uint8_t f[6];
  fragment(c, i, f);
  return r.feed(f, sizeof(f));
}

void test_unexpected_continuation_is_out_of_sequence() {
  uint8_t buffer[64];
  ble::Reassembler r(buffer, sizeof(buffer));
  TEST_ASSERT_TRUE(feedFragment(r, 5, 1) == ble::FeedResult::OutOfSequence);  // no START
  TEST_ASSERT_TRUE(feedFragment(r, 5, 2) == ble::FeedResult::Discarded);      // one error, not one per frame
  TEST_ASSERT_TRUE(feedFragment(r, 5, 0) == ble::FeedResult::Partial);
  TEST_ASSERT_TRUE(feedFragment(r, 6, 1) == ble::FeedResult::OutOfSequence);  // other counter
  TEST_ASSERT_FALSE(r.inProgress());
  TEST_ASSERT_TRUE(feedFragment(r, 5, 1) == ble::FeedResult::Discarded);  // rest of 5: quiet
}

void test_missing_middle_fragment_drops_the_message() {
  uint8_t buffer[64];
  ble::Reassembler r(buffer, sizeof(buffer));
  TEST_ASSERT_TRUE(feedFragment(r, 1, 0) == ble::FeedResult::Partial);
  TEST_ASSERT_TRUE(feedFragment(r, 1, 1) == ble::FeedResult::Partial);
  TEST_ASSERT_TRUE(feedFragment(r, 1, 3) == ble::FeedResult::Missing);  // 2 lost, END arrives
  TEST_ASSERT_FALSE(r.inProgress());
  // Without the index, version 1 would have completed "aabbdd" here.
  TEST_ASSERT_TRUE(feedFragment(r, 1, 2) == ble::FeedResult::Discarded);
  for (uint16_t i = 0; i < 4; ++i) {
    TEST_ASSERT_TRUE(feedFragment(r, 2, i) == (i == 3 ? ble::FeedResult::Message : ble::FeedResult::Partial));
  }
  TEST_ASSERT_EQUAL_MEMORY("aabbccdd", r.data(), 8);
}

void test_duplicate_and_out_of_order_fragments_drop_the_message() {
  uint8_t buffer[64];
  ble::Reassembler r(buffer, sizeof(buffer));
  // Duplicate middle fragment.
  TEST_ASSERT_TRUE(feedFragment(r, 1, 0) == ble::FeedResult::Partial);
  TEST_ASSERT_TRUE(feedFragment(r, 1, 1) == ble::FeedResult::Partial);
  TEST_ASSERT_TRUE(feedFragment(r, 1, 1) == ble::FeedResult::Duplicate);
  TEST_ASSERT_TRUE(feedFragment(r, 1, 2) == ble::FeedResult::Discarded);
  TEST_ASSERT_TRUE(feedFragment(r, 1, 3) == ble::FeedResult::Discarded);
  // Repeated START of the message in progress.
  TEST_ASSERT_TRUE(feedFragment(r, 2, 0) == ble::FeedResult::Partial);
  TEST_ASSERT_TRUE(feedFragment(r, 2, 0) == ble::FeedResult::Duplicate);
  // Out of order: 0, 2, 1, 3.
  TEST_ASSERT_TRUE(feedFragment(r, 3, 0) == ble::FeedResult::Partial);
  TEST_ASSERT_TRUE(feedFragment(r, 3, 2) == ble::FeedResult::Missing);
  TEST_ASSERT_TRUE(feedFragment(r, 3, 1) == ble::FeedResult::Discarded);
  TEST_ASSERT_TRUE(feedFragment(r, 3, 3) == ble::FeedResult::Discarded);
  // A new message after all of that.
  for (uint16_t i = 0; i < 4; ++i) feedFragment(r, 4, i);
  TEST_ASSERT_EQUAL_UINT32(8, r.length());
  TEST_ASSERT_EQUAL_MEMORY("aabbccdd", r.data(), 8);
}

void test_lost_final_fragment_is_abandoned_and_the_next_message_arrives() {
  uint8_t buffer[64];
  ble::Reassembler r(buffer, sizeof(buffer));
  // END of message 1 never arrives; the worker's partial timeout abandons it.
  TEST_ASSERT_TRUE(feedFragment(r, 1, 0) == ble::FeedResult::Partial);
  TEST_ASSERT_TRUE(feedFragment(r, 1, 1) == ble::FeedResult::Partial);
  TEST_ASSERT_TRUE(feedFragment(r, 1, 2) == ble::FeedResult::Partial);
  TEST_ASSERT_TRUE(r.inProgress());
  r.abandon();
  TEST_ASSERT_FALSE(r.inProgress());
  TEST_ASSERT_TRUE(feedFragment(r, 1, 3) == ble::FeedResult::Discarded);  // late END: not completed
  for (uint16_t i = 0; i < 4; ++i) {
    TEST_ASSERT_TRUE(feedFragment(r, 2, i) == (i == 3 ? ble::FeedResult::Message : ble::FeedResult::Partial));
  }
  TEST_ASSERT_EQUAL_MEMORY("aabbccdd", r.data(), 8);
  // Lost END, then the next message's START before any timeout: replaces it.
  TEST_ASSERT_TRUE(feedFragment(r, 3, 0) == ble::FeedResult::Partial);
  TEST_ASSERT_TRUE(feedFragment(r, 3, 1) == ble::FeedResult::Partial);
  for (uint16_t i = 0; i < 4; ++i) feedFragment(r, 4, i);
  TEST_ASSERT_EQUAL_UINT32(8, r.length());
  TEST_ASSERT_EQUAL_MEMORY("aabbccdd", r.data(), 8);
}

// ---- transfer ---------------------------------------------------------------

// Records accepted frames; fails chosen frame indices on every attempt.
class FakeSink : public ble::IFrameSink {
 public:
  bool up = true;
  int failIndex = -1;      // frame index that always fails
  int failAttemptsLeft = 0;  // or: fail this many attempts in total, then succeed
  int attempts = 0;
  int failedAttempts = 0;
  int betweens = 0;
  int sent = 0;
  int maxIndexSent = -1;
  uint8_t received[2048];
  ble::Reassembler receiver{received, sizeof(received)};
  ble::FeedResult lastFed = ble::FeedResult::Partial;

  bool linkUp() override { return up; }
  bool sendFrame(const uint8_t* frame, size_t length) override {
    ++attempts;
    const int index = (frame[2] << 8) | frame[3];
    if (index == failIndex || failAttemptsLeft > 0) {
      if (failAttemptsLeft > 0) --failAttemptsLeft;
      return false;
    }
    ++sent;
    if (index > maxIndexSent) maxIndexSent = index;
    lastFed = receiver.feed(frame, length);  // what the website would see
    return true;
  }
  void afterFailedAttempt() override { ++failedAttempts; }
  void betweenFrames() override { ++betweens; }
};

void makeText(char* out, size_t n) {
  for (size_t i = 0; i < n; ++i) out[i] = static_cast<char>('a' + i % 26);
}

ble::SendReport sendText(FakeSink& sink, const char* text, size_t n, uint8_t counter) {
  uint8_t frame[ble::kMaxFrame];
  return ble::sendFramedMessage(reinterpret_cast<const uint8_t*>(text), n, 20, counter, 5, frame,
                                sizeof(frame), sink);
}

void test_send_all_retries_of_first_frame_fail() {
  FakeSink sink;
  sink.failIndex = 0;
  char text[100];
  makeText(text, sizeof(text));  // 7 frames of 16 bytes
  const ble::SendReport r = sendText(sink, text, sizeof(text), 1);
  TEST_ASSERT_TRUE(r.result == ble::SendResult::FrameFailed);
  TEST_ASSERT_EQUAL_UINT32(7, r.frames);
  TEST_ASSERT_EQUAL_UINT32(0, r.framesSent);
  TEST_ASSERT_EQUAL_UINT32(0, r.failedFrame);
  TEST_ASSERT_EQUAL_INT(5, sink.attempts);  // every attempt, then nothing more
  TEST_ASSERT_EQUAL_INT(5, sink.failedAttempts);
  TEST_ASSERT_EQUAL_INT(0, sink.sent);
}

void test_send_middle_frame_failure_sends_no_continuation() {
  FakeSink sink;
  sink.failIndex = 3;
  char text[100];
  makeText(text, sizeof(text));
  const ble::SendReport r = sendText(sink, text, sizeof(text), 1);
  TEST_ASSERT_TRUE(r.result == ble::SendResult::FrameFailed);
  TEST_ASSERT_EQUAL_UINT32(3, r.framesSent);
  TEST_ASSERT_EQUAL_UINT32(3, r.failedFrame);
  TEST_ASSERT_EQUAL_INT(2, sink.maxIndexSent);  // frames 4..6 never sent
  TEST_ASSERT_EQUAL_INT(3 + 5, sink.attempts);
  TEST_ASSERT_TRUE(sink.receiver.inProgress());  // the receiver holds a partial message
}

void test_send_recovers_after_transient_failures_and_after_a_failed_message() {
  FakeSink sink;
  char text[100];
  makeText(text, sizeof(text));
  sink.failIndex = 3;
  TEST_ASSERT_TRUE(sendText(sink, text, sizeof(text), 1).result == ble::SendResult::FrameFailed);
  // The next, independent message: a new counter and START; the receiver
  // drops the partial one and gets this message whole.
  sink.failIndex = -1;
  sink.failAttemptsLeft = 4;  // the first frame needs all 5 attempts
  char second[50];
  for (size_t i = 0; i < sizeof(second); ++i) second[i] = static_cast<char>('A' + i % 26);
  const ble::SendReport r = sendText(sink, second, sizeof(second), 2);
  TEST_ASSERT_TRUE(r.result == ble::SendResult::Sent);
  TEST_ASSERT_EQUAL_UINT32(r.frames, r.framesSent);
  TEST_ASSERT_TRUE(sink.lastFed == ble::FeedResult::Message);
  TEST_ASSERT_EQUAL_UINT32(sizeof(second), sink.receiver.length());
  TEST_ASSERT_EQUAL_MEMORY(second, sink.receiver.data(), sizeof(second));
}

void test_send_stops_when_the_link_goes_down() {
  FakeSink sink;
  sink.up = false;
  char text[40];
  makeText(text, sizeof(text));
  TEST_ASSERT_TRUE(sendText(sink, text, sizeof(text), 1).result == ble::SendResult::LinkDown);
  TEST_ASSERT_EQUAL_INT(0, sink.attempts);
  TEST_ASSERT_TRUE(sendText(sink, text, 0, 1).result == ble::SendResult::Invalid);
}

// A FreeRTOS-like queue that holds `depth` frames.
class FakeQueue : public ble::IInboundQueue {
 public:
  explicit FakeQueue(size_t depth) : depth_(depth) {}
  bool tryPush(const ble::InboundFrame& f) override {
    if (count_ == depth_) return false;
    items_[(head_ + count_++) % kCap] = f;
    return true;
  }
  bool pop(ble::InboundFrame& f) {
    if (count_ == 0) return false;
    f = items_[head_];
    head_ = (head_ + 1) % kCap;
    --count_;
    return true;
  }

 private:
  static const size_t kCap = 8;
  ble::InboundFrame items_[kCap];
  size_t depth_;
  size_t head_ = 0;
  size_t count_ = 0;
};

void writeFragment(ble::InboundWriter& w, FakeQueue& q, uint8_t c, uint16_t i) {
  uint8_t f[6];
  fragment(c, i, f);
  w.write(f, sizeof(f), q);
}

void test_inbound_queue_overflow_abandons_the_message() {
  ble::InboundWriter writer;
  FakeQueue queue(2);
  uint8_t buffer[64];
  ble::InboundReader reader(buffer, sizeof(buffer));
  ble::InboundFrame f;
  // Fragments 0 and 1 fit, 2 is dropped (queue full), the worker drains, 3 arrives.
  writeFragment(writer, queue, 1, 0);
  writeFragment(writer, queue, 1, 1);
  writeFragment(writer, queue, 1, 2);
  TEST_ASSERT_EQUAL_UINT32(1, writer.dropped());
  while (queue.pop(f)) {
    const ble::InboundResult r = reader.take(f);
    TEST_ASSERT_FALSE(r.framesLost);
    TEST_ASSERT_TRUE(r.fed == ble::FeedResult::Partial);
  }
  writeFragment(writer, queue, 1, 3);
  TEST_ASSERT_TRUE(queue.pop(f));
  ble::InboundResult r = reader.take(f);
  TEST_ASSERT_TRUE(r.framesLost);                       // reported once, at the gap
  TEST_ASSERT_TRUE(r.fed == ble::FeedResult::Discarded);  // never completed as "aabbdd"
  TEST_ASSERT_FALSE(reader.reassembler().inProgress());
  // Lost last frames: found when the queue is empty.
  writeFragment(writer, queue, 2, 0);
  writeFragment(writer, queue, 2, 1);
  writeFragment(writer, queue, 2, 2);  // dropped
  writeFragment(writer, queue, 2, 3);  // dropped
  while (queue.pop(f)) TEST_ASSERT_FALSE(reader.take(f).framesLost);
  TEST_ASSERT_TRUE(reader.reassembler().inProgress());
  TEST_ASSERT_TRUE(reader.checkIdle(writer.dropped()));
  TEST_ASSERT_FALSE(reader.reassembler().inProgress());
  TEST_ASSERT_FALSE(reader.checkIdle(writer.dropped()));  // not reported twice
  // The next message arrives whole.
  for (uint16_t i = 0; i < 4; ++i) {
    writeFragment(writer, queue, 3, i);
    TEST_ASSERT_TRUE(queue.pop(f));
    r = reader.take(f);
    TEST_ASSERT_FALSE(r.framesLost);
  }
  TEST_ASSERT_TRUE(r.fed == ble::FeedResult::Message);
  TEST_ASSERT_EQUAL_MEMORY("aabbccdd", reader.reassembler().data(), 8);
  // Invalid lengths count as drops too.
  TEST_ASSERT_FALSE(writer.write(f.data, 0, queue));
  TEST_ASSERT_EQUAL_UINT32(4, writer.dropped());
}

// The drop count is written by one task (the Bluetooth callback) and read by
// others (worker, status()). Readers must only ever see values that were
// actually reached, never a torn or decreasing one.
class CountingQueue : public ble::IInboundQueue {
 public:
  bool tryPush(const ble::InboundFrame&) override { return (++calls_ % 3) == 0; }  // 1 in 3 fits
  uint32_t accepted() const { return calls_ / 3; }

 private:
  uint32_t calls_ = 0;
};

void test_inbound_drop_count_snapshots_from_another_thread() {
  ble::InboundWriter writer;
  CountingQueue queue;
  const uint32_t kWrites = 200000;
  std::atomic<bool> done(false);
  std::thread bluetooth([&]() {
    uint8_t f[6];
    fragment(1, 0, f);
    for (uint32_t i = 0; i < kWrites; ++i) writer.write(f, sizeof(f), queue);
    done.store(true);
  });
  uint32_t last = 0;
  bool ordered = true;
  while (!done.load()) {
    const uint32_t now = writer.dropped();
    if (now < last || now > kWrites) ordered = false;
    last = now;
  }
  bluetooth.join();
  TEST_ASSERT_TRUE(ordered);
  TEST_ASSERT_EQUAL_UINT32(kWrites - queue.accepted(), writer.dropped());
}

// ---- protocol ---------------------------------------------------------------

void test_info_reports_protocol_and_framing_versions_like_gatt_info() {
  FakeBackend b;
  BleSession s(b);
  run(s, "{\"v\":1,\"id\":3,\"op\":\"info\"}");
  TEST_ASSERT_NOT_NULL(strstr(out, "\"protocol\":1,\"framing\":2"));
  // The GATT Info characteristic writes the same two fields with the same helper.
  char fields[64];
  JsonWriter w(fields, sizeof(fields));
  w.beginObject();
  writeBleVersionFields(w);
  w.endObject();
  TEST_ASSERT_TRUE(w.ok());
  TEST_ASSERT_EQUAL_STRING("{\"protocol\":1,\"framing\":2}", w.c_str());
  TEST_ASSERT_EQUAL_UINT8(kBleProtocolVersion, 1);
  TEST_ASSERT_EQUAL_UINT8(ble::kFrameVersion, 2);
}

void test_info_carries_the_v2_fields_from_the_snapshot() {
  FakeBackend b;
  strcpy(b.snapshot.deviceId, "vx-3485180abcef");
  b.snapshot.bootId = 0x12345678u;
  b.snapshot.storage.cardIdKnown = true;
  strcpy(b.snapshot.storage.cardId, "0011223344556677");
  b.snapshot.uptimeMs = 1000;
  BleSession s(b);
  run(s, "{\"v\":1,\"id\":3,\"op\":\"info\"}");
  TEST_ASSERT_NOT_NULL(strstr(out, "\"apiVersion\":2,"));
  TEST_ASSERT_NOT_NULL(strstr(out, "\"deviceId\":\"vx-3485180abcef\",\"cardId\":\"0011223344556677\","
                                   "\"bootId\":\"12345678\",\"displayWindowPages\":7,"));
  TEST_ASSERT_NOT_NULL(strstr(out, "\"time\":{\"valid\":false,\"epochMs\":null}"));
  TEST_ASSERT_NOT_NULL(strstr(out, "\"features\":[\"range\",\"crc32\",\"mediaIndex\",\"after\","));
  TEST_ASSERT_NOT_NULL(strstr(out, "\"transport\":\"ble\",\"protocol\":1,\"framing\":2}"));
}

void test_photos_after_paging_like_http() {
  FakeBackend b;
  BleSession s(b);
  authenticate(s);
  run(s, "{\"v\":1,\"id\":2,\"op\":\"photos\",\"before\":9,\"after\":3}");
  TEST_ASSERT_NOT_NULL(strstr(out, "\"status\":400"));
  TEST_ASSERT_NOT_NULL(strstr(out, "before and after cannot be combined"));
  run(s, "{\"v\":1,\"id\":3,\"op\":\"photos\",\"after\":-1}");
  TEST_ASSERT_NOT_NULL(strstr(out, "after must be a photo id (0-999999)"));
  run(s, "{\"v\":1,\"id\":4,\"op\":\"photos\",\"after\":1000000}");
  TEST_ASSERT_NOT_NULL(strstr(out, "\"status\":400"));
  b.reply.value0 = 1;
  b.reply.value1 = 5;
  run(s, "{\"v\":1,\"id\":5,\"op\":\"photos\",\"after\":3,\"limit\":2}");
  TEST_ASSERT_TRUE(b.last.type == ApiRequestType::ListPhotos);
  TEST_ASSERT_TRUE(b.last.option);
  TEST_ASSERT_EQUAL_UINT32(3, b.last.arg2);
  TEST_ASSERT_EQUAL_UINT32(0, b.last.arg0);
  TEST_ASSERT_EQUAL_UINT32(2, b.last.arg1);
  TEST_ASSERT_NOT_NULL(strstr(out, "\"before\":null,\"after\":3,\"limit\":2,"));
  run(s, "{\"v\":1,\"id\":6,\"op\":\"photos\",\"before\":9}");
  TEST_ASSERT_FALSE(b.last.option);
  TEST_ASSERT_EQUAL_UINT32(9, b.last.arg0);
  TEST_ASSERT_NOT_NULL(strstr(out, "\"before\":9,\"after\":null,"));
}

void test_info_and_ping_before_auth_other_ops_refused() {
  FakeBackend b;
  BleSession s(b);
  run(s, "{\"v\":1,\"id\":3,\"op\":\"info\"}");
  TEST_ASSERT_NOT_NULL(strstr(out, "{\"id\":3,\"ok\":true,\"result\":{\"name\":\"VisionX V1\""));
  TEST_ASSERT_NOT_NULL(strstr(out, "\"transport\":\"ble\""));
  run(s, "{\"v\":1,\"id\":4,\"op\":\"ping\"}");
  TEST_ASSERT_NOT_NULL(strstr(out, "\"pong\":true"));
  run(s, "{\"v\":1,\"id\":5,\"op\":\"capture\"}");
  TEST_ASSERT_NOT_NULL(strstr(out, "\"status\":401"));
  TEST_ASSERT_EQUAL_INT(0, b.calls);
}

void test_wrong_code_and_lockout() {
  FakeBackend b;
  BleSession s(b);
  run(s, "{\"v\":1,\"id\":1,\"op\":\"auth\",\"token\":\"WRONGWRONGWRONGWRONGWRON\"}");
  TEST_ASSERT_NOT_NULL(strstr(out, "\"status\":401,\"error\":{\"code\":\"Unauthorized\""));
  TEST_ASSERT_FALSE(s.authenticated());
  b.locked = true;
  run(s, "{\"v\":1,\"id\":2,\"op\":\"auth\",\"token\":\"ABCD2345EFGH6789JKLMNPQR\"}");
  TEST_ASSERT_NOT_NULL(strstr(out, "\"status\":429"));
  TEST_ASSERT_NOT_NULL(strstr(out, "\"retryAfterS\":30"));
  TEST_ASSERT_FALSE(b.subscribed);
}

void test_auth_subscribes_and_status_uses_the_http_writer() {
  FakeBackend b;
  BleSession s(b);
  authenticate(s);
  TEST_ASSERT_TRUE(b.subscribed);
  run(s, "{\"v\":1,\"id\":9,\"op\":\"status\"}");
  TEST_ASSERT_NOT_NULL(strstr(out, "{\"id\":9,\"ok\":true,\"result\":{\"apiVersion\":2,\"device\":{\"state\":\"Idle\""));
  TEST_ASSERT_NOT_NULL(strstr(out, "\"bluetooth\":1"));
}

void test_capture_ok_and_busy() {
  FakeBackend b;
  BleSession s(b);
  authenticate(s);
  b.reply.value0 = 38;
  b.reply.value1 = 48211;
  strcpy(b.reply.name, "IMG_000038.jpg");
  run(s, "{\"v\":1,\"id\":2,\"op\":\"capture\"}");
  TEST_ASSERT_TRUE(b.last.type == ApiRequestType::Capture);
  TEST_ASSERT_EQUAL_UINT32(BleSession::kCaptureTimeoutMs, b.lastTimeout);
  TEST_ASSERT_NOT_NULL(strstr(out, "\"photo\":{\"id\":38,\"name\":\"IMG_000038.jpg\",\"sizeBytes\":48211,"
                                    "\"crc32\":null,\"crcOffset\":null,\"capturedAt\":null,\"timeValid\":false}"));
  b.next = ApiStatus::Busy;
  b.snapshot.state = OperatingState::Recording;
  run(s, "{\"v\":1,\"id\":3,\"op\":\"capture\"}");
  TEST_ASSERT_NOT_NULL(strstr(out, "\"status\":409,\"error\":{\"code\":\"Busy\",\"message\":\"Device is busy (Recording)\""));
}

void test_display_text_clear_limits_and_error_screen() {
  FakeBackend b;
  BleSession s(b);
  authenticate(s);
  b.reply.value0 = 2;
  run(s, "{\"v\":1,\"id\":2,\"op\":\"display\",\"text\":\"Hello \\u00e9\",\"durationMs\":5000}");
  TEST_ASSERT_TRUE(b.last.type == ApiRequestType::ShowText);
  TEST_ASSERT_EQUAL_STRING("Hello \xC3\xA9", b.last.text);
  TEST_ASSERT_EQUAL_UINT32(5000, b.last.arg0);
  TEST_ASSERT_NOT_NULL(strstr(out, "\"cleared\":false,\"pages\":2"));
  run(s, "{\"v\":1,\"id\":3,\"op\":\"display\",\"text\":\"\"}");
  TEST_ASSERT_TRUE(b.last.type == ApiRequestType::ClearText);
  run(s, "{\"v\":1,\"id\":4,\"op\":\"display\",\"text\":\"x\",\"durationMs\":700000}");
  TEST_ASSERT_NOT_NULL(strstr(out, "\"status\":400"));
  static char longText[700];
  strcpy(longText, "{\"v\":1,\"id\":5,\"op\":\"display\",\"text\":\"");
  for (int i = 0; i < 500; ++i) strcat(longText, "a");
  strcat(longText, "\"}");
  run(s, longText);
  TEST_ASSERT_NOT_NULL(strstr(out, "\"status\":413,\"error\":{\"code\":\"TextTooLong\""));
  b.next = ApiStatus::NotAllowed;
  run(s, "{\"v\":1,\"id\":6,\"op\":\"display\",\"text\":\"x\"}");
  TEST_ASSERT_NOT_NULL(strstr(out, "\"code\":\"ErrorScreenActive\""));
}

void test_video_and_photos_validate_like_http() {
  FakeBackend b;
  BleSession s(b);
  authenticate(s);
  run(s, "{\"v\":1,\"id\":2,\"op\":\"videoStart\",\"durationMs\":500}");
  TEST_ASSERT_NOT_NULL(strstr(out, "\"status\":400"));
  b.reply.value0 = 10000;
  run(s, "{\"v\":1,\"id\":3,\"op\":\"videoStart\",\"durationMs\":10000}");
  TEST_ASSERT_TRUE(b.last.type == ApiRequestType::StartVideo);
  TEST_ASSERT_NOT_NULL(strstr(out, "\"recording\":true,\"durationMs\":10000"));
  b.next = ApiStatus::StorageFull;
  run(s, "{\"v\":1,\"id\":4,\"op\":\"videoStart\"}");
  TEST_ASSERT_NOT_NULL(strstr(out, "\"status\":507,\"error\":{\"code\":\"StorageFull\""));
  b.next = ApiStatus::Ok;
  run(s, "{\"v\":1,\"id\":5,\"op\":\"photos\",\"limit\":11}");
  TEST_ASSERT_NOT_NULL(strstr(out, "\"status\":400"));
  memset(&b.reply, 0, sizeof(b.reply));
  run(s, "{\"v\":1,\"id\":6,\"op\":\"photos\",\"limit\":5}");
  TEST_ASSERT_TRUE(b.last.type == ApiRequestType::ListPhotos);
  TEST_ASSERT_EQUAL_UINT32(5, b.last.arg1);
  TEST_ASSERT_NOT_NULL(strstr(out, "\"photos\":[]"));
}

void test_rotated_code_ends_the_session_and_reset_wipes() {
  FakeBackend b;
  BleSession s(b);
  authenticate(s);
  b.valid = "NEWC2345EFGH6789JKLMNPQR";
  run(s, "{\"v\":1,\"id\":2,\"op\":\"status\"}");
  TEST_ASSERT_NOT_NULL(strstr(out, "\"status\":401"));
  TEST_ASSERT_FALSE(s.authenticated());
  TEST_ASSERT_FALSE(b.subscribed);
  b.valid = kToken;
  authenticate(s);
  s.reset();
  TEST_ASSERT_FALSE(s.authenticated());
  TEST_ASSERT_FALSE(b.subscribed);
}

// Regression: after `auth new`, an idle client (no commands) kept receiving
// events; BleLink now revalidates before forwarding them.
void test_revalidate_ends_an_idle_session_after_auth_new() {
  FakeBackend b;
  BleSession s(b);
  authenticate(s);
  TEST_ASSERT_TRUE(s.revalidate(2000));
  TEST_ASSERT_TRUE(b.subscribed);
  b.valid = "NEWC2345EFGH6789JKLMNPQR";
  TEST_ASSERT_FALSE(s.revalidate(3000));
  TEST_ASSERT_FALSE(s.authenticated());
  TEST_ASSERT_FALSE(b.subscribed);  // ApiBridge stops queuing events for it
}

void test_bad_requests() {
  FakeBackend b;
  BleSession s(b);
  run(s, "{\"v\":2,\"id\":1,\"op\":\"info\"}");
  TEST_ASSERT_NOT_NULL(strstr(out, "\"code\":\"UnsupportedVersion\""));
  run(s, "not json");
  TEST_ASSERT_NOT_NULL(strstr(out, "\"code\":\"InvalidRequest\""));
  authenticate(s);
  run(s, "{\"v\":1,\"id\":7,\"op\":\"selfDestruct\"}");
  TEST_ASSERT_NOT_NULL(strstr(out, "{\"id\":7,\"ok\":false,\"status\":400,\"error\":{\"code\":\"UnknownOperation\""));
}

// ---- start order (regression: advertising before the worker existed) -------

namespace {

class FakeSteps : public IBleStartupSteps {
 public:
  bool workerOk = true, stackOk = true, serviceOk = true;
  char log[64] = "";
  bool createWorker() override { strcat(log, "W"); return workerOk; }
  void deleteWorker() override { strcat(log, "w"); }
  bool startStack() override { strcat(log, "S"); return stackOk; }
  bool buildService() override { strcat(log, "G"); return serviceOk; }
  void startAdvertising() override { strcat(log, "A"); }
};

}  // namespace

void test_startup_advertises_last() {
  FakeSteps s;
  TEST_ASSERT_TRUE(runBleStartup(s) == BleStartupResult::Started);
  TEST_ASSERT_EQUAL_STRING("WSGA", s.log);
  TEST_ASSERT_EQUAL_STRING("", bleStartupFailureText(BleStartupResult::Started));
}

void test_startup_worker_failure_touches_nothing() {
  FakeSteps s;
  s.workerOk = false;
  TEST_ASSERT_TRUE(runBleStartup(s) == BleStartupResult::WorkerFailed);
  TEST_ASSERT_EQUAL_STRING("W", s.log);  // no stack, no service, no advertising
  TEST_ASSERT_EQUAL_STRING("worker task not created", bleStartupFailureText(BleStartupResult::WorkerFailed));
}

void test_startup_stack_or_service_failure_deletes_worker_and_never_advertises() {
  FakeSteps a;
  a.stackOk = false;
  TEST_ASSERT_TRUE(runBleStartup(a) == BleStartupResult::StackFailed);
  TEST_ASSERT_EQUAL_STRING("WSw", a.log);
  FakeSteps b;
  b.serviceOk = false;
  TEST_ASSERT_TRUE(runBleStartup(b) == BleStartupResult::ServiceFailed);
  TEST_ASSERT_EQUAL_STRING("WSGw", b.log);
}

int main(int, char**) {
  UNITY_BEGIN();
  RUN_TEST(test_shared_vector_splits_into_two_frames);
  RUN_TEST(test_reassembler_round_trip_at_many_frame_sizes);
  RUN_TEST(test_frame_limit_follows_mtu_and_att_maximum);
  RUN_TEST(test_reassembler_rejects_bad_frames);
  RUN_TEST(test_unexpected_continuation_is_out_of_sequence);
  RUN_TEST(test_missing_middle_fragment_drops_the_message);
  RUN_TEST(test_duplicate_and_out_of_order_fragments_drop_the_message);
  RUN_TEST(test_lost_final_fragment_is_abandoned_and_the_next_message_arrives);
  RUN_TEST(test_send_all_retries_of_first_frame_fail);
  RUN_TEST(test_send_middle_frame_failure_sends_no_continuation);
  RUN_TEST(test_send_recovers_after_transient_failures_and_after_a_failed_message);
  RUN_TEST(test_send_stops_when_the_link_goes_down);
  RUN_TEST(test_inbound_queue_overflow_abandons_the_message);
  RUN_TEST(test_inbound_drop_count_snapshots_from_another_thread);
  RUN_TEST(test_info_reports_protocol_and_framing_versions_like_gatt_info);
  RUN_TEST(test_info_carries_the_v2_fields_from_the_snapshot);
  RUN_TEST(test_photos_after_paging_like_http);
  RUN_TEST(test_info_and_ping_before_auth_other_ops_refused);
  RUN_TEST(test_wrong_code_and_lockout);
  RUN_TEST(test_auth_subscribes_and_status_uses_the_http_writer);
  RUN_TEST(test_capture_ok_and_busy);
  RUN_TEST(test_display_text_clear_limits_and_error_screen);
  RUN_TEST(test_video_and_photos_validate_like_http);
  RUN_TEST(test_rotated_code_ends_the_session_and_reset_wipes);
  RUN_TEST(test_bad_requests);
  RUN_TEST(test_revalidate_ends_an_idle_session_after_auth_new);
  RUN_TEST(test_startup_advertises_last);
  RUN_TEST(test_startup_worker_failure_touches_nothing);
  RUN_TEST(test_startup_stack_or_service_failure_deletes_worker_and_never_advertises);
  return UNITY_END();
}
