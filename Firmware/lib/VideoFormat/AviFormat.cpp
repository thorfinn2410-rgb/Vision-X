// VisionX V1 - Module 24: AVI container bytes. Pure C++11.
#include "AviFormat.h"

#include <string.h>

namespace visionx {

namespace {

const uint32_t kAvifHasIndex = 0x10;
const uint32_t kAviifKeyframe = 0x10;
const uint32_t kHdrlListSize = 192;  // 'hdrl' + avih chunk + strl list

void le16(uint8_t* p, uint16_t v) {
  p[0] = static_cast<uint8_t>(v);
  p[1] = static_cast<uint8_t>(v >> 8);
}

void le32(uint8_t* p, uint32_t v) {
  p[0] = static_cast<uint8_t>(v);
  p[1] = static_cast<uint8_t>(v >> 8);
  p[2] = static_cast<uint8_t>(v >> 16);
  p[3] = static_cast<uint8_t>(v >> 24);
}

uint32_t rd32(const uint8_t* p) {
  return static_cast<uint32_t>(p[0]) | (static_cast<uint32_t>(p[1]) << 8) |
         (static_cast<uint32_t>(p[2]) << 16) | (static_cast<uint32_t>(p[3]) << 24);
}

void fourcc(uint8_t* p, const char* c) {
  memcpy(p, c, 4);
}

bool isFourcc(const uint8_t* p, const char* c) {
  return memcmp(p, c, 4) == 0;
}

}  // namespace

uint32_t aviChunkSpan(uint32_t length) {
  return static_cast<uint32_t>(kAviChunkHeaderSize) + length + (length & 1u);
}

uint64_t aviFileSize(uint32_t frames, uint32_t moviBytes) {
  return static_cast<uint64_t>(kAviHeaderSize) + moviBytes + kAviChunkHeaderSize +
         static_cast<uint64_t>(frames) * kAviIndexEntrySize;
}

void aviWriteHeader(const AviInfo& info, uint8_t (&out)[kAviHeaderSize]) {
  memset(out, 0, sizeof(out));
  const uint64_t fileSize = aviFileSize(info.frames, info.moviBytes);
  const uint32_t riffSize = static_cast<uint32_t>(fileSize - 8);
  const uint32_t bytesPerSec =
      (info.microsPerFrame != 0 && info.frames != 0)
          ? static_cast<uint32_t>((static_cast<uint64_t>(info.moviBytes) * 1000000u) /
                                  (static_cast<uint64_t>(info.microsPerFrame) * info.frames))
          : 0;
  uint8_t* p = out;
  fourcc(p + 0, "RIFF");
  le32(p + 4, riffSize);
  fourcc(p + 8, "AVI ");
  // LIST hdrl
  fourcc(p + 12, "LIST");
  le32(p + 16, kHdrlListSize);
  fourcc(p + 20, "hdrl");
  // avih (MainAVIHeader, 56 bytes)
  fourcc(p + 24, "avih");
  le32(p + 28, 56);
  le32(p + 32, info.microsPerFrame);
  le32(p + 36, bytesPerSec);
  le32(p + 40, 0);  // padding granularity
  le32(p + 44, kAvifHasIndex);
  le32(p + 48, info.frames);
  le32(p + 52, 0);  // initial frames
  le32(p + 56, 1);  // streams
  le32(p + 60, info.maxFrameBytes);
  le32(p + 64, info.width);
  le32(p + 68, info.height);
  // 72..87 reserved
  // LIST strl
  fourcc(p + 88, "LIST");
  le32(p + 92, 116);
  fourcc(p + 96, "strl");
  // strh (AVIStreamHeader, 56 bytes)
  fourcc(p + 100, "strh");
  le32(p + 104, 56);
  fourcc(p + 108, "vids");
  fourcc(p + 112, "MJPG");
  le32(p + 116, 0);  // flags
  le32(p + 120, 0);  // priority, language
  le32(p + 124, 0);  // initial frames
  le32(p + 128, info.microsPerFrame != 0 ? info.microsPerFrame : 1);  // scale
  le32(p + 132, 1000000);                                             // rate: fps = rate / scale
  le32(p + 136, 0);  // start
  le32(p + 140, info.frames);
  le32(p + 144, info.maxFrameBytes);
  le32(p + 148, 0xFFFFFFFFu);  // quality: default
  le32(p + 152, 0);            // sample size: variable
  le16(p + 156, 0);            // rcFrame left, top, right, bottom
  le16(p + 158, 0);
  le16(p + 160, info.width);
  le16(p + 162, info.height);
  // strf (BITMAPINFOHEADER, 40 bytes)
  fourcc(p + 164, "strf");
  le32(p + 168, 40);
  le32(p + 172, 40);
  le32(p + 176, info.width);
  le32(p + 180, info.height);
  le16(p + 184, 1);   // planes
  le16(p + 186, 24);  // bit count
  fourcc(p + 188, "MJPG");
  le32(p + 192, static_cast<uint32_t>(info.width) * info.height * 3u);
  // 196..211: pixels per metre, colours used / important = 0
  // LIST movi
  fourcc(p + 212, "LIST");
  le32(p + 216, 4u + info.moviBytes);
  fourcc(p + 220, "movi");
}

void aviWriteChunkHeader(uint32_t length, uint8_t (&out)[kAviChunkHeaderSize]) {
  fourcc(out, "00dc");
  le32(out + 4, length);
}

void aviWriteIndexHeader(uint32_t frames, uint8_t (&out)[kAviChunkHeaderSize]) {
  fourcc(out, "idx1");
  le32(out + 4, frames * static_cast<uint32_t>(kAviIndexEntrySize));
}

void aviWriteIndexEntry(uint32_t offsetFromMovi, uint32_t length,
                        uint8_t (&out)[kAviIndexEntrySize]) {
  fourcc(out, "00dc");
  le32(out + 4, kAviifKeyframe);
  le32(out + 8, offsetFromMovi);
  le32(out + 12, length);
}

bool aviParseHeader(const uint8_t* data, size_t length, AviInfo& out) {
  if (data == nullptr || length < kAviHeaderSize) {
    return false;
  }
  if (!isFourcc(data, "RIFF") || !isFourcc(data + 8, "AVI ") || !isFourcc(data + 12, "LIST") ||
      !isFourcc(data + 20, "hdrl") || !isFourcc(data + 24, "avih") ||
      !isFourcc(data + 108, "vids") || !isFourcc(data + 112, "MJPG") ||
      !isFourcc(data + 212, "LIST") || !isFourcc(data + 220, "movi")) {
    return false;
  }
  const uint32_t width = rd32(data + 64);
  const uint32_t height = rd32(data + 68);
  const uint32_t movi = rd32(data + 216);
  if (width == 0 || width > 0xFFFF || height == 0 || height > 0xFFFF || movi < 4) {
    return false;
  }
  out.width = static_cast<uint16_t>(width);
  out.height = static_cast<uint16_t>(height);
  out.microsPerFrame = rd32(data + 32);
  out.frames = rd32(data + 48);
  out.maxFrameBytes = rd32(data + 60);
  out.moviBytes = movi - 4;
  return true;
}

}  // namespace visionx
