#pragma once
// VisionX V1 - Module 24: AVI (RIFF) container for MJPEG video.
//
// The byte layout of the files VisionX records: one video stream of JPEG
// frames ("MJPG"), a fixed 224-byte header, the frames as '00dc' chunks in
// the 'movi' list, and an 'idx1' index at the end. This is the classic
// AVI 1.0 layout that VLC, ffmpeg and Windows players read. Browsers do not
// play AVI; the dashboard decodes it itself.
//
//   offset 0    RIFF <size> 'AVI '
//          12   LIST <192> 'hdrl'  avih(56) + LIST 'strl' { strh(56), strf(40) }
//          212  LIST <movi size> 'movi'
//          224  '00dc' <len> <JPEG> [pad byte]   ... one per frame
//          end  'idx1' <16 * frames> { '00dc', flags, offset, length } ...
//
// Index offsets are relative to the 'movi' FOURCC (byte 220), as AVI 1.0
// specifies. All fields are little-endian.
//
// Pure C++11: builds and parses bytes only; StorageManager writes the file.

#include <stddef.h>
#include <stdint.h>

namespace visionx {

constexpr size_t kAviHeaderSize = 224;
constexpr size_t kAviMoviFourccOffset = 220;  // index offsets count from here
constexpr size_t kAviChunkHeaderSize = 8;
constexpr size_t kAviIndexEntrySize = 16;

struct AviInfo {
  uint16_t width;
  uint16_t height;
  uint32_t frames;
  uint32_t microsPerFrame;  // average frame interval (from the real recording time)
  uint32_t maxFrameBytes;   // largest frame (suggested buffer size)
  uint32_t moviBytes;       // bytes of all frame chunks (headers + data + padding)
};

// Writes the 224-byte header for `info`. With frames = 0 (and moviBytes = 0)
// it is the placeholder written before the first frame.
void aviWriteHeader(const AviInfo& info, uint8_t (&out)[kAviHeaderSize]);

// The 8-byte header of one frame chunk; the chunk is followed by `length`
// data bytes and one zero pad byte when `length` is odd.
void aviWriteChunkHeader(uint32_t length, uint8_t (&out)[kAviChunkHeaderSize]);
uint32_t aviChunkSpan(uint32_t length);  // 8 + length + pad

// The 8-byte 'idx1' list header for `frames` entries, and one entry.
void aviWriteIndexHeader(uint32_t frames, uint8_t (&out)[kAviChunkHeaderSize]);
void aviWriteIndexEntry(uint32_t offsetFromMovi, uint32_t length,
                        uint8_t (&out)[kAviIndexEntrySize]);

// Total file size of a finished recording.
uint64_t aviFileSize(uint32_t frames, uint32_t moviBytes);

// Reads a header written by aviWriteHeader() (or any AVI with the same
// fixed layout). False if the bytes are not such a header.
bool aviParseHeader(const uint8_t* data, size_t length, AviInfo& out);

}  // namespace visionx
