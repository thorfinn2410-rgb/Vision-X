# AviFormat (Module 24)

The bytes of the MJPEG-in-AVI files VisionX records. This module builds and parses bytes only; StorageManager writes the files.

- **Layout:** AVI 1.0 with a fixed 224-byte header.
  - `RIFF`, then a `hdrl` list (`avih`, then `strl` with `strh vids/MJPG` and a `strf` BITMAPINFOHEADER), then the `movi` list.
  - One `00dc` chunk per JPEG frame, padded to an even size.
  - An `idx1` index at the end. Its offsets are relative to the `movi` FOURCC at byte 220.
- **Frame rate:** `dwScale / dwRate` (microseconds per frame / 1,000,000) comes from the real recording time.
- **Players:** VLC and ffmpeg play these files. Browsers and QuickTime do not, so the dashboard decodes them itself.

Host-tested: `test_avi_format` 4/4. One test writes a complete file in memory and walks its index the way a player does.

**Protocol v2 (1.5.0): crcOffset = 224.** Verified in the code: `kAviHeaderSize` is 224, the `movi` FOURCC is at byte 220 (`kAviMoviFourccOffset`), so the first `00dc` chunk starts at byte 224, and `aviWriteHeader()` writes exactly bytes 0-223 when the header is rewritten at stop. A video's `crc32` covers bytes 224 to the end (frame chunks, pad bytes, `idx1`); StorageManager computes it as it writes them (`StorageManager::kVideoCrcOffset`, `static_assert`ed equal to `kAviHeaderSize`). `test_avi_format` 5/5 checks this, including that a rewritten header leaves the CRC unchanged.
