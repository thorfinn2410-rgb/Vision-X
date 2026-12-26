#pragma once
// VisionX V1 - the Range request header of the media downloads (pure C++11,
// host-tested). GET /api/photos/{id} and /api/videos/{id} accept exactly one
// byte range:
//
//   bytes=N-     from N to the end
//   bytes=N-M    N to M inclusive (M past the end is cut to the end)
//
// Everything else (other units, suffix ranges "bytes=-N", several ranges,
// junk, numbers that do not fit) is ignored: the whole file is sent with
// 200, as if there were no Range header. A well-formed range that cannot be
// served (N >= size, or N > M) is answered with 416 and
// "Content-Range: bytes */<size>".

#include <stddef.h>
#include <stdint.h>

namespace visionx {

struct ByteRangeRequest {
  bool present;   // a single well-formed "bytes=N-" or "bytes=N-M"
  uint64_t first;
  bool hasLast;   // false for "bytes=N-"
  uint64_t last;
};

// Syntax only (the file size is not needed). header may be null (no Range
// header) and need not be NUL-terminated within `length`.
ByteRangeRequest parseRangeHeader(const char* header, size_t length);

enum class ByteRangeResult : uint8_t {
  Full,           // no usable Range: 200 with the whole file
  Partial,        // 206: bytes first..last (inclusive) of totalSize
  Unsatisfiable,  // 416 with "Content-Range: bytes */totalSize"
};

// The response for `request` on a file of totalSize bytes. On Partial,
// first <= last < totalSize.
ByteRangeResult resolveByteRange(const ByteRangeRequest& request, uint32_t totalSize,
                                 uint32_t& first, uint32_t& last);

}  // namespace visionx
