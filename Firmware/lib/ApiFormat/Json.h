#pragma once
// VisionX V1 - Module 20: minimal JSON writer and reader for the HTTP API.
//
// JsonWriter writes into a caller buffer, escapes strings, and records
// overflow instead of writing past the end (ok() is false afterwards; the
// buffer then holds a terminated but incomplete document that must not be
// sent). JsonReader looks up members of one top-level JSON object, which is
// all the small POST bodies need. No heap, no floating point, no exceptions.
// Pure C++11.

#include <stddef.h>
#include <stdint.h>

namespace visionx {

class JsonWriter {
 public:
  static constexpr uint8_t kMaxDepth = 16;

  JsonWriter(char* buffer, size_t capacity);

  void beginObject();
  void endObject();
  void beginArray();
  void endArray();
  void key(const char* name);  // inside an object, before each value

  void string(const char* value);  // null writes JSON null
  void integer(int64_t value);
  void unsignedInteger(uint64_t value);
  void boolean(bool value);
  void null();

  // key + value
  void fieldString(const char* name, const char* value);
  void fieldInt(const char* name, int64_t value);
  void fieldUint(const char* name, uint64_t value);
  void fieldBool(const char* name, bool value);
  void fieldNull(const char* name);

  bool ok() const;  // no overflow and every object/array closed
  size_t length() const;
  const char* c_str() const;

 private:
  void beforeValue();
  void writeQuoted(const char* value);
  void raw(const char* text);
  void rawChar(char c);

  char* buffer_;
  size_t capacity_;
  size_t length_;
  bool overflow_;
  uint8_t depth_;
  bool afterKey_;
  uint32_t hasItems_;  // bit d: the container at depth d already has an item
};

// Looks up `key` among the members of the top-level object in json[0..length).
// Every function returns false if the text is not a well-formed object (up to
// the member found), the key is missing, or the value has another type.
class JsonReader {
 public:
  // Decodes the string value into out (always terminated when capacity > 0);
  // \uXXXX escapes become UTF-8, an invalid surrogate becomes '?'.
  // *truncated (if not null) is set when the value did not fit.
  static bool getString(const char* json, size_t length, const char* key, char* out,
                        size_t capacity, bool* truncated);
  // An integer without fraction or exponent, within int64_t.
  static bool getInt(const char* json, size_t length, const char* key, int64_t& out);
  static bool getBool(const char* json, size_t length, const char* key, bool& out);
};

}  // namespace visionx
