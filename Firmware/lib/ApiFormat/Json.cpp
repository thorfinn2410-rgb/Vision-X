// VisionX V1 - Module 20: JSON writer and reader. Pure C++11.
#include "Json.h"

#include <string.h>

namespace visionx {

constexpr uint8_t JsonWriter::kMaxDepth;

// ============================ JsonWriter =====================================

JsonWriter::JsonWriter(char* buffer, size_t capacity)
    : buffer_(buffer),
      capacity_(capacity),
      length_(0),
      overflow_(buffer == nullptr || capacity == 0),
      depth_(0),
      afterKey_(false),
      hasItems_(0) {
  if (!overflow_) {
    buffer_[0] = '\0';
  }
}

void JsonWriter::rawChar(char c) {
  if (overflow_) {
    return;
  }
  if (length_ + 1 >= capacity_) {
    overflow_ = true;
    return;
  }
  buffer_[length_] = c;
  ++length_;
  buffer_[length_] = '\0';
}

void JsonWriter::raw(const char* text) {
  while (*text != '\0') {
    rawChar(*text);
    ++text;
  }
}

void JsonWriter::beforeValue() {
  if (afterKey_) {
    afterKey_ = false;
    return;
  }
  if (depth_ > 0) {
    const uint32_t bit = 1u << (depth_ - 1);
    if (hasItems_ & bit) {
      rawChar(',');
    }
    hasItems_ |= bit;
  }
}

void JsonWriter::beginObject() {
  beforeValue();
  rawChar('{');
  if (depth_ >= kMaxDepth) {
    overflow_ = true;
    return;
  }
  ++depth_;
  hasItems_ &= ~(1u << (depth_ - 1));
}

void JsonWriter::endObject() {
  rawChar('}');
  if (depth_ == 0) {
    overflow_ = true;
    return;
  }
  --depth_;
}

void JsonWriter::beginArray() {
  beforeValue();
  rawChar('[');
  if (depth_ >= kMaxDepth) {
    overflow_ = true;
    return;
  }
  ++depth_;
  hasItems_ &= ~(1u << (depth_ - 1));
}

void JsonWriter::endArray() {
  rawChar(']');
  if (depth_ == 0) {
    overflow_ = true;
    return;
  }
  --depth_;
}

void JsonWriter::key(const char* name) {
  beforeValue();
  writeQuoted(name != nullptr ? name : "");
  rawChar(':');
  afterKey_ = true;
}

void JsonWriter::string(const char* value) {
  if (value == nullptr) {
    null();
    return;
  }
  beforeValue();
  writeQuoted(value);
}

void JsonWriter::writeQuoted(const char* value) {
  rawChar('"');
  static const char kHex[] = "0123456789abcdef";
  for (const char* p = value; *p != '\0'; ++p) {
    const unsigned char c = static_cast<unsigned char>(*p);
    if (c == '"') {
      raw("\\\"");
    } else if (c == '\\') {
      raw("\\\\");
    } else if (c == '\n') {
      raw("\\n");
    } else if (c == '\r') {
      raw("\\r");
    } else if (c == '\t') {
      raw("\\t");
    } else if (c < 0x20 || c == 0x7F) {
      raw("\\u00");
      rawChar(kHex[c >> 4]);
      rawChar(kHex[c & 0x0F]);
    } else {
      rawChar(static_cast<char>(c));
    }
  }
  rawChar('"');
}

void JsonWriter::integer(int64_t value) {
  beforeValue();
  if (value < 0) {
    rawChar('-');
    // Negate in unsigned arithmetic so INT64_MIN is handled.
    const uint64_t magnitude = static_cast<uint64_t>(-(value + 1)) + 1u;
    char digits[21];
    size_t n = 0;
    uint64_t v = magnitude;
    do {
      digits[n++] = static_cast<char>('0' + v % 10);
      v /= 10;
    } while (v != 0);
    while (n > 0) {
      rawChar(digits[--n]);
    }
    return;
  }
  char digits[21];
  size_t n = 0;
  uint64_t v = static_cast<uint64_t>(value);
  do {
    digits[n++] = static_cast<char>('0' + v % 10);
    v /= 10;
  } while (v != 0);
  while (n > 0) {
    rawChar(digits[--n]);
  }
}

void JsonWriter::unsignedInteger(uint64_t value) {
  beforeValue();
  char digits[21];
  size_t n = 0;
  do {
    digits[n++] = static_cast<char>('0' + value % 10);
    value /= 10;
  } while (value != 0);
  while (n > 0) {
    rawChar(digits[--n]);
  }
}

void JsonWriter::boolean(bool value) {
  beforeValue();
  raw(value ? "true" : "false");
}

void JsonWriter::null() {
  beforeValue();
  raw("null");
}

void JsonWriter::fieldString(const char* name, const char* value) {
  key(name);
  string(value);
}

void JsonWriter::fieldInt(const char* name, int64_t value) {
  key(name);
  integer(value);
}

void JsonWriter::fieldUint(const char* name, uint64_t value) {
  key(name);
  unsignedInteger(value);
}

void JsonWriter::fieldBool(const char* name, bool value) {
  key(name);
  boolean(value);
}

void JsonWriter::fieldNull(const char* name) {
  key(name);
  null();
}

bool JsonWriter::ok() const {
  return !overflow_ && depth_ == 0 && !afterKey_;
}

size_t JsonWriter::length() const {
  return length_;
}

const char* JsonWriter::c_str() const {
  return (buffer_ != nullptr && capacity_ != 0) ? buffer_ : "";
}

// ============================ JsonReader =====================================

namespace {

const int kMaxNesting = 16;

struct Cursor {
  const char* p;
  const char* end;
};

void skipSpace(Cursor& c) {
  while (c.p < c.end && (*c.p == ' ' || *c.p == '\t' || *c.p == '\n' || *c.p == '\r')) {
    ++c.p;
  }
}

int hexValue(char h) {
  if (h >= '0' && h <= '9') return h - '0';
  if (h >= 'a' && h <= 'f') return h - 'a' + 10;
  if (h >= 'A' && h <= 'F') return h - 'A' + 10;
  return -1;
}

bool readHex4(Cursor& c, uint32_t& value) {
  if (c.end - c.p < 4) {
    return false;
  }
  value = 0;
  for (int i = 0; i < 4; ++i) {
    const int h = hexValue(c.p[i]);
    if (h < 0) {
      return false;
    }
    value = (value << 4) | static_cast<uint32_t>(h);
  }
  c.p += 4;
  return true;
}

// Appends one byte to out if there is room (keeps room for the terminator).
void putByte(char* out, size_t capacity, size_t& n, bool& truncated, char b) {
  if (out == nullptr || capacity == 0) {
    return;
  }
  if (n + 1 < capacity) {
    out[n++] = b;
  } else {
    truncated = true;
  }
}

void putCodePoint(char* out, size_t capacity, size_t& n, bool& truncated, uint32_t cp) {
  // Keep a multi-byte sequence whole: either all of it fits or none is written.
  char bytes[4];
  size_t len = 0;
  if (cp < 0x80) {
    bytes[len++] = static_cast<char>(cp);
  } else if (cp < 0x800) {
    bytes[len++] = static_cast<char>(0xC0 | (cp >> 6));
    bytes[len++] = static_cast<char>(0x80 | (cp & 0x3F));
  } else if (cp < 0x10000) {
    bytes[len++] = static_cast<char>(0xE0 | (cp >> 12));
    bytes[len++] = static_cast<char>(0x80 | ((cp >> 6) & 0x3F));
    bytes[len++] = static_cast<char>(0x80 | (cp & 0x3F));
  } else {
    bytes[len++] = static_cast<char>(0xF0 | (cp >> 18));
    bytes[len++] = static_cast<char>(0x80 | ((cp >> 12) & 0x3F));
    bytes[len++] = static_cast<char>(0x80 | ((cp >> 6) & 0x3F));
    bytes[len++] = static_cast<char>(0x80 | (cp & 0x3F));
  }
  if (out == nullptr || capacity == 0) {
    return;
  }
  if (n + len + 1 > capacity) {
    truncated = true;
    return;
  }
  for (size_t i = 0; i < len; ++i) {
    out[n++] = bytes[i];
  }
}

// Parses a string starting at '"'. With out == null the value is only skipped.
bool parseString(Cursor& c, char* out, size_t capacity, bool& truncated) {
  size_t n = 0;
  truncated = false;
  if (c.p >= c.end || *c.p != '"') {
    return false;
  }
  ++c.p;
  while (c.p < c.end) {
    const unsigned char ch = static_cast<unsigned char>(*c.p);
    if (ch == '"') {
      ++c.p;
      if (out != nullptr && capacity != 0) {
        out[n] = '\0';
      }
      return true;
    }
    if (ch < 0x20) {
      return false;  // unescaped control character
    }
    if (ch != '\\') {
      putByte(out, capacity, n, truncated, static_cast<char>(ch));
      ++c.p;
      continue;
    }
    ++c.p;
    if (c.p >= c.end) {
      return false;
    }
    const char e = *c.p;
    ++c.p;
    switch (e) {
      case '"': putByte(out, capacity, n, truncated, '"'); break;
      case '\\': putByte(out, capacity, n, truncated, '\\'); break;
      case '/': putByte(out, capacity, n, truncated, '/'); break;
      case 'b': putByte(out, capacity, n, truncated, '\b'); break;
      case 'f': putByte(out, capacity, n, truncated, '\f'); break;
      case 'n': putByte(out, capacity, n, truncated, '\n'); break;
      case 'r': putByte(out, capacity, n, truncated, '\r'); break;
      case 't': putByte(out, capacity, n, truncated, '\t'); break;
      case 'u': {
        uint32_t cp = 0;
        if (!readHex4(c, cp)) {
          return false;
        }
        if (cp >= 0xD800 && cp <= 0xDBFF) {
          // High surrogate: a low surrogate must follow.
          uint32_t low = 0;
          if (c.end - c.p >= 6 && c.p[0] == '\\' && c.p[1] == 'u') {
            Cursor probe = {c.p + 2, c.end};
            if (readHex4(probe, low) && low >= 0xDC00 && low <= 0xDFFF) {
              c.p = probe.p;
              cp = 0x10000 + ((cp - 0xD800) << 10) + (low - 0xDC00);
              putCodePoint(out, capacity, n, truncated, cp);
              break;
            }
          }
          putByte(out, capacity, n, truncated, '?');
        } else if (cp >= 0xDC00 && cp <= 0xDFFF) {
          putByte(out, capacity, n, truncated, '?');  // lone low surrogate
        } else {
          putCodePoint(out, capacity, n, truncated, cp);
        }
        break;
      }
      default:
        return false;
    }
  }
  return false;  // no closing quote
}

bool skipValue(Cursor& c, int nesting);

bool skipNumber(Cursor& c) {
  const char* start = c.p;
  if (c.p < c.end && *c.p == '-') {
    ++c.p;
  }
  bool digits = false;
  while (c.p < c.end && *c.p >= '0' && *c.p <= '9') {
    ++c.p;
    digits = true;
  }
  if (c.p < c.end && *c.p == '.') {
    ++c.p;
    while (c.p < c.end && *c.p >= '0' && *c.p <= '9') {
      ++c.p;
    }
  }
  if (c.p < c.end && (*c.p == 'e' || *c.p == 'E')) {
    ++c.p;
    if (c.p < c.end && (*c.p == '+' || *c.p == '-')) {
      ++c.p;
    }
    while (c.p < c.end && *c.p >= '0' && *c.p <= '9') {
      ++c.p;
    }
  }
  return digits && c.p != start;
}

bool skipLiteral(Cursor& c, const char* word) {
  const size_t n = strlen(word);
  if (static_cast<size_t>(c.end - c.p) < n || memcmp(c.p, word, n) != 0) {
    return false;
  }
  c.p += n;
  return true;
}

bool skipContainer(Cursor& c, char open, char close, int nesting) {
  if (nesting >= kMaxNesting) {
    return false;
  }
  ++c.p;  // open
  skipSpace(c);
  if (c.p < c.end && *c.p == close) {
    ++c.p;
    return true;
  }
  for (;;) {
    if (open == '{') {
      bool t = false;
      skipSpace(c);
      if (!parseString(c, nullptr, 0, t)) {
        return false;
      }
      skipSpace(c);
      if (c.p >= c.end || *c.p != ':') {
        return false;
      }
      ++c.p;
    }
    skipSpace(c);
    if (!skipValue(c, nesting + 1)) {
      return false;
    }
    skipSpace(c);
    if (c.p >= c.end) {
      return false;
    }
    if (*c.p == ',') {
      ++c.p;
      continue;
    }
    if (*c.p == close) {
      ++c.p;
      return true;
    }
    return false;
  }
}

bool skipValue(Cursor& c, int nesting) {
  skipSpace(c);
  if (c.p >= c.end) {
    return false;
  }
  bool t = false;
  switch (*c.p) {
    case '"': return parseString(c, nullptr, 0, t);
    case '{': return skipContainer(c, '{', '}', nesting);
    case '[': return skipContainer(c, '[', ']', nesting);
    case 't': return skipLiteral(c, "true");
    case 'f': return skipLiteral(c, "false");
    case 'n': return skipLiteral(c, "null");
    default: return skipNumber(c);
  }
}

// Positions `c` at the value of `key` in the top-level object.
bool findMember(const char* json, size_t length, const char* key, Cursor& c) {
  if (json == nullptr || key == nullptr) {
    return false;
  }
  c.p = json;
  c.end = json + length;
  skipSpace(c);
  if (c.p >= c.end || *c.p != '{') {
    return false;
  }
  ++c.p;
  skipSpace(c);
  if (c.p < c.end && *c.p == '}') {
    return false;
  }
  for (;;) {
    char name[48];
    bool truncated = false;
    skipSpace(c);
    if (!parseString(c, name, sizeof(name), truncated)) {
      return false;
    }
    skipSpace(c);
    if (c.p >= c.end || *c.p != ':') {
      return false;
    }
    ++c.p;
    skipSpace(c);
    if (!truncated && strcmp(name, key) == 0) {
      return c.p < c.end;
    }
    if (!skipValue(c, 1)) {
      return false;
    }
    skipSpace(c);
    if (c.p >= c.end) {
      return false;
    }
    if (*c.p == ',') {
      ++c.p;
      continue;
    }
    return false;  // '}' (key not found) or malformed
  }
}

}  // namespace

bool JsonReader::getString(const char* json, size_t length, const char* key, char* out,
                           size_t capacity, bool* truncated) {
  Cursor c;
  if (!findMember(json, length, key, c) || *c.p != '"') {
    return false;
  }
  bool t = false;
  if (!parseString(c, out, capacity, t)) {
    if (out != nullptr && capacity != 0) {
      out[0] = '\0';
    }
    return false;
  }
  if (truncated != nullptr) {
    *truncated = t;
  }
  return true;
}

bool JsonReader::getInt(const char* json, size_t length, const char* key, int64_t& out) {
  Cursor c;
  if (!findMember(json, length, key, c)) {
    return false;
  }
  bool negative = false;
  if (*c.p == '-') {
    negative = true;
    ++c.p;
  }
  if (c.p >= c.end || *c.p < '0' || *c.p > '9') {
    return false;
  }
  uint64_t value = 0;
  const uint64_t limit = negative ? 9223372036854775808ull : 9223372036854775807ull;
  while (c.p < c.end && *c.p >= '0' && *c.p <= '9') {
    const uint64_t digit = static_cast<uint64_t>(*c.p - '0');
    if (value > (limit - digit) / 10) {
      return false;  // out of range
    }
    value = value * 10 + digit;
    ++c.p;
  }
  if (c.p < c.end && (*c.p == '.' || *c.p == 'e' || *c.p == 'E')) {
    return false;  // not an integer
  }
  if (negative) {
    out = (value == 9223372036854775808ull) ? INT64_MIN : -static_cast<int64_t>(value);
  } else {
    out = static_cast<int64_t>(value);
  }
  return true;
}

bool JsonReader::getBool(const char* json, size_t length, const char* key, bool& out) {
  Cursor c;
  if (!findMember(json, length, key, c)) {
    return false;
  }
  if (skipLiteral(c, "true")) {
    out = true;
    return true;
  }
  if (skipLiteral(c, "false")) {
    out = false;
    return true;
  }
  return false;
}

}  // namespace visionx
