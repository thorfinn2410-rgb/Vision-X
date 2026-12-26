// Module 16 host tests: NetworkStore validation, slots, persistence round
// trip, corruption handling and passphrase handling, through a fake
// INetworkPersistence.
#include <string.h>
#include <unity.h>

#include "NetworkStore.h"

using namespace visionx;

void setUp() {}
void tearDown() {}

namespace {

// Test double only: keeps one stored blob in memory.
class FakePersistence : public INetworkPersistence {
 public:
  FakePersistence() : stored(false), size(0), saves(0), failSaves(false) {
    memset(blob, 0, sizeof(blob));
  }
  bool load(void* out, size_t n) override {
    if (!stored || n != size) {
      return false;
    }
    memcpy(out, blob, n);
    return true;
  }
  bool save(const void* in, size_t n) override {
    ++saves;
    if (failSaves || n > sizeof(blob)) {
      return false;
    }
    memcpy(blob, in, n);
    size = n;
    stored = true;
    return true;
  }

  bool stored;
  size_t size;
  int saves;
  bool failSaves;
  uint8_t blob[2048];
};

const char kHome[] = "Nirupam_2.4G";
// The phone's name with a typographic apostrophe (U+2019, 3 bytes in UTF-8).
const char kPhoneCurly[] = "Nirupam\xE2\x80\x99s F23";
const char kPhoneAscii[] = "Nirupam's F23";

}  // namespace

void test_empty_store_loads_empty() {
  FakePersistence p;
  NetworkStore store(&p);
  TEST_ASSERT_TRUE(store.begin() == NetworkStoreResult::Ok);
  TEST_ASSERT_TRUE(store.loaded());
  TEST_ASSERT_EQUAL_UINT32(0, store.count());
  TEST_ASSERT_EQUAL_INT(0, p.saves);  // nothing written until a change
  TEST_ASSERT_EQUAL_INT(-1, store.mostRecentSuccess());
}

void test_add_get_and_passphrase_copy() {
  FakePersistence p;
  NetworkStore store(&p);
  store.begin();
  uint8_t slot = 99;
  TEST_ASSERT_TRUE(store.add(kHome, "correct horse", false, &slot) == NetworkStoreResult::Ok);
  TEST_ASSERT_EQUAL_UINT8(0, slot);
  TEST_ASSERT_EQUAL_UINT32(1, store.count());
  SavedNetwork n;
  TEST_ASSERT_TRUE(store.get(0, n));
  TEST_ASSERT_EQUAL_STRING(kHome, n.ssid);
  TEST_ASSERT_FALSE(n.open);
  TEST_ASSERT_FALSE(n.phoneHotspot);
  char pass[NetworkStore::kMaxPassphraseLength + 1];
  TEST_ASSERT_TRUE(store.copyPassphrase(0, pass));
  TEST_ASSERT_EQUAL_STRING("correct horse", pass);
  TEST_ASSERT_FALSE(store.copyPassphrase(1, pass));
}

void test_validation() {
  FakePersistence p;
  NetworkStore store(&p);
  store.begin();
  TEST_ASSERT_TRUE(store.add("", "password1", false, nullptr) == NetworkStoreResult::InvalidSsid);
  TEST_ASSERT_TRUE(store.add(nullptr, "password1", false, nullptr) ==
                   NetworkStoreResult::InvalidSsid);
  TEST_ASSERT_TRUE(store.add("123456789012345678901234567890123", "password1", false, nullptr) ==
                   NetworkStoreResult::InvalidSsid);  // 33 bytes
  TEST_ASSERT_TRUE(store.add("bad\tssid", "password1", false, nullptr) ==
                   NetworkStoreResult::InvalidSsid);
  TEST_ASSERT_TRUE(store.add(kHome, "short77", false, nullptr) ==
                   NetworkStoreResult::InvalidPassphrase);  // 7 characters
  char tooLong[65];
  memset(tooLong, 'a', 64);
  tooLong[64] = '\0';
  TEST_ASSERT_TRUE(store.add(kHome, tooLong, false, nullptr) ==
                   NetworkStoreResult::InvalidPassphrase);
  TEST_ASSERT_TRUE(store.add(kHome, "pass\x01word", false, nullptr) ==
                   NetworkStoreResult::InvalidPassphrase);
  TEST_ASSERT_TRUE(store.add("12345678901234567890123456789012", "password1", false, nullptr) ==
                   NetworkStoreResult::Ok);  // exactly 32 bytes
  TEST_ASSERT_TRUE(store.add("CafeOpen", "", false, nullptr) == NetworkStoreResult::Ok);
  SavedNetwork n;
  TEST_ASSERT_TRUE(store.get(static_cast<uint8_t>(store.findSsid("CafeOpen")), n));
  TEST_ASSERT_TRUE(n.open);
}

void test_utf8_ssid_matches_exact_bytes_only() {
  FakePersistence p;
  NetworkStore store(&p);
  store.begin();
  uint8_t slot = 0;
  TEST_ASSERT_TRUE(store.add(kPhoneCurly, "hotspot-pass", true, &slot) == NetworkStoreResult::Ok);
  TEST_ASSERT_EQUAL_INT(slot, store.findSsid(kPhoneCurly));
  TEST_ASSERT_EQUAL_INT(-1, store.findSsid(kPhoneAscii));  // a different SSID
  TEST_ASSERT_TRUE(store.isPhoneHotspot(slot));
}

void test_same_ssid_updates_in_place() {
  FakePersistence p;
  NetworkStore store(&p);
  store.begin();
  uint8_t first = 0;
  uint8_t second = 0;
  store.add(kHome, "password-one", false, &first);
  store.recordSuccess(first);
  store.add(kHome, "password-two", true, &second);
  TEST_ASSERT_EQUAL_UINT8(first, second);
  TEST_ASSERT_EQUAL_UINT32(1, store.count());
  char pass[NetworkStore::kMaxPassphraseLength + 1];
  store.copyPassphrase(first, pass);
  TEST_ASSERT_EQUAL_STRING("password-two", pass);
  SavedNetwork n;
  store.get(first, n);
  TEST_ASSERT_TRUE(n.phoneHotspot);
  TEST_ASSERT_EQUAL_UINT16(1, n.successes);  // history kept
}

void test_full_and_remove() {
  FakePersistence p;
  NetworkStore store(&p);
  store.begin();
  char ssid[8];
  for (size_t i = 0; i < NetworkStore::kMaxNetworks; ++i) {
    ssid[0] = 'n';
    ssid[1] = static_cast<char>('0' + i);
    ssid[2] = '\0';
    TEST_ASSERT_TRUE(store.add(ssid, "password1", false, nullptr) == NetworkStoreResult::Ok);
  }
  TEST_ASSERT_TRUE(store.add("extra", "password1", false, nullptr) == NetworkStoreResult::Full);
  TEST_ASSERT_TRUE(store.remove(2) == NetworkStoreResult::Ok);
  TEST_ASSERT_TRUE(store.remove(2) == NetworkStoreResult::InvalidSlot);
  TEST_ASSERT_TRUE(store.remove(9) == NetworkStoreResult::InvalidSlot);
  char pass[NetworkStore::kMaxPassphraseLength + 1];
  TEST_ASSERT_FALSE(store.copyPassphrase(2, pass));
  uint8_t slot = 0;
  TEST_ASSERT_TRUE(store.add("extra", "password1", false, &slot) == NetworkStoreResult::Ok);
  TEST_ASSERT_EQUAL_UINT8(2, slot);  // the freed slot is reused
}

void test_persistence_round_trip() {
  FakePersistence p;
  {
    NetworkStore store(&p);
    store.begin();
    uint8_t home = 0;
    uint8_t phone = 0;
    store.add(kHome, "home-password", false, &home);
    store.add(kPhoneCurly, "phone-password", true, &phone);
    store.recordSuccess(phone);
  }
  NetworkStore reloaded(&p);
  reloaded.begin();
  TEST_ASSERT_EQUAL_UINT32(2, reloaded.count());
  const int phone = reloaded.findSsid(kPhoneCurly);
  TEST_ASSERT_TRUE(phone >= 0);
  TEST_ASSERT_TRUE(reloaded.isPhoneHotspot(static_cast<uint8_t>(phone)));
  TEST_ASSERT_EQUAL_INT(phone, reloaded.mostRecentSuccess());
  char pass[NetworkStore::kMaxPassphraseLength + 1];
  TEST_ASSERT_TRUE(reloaded.copyPassphrase(static_cast<uint8_t>(phone), pass));
  TEST_ASSERT_EQUAL_STRING("phone-password", pass);
}

void test_corrupted_record_gives_empty_table() {
  FakePersistence p;
  {
    NetworkStore store(&p);
    store.begin();
    store.add(kHome, "home-password", false, nullptr);
  }
  p.blob[20] ^= 0x5A;  // flip bits inside the record: checksum mismatch
  NetworkStore reloaded(&p);
  TEST_ASSERT_TRUE(reloaded.begin() == NetworkStoreResult::Ok);
  TEST_ASSERT_EQUAL_UINT32(0, reloaded.count());
}

void test_persist_failure_keeps_change_in_ram() {
  FakePersistence p;
  NetworkStore store(&p);
  store.begin();
  p.failSaves = true;
  uint8_t slot = 0;
  TEST_ASSERT_TRUE(store.add(kHome, "home-password", false, &slot) ==
                   NetworkStoreResult::PersistFailed);
  TEST_ASSERT_EQUAL_UINT32(1, store.count());
  NetworkStore noPersistence(nullptr);
  noPersistence.begin();
  TEST_ASSERT_TRUE(noPersistence.add(kHome, "home-password", false, nullptr) ==
                   NetworkStoreResult::PersistFailed);
}

void test_revision_and_success_order() {
  FakePersistence p;
  NetworkStore store(&p);
  TEST_ASSERT_TRUE(store.add(kHome, "home-password", false, nullptr) ==
                   NetworkStoreResult::NotLoaded);
  store.begin();
  const uint32_t r0 = store.revision();
  uint8_t a = 0;
  uint8_t b = 0;
  store.add("A-net", "password1", false, &a);
  store.add("B-net", "password1", false, &b);
  const uint32_t r1 = store.revision();
  TEST_ASSERT_TRUE(r1 != r0);
  store.recordSuccess(a);
  store.recordSuccess(b);
  TEST_ASSERT_EQUAL_UINT32(r1, store.revision());  // history is not a plan change
  TEST_ASSERT_EQUAL_INT(b, store.mostRecentSuccess());
  store.recordSuccess(a);
  TEST_ASSERT_EQUAL_INT(a, store.mostRecentSuccess());
  store.setPhoneHotspot(b, true);
  TEST_ASSERT_TRUE(store.revision() != r1);
  store.clearAll();
  TEST_ASSERT_EQUAL_UINT32(0, store.count());
  TEST_ASSERT_EQUAL_INT(-1, store.mostRecentSuccess());
}

int main(int, char**) {
  UNITY_BEGIN();
  RUN_TEST(test_empty_store_loads_empty);
  RUN_TEST(test_add_get_and_passphrase_copy);
  RUN_TEST(test_validation);
  RUN_TEST(test_utf8_ssid_matches_exact_bytes_only);
  RUN_TEST(test_same_ssid_updates_in_place);
  RUN_TEST(test_full_and_remove);
  RUN_TEST(test_persistence_round_trip);
  RUN_TEST(test_corrupted_record_gives_empty_table);
  RUN_TEST(test_persist_failure_keeps_change_in_ram);
  RUN_TEST(test_revision_and_success_order);
  return UNITY_END();
}
