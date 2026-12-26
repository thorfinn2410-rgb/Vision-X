// VisionX V1 - Module 8: StorageManager, ESP32 implementation.
//
// Built for the ESP32 target only (Arduino SD library, ESP-IDF VFS); a host
// build that includes StorageManager.h does not compile this file. PlatformIO
// builds every source of a library once any of its headers is included.
//
// Mounting uses the Arduino-ESP32 2.0.17 SD library (SPI mode, FatFs through
// the ESP-IDF VFS at /sd, format_if_empty = false). File operations use the
// POSIX calls of that VFS (open/write/fsync/close/rename/unlink/stat/readdir)
// because, unlike fs::File, they report errors. Behaviour relied on, checked
// in the bundled IDF 4.4.7 FAT VFS (disassembly): open() with
// O_CREAT|O_EXCL maps to FatFs FA_CREATE_NEW (fails if the file exists);
// rename() calls f_rename() directly (fails if the target exists); fsync()
// calls f_sync().
#if defined(ARDUINO_ARCH_ESP32)

#include "StorageManager.h"
#include "Util.h"

#include <Arduino.h>
#include <SD.h>
#include <SPI.h>
#include <dirent.h>
#include <errno.h>
#include <fcntl.h>
#include <stdio.h>
#include <string.h>
#include <sys/stat.h>
#include <unistd.h>

#include "AviFormat.h"
#include "Crc32.h"
#include "MediaIndex.h"
#include "config.h"
#include "esp_random.h"

namespace visionx {

constexpr uint32_t StorageManager::kMaxSequence;
constexpr size_t StorageManager::kImageNameLength;
constexpr uint8_t StorageManager::kMaxOpenFiles;
constexpr uint32_t StorageManager::kMaxVideoFrames;
constexpr uint32_t StorageManager::kMaxVideoBytes;
constexpr uint64_t StorageManager::kMinFreeForVideo;
constexpr uint32_t StorageManager::kVideoCrcOffset;
static_assert(StorageManager::kVideoCrcOffset == kAviHeaderSize,
              "the video CRC starts right after the AVI header (the first frame chunk)");

namespace {

const char kMountPoint[] = "/sd";
const char kImageDir[] = "/sd/VISIONX";
const char kImagePrefix[] = "IMG_";
const char kVideoPrefix[] = "VID_";
const char kImageExt[] = ".jpg";
const char kVideoExt[] = ".avi";
const char kTempExt[] = ".tmp";
const size_t kListScanLimit = 64;  // sequences collected per list request
const size_t kPathSize = 40;           // "/sd/VISIONX/IMG_000001.jpg" is 26 characters
const size_t kWriteChunk = 8192;       // bytes per write() call
const uint32_t kMaxCollisionSkips = 16;  // existing final names skipped per save
const size_t kMaxTempCleanup = 4;      // stale temporary files removed per scan

// Protocol v2 metadata (MediaIndex.h). 8.3 names; the directory is skipped by
// every media scan (they ignore directories).
const char kMetaDir[] = "/sd/VISIONX/VXMETA";
const char kCardIdPath[] = "/sd/VISIONX/VXMETA/CARD.ID";
const char kCardIdTemp[] = "/sd/VISIONX/VXMETA/CARD.TMP";
const char kIndexPath[] = "/sd/VISIONX/VXMETA/MEDIA.IDX";
const size_t kIndexReadBlock = 256;  // stack buffer of one MEDIA.IDX read

// Dedicated SPI controller (SPI3) for the card, so the global SPI object (and
// its default SS pin GPIO44, the encoder button) is never involved.
SPIClass gSdSpi(HSPI);

bool isMediaErrno(int err) {
  return err == EIO || err == ENODEV;
}

char lowerAscii(char c) {
  return (c >= 'A' && c <= 'Z') ? static_cast<char>(c - 'A' + 'a') : c;
}

bool sameChar(char a, char b, bool anyCase) {
  return anyCase ? lowerAscii(a) == lowerAscii(b) : a == b;
}

// Returns the sequence of "<prefix>nnnnnn<ext>" (4-character prefix and
// extension, exactly kImageNameLength characters, nnnnnn = 000001-999999), or
// 0 if name is anything else. Reads at most kImageNameLength + 1 characters.
// anyCase accepts e.g. "img_000001.JPG" (FAT names are case-insensitive);
// public names must match exactly.
uint32_t parseMediaName(const char* name, const char* prefix, const char* ext, bool anyCase) {
  if (name == nullptr) {
    return 0;
  }
  size_t length = 0;
  while (length <= StorageManager::kImageNameLength && name[length] != '\0') {
    ++length;
  }
  if (length != StorageManager::kImageNameLength) {
    return 0;
  }
  for (size_t i = 0; i < 4; ++i) {
    if (!sameChar(name[i], prefix[i], anyCase)) {
      return 0;
    }
  }
  uint32_t sequence = 0;
  for (size_t i = 4; i < 10; ++i) {
    if (name[i] < '0' || name[i] > '9') {
      return 0;
    }
    sequence = sequence * 10 + static_cast<uint32_t>(name[i] - '0');
  }
  for (size_t i = 0; i < 4; ++i) {
    if (!sameChar(name[10 + i], ext[i], anyCase)) {
      return 0;
    }
  }
  return (sequence >= 1 && sequence <= StorageManager::kMaxSequence) ? sequence : 0;
}

uint32_t parseImageName(const char* name, const char* ext, bool anyCase) {
  return parseMediaName(name, kImagePrefix, ext, anyCase);
}

// Fills all 16 bytes (zero padding after the terminator).
void formatMediaName(char (&out)[16], const char* prefix, uint32_t sequence, const char* ext) {
  memset(out, 0, sizeof(out));
  snprintf(out, sizeof(out), "%s%06lu%s", prefix, static_cast<unsigned long>(sequence), ext);
}

void formatImageName(char (&out)[16], uint32_t sequence, const char* ext) {
  formatMediaName(out, kImagePrefix, sequence, ext);
}

void buildPath(char (&out)[kPathSize], const char* fileName) {
  snprintf(out, sizeof(out), "%s/%s", kImageDir, fileName);
}

StorageCardType mapCardType(sdcard_type_t type) {
  switch (type) {
    case CARD_MMC:
      return StorageCardType::Mmc;
    case CARD_SD:
      return StorageCardType::Sd;
    case CARD_SDHC:
      return StorageCardType::Sdhc;
    case CARD_UNKNOWN:
      return StorageCardType::Unknown;
    default:
      return StorageCardType::None;
  }
}

// Inserts info into entries[0..filled), kept in ascending sequence order and
// limited to capacity; the largest entry drops out when full.
void insertSorted(StorageImageInfo* entries, size_t capacity, size_t& filled,
                  const StorageImageInfo& info) {
  size_t pos = filled;
  while (pos > 0 && entries[pos - 1].sequence > info.sequence) {
    --pos;
  }
  if (pos >= capacity) {
    return;
  }
  size_t last = (filled < capacity) ? filled : capacity - 1;
  for (size_t i = last; i > pos; --i) {
    entries[i] = entries[i - 1];
  }
  entries[pos] = info;
  if (filled < capacity) {
    ++filled;
  }
}

// Inserts `sequence` into seq[0..filled), kept in descending order and
// limited to capacity; the smallest drops out when full.
void insertDescending(uint32_t* seq, size_t capacity, size_t& filled, uint32_t sequence) {
  size_t pos = filled;
  while (pos > 0 && seq[pos - 1] < sequence) {
    --pos;
  }
  if (pos >= capacity) {
    return;
  }
  const size_t last = (filled < capacity) ? filled : capacity - 1;
  for (size_t i = last; i > pos; --i) {
    seq[i] = seq[i - 1];
  }
  seq[pos] = sequence;
  if (filled < capacity) {
    ++filled;
  }
}

// Inserts `sequence` into seq[0..filled), kept in ascending order and limited
// to capacity; the largest drops out when full.
void insertAscending(uint32_t* seq, size_t capacity, size_t& filled, uint32_t sequence) {
  size_t pos = filled;
  while (pos > 0 && seq[pos - 1] > sequence) {
    --pos;
  }
  if (pos >= capacity) {
    return;
  }
  const size_t last = (filled < capacity) ? filled : capacity - 1;
  for (size_t i = last; i > pos; --i) {
    seq[i] = seq[i - 1];
  }
  seq[pos] = sequence;
  if (filled < capacity) {
    ++filled;
  }
}

// MEDIA.IDX lookup for one listing page: the last line that matches a
// wanted id, kind and file size fills that entry's metadata.
struct MetaLookup {
  MediaKind kind;
  const uint32_t* ids;
  const uint32_t* sizes;
  StorageMediaMeta* const* metas;
  size_t count;

  static void visit(const MediaIndexRecord& record, void* self) {
    const MetaLookup* l = static_cast<const MetaLookup*>(self);
    if (record.kind != l->kind) {
      return;
    }
    for (size_t i = 0; i < l->count; ++i) {
      if (l->ids[i] == record.id) {
        if (l->sizes[i] == record.sizeBytes) {  // another file with this name: no values
          StorageMediaMeta& m = *l->metas[i];
          m.crcKnown = true;
          m.crc32 = record.crc32;
          m.crcOffset = record.crcOffset;
          m.capturedAtMs = record.capturedAtMs;
        }
        return;
      }
    }
  }
};

void clearMeta(StorageMediaMeta& m) {
  m.crcKnown = false;
  m.crc32 = 0;
  m.crcOffset = 0;
  m.capturedAtMs = 0;
}

}  // namespace

StorageManager::StorageManager()
    : state_(StorageState::NotMounted),
      cardType_(StorageCardType::None),
      lastResult_(StorageResult::Ok),
      lastErrno_(0),
      mounted_(false),
      capacityKnown_(false),
      totalBytes_(0),
      freeBytes_(0),
      imageCountKnown_(false),
      imageCount_(0),
      nextSequence_(0),
      lastSavedName_(),
      tempCleanupFailures_(0),
      videoCountKnown_(false),
      videoCount_(0),
      nextVideoSequence_(0),
      videoFd_(-1),
      videoSequence_(0),
      videoWidth_(0),
      videoHeight_(0),
      videoFrames_(0),
      videoMoviBytes_(0),
      videoMaxFrame_(0),
      videoCrc_(0),
      videoCapturedAtMs_(0),
      bootId_(0),
      metadataReady_(false),
      cardIdKnown_(false),
      cardId_(),
      indexNeedsNewline_(false),
      metadataErrors_(0),
      indexInvalidLines_(0) {
  memset(videoIndex_, 0, sizeof(videoIndex_));
}

void StorageManager::setBootId(uint32_t bootId) {
  bootId_ = bootId;
}

StorageManager::~StorageManager() {
  unmount();
}

StorageResult StorageManager::begin() {
  lastErrno_ = 0;
  if (state_ == StorageState::Ready) {
    return finish(StorageResult::Ok);  // already mounted: nothing repeated
  }
  unmount();  // MediaError: start again from a clean mount
  clearMountState();

  if (SD.cardType() != CARD_NONE) {
    return finish(StorageResult::InUse);  // the SD library is mounted by other code
  }
  gSdSpi.begin(static_cast<int8_t>(config::kSdSck), static_cast<int8_t>(config::kSdMiso),
               static_cast<int8_t>(config::kSdMosi), -1);
  if (gSdSpi.bus() == nullptr) {
    return finish(StorageResult::BusInitFailed);
  }
  // Never formats: format_if_empty = false.
  if (!SD.begin(static_cast<uint8_t>(config::kSdCs), gSdSpi, config::kSdSpiHz, kMountPoint,
                kMaxOpenFiles, false)) {
    gSdSpi.end();
    return finish(StorageResult::MountFailed);
  }
  mounted_ = true;
  cardType_ = mapCardType(SD.cardType());

  struct stat st;
  if (stat(kImageDir, &st) == 0) {
    if (!S_ISDIR(st.st_mode)) {
      lastErrno_ = ENOTDIR;  // a file named VISIONX is in the way; it is not touched
      unmount();
      return finish(StorageResult::DirectoryError);
    }
  } else {
    int err = errno;
    if (err == ENOENT) {
      err = (mkdir(kImageDir, 0777) == 0) ? 0 : errno;  // first use of this card
    }
    if (err != 0) {
      lastErrno_ = err;
      unmount();
      return finish(isMediaErrno(err) ? StorageResult::MediaError
                                      : StorageResult::DirectoryError);
    }
  }

  const StorageResult scan = scanDirectory();
  if (scan != StorageResult::Ok) {
    unmount();
    return finish(scan);
  }
  // IDs: above the highest file (scanDirectory()) and above every ID the
  // index has recorded, so a deleted newest file's number is never reused.
  uint32_t photoHighWater = 0;
  uint32_t videoHighWater = 0;
  const StorageResult meta = openMetadata(photoHighWater, videoHighWater);
  if (meta != StorageResult::Ok) {
    unmount();
    return finish(meta);  // a card error while reading VXMETA
  }
  nextSequence_ = nextMediaId(photoHighWater, nextSequence_ - 1);
  nextVideoSequence_ = nextMediaId(videoHighWater, nextVideoSequence_ - 1);
  refreshCapacity();
  state_ = StorageState::Ready;
  return finish(StorageResult::Ok);
}

StorageResult StorageManager::end() {
  lastErrno_ = 0;
  unmount();
  return finish(StorageResult::Ok);
}

bool StorageManager::isReady() const {
  return state_ == StorageState::Ready;
}

StorageResult StorageManager::saveJpeg(const uint8_t* data, size_t length,
                                       StorageImageInfo* saved, uint64_t capturedAtMs) {
  lastErrno_ = 0;
  if (state_ != StorageState::Ready) {
    return finish(StorageResult::NotReady);
  }
  if (data == nullptr || length == 0) {
    return finish(StorageResult::InvalidArgument);
  }
  if (length < 2 || data[0] != 0xFF || data[1] != 0xD8) {
    return finish(StorageResult::NotJpeg);
  }
  // Up-front check against the cached free space (a FAT file is also limited
  // to 4 GiB - 1); the write itself still detects a full card.
  if (length == UINT32_MAX || (capacityKnown_ && freeBytes_ < length)) {
    return finish(StorageResult::InsufficientSpace);
  }

  // Pick the first number from nextSequence_ whose final name does not exist
  // (an image copied onto the card may already use it).
  char name[16];
  char finalPath[kPathSize];
  uint32_t sequence = nextSequence_;
  for (uint32_t skipped = 0;; ++skipped) {
    if (sequence > kMaxSequence) {
      return finish(StorageResult::SequenceExhausted);
    }
    formatImageName(name, sequence, kImageExt);
    buildPath(finalPath, name);
    struct stat st;
    if (stat(finalPath, &st) != 0) {
      if (errno != ENOENT) {
        return failWithErrno(errno);
      }
      break;
    }
    if (skipped + 1 >= kMaxCollisionSkips) {
      lastErrno_ = EEXIST;
      return finish(StorageResult::IoError);
    }
    ++sequence;
  }

  char tempName[16];
  char tempPath[kPathSize];
  formatImageName(tempName, sequence, kTempExt);
  buildPath(tempPath, tempName);
  // A temporary file left by an interrupted save was never advertised.
  if (unlink(tempPath) != 0 && errno != ENOENT) {
    return failWithErrno(errno);
  }

  // From the caller's buffer, before the write: no read-back.
  const uint32_t crc = crc32Of(data, length);
  const StorageResult written = writeTempFile(tempPath, data, length);
  if (written != StorageResult::Ok) {
    return written;  // temporary file already removed (or counted)
  }
  // Commit: fails instead of replacing if the final name exists by now.
  if (rename(tempPath, finalPath) != 0) {
    const int err = errno;
    removeTemp(tempPath);
    return failWithErrno(err);
  }

  nextSequence_ = sequence + 1;
  if (imageCountKnown_) {
    saturatingIncrement(imageCount_);
  }
  memcpy(lastSavedName_, name, sizeof(lastSavedName_));
  MediaIndexRecord record;
  record.kind = MediaKind::Photo;
  record.id = sequence;
  record.sizeBytes = static_cast<uint32_t>(length);
  record.crc32 = crc;
  record.crcOffset = 0;
  record.capturedAtMs = capturedAtMs;
  record.bootId = bootId_;
  appendIndex(record);  // after the verified rename; a failure is only counted
  refreshCapacity();
  if (saved != nullptr) {
    memcpy(saved->name, name, sizeof(saved->name));
    saved->sequence = sequence;
    saved->sizeBytes = static_cast<uint32_t>(length);
    saved->meta.crcKnown = true;
    saved->meta.crc32 = crc;
    saved->meta.crcOffset = 0;
    saved->meta.capturedAtMs = capturedAtMs;
  }
  return finish(StorageResult::Ok);
}

StorageResult StorageManager::listImages(uint32_t afterSequence, StorageImageInfo* entries,
                                         size_t capacity, size_t& count, bool& more) {
  lastErrno_ = 0;
  count = 0;
  more = false;
  if (state_ != StorageState::Ready) {
    return finish(StorageResult::NotReady);
  }
  if (entries == nullptr || capacity == 0) {
    return finish(StorageResult::InvalidArgument);
  }
  if (capacity > kListScanLimit) {
    capacity = kListScanLimit;  // one page; more = true when images remain
  }

  DIR* dir = opendir(kImageDir);
  if (dir == nullptr) {
    const int err = errno;
    lastErrno_ = err;
    return isMediaErrno(err) ? failWithErrno(err) : finish(StorageResult::DirectoryError);
  }
  size_t filled = 0;
  bool overflow = false;
  int readError = 0;
  for (;;) {
    errno = 0;
    const struct dirent* entry = readdir(dir);
    if (entry == nullptr) {
      readError = errno;
      break;
    }
    if (entry->d_type == DT_DIR) {
      continue;
    }
    const uint32_t sequence = parseImageName(entry->d_name, kImageExt, true);
    if (sequence == 0 || sequence <= afterSequence) {
      continue;
    }
    if (filled == capacity) {
      overflow = true;  // at least one image beyond this page
    }
    StorageImageInfo info;
    formatImageName(info.name, sequence, kImageExt);
    info.sequence = sequence;
    info.sizeBytes = 0;
    insertSorted(entries, capacity, filled, info);
  }
  const int closeResult = closedir(dir);
  if (readError != 0) {
    return failWithErrno(readError);
  }
  if (closeResult != 0) {
    return failWithErrno(errno);
  }

  uint32_t ids[kListScanLimit];
  uint32_t sizes[kListScanLimit];
  StorageMediaMeta* metas[kListScanLimit];
  for (size_t i = 0; i < filled; ++i) {
    char path[kPathSize];
    buildPath(path, entries[i].name);
    struct stat st;
    if (stat(path, &st) != 0) {
      return failWithErrno(errno);
    }
    entries[i].sizeBytes = static_cast<uint32_t>(st.st_size);
    clearMeta(entries[i].meta);
    if (i < kListScanLimit) {
      ids[i] = entries[i].sequence;
      sizes[i] = entries[i].sizeBytes;
      metas[i] = &entries[i].meta;
    }
  }
  lookupMeta(MediaKind::Photo, ids, sizes, metas, filled < kListScanLimit ? filled : kListScanLimit);
  count = filled;
  more = overflow;
  return finish(StorageResult::Ok);
}

// One directory scan: the sequences of <prefix>nnnnnn<ext> below
// beforeSequence (0 = no limit), newest first, at most capacity of them.
StorageResult StorageManager::collectNewest(const char* prefix, const char* ext,
                                            uint32_t beforeSequence, uint32_t* sequences,
                                            size_t capacity, size_t& count, bool& more) {
  count = 0;
  more = false;
  DIR* dir = opendir(kImageDir);
  if (dir == nullptr) {
    const int err = errno;
    lastErrno_ = err;
    return isMediaErrno(err) ? failWithErrno(err) : finish(StorageResult::DirectoryError);
  }
  size_t filled = 0;
  bool overflow = false;
  int readError = 0;
  for (;;) {
    errno = 0;
    const struct dirent* entry = readdir(dir);
    if (entry == nullptr) {
      readError = errno;
      break;
    }
    if (entry->d_type == DT_DIR) {
      continue;
    }
    const uint32_t sequence = parseMediaName(entry->d_name, prefix, ext, true);
    if (sequence == 0 || (beforeSequence != 0 && sequence >= beforeSequence)) {
      continue;
    }
    if (filled == capacity) {
      overflow = true;  // at least one more beyond this page
    }
    insertDescending(sequences, capacity, filled, sequence);
  }
  const int closeResult = closedir(dir);
  if (readError != 0) {
    return failWithErrno(readError);
  }
  if (closeResult != 0) {
    return failWithErrno(errno);
  }
  count = filled;
  more = overflow;
  return StorageResult::Ok;
}

// One directory scan: the sequences of <prefix>nnnnnn<ext> above
// afterSequence, oldest first, at most capacity of them.
StorageResult StorageManager::collectOldest(const char* prefix, const char* ext,
                                            uint32_t afterSequence, uint32_t* sequences,
                                            size_t capacity, size_t& count, bool& more) {
  count = 0;
  more = false;
  DIR* dir = opendir(kImageDir);
  if (dir == nullptr) {
    const int err = errno;
    lastErrno_ = err;
    return isMediaErrno(err) ? failWithErrno(err) : finish(StorageResult::DirectoryError);
  }
  size_t filled = 0;
  bool overflow = false;
  int readError = 0;
  for (;;) {
    errno = 0;
    const struct dirent* entry = readdir(dir);
    if (entry == nullptr) {
      readError = errno;
      break;
    }
    if (entry->d_type == DT_DIR) {
      continue;  // VXMETA and any other directory
    }
    const uint32_t sequence = parseMediaName(entry->d_name, prefix, ext, true);
    if (sequence == 0 || sequence <= afterSequence) {
      continue;
    }
    if (filled == capacity) {
      overflow = true;
    }
    insertAscending(sequences, capacity, filled, sequence);
  }
  const int closeResult = closedir(dir);
  if (readError != 0) {
    return failWithErrno(readError);
  }
  if (closeResult != 0) {
    return failWithErrno(errno);
  }
  count = filled;
  more = overflow;
  return StorageResult::Ok;
}

StorageResult StorageManager::listImagesBefore(uint32_t beforeSequence, StorageImageInfo* entries,
                                               size_t capacity, size_t& count, bool& more) {
  lastErrno_ = 0;
  count = 0;
  more = false;
  if (state_ != StorageState::Ready) {
    return finish(StorageResult::NotReady);
  }
  if (entries == nullptr || capacity == 0) {
    return finish(StorageResult::InvalidArgument);
  }
  uint32_t sequences[kListScanLimit];
  const size_t limit = (capacity < kListScanLimit) ? capacity : kListScanLimit;
  size_t filled = 0;
  const StorageResult scan =
      collectNewest(kImagePrefix, kImageExt, beforeSequence, sequences, limit, filled, more);
  if (scan != StorageResult::Ok) {
    return scan;
  }
  uint32_t sizes[kListScanLimit];
  StorageMediaMeta* metas[kListScanLimit];
  for (size_t i = 0; i < filled; ++i) {
    StorageImageInfo& info = entries[i];
    formatImageName(info.name, sequences[i], kImageExt);
    info.sequence = sequences[i];
    char path[kPathSize];
    buildPath(path, info.name);
    struct stat st;
    if (stat(path, &st) != 0) {
      return failWithErrno(errno);
    }
    info.sizeBytes = static_cast<uint32_t>(st.st_size);
    clearMeta(info.meta);
    sizes[i] = info.sizeBytes;
    metas[i] = &info.meta;
  }
  lookupMeta(MediaKind::Photo, sequences, sizes, metas, filled);
  count = filled;
  return finish(StorageResult::Ok);
}

StorageResult StorageManager::listVideosBefore(uint32_t beforeSequence, StorageVideoInfo* entries,
                                               size_t capacity, size_t& count, bool& more) {
  lastErrno_ = 0;
  count = 0;
  more = false;
  if (state_ != StorageState::Ready) {
    return finish(StorageResult::NotReady);
  }
  if (entries == nullptr || capacity == 0) {
    return finish(StorageResult::InvalidArgument);
  }
  uint32_t sequences[kListScanLimit];
  const size_t limit = (capacity < kListScanLimit) ? capacity : kListScanLimit;
  size_t filled = 0;
  const StorageResult scan =
      collectNewest(kVideoPrefix, kVideoExt, beforeSequence, sequences, limit, filled, more);
  if (scan != StorageResult::Ok) {
    return scan;
  }
  return describeVideos(sequences, filled, entries, count);
}

StorageResult StorageManager::listVideosAfter(uint32_t afterSequence, StorageVideoInfo* entries,
                                              size_t capacity, size_t& count, bool& more) {
  lastErrno_ = 0;
  count = 0;
  more = false;
  if (state_ != StorageState::Ready) {
    return finish(StorageResult::NotReady);
  }
  if (entries == nullptr || capacity == 0) {
    return finish(StorageResult::InvalidArgument);
  }
  uint32_t sequences[kListScanLimit];
  const size_t limit = (capacity < kListScanLimit) ? capacity : kListScanLimit;
  size_t filled = 0;
  const StorageResult scan =
      collectOldest(kVideoPrefix, kVideoExt, afterSequence, sequences, limit, filled, more);
  if (scan != StorageResult::Ok) {
    return scan;
  }
  return describeVideos(sequences, filled, entries, count);
}

// Header metadata of each listed video (in the given order) and its
// MEDIA.IDX values. A file whose header does not parse is not listed.
StorageResult StorageManager::describeVideos(const uint32_t* sequences, size_t filled,
                                             StorageVideoInfo* entries, size_t& count) {
  uint32_t ids[kListScanLimit];
  uint32_t sizes[kListScanLimit];
  StorageMediaMeta* metas[kListScanLimit];
  size_t n = 0;
  for (size_t i = 0; i < filled && i < kListScanLimit; ++i) {
    StorageVideoInfo& info = entries[n];
    formatMediaName(info.name, kVideoPrefix, sequences[i], kVideoExt);
    info.sequence = sequences[i];
    char path[kPathSize];
    buildPath(path, info.name);
    const int fd = open(path, O_RDONLY);
    if (fd < 0) {
      return failWithErrno(errno);
    }
    uint8_t header[kAviHeaderSize];
    struct stat st;
    const bool statOk = fstat(fd, &st) == 0;
    const ssize_t got = statOk ? read(fd, header, sizeof(header)) : -1;
    const int err = errno;
    close(fd);
    if (!statOk || got < 0) {
      return failWithErrno(err);
    }
    AviInfo avi;
    if (static_cast<size_t>(got) != sizeof(header) || !aviParseHeader(header, sizeof(header), avi)) {
      continue;  // not one of our videos (or damaged): not listed
    }
    info.sizeBytes = static_cast<uint32_t>(st.st_size);
    info.width = avi.width;
    info.height = avi.height;
    info.frames = avi.frames;
    info.durationMs = static_cast<uint32_t>((static_cast<uint64_t>(avi.frames) * avi.microsPerFrame) / 1000u);
    clearMeta(info.meta);
    ids[n] = info.sequence;
    sizes[n] = info.sizeBytes;
    metas[n] = &info.meta;
    ++n;
  }
  lookupMeta(MediaKind::Video, ids, sizes, metas, n);
  count = n;
  return finish(StorageResult::Ok);
}

StorageResult StorageManager::readImageChunk(uint32_t sequence, uint32_t offset, uint8_t* buffer,
                                             size_t capacity, size_t& bytesRead,
                                             uint32_t& fileSize) {
  return readMediaChunk(kImagePrefix, kImageExt, sequence, offset, buffer, capacity, bytesRead,
                        fileSize);
}

StorageResult StorageManager::readVideoChunk(uint32_t sequence, uint32_t offset, uint8_t* buffer,
                                             size_t capacity, size_t& bytesRead,
                                             uint32_t& fileSize) {
  return readMediaChunk(kVideoPrefix, kVideoExt, sequence, offset, buffer, capacity, bytesRead,
                        fileSize);
}

StorageResult StorageManager::readMediaChunk(const char* prefix, const char* ext,
                                             uint32_t sequence, uint32_t offset, uint8_t* buffer,
                                             size_t capacity, size_t& bytesRead,
                                             uint32_t& fileSize) {
  lastErrno_ = 0;
  bytesRead = 0;
  fileSize = 0;
  if (state_ != StorageState::Ready) {
    return finish(StorageResult::NotReady);
  }
  if (sequence == 0 || sequence > kMaxSequence) {
    return finish(StorageResult::InvalidName);
  }
  if (buffer == nullptr || capacity == 0) {
    return finish(StorageResult::InvalidArgument);
  }
  char name[16];
  char path[kPathSize];
  formatMediaName(name, prefix, sequence, ext);
  buildPath(path, name);

  const int fd = open(path, O_RDONLY);
  if (fd < 0) {
    const int err = errno;
    if (err == ENOENT) {
      lastErrno_ = ENOENT;
      return finish(StorageResult::NotFound);
    }
    return failWithErrno(err);
  }
  struct stat st;
  if (fstat(fd, &st) != 0) {
    const int err = errno;
    close(fd);
    return failWithErrno(err);
  }
  if (!S_ISREG(st.st_mode)) {
    close(fd);
    return finish(StorageResult::NotFound);
  }
  fileSize = static_cast<uint32_t>(st.st_size);
  if (offset > fileSize) {
    close(fd);
    return finish(StorageResult::InvalidArgument);
  }
  if (offset != 0 && lseek(fd, static_cast<off_t>(offset), SEEK_SET) < 0) {
    const int err = errno;
    close(fd);
    return failWithErrno(err);
  }
  size_t done = 0;
  while (done < capacity) {
    const ssize_t n = read(fd, buffer + done, capacity - done);
    if (n < 0) {
      const int err = errno;
      close(fd);
      bytesRead = 0;
      return failWithErrno(err);
    }
    if (n == 0) {
      break;  // end of file
    }
    done += static_cast<size_t>(n);
  }
  close(fd);  // read-only: nothing to flush
  bytesRead = done;
  return finish(StorageResult::Ok);
}

// ---- Video recording ----

bool StorageManager::recording() const {
  return videoFd_ >= 0;
}

// Writes all bytes (in kWriteChunk pieces). A full card shows as a short
// write: InsufficientSpace.
StorageResult StorageManager::writeAll(int fd, const uint8_t* data, size_t length) {
  size_t done = 0;
  while (done < length) {
    const size_t remaining = length - done;
    const size_t chunk = (remaining < kWriteChunk) ? remaining : kWriteChunk;
    const ssize_t written = write(fd, data + done, chunk);
    if (written < 0) {
      return failWithErrno(errno);
    }
    if (written == 0) {
      lastErrno_ = ENOSPC;
      return finish(StorageResult::InsufficientSpace);
    }
    done += static_cast<size_t>(written);
  }
  return StorageResult::Ok;
}

void StorageManager::closeVideoFile() {
  if (videoFd_ >= 0) {
    close(videoFd_);
    videoFd_ = -1;
  }
}

// Ends a failed recording: the temporary file is removed (or counted), the
// original result is kept.
StorageResult StorageManager::failVideo(StorageResult result) {
  abortVideo();
  return finish(result);
}

void StorageManager::abortVideo() {
  if (videoFd_ < 0) {
    return;
  }
  closeVideoFile();
  char tempName[16];
  char tempPath[kPathSize];
  formatMediaName(tempName, kVideoPrefix, videoSequence_, kTempExt);
  buildPath(tempPath, tempName);
  removeTemp(tempPath);
  videoFrames_ = 0;
}

StorageResult StorageManager::beginVideo(uint16_t width, uint16_t height, uint64_t capturedAtMs) {
  lastErrno_ = 0;
  if (state_ != StorageState::Ready) {
    return finish(StorageResult::NotReady);
  }
  if (videoFd_ >= 0 || width == 0 || height == 0) {
    return finish(StorageResult::InvalidArgument);
  }
  if (capacityKnown_ && freeBytes_ < kMinFreeForVideo) {
    return finish(StorageResult::InsufficientSpace);
  }
  // First free final name from nextVideoSequence_ (as for photos).
  uint32_t sequence = nextVideoSequence_;
  for (uint32_t skipped = 0;; ++skipped) {
    if (sequence == 0 || sequence > kMaxSequence) {
      return finish(StorageResult::SequenceExhausted);
    }
    char name[16];
    char path[kPathSize];
    formatMediaName(name, kVideoPrefix, sequence, kVideoExt);
    buildPath(path, name);
    struct stat st;
    if (stat(path, &st) != 0) {
      if (errno != ENOENT) {
        return failWithErrno(errno);
      }
      break;
    }
    if (skipped + 1 >= kMaxCollisionSkips) {
      lastErrno_ = EEXIST;
      return finish(StorageResult::IoError);
    }
    ++sequence;
  }
  char tempName[16];
  char tempPath[kPathSize];
  formatMediaName(tempName, kVideoPrefix, sequence, kTempExt);
  buildPath(tempPath, tempName);
  if (unlink(tempPath) != 0 && errno != ENOENT) {
    return failWithErrno(errno);
  }
  const int fd = open(tempPath, O_WRONLY | O_CREAT | O_EXCL, 0666);
  if (fd < 0) {
    return failWithErrno(errno);
  }
  videoFd_ = fd;
  videoSequence_ = sequence;
  videoWidth_ = width;
  videoHeight_ = height;
  videoFrames_ = 0;
  videoMoviBytes_ = 0;
  videoMaxFrame_ = 0;
  videoCrc_ = crc32Begin();  // over everything written after the header
  videoCapturedAtMs_ = capturedAtMs;
  AviInfo placeholder = {width, height, 0, 0, 0, 0};
  uint8_t header[kAviHeaderSize];
  aviWriteHeader(placeholder, header);
  const StorageResult written = writeAll(fd, header, sizeof(header));
  if (written != StorageResult::Ok) {
    return failVideo(written);
  }
  return finish(StorageResult::Ok);
}

StorageResult StorageManager::appendVideoFrame(const uint8_t* jpeg, size_t length) {
  lastErrno_ = 0;
  if (videoFd_ < 0 || state_ != StorageState::Ready) {
    return finish(StorageResult::NotReady);
  }
  if (jpeg == nullptr || length < 2 || jpeg[0] != 0xFF || jpeg[1] != 0xD8) {
    return finish(StorageResult::NotJpeg);  // the recording continues without it
  }
  const uint32_t span = aviChunkSpan(static_cast<uint32_t>(length));
  if (length > kMaxVideoBytes || videoFrames_ >= kMaxVideoFrames ||
      static_cast<uint64_t>(videoMoviBytes_) + span > kMaxVideoBytes) {
    return finish(StorageResult::LimitReached);
  }
  uint8_t chunk[kAviChunkHeaderSize];
  aviWriteChunkHeader(static_cast<uint32_t>(length), chunk);
  StorageResult r = writeAll(videoFd_, chunk, sizeof(chunk));
  if (r == StorageResult::Ok) {
    r = writeAll(videoFd_, jpeg, length);
  }
  if (r == StorageResult::Ok && (length & 1u) != 0) {
    const uint8_t pad = 0;
    r = writeAll(videoFd_, &pad, 1);
  }
  if (r != StorageResult::Ok) {
    return failVideo(r);
  }
  // Exactly the bytes just written: chunk header, frame, pad byte.
  videoCrc_ = crc32Update(videoCrc_, chunk, sizeof(chunk));
  videoCrc_ = crc32Update(videoCrc_, jpeg, length);
  if ((length & 1u) != 0) {
    const uint8_t pad = 0;
    videoCrc_ = crc32Update(videoCrc_, &pad, 1);
  }
  videoIndex_[videoFrames_][0] = videoMoviBytes_ + 4;  // from the 'movi' FOURCC
  videoIndex_[videoFrames_][1] = static_cast<uint32_t>(length);
  ++videoFrames_;
  videoMoviBytes_ += span;
  if (length > videoMaxFrame_) {
    videoMaxFrame_ = static_cast<uint32_t>(length);
  }
  return finish(StorageResult::Ok);
}

StorageResult StorageManager::finishVideo(uint32_t durationMs, StorageVideoInfo* saved) {
  lastErrno_ = 0;
  if (videoFd_ < 0) {
    return finish(StorageResult::NotReady);
  }
  if (videoFrames_ == 0) {
    return failVideo(StorageResult::InvalidArgument);  // nothing recorded: no file
  }
  // Index: header, then the entries in small batches.
  uint8_t ih[kAviChunkHeaderSize];
  aviWriteIndexHeader(videoFrames_, ih);
  StorageResult r = writeAll(videoFd_, ih, sizeof(ih));
  if (r == StorageResult::Ok) {
    videoCrc_ = crc32Update(videoCrc_, ih, sizeof(ih));
  }
  uint8_t batch[32 * kAviIndexEntrySize];
  for (uint32_t i = 0; r == StorageResult::Ok && i < videoFrames_;) {
    size_t used = 0;
    for (; i < videoFrames_ && used < sizeof(batch); ++i) {
      uint8_t entry[kAviIndexEntrySize];
      aviWriteIndexEntry(videoIndex_[i][0], videoIndex_[i][1], entry);
      memcpy(batch + used, entry, sizeof(entry));
      used += sizeof(entry);
    }
    r = writeAll(videoFd_, batch, used);
    if (r == StorageResult::Ok) {
      videoCrc_ = crc32Update(videoCrc_, batch, used);
    }
  }
  if (r != StorageResult::Ok) {
    return failVideo(r);
  }
  // Header with the real values.
  AviInfo info;
  info.width = videoWidth_;
  info.height = videoHeight_;
  info.frames = videoFrames_;
  info.microsPerFrame =
      static_cast<uint32_t>((static_cast<uint64_t>(durationMs) * 1000u) / videoFrames_);
  info.maxFrameBytes = videoMaxFrame_;
  info.moviBytes = videoMoviBytes_;
  uint8_t header[kAviHeaderSize];
  aviWriteHeader(info, header);
  if (lseek(videoFd_, 0, SEEK_SET) != 0) {
    return failVideo(failWithErrno(errno));
  }
  r = writeAll(videoFd_, header, sizeof(header));
  if (r != StorageResult::Ok) {
    return failVideo(r);
  }
  if (fsync(videoFd_) != 0) {
    const int err = errno;
    return failVideo(failWithErrno(err));
  }
  const int fd = videoFd_;
  videoFd_ = -1;
  if (close(fd) != 0) {
    const int err = errno;
    char tempName[16];
    char tempPath[kPathSize];
    formatMediaName(tempName, kVideoPrefix, videoSequence_, kTempExt);
    buildPath(tempPath, tempName);
    removeTemp(tempPath);
    return failWithErrno(err);
  }
  char tempName[16];
  char tempPath[kPathSize];
  char name[16];
  char finalPath[kPathSize];
  formatMediaName(tempName, kVideoPrefix, videoSequence_, kTempExt);
  buildPath(tempPath, tempName);
  formatMediaName(name, kVideoPrefix, videoSequence_, kVideoExt);
  buildPath(finalPath, name);
  const uint64_t expected = aviFileSize(info.frames, info.moviBytes);
  struct stat st;
  if (stat(tempPath, &st) != 0) {
    const int err = errno;
    removeTemp(tempPath);
    return failWithErrno(err);
  }
  if (!S_ISREG(st.st_mode) || static_cast<uint64_t>(st.st_size) != expected) {
    removeTemp(tempPath);
    return finish(StorageResult::VerifyFailed);
  }
  if (rename(tempPath, finalPath) != 0) {
    const int err = errno;
    removeTemp(tempPath);
    return failWithErrno(err);
  }
  nextVideoSequence_ = videoSequence_ + 1;
  if (videoCountKnown_) {
    saturatingIncrement(videoCount_);
  }
  // The header (bytes 0..kVideoCrcOffset-1) was rewritten above and is not
  // covered; the client checks it by parsing the AVI.
  const uint32_t crc = crc32End(videoCrc_);
  MediaIndexRecord record;
  record.kind = MediaKind::Video;
  record.id = videoSequence_;
  record.sizeBytes = static_cast<uint32_t>(expected);
  record.crc32 = crc;
  record.crcOffset = kVideoCrcOffset;
  record.capturedAtMs = videoCapturedAtMs_;
  record.bootId = bootId_;
  appendIndex(record);  // after the verified rename; a failure is only counted
  refreshCapacity();
  if (saved != nullptr) {
    saved->meta.crcKnown = true;
    saved->meta.crc32 = crc;
    saved->meta.crcOffset = kVideoCrcOffset;
    saved->meta.capturedAtMs = videoCapturedAtMs_;
    memcpy(saved->name, name, sizeof(saved->name));
    saved->sequence = videoSequence_;
    saved->sizeBytes = static_cast<uint32_t>(expected);
    saved->width = info.width;
    saved->height = info.height;
    saved->frames = info.frames;
    saved->durationMs = durationMs;
  }
  videoFrames_ = 0;
  return finish(StorageResult::Ok);
}

StorageResult StorageManager::getImageInfo(const char* name, StorageImageInfo& info) {
  lastErrno_ = 0;
  if (state_ != StorageState::Ready) {
    return finish(StorageResult::NotReady);
  }
  const uint32_t sequence = parseImageName(name, kImageExt, false);
  if (sequence == 0) {
    return finish(StorageResult::InvalidName);
  }
  char path[kPathSize];
  buildPath(path, name);
  struct stat st;
  if (stat(path, &st) != 0) {
    if (errno == ENOENT) {
      lastErrno_ = ENOENT;
      return finish(StorageResult::NotFound);
    }
    return failWithErrno(errno);
  }
  if (S_ISDIR(st.st_mode)) {
    return finish(StorageResult::NotFound);  // not an image file
  }
  formatImageName(info.name, sequence, kImageExt);
  info.sequence = sequence;
  info.sizeBytes = static_cast<uint32_t>(st.st_size);
  clearMeta(info.meta);  // not looked up here
  return finish(StorageResult::Ok);
}

StorageResult StorageManager::deleteImage(const char* name) {
  lastErrno_ = 0;
  if (state_ != StorageState::Ready) {
    return finish(StorageResult::NotReady);
  }
  if (parseImageName(name, kImageExt, false) == 0) {
    return finish(StorageResult::InvalidName);
  }
  char path[kPathSize];
  buildPath(path, name);
  struct stat st;
  if (stat(path, &st) != 0) {
    if (errno == ENOENT) {
      lastErrno_ = ENOENT;
      return finish(StorageResult::NotFound);
    }
    return failWithErrno(errno);
  }
  if (S_ISDIR(st.st_mode)) {
    return finish(StorageResult::NotFound);  // never removes a directory
  }
  if (unlink(path) != 0) {
    return failWithErrno(errno);
  }
  if (imageCountKnown_ && imageCount_ > 0) {
    --imageCount_;
  }
  refreshCapacity();
  return finish(StorageResult::Ok);
}

StorageStatus StorageManager::status() const {
  StorageStatus s;
  s.state = state_;
  s.cardType = cardType_;
  s.lastResult = lastResult_;
  s.lastErrno = lastErrno_;
  s.capacityKnown = capacityKnown_;
  s.totalBytes = capacityKnown_ ? totalBytes_ : 0;
  s.freeBytes = capacityKnown_ ? freeBytes_ : 0;
  s.imageCountKnown = imageCountKnown_;
  s.imageCount = imageCountKnown_ ? imageCount_ : 0;
  s.nextSequence = (state_ == StorageState::Ready) ? nextSequence_ : 0;
  memcpy(s.lastSavedName, lastSavedName_, sizeof(s.lastSavedName));
  s.tempCleanupFailures = tempCleanupFailures_;
  s.videoCountKnown = videoCountKnown_;
  s.videoCount = videoCountKnown_ ? videoCount_ : 0;
  s.recording = videoFd_ >= 0;
  s.recordingFrames = videoFrames_;
  s.metadataReady = metadataReady_;
  s.cardIdKnown = cardIdKnown_;
  memcpy(s.cardId, cardId_, sizeof(s.cardId));
  if (!cardIdKnown_) {
    s.cardId[0] = '\0';
  }
  s.metadataErrors = metadataErrors_;
  s.indexInvalidLines = indexInvalidLines_;
  return s;
}

StorageResult StorageManager::finish(StorageResult result) {
  lastResult_ = result;
  return result;
}

// EIO/ENODEV (FatFs disk error / drive not ready, per the ESP-IDF FatFs errno
// mapping) mean the card itself failed or went away: state MediaError until
// end() + begin(). ENOSPC means full. Everything else is IoError.
StorageResult StorageManager::failWithErrno(int err) {
  lastErrno_ = err;
  if (isMediaErrno(err)) {
    enterMediaError();
    return finish(StorageResult::MediaError);
  }
  if (err == ENOSPC) {
    return finish(StorageResult::InsufficientSpace);
  }
  return finish(StorageResult::IoError);
}

// One pass over /sd/VISIONX: highest sequence and number of images (names in
// any letter case), and stale temporary files from interrupted saves, removed
// afterwards (not while the directory is being read).
StorageResult StorageManager::scanDirectory() {
  DIR* dir = opendir(kImageDir);
  if (dir == nullptr) {
    lastErrno_ = errno;
    return isMediaErrno(lastErrno_) ? StorageResult::MediaError : StorageResult::DirectoryError;
  }
  uint32_t highest = 0;
  uint32_t count = 0;
  uint32_t highestVideo = 0;
  uint32_t videos = 0;
  uint32_t stale[kMaxTempCleanup];
  const char* stalePrefix[kMaxTempCleanup];
  size_t staleCount = 0;
  int readError = 0;
  for (;;) {
    errno = 0;
    const struct dirent* entry = readdir(dir);
    if (entry == nullptr) {
      readError = errno;
      break;
    }
    if (entry->d_type == DT_DIR) {
      continue;
    }
    const uint32_t sequence = parseImageName(entry->d_name, kImageExt, true);
    if (sequence != 0) {
      saturatingIncrement(count);
      if (sequence > highest) {
        highest = sequence;
      }
      continue;
    }
    const uint32_t video = parseMediaName(entry->d_name, kVideoPrefix, kVideoExt, true);
    if (video != 0) {
      saturatingIncrement(videos);
      if (video > highestVideo) {
        highestVideo = video;
      }
      continue;
    }
    // Temporary files of interrupted photo saves and video recordings.
    const uint32_t tempSequence = parseImageName(entry->d_name, kTempExt, true);
    const uint32_t tempVideo = parseMediaName(entry->d_name, kVideoPrefix, kTempExt, true);
    if ((tempSequence != 0 || tempVideo != 0) && staleCount < kMaxTempCleanup) {
      stale[staleCount] = (tempSequence != 0) ? tempSequence : tempVideo;
      stalePrefix[staleCount] = (tempSequence != 0) ? kImagePrefix : kVideoPrefix;
      ++staleCount;
    }
  }
  const int closeResult = closedir(dir);
  if (readError != 0 || closeResult != 0) {
    lastErrno_ = (readError != 0) ? readError : errno;
    return isMediaErrno(lastErrno_) ? StorageResult::MediaError : StorageResult::DirectoryError;
  }

  // The directory is closed here. Ordinary removal failures are counted; a
  // card error stops the scan (begin() then unmounts).
  for (size_t i = 0; i < staleCount; ++i) {
    char tempName[16];
    char tempPath[kPathSize];
    formatMediaName(tempName, stalePrefix[i], stale[i], kTempExt);
    buildPath(tempPath, tempName);
    const int err = removeTemp(tempPath);
    if (isMediaErrno(err)) {
      lastErrno_ = err;
      return StorageResult::MediaError;
    }
  }
  imageCount_ = count;
  imageCountKnown_ = true;
  nextSequence_ = highest + 1;  // kMaxSequence + 1 means exhausted
  videoCount_ = videos;
  videoCountKnown_ = true;
  nextVideoSequence_ = highestVideo + 1;
  return StorageResult::Ok;
}

// Filesystem figures from FatFs (f_getfree via the SD library); cluster-rounded,
// so a file may need slightly more than its byte size. The SD library returns
// 0 on failure, and a mounted volume with the VISIONX directory always has
// used clusters, so 0 from either call (or used > total) means unknown.
void StorageManager::refreshCapacity() {
  const uint64_t total = SD.totalBytes();
  const uint64_t used = SD.usedBytes();
  if (total == 0 || used == 0 || used > total) {
    capacityKnown_ = false;
    totalBytes_ = 0;
    freeBytes_ = 0;
    return;
  }
  capacityKnown_ = true;
  totalBytes_ = total;
  freeBytes_ = total - used;
}

void StorageManager::unmount() {
  closeVideoFile();  // a recording in progress is lost; its .tmp is removed at the next mount
  if (mounted_) {
    SD.end();  // unmounts FatFs, unregisters /sd, releases the card (no result)
    gSdSpi.end();
    mounted_ = false;
  }
  clearMountState();
}

void StorageManager::clearMountState() {
  state_ = StorageState::NotMounted;
  cardType_ = StorageCardType::None;
  invalidateMountData();
}

// Mount-specific cached values that can no longer be trusted. The cumulative
// tempCleanupFailures_ counter is kept.
void StorageManager::invalidateMountData() {
  capacityKnown_ = false;
  totalBytes_ = 0;
  freeBytes_ = 0;
  imageCountKnown_ = false;
  imageCount_ = 0;
  nextSequence_ = 0;
  memset(lastSavedName_, 0, sizeof(lastSavedName_));
  videoCountKnown_ = false;
  videoCount_ = 0;
  nextVideoSequence_ = 0;
  videoFrames_ = 0;
  metadataReady_ = false;
  cardIdKnown_ = false;
  memset(cardId_, 0, sizeof(cardId_));
  indexNeedsNewline_ = false;
}

// The card failed while mounted: the filesystem stays mounted (and owned)
// until end(); only the cached data is invalidated. lastResult_/lastErrno_ are
// left to the caller.
void StorageManager::enterMediaError() {
  closeVideoFile();
  state_ = StorageState::MediaError;
  invalidateMountData();
}

// Creates the temporary file exclusively, writes all bytes, syncs and closes
// it. On any failure the descriptor is closed and the temporary file removed
// (a removal failure is counted in tempCleanupFailures_).
StorageResult StorageManager::writeTempFile(const char* tempPath, const uint8_t* data,
                                            size_t length) {
  const int fd = open(tempPath, O_WRONLY | O_CREAT | O_EXCL, 0666);
  if (fd < 0) {
    return failWithErrno(errno);
  }
  size_t done = 0;
  while (done < length) {
    const size_t remaining = length - done;
    const size_t chunk = (remaining < kWriteChunk) ? remaining : kWriteChunk;
    const ssize_t written = write(fd, data + done, chunk);
    if (written < 0) {
      const int err = errno;
      close(fd);
      removeTemp(tempPath);
      return failWithErrno(err);
    }
    if (written == 0) {
      // FatFs reports a full volume as a short write without an error.
      close(fd);
      removeTemp(tempPath);
      lastErrno_ = ENOSPC;
      return finish(StorageResult::InsufficientSpace);
    }
    done += static_cast<size_t>(written);
  }
  if (fsync(fd) != 0) {
    const int err = errno;
    close(fd);
    removeTemp(tempPath);
    return failWithErrno(err);
  }
  if (close(fd) != 0) {
    const int err = errno;
    removeTemp(tempPath);
    return failWithErrno(err);
  }
  // Read back what the filesystem recorded: a regular file of exactly length
  // bytes. (Confirms the directory entry and size, not the data on the card.)
  struct stat st;
  if (stat(tempPath, &st) != 0) {
    const int err = errno;
    removeTemp(tempPath);
    return failWithErrno(err);
  }
  if (!S_ISREG(st.st_mode) || static_cast<uint64_t>(st.st_size) != length) {
    removeTemp(tempPath);
    return finish(StorageResult::VerifyFailed);
  }
  return StorageResult::Ok;
}

// Removes a temporary file. Returns 0 if it is gone (or was never there),
// otherwise the errno, after counting the failure. A card error also enters
// MediaError (cached data invalidated); lastResult_/lastErrno_ are not
// touched, so the caller's original error is preserved.
int StorageManager::removeTemp(const char* tempPath) {
  if (unlink(tempPath) == 0) {
    return 0;
  }
  const int err = errno;
  if (err == ENOENT) {
    return 0;
  }
  saturatingIncrement(tempCleanupFailures_);
  if (isMediaErrno(err)) {
    enterMediaError();
  }
  return err;
}

// ---- Protocol v2 metadata (VXMETA) ----

// Called by begin() once the media directory is scanned. Creates VXMETA if
// missing, loads (or creates once) CARD.ID, and reads MEDIA.IDX for the
// highest IDs it has recorded. Any problem other than a card error only
// leaves the metadata unavailable (IDs then follow the files alone): the
// media on the card stay usable. A card error (EIO/ENODEV) fails the mount.
StorageResult StorageManager::openMetadata(uint32_t& photoHighWater, uint32_t& videoHighWater) {
  photoHighWater = 0;
  videoHighWater = 0;
  metadataReady_ = false;
  cardIdKnown_ = false;
  indexNeedsNewline_ = false;
  indexInvalidLines_ = 0;

  struct stat st;
  if (stat(kMetaDir, &st) == 0) {
    if (!S_ISDIR(st.st_mode)) {
      saturatingIncrement(metadataErrors_);  // a file named VXMETA: left alone
      return StorageResult::Ok;
    }
  } else {
    int err = errno;
    if (err == ENOENT) {
      err = (mkdir(kMetaDir, 0777) == 0) ? 0 : errno;
    }
    if (err != 0) {
      saturatingIncrement(metadataErrors_);
      if (isMediaErrno(err)) {
        lastErrno_ = err;
        return StorageResult::MediaError;
      }
      return StorageResult::Ok;
    }
  }
  metadataReady_ = true;
  loadCardId();

  const int fd = open(kIndexPath, O_RDONLY);
  if (fd < 0) {
    const int err = errno;
    if (err == ENOENT) {
      return StorageResult::Ok;  // nothing recorded yet on this card
    }
    saturatingIncrement(metadataErrors_);
    metadataReady_ = false;
    if (isMediaErrno(err)) {
      lastErrno_ = err;
      return StorageResult::MediaError;
    }
    return StorageResult::Ok;
  }
  MediaHighWater high = {0, 0};
  MediaIndexParser parser(&MediaHighWater::note, &high);
  uint8_t block[kIndexReadBlock];
  int readError = 0;
  for (;;) {
    const ssize_t n = read(fd, block, sizeof(block));
    if (n < 0) {
      readError = errno;
      break;
    }
    if (n == 0) {
      break;
    }
    parser.feed(block, static_cast<size_t>(n));
  }
  close(fd);
  parser.finish();
  if (readError != 0) {
    // An index that cannot be read completely could hide a high-water mark:
    // no more lines are appended to it this mount, and IDs follow the files.
    saturatingIncrement(metadataErrors_);
    metadataReady_ = false;
    if (isMediaErrno(readError)) {
      lastErrno_ = readError;
      return StorageResult::MediaError;
    }
    return StorageResult::Ok;
  }
  indexInvalidLines_ = parser.invalidLines();
  indexNeedsNewline_ = parser.tornTail();
  photoHighWater = high.photo;
  videoHighWater = high.video;
  return StorageResult::Ok;
}

// CARD.ID: read it, or create it once (temporary file, sync, then a rename
// that fails if CARD.ID appeared meanwhile). An existing but unreadable or
// malformed CARD.ID is never replaced: cardId stays unknown.
void StorageManager::loadCardId() {
  char buffer[kCardIdLength + 2];
  int fd = open(kCardIdPath, O_RDONLY);
  if (fd >= 0) {
    const ssize_t n = read(fd, buffer, sizeof(buffer));
    close(fd);
    if (n > 0 && parseCardId(buffer, static_cast<size_t>(n), cardId_)) {
      cardIdKnown_ = true;
    } else {
      saturatingIncrement(metadataErrors_);
    }
    return;
  }
  if (errno != ENOENT) {
    saturatingIncrement(metadataErrors_);
    return;
  }
  // First use of this card. esp_random(): hardware RNG; before the radio
  // runs ESP-IDF calls its output pseudo-random, which is enough for an
  // identifier that is never a secret.
  char id[kCardIdLength + 1];
  formatCardId(esp_random(), esp_random(), id);
  unlink(kCardIdTemp);  // a leftover of an interrupted creation
  fd = open(kCardIdTemp, O_WRONLY | O_CREAT | O_EXCL, 0666);
  if (fd < 0) {
    saturatingIncrement(metadataErrors_);
    return;
  }
  char line[kCardIdLength + 1];
  memcpy(line, id, kCardIdLength);
  line[kCardIdLength] = '\n';
  const bool written = write(fd, line, sizeof(line)) == static_cast<ssize_t>(sizeof(line)) &&
                       fsync(fd) == 0;
  const bool closed = close(fd) == 0;
  if (!written || !closed || rename(kCardIdTemp, kCardIdPath) != 0) {
    unlink(kCardIdTemp);
    saturatingIncrement(metadataErrors_);
    return;
  }
  memcpy(cardId_, id, sizeof(cardId_));
  cardIdKnown_ = true;
}

// One line at the end of MEDIA.IDX (created on first use), synced. Never
// rewrites earlier lines. After a torn last line a '\n' is written first, so
// the torn fragment stays a separate (ignored) line.
void StorageManager::appendIndex(const MediaIndexRecord& record) {
  if (!metadataReady_) {
    return;
  }
  char line[kMediaIndexLineMax + 1];
  const size_t length = formatMediaIndexLine(record, line);
  if (length == 0) {
    saturatingIncrement(metadataErrors_);
    return;
  }
  const int fd = open(kIndexPath, O_WRONLY | O_CREAT, 0666);
  if (fd < 0) {
    saturatingIncrement(metadataErrors_);
    return;
  }
  bool ok = lseek(fd, 0, SEEK_END) >= 0;
  if (ok && indexNeedsNewline_) {
    const char newline = '\n';
    ok = write(fd, &newline, 1) == 1;
    if (ok) {
      indexNeedsNewline_ = false;
    }
  }
  if (ok) {
    const ssize_t n = write(fd, line, length);
    ok = (n == static_cast<ssize_t>(length));
    if (!ok && n != 0) {
      indexNeedsNewline_ = true;  // a partial line: the next one starts fresh
    }
  }
  if (ok) {
    ok = fsync(fd) == 0;
  }
  if (close(fd) != 0) {
    ok = false;
  }
  if (!ok) {
    saturatingIncrement(metadataErrors_);
  }
}

// One pass over MEDIA.IDX for a listing page (at most kListScanLimit
// entries). Entries without a matching line keep crcKnown = false. A read
// problem only leaves the values unknown; the listing itself is unaffected.
void StorageManager::lookupMeta(MediaKind kind, const uint32_t* ids, const uint32_t* sizes,
                                StorageMediaMeta* const* metas, size_t count) {
  if (!metadataReady_ || count == 0) {
    return;
  }
  const int fd = open(kIndexPath, O_RDONLY);
  if (fd < 0) {
    if (errno != ENOENT) {
      saturatingIncrement(metadataErrors_);
    }
    return;
  }
  MetaLookup lookup = {kind, ids, sizes, metas, count};
  MediaIndexParser parser(&MetaLookup::visit, &lookup);
  uint8_t block[kIndexReadBlock];
  for (;;) {
    const ssize_t n = read(fd, block, sizeof(block));
    if (n < 0) {
      saturatingIncrement(metadataErrors_);
      break;
    }
    if (n == 0) {
      break;
    }
    parser.feed(block, static_cast<size_t>(n));
  }
  close(fd);
  parser.finish();
}

}  // namespace visionx

#endif  // ARDUINO_ARCH_ESP32
