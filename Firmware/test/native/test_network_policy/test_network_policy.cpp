// Module 17 host tests: NetworkPolicy ranking, connection flow, failover,
// backoff, drop handling, switching stability and the three modes. Time is
// simulated; no radio is involved.
#include <string.h>
#include <unity.h>

#include "NetworkPolicy.h"
#include "NetworkStore.h"

using namespace visionx;

void setUp() {}
void tearDown() {}

namespace {

class MemoryPersistence : public INetworkPersistence {
 public:
  bool load(void*, size_t) override { return false; }
  bool save(const void*, size_t) override { return true; }
};

NetworkScanEntry entry(const char* ssid, int8_t rssi, bool secured) {
  NetworkScanEntry e;
  memset(&e, 0, sizeof(e));
  strncpy(e.ssid, ssid, sizeof(e.ssid) - 1);
  e.rssi = rssi;
  e.channel = 6;
  e.secured = secured;
  return e;
}

const char kHome[] = "Nirupam_2.4G";
const char kPhone[] = "Nirupam\xE2\x80\x99s F23";

struct Fixture {
  MemoryPersistence persistence;
  NetworkStore store;
  NetworkPolicy policy;
  uint8_t home;
  uint8_t phone;

  Fixture() : store(&persistence), home(0), phone(0) {
    store.begin();
    store.add(kHome, "home-password", false, &home);
    store.add(kPhone, "phone-password", true, &phone);
  }
};

// Drives the policy into Connected on `slot` at time t (returns the new time).
uint32_t connect(Fixture& f, const NetworkScanEntry* scan, size_t n, uint8_t slot, uint32_t t) {
  NetworkAction a = f.policy.update(f.store, NetworkLinkObservation::Down, 0, t);
  TEST_ASSERT_TRUE(a.type == NetworkActionType::StartScan);
  f.policy.onScanResults(f.store, scan, n);
  a = f.policy.update(f.store, NetworkLinkObservation::Down, 0, t + 2000);
  TEST_ASSERT_TRUE(a.type == NetworkActionType::Connect);
  TEST_ASSERT_EQUAL_UINT8(slot, a.slot);
  a = f.policy.update(f.store, NetworkLinkObservation::Connected, -55, t + 5000);
  TEST_ASSERT_TRUE(a.event == NetworkEventType::Connected);
  TEST_ASSERT_EQUAL_UINT8(slot, a.eventSlot);
  return t + 5000;
}

}  // namespace

void test_rank_only_saved_matching_security_and_usable_signal() {
  Fixture f;
  const NetworkScanEntry scan[] = {
      entry("Starbucks WiFi", -40, false),  // not saved: never a candidate
      entry(kHome, -60, true),
      entry(kHome, -70, true),              // weaker duplicate (second AP)
      entry(kPhone, -95, true),             // too weak
  };
  NetworkCandidate out[8];
  const size_t n = NetworkPolicy::rank(f.store, NetworkMode::Automatic, -1, scan, 4, nullptr,
                                       nullptr, out, 8);
  TEST_ASSERT_EQUAL_UINT32(1, n);
  TEST_ASSERT_EQUAL_UINT8(f.home, out[0].slot);
  TEST_ASSERT_EQUAL_INT8(-60, out[0].rssi);

  // A saved secured network that now appears open is not joined (and vice versa).
  const NetworkScanEntry impostor[] = {entry(kHome, -50, false)};
  TEST_ASSERT_EQUAL_UINT32(0, NetworkPolicy::rank(f.store, NetworkMode::Automatic, -1, impostor,
                                                  1, nullptr, nullptr, out, 8));
}

void test_rank_modes() {
  Fixture f;
  const NetworkScanEntry scan[] = {entry(kHome, -50, true), entry(kPhone, -72, true)};
  NetworkCandidate out[8];
  size_t n = NetworkPolicy::rank(f.store, NetworkMode::Automatic, -1, scan, 2, nullptr, nullptr,
                                 out, 8);
  TEST_ASSERT_EQUAL_UINT32(2, n);
  TEST_ASSERT_EQUAL_UINT8(f.home, out[0].slot);  // stronger signal
  n = NetworkPolicy::rank(f.store, NetworkMode::PhonePriority, -1, scan, 2, nullptr, nullptr, out,
                          8);
  TEST_ASSERT_EQUAL_UINT32(2, n);
  TEST_ASSERT_EQUAL_UINT8(f.phone, out[0].slot);  // phone first despite the weaker signal
  n = NetworkPolicy::rank(f.store, NetworkMode::Manual, f.phone, scan, 2, nullptr, nullptr, out, 8);
  TEST_ASSERT_EQUAL_UINT32(1, n);
  TEST_ASSERT_EQUAL_UINT8(f.phone, out[0].slot);
}

void test_recent_success_and_failures_change_the_order() {
  Fixture f;
  const NetworkScanEntry scan[] = {entry(kHome, -62, true), entry(kPhone, -60, true)};
  NetworkCandidate out[8];
  f.store.recordSuccess(f.home);  // most recent success: +10, +1 success
  size_t n = NetworkPolicy::rank(f.store, NetworkMode::Automatic, -1, scan, 2, nullptr, nullptr,
                                 out, 8);
  TEST_ASSERT_EQUAL_UINT32(2, n);
  TEST_ASSERT_EQUAL_UINT8(f.home, out[0].slot);
  uint8_t failures[NetworkStore::kMaxNetworks] = {0};
  failures[f.home] = 2;
  n = NetworkPolicy::rank(f.store, NetworkMode::Automatic, -1, scan, 2, failures, nullptr, out, 8);
  TEST_ASSERT_EQUAL_UINT8(f.phone, out[0].slot);
}

void test_no_networks_means_no_radio_until_user_scan() {
  MemoryPersistence p;
  NetworkStore store(&p);
  store.begin();
  NetworkPolicy policy;
  NetworkAction a = policy.update(store, NetworkLinkObservation::Down, 0, 1000);
  TEST_ASSERT_TRUE(a.type == NetworkActionType::None);
  TEST_ASSERT_TRUE(policy.status(1000).state == NetworkPolicyState::NoNetworks);
  policy.requestScan();  // provisioning: list what is around
  a = policy.update(store, NetworkLinkObservation::Down, 0, 1100);
  TEST_ASSERT_TRUE(a.type == NetworkActionType::StartScan);
  const NetworkScanEntry scan[] = {entry(kHome, -50, true)};
  policy.onScanResults(store, scan, 1);
  a = policy.update(store, NetworkLinkObservation::Down, 0, 3000);
  TEST_ASSERT_TRUE(a.type == NetworkActionType::Stop);  // radio off again
  a = policy.update(store, NetworkLinkObservation::Down, 0, 4000);
  TEST_ASSERT_TRUE(a.type == NetworkActionType::None);
}

void test_connects_to_best_and_stays_on_a_good_link() {
  Fixture f;
  const NetworkScanEntry scan[] = {entry(kHome, -55, true), entry(kPhone, -65, true)};
  uint32_t t = connect(f, scan, 2, f.home, 1000);
  const NetworkPolicyStatus s = f.policy.status(t);
  TEST_ASSERT_TRUE(s.connected);
  TEST_ASSERT_EQUAL_INT8(f.home, s.currentSlot);
  // A good link is never scanned again on its own (no background scans).
  for (int i = 0; i < 100; ++i) {
    t += 10000;
    const NetworkAction a = f.policy.update(f.store, NetworkLinkObservation::Connected, -58, t);
    TEST_ASSERT_TRUE(a.type == NetworkActionType::None);
  }
}

void test_failover_to_next_candidate_then_backoff() {
  Fixture f;
  const NetworkScanEntry scan[] = {entry(kHome, -55, true), entry(kPhone, -65, true)};
  NetworkAction a = f.policy.update(f.store, NetworkLinkObservation::Down, 0, 0);
  TEST_ASSERT_TRUE(a.type == NetworkActionType::StartScan);
  f.policy.onScanResults(f.store, scan, 2);
  a = f.policy.update(f.store, NetworkLinkObservation::Down, 0, 2000);
  TEST_ASSERT_TRUE(a.type == NetworkActionType::Connect);
  TEST_ASSERT_EQUAL_UINT8(f.home, a.slot);
  // The driver reports a failed start: next candidate at once.
  a = f.policy.update(f.store, NetworkLinkObservation::Failed, 0, 3000);
  TEST_ASSERT_TRUE(a.event == NetworkEventType::ConnectFailed);
  TEST_ASSERT_TRUE(a.type == NetworkActionType::Connect);
  TEST_ASSERT_EQUAL_UINT8(f.phone, a.slot);
  // No result within the connect timeout: give up, radio off, back off.
  a = f.policy.update(f.store, NetworkLinkObservation::Connecting, 0,
                      3000 + NetworkPolicy::kConnectTimeoutMs);
  TEST_ASSERT_TRUE(a.event == NetworkEventType::ConnectFailed);
  TEST_ASSERT_TRUE(a.type == NetworkActionType::Stop);
  const uint32_t failedAt = 3000 + NetworkPolicy::kConnectTimeoutMs;
  TEST_ASSERT_TRUE(f.policy.status(failedAt).state == NetworkPolicyState::Waiting);
  a = f.policy.update(f.store, NetworkLinkObservation::Down, 0, failedAt + 4000);
  TEST_ASSERT_TRUE(a.type == NetworkActionType::None);  // first backoff is 5 s
  a = f.policy.update(f.store, NetworkLinkObservation::Down, 0, failedAt + 5000);
  TEST_ASSERT_TRUE(a.type == NetworkActionType::StartScan);
}

void test_scans_are_rate_limited() {
  Fixture f;
  NetworkAction a = f.policy.update(f.store, NetworkLinkObservation::Down, 0, 0);
  TEST_ASSERT_TRUE(a.type == NetworkActionType::StartScan);
  f.policy.onScanResults(f.store, nullptr, 0);  // nothing visible
  a = f.policy.update(f.store, NetworkLinkObservation::Down, 0, 1000);
  TEST_ASSERT_TRUE(a.type == NetworkActionType::Stop);
  f.policy.requestScan();  // user asks again at once
  a = f.policy.update(f.store, NetworkLinkObservation::Down, 0, 2000);
  TEST_ASSERT_TRUE(a.type == NetworkActionType::None);  // too soon
  a = f.policy.update(f.store, NetworkLinkObservation::Down, 0,
                      NetworkPolicy::kMinScanIntervalMs);
  TEST_ASSERT_TRUE(a.type == NetworkActionType::StartScan);
}

void test_short_drop_is_left_to_the_radio_long_drop_rescans() {
  Fixture f;
  const NetworkScanEntry scan[] = {entry(kHome, -55, true)};
  uint32_t t = connect(f, scan, 1, f.home, 1000);
  NetworkAction a = f.policy.update(f.store, NetworkLinkObservation::Connecting, 0, t + 1000);
  TEST_ASSERT_TRUE(a.event == NetworkEventType::Disconnected);
  TEST_ASSERT_TRUE(a.type == NetworkActionType::None);
  a = f.policy.update(f.store, NetworkLinkObservation::Connected, -56, t + 6000);
  TEST_ASSERT_TRUE(a.event == NetworkEventType::Connected);  // WiFiManager's retry worked
  TEST_ASSERT_EQUAL_UINT32(1, f.policy.status(t + 6000).reconnectCount);
  t += 60000;
  a = f.policy.update(f.store, NetworkLinkObservation::Connecting, 0, t);
  TEST_ASSERT_TRUE(a.event == NetworkEventType::Disconnected);
  a = f.policy.update(f.store, NetworkLinkObservation::Connecting, 0,
                      t + NetworkPolicy::kLostGraceMs - 1);
  TEST_ASSERT_TRUE(a.type == NetworkActionType::None);
  a = f.policy.update(f.store, NetworkLinkObservation::Connecting, 0,
                      t + NetworkPolicy::kLostGraceMs);
  TEST_ASSERT_TRUE(a.type == NetworkActionType::StartScan);
}

void test_poor_link_switches_only_for_a_clearly_better_network() {
  Fixture f;
  const NetworkScanEntry first[] = {entry(kHome, -60, true)};
  uint32_t t = connect(f, first, 1, f.home, 1000);
  // Poor signal; the evaluation waits for the dwell and evaluation intervals.
  NetworkAction a = f.policy.update(f.store, NetworkLinkObservation::Connected, -82, t + 30000);
  TEST_ASSERT_TRUE(a.type == NetworkActionType::None);
  t += NetworkPolicy::kEvaluateIntervalMs;
  a = f.policy.update(f.store, NetworkLinkObservation::Connected, -82, t);
  TEST_ASSERT_TRUE(a.type == NetworkActionType::StartScan);  // background scan
  // Only slightly better: stay.
  const NetworkScanEntry slight[] = {entry(kHome, -82, true), entry(kPhone, -78, true)};
  f.policy.onScanResults(f.store, slight, 2);
  a = f.policy.update(f.store, NetworkLinkObservation::Connected, -82, t + 3000);
  TEST_ASSERT_TRUE(a.type == NetworkActionType::None);
  TEST_ASSERT_TRUE(f.policy.status(t + 3000).connected);
  // Clearly better: switch. (The evaluation that found nothing doubled the interval.)
  t += 2 * NetworkPolicy::kEvaluateIntervalMs;
  a = f.policy.update(f.store, NetworkLinkObservation::Connected, -82, t);
  TEST_ASSERT_TRUE(a.type == NetworkActionType::StartScan);
  const NetworkScanEntry better[] = {entry(kHome, -82, true), entry(kPhone, -55, true)};
  f.policy.onScanResults(f.store, better, 2);
  a = f.policy.update(f.store, NetworkLinkObservation::Connected, -82, t + 3000);
  TEST_ASSERT_TRUE(a.type == NetworkActionType::Connect);
  TEST_ASSERT_EQUAL_UINT8(f.phone, a.slot);
}

void test_phone_priority_moves_to_the_phone() {
  Fixture f;
  const NetworkScanEntry scan[] = {entry(kHome, -50, true)};
  uint32_t t = connect(f, scan, 1, f.home, 1000);
  TEST_ASSERT_TRUE(f.policy.setMode(NetworkMode::PhonePriority, -1));
  NetworkAction a = f.policy.update(f.store, NetworkLinkObservation::Connected, -50, t + 20000);
  TEST_ASSERT_TRUE(a.type == NetworkActionType::StartScan);  // re-plan at once
  const NetworkScanEntry withPhone[] = {entry(kHome, -50, true), entry(kPhone, -70, true)};
  f.policy.onScanResults(f.store, withPhone, 2);
  a = f.policy.update(f.store, NetworkLinkObservation::Connected, -50, t + 23000);
  TEST_ASSERT_TRUE(a.type == NetworkActionType::Connect);
  TEST_ASSERT_EQUAL_UINT8(f.phone, a.slot);
}

void test_manual_mode() {
  Fixture f;
  TEST_ASSERT_FALSE(f.policy.setMode(NetworkMode::Manual, -1));
  TEST_ASSERT_FALSE(f.policy.setMode(NetworkMode::Manual, NetworkStore::kMaxNetworks));
  TEST_ASSERT_FALSE(f.policy.setMode(static_cast<NetworkMode>(7), 0));
  const NetworkScanEntry scan[] = {entry(kHome, -50, true), entry(kPhone, -60, true)};
  uint32_t t = connect(f, scan, 2, f.home, 1000);
  TEST_ASSERT_TRUE(f.policy.setMode(NetworkMode::Manual, f.phone));
  NetworkAction a = f.policy.update(f.store, NetworkLinkObservation::Connected, -50, t + 20000);
  TEST_ASSERT_TRUE(a.type == NetworkActionType::StartScan);
  f.policy.onScanResults(f.store, scan, 2);
  a = f.policy.update(f.store, NetworkLinkObservation::Connected, -50, t + 23000);
  TEST_ASSERT_TRUE(a.type == NetworkActionType::Connect);
  TEST_ASSERT_EQUAL_UINT8(f.phone, a.slot);
}

void test_removing_the_network_in_use_disconnects() {
  Fixture f;
  const NetworkScanEntry scan[] = {entry(kHome, -50, true), entry(kPhone, -60, true)};
  uint32_t t = connect(f, scan, 2, f.home, 1000);
  f.store.remove(f.home);
  NetworkAction a = f.policy.update(f.store, NetworkLinkObservation::Connected, -50, t + 1000);
  TEST_ASSERT_TRUE(a.type == NetworkActionType::Stop);
  TEST_ASSERT_TRUE(a.event == NetworkEventType::Disconnected);
  a = f.policy.update(f.store, NetworkLinkObservation::Down, 0, t + 20000);
  TEST_ASSERT_TRUE(a.type == NetworkActionType::StartScan);
}

void test_evaluation_interval_backs_off_and_is_capped() {
  Fixture f;
  const NetworkScanEntry first[] = {entry(kHome, -60, true)};
  uint32_t t = connect(f, first, 1, f.home, 1000);
  const NetworkScanEntry same[] = {entry(kHome, -83, true)};
  uint32_t interval = NetworkPolicy::kEvaluateIntervalMs;
  for (int i = 0; i < 8; ++i) {
    t += interval;
    NetworkAction a = f.policy.update(f.store, NetworkLinkObservation::Connected, -83, t);
    TEST_ASSERT_TRUE(a.type == NetworkActionType::StartScan);
    f.policy.onScanResults(f.store, same, 1);
    a = f.policy.update(f.store, NetworkLinkObservation::Connected, -83, t + 1000);
    TEST_ASSERT_TRUE(a.type == NetworkActionType::None);
    // Just before the next (doubled) interval: no scan.
    const uint32_t next = (interval * 2 > NetworkPolicy::kMaxEvaluateIntervalMs)
                              ? NetworkPolicy::kMaxEvaluateIntervalMs
                              : interval * 2;
    a = f.policy.update(f.store, NetworkLinkObservation::Connected, -83, t + next - 1);
    TEST_ASSERT_TRUE(a.type == NetworkActionType::None);
    interval = next;
  }
  TEST_ASSERT_EQUAL_UINT32(NetworkPolicy::kMaxEvaluateIntervalMs, interval);
}

void test_no_second_automatic_switch_within_cooldown() {
  Fixture f;
  const NetworkScanEntry first[] = {entry(kHome, -60, true)};
  uint32_t t = connect(f, first, 1, f.home, 1000);
  t += NetworkPolicy::kEvaluateIntervalMs;
  NetworkAction a = f.policy.update(f.store, NetworkLinkObservation::Connected, -84, t);
  TEST_ASSERT_TRUE(a.type == NetworkActionType::StartScan);
  const NetworkScanEntry phoneBetter[] = {entry(kHome, -84, true), entry(kPhone, -55, true)};
  f.policy.onScanResults(f.store, phoneBetter, 2);
  a = f.policy.update(f.store, NetworkLinkObservation::Connected, -84, t + 1000);
  TEST_ASSERT_TRUE(a.type == NetworkActionType::Connect);
  TEST_ASSERT_EQUAL_UINT8(f.phone, a.slot);
  a = f.policy.update(f.store, NetworkLinkObservation::Connected, -55, t + 4000);
  TEST_ASSERT_TRUE(a.event == NetworkEventType::Connected);  // switched: cooldown starts
  // The phone link turns poor right away and home looks much better: stay.
  t += 4000 + NetworkPolicy::kMinDwellMs + NetworkPolicy::kEvaluateIntervalMs;
  a = f.policy.update(f.store, NetworkLinkObservation::Connected, -85, t);
  TEST_ASSERT_TRUE(a.type == NetworkActionType::StartScan);
  const NetworkScanEntry homeBetter[] = {entry(kHome, -50, true), entry(kPhone, -85, true)};
  f.policy.onScanResults(f.store, homeBetter, 2);
  a = f.policy.update(f.store, NetworkLinkObservation::Connected, -85, t + 1000);
  TEST_ASSERT_TRUE(a.type == NetworkActionType::None);
  // After the cooldown the switch is allowed again.
  t += NetworkPolicy::kSwitchCooldownMs;
  f.policy.requestScan();
  a = f.policy.update(f.store, NetworkLinkObservation::Connected, -85, t);
  TEST_ASSERT_TRUE(a.type == NetworkActionType::StartScan);
  f.policy.onScanResults(f.store, homeBetter, 2);
  a = f.policy.update(f.store, NetworkLinkObservation::Connected, -85, t + 1000);
  TEST_ASSERT_TRUE(a.type == NetworkActionType::Connect);
  TEST_ASSERT_EQUAL_UINT8(f.home, a.slot);
}

void test_quality_is_smoothed() {
  Fixture f;
  const NetworkScanEntry first[] = {entry(kHome, -60, true)};
  connect(f, first, 1, f.home, 1000);
  NetworkQuality q = {true, 20, 0};
  f.policy.onQuality(q);
  q.latencyMs = 400;
  q.lossPercent = 100;  // one bad probe
  f.policy.onQuality(q);
  const NetworkQuality s = f.policy.quality(f.home);
  TEST_ASSERT_TRUE(s.known);
  TEST_ASSERT_EQUAL_UINT16(115, s.latencyMs);   // (3*20 + 400 + 2) / 4
  TEST_ASSERT_EQUAL_UINT8(25, s.lossPercent);   // (3*0 + 100 + 2) / 4
  TEST_ASSERT_TRUE(s.lossPercent < NetworkPolicy::kPoorLossPercent);
  TEST_ASSERT_FALSE(f.policy.quality(NetworkStore::kMaxNetworks).known);
}

void test_failures_are_forgotten() {
  Fixture f;
  const NetworkScanEntry scan[] = {entry(kHome, -60, true), entry(kPhone, -62, true)};
  NetworkAction a = f.policy.update(f.store, NetworkLinkObservation::Down, 0, 0);
  f.policy.onScanResults(f.store, scan, 2);
  a = f.policy.update(f.store, NetworkLinkObservation::Down, 0, 1000);
  TEST_ASSERT_EQUAL_UINT8(f.home, a.slot);
  a = f.policy.update(f.store, NetworkLinkObservation::Failed, 0, 2000);  // home fails
  TEST_ASSERT_EQUAL_UINT8(f.phone, a.slot);
  a = f.policy.update(f.store, NetworkLinkObservation::Connected, -62, 3000);
  TEST_ASSERT_TRUE(a.event == NetworkEventType::Connected);
  uint8_t none[NetworkStore::kMaxNetworks] = {0};
  NetworkCandidate out[8];
  NetworkPolicy::rank(f.store, NetworkMode::Automatic, -1, scan, 2, none, nullptr, out, 8);
  // Right after the failure, a new plan would put the phone first...
  f.policy.requestScan();
  a = f.policy.update(f.store, NetworkLinkObservation::Connected, -62, 20000);
  TEST_ASSERT_TRUE(a.type == NetworkActionType::StartScan);
  f.policy.onScanResults(f.store, scan, 2);
  f.policy.update(f.store, NetworkLinkObservation::Connected, -62, 21000);
  NetworkCandidate c[8];
  TEST_ASSERT_TRUE(f.policy.candidates(c, 8) == 2);
  TEST_ASSERT_EQUAL_UINT8(f.phone, c[0].slot);
  // ...and after kFailureForgetMs the failure no longer counts.
  const uint32_t later = 2000 + NetworkPolicy::kFailureForgetMs;
  f.policy.update(f.store, NetworkLinkObservation::Connected, -62, later);
  f.policy.requestScan();
  a = f.policy.update(f.store, NetworkLinkObservation::Connected, -62, later + 1);
  TEST_ASSERT_TRUE(a.type == NetworkActionType::StartScan);
  f.policy.onScanResults(f.store, scan, 2);
  f.policy.update(f.store, NetworkLinkObservation::Connected, -62, later + 1000);
  TEST_ASSERT_TRUE(f.policy.candidates(c, 8) == 2);
  TEST_ASSERT_EQUAL_UINT8(f.home, c[0].slot);
}

int main(int, char**) {
  UNITY_BEGIN();
  RUN_TEST(test_rank_only_saved_matching_security_and_usable_signal);
  RUN_TEST(test_rank_modes);
  RUN_TEST(test_recent_success_and_failures_change_the_order);
  RUN_TEST(test_no_networks_means_no_radio_until_user_scan);
  RUN_TEST(test_connects_to_best_and_stays_on_a_good_link);
  RUN_TEST(test_failover_to_next_candidate_then_backoff);
  RUN_TEST(test_scans_are_rate_limited);
  RUN_TEST(test_short_drop_is_left_to_the_radio_long_drop_rescans);
  RUN_TEST(test_poor_link_switches_only_for_a_clearly_better_network);
  RUN_TEST(test_phone_priority_moves_to_the_phone);
  RUN_TEST(test_manual_mode);
  RUN_TEST(test_removing_the_network_in_use_disconnects);
  RUN_TEST(test_evaluation_interval_backs_off_and_is_capped);
  RUN_TEST(test_no_second_automatic_switch_within_cooldown);
  RUN_TEST(test_quality_is_smoothed);
  RUN_TEST(test_failures_are_forgotten);
  return UNITY_END();
}
