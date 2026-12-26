// VisionX V1 - Module 16: NetworkStore. Pure C++11.
#include "NetworkStore.h"
#include "Util.h"

#include <string.h>

namespace visionx {

constexpr size_t NetworkStore::kMaxNetworks;
constexpr size_t NetworkStore::kMaxSsidLength;
constexpr size_t NetworkStore::kMinPassphraseLength;
constexpr size_t NetworkStore::kMaxPassphraseLength;

namespace {

const uint32_t kStoreMagic = 0x56584E57u;  // "VXNW"
const uint16_t kStoreVersion = 1;

// The stored image of the table. Fixed layout (all fields naturally aligned).
struct StoredRecord {
  uint8_t used;
  uint8_t phoneHotspot;
  uint16_t successes;
  uint32_t lastSuccessOrder;
  char ssid[NetworkStore::kMaxSsidLength + 1];
  char passphrase[NetworkStore::kMaxPassphraseLength + 1];
  uint8_t reserved[2];
};

struct StoredTable {
  uint32_t magic;
  uint16_t version;
  uint16_t recordCount;
  uint32_t successCounter;
  StoredRecord records[NetworkStore::kMaxNetworks];
  uint32_t checksum;  // FNV-1a over every byte before this field
};

uint32_t fnv1a(const void* data, size_t length) {
  const uint8_t* p = static_cast<const uint8_t*>(data);
  uint32_t h = 2166136261u;
  for (size_t i = 0; i < length; ++i) {
    h ^= p[i];
    h *= 16777619u;
  }
  return h;
}

uint32_t tableChecksum(const StoredTable& t) {
  return fnv1a(&t, offsetof(StoredTable, checksum));
}

// The stored strings must be terminated within their fields.
bool terminated(const char* s, size_t fieldSize) {
  return memchr(s, '\0', fieldSize) != nullptr;
}

}  // namespace

NetworkStore::NetworkStore(INetworkPersistence* persistence)
    : persistence_(persistence), loaded_(false), successCounter_(0), revision_(0) {
  memset(records_, 0, sizeof(records_));
}

NetworkStore::~NetworkStore() {
  secureZero(records_, sizeof(records_));
}

bool NetworkStore::isValidSsid(const char* ssid) {
  if (ssid == nullptr) {
    return false;
  }
  const size_t n = boundedLength(ssid, kMaxSsidLength);
  if (n == 0 || n > kMaxSsidLength) {
    return false;
  }
  for (size_t i = 0; i < n; ++i) {
    const unsigned char c = static_cast<unsigned char>(ssid[i]);
    if (c < 0x20 || c == 0x7F) {
      return false;
    }
  }
  return true;
}

bool NetworkStore::isValidPassphrase(const char* passphrase) {
  if (passphrase == nullptr) {
    return false;
  }
  const size_t n = boundedLength(passphrase, kMaxPassphraseLength);
  if (n == 0) {
    return true;  // open network
  }
  if (n < kMinPassphraseLength || n > kMaxPassphraseLength) {
    return false;
  }
  for (size_t i = 0; i < n; ++i) {
    const unsigned char c = static_cast<unsigned char>(passphrase[i]);
    if (c < 0x20 || c > 0x7E) {
      return false;
    }
  }
  return true;
}

NetworkStoreResult NetworkStore::begin() {
  secureZero(records_, sizeof(records_));
  successCounter_ = 0;
  loaded_ = true;
  ++revision_;
  if (persistence_ == nullptr) {
    return NetworkStoreResult::Ok;
  }

  StoredTable t;
  const bool read = persistence_->load(&t, sizeof(t));
  const bool valid = read && t.magic == kStoreMagic && t.version == kStoreVersion &&
                     t.recordCount == kMaxNetworks && t.checksum == tableChecksum(t);
  if (valid) {
    successCounter_ = t.successCounter;
    for (size_t i = 0; i < kMaxNetworks; ++i) {
      const StoredRecord& s = t.records[i];
      if (s.used != 1 || !terminated(s.ssid, sizeof(s.ssid)) ||
          !terminated(s.passphrase, sizeof(s.passphrase)) || !isValidSsid(s.ssid) ||
          !isValidPassphrase(s.passphrase)) {
        continue;  // an unusable record is dropped, the others are kept
      }
      Record& r = records_[i];
      r.used = 1;
      r.phoneHotspot = s.phoneHotspot != 0 ? 1 : 0;
      r.successes = s.successes;
      r.lastSuccessOrder = s.lastSuccessOrder;
      memcpy(r.ssid, s.ssid, sizeof(r.ssid));
      memcpy(r.passphrase, s.passphrase, sizeof(r.passphrase));
    }
  }
  secureZero(&t, sizeof(t));
  return NetworkStoreResult::Ok;
}

bool NetworkStore::loaded() const {
  return loaded_;
}

NetworkStoreResult NetworkStore::add(const char* ssid, const char* passphrase, bool phoneHotspot,
                                     uint8_t* slotOut) {
  if (!loaded_) {
    return NetworkStoreResult::NotLoaded;
  }
  if (!isValidSsid(ssid)) {
    return NetworkStoreResult::InvalidSsid;
  }
  if (!isValidPassphrase(passphrase)) {
    return NetworkStoreResult::InvalidPassphrase;
  }
  int slot = findSsid(ssid);
  if (slot < 0) {
    for (size_t i = 0; i < kMaxNetworks; ++i) {
      if (records_[i].used == 0) {
        slot = static_cast<int>(i);
        break;
      }
    }
    if (slot < 0) {
      return NetworkStoreResult::Full;
    }
    Record& fresh = records_[slot];
    wipeRecord(fresh);
    fresh.used = 1;
    memcpy(fresh.ssid, ssid, boundedLength(ssid, kMaxSsidLength));
  }
  Record& r = records_[slot];
  secureZero(r.passphrase, sizeof(r.passphrase));
  memcpy(r.passphrase, passphrase, boundedLength(passphrase, kMaxPassphraseLength));
  r.phoneHotspot = phoneHotspot ? 1 : 0;
  ++revision_;
  if (slotOut != nullptr) {
    *slotOut = static_cast<uint8_t>(slot);
  }
  return persist();
}

NetworkStoreResult NetworkStore::remove(uint8_t slot) {
  if (!loaded_) {
    return NetworkStoreResult::NotLoaded;
  }
  if (slot >= kMaxNetworks || records_[slot].used == 0) {
    return NetworkStoreResult::InvalidSlot;
  }
  wipeRecord(records_[slot]);
  ++revision_;
  return persist();
}

NetworkStoreResult NetworkStore::setPhoneHotspot(uint8_t slot, bool phoneHotspot) {
  if (!loaded_) {
    return NetworkStoreResult::NotLoaded;
  }
  if (slot >= kMaxNetworks || records_[slot].used == 0) {
    return NetworkStoreResult::InvalidSlot;
  }
  records_[slot].phoneHotspot = phoneHotspot ? 1 : 0;
  ++revision_;
  return persist();
}

NetworkStoreResult NetworkStore::clearAll() {
  if (!loaded_) {
    return NetworkStoreResult::NotLoaded;
  }
  for (size_t i = 0; i < kMaxNetworks; ++i) {
    wipeRecord(records_[i]);
  }
  successCounter_ = 0;
  ++revision_;
  return persist();
}

NetworkStoreResult NetworkStore::recordSuccess(uint8_t slot) {
  if (!loaded_) {
    return NetworkStoreResult::NotLoaded;
  }
  if (slot >= kMaxNetworks || records_[slot].used == 0) {
    return NetworkStoreResult::InvalidSlot;
  }
  if (successCounter_ != UINT32_MAX) {
    ++successCounter_;
  }
  Record& r = records_[slot];
  r.lastSuccessOrder = successCounter_;
  if (r.successes != UINT16_MAX) {
    ++r.successes;
  }
  return persist();
}

size_t NetworkStore::count() const {
  size_t n = 0;
  for (size_t i = 0; i < kMaxNetworks; ++i) {
    n += records_[i].used != 0 ? 1 : 0;
  }
  return n;
}

bool NetworkStore::get(uint8_t slot, SavedNetwork& out) const {
  if (slot >= kMaxNetworks || records_[slot].used == 0) {
    return false;
  }
  const Record& r = records_[slot];
  out.slot = slot;
  memcpy(out.ssid, r.ssid, sizeof(out.ssid));
  out.phoneHotspot = r.phoneHotspot != 0;
  out.open = r.passphrase[0] == '\0';
  out.lastSuccessOrder = r.lastSuccessOrder;
  out.successes = r.successes;
  return true;
}

int NetworkStore::findSsid(const char* ssid) const {
  if (ssid == nullptr) {
    return -1;
  }
  for (size_t i = 0; i < kMaxNetworks; ++i) {
    if (records_[i].used != 0 && strncmp(records_[i].ssid, ssid, sizeof(records_[i].ssid)) == 0) {
      return static_cast<int>(i);
    }
  }
  return -1;
}

bool NetworkStore::isPhoneHotspot(uint8_t slot) const {
  return slot < kMaxNetworks && records_[slot].used != 0 && records_[slot].phoneHotspot != 0;
}

int NetworkStore::mostRecentSuccess() const {
  int best = -1;
  uint32_t bestOrder = 0;
  for (size_t i = 0; i < kMaxNetworks; ++i) {
    if (records_[i].used != 0 && records_[i].lastSuccessOrder > bestOrder) {
      bestOrder = records_[i].lastSuccessOrder;
      best = static_cast<int>(i);
    }
  }
  return best;
}

bool NetworkStore::copyPassphrase(uint8_t slot, char (&out)[kMaxPassphraseLength + 1]) const {
  if (slot >= kMaxNetworks || records_[slot].used == 0) {
    return false;
  }
  memcpy(out, records_[slot].passphrase, sizeof(out));
  return true;
}

uint32_t NetworkStore::revision() const {
  return revision_;
}

NetworkStoreResult NetworkStore::persist() {
  if (persistence_ == nullptr) {
    return NetworkStoreResult::PersistFailed;
  }
  StoredTable t;
  memset(&t, 0, sizeof(t));
  t.magic = kStoreMagic;
  t.version = kStoreVersion;
  t.recordCount = kMaxNetworks;
  t.successCounter = successCounter_;
  for (size_t i = 0; i < kMaxNetworks; ++i) {
    const Record& r = records_[i];
    StoredRecord& s = t.records[i];
    if (r.used == 0) {
      continue;
    }
    s.used = 1;
    s.phoneHotspot = r.phoneHotspot;
    s.successes = r.successes;
    s.lastSuccessOrder = r.lastSuccessOrder;
    memcpy(s.ssid, r.ssid, sizeof(s.ssid));
    memcpy(s.passphrase, r.passphrase, sizeof(s.passphrase));
  }
  t.checksum = tableChecksum(t);
  const bool ok = persistence_->save(&t, sizeof(t));
  secureZero(&t, sizeof(t));
  return ok ? NetworkStoreResult::Ok : NetworkStoreResult::PersistFailed;
}

void NetworkStore::wipeRecord(Record& r) {
  secureZero(&r, sizeof(r));
}

}  // namespace visionx
