// VisionX V1 - Range header parsing for the media downloads. Pure C++11.
#include "HttpRange.h"

namespace visionx {

namespace {

bool isSpace(char c) {
  return c == ' ' || c == '\t';
}

// Decimal digits [p, end) into out; false if empty, not digits, or more than
// 18 digits (well beyond any file size, and no overflow possible).
bool parseNumber(const char* p, const char* end, uint64_t& out) {
  if (p == end || end - p > 18) {
    return false;
  }
  uint64_t v = 0;
  for (; p != end; ++p) {
    if (*p < '0' || *p > '9') {
      return false;
    }
    v = v * 10 + static_cast<uint64_t>(*p - '0');
  }
  out = v;
  return true;
}

}  // namespace

ByteRangeRequest parseRangeHeader(const char* header, size_t length) {
  ByteRangeRequest none = {false, 0, false, 0};
  if (header == nullptr) {
    return none;
  }
  size_t n = 0;
  while (n < length && header[n] != '\0') {
    ++n;
  }
  const char* p = header;
  const char* end = header + n;
  while (p != end && isSpace(*p)) {
    ++p;
  }
  while (end != p && isSpace(end[-1])) {
    --end;
  }
  // The unit, case-insensitively (RFC 9110: range units are case-insensitive).
  const char unit[] = "bytes=";
  for (size_t i = 0; i < sizeof(unit) - 1; ++i, ++p) {
    if (p == end) {
      return none;
    }
    char c = *p;
    if (c >= 'A' && c <= 'Z') {
      c = static_cast<char>(c - 'A' + 'a');
    }
    if (c != unit[i]) {
      return none;
    }
  }
  const char* dash = p;
  while (dash != end && *dash != '-') {
    if (*dash == ',') {
      return none;  // several ranges
    }
    ++dash;
  }
  if (dash == end) {
    return none;
  }
  ByteRangeRequest r = {true, 0, false, 0};
  if (!parseNumber(p, dash, r.first)) {
    return none;  // includes the suffix form "bytes=-N"
  }
  const char* tail = dash + 1;
  if (tail == end) {
    return r;  // bytes=N-
  }
  if (!parseNumber(tail, end, r.last)) {
    return none;  // junk or a further range after a comma
  }
  r.hasLast = true;
  return r;
}

ByteRangeResult resolveByteRange(const ByteRangeRequest& request, uint32_t totalSize,
                                 uint32_t& first, uint32_t& last) {
  first = 0;
  last = 0;
  if (!request.present) {
    return ByteRangeResult::Full;
  }
  if (request.first >= totalSize || (request.hasLast && request.last < request.first)) {
    return ByteRangeResult::Unsatisfiable;
  }
  first = static_cast<uint32_t>(request.first);
  last = (request.hasLast && request.last < totalSize) ? static_cast<uint32_t>(request.last)
                                                        : totalSize - 1;
  return ByteRangeResult::Partial;
}

}  // namespace visionx
