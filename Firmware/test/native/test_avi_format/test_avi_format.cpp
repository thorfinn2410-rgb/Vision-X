// Module 24 host tests: AVI header layout, chunk/index bytes, and a full
// in-memory file walked the way a player reads it.
#include <string.h>
#include <unity.h>

#include <vector>

#include "AviFormat.h"
#include "Crc32.h"

using namespace visionx;

void setUp() {}
void tearDown() {}

namespace {

uint32_t rd32(const uint8_t* p) {
  return static_cast<uint32_t>(p[0]) | (static_cast<uint32_t>(p[1]) << 8) |
         (static_cast<uint32_t>(p[2]) << 16) | (static_cast<uint32_t>(p[3]) << 24);
}

// Builds a complete file the way StorageManager writes it.
std::vector<uint8_t> buildFile(const std::vector<std::vector<uint8_t>>& frames, uint32_t usPerFrame) {
  std::vector<uint8_t> f(kAviHeaderSize, 0);
  AviInfo info = {320, 240, 0, 0, 0, 0};
  std::vector<std::pair<uint32_t, uint32_t>> index;
  for (const auto& jpeg : frames) {
    uint8_t h[kAviChunkHeaderSize];
    aviWriteChunkHeader(static_cast<uint32_t>(jpeg.size()), h);
    index.push_back({static_cast<uint32_t>(f.size() - kAviMoviFourccOffset),
                     static_cast<uint32_t>(jpeg.size())});
    f.insert(f.end(), h, h + sizeof(h));
    f.insert(f.end(), jpeg.begin(), jpeg.end());
    if (jpeg.size() & 1) f.push_back(0);
    info.moviBytes += aviChunkSpan(static_cast<uint32_t>(jpeg.size()));
    if (jpeg.size() > info.maxFrameBytes) info.maxFrameBytes = static_cast<uint32_t>(jpeg.size());
  }
  info.frames = static_cast<uint32_t>(frames.size());
  info.microsPerFrame = usPerFrame;
  uint8_t ih[kAviChunkHeaderSize];
  aviWriteIndexHeader(info.frames, ih);
  f.insert(f.end(), ih, ih + sizeof(ih));
  for (const auto& e : index) {
    uint8_t entry[kAviIndexEntrySize];
    aviWriteIndexEntry(e.first, e.second, entry);
    f.insert(f.end(), entry, entry + sizeof(entry));
  }
  uint8_t header[kAviHeaderSize];
  aviWriteHeader(info, header);
  memcpy(f.data(), header, sizeof(header));
  return f;
}

}  // namespace

void test_header_layout() {
  AviInfo info = {320, 240, 0, 0, 0, 0};
  uint8_t h[kAviHeaderSize];
  aviWriteHeader(info, h);
  TEST_ASSERT_EQUAL_MEMORY("RIFF", h, 4);
  TEST_ASSERT_EQUAL_MEMORY("AVI LIST", h + 8, 8);
  TEST_ASSERT_EQUAL_UINT32(192, rd32(h + 16));  // hdrl list size
  TEST_ASSERT_EQUAL_MEMORY("hdrlavih", h + 20, 8);
  TEST_ASSERT_EQUAL_UINT32(56, rd32(h + 28));
  TEST_ASSERT_EQUAL_MEMORY("LIST", h + 88, 4);
  TEST_ASSERT_EQUAL_UINT32(116, rd32(h + 92));  // strl: 4 + (8+56) + (8+40)
  TEST_ASSERT_EQUAL_MEMORY("strlstrh", h + 96, 8);
  TEST_ASSERT_EQUAL_MEMORY("vidsMJPG", h + 108, 8);
  TEST_ASSERT_EQUAL_MEMORY("strf", h + 164, 4);
  TEST_ASSERT_EQUAL_MEMORY("MJPG", h + 188, 4);
  TEST_ASSERT_EQUAL_MEMORY("LIST", h + 212, 4);
  TEST_ASSERT_EQUAL_UINT32(4, rd32(h + 216));
  TEST_ASSERT_EQUAL_MEMORY("movi", h + 220, 4);
  // The hdrl list ends exactly where the movi list starts.
  TEST_ASSERT_EQUAL_UINT32(212, 20 + rd32(h + 16));
  // The strl list (from byte 96) also ends there.
  TEST_ASSERT_EQUAL_UINT32(212, 96 + rd32(h + 92));
}

void test_chunks_index_and_sizes() {
  uint8_t c[kAviChunkHeaderSize];
  aviWriteChunkHeader(1001, c);
  TEST_ASSERT_EQUAL_MEMORY("00dc", c, 4);
  TEST_ASSERT_EQUAL_UINT32(1001, rd32(c + 4));
  TEST_ASSERT_EQUAL_UINT32(8 + 1001 + 1, aviChunkSpan(1001));
  TEST_ASSERT_EQUAL_UINT32(8 + 1000, aviChunkSpan(1000));
  uint8_t e[kAviIndexEntrySize];
  aviWriteIndexEntry(4, 1001, e);
  TEST_ASSERT_EQUAL_MEMORY("00dc", e, 4);
  TEST_ASSERT_EQUAL_UINT32(0x10, rd32(e + 4));  // keyframe
  TEST_ASSERT_EQUAL_UINT32(4, rd32(e + 8));
  TEST_ASSERT_EQUAL_UINT32(1001, rd32(e + 12));
}

void test_full_file_walks_like_a_player() {
  std::vector<std::vector<uint8_t>> frames;
  for (int i = 0; i < 5; ++i) {
    std::vector<uint8_t> jpeg(100 + i * 33, static_cast<uint8_t>(i));
    jpeg[0] = 0xFF;
    jpeg[1] = 0xD8;
    frames.push_back(jpeg);
  }
  const std::vector<uint8_t> f = buildFile(frames, 125000);
  TEST_ASSERT_EQUAL_UINT32(f.size(), static_cast<uint32_t>(
      aviFileSize(5, static_cast<uint32_t>(f.size() - kAviHeaderSize - 8 - 5 * 16))));
  TEST_ASSERT_EQUAL_UINT32(f.size() - 8, rd32(&f[4]));  // RIFF size
  AviInfo info;
  TEST_ASSERT_TRUE(aviParseHeader(f.data(), f.size(), info));
  TEST_ASSERT_EQUAL_UINT16(320, info.width);
  TEST_ASSERT_EQUAL_UINT16(240, info.height);
  TEST_ASSERT_EQUAL_UINT32(5, info.frames);
  TEST_ASSERT_EQUAL_UINT32(125000, info.microsPerFrame);
  TEST_ASSERT_EQUAL_UINT32(100 + 4 * 33, info.maxFrameBytes);
  // Walk idx1 and check every entry points at its JPEG.
  const size_t idx = kAviHeaderSize + info.moviBytes;
  TEST_ASSERT_EQUAL_MEMORY("idx1", &f[idx], 4);
  TEST_ASSERT_EQUAL_UINT32(5 * 16, rd32(&f[idx + 4]));
  for (uint32_t i = 0; i < 5; ++i) {
    const uint8_t* entry = &f[idx + 8 + i * 16];
    const uint32_t chunk = kAviMoviFourccOffset + rd32(entry + 8);
    TEST_ASSERT_EQUAL_MEMORY("00dc", &f[chunk], 4);
    TEST_ASSERT_EQUAL_UINT32(rd32(entry + 12), rd32(&f[chunk + 4]));
    TEST_ASSERT_EQUAL_HEX8(0xFF, f[chunk + 8]);
    TEST_ASSERT_EQUAL_HEX8(0xD8, f[chunk + 9]);
  }
}

void test_parse_rejects_other_files() {
  AviInfo info;
  uint8_t junk[kAviHeaderSize];
  memset(junk, 0, sizeof(junk));
  TEST_ASSERT_FALSE(aviParseHeader(junk, sizeof(junk), info));
  AviInfo good = {320, 240, 1, 100000, 10, 18};
  uint8_t h[kAviHeaderSize];
  aviWriteHeader(good, h);
  TEST_ASSERT_TRUE(aviParseHeader(h, sizeof(h), info));
  TEST_ASSERT_FALSE(aviParseHeader(h, sizeof(h) - 1, info));
  h[112] = 'X';  // not MJPG
  TEST_ASSERT_FALSE(aviParseHeader(h, sizeof(h), info));
}

// Protocol v2: a video's crc32 covers [crcOffset, end) with crcOffset = 224,
// the header size. The first frame chunk starts right there, after "movi",
// and rewriting the header at stop never changes a byte at or past 224, so
// a CRC computed while the frames and index are written stays valid.
void test_crc_offset_is_the_header_size_and_survives_the_header_rewrite() {
  TEST_ASSERT_EQUAL_size_t(224, kAviHeaderSize);
  TEST_ASSERT_EQUAL_size_t(kAviHeaderSize, kAviMoviFourccOffset + 4);
  std::vector<std::vector<uint8_t>> frames;
  frames.push_back(std::vector<uint8_t>(101, 0x11));
  frames.push_back(std::vector<uint8_t>(64, 0x22));
  std::vector<uint8_t> f = buildFile(frames, 125000);
  TEST_ASSERT_EQUAL_MEMORY("00dc", f.data() + 224, 4);
  // Incrementally, chunk by chunk, as StorageManager does while recording.
  uint32_t state = crc32Begin();
  size_t at = kAviHeaderSize;
  for (const auto& jpeg : frames) {
    const size_t span = aviChunkSpan(static_cast<uint32_t>(jpeg.size()));
    state = crc32Update(state, f.data() + at, span);
    at += span;
  }
  state = crc32Update(state, f.data() + at, f.size() - at);  // idx1
  const uint32_t incremental = crc32End(state);
  TEST_ASSERT_EQUAL_HEX32(crc32Of(f.data() + 224, f.size() - 224), incremental);
  // A different header (other frame rate) leaves that CRC unchanged.
  AviInfo other = {640, 480, 3, 99, 7, 50000};
  uint8_t header[kAviHeaderSize];
  aviWriteHeader(other, header);
  memcpy(f.data(), header, sizeof(header));
  TEST_ASSERT_EQUAL_HEX32(incremental, crc32Of(f.data() + 224, f.size() - 224));
}

int main(int, char**) {
  UNITY_BEGIN();
  RUN_TEST(test_header_layout);
  RUN_TEST(test_chunks_index_and_sizes);
  RUN_TEST(test_full_file_walks_like_a_player);
  RUN_TEST(test_parse_rejects_other_files);
  RUN_TEST(test_crc_offset_is_the_header_size_and_survives_the_header_rewrite);
  return UNITY_END();
}
