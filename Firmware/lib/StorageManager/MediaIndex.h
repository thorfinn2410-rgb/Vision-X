#pragma once
// VisionX V1 - media metadata on the card (pure C++11, host-tested).
//
// /sd/VISIONX/VXMETA/ holds what the API reports about each original but the
// file itself cannot: its CRC-32, its capture time and the boot that made it.
// StorageManager reads and writes the files; this header only formats,
// parses and decides.
//
//   CARD.ID    16 lowercase hex digits (+ "\n"): the card's identity, made
//              once from esp_random() and never rewritten.
//   MEDIA.IDX  append-only text, one line per completed file, written after
//              the file's verified rename:
//              1,<p|v>,<id>,<sizeBytes>,<crc32 hex8>,<crcOffset>,<capturedAtEpochMs or 0>,<bootId hex8>\n
//              The leading 1 is the line-format version. A line that does
//              not parse (a torn last line after a power loss, or any damage)
//              is ignored; so are lines of other versions.
//
// Media IDs are never reused on a card: the next ID of a kind is one above
// both the highest ID the index has recorded and the highest existing file
// (nextMediaId()). If MEDIA.IDX itself is deleted, only the files count.

#include <stddef.h>
#include <stdint.h>

namespace visionx {

enum class MediaKind : uint8_t { Photo, Video };

struct MediaIndexRecord {
  MediaKind kind;
  uint32_t id;            // 1..kMediaMaxId
  uint32_t sizeBytes;     // the file's size when it was recorded
  uint32_t crc32;         // over bytes [crcOffset, sizeBytes)
  uint32_t crcOffset;     // 0 for photos; the AVI header size for videos
  uint64_t capturedAtMs;  // Unix epoch ms; 0 = the clock was not valid
  uint32_t bootId;
};

constexpr uint32_t kMediaMaxId = 999999;
// The longest valid line is 72 bytes with its '\n' (20-digit time); longer
// lines are invalid.
constexpr size_t kMediaIndexLineMax = 80;

// Writes the record's line, '\n' included, NUL-terminated. Returns its length,
// or 0 if the record cannot be written (id outside 1..kMediaMaxId).
size_t formatMediaIndexLine(const MediaIndexRecord& record, char (&out)[kMediaIndexLineMax + 1]);

// Parses one line without its '\n'. Strict: version 1, kind p or v, decimal
// fields without sign, exactly 8 lowercase hex digits for crc32 and bootId,
// exactly eight fields, nothing else. False leaves `out` unspecified.
bool parseMediaIndexLine(const char* line, size_t length, MediaIndexRecord& out);

// Splits MEDIA.IDX, fed in pieces of any size, into lines and hands every
// valid record to the callback, in file order.
class MediaIndexParser {
 public:
  typedef void (*RecordFunction)(const MediaIndexRecord& record, void* context);

  MediaIndexParser(RecordFunction function, void* context);
  void feed(const uint8_t* data, size_t length);
  // End of the file. A last line without '\n' was torn by a power loss
  // during an append: it is ignored, and tornTail() is true so the next
  // append can start on a fresh line.
  void finish();

  uint32_t validLines() const { return valid_; }
  uint32_t invalidLines() const { return invalid_; }
  bool tornTail() const { return tornTail_; }

 private:
  void endLine();

  RecordFunction function_;
  void* context_;
  char line_[kMediaIndexLineMax + 1];
  size_t length_;
  bool overlong_;
  uint32_t valid_;
  uint32_t invalid_;
  bool tornTail_;
};

// Highest IDs recorded per kind (a MediaIndexParser callback target).
struct MediaHighWater {
  uint32_t photo;
  uint32_t video;
  static void note(const MediaIndexRecord& record, void* self);
};

// The next free ID of a kind: max(indexHighWater, highestFile) + 1.
// kMediaMaxId + 1 means the numbers are used up.
uint32_t nextMediaId(uint32_t indexHighWater, uint32_t highestFile);

// ---- CARD.ID ----
constexpr size_t kCardIdLength = 16;
// 16 lowercase hex digits of high:low.
void formatCardId(uint32_t high, uint32_t low, char (&out)[kCardIdLength + 1]);
// The content of CARD.ID: exactly 16 lowercase hex digits, optionally
// followed by one "\n". Anything else is invalid (out = "").
bool parseCardId(const char* data, size_t length, char (&out)[kCardIdLength + 1]);

// 8 lowercase hex digits (crc32, bootId).
void formatHex8(uint32_t value, char (&out)[9]);

}  // namespace visionx
