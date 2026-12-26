#pragma once
// VisionX V1 - shared helpers (header only, pure C++11).
//
// Small functions that several modules need in identical form. They used to
// be copied into each module's anonymous namespace; this is now the single
// definition.

#include <stddef.h>
#include <stdint.h>

namespace visionx {

// Counters that stop at UINT32_MAX instead of wrapping.
inline void saturatingIncrement(uint32_t& counter) {
  if (counter != UINT32_MAX) {
    ++counter;
  }
}

// Big-endian (network order) field access.
inline uint16_t get16(const uint8_t* p) {
  return static_cast<uint16_t>((static_cast<uint16_t>(p[0]) << 8) | p[1]);
}

inline uint32_t get32(const uint8_t* p) {
  return (static_cast<uint32_t>(p[0]) << 24) | (static_cast<uint32_t>(p[1]) << 16) |
         (static_cast<uint32_t>(p[2]) << 8) | static_cast<uint32_t>(p[3]);
}

inline void put16(uint8_t* p, uint16_t v) {
  p[0] = static_cast<uint8_t>(v >> 8);
  p[1] = static_cast<uint8_t>(v);
}

inline void put32(uint8_t* p, uint32_t v) {
  p[0] = static_cast<uint8_t>(v >> 24);
  p[1] = static_cast<uint8_t>(v >> 16);
  p[2] = static_cast<uint8_t>(v >> 8);
  p[3] = static_cast<uint8_t>(v);
}

// Overwrites memory through a volatile pointer so the stores are not
// optimized away (used for buffers that held passphrases or tokens).
inline void secureZero(void* buffer, size_t size) {
  volatile uint8_t* p = static_cast<volatile uint8_t*>(buffer);
  for (size_t i = 0; i < size; ++i) {
    p[i] = 0;
  }
}

// Length of s, reading at most maxLength + 1 bytes: a result above
// maxLength means "too long" (s need not be terminated within the limit).
inline size_t boundedLength(const char* s, size_t maxLength) {
  size_t n = 0;
  while (n <= maxLength && s[n] != '\0') {
    ++n;
  }
  return n;
}

// Characters for codes people read and type (pairing code, setup
// passphrase): 32 symbols without look-alikes (no 0, 1, I, O), so every
// random byte's low 5 bits give one uniformly chosen character.
inline char readableCharacter(uint8_t randomByte) {
  static const char kReadable[] = "23456789ABCDEFGHJKLMNPQRSTUVWXYZ";
  return kReadable[randomByte & 0x1F];
}

inline bool isReadableCharacter(char c) {
  return (c >= '2' && c <= '9') || (c >= 'A' && c <= 'Z' && c != 'I' && c != 'O');
}

// Wrap-safe: has `now` reached `deadline` (within half the uint32_t range)?
inline bool timeReached(uint32_t now, uint32_t deadline) {
  return static_cast<int32_t>(now - deadline) >= 0;
}

}  // namespace visionx
