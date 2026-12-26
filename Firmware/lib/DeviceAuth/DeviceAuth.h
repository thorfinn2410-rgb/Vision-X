#pragma once
// VisionX V1 - Module 23: DeviceAuth.
//
// The device's API token and the check of presented tokens, with a per-client
// rate limit. HttpApi uses it for every protected HTTP request and for the
// WebSocket handshake message.
//
// Token: 24 characters from a 32-character alphabet without look-alikes
// (no 0, 1, I, O), i.e. 120 random bits from IRandomSource (the ESP32-S3
// hardware RNG). Shown to people as "XXXX-XXXX-XXXX-XXXX-XXXX-XXXX"; checks
// accept any case and ignore '-' and spaces. Stored through ITokenStorage
// (NVS on the ESP32). It is never part of a URL, a log line or an error.
//
// Rate limit: per client (IPv4 address), the first kFreeAttempts wrong tokens
// cost nothing; each further one locks that client out for kBaseLockoutMs,
// doubling up to kMaxLockoutMs. A correct token clears the client's record.
// While locked out, presented tokens are not even compared.
//
// Pure C++11, no heap. Not thread-safe: the caller serializes access
// (HttpApi holds a spinlock around every call that touches the token).

#include <stddef.h>
#include <stdint.h>

namespace visionx {

class ITokenStorage {
 public:
  // Copies the stored token (terminated) into out; false if none is stored.
  virtual bool load(char* out, size_t capacity) = 0;
  virtual bool save(const char* token) = 0;

 protected:
  ~ITokenStorage() {}
};

class IRandomSource {
 public:
  virtual void fill(uint8_t* buffer, size_t length) = 0;

 protected:
  ~IRandomSource() {}
};

enum class AuthCheck : uint8_t {
  Ok,
  Missing,    // no token presented (not counted as a failure)
  Invalid,    // wrong or malformed token (counted)
  LockedOut,  // too many wrong tokens from this client; retry later
  NoToken,    // the device has no token yet (created with the first server start)
};

class DeviceAuth {
 public:
  static constexpr size_t kTokenLength = 24;
  static constexpr size_t kFormattedLength = 29;  // 6 groups of 4, 5 dashes
  static constexpr size_t kMaxPresentedLength = 64;
  static constexpr size_t kClientSlots = 8;
  static constexpr uint8_t kFreeAttempts = 5;
  static constexpr uint32_t kBaseLockoutMs = 30000;
  static constexpr uint32_t kMaxLockoutMs = 600000;

  DeviceAuth(ITokenStorage* storage, IRandomSource* random);
  ~DeviceAuth();  // wipes the token held in RAM

  DeviceAuth(const DeviceAuth&) = delete;
  DeviceAuth& operator=(const DeviceAuth&) = delete;

  // Loads the stored token, if there is a valid one. Does not create one.
  void begin();
  bool hasToken() const;

  // Makes a new random token into `out` (terminated) without applying it.
  void createToken(char (&out)[kTokenLength + 1]);
  // Saves `token` (must be a valid token) through the storage.
  bool persist(const char* token);
  // Makes `token` the active one and forgets every client record. Returns
  // false (nothing changed) for an invalid token.
  bool apply(const char* token);

  // The active token grouped for display; false if there is none.
  bool formatted(char (&out)[kFormattedLength + 1]) const;

  // Checks a presented token (length bytes, not necessarily terminated) for
  // client `clientId` (its IPv4 address; 0 if unknown).
  AuthCheck check(const char* presented, size_t length, uint32_t clientId, uint32_t nowMs);
  // Time left in the client's lockout; 0 when not locked out.
  uint32_t retryAfterMs(uint32_t clientId, uint32_t nowMs) const;

  // Canonical form of a presented token (upper case, separators removed).
  // False if it is not exactly kTokenLength alphabet characters.
  static bool normalize(const char* presented, size_t length, char (&out)[kTokenLength + 1]);
  static bool isValidToken(const char* token);

 private:
  struct ClientRecord {
    bool used;
    uint32_t clientId;
    uint8_t failures;
    // A lockout is its start and length (0 = none), compared as elapsed time
    // (unsigned now - start), which stays correct across millis() wrap-around.
    // An absolute deadline would read as "not reached" again 2^31 ms (24.8
    // days) after it passed.
    uint32_t lockStartMs;
    uint32_t lockMs;
    uint32_t lastSeenMs;
  };

  ClientRecord* recordFor(uint32_t clientId, uint32_t nowMs, bool create);

  ITokenStorage* storage_;
  IRandomSource* random_;
  bool hasToken_;
  char token_[kTokenLength + 1];
  ClientRecord clients_[kClientSlots];
};

}  // namespace visionx
