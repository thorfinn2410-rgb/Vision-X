// VisionX V1 - media metadata on the card: formatting, parsing and the ID
// rule. Pure C++11 (built on the host for the tests and on the ESP32).
#include "MediaIndex.h"

#include <stdio.h>
#include <string.h>

namespace visionx {

namespace {

const char kHexDigits[] = "0123456789abcdef";

// Unsigned decimal of at most maxDigits digits, no sign, no spaces.
bool parseDecimal(const char* p, size_t length, size_t maxDigits, uint64_t& out) {
  if (length == 0 || length > maxDigits) {
    return false;
  }
  uint64_t value = 0;
  for (size_t i = 0; i < length; ++i) {
    if (p[i] < '0' || p[i] > '9') {
      return false;
    }
    const uint64_t digit = static_cast<uint64_t>(p[i] - '0');
    if (value > (UINT64_MAX - digit) / 10) {
      return false;  // does not fit 64 bits
    }
    value = value * 10 + digit;
  }
  out = value;
  return true;
}

// Exactly 8 lowercase hex digits.
bool parseHex8(const char* p, size_t length, uint32_t& out) {
  if (length != 8) {
    return false;
  }
  uint32_t value = 0;
  for (size_t i = 0; i < 8; ++i) {
    const char c = p[i];
    uint32_t digit;
    if (c >= '0' && c <= '9') {
      digit = static_cast<uint32_t>(c - '0');
    } else if (c >= 'a' && c <= 'f') {
      digit = static_cast<uint32_t>(c - 'a' + 10);
    } else {
      return false;
    }
    value = (value << 4) | digit;
  }
  out = value;
  return true;
}

}  // namespace

void formatHex8(uint32_t value, char (&out)[9]) {
  for (int i = 7; i >= 0; --i) {
    out[i] = kHexDigits[value & 0x0Fu];
    value >>= 4;
  }
  out[8] = '\0';
}

size_t formatMediaIndexLine(const MediaIndexRecord& r, char (&out)[kMediaIndexLineMax + 1]) {
  out[0] = '\0';
  if (r.id == 0 || r.id > kMediaMaxId) {
    return 0;
  }
  char crc[9];
  char boot[9];
  formatHex8(r.crc32, crc);
  formatHex8(r.bootId, boot);
  const int n = snprintf(out, sizeof(out), "1,%c,%lu,%lu,%s,%lu,%llu,%s\n",
                         r.kind == MediaKind::Photo ? 'p' : 'v', static_cast<unsigned long>(r.id),
                         static_cast<unsigned long>(r.sizeBytes), crc,
                         static_cast<unsigned long>(r.crcOffset),
                         static_cast<unsigned long long>(r.capturedAtMs), boot);
  if (n <= 0 || static_cast<size_t>(n) >= sizeof(out)) {
    out[0] = '\0';
    return 0;
  }
  return static_cast<size_t>(n);
}

bool parseMediaIndexLine(const char* line, size_t length, MediaIndexRecord& out) {
  if (line == nullptr || length == 0 || length > kMediaIndexLineMax) {
    return false;
  }
  // Split into exactly eight comma-separated fields.
  const char* field[8];
  size_t fieldLength[8];
  size_t count = 0;
  size_t start = 0;
  for (size_t i = 0; i <= length; ++i) {
    if (i == length || line[i] == ',') {
      if (count == 8) {
        return false;  // a ninth field
      }
      field[count] = line + start;
      fieldLength[count] = i - start;
      ++count;
      start = i + 1;
    }
  }
  if (count != 8) {
    return false;
  }
  if (fieldLength[0] != 1 || field[0][0] != '1') {
    return false;  // another line-format version (or damage)
  }
  if (fieldLength[1] != 1 || (field[1][0] != 'p' && field[1][0] != 'v')) {
    return false;
  }
  uint64_t id = 0;
  uint64_t size = 0;
  uint64_t offset = 0;
  uint64_t captured = 0;
  if (!parseDecimal(field[2], fieldLength[2], 6, id) || id == 0 || id > kMediaMaxId ||
      !parseDecimal(field[3], fieldLength[3], 10, size) || size > UINT32_MAX ||
      !parseHex8(field[4], fieldLength[4], out.crc32) ||
      !parseDecimal(field[5], fieldLength[5], 10, offset) || offset > size ||
      !parseDecimal(field[6], fieldLength[6], 20, captured) ||
      !parseHex8(field[7], fieldLength[7], out.bootId)) {
    return false;
  }
  out.kind = (field[1][0] == 'p') ? MediaKind::Photo : MediaKind::Video;
  out.id = static_cast<uint32_t>(id);
  out.sizeBytes = static_cast<uint32_t>(size);
  out.crcOffset = static_cast<uint32_t>(offset);
  out.capturedAtMs = captured;
  return true;
}

MediaIndexParser::MediaIndexParser(RecordFunction function, void* context)
    : function_(function),
      context_(context),
      line_(),
      length_(0),
      overlong_(false),
      valid_(0),
      invalid_(0),
      tornTail_(false) {}

void MediaIndexParser::feed(const uint8_t* data, size_t length) {
  for (size_t i = 0; data != nullptr && i < length; ++i) {
    const char c = static_cast<char>(data[i]);
    if (c == '\n') {
      endLine();
      continue;
    }
    if (length_ < kMediaIndexLineMax) {
      line_[length_++] = c;
    } else {
      overlong_ = true;  // keeps reading to the '\n', then rejects the line
    }
  }
}

void MediaIndexParser::endLine() {
  MediaIndexRecord record;
  if (!overlong_ && parseMediaIndexLine(line_, length_, record)) {
    ++valid_;
    if (function_ != nullptr) {
      function_(record, context_);
    }
  } else if (length_ != 0 || overlong_) {
    ++invalid_;  // empty lines are not counted
  }
  length_ = 0;
  overlong_ = false;
}

void MediaIndexParser::finish() {
  tornTail_ = (length_ != 0 || overlong_);
  if (tornTail_) {
    ++invalid_;  // never parsed: it may be cut short in a way that still parses
  }
  length_ = 0;
  overlong_ = false;
}

void MediaHighWater::note(const MediaIndexRecord& record, void* self) {
  MediaHighWater* h = static_cast<MediaHighWater*>(self);
  uint32_t& high = (record.kind == MediaKind::Photo) ? h->photo : h->video;
  if (record.id > high) {
    high = record.id;
  }
}

uint32_t nextMediaId(uint32_t indexHighWater, uint32_t highestFile) {
  uint32_t high = (indexHighWater > highestFile) ? indexHighWater : highestFile;
  if (high > kMediaMaxId) {
    high = kMediaMaxId;
  }
  return high + 1;
}

void formatCardId(uint32_t high, uint32_t low, char (&out)[kCardIdLength + 1]) {
  char a[9];
  char b[9];
  formatHex8(high, a);
  formatHex8(low, b);
  memcpy(out, a, 8);
  memcpy(out + 8, b, 8);
  out[kCardIdLength] = '\0';
}

bool parseCardId(const char* data, size_t length, char (&out)[kCardIdLength + 1]) {
  out[0] = '\0';
  if (data == nullptr || (length != kCardIdLength && length != kCardIdLength + 1)) {
    return false;
  }
  if (length == kCardIdLength + 1 && data[kCardIdLength] != '\n') {
    return false;
  }
  for (size_t i = 0; i < kCardIdLength; ++i) {
    const char c = data[i];
    if (!((c >= '0' && c <= '9') || (c >= 'a' && c <= 'f'))) {
      return false;
    }
  }
  memcpy(out, data, kCardIdLength);
  out[kCardIdLength] = '\0';
  return true;
}

}  // namespace visionx
