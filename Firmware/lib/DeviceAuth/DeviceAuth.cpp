// VisionX V1 - Module 23: DeviceAuth. Pure C++11.
#include "DeviceAuth.h"

#include <string.h>

#include "Util.h"

namespace visionx {

constexpr size_t DeviceAuth::kTokenLength;
constexpr size_t DeviceAuth::kFormattedLength;
constexpr size_t DeviceAuth::kMaxPresentedLength;
constexpr size_t DeviceAuth::kClientSlots;
constexpr uint8_t DeviceAuth::kFreeAttempts;
constexpr uint32_t DeviceAuth::kBaseLockoutMs;
constexpr uint32_t DeviceAuth::kMaxLockoutMs;

DeviceAuth::DeviceAuth(ITokenStorage* storage, IRandomSource* random)
    : storage_(storage), random_(random), hasToken_(false) {
  memset(token_, 0, sizeof(token_));
  memset(clients_, 0, sizeof(clients_));
}

DeviceAuth::~DeviceAuth() {
  secureZero(token_, sizeof(token_));
}

void DeviceAuth::begin() {
  hasToken_ = false;
  secureZero(token_, sizeof(token_));
  if (storage_ == nullptr) {
    return;
  }
  char loaded[kMaxPresentedLength + 1];
  memset(loaded, 0, sizeof(loaded));
  if (storage_->load(loaded, sizeof(loaded)) && isValidToken(loaded)) {
    memcpy(token_, loaded, kTokenLength);
    token_[kTokenLength] = '\0';
    hasToken_ = true;
  }
  secureZero(loaded, sizeof(loaded));
}

bool DeviceAuth::hasToken() const {
  return hasToken_;
}

void DeviceAuth::createToken(char (&out)[kTokenLength + 1]) {
  uint8_t bytes[kTokenLength];
  if (random_ != nullptr) {
    random_->fill(bytes, sizeof(bytes));
  } else {
    memset(bytes, 0, sizeof(bytes));
  }
  for (size_t i = 0; i < kTokenLength; ++i) {
    out[i] = readableCharacter(bytes[i]);  // 5 uniform bits per character
  }
  out[kTokenLength] = '\0';
  secureZero(bytes, sizeof(bytes));
}

bool DeviceAuth::persist(const char* token) {
  return storage_ != nullptr && isValidToken(token) && storage_->save(token);
}

bool DeviceAuth::apply(const char* token) {
  if (!isValidToken(token)) {
    return false;
  }
  memcpy(token_, token, kTokenLength);
  token_[kTokenLength] = '\0';
  hasToken_ = true;
  memset(clients_, 0, sizeof(clients_));
  return true;
}

bool DeviceAuth::formatted(char (&out)[kFormattedLength + 1]) const {
  if (!hasToken_) {
    return false;
  }
  size_t n = 0;
  for (size_t i = 0; i < kTokenLength; ++i) {
    if (i != 0 && i % 4 == 0) {
      out[n++] = '-';
    }
    out[n++] = token_[i];
  }
  out[n] = '\0';
  return true;
}

bool DeviceAuth::normalize(const char* presented, size_t length, char (&out)[kTokenLength + 1]) {
  if (presented == nullptr || length > kMaxPresentedLength) {
    return false;
  }
  size_t n = 0;
  for (size_t i = 0; i < length; ++i) {
    char c = presented[i];
    if (c == '-' || c == ' ') {
      continue;
    }
    if (c >= 'a' && c <= 'z') {
      c = static_cast<char>(c - 'a' + 'A');
    }
    if (n == kTokenLength || !isReadableCharacter(c)) {
      return false;
    }
    out[n++] = c;
  }
  out[n] = '\0';
  return n == kTokenLength;
}

bool DeviceAuth::isValidToken(const char* token) {
  if (token == nullptr) {
    return false;
  }
  for (size_t i = 0; i < kTokenLength; ++i) {
    if (!isReadableCharacter(token[i])) {
      return false;
    }
  }
  return token[kTokenLength] == '\0';
}

DeviceAuth::ClientRecord* DeviceAuth::recordFor(uint32_t clientId, uint32_t nowMs, bool create) {
  ClientRecord* oldest = &clients_[0];
  for (size_t i = 0; i < kClientSlots; ++i) {
    ClientRecord& r = clients_[i];
    if (r.used && r.clientId == clientId) {
      return &r;
    }
    if (!r.used) {
      oldest = &r;
    } else if (oldest->used &&
               static_cast<uint32_t>(nowMs - r.lastSeenMs) >
                   static_cast<uint32_t>(nowMs - oldest->lastSeenMs)) {
      oldest = &r;
    }
  }
  if (!create) {
    return nullptr;
  }
  // A free slot, or the least recently seen client. A client still locked
  // out is only replaced when every slot is in use.
  memset(oldest, 0, sizeof(*oldest));
  oldest->used = true;
  oldest->clientId = clientId;
  return oldest;
}

uint32_t DeviceAuth::retryAfterMs(uint32_t clientId, uint32_t nowMs) const {
  for (size_t i = 0; i < kClientSlots; ++i) {
    const ClientRecord& r = clients_[i];
    if (r.used && r.clientId == clientId && r.lockMs != 0) {
      const uint32_t elapsed = nowMs - r.lockStartMs;
      if (elapsed < r.lockMs) {
        return r.lockMs - elapsed;
      }
    }
  }
  return 0;
}

AuthCheck DeviceAuth::check(const char* presented, size_t length, uint32_t clientId,
                            uint32_t nowMs) {
  if (!hasToken_) {
    return AuthCheck::NoToken;
  }
  // An expired lockout is cleared, so its elapsed-time check cannot match
  // again when millis() wraps (every 49.7 days).
  ClientRecord* existing = recordFor(clientId, nowMs, false);
  if (existing != nullptr && existing->lockMs != 0 &&
      static_cast<uint32_t>(nowMs - existing->lockStartMs) >= existing->lockMs) {
    existing->lockMs = 0;
  }
  if (retryAfterMs(clientId, nowMs) != 0) {
    return AuthCheck::LockedOut;  // not compared while locked out
  }
  if (presented == nullptr || length == 0) {
    return AuthCheck::Missing;
  }
  char candidate[kTokenLength + 1];
  const bool wellFormed = normalize(presented, length, candidate);
  // Constant-time comparison over the full length.
  uint8_t diff = wellFormed ? 0 : 1;
  for (size_t i = 0; i < kTokenLength; ++i) {
    diff = static_cast<uint8_t>(diff | (static_cast<uint8_t>(wellFormed ? candidate[i] : 0) ^
                                        static_cast<uint8_t>(token_[i])));
  }
  secureZero(candidate, sizeof(candidate));

  if (diff == 0) {
    ClientRecord* r = recordFor(clientId, nowMs, false);
    if (r != nullptr) {
      memset(r, 0, sizeof(*r));
    }
    return AuthCheck::Ok;
  }
  ClientRecord* r = recordFor(clientId, nowMs, true);
  r->lastSeenMs = nowMs;
  if (r->failures != UINT8_MAX) {
    ++r->failures;
  }
  if (r->failures > kFreeAttempts) {
    const uint8_t steps = static_cast<uint8_t>(r->failures - kFreeAttempts - 1);
    uint32_t lockout = kBaseLockoutMs;
    for (uint8_t i = 0; i < steps && lockout < kMaxLockoutMs; ++i) {
      lockout *= 2;
    }
    if (lockout > kMaxLockoutMs) {
      lockout = kMaxLockoutMs;
    }
    r->lockStartMs = nowMs;
    r->lockMs = lockout;  // at least kBaseLockoutMs, so never 0 here
  }
  return AuthCheck::Invalid;
}

}  // namespace visionx
