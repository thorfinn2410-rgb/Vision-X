# StorageManager (Module 8)

Owns the microSD card in the XIAO ESP32-S3 Sense slot. It:
- mounts the card's FAT filesystem and **never formats it**;
- saves camera JPEGs as numbered files in one directory;
- lists, inspects and deletes those images with bounded calls;
- reports capacity and health.

| Part | State |
|---|---|
| Source (`StorageManager.h/.cpp`) | Implemented; static source inspection only |
| Compilation | Compiled for `xiao_esp32s3` on 2026-10-27, as part of the firmware: no warnings with `-Wall -Wextra` (with the framework's SD, SPI and FS libraries) |
| Automated tests | **Not performed** (no hardware seam; it can only be exercised on the target) |
| Card on the board | **Not verified**: no card has been mounted, no file written or read |

**Not** this module's job: capturing images (Module 6), Wi-Fi, BLE, HTTP or phone transfer (Modules 7, 9, 12), image decoding, a gallery, application decisions. It depends only on `config.h`. No Serial output, no `delay()`, no tasks, no heap use of its own.

## Hardware and driver (source of each decision)

| Item | Value | Source |
|---|---|---|
| Interface | SPI, Sense board slot | `config.h` (`FixedSdMapCheck`), `docs/HARDWARE.md` |
| Pins | CS 21, SCK 7, MISO 8, MOSI 9 | `config::kSdCs/kSdSck/kSdMiso/kSdMosi` |
| Clock | 4 MHz (`config::kSdSpiHz`, conservative, card compatibility untested) | `config.h` |
| SPI controller | a dedicated `SPIClass(HSPI)` (SPI3), started with the `config.h` pins | this module, see below |
| Mount | Arduino-ESP32 2.0.17 `SD` library: `SD.begin(cs, spi, hz, "/sd", 4, format_if_empty = false)` | `libraries/SD/src/SD.cpp`, `sd_diskio.cpp` |
| Filesystem | FatFs (FAT12/16/32) through the ESP-IDF VFS at `/sd`; long file names enabled (`CONFIG_FATFS_MAX_LFN 255`) | sdkconfig of the pinned framework |
| exFAT | **not supported** (`FF_FS_EXFAT 0` in the bundled `ffconf.h`) | `tools/sdk/esp32s3/include/fatfs/src/ffconf.h` |

Why a dedicated SPI controller:
- `SD.begin()` calls `spi.begin()` without pins. On the global `SPI` object that picks the variant defaults, including SS = GPIO44, the encoder button.
- `begin()` does nothing if the bus is already started.

So `begin()` first starts a file-local `SPIClass(HSPI)` explicitly on the `config.h` pins (SS not used) and checks `bus() != nullptr` before mounting. The global `SPI` object is never touched.

**Card format:** the card must be FAT32 (or FAT16). SDXC cards (64 GB and larger) normally ship as exFAT, which this framework build cannot mount; `begin()` then returns `MountFailed`. The firmware never formats. Such a card has to be reformatted as FAT32 on a computer by the owner. `docs/HARDWARE.md` notes a possibly 64 GB card: its filesystem is an open hardware question.

## Public API

```cpp
StorageManager();                                    // no hardware access
~StorageManager();                                   // unmounts if this object mounted
StorageResult begin();
StorageResult end();
bool isReady() const;                                // state == Ready
StorageResult saveJpeg(const uint8_t* data, size_t length, StorageImageInfo* saved);
StorageResult listImages(uint32_t afterSequence, StorageImageInfo* entries, size_t capacity,
                         size_t& count, bool& more);
StorageResult getImageInfo(const char* name, StorageImageInfo& info);
StorageResult deleteImage(const char* name);
StorageStatus status() const;
```

Not copyable. **Not thread-safe:** call everything from one task (the main loop). **Every call does synchronous card I/O** and can take time: a save in proportion to the image size; `begin()` and `listImages()` in proportion to the number of files in the directory.

Typical use by the controller (managers do not call each other):

```cpp
if (camera.captureJpeg() == CameraError::None) {
  const CameraFrame f = camera.frame();
  StorageImageInfo saved;
  if (storage.isReady() && storage.saveJpeg(f.data, f.length, &saved) == StorageResult::Ok) {
    // saved.name, e.g. "IMG_000042.jpg"
  }
  camera.releaseFrame();  // after saveJpeg() returned; StorageManager kept no pointer
}
```

`StorageImageInfo` is `{char name[16]; uint32_t sequence; uint32_t sizeBytes;}`.

## States and results

| State | Meaning |
|---|---|
| `NotMounted` | before `begin()`, after `end()`, after a failed `begin()` |
| `Ready` | mounted, `/sd/VISIONX` present, next number recovered |
| `MediaError` | still mounted (and still owned), but a call failed with a card/disk error (`EIO`/`ENODEV`). Every other call returns `NotReady` until `end()` + `begin()`. The cached capacity, image count, next sequence and last saved name are invalidated (unknown / 0 / `""`); `tempCleanupFailures` is kept |

| Result | Meaning |
|---|---|
| `Ok` | done |
| `NotReady` | needs `Ready` |
| `InvalidArgument` | null pointer, zero length or zero capacity |
| `NotJpeg` | data does not start with `FF D8` |
| `InvalidName` | not exactly `IMG_nnnnnn.jpg` with nnnnnn 000001-999999 |
| `NotFound` | that image does not exist |
| `InsufficientSpace` | cached free space too small, or the write came up short / `ENOSPC` |
| `SequenceExhausted` | 999999 reached |
| `BusInitFailed` | the SPI controller did not start |
| `InUse` | the `SD` library is already mounted by other code (not touched) |
| `MountFailed` | no card, card not answering, or no mountable FAT filesystem (exFAT, unformatted). The SD library does not say which |
| `DirectoryError` | `/sd/VISIONX` could not be created, is a file, or could not be read |
| `MediaError` | `EIO`/`ENODEV` from the card; state becomes `MediaError` |
| `VerifyFailed` | after the write, sync and close, `stat()` of the temporary file did not show a regular file of exactly `length` bytes; nothing was published |
| `IoError` | any other filesystem error; the `errno` is in `status().lastErrno` |

`lastResult` is the result of the most recent public call. `lastErrno` is reset at the start of each call and set by the failing filesystem call (0 otherwise).

## Lifecycle

| Call | Result |
|---|---|
| `begin()` in `NotMounted` | `SD` mounted by other code: `InUse`, nothing touched. Otherwise the steps are: start SPI; mount (never format); create `/sd/VISIONX` if missing, but if a *file* of that name exists it is not touched and the result is `DirectoryError`; scan the directory once (see below); read capacity. `Ok` → `Ready`. On any failure everything set up in this call is undone (`SD.end()`, SPI released) and the state is `NotMounted`. |
| `begin()` in `Ready` | `Ok`; nothing repeated (no remount). |
| `begin()` in `MediaError` | unmounts, then mounts again as above. |
| `end()` | if this object mounted: `SD.end()` (FatFs unmount, `/sd` unregistered, card released) and the SPI controller released. Always `Ok`: the SD library reports no unmount result. Repeated calls are safe. |
| destructor | same as `end()`. |

There is no card-detect line on the Sense slot, so a removed card is only noticed when an operation fails. Usually that shows as `MediaError`; then call `end()` and later `begin()`. No file handle stays open between calls, so `end()` never closes a half-written file.

## Saving a JPEG

`saveJpeg(data, length, &saved)`:

1. Requires `Ready`, non-null data, `length > 0`, and `FF D8` at the start. Nothing else about the JPEG is checked or changed, and the buffer need not be NUL-terminated.
2. If the cached free space is known and smaller than `length`, it returns `InsufficientSpace` without writing.
3. **Choose a number.** Starting at `nextSequence`, the first `IMG_nnnnnn.jpg` that does not exist is taken. An existing name (for example a file copied onto the card) is skipped, up to 16 per save; beyond that the save fails with `IoError` (`EEXIST`). Above 999999: `SequenceExhausted`.
4. **Temporary file.** A leftover `IMG_nnnnnn.tmp` from an interrupted save is removed (temporary files are never advertised). Then `IMG_nnnnnn.tmp` is created with `O_CREAT|O_EXCL`, written straight from the caller's buffer in 8 KB `write()` calls, then `fsync()` and `close()`. Every call's result is checked:
   - a negative `write()` → its `errno`;
   - a zero-byte `write()` → `InsufficientSpace` (FatFs reports a full volume as a short write);
   - a failing `fsync()` or `close()` → its `errno`.
5. **Check.** `stat()` of the temporary file must show a regular file of exactly `length` bytes, otherwise `VerifyFailed` (or the `stat()` error). This confirms what the filesystem recorded (directory entry and size), not that the data on the card is intact.
6. **Commit.** `rename(tmp, final)`, which in this VFS fails instead of replacing an existing target.
7. **Success** only after all of the above. Then `nextSequence` = number + 1, the image count +1, `lastSavedName` set, capacity re-read, and `*saved` filled.

**On any failure:** the descriptor is closed and the temporary file removed. No new `.jpg` exists, and `*saved` is not touched. The returned result and `lastErrno` are always those of the **original** failure.

If the removal itself fails:
- it is counted in `status().tempCleanupFailures`;
- if it failed with a card error (`EIO`/`ENODEV`), the state also becomes `MediaError` (cached data invalidated), even though the result names the original failure;
- the leftover file is never listed (wrong extension), and is removed by the next `begin()` scan or the next save of the same number.

**Buffer ownership:** `data` is borrowed for the duration of the call only. It is never retained, freed, modified or copied into a second large buffer; the 8 KB chunks are written straight from it. PSRAM buffers are fine, because the Arduino SD driver transfers through the SPI FIFO with CPU copies, not DMA. Release the camera frame only after `saveJpeg()` has returned.

**What is and is not guaranteed:**
- A failed save is never reported as saved.
- An existing image is never overwritten: `O_EXCL` on the temporary file, a check before choosing the number, and a non-replacing rename.
- A visible `IMG_nnnnnn.jpg` was completely written, synced and closed before it got its name.
- **Not guaranteed:** power-loss atomicity. FAT has no journal, and FatFs `f_rename` writes a new directory entry before removing the old one. A power cut at the wrong moment can leave a temporary file, or in rare cases a FAT inconsistency that only a computer's disk check repairs. `fsync()` flushes FatFs and the driver; whether the card's internal controller has committed the data is beyond the API.

## File names and directory

- Directory: `/sd/VISIONX`. Images: `IMG_000001.jpg` … `IMG_999999.jpg`. Temporary files: `IMG_nnnnnn.tmp`.
- Public calls accept only the exact form `IMG_nnnnnn.jpg`: 14 characters, upper-case `IMG_`, six digits, lower-case `.jpg`, number 1-999999. At most 15 characters of the argument are read. Any `/`, `..`, other characters, other lengths or other extensions give `InvalidName`. The path is always built as `/sd/VISIONX/` plus that validated name, so nothing outside the directory can be reached.
- FAT names are case-insensitive. Files on the card named in other letter cases (e.g. `img_000007.JPG`) are counted and listed under their canonical name, and that canonical name reaches them.
- **Restart:** `begin()` reads the directory once and sets `nextSequence` = highest number found + 1. It does not keep an in-memory counter across boots and does not need a clock. Gaps from deletions are not refilled. After the highest-numbered image has been deleted, a later boot will reuse its number, because the file no longer exists (never an overwrite).
- **Scan cost:** one pass over the directory per `begin()`, no recursion. A FAT directory holds at most 65,536 entries; with long names each image uses about 3, so there are roughly 21,800 images at most. That is also the worst case for the scan; its time on a real card is not measured. The same scan removes up to 4 stale `.tmp` files, after the pass rather than during it, with the directory already closed. An ordinary removal failure is counted and the scan continues. A card error (`EIO`/`ENODEV`) ends `begin()` with `MediaError`: it never reaches `Ready` after one, and it unmounts again.

## Listing, metadata, deletion

- `listImages(after, entries, capacity, count, more)`: the images with sequence > `after`, ascending, at most `capacity`. `more` is true when further images follow; the next page uses the last entry's `sequence` as `after`, and the first page uses `after = 0`. Each call reads the directory once, keeping the `capacity` smallest numbers in the caller's array by insertion, so it costs O(files × capacity) comparisons and no allocation. It then calls `stat()` once per returned entry for the size. On error `count` is 0.
- `getImageInfo(name, info)`: `stat()` of the validated name. `NotFound` means the image does not exist, which is the existence check.
- `deleteImage(name)`: `NotFound` if absent, never deletes a directory, otherwise `unlink()`. Success updates the image count and re-reads capacity, so a following list, info or delete call sees the result.
- Pages and counts reflect the card at the time of the call; nothing else writes to `/sd/VISIONX` while this object has it mounted (single owner, single task).

## Capacity and status

`status()` only copies cached fields; it never touches the card. Every field is set on every call.

| Field | Meaning |
|---|---|
| `state`, `cardType`, `lastResult`, `lastErrno` | as above; `cardType` from `SD.cardType()` (`Sd` = SDSC, `Sdhc` = SDHC/SDXC) |
| `capacityKnown`, `totalBytes`, `freeBytes` | FatFs figures (`SD.totalBytes()`/`usedBytes()`, both `f_getfree`). They are cluster-rounded, so a file can need a little more than its size. They are read at `begin()` and after each save and delete, never per loop. The SD library returns 0 on failure, and a mounted volume with `/sd/VISIONX` always has used clusters, so 0 (or used > total) is reported as **unknown** (`capacityKnown` false, both 0), never as "0 bytes free" |
| `imageCountKnown`, `imageCount` | from the `begin()` scan, then +1 / −1 per save and delete |
| `nextSequence` | the number the next save tries first; 0 when not `Ready` |
| `lastSavedName` | name of the last successful save of this mount; `""` otherwise |
| `tempCleanupFailures` | temporary files that could not be removed (saturating; kept across mounts) |

All mount-specific fields (capacity, image count, next sequence, last saved name, fully zeroed) are cleared by `end()`, by a failed `begin()`, and by entering `MediaError`. The card type is cleared only by unmounting. Whether to attempt a save is `isReady()` (plus, optionally, `capacityKnown && freeBytes`).

## Assumptions and remaining uncertainties

1. The card is FAT-formatted; exFAT (typical for 64 GB) does not mount. Firmware never formats.
2. The ESP-IDF FatFs errno mapping (`FR_DISK_ERR` → `EIO`, `FR_NOT_READY` → `ENODEV`, full volume → short write) is taken from ESP-IDF, not verified here. Only `EIO`/`ENODEV` enter `MediaError`.
3. FatFs on a large FAT32 card may count free clusters on the first `f_getfree` if the FSInfo sector is not trusted, which can take seconds inside `begin()`. Not measured.
4. A removed card is detected only through failing operations, not by a card-detect line.
5. 4 MHz SPI through the GPIO matrix on SPI3 works with the card; not tested. Write speed and save duration are not measured.
6. `kMaxOpenFiles` = 4 VFS slots; this module uses one at a time.
7. Nothing else uses the `SD` library or `/sd` while this object has it mounted. Mounted-by-others is detected; use-after-mount by others is not.

Pending: on-board checks (FAT32 card mount, exFAT refusal, no-card result, save/list/info/delete, restart numbering, full card, card pulled during a save, timing); integration with `VisionXController` and Module 9.

## Changes in 1.1.0-dev (2026-10-30)

- `listImagesBefore(before, entries, capacity, count, more)`: newest first, below `before` (0 = newest); one directory scan per call. Used by `GET /api/photos`.
- `readImageChunk(sequence, offset, buffer, capacity, bytesRead, fileSize)`: bounded read of one image (open, seek, read, close in every call; no handle kept). `fileSize` lets the reader detect a file that changed between chunks. Used by `GET /api/photos/{id}` (8 KB chunks) and by PhoneLink's future SendPhoto.
- Both run only in the main loop (through ApiBridge), so they never race a save. Compiled; not run on a card.

## Changes in 1.2.0-dev (2026-10-30)

- **Video recording:** `beginVideo` / `appendVideoFrame` / `finishVideo` / `abortVideo`, one recording at a time.
  - The temporary `VID_nnnnnn.tmp` gets a placeholder header, then the frames.
  - `finishVideo` appends the `idx1` index, rewrites the real header, then fsync, close, a stat size check, and a non-replacing rename to `.avi`.
  - Any failure leaves no `.avi`. Stale video `.tmp` files are removed at mount (like photo temporaries).
  - Limits: 300 frames (index kept in RAM: 2.4 KB), 32 MB, at least 4 MB free to start.
- **Videos:** `listVideosBefore()` reads metadata from each file's header. `readVideoChunk()` reads in chunks.
- **Shared implementations** (no duplicated bodies):
  - `parseMediaName` / `formatMediaName` take the `IMG_` / `VID_` prefix.
  - `collectNewest()` and `readMediaChunk()` serve both photos and videos.
  - `insertSortedDescending` is replaced by `insertDescending` over sequence numbers.
- **New result:** `StorageResult::LimitReached`. Status adds `videoCount`, `recording` and `recordingFrames`.
- **Status:** compiled; **no card tested**.

## Protocol v2: card metadata, CRC-32, stable ids (1.5.0, 2026-12-16)

Contract: `docs/PROTOCOL.md` section 7. The temp-file / fsync / size-verify / non-replacing-rename flow for photos and videos is unchanged; everything below is added after it.

- **`/VISIONX/VXMETA/`** is created at mount (after the directory scan). The photo and video scans skip directories, so it never appears as media. No NVS is used for media.
- **`CARD.ID`**: 16 lowercase hex digits + `\n`, created once from two `esp_random()` words (`CARD.TMP`, `fsync`, rename that fails if `CARD.ID` exists). An existing malformed or unreadable `CARD.ID` is never rewritten; `cardId` stays unknown and `metadataErrors` counts it. `esp_random()` runs before the radio starts here; ESP-IDF calls its output pseudo-random then, which is enough for an identifier that is never a secret.
- **`MEDIA.IDX`**: one line per saved file, `1,<p|v>,<id>,<sizeBytes>,<crc32 hex8>,<crcOffset>,<capturedAtMs or 0>,<bootId hex8>\n`, appended (`open` + `lseek(SEEK_END)` + `write` + `fsync`) **after** the verified rename. A failed append is counted in `metadataErrors` and never fails the save. After a torn last line (seen at mount, or a partial write) the next append starts with `\n`. Format, strict parsing and the streaming parser are pure code in `MediaIndex.h/.cpp` (host-tested, `test_media_index`).
- **Stable ids**: at mount, the next id of each kind is `nextMediaId(index high-water, highest file)` = `max + 1` (after 999999 the kind is exhausted: `SequenceExhausted`), so deleting the newest file and rebooting never reuses its id. If `MEDIA.IDX` cannot be read completely, `metadataReady` is false for the mount (no appends) and ids follow the files only; a card I/O error there fails the mount like any other (`MediaError`).
- **CRC-32** (`lib/Common/Crc32.h`, zlib-compatible): photos over the whole JPEG, from the frame buffer before the write (no read-back); videos over bytes `kVideoCrcOffset` (224) to the end, updated after each successful write of a chunk header + frame + pad byte, then the `idx1` header and batches.
- **Lookup**: `listImages`, `listImagesBefore`, `listVideosBefore` and the new `listVideosAfter` (oldest first, like `listImages`) fill `meta` (`StorageMediaMeta`: crcKnown, crc32, crcOffset, capturedAtMs) with one sequential pass over `MEDIA.IDX` per page (256-byte reads), matching kind, id **and** size; the last matching line wins. Files without a line keep `crcKnown = false` (listed as `crc32: null`). `listImages` capacity is clamped to `kListScanLimit` (64). `saveJpeg(..., capturedAtMs)` and `finishVideo` return the new file's `meta`; `beginVideo(w, h, capturedAtMs)` takes the recording's start time.
- **Cost:** each listing reads the index once in addition to the directory scan. At ~50 bytes per line, 10,000 saved files make a ~500 KB index, i.e. about 2,000 card reads per page; not measured on a card. Index compaction is deliberately absent (nothing is ever rewritten).
- **Status** adds `metadataReady`, `cardIdKnown`/`cardId`, `metadataErrors`, `indexInvalidLines`; `setBootId()` sets the bootId written in each line.
- Compiled only (ESP32); **no card tested**.
