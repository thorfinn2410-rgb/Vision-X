#pragma once
// VisionX V1 - Module 16: NetworkStore.
//
// The saved Wi-Fi networks: up to kMaxNetworks SSID + passphrase pairs, a
// "phone hotspot" flag per network and a small connection history used by
// NetworkPolicy (most recent success, success count). Persisted as one
// checksummed record through INetworkPersistence (NVS via Preferences on the
// ESP32, PreferencesNetworkPersistence); a fake is used on the host.
//
// Passphrases leave this class only through copyPassphrase(), which exists
// for NetworkSupervisor to hand them to the Wi-Fi driver. get() and every
// other reader return the SSID and flags only. Nothing here prints, logs or
// serializes a passphrase, and removed records are wiped in RAM before the
// table is saved again.
//
// NVS on this board is not encrypted: anyone with physical access to the
// flash can read the stored passphrases (the same as the Arduino WiFi
// library's own NVS storage). See README.
//
// Pure C++11: no Arduino/ESP-IDF headers, no heap, no Serial output. Not
// thread-safe: one task (the main loop).

#include <stddef.h>
#include <stdint.h>

namespace visionx {

// Storage for the table, as one opaque blob.
class INetworkPersistence {
 public:
  // Reads exactly `size` bytes. False if nothing is stored, the stored record
  // has a different size, or the read failed (`blob` contents unspecified).
  virtual bool load(void* blob, size_t size) = 0;
  // Replaces the stored record. False if it could not be written.
  virtual bool save(const void* blob, size_t size) = 0;

 protected:
  ~INetworkPersistence() {}
};

enum class NetworkStoreResult : uint8_t {
  Ok,
  InvalidSsid,        // null, empty, longer than 32 bytes, or a control character
  InvalidPassphrase,  // not "" (open) and not 8-63 printable ASCII characters
  InvalidSlot,        // slot out of range or empty
  Full,               // kMaxNetworks networks are already saved
  PersistFailed,      // the change is applied in RAM but could not be saved
  NotLoaded,          // begin() has not run
};

// A saved network as everyone except the radio sees it: no passphrase.
struct SavedNetwork {
  uint8_t slot;
  char ssid[33];              // exact SSID bytes (may be UTF-8), NUL-terminated
  bool phoneHotspot;          // preferred in PhonePriority mode
  bool open;                  // saved without a passphrase
  uint32_t lastSuccessOrder;  // 0 = never connected; larger = more recent
  uint16_t successes;         // connections since it was saved (saturating)
};

class NetworkStore {
 public:
  static constexpr size_t kMaxNetworks = 6;
  static constexpr size_t kMaxSsidLength = 32;
  static constexpr size_t kMinPassphraseLength = 8;
  static constexpr size_t kMaxPassphraseLength = 63;

  // `persistence` may be null (nothing is loaded or saved; PersistFailed on
  // every change). Not owned; it must outlive this object.
  explicit NetworkStore(INetworkPersistence* persistence);
  // Wipes every passphrase held in RAM.
  ~NetworkStore();

  NetworkStore(const NetworkStore&) = delete;
  NetworkStore& operator=(const NetworkStore&) = delete;

  // Loads the table. A missing, foreign or corrupted record gives an empty
  // table (Ok); nothing is written until the first change.
  NetworkStoreResult begin();
  bool loaded() const;

  // Saves a network. An SSID that is already saved keeps its slot and history
  // and gets the new passphrase and flag. ssid: 1-32 bytes, no control
  // characters (0x00-0x1F, 0x7F); UTF-8 is accepted. passphrase: "" for an open
  // network, otherwise 8-63 printable ASCII characters. *slotOut (if not null)
  // receives the slot on Ok and on PersistFailed.
  NetworkStoreResult add(const char* ssid, const char* passphrase, bool phoneHotspot,
                         uint8_t* slotOut);
  NetworkStoreResult remove(uint8_t slot);
  NetworkStoreResult setPhoneHotspot(uint8_t slot, bool phoneHotspot);
  NetworkStoreResult clearAll();

  // A connection to `slot` succeeded: it becomes the most recent success.
  NetworkStoreResult recordSuccess(uint8_t slot);

  size_t count() const;
  bool get(uint8_t slot, SavedNetwork& out) const;  // false (out unchanged) for an empty slot
  int findSsid(const char* ssid) const;             // slot, or -1
  bool isPhoneHotspot(uint8_t slot) const;          // false for an empty slot
  // The slot with the largest lastSuccessOrder, or -1 if none ever connected.
  int mostRecentSuccess() const;

  // For the radio only (NetworkSupervisor). Wipe `out` after use.
  bool copyPassphrase(uint8_t slot, char (&out)[kMaxPassphraseLength + 1]) const;

  // Changes whenever the set of networks or a flag changes (not on
  // recordSuccess), so NetworkPolicy can re-plan.
  uint32_t revision() const;

  static bool isValidSsid(const char* ssid);
  static bool isValidPassphrase(const char* passphrase);

 private:
  struct Record {
    uint8_t used;
    uint8_t phoneHotspot;
    uint16_t successes;
    uint32_t lastSuccessOrder;
    char ssid[kMaxSsidLength + 1];
    char passphrase[kMaxPassphraseLength + 1];
  };

  NetworkStoreResult persist();
  void wipeRecord(Record& r);

  INetworkPersistence* persistence_;
  bool loaded_;
  uint32_t successCounter_;  // last lastSuccessOrder handed out
  uint32_t revision_;
  Record records_[kMaxNetworks];
};

}  // namespace visionx
