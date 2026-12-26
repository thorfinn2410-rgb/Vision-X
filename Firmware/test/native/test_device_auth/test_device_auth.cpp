// Module 23 host tests: DeviceAuth token creation, persistence, checking,
// normalization and the per-client lockout.
#include <string.h>
#include <unity.h>

#include "DeviceAuth.h"

using namespace visionx;

void setUp() {}
void tearDown() {}

namespace {

class FakeStorage : public ITokenStorage {
 public:
  FakeStorage() : stored(false) { memset(value, 0, sizeof(value)); }
  bool load(char* out, size_t capacity) override {
    if (!stored) return false;
    strncpy(out, value, capacity - 1);
    out[capacity - 1] = '\0';
    return true;
  }
  bool save(const char* token) override {
    strncpy(value, token, sizeof(value) - 1);
    stored = true;
    return true;
  }
  bool stored;
  char value[80];
};

// Deterministic "random" bytes for the test.
class CountingRandom : public IRandomSource {
 public:
  CountingRandom() : next(7) {}
  void fill(uint8_t* b, size_t n) override {
    for (size_t i = 0; i < n; ++i) b[i] = static_cast<uint8_t>(next += 37);
  }
  uint8_t next;
};

void makeToken(DeviceAuth& auth, char (&out)[DeviceAuth::kTokenLength + 1]) {
  auth.createToken(out);
  TEST_ASSERT_TRUE(auth.persist(out));
  TEST_ASSERT_TRUE(auth.apply(out));
}

}  // namespace

void test_no_token_until_created() {
  FakeStorage s;
  CountingRandom r;
  DeviceAuth auth(&s, &r);
  auth.begin();
  TEST_ASSERT_FALSE(auth.hasToken());
  TEST_ASSERT_TRUE(auth.check("ABCD", 4, 1, 0) == AuthCheck::NoToken);
  char shown[DeviceAuth::kFormattedLength + 1];
  TEST_ASSERT_FALSE(auth.formatted(shown));
}

void test_created_token_is_valid_saved_and_reloaded() {
  FakeStorage s;
  CountingRandom r;
  char token[DeviceAuth::kTokenLength + 1];
  {
    DeviceAuth auth(&s, &r);
    auth.begin();
    makeToken(auth, token);
    TEST_ASSERT_TRUE(DeviceAuth::isValidToken(token));
    TEST_ASSERT_EQUAL_UINT32(DeviceAuth::kTokenLength, strlen(token));
    TEST_ASSERT_NULL(strpbrk(token, "01IO"));  // no look-alike characters
  }
  DeviceAuth again(&s, &r);
  again.begin();
  TEST_ASSERT_TRUE(again.hasToken());
  TEST_ASSERT_TRUE(again.check(token, strlen(token), 1, 0) == AuthCheck::Ok);
}

void test_formatted_and_normalized_forms_are_accepted() {
  FakeStorage s;
  CountingRandom r;
  DeviceAuth auth(&s, &r);
  auth.begin();
  char token[DeviceAuth::kTokenLength + 1];
  makeToken(auth, token);
  char shown[DeviceAuth::kFormattedLength + 1];
  TEST_ASSERT_TRUE(auth.formatted(shown));
  TEST_ASSERT_EQUAL_UINT32(DeviceAuth::kFormattedLength, strlen(shown));
  TEST_ASSERT_EQUAL_CHAR('-', shown[4]);
  TEST_ASSERT_TRUE(auth.check(shown, strlen(shown), 2, 0) == AuthCheck::Ok);
  char lower[DeviceAuth::kFormattedLength + 1];
  for (size_t i = 0; i <= DeviceAuth::kFormattedLength; ++i) {
    lower[i] = (shown[i] >= 'A' && shown[i] <= 'Z') ? static_cast<char>(shown[i] + 32) : shown[i];
  }
  TEST_ASSERT_TRUE(auth.check(lower, strlen(lower), 2, 0) == AuthCheck::Ok);
  TEST_ASSERT_TRUE(auth.check("", 0, 2, 0) == AuthCheck::Missing);
}

void test_wrong_tokens_lock_out_the_client_only() {
  FakeStorage s;
  CountingRandom r;
  DeviceAuth auth(&s, &r);
  auth.begin();
  char token[DeviceAuth::kTokenLength + 1];
  makeToken(auth, token);
  char wrong[DeviceAuth::kTokenLength + 1];
  memcpy(wrong, token, sizeof(wrong));
  wrong[0] = (wrong[0] == 'A') ? 'B' : 'A';

  for (uint8_t i = 0; i < DeviceAuth::kFreeAttempts; ++i) {
    TEST_ASSERT_TRUE(auth.check(wrong, strlen(wrong), 10, 1000) == AuthCheck::Invalid);
    TEST_ASSERT_EQUAL_UINT32(0, auth.retryAfterMs(10, 1000));
  }
  TEST_ASSERT_TRUE(auth.check(wrong, strlen(wrong), 10, 1000) == AuthCheck::Invalid);
  TEST_ASSERT_EQUAL_UINT32(DeviceAuth::kBaseLockoutMs, auth.retryAfterMs(10, 1000));
  // Locked out: even the right token is refused, without comparing.
  TEST_ASSERT_TRUE(auth.check(token, strlen(token), 10, 2000) == AuthCheck::LockedOut);
  // Another client is not affected.
  TEST_ASSERT_TRUE(auth.check(token, strlen(token), 11, 2000) == AuthCheck::Ok);
  // After the lockout the right token works and clears the record.
  const uint32_t later = 1000 + DeviceAuth::kBaseLockoutMs;
  TEST_ASSERT_TRUE(auth.check(token, strlen(token), 10, later) == AuthCheck::Ok);
  TEST_ASSERT_TRUE(auth.check(wrong, strlen(wrong), 10, later) == AuthCheck::Invalid);
  TEST_ASSERT_EQUAL_UINT32(0, auth.retryAfterMs(10, later));
}

void test_lockout_doubles_and_is_capped() {
  FakeStorage s;
  CountingRandom r;
  DeviceAuth auth(&s, &r);
  auth.begin();
  char token[DeviceAuth::kTokenLength + 1];
  makeToken(auth, token);
  uint32_t t = 0;
  uint32_t lastLockout = 0;
  for (int i = 0; i < 20; ++i) {
    auth.check("WRONG", 5, 42, t);
    const uint32_t lock = auth.retryAfterMs(42, t);
    if (lock != 0) {
      TEST_ASSERT_TRUE(lock >= lastLockout);
      TEST_ASSERT_TRUE(lock <= DeviceAuth::kMaxLockoutMs);
      lastLockout = lock;
      t += lock;  // wait it out
    }
  }
  TEST_ASSERT_EQUAL_UINT32(DeviceAuth::kMaxLockoutMs, lastLockout);
}

// Regression: an expired lockout used to read as active again 2^31 ms (24.8
// days) after its deadline (absolute deadline compared with a signed diff).
void test_expired_lockout_survives_millis_wraparound() {
  FakeStorage s;
  CountingRandom r;
  DeviceAuth auth(&s, &r);
  auth.begin();
  char token[DeviceAuth::kTokenLength + 1];
  makeToken(auth, token);
  const uint32_t t0 = 0xFFFFF000u;  // 4096 ms before the millis() wrap
  for (uint8_t i = 0; i <= DeviceAuth::kFreeAttempts; ++i) {
    auth.check("WRONG", 5, 7, t0);
  }
  TEST_ASSERT_EQUAL_UINT32(DeviceAuth::kBaseLockoutMs, auth.retryAfterMs(7, t0));
  // Across the wrap, still locked for the rest of the lockout.
  TEST_ASSERT_EQUAL_UINT32(DeviceAuth::kBaseLockoutMs - 0x1000u - 5000u,
                           auth.retryAfterMs(7, 5000u));
  // 25 days later, with no request in between: not locked, right code accepted.
  const uint32_t later = t0 + DeviceAuth::kBaseLockoutMs + 2160000000u;
  TEST_ASSERT_EQUAL_UINT32(0, auth.retryAfterMs(7, later));
  TEST_ASSERT_TRUE(auth.check(token, strlen(token), 7, later) == AuthCheck::Ok);
}

void test_new_token_revokes_the_old_one() {
  FakeStorage s;
  CountingRandom r;
  DeviceAuth auth(&s, &r);
  auth.begin();
  char first[DeviceAuth::kTokenLength + 1];
  makeToken(auth, first);
  char second[DeviceAuth::kTokenLength + 1];
  makeToken(auth, second);
  TEST_ASSERT_TRUE(strcmp(first, second) != 0);
  TEST_ASSERT_TRUE(auth.check(first, strlen(first), 1, 0) == AuthCheck::Invalid);
  TEST_ASSERT_TRUE(auth.check(second, strlen(second), 1, 0) == AuthCheck::Ok);
  TEST_ASSERT_FALSE(auth.apply("short"));
  TEST_ASSERT_TRUE(auth.check(second, strlen(second), 1, 0) == AuthCheck::Ok);
}

void test_malformed_input() {
  char out[DeviceAuth::kTokenLength + 1];
  TEST_ASSERT_FALSE(DeviceAuth::normalize("ABCDEFGHJKLMNPQRSTUVWXY0", 24, out));  // '0'
  TEST_ASSERT_FALSE(DeviceAuth::normalize("ABCD", 4, out));
  TEST_ASSERT_FALSE(DeviceAuth::normalize(nullptr, 0, out));
  TEST_ASSERT_TRUE(DeviceAuth::normalize("abcd-efgh-jklm-npqr-stuv-wxyz", 29, out));
  TEST_ASSERT_EQUAL_STRING("ABCDEFGHJKLMNPQRSTUVWXYZ", out);
  char longer[80];
  memset(longer, 'A', sizeof(longer));
  TEST_ASSERT_FALSE(DeviceAuth::normalize(longer, sizeof(longer), out));
}

int main(int, char**) {
  UNITY_BEGIN();
  RUN_TEST(test_no_token_until_created);
  RUN_TEST(test_created_token_is_valid_saved_and_reloaded);
  RUN_TEST(test_formatted_and_normalized_forms_are_accepted);
  RUN_TEST(test_wrong_tokens_lock_out_the_client_only);
  RUN_TEST(test_lockout_doubles_and_is_capped);
  RUN_TEST(test_expired_lockout_survives_millis_wraparound);
  RUN_TEST(test_new_token_revokes_the_old_one);
  RUN_TEST(test_malformed_input);
  return UNITY_END();
}
