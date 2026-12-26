// VisionX V1 - Module 8: StorageManager.
//
// Owns the microSD card in the XIAO ESP32-S3 Sense slot (SPI, config.h pins):
// mounts its FAT filesystem (never formats), keeps camera JPEGs in one
// directory (/sd/VISIONX), and offers bounded listing, metadata, deletion and
// capacity reporting.
//
// Saving: the caller's JPEG bytes (borrowed, e.g. CameraManager::frame().data,
// PSRAM is fine) are written to a temporary file, synced, closed, checked
// with stat() (regular file of the expected size) and only then renamed to
// the final name, which must not exist yet. A save that fails is never
// reported as saved.
//
// Protocol v2 metadata (firmware 1.5.0, MediaIndex.h): /sd/VISIONX/VXMETA/
// holds CARD.ID (the card's identity, made once) and MEDIA.IDX (one line per
// completed file, appended after its verified rename: size, CRC-32, capture
// time, bootId). Listings report those values when a line matches the
// file's id and size; files without a line (older firmware) report none.
// Nothing in VISIONX is ever rewritten or deleted for metadata, and the
// photo and video scans ignore the VXMETA directory. IDs are never reused
// on a card: the next ID is above both the files and the index's record.
//
// No camera, Wi-Fi, BLE, HTTP or phone logic; no Serial output; no tasks; no
// heap use by this module (the SD library allocates its own driver state).
// Every call performs storage I/O synchronously and may take time
// proportional to the data (and a directory scan where stated). This header
// exposes no Arduino or ESP-IDF types. The implementation (StorageManager.cpp)
// is built for the ESP32 target only. Not thread-safe: call every method from
// one task (the main loop).
#pragma once

#include <stddef.h>
#include <stdint.h>

#include "MediaIndex.h"

namespace visionx {

enum class StorageState : uint8_t {
  NotMounted,   // before begin(), after end(), or after a failed begin()
  Ready,        // mounted, image directory present, sequence recovered
  MediaError,   // still mounted, but an operation reported a card/disk error; cached
                // capacity, count, sequence and last name are invalidated; call end() + begin()
};

enum class StorageResult : uint8_t {
  Ok,
  NotReady,           // the operation needs the Ready state
  InvalidArgument,    // null pointer, zero length, zero capacity
  NotJpeg,            // the data does not start with the JPEG SOI marker FF D8
  InvalidName,        // not a managed image name (IMG_nnnnnn.jpg, 000001-999999)
  NotFound,           // the managed image does not exist
  InsufficientSpace,  // not enough free space (checked up front, or the write came up short)
  SequenceExhausted,  // no free image number left (999999 reached)
  BusInitFailed,      // the SPI bus could not be started
  InUse,              // the SD library is already mounted by other code
  MountFailed,        // no card, card not responding, or no mountable FAT filesystem
  DirectoryError,     // the image directory could not be created, opened or read
  MediaError,         // the card reported an I/O error (EIO/ENODEV); state MediaError
  VerifyFailed,       // the written temporary file is not a regular file of the expected size
  IoError,            // another filesystem error (see status().lastErrno)
  LimitReached,       // a video reached kMaxVideoFrames or kMaxVideoBytes (the frame is not added)
};

enum class StorageCardType : uint8_t {
  None,     // not mounted
  Mmc,
  Sd,       // SDSC
  Sdhc,     // SDHC / SDXC
  Unknown,
};

// Integrity and capture time of one file, from MEDIA.IDX (or computed while
// it was written). crcKnown = false: no index line matches the file (older
// firmware, or an index that could not be written or read).
struct StorageMediaMeta {
  bool crcKnown;
  uint32_t crc32;         // CRC-32 (zlib) of bytes [crcOffset, end of file)
  uint32_t crcOffset;     // 0 for photos; StorageManager::kVideoCrcOffset for videos
  uint64_t capturedAtMs;  // Unix epoch ms; 0 = unknown (the clock was not valid)
};

// One managed image. name is NUL-terminated.
struct StorageImageInfo {
  char name[16];      // "IMG_000001.jpg"
  uint32_t sequence;  // 1..999999
  uint32_t sizeBytes;
  StorageMediaMeta meta;  // filled by the listings and saveJpeg(); zero elsewhere
};

// One finished video (MJPEG in AVI). Metadata from the file's own header.
struct StorageVideoInfo {
  char name[16];      // "VID_000001.avi"
  uint32_t sequence;  // 1..999999 (separate numbering from photos)
  uint32_t sizeBytes;
  uint16_t width;
  uint16_t height;
  uint32_t frames;
  uint32_t durationMs;
  StorageMediaMeta meta;  // filled by the listings and finishVideo()
};

struct StorageStatus {
  StorageState state;
  StorageCardType cardType;
  StorageResult lastResult;     // result of the most recent public operation
  int32_t lastErrno;            // errno behind the last failed filesystem call; 0 = none
  bool capacityKnown;           // totalBytes / freeBytes valid (filesystem figures, cluster-rounded)
  uint64_t totalBytes;          // 0 when !capacityKnown
  uint64_t freeBytes;           // 0 when !capacityKnown
  bool imageCountKnown;         // imageCount valid (scanned at begin(), kept by save/delete)
  uint32_t imageCount;          // managed images in the directory
  uint32_t nextSequence;        // number the next save will try first; 0 when not Ready
  char lastSavedName[16];       // "" until a save succeeded in this mount
  uint32_t tempCleanupFailures; // temporary files that could not be removed (saturating)
  bool videoCountKnown;
  uint32_t videoCount;          // finished videos in the directory
  bool recording;               // a video file is open (beginVideo() .. finish/abort)
  uint32_t recordingFrames;     // frames written to it so far
  // Protocol v2 metadata (VXMETA). cardId is "" unless cardIdKnown.
  bool metadataReady;           // VXMETA usable: index lines are written and read
  bool cardIdKnown;
  char cardId[kCardIdLength + 1];
  uint32_t metadataErrors;      // failed CARD.ID / MEDIA.IDX reads or writes (saturating)
  uint32_t indexInvalidLines;   // MEDIA.IDX lines ignored at the last mount (torn or damaged)
};

class StorageManager {
 public:
  static constexpr uint32_t kMaxSequence = 999999;
  static constexpr size_t kImageNameLength = 14;  // "IMG_000001.jpg"
  static constexpr uint8_t kMaxOpenFiles = 4;     // VFS file slots requested from the SD library
  static constexpr uint32_t kMaxVideoFrames = 300;            // index kept in RAM: 2.4 KB
  static constexpr uint32_t kMaxVideoBytes = 32u * 1024 * 1024;  // per file
  static constexpr uint64_t kMinFreeForVideo = 4ull * 1024 * 1024;
  // A video's CRC covers the frames and the idx1 index: every byte after the
  // AVI header, which is rewritten when the recording stops (kAviHeaderSize,
  // checked in StorageManager.cpp).
  static constexpr uint32_t kVideoCrcOffset = 224;

  // No hardware access.
  StorageManager();
  // Unmounts if this object mounted the card.
  ~StorageManager();

  // One object owns the card: no copies.
  StorageManager(const StorageManager&) = delete;
  StorageManager& operator=(const StorageManager&) = delete;

  // Starts the SPI bus on the config.h pins, mounts the card at /sd without
  // ever formatting it, creates /sd/VISIONX if missing, scans it once to
  // recover the next image number and the image count (and removes stale
  // temporary files), and reads the capacity. Ok: state Ready. Ready already:
  // Ok, nothing repeated. MediaError: remounts. On failure everything this
  // call set up is released again (state NotMounted).
  StorageResult begin();

  // Unmounts and releases the SPI bus if this object mounted them. Safe to
  // call repeatedly. The SD library reports no unmount result.
  StorageResult end();

  bool isReady() const;  // state == Ready: saving, listing and deleting are possible

  // The bootId written into MEDIA.IDX lines (main.cpp's per-boot random value).
  void setBootId(uint32_t bootId);

  // Saves a JPEG as the next IMG_nnnnnn.jpg. data/length are borrowed and only
  // read during the call (never retained, freed or modified). data must start
  // with FF D8. On Ok, *saved (if not null) describes the new file; on any
  // error no new image exists and *saved is untouched. The CRC-32 is computed
  // from `data` before the write (no read-back); after the rename one
  // MEDIA.IDX line records it with capturedAtMs (Unix epoch ms, 0 = unknown).
  // A failed index append does not fail the save (counted in metadataErrors).
  StorageResult saveJpeg(const uint8_t* data, size_t length, StorageImageInfo* saved,
                         uint64_t capturedAtMs);

  // Fills entries[0..count) with the managed images whose sequence is greater
  // than afterSequence, in ascending sequence order, at most capacity of
  // them. more = further images follow (pass the last entry's sequence as
  // afterSequence for the next page). Scans the directory once per call.
  StorageResult listImages(uint32_t afterSequence, StorageImageInfo* entries, size_t capacity,
                           size_t& count, bool& more);

  // Newest first: the managed images whose sequence is below beforeSequence
  // (0 = no upper limit), in descending sequence order, at most capacity of
  // them. more = older images follow (pass the last entry's sequence as
  // beforeSequence for the next page). Scans the directory once per call.
  StorageResult listImagesBefore(uint32_t beforeSequence, StorageImageInfo* entries,
                                 size_t capacity, size_t& count, bool& more);

  // Reads up to `capacity` bytes of image `sequence` (IMG_nnnnnn.jpg) from
  // byte `offset` into `buffer`. bytesRead = 0 at the end of the file.
  // fileSize is the size of the file now, so a reader can notice a file that
  // changed between two chunks. Opens and closes the file in every call (no
  // handle is kept between calls). InvalidName: sequence out of range;
  // InvalidArgument: null buffer, zero capacity, or offset beyond the end.
  StorageResult readImageChunk(uint32_t sequence, uint32_t offset, uint8_t* buffer,
                               size_t capacity, size_t& bytesRead, uint32_t& fileSize);

  // ---- Video (MJPEG in AVI, see lib/VideoFormat) ----
  // One recording at a time, written incrementally: a temporary
  // VID_nnnnnn.tmp gets a placeholder header, then one chunk per frame;
  // finishVideo() appends the index, rewrites the header with the real
  // values, syncs, closes, checks the size and only then renames it to
  // VID_nnnnnn.avi (never replacing a file). A recording that fails, is
  // aborted or is cut by a reset never appears as a video (stale .tmp files
  // are removed at the next mount). Needs kMinFreeForVideo free space.
  // capturedAtMs: the recording's start (Unix epoch ms, 0 = unknown). The
  // CRC-32 of everything after the header is computed as the bytes are written.
  StorageResult beginVideo(uint16_t width, uint16_t height, uint64_t capturedAtMs);
  // Appends one JPEG frame (borrowed during the call). LimitReached: the
  // file is full; finish it. Any other error aborts the recording.
  StorageResult appendVideoFrame(const uint8_t* jpeg, size_t length);
  // Finalizes. durationMs is the real recording time (sets the frame rate).
  // No frame written: InvalidArgument and the temporary file is removed.
  StorageResult finishVideo(uint32_t durationMs, StorageVideoInfo* saved);
  void abortVideo();  // removes the temporary file; safe to call anytime
  bool recording() const;

  // Videos newest first, like listImagesBefore(); metadata read from each
  // file's header (InvalidName entries with an unreadable header are skipped).
  StorageResult listVideosBefore(uint32_t beforeSequence, StorageVideoInfo* entries,
                                 size_t capacity, size_t& count, bool& more);
  // Oldest first: the videos whose sequence is above afterSequence, like
  // listImages() (protocol v2 "after" paging).
  StorageResult listVideosAfter(uint32_t afterSequence, StorageVideoInfo* entries,
                                size_t capacity, size_t& count, bool& more);
  // Like readImageChunk(), for VID_nnnnnn.avi.
  StorageResult readVideoChunk(uint32_t sequence, uint32_t offset, uint8_t* buffer,
                               size_t capacity, size_t& bytesRead, uint32_t& fileSize);

  // Metadata of one managed image by name; NotFound if it does not exist.
  StorageResult getImageInfo(const char* name, StorageImageInfo& info);

  // Deletes one managed image by name; NotFound if it does not exist.
  StorageResult deleteImage(const char* name);

  StorageStatus status() const;

 private:
  StorageResult finish(StorageResult result);  // records lastResult_, returns result
  StorageResult failWithErrno(int err);        // maps errno, records it, may enter MediaError
  StorageResult scanDirectory();
  void refreshCapacity();
  void unmount();
  void clearMountState();
  void invalidateMountData();
  void enterMediaError();
  StorageResult writeTempFile(const char* tempPath, const uint8_t* data, size_t length);
  int removeTemp(const char* tempPath);
  StorageResult collectNewest(const char* prefix, const char* ext, uint32_t beforeSequence,
                              uint32_t* sequences, size_t capacity, size_t& count, bool& more);
  StorageResult collectOldest(const char* prefix, const char* ext, uint32_t afterSequence,
                              uint32_t* sequences, size_t capacity, size_t& count, bool& more);
  StorageResult describeVideos(const uint32_t* sequences, size_t filled, StorageVideoInfo* entries,
                               size_t& count);
  // VXMETA: directory, CARD.ID, MEDIA.IDX high-water marks (begin()).
  StorageResult openMetadata(uint32_t& photoHighWater, uint32_t& videoHighWater);
  void loadCardId();
  void appendIndex(const MediaIndexRecord& record);
  // Fills metas[i] for ids[i] / sizes[i] from MEDIA.IDX (one pass).
  void lookupMeta(MediaKind kind, const uint32_t* ids, const uint32_t* sizes,
                  StorageMediaMeta* const* metas, size_t count);
  StorageResult readMediaChunk(const char* prefix, const char* ext, uint32_t sequence,
                               uint32_t offset, uint8_t* buffer, size_t capacity,
                               size_t& bytesRead, uint32_t& fileSize);
  StorageResult writeAll(int fd, const uint8_t* data, size_t length);
  StorageResult failVideo(StorageResult result);
  void closeVideoFile();

  StorageState state_;
  StorageCardType cardType_;
  StorageResult lastResult_;
  int32_t lastErrno_;
  bool mounted_;        // this object mounted SD (and started the bus)
  bool capacityKnown_;
  uint64_t totalBytes_;
  uint64_t freeBytes_;
  bool imageCountKnown_;
  uint32_t imageCount_;
  uint32_t nextSequence_;
  char lastSavedName_[16];
  uint32_t tempCleanupFailures_;

  // Videos.
  bool videoCountKnown_;
  uint32_t videoCount_;
  uint32_t nextVideoSequence_;
  int videoFd_;              // open temporary file, or -1
  uint32_t videoSequence_;   // its number
  uint16_t videoWidth_;
  uint16_t videoHeight_;
  uint32_t videoFrames_;
  uint32_t videoMoviBytes_;
  uint32_t videoMaxFrame_;
  uint32_t videoIndex_[kMaxVideoFrames][2];  // offset from 'movi', length
  uint32_t videoCrc_;            // running CRC-32 state of bytes after the header
  uint64_t videoCapturedAtMs_;

  // Protocol v2 metadata.
  uint32_t bootId_;
  bool metadataReady_;
  bool cardIdKnown_;
  char cardId_[kCardIdLength + 1];
  bool indexNeedsNewline_;       // MEDIA.IDX ends in a torn line: start the next on a new one
  uint32_t metadataErrors_;
  uint32_t indexInvalidLines_;
};

}  // namespace visionx
