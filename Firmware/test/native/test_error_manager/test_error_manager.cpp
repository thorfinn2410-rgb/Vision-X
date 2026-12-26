// Module 14 host tests: ErrorManager ring order, overwrite counting, invalid
// values, severity counters and names.
#include <unity.h>

#include "ErrorManager.h"

using namespace visionx;

void setUp() {}
void tearDown() {}

namespace {

bool recordN(ErrorManager& em, uint16_t code, ErrorSeverity severity = ErrorSeverity::Error) {
  return em.record(ErrorSource::Camera, severity, ErrorEvent::CaptureFailed, code,
                   static_cast<uint16_t>(code + 1000), static_cast<uint32_t>(code) * 10);
}

}  // namespace

static void test_starts_empty() {
  ErrorManager em;
  ErrorRecord r;
  r.sequence = 77;
  TEST_ASSERT_EQUAL_UINT(0, em.count());
  TEST_ASSERT_FALSE(em.latest(r));
  TEST_ASSERT_FALSE(em.get(0, r));
  TEST_ASSERT_EQUAL_UINT32(77, r.sequence);  // out unchanged
  const ErrorStats s = em.stats();
  TEST_ASSERT_EQUAL_UINT32(0, s.recorded);
  TEST_ASSERT_EQUAL_UINT32(0, s.overwritten);
  TEST_ASSERT_EQUAL_UINT32(0, s.rejected);
  TEST_ASSERT_EQUAL_UINT32(0, s.warnings);
  TEST_ASSERT_EQUAL_UINT32(0, s.errors);
  TEST_ASSERT_EQUAL_UINT32(0, s.criticals);
}

static void test_record_stores_every_field() {
  ErrorManager em;
  TEST_ASSERT_TRUE(em.record(ErrorSource::StateMachine, ErrorSeverity::Critical,
                             ErrorEvent::TransitionRefused, 2, 1, 12345));
  ErrorRecord r;
  TEST_ASSERT_TRUE(em.latest(r));
  TEST_ASSERT_EQUAL_UINT32(1, r.sequence);
  TEST_ASSERT_EQUAL_UINT32(12345, r.timeMs);
  TEST_ASSERT_EQUAL(ErrorSource::StateMachine, r.source);
  TEST_ASSERT_EQUAL(ErrorSeverity::Critical, r.severity);
  TEST_ASSERT_EQUAL(ErrorEvent::TransitionRefused, r.event);
  TEST_ASSERT_EQUAL_UINT16(2, r.code);
  TEST_ASSERT_EQUAL_UINT16(1, r.detail);
  TEST_ASSERT_EQUAL_UINT(1, em.count());
}

static void test_get_is_chronological_before_wrap() {
  ErrorManager em;
  for (uint16_t i = 0; i < 5; ++i) {
    TEST_ASSERT_TRUE(recordN(em, i));
  }
  TEST_ASSERT_EQUAL_UINT(5, em.count());
  for (size_t i = 0; i < 5; ++i) {
    ErrorRecord r;
    TEST_ASSERT_TRUE(em.get(i, r));
    TEST_ASSERT_EQUAL_UINT16(i, r.code);
    TEST_ASSERT_EQUAL_UINT32(i + 1, r.sequence);
    TEST_ASSERT_EQUAL_UINT32(i * 10, r.timeMs);
  }
  ErrorRecord r;
  TEST_ASSERT_FALSE(em.get(5, r));
}

static void test_wrap_overwrites_oldest() {
  ErrorManager em;
  const size_t total = ErrorManager::kCapacity + 7;
  for (size_t i = 0; i < total; ++i) {
    TEST_ASSERT_TRUE(recordN(em, static_cast<uint16_t>(i)));
  }
  TEST_ASSERT_EQUAL_UINT(ErrorManager::kCapacity, em.count());
  const ErrorStats s = em.stats();
  TEST_ASSERT_EQUAL_UINT32(total, s.recorded);
  TEST_ASSERT_EQUAL_UINT32(7, s.overwritten);
  // Oldest retained is record #8 (code 7), newest is the last one written.
  for (size_t i = 0; i < ErrorManager::kCapacity; ++i) {
    ErrorRecord r;
    TEST_ASSERT_TRUE(em.get(i, r));
    TEST_ASSERT_EQUAL_UINT16(i + 7, r.code);
    TEST_ASSERT_EQUAL_UINT32(i + 8, r.sequence);
  }
  ErrorRecord newest;
  TEST_ASSERT_TRUE(em.latest(newest));
  TEST_ASSERT_EQUAL_UINT16(total - 1, newest.code);
  ErrorRecord r;
  TEST_ASSERT_FALSE(em.get(ErrorManager::kCapacity, r));
}

static void test_exactly_full_is_not_overwritten() {
  ErrorManager em;
  for (size_t i = 0; i < ErrorManager::kCapacity; ++i) {
    TEST_ASSERT_TRUE(recordN(em, static_cast<uint16_t>(i)));
  }
  TEST_ASSERT_EQUAL_UINT(ErrorManager::kCapacity, em.count());
  TEST_ASSERT_EQUAL_UINT32(0, em.stats().overwritten);
  ErrorRecord r;
  TEST_ASSERT_TRUE(em.get(0, r));
  TEST_ASSERT_EQUAL_UINT16(0, r.code);
}

static void test_invalid_values_are_rejected_without_change() {
  ErrorManager em;
  TEST_ASSERT_TRUE(recordN(em, 1));
  TEST_ASSERT_FALSE(em.record(static_cast<ErrorSource>(kErrorSourceCount), ErrorSeverity::Error,
                              ErrorEvent::InitFailed, 0, 0, 0));
  TEST_ASSERT_FALSE(em.record(ErrorSource::Display, static_cast<ErrorSeverity>(kErrorSeverityCount),
                              ErrorEvent::InitFailed, 0, 0, 0));
  TEST_ASSERT_FALSE(em.record(ErrorSource::Display, ErrorSeverity::Warning,
                              static_cast<ErrorEvent>(kErrorEventCount), 0, 0, 0));
  TEST_ASSERT_EQUAL_UINT(1, em.count());
  const ErrorStats s = em.stats();
  TEST_ASSERT_EQUAL_UINT32(1, s.recorded);
  TEST_ASSERT_EQUAL_UINT32(3, s.rejected);
  TEST_ASSERT_EQUAL_UINT32(1, s.errors);
  TEST_ASSERT_EQUAL_UINT32(0, s.warnings);
  // The next accepted record continues the sequence without a gap.
  TEST_ASSERT_TRUE(recordN(em, 2));
  ErrorRecord r;
  TEST_ASSERT_TRUE(em.latest(r));
  TEST_ASSERT_EQUAL_UINT32(2, r.sequence);
}

static void test_severity_counters() {
  ErrorManager em;
  recordN(em, 0, ErrorSeverity::Warning);
  recordN(em, 1, ErrorSeverity::Warning);
  recordN(em, 2, ErrorSeverity::Error);
  recordN(em, 3, ErrorSeverity::Critical);
  recordN(em, 4, ErrorSeverity::Critical);
  recordN(em, 5, ErrorSeverity::Critical);
  const ErrorStats s = em.stats();
  TEST_ASSERT_EQUAL_UINT32(2, s.warnings);
  TEST_ASSERT_EQUAL_UINT32(1, s.errors);
  TEST_ASSERT_EQUAL_UINT32(3, s.criticals);
  TEST_ASSERT_EQUAL_UINT32(6, s.recorded);
}

static void test_names() {
  TEST_ASSERT_EQUAL_STRING("Controller", ErrorManager::sourceName(ErrorSource::Controller));
  TEST_ASSERT_EQUAL_STRING("StateMachine", ErrorManager::sourceName(ErrorSource::StateMachine));
  TEST_ASSERT_EQUAL_STRING("Invalid",
                           ErrorManager::sourceName(static_cast<ErrorSource>(kErrorSourceCount)));
  TEST_ASSERT_EQUAL_STRING("Warning", ErrorManager::severityName(ErrorSeverity::Warning));
  TEST_ASSERT_EQUAL_STRING("Critical", ErrorManager::severityName(ErrorSeverity::Critical));
  TEST_ASSERT_EQUAL_STRING(
      "Invalid", ErrorManager::severityName(static_cast<ErrorSeverity>(kErrorSeverityCount)));
  TEST_ASSERT_EQUAL_STRING("InitFailed", ErrorManager::eventName(ErrorEvent::InitFailed));
  TEST_ASSERT_EQUAL_STRING("ResponseDropped", ErrorManager::eventName(ErrorEvent::ResponseDropped));
  TEST_ASSERT_EQUAL_STRING("Invalid",
                           ErrorManager::eventName(static_cast<ErrorEvent>(kErrorEventCount)));
}

static void test_record_size() {
  TEST_ASSERT_EQUAL_UINT(16, sizeof(ErrorRecord));
}

int main(int, char**) {
  UNITY_BEGIN();
  RUN_TEST(test_starts_empty);
  RUN_TEST(test_record_stores_every_field);
  RUN_TEST(test_get_is_chronological_before_wrap);
  RUN_TEST(test_wrap_overwrites_oldest);
  RUN_TEST(test_exactly_full_is_not_overwritten);
  RUN_TEST(test_invalid_values_are_rejected_without_change);
  RUN_TEST(test_severity_counters);
  RUN_TEST(test_names);
  RUN_TEST(test_record_size);
  return UNITY_END();
}
