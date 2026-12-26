// Protocol v2 host tests: CRC-32, the on-card media index (MEDIA.IDX), the
// media id high-water rule, CARD.ID, wall-clock validity and HTTP Range
// parsing. All pure C++11: the same code runs on the device.
#include <string.h>
#include <unity.h>

#include "Crc32.h"
#include "HttpRange.h"
#include "MediaIndex.h"
#include "WallClock.h"

using namespace visionx;

void setUp() {}
void tearDown() {}

namespace {

const uint8_t* bytes(const char* s) { return reinterpret_cast<const uint8_t*>(s); }

MediaIndexRecord record(MediaKind kind, uint32_t id, uint32_t size, uint32_t crc, uint32_t offset,
                        uint64_t capturedAtMs, uint32_t bootId) {
  MediaIndexRecord r;
  r.kind = kind;
  r.id = id;
  r.sizeBytes = size;
  r.crc32 = crc;
  r.crcOffset = offset;
  r.capturedAtMs = capturedAtMs;
  r.bootId = bootId;
  return r;
}

bool parses(const char* line) {
  MediaIndexRecord r;
  return parseMediaIndexLine(line, strlen(line), r);
}

struct Collected {
  MediaIndexRecord records[8];
  size_t count;
};

void collect(const MediaIndexRecord& r, void* context) {
  Collected* c = static_cast<Collected*>(context);
  if (c->count < 8) c->records[c->count++] = r;
}

ByteRangeRequest range(const char* header) { return parseRangeHeader(header, strlen(header)); }

ByteRangeResult resolve(const char* header, uint32_t total, uint32_t& first, uint32_t& last) {
  return resolveByteRange(range(header), total, first, last);
}

}  // namespace

// ---- CRC-32 (IEEE 802.3 / zlib) ---------------------------------------------

void test_crc32_reference_vectors() {
  TEST_ASSERT_EQUAL_HEX32(0xCBF43926u, crc32Of(bytes("123456789"), 9));  // = Node zlib.crc32
  TEST_ASSERT_EQUAL_HEX32(0x00000000u, crc32Of(bytes(""), 0));
  TEST_ASSERT_EQUAL_HEX32(0xE8B7BE43u, crc32Of(bytes("a"), 1));
  TEST_ASSERT_EQUAL_HEX32(0x414FA339u,
                          crc32Of(bytes("The quick brown fox jumps over the lazy dog"), 43));
  const uint8_t zeros[32] = {0};
  TEST_ASSERT_EQUAL_HEX32(0x190A55ADu, crc32Of(zeros, sizeof(zeros)));
  uint8_t ff[4] = {0xFF, 0xFF, 0xFF, 0xFF};
  TEST_ASSERT_EQUAL_HEX32(0xFFFFFFFFu, crc32Of(ff, sizeof(ff)));
}

void test_crc32_incremental_equals_one_pass() {
  uint8_t data[1500];
  for (size_t i = 0; i < sizeof(data); ++i) {
    data[i] = static_cast<uint8_t>((i * 131u + 7u) ^ (i >> 3));
  }
  const uint32_t whole = crc32Of(data, sizeof(data));
  // Any split, including empty pieces, gives the same value (the AVI writer
  // updates it per frame chunk, pad byte and index batch).
  const size_t splits[] = {0, 1, 2, 7, 224, 225, 1024, 1499, 1500};
  for (size_t s = 0; s < sizeof(splits) / sizeof(splits[0]); ++s) {
    uint32_t state = crc32Begin();
    state = crc32Update(state, data, splits[s]);
    state = crc32Update(state, data + splits[s], 0);
    state = crc32Update(state, data + splits[s], sizeof(data) - splits[s]);
    TEST_ASSERT_EQUAL_HEX32(whole, crc32End(state));
  }
  uint32_t state = crc32Begin();
  for (size_t i = 0; i < sizeof(data); ++i) {
    state = crc32Update(state, data + i, 1);
  }
  TEST_ASSERT_EQUAL_HEX32(whole, crc32End(state));
  TEST_ASSERT_EQUAL_HEX32(crc32Of(nullptr, 0), crc32End(crc32Begin()));
}

// ---- MEDIA.IDX lines ----------------------------------------------------------

void test_index_line_format() {
  char line[kMediaIndexLineMax + 1];
  size_t n = formatMediaIndexLine(
      record(MediaKind::Photo, 42, 48211, 0xCBF43926u, 0, 1767225600123ull, 0x00C0FFEEu), line);
  TEST_ASSERT_EQUAL_STRING("1,p,42,48211,cbf43926,0,1767225600123,00c0ffee\n", line);
  TEST_ASSERT_EQUAL_size_t(strlen(line), n);
  n = formatMediaIndexLine(record(MediaKind::Video, 7, 9000, 0x0000000Au, 224, 0, 1), line);
  TEST_ASSERT_EQUAL_STRING("1,v,7,9000,0000000a,224,0,00000001\n", line);
  TEST_ASSERT_EQUAL_size_t(strlen(line), n);
  // The longest line fits the 80-byte limit.
  n = formatMediaIndexLine(record(MediaKind::Video, kMediaMaxId, 0xFFFFFFFFu, 0xFFFFFFFFu,
                                  0xFFFFFFFFu, 18446744073709551615ull, 0xFFFFFFFFu),
                           line);
  TEST_ASSERT_TRUE(n > 0 && n <= kMediaIndexLineMax);
  TEST_ASSERT_EQUAL_STRING(
      "1,v,999999,4294967295,ffffffff,4294967295,18446744073709551615,ffffffff\n", line);
}

void test_index_line_parse_round_trip_and_strictness() {
  const MediaIndexRecord in =
      record(MediaKind::Video, 31, 123456, 0xDEADBEEFu, 224, 1767225600000ull, 0x12345678u);
  char line[kMediaIndexLineMax + 1];
  const size_t n = formatMediaIndexLine(in, line);
  MediaIndexRecord out;
  memset(&out, 0, sizeof(out));
  TEST_ASSERT_TRUE(parseMediaIndexLine(line, n - 1, out));  // without the '\n'
  TEST_ASSERT_TRUE(out.kind == MediaKind::Video);
  TEST_ASSERT_EQUAL_UINT32(31, out.id);
  TEST_ASSERT_EQUAL_UINT32(123456, out.sizeBytes);
  TEST_ASSERT_EQUAL_HEX32(0xDEADBEEFu, out.crc32);
  TEST_ASSERT_EQUAL_UINT32(224, out.crcOffset);
  TEST_ASSERT_EQUAL_UINT64(1767225600000ull, out.capturedAtMs);
  TEST_ASSERT_EQUAL_HEX32(0x12345678u, out.bootId);

  TEST_ASSERT_TRUE(parses("1,p,1,10,00000000,0,0,00000000"));
  const char* bad[] = {
      "",                                         // empty
      "2,p,1,10,00000000,0,0,00000000",           // unknown version
      "1,x,1,10,00000000,0,0,00000000",           // unknown kind
      "1,p,0,10,00000000,0,0,00000000",           // id 0
      "1,p,1000000,10,00000000,0,0,00000000",     // id above 999999
      "1,p,0000001,10,00000000,0,0,00000000",     // more than 6 id digits
      "1,p,1,4294967296,00000000,0,0,00000000",   // size above 32 bits
      "1,p,1,10,0000000,0,0,00000000",            // 7 hex digits
      "1,p,1,10,DEADBEEF,0,0,00000000",           // upper-case hex
      "1,p,1,10,0000000g,0,0,00000000",           // not hex
      "1,p,1,10,00000000,11,0,00000000",          // crcOffset beyond the size
      "1,p,1,10,00000000,0,0,00000000,extra",     // 9 fields
      "1,p,1,10,00000000,0,0",                    // 7 fields
      "1,p,1,10,00000000,0,0,0000000",            // torn bootId
      "1,p,1,10,00000000,0,,00000000",            // empty field
      "1,p,1,10,00000000,0,123456789012345678901,00000000",  // 21-digit time
      "1,p,-1,10,00000000,0,0,00000000",          // sign
      " 1,p,1,10,00000000,0,0,00000000",          // leading space
      "1,p,1,10,00000000,0,0,00000000\r",         // CR
  };
  for (size_t i = 0; i < sizeof(bad) / sizeof(bad[0]); ++i) {
    TEST_ASSERT_FALSE_MESSAGE(parses(bad[i]), bad[i]);
  }
}

void test_index_parser_skips_invalid_lines_and_a_torn_tail() {
  const char log[] =
      "1,p,1,100,00000001,0,0,00000001\n"
      "garbage line\n"
      "\n"
      "1,v,1,900,00000002,224,1767225600000,00000001\n"
      "1,p,2,200,00000003,0,0,00000002\n"
      "1,p,3,300,0000";  // power cut in the middle of an append
  Collected c;
  memset(&c, 0, sizeof(c));
  MediaIndexParser parser(collect, &c);
  // Fed in awkward pieces, as from 256-byte card reads.
  const size_t total = sizeof(log) - 1;
  for (size_t at = 0; at < total; at += 5) {
    parser.feed(bytes(log) + at, (total - at) < 5 ? (total - at) : 5);
  }
  parser.finish();
  TEST_ASSERT_EQUAL_UINT32(3, parser.validLines());
  TEST_ASSERT_EQUAL_UINT32(2, parser.invalidLines());  // "garbage line" + the torn tail
  TEST_ASSERT_TRUE(parser.tornTail());
  TEST_ASSERT_EQUAL_size_t(3, c.count);
  TEST_ASSERT_EQUAL_UINT32(1, c.records[0].id);
  TEST_ASSERT_TRUE(c.records[1].kind == MediaKind::Video);
  TEST_ASSERT_EQUAL_UINT32(2, c.records[2].id);

  // A torn tail that would still parse ("...,0000000" -> cut later) is never used.
  Collected d;
  memset(&d, 0, sizeof(d));
  MediaIndexParser p2(collect, &d);
  const char cut[] = "1,p,9,10,00000000,0,17672256";
  p2.feed(bytes(cut), sizeof(cut) - 1);
  p2.finish();
  TEST_ASSERT_EQUAL_UINT32(0, p2.validLines());
  TEST_ASSERT_TRUE(p2.tornTail());
  TEST_ASSERT_EQUAL_size_t(0, d.count);

  // An overlong line (no '\n' for > 80 bytes) is rejected, the next one kept.
  Collected e;
  memset(&e, 0, sizeof(e));
  MediaIndexParser p3(collect, &e);
  char longLine[200];
  memset(longLine, '1', sizeof(longLine));
  p3.feed(bytes(longLine), sizeof(longLine));
  const char next[] = "\n1,p,4,10,00000000,0,0,00000000\n";
  p3.feed(bytes(next), sizeof(next) - 1);
  p3.finish();
  TEST_ASSERT_EQUAL_UINT32(1, p3.validLines());
  TEST_ASSERT_EQUAL_UINT32(1, p3.invalidLines());
  TEST_ASSERT_FALSE(p3.tornTail());
  TEST_ASSERT_EQUAL_UINT32(4, e.records[0].id);
}

// ---- ids: never reused on a card ----------------------------------------------

void test_next_id_uses_the_index_high_water() {
  MediaHighWater high = {0, 0};
  MediaIndexParser parser(MediaHighWater::note, &high);
  const char log[] =
      "1,p,5,100,00000001,0,0,00000001\n"
      "1,p,9,100,00000001,0,0,00000001\n"
      "1,v,3,900,00000002,224,0,00000001\n"
      "1,p,7,100,00000001,0,0,00000001\n";
  parser.feed(bytes(log), sizeof(log) - 1);
  parser.finish();
  TEST_ASSERT_EQUAL_UINT32(9, high.photo);
  TEST_ASSERT_EQUAL_UINT32(3, high.video);

  // IMG_000009.jpg (the newest) was deleted, the device rebooted: the highest
  // file is now 7, but 9 is never handed out again.
  TEST_ASSERT_EQUAL_UINT32(10, nextMediaId(high.photo, 7));
  // Files newer than the index (older firmware, or a failed append) also count.
  TEST_ASSERT_EQUAL_UINT32(13, nextMediaId(high.photo, 12));
  TEST_ASSERT_EQUAL_UINT32(4, nextMediaId(high.video, 0));
  // An empty card / no index.
  TEST_ASSERT_EQUAL_UINT32(1, nextMediaId(0, 0));
  // The last id: one more means "exhausted" (StorageManager refuses to save).
  TEST_ASSERT_EQUAL_UINT32(kMediaMaxId + 1, nextMediaId(kMediaMaxId, 3));
  TEST_ASSERT_EQUAL_UINT32(kMediaMaxId + 1, nextMediaId(4000000000u, 0));
}

// ---- CARD.ID ------------------------------------------------------------------

void test_card_id_format_and_parse() {
  char id[kCardIdLength + 1];
  formatCardId(0x0123ABCDu, 0x00000F0Fu, id);
  TEST_ASSERT_EQUAL_STRING("0123abcd00000f0f", id);
  char out[kCardIdLength + 1];
  TEST_ASSERT_TRUE(parseCardId("0123abcd00000f0f", 16, out));
  TEST_ASSERT_EQUAL_STRING("0123abcd00000f0f", out);
  TEST_ASSERT_TRUE(parseCardId("0123abcd00000f0f\n", 17, out));
  TEST_ASSERT_EQUAL_STRING("0123abcd00000f0f", out);
  TEST_ASSERT_FALSE(parseCardId("0123abcd00000f0", 15, out));
  TEST_ASSERT_EQUAL_STRING("", out);
  TEST_ASSERT_FALSE(parseCardId("0123abcd00000f0f0", 17, out));
  TEST_ASSERT_FALSE(parseCardId("0123ABCD00000F0F", 16, out));
  TEST_ASSERT_FALSE(parseCardId("0123abcd00000f0f\r\n", 18, out));
  TEST_ASSERT_FALSE(parseCardId(nullptr, 16, out));
  char hex[9];
  formatHex8(0xA, hex);
  TEST_ASSERT_EQUAL_STRING("0000000a", hex);
}

// ---- wall clock -----------------------------------------------------------------

void test_wall_clock_validity() {
  TEST_ASSERT_FALSE(epochSecondsValid(0));
  TEST_ASSERT_FALSE(epochSecondsValid(1704067199));  // 2023-12-31T23:59:59Z
  TEST_ASSERT_TRUE(epochSecondsValid(1704067200));   // 2024-01-01T00:00:00Z
  TEST_ASSERT_EQUAL_UINT64(0, validEpochMs(86400, 0));  // just after boot without SNTP
  TEST_ASSERT_EQUAL_UINT64(0, validEpochMs(1704067199, 999999));
  TEST_ASSERT_EQUAL_UINT64(1704067200000ull, validEpochMs(1704067200, 0));
  TEST_ASSERT_EQUAL_UINT64(1767225600123ull, validEpochMs(1767225600, 123999));
  TEST_ASSERT_EQUAL_UINT64(0, validEpochMs(1767225600, -1));
}

// ---- HTTP Range -----------------------------------------------------------------

void test_range_parse() {
  ByteRangeRequest r = range("bytes=0-");
  TEST_ASSERT_TRUE(r.present);
  TEST_ASSERT_EQUAL_UINT64(0, r.first);
  TEST_ASSERT_FALSE(r.hasLast);
  r = range("bytes=100-199");
  TEST_ASSERT_TRUE(r.present);
  TEST_ASSERT_EQUAL_UINT64(100, r.first);
  TEST_ASSERT_TRUE(r.hasLast);
  TEST_ASSERT_EQUAL_UINT64(199, r.last);
  TEST_ASSERT_TRUE(range("Bytes=5-").present);     // the unit is case-insensitive
  TEST_ASSERT_TRUE(range("  bytes=5-6 \t").present);  // surrounding whitespace
  TEST_ASSERT_TRUE(range("bytes=999999999999999999-").present);  // 18 digits

  const char* ignored[] = {
      "",
      "bytes",
      "bytes=",
      "bytes=-",
      "bytes=-500",       // suffix range: not supported, full file
      "bytes=0-1,5-6",    // multi-range
      "bytes=0-,5-",
      "bytes= 0-1",       // space inside
      "bytes=0 -1",
      "bytes=a-1",
      "bytes=1-b",
      "bytes=1-2-3",
      "bytes=+1-2",
      "items=0-1",
      "bytes 0-1",
      "bytes=1000000000000000000-",  // 19 digits
      "bytes=0-1000000000000000000",
  };
  for (size_t i = 0; i < sizeof(ignored) / sizeof(ignored[0]); ++i) {
    TEST_ASSERT_FALSE_MESSAGE(range(ignored[i]).present, ignored[i]);
  }
  TEST_ASSERT_FALSE(parseRangeHeader(nullptr, 10).present);
  // Only `length` bytes are read.
  TEST_ASSERT_EQUAL_UINT64(1, parseRangeHeader("bytes=1-2", 8).first);
  TEST_ASSERT_FALSE(parseRangeHeader("bytes=1-2", 8).hasLast);
}

void test_range_resolve() {
  uint32_t first = 1;
  uint32_t last = 1;
  TEST_ASSERT_TRUE(resolve("", 1000, first, last) == ByteRangeResult::Full);
  TEST_ASSERT_TRUE(resolve("bytes=-5", 1000, first, last) == ByteRangeResult::Full);
  TEST_ASSERT_TRUE(resolve("bytes=0-", 1000, first, last) == ByteRangeResult::Partial);
  TEST_ASSERT_EQUAL_UINT32(0, first);
  TEST_ASSERT_EQUAL_UINT32(999, last);
  TEST_ASSERT_TRUE(resolve("bytes=10-19", 1000, first, last) == ByteRangeResult::Partial);
  TEST_ASSERT_EQUAL_UINT32(10, first);
  TEST_ASSERT_EQUAL_UINT32(19, last);
  TEST_ASSERT_TRUE(resolve("bytes=999-", 1000, first, last) == ByteRangeResult::Partial);
  TEST_ASSERT_EQUAL_UINT32(999, first);
  TEST_ASSERT_EQUAL_UINT32(999, last);
  TEST_ASSERT_TRUE(resolve("bytes=5-5", 1000, first, last) == ByteRangeResult::Partial);
  TEST_ASSERT_EQUAL_UINT32(5, last);
  // M past the end is clamped to the last byte.
  TEST_ASSERT_TRUE(resolve("bytes=990-5000", 1000, first, last) == ByteRangeResult::Partial);
  TEST_ASSERT_EQUAL_UINT32(990, first);
  TEST_ASSERT_EQUAL_UINT32(999, last);
  TEST_ASSERT_TRUE(resolve("bytes=0-99999999999", 1000, first, last) == ByteRangeResult::Partial);
  TEST_ASSERT_EQUAL_UINT32(999, last);
  // Unsatisfiable: N >= total, or N > M.
  TEST_ASSERT_TRUE(resolve("bytes=1000-", 1000, first, last) == ByteRangeResult::Unsatisfiable);
  TEST_ASSERT_TRUE(resolve("bytes=5000-6000", 1000, first, last) ==
                   ByteRangeResult::Unsatisfiable);
  TEST_ASSERT_TRUE(resolve("bytes=20-10", 1000, first, last) == ByteRangeResult::Unsatisfiable);
  TEST_ASSERT_TRUE(resolve("bytes=99999999999-", 1000, first, last) ==
                   ByteRangeResult::Unsatisfiable);
  TEST_ASSERT_TRUE(resolve("bytes=0-", 0, first, last) == ByteRangeResult::Unsatisfiable);
  TEST_ASSERT_EQUAL_UINT32(0, first);
  TEST_ASSERT_EQUAL_UINT32(0, last);
}

int main(int, char**) {
  UNITY_BEGIN();
  RUN_TEST(test_crc32_reference_vectors);
  RUN_TEST(test_crc32_incremental_equals_one_pass);
  RUN_TEST(test_index_line_format);
  RUN_TEST(test_index_line_parse_round_trip_and_strictness);
  RUN_TEST(test_index_parser_skips_invalid_lines_and_a_torn_tail);
  RUN_TEST(test_next_id_uses_the_index_high_water);
  RUN_TEST(test_card_id_format_and_parse);
  RUN_TEST(test_wall_clock_validity);
  RUN_TEST(test_range_parse);
  RUN_TEST(test_range_resolve);
  return UNITY_END();
}
