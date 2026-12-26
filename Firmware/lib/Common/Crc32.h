#pragma once
// VisionX V1 - CRC-32 (header only, pure C++11): the one implementation used
// by the frame protocol (CommProtocol), the media integrity values
// (StorageManager, MEDIA.IDX, the API's "crc32") and the host tests.
//
// IEEE 802.3 / zlib crc32(): reflected polynomial 0xEDB88320, initial value
// 0xFFFFFFFF, final XOR 0xFFFFFFFF. "123456789" gives 0xCBF43926, the same as
// zlib's crc32() and Node's zlib.crc32(). Incremental: feed the bytes in any
// number of pieces between crc32Begin() and crc32End(); the result equals
// one pass over the concatenation.
//
// A 16-entry (nibble) table: two lookups per byte, 64 bytes of constants,
// no static initialisation. About 10 CPU cycles per byte.

#include <stddef.h>
#include <stdint.h>

namespace visionx {

inline uint32_t crc32Begin() {
  return 0xFFFFFFFFu;
}

inline uint32_t crc32Update(uint32_t state, const uint8_t* data, size_t length) {
  static const uint32_t kNibble[16] = {
      0x00000000u, 0x1DB71064u, 0x3B6E20C8u, 0x26D930ACu, 0x76DC4190u, 0x6B6B51F4u,
      0x4DB26158u, 0x5005713Cu, 0xEDB88320u, 0xF00F9344u, 0xD6D6A3E8u, 0xCB61B38Cu,
      0x9B64C2B0u, 0x86D3D2D4u, 0xA00AE278u, 0xBDBDF21Cu,
  };
  for (size_t i = 0; i < length; ++i) {
    state ^= data[i];
    state = (state >> 4) ^ kNibble[state & 0x0Fu];
    state = (state >> 4) ^ kNibble[state & 0x0Fu];
  }
  return state;
}

inline uint32_t crc32End(uint32_t state) {
  return state ^ 0xFFFFFFFFu;
}

// One pass over a whole buffer.
inline uint32_t crc32Of(const uint8_t* data, size_t length) {
  return crc32End(crc32Update(crc32Begin(), data, length));
}

}  // namespace visionx
