// Host tests: mDNS start and retry (MdnsStarter) against fake ESP-IDF steps.
#include <unity.h>

#include "MdnsStarter.h"

using namespace visionx;

namespace {

class FakeSteps : public IMdnsSteps {
 public:
  int initFailures = 0;       // the next n init() calls fail
  int configureFailures = 0;  // the next n configure() calls fail
  int inits = 0;
  int configures = 0;
  int releases = 0;
  bool live = false;  // a responder exists

  bool init() override {
    ++inits;
    if (live) return false;  // like mdns_init() with a responder already there
    if (initFailures > 0) {
      --initFailures;
      return false;
    }
    live = true;
    return true;
  }
  bool configure() override {
    ++configures;
    if (configureFailures > 0) {
      --configureFailures;
      return false;
    }
    return true;
  }
  void release() override {
    ++releases;
    live = false;
  }
};

}  // namespace

void test_starts_once_when_connected() {
  MdnsStarter m;
  FakeSteps s;
  m.poll(0, false, s);
  TEST_ASSERT_EQUAL_INT(0, s.inits);  // not without Wi-Fi
  m.poll(10, true, s);
  TEST_ASSERT_TRUE(m.started());
  TEST_ASSERT_EQUAL_INT(1, s.inits);
  m.poll(20, false, s);
  m.poll(30, true, s);  // reconnection: the responder follows on its own
  m.poll(100000, true, s);
  TEST_ASSERT_EQUAL_INT(1, s.inits);
  TEST_ASSERT_EQUAL_INT(0, s.releases);
}

void test_failure_then_successful_retry_while_connected() {
  MdnsStarter m;
  FakeSteps s;
  s.configureFailures = 1;  // e.g. the hostname could not be set
  m.poll(1000, true, s);
  TEST_ASSERT_FALSE(m.started());
  TEST_ASSERT_EQUAL_INT(1, s.releases);  // half-set-up responder freed
  TEST_ASSERT_FALSE(s.live);
  TEST_ASSERT_EQUAL_UINT32(1, m.failures());
  m.poll(1000 + MdnsStarter::kFirstRetryMs - 1, true, s);
  TEST_ASSERT_EQUAL_INT(1, s.inits);  // not yet: no attempt on every loop
  m.poll(1000 + MdnsStarter::kFirstRetryMs, true, s);
  TEST_ASSERT_TRUE(m.started());
  TEST_ASSERT_EQUAL_INT(2, s.inits);
  TEST_ASSERT_EQUAL_INT(1, s.releases);
}

void test_retry_delay_doubles_up_to_the_limit() {
  MdnsStarter m;
  FakeSteps s;
  s.initFailures = 100;
  uint32_t now = 0;
  m.poll(now, true, s);
  const uint32_t expected[] = {2000, 4000, 8000, 16000, 32000, 60000, 60000};
  for (uint32_t delay : expected) {
    TEST_ASSERT_EQUAL_UINT32(delay, m.retryDelayMs());
    const int before = s.inits;
    m.poll(now + delay - 1, true, s);
    TEST_ASSERT_EQUAL_INT(before, s.inits);
    now += delay;
    m.poll(now, true, s);
    TEST_ASSERT_EQUAL_INT(before + 1, s.inits);
  }
  TEST_ASSERT_EQUAL_INT(0, s.releases);  // init failed: nothing to free
}

void test_new_connection_retries_at_once_and_time_wraps() {
  MdnsStarter m;
  FakeSteps s;
  s.initFailures = 6;
  uint32_t now = 0xFFFFF000u;  // millis() about to wrap
  for (int i = 0; i < 6; ++i) {
    m.poll(now, true, s);
    now += m.retryDelayMs();
  }
  TEST_ASSERT_EQUAL_UINT32(60000, m.retryDelayMs());
  m.poll(now - 60000 + 10, false, s);  // Wi-Fi lost
  m.poll(now - 60000 + 20, true, s);   // back: tries at once, with the first delay again
  TEST_ASSERT_TRUE(m.started());
  TEST_ASSERT_EQUAL_INT(7, s.inits);
}

int main(int, char**) {
  UNITY_BEGIN();
  RUN_TEST(test_starts_once_when_connected);
  RUN_TEST(test_failure_then_successful_retry_while_connected);
  RUN_TEST(test_retry_delay_doubles_up_to_the_limit);
  RUN_TEST(test_new_connection_retries_at_once_and_time_wraps);
  return UNITY_END();
}
