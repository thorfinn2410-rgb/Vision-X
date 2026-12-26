#include "DisplayManager.h"

#include <string.h>

namespace visionx {

// Out-of-class definitions for the class constants (required in C++11 if they
// are ever odr-used).
constexpr size_t DisplayManager::kStartupDetailLength;
constexpr size_t DisplayManager::kStatusNoteLength;
constexpr size_t DisplayManager::kMessageLines;
constexpr size_t DisplayManager::kErrorTextLines;
constexpr size_t DisplayManager::kTextLines;
constexpr size_t DisplayManager::kTextPageLines;
constexpr size_t DisplayManager::kMaxTextPages;
constexpr uint32_t DisplayManager::kTextPageMs;
constexpr size_t DisplayManager::kMaxBitmapPages;
constexpr uint32_t DisplayManager::kRecoveryMinMs;
constexpr uint32_t DisplayManager::kRecoveryMaxMs;

namespace {

typedef char FrameLine[kDisplayLineLength + 1];

const char kProductName[] = "VisionX V1";
const char kStartupLabel[] = "Starting...";
const char kErrorHeading[] = "ERROR";

// Printable ASCII is kept; everything else becomes '?'.
char sanitize(char c) {
  const unsigned char u = static_cast<unsigned char>(c);
  return (u >= 0x20 && u <= 0x7E) ? c : '?';
}

// ASCII stand-ins for characters the 5x7 font lacks (see foldText()).
struct Fold {
  uint16_t codePoint;
  const char* ascii;
};
const Fold kFolds[] = {
    {0x00A0, " "},   {0x00A1, "!"},   {0x00A9, "(c)"}, {0x00AB, "\""},  {0x00AE, "(R)"},
    {0x00B0, "deg"}, {0x00B7, "."},   {0x00BB, "\""},  {0x00BF, "?"},   {0x00C6, "AE"},
    {0x00C7, "C"},   {0x00D0, "D"},   {0x00D1, "N"},   {0x00D7, "x"},   {0x00D8, "O"},
    {0x00DD, "Y"},   {0x00DE, "Th"},  {0x00DF, "ss"},  {0x00E6, "ae"},  {0x00E7, "c"},
    {0x00F0, "d"},   {0x00F1, "n"},   {0x00F7, "/"},   {0x00F8, "o"},   {0x00FD, "y"},
    {0x00FE, "th"},  {0x00FF, "y"},   {0x2010, "-"},   {0x2011, "-"},   {0x2012, "-"},
    {0x2013, "-"},   {0x2014, "-"},   {0x2015, "-"},   {0x2018, "'"},   {0x2019, "'"},
    {0x201A, "'"},   {0x201B, "'"},   {0x201C, "\""},  {0x201D, "\""},  {0x201E, "\""},
    {0x2022, "*"},   {0x2026, "..."}, {0x2032, "'"},   {0x2033, "\""},  {0x20AC, "EUR"},
    {0x20B9, "Rs"},  {0x2122, "TM"},  {0x2212, "-"},
};

// Base letters for U+00C0-U+00FF ('\0': no plain base, see kFolds).
const char kLatin1Base[] =
    "AAAAAA\0CEEEEIIII\0NOOOOO\0\0UUUUY\0\0"   // U+00C0-U+00DF
    "aaaaaa\0ceeeeiiii\0nooooo\0\0uuuuy\0y";    // U+00E0-U+00FF
static_assert(sizeof(kLatin1Base) == 65, "one entry per code point U+00C0-U+00FF");

// Marks that combine with the previous character: dropped, so a syllable
// shows as one '?' rather than several.
bool isCombiningMark(uint32_t cp) {
  return (cp >= 0x0300 && cp <= 0x036F) ||                       // Latin diacritics
         (cp >= 0x0900 && cp <= 0x0903) || (cp >= 0x093A && cp <= 0x094F) ||
         (cp >= 0x0951 && cp <= 0x0957) || (cp >= 0x0962 && cp <= 0x0963) ||  // Devanagari
         (cp >= 0x0C00 && cp <= 0x0C04) || (cp >= 0x0C3C && cp <= 0x0C56) ||
         (cp >= 0x0C62 && cp <= 0x0C63) ||                       // Telugu
         cp == 0x200C || cp == 0x200D || cp == 0xFE0F;           // joiners, emoji variation
}

// Decodes one UTF-8 sequence at s (bytes available: avail). Returns its
// length, or 0 if it is malformed (overlong, surrogate, out of range, cut).
size_t decodeUtf8(const unsigned char* s, size_t avail, uint32_t& cp) {
  const unsigned char b = s[0];
  size_t len = 0;
  uint32_t min = 0;
  if (b >= 0xC2 && b <= 0xDF) {
    len = 2;
    cp = b & 0x1F;
    min = 0x80;
  } else if (b >= 0xE0 && b <= 0xEF) {
    len = 3;
    cp = b & 0x0F;
    min = 0x800;
  } else if (b >= 0xF0 && b <= 0xF4) {
    len = 4;
    cp = b & 0x07;
    min = 0x10000;
  } else {
    return 0;
  }
  if (avail < len) {
    return 0;
  }
  for (size_t i = 1; i < len; ++i) {
    if ((s[i] & 0xC0) != 0x80) {
      return 0;
    }
    cp = (cp << 6) | (s[i] & 0x3F);
  }
  if (cp < min || cp > 0x10FFFF || (cp >= 0xD800 && cp <= 0xDFFF)) {
    return 0;
  }
  return len;
}

// Copies up to `maxLength` characters of `src` into `dst` (which holds
// maxLength + 1 bytes) and terminates it. Reads at most maxLength + 1 bytes of
// `src`. Returns true if `src` is longer than maxLength.
bool copyLine(char* dst, size_t maxLength, const char* src) {
  size_t i = 0;
  while (i < maxLength && src[i] != '\0') {
    dst[i] = sanitize(src[i]);
    ++i;
  }
  dst[i] = '\0';
  return src[i] != '\0';
}

// Fills `count` lines from `src`, starting a new line on '\n' and after every
// kDisplayLineLength characters. Every line is terminated; unused lines are
// empty. Returns true if `src` does not fit.
//
// Progress: every iteration either consumes one input byte or advances `line`,
// and `line` never exceeds `count` while input remains (the first check
// returns). So at most count * (kDisplayLineLength + 1) + 1 bytes are read.
bool wrapText(FrameLine* lines, size_t count, const char* src) {
  for (size_t i = 0; i < count; ++i) {
    lines[i][0] = '\0';
  }
  size_t line = 0;
  size_t column = 0;
  while (*src != '\0') {
    if (line == count) {
      return true;  // more text, but no line left
    }
    if (*src == '\n') {
      ++line;  // explicit break: consume it and start the next line
      column = 0;
      ++src;
    } else if (column == kDisplayLineLength) {
      ++line;  // line full: the character goes on the next line
      column = 0;
    } else {
      lines[line][column] = sanitize(*src);
      ++column;
      lines[line][column] = '\0';
      ++src;
    }
  }
  return false;
}

// Word-wraps `src` into `count` lines: breaks at spaces where possible, on
// '\n', and inside words longer than a line. Spaces at a line start are
// skipped and a space at a break is dropped. *used receives the number of
// lines that hold text (or were opened by '\n'). Returns true if `src` does
// not fit. Every iteration consumes input or advances `line`, and a word is
// measured at most kDisplayLineLength + 1 bytes ahead, so at most
// count * (kDisplayLineLength + 1) + 1 bytes are read.
bool wrapWords(FrameLine* lines, size_t count, const char* src, size_t* used) {
  for (size_t i = 0; i < count; ++i) {
    lines[i][0] = '\0';
  }
  size_t line = 0;
  size_t column = 0;
  bool truncated = false;
  bool splitting = false;  // inside a word longer than a line: fill character by character
  while (*src != '\0') {
    if (line == count) {
      truncated = true;
      break;
    }
    if (*src == '\n') {
      ++line;
      column = 0;
      splitting = false;
      ++src;
      continue;
    }
    if (*src == ' ') {
      splitting = false;
      if (column != 0 && column < kDisplayLineLength) {
        lines[line][column] = ' ';
        ++column;
        lines[line][column] = '\0';
      }
      ++src;
      continue;
    }
    if (splitting) {
      if (column == kDisplayLineLength) {
        ++line;
        column = 0;
        continue;
      }
      lines[line][column] = sanitize(*src);
      ++column;
      lines[line][column] = '\0';
      ++src;
      continue;
    }
    size_t word = 0;
    while (word <= kDisplayLineLength && src[word] != '\0' && src[word] != ' ' &&
           src[word] != '\n') {
      ++word;
    }
    if (column + word > kDisplayLineLength) {
      if (word <= kDisplayLineLength && column != 0) {
        // The word fits on a line of its own: break before it.
        if (lines[line][column - 1] == ' ') {
          lines[line][column - 1] = '\0';
        }
        ++line;
        column = 0;
        continue;
      }
      if (column == kDisplayLineLength) {
        ++line;  // a long word continues on the next line
        column = 0;
        continue;
      }
      // A word longer than a line: fill the lines character by character.
      splitting = true;
      lines[line][column] = sanitize(*src);
      ++column;
      lines[line][column] = '\0';
      ++src;
      continue;
    }
    for (size_t i = 0; i < word; ++i) {
      lines[line][column] = sanitize(src[i]);
      ++column;
    }
    lines[line][column] = '\0';
    src += word;
  }
  if (!truncated) {
    *used = (column != 0) ? line + 1 : line;
  } else {
    *used = count;
  }
  if (*used > count) {
    *used = count;
  }
  return truncated;
}

// Length of a frame line, never looking past kDisplayLineLength.
size_t lineLength(const char* line) {
  size_t length = 0;
  while (length < kDisplayLineLength && line[length] != '\0') {
    ++length;
  }
  return length;
}

// Appends `text` to `line`, stopping at kDisplayLineLength; `line` stays
// terminated. `text` is always an internal, terminated string of at most
// kDisplayLineLength characters, so at most that many bytes of it are read.
void append(char* line, const char* text) {
  size_t length = lineLength(line);
  while (length < kDisplayLineLength && *text != '\0') {
    line[length] = *text;
    ++length;
    ++text;
  }
  line[length] = '\0';
}

// Appends `value` in decimal, without sprintf.
void appendDecimal(char* line, uint16_t value) {
  char reversed[5];  // uint16_t has at most 5 decimal digits
  size_t count = 0;
  do {
    reversed[count] = static_cast<char>('0' + value % 10);
    ++count;
    value = static_cast<uint16_t>(value / 10);
  } while (value != 0);
  char digits[6];
  for (size_t i = 0; i < count; ++i) {
    digits[i] = reversed[count - 1 - i];
  }
  digits[count] = '\0';
  append(line, digits);
}

const char* availabilityLabel(DisplayAvailability a) {
  switch (a) {
    case DisplayAvailability::Ready: return "OK";
    case DisplayAvailability::Unavailable: return "--";
    case DisplayAvailability::Failed: return "ERR";
    case DisplayAvailability::Unknown: break;
  }
  return "?";
}

const char* linkLabel(DisplayLinkState s) {
  switch (s) {
    case DisplayLinkState::Off: return "off";
    case DisplayLinkState::Connecting: return "connecting";
    case DisplayLinkState::Connected: return "connected";
    case DisplayLinkState::Unknown: break;
  }
  return "?";
}

bool isValid(DisplayAvailability a) {
  return static_cast<uint8_t>(a) <= static_cast<uint8_t>(DisplayAvailability::Failed);
}

bool isValid(DisplayLinkState s) {
  return static_cast<uint8_t>(s) <= static_cast<uint8_t>(DisplayLinkState::Connected);
}

ViewResult storedResult(bool truncated) {
  return truncated ? ViewResult::Truncated : ViewResult::Accepted;
}

}  // namespace

size_t DisplayManager::foldText(const char* src, char* dst, size_t capacity, bool* truncated) {
  if (truncated != nullptr) {
    *truncated = false;
  }
  if (dst == nullptr || capacity == 0) {
    return 0;
  }
  size_t n = 0;
  const unsigned char* p = reinterpret_cast<const unsigned char*>(src != nullptr ? src : "");
  const size_t readLimit = 4 * capacity;
  size_t read = 0;
  while (*p != '\0') {
    if (read >= readLimit) {
      if (truncated != nullptr) {
        *truncated = true;
      }
      break;
    }
    // Decode one character; an output that does not fit ends the text.
    const char* out = "?";
    char single[2] = {0, 0};
    size_t consumed = 1;
    const unsigned char b = *p;
    if (b < 0x80) {
      if (b == '\n' || (b >= 0x20 && b <= 0x7E)) {
        single[0] = static_cast<char>(b);
        out = single;
      } else if (b == '\t') {
        out = " ";
      } else if (b == '\r') {
        out = "";
      }
    } else {
      // Bytes available for this sequence (stop at a terminator).
      size_t avail = 1;
      while (avail < 4 && p[avail] != '\0') {
        ++avail;
      }
      uint32_t cp = 0;
      const size_t len = decodeUtf8(p, avail, cp);
      if (len != 0) {
        consumed = len;
        if (isCombiningMark(cp)) {
          out = "";
        } else {
          for (size_t i = 0; i < sizeof(kFolds) / sizeof(kFolds[0]); ++i) {
            if (kFolds[i].codePoint == cp) {
              out = kFolds[i].ascii;
              break;
            }
          }
          if (out[0] == '?' && cp >= 0xC0 && cp <= 0xFF && kLatin1Base[cp - 0xC0] != '\0') {
            single[0] = kLatin1Base[cp - 0xC0];
            out = single;
          }
        }
      }
    }
    size_t outLen = 0;
    while (out[outLen] != '\0') {
      ++outLen;
    }
    if (n + outLen > capacity - 1) {
      if (truncated != nullptr) {
        *truncated = true;
      }
      break;
    }
    for (size_t i = 0; i < outLen; ++i) {
      dst[n++] = out[i];
    }
    p += consumed;
    read += consumed;
  }
  dst[n] = '\0';
  return n;
}

DisplayManager::DisplayManager(IDisplayBackend* backend)
    : backend_(backend),
      state_(DisplayState::NotInitialized),
      lastError_(DisplayError::None),
      framesPresented_(0),
      renderFailures_(0),
      initFailures_(0),
      recoveryAttempts_(0),
      recoveries_(0),
      recoveryMinMs_(kRecoveryMinMs),
      recoveryMaxMs_(kRecoveryMaxMs),
      retryDelayMs_(kRecoveryMinMs),
      retryScheduled_(false),
      nextRetryMs_(0),
      recovering_(false),
      base_(DisplayScreen::None),
      camera_(DisplayAvailability::Unknown),
      storage_(DisplayAvailability::Unknown),
      link_(DisplayLinkState::Unknown),
      messageActive_(false),
      messageTimerStarted_(false),
      messageDurationMs_(0),
      messageStartMs_(0),
      textPaged_(false),
      bitmapActive_(false),
      bitmapPresented_(false),
      presentedPage_(0),
      textPage_(0),
      textPageCount_(0),
      window_(),
      pageTimerStarted_(false),
      pageStartMs_(0),
      errorActive_(false),
      errorCode_(0),
      dirty_(false),
      forceRedraw_(false),
      lastFrameValid_(false) {
  memset(startupDetail_, 0, sizeof(startupDetail_));
  memset(statusNote_, 0, sizeof(statusNote_));
  memset(messageLines_, 0, sizeof(messageLines_));
  memset(textLines_, 0, sizeof(textLines_));
  memset(bitmap_, 0, sizeof(bitmap_));
  memset(errorLines_, 0, sizeof(errorLines_));
  memset(&lastFrame_, 0, sizeof(lastFrame_));
}

DisplayError DisplayManager::begin() {
  // The panel's contents are unknown after (re)initialization.
  lastFrameValid_ = false;

  if (backend_ == nullptr) {
    state_ = DisplayState::InitFailed;
    lastError_ = DisplayError::NoBackend;
    return lastError_;
  }

  const DisplayBackendResult result = backend_->begin();
  retryScheduled_ = false;  // a failure schedules from the next update()
  if (result == DisplayBackendResult::Ok) {
    state_ = DisplayState::Ready;
    lastError_ = DisplayError::None;
    dirty_ = true;  // draw the selected view on the next update()
    bitmapPresented_ = false;  // the panel was cleared
    return lastError_;
  }

  ++initFailures_;
  state_ = DisplayState::InitFailed;
  lastError_ = (result == DisplayBackendResult::NotResponding) ? DisplayError::DeviceNotResponding
                                                               : DisplayError::InitFailed;
  return lastError_;
}

void DisplayManager::update(uint32_t nowMs) {
  // 1. Message timing runs in every state; it never touches the backend.
  if (messageActive_) {
    if (!messageTimerStarted_) {
      messageStartMs_ = nowMs;
      messageTimerStarted_ = true;
    } else if (messageDurationMs_ != 0 &&
               static_cast<uint32_t>(nowMs - messageStartMs_) >= messageDurationMs_) {
      if (window_.answerId != 0 && state_ != DisplayState::Ready) {
        // An answer window waits for a panel that can draw it: its duration
        // starts again (the text stays in RAM).
        messageStartMs_ = nowMs;
      } else {
        messageActive_ = false;
        textPaged_ = false;
        bitmapActive_ = false;
        dirty_ = true;
      }
    }
  }
  // Paged text and images turn their pages on the same clock (also while undrawable).
  if (messageActive_ && (textPaged_ || bitmapActive_) && textPageCount_ > 1 &&
      !(window_.answerId != 0 && window_.manual)) {
    if (!pageTimerStarted_) {
      pageStartMs_ = nowMs;
      pageTimerStarted_ = true;
    } else if (static_cast<uint32_t>(nowMs - pageStartMs_) >= kTextPageMs) {
      textPage_ = static_cast<uint8_t>((textPage_ + 1) % textPageCount_);
      pageStartMs_ = nowMs;
      dirty_ = true;
    }
  }

  // 2. Nothing may be drawn before a successful begin(), nor while a failed
  //    panel waits for (or has just had) a recovery attempt.
  if (!serviceRecovery(nowMs)) {
    return;
  }

  // 3. Only draw when something changed or a redraw was requested.
  if (!dirty_ && !forceRedraw_) {
    return;
  }

  // 4a. An image message: draw the current page unless the panel has it.
  if (visibleScreen() == DisplayScreen::Message && bitmapActive_) {
    dirty_ = false;
    if (!forceRedraw_ && bitmapPresented_ && presentedPage_ == textPage_) {
      return;
    }
    forceRedraw_ = false;
    lastFrameValid_ = false;  // the panel no longer shows lastFrame_
    const DisplayBackendResult result =
        (backend_ != nullptr) ? backend_->presentBitmap(bitmap_[textPage_], kDisplayBitmapBytes)
                              : DisplayBackendResult::Failed;
    if (result == DisplayBackendResult::Ok) {
      bitmapPresented_ = true;
      presentedPage_ = textPage_;
      noteDrawn();
      return;
    }
    bitmapPresented_ = false;
    noteDrawFailed(result);
    return;
  }

  // 4. Compose a fully initialized frame.
  DisplayFrame frame;
  compose(frame);
  dirty_ = false;
  if (bitmapPresented_) {
    bitmapPresented_ = false;  // the panel shows an image: this text frame must be drawn
    lastFrameValid_ = false;
  }

  // 5. Skip it if the backend already has exactly this frame.
  if (!forceRedraw_ && lastFrameValid_ && memcmp(&frame, &lastFrame_, sizeof(frame)) == 0) {
    return;
  }

  // 6. One present() attempt. forceRedraw_ is served by this attempt, whatever
  // its result. backend_ is non-null here (Ready/RenderFailed are only reached
  // through a successful begin()); the check is defensive.
  forceRedraw_ = false;
  const DisplayBackendResult result =
      (backend_ != nullptr) ? backend_->present(frame) : DisplayBackendResult::Failed;

  // 7./8. Account for the result.
  if (result == DisplayBackendResult::Ok) {
    lastFrame_ = frame;
    lastFrameValid_ = true;
    noteDrawn();
    return;
  }

  // Failed: the panel's contents are unknown; serviceRecovery() re-initializes it.
  lastFrameValid_ = false;
  noteDrawFailed(result);
}

void DisplayManager::noteDrawn() {
  ++framesPresented_;
  state_ = DisplayState::Ready;
  retryDelayMs_ = recoveryMinMs_;  // working again: the next failure starts the backoff anew
  if (recovering_) {
    recovering_ = false;
    ++recoveries_;
  }
}

void DisplayManager::noteDrawFailed(DisplayBackendResult result) {
  ++renderFailures_;
  recovering_ = false;
  retryScheduled_ = false;  // scheduled by the next update()
  state_ = DisplayState::RenderFailed;
  lastError_ = (result == DisplayBackendResult::NotResponding) ? DisplayError::DeviceNotResponding
                                                               : DisplayError::RenderFailed;
}

bool DisplayManager::serviceRecovery(uint32_t nowMs) {
  if (state_ == DisplayState::Ready) {
    return true;
  }
  if (state_ == DisplayState::NotInitialized || backend_ == nullptr) {
    return false;  // never started, or nothing that could recover
  }
  // InitFailed or RenderFailed: one bounded attempt once the delay has passed.
  if (!retryScheduled_) {
    nextRetryMs_ = nowMs + retryDelayMs_;
    retryScheduled_ = true;
    return false;
  }
  if (static_cast<int32_t>(nowMs - nextRetryMs_) < 0) {
    return false;  // not due yet
  }
  retryDelayMs_ = (retryDelayMs_ > recoveryMaxMs_ / 2) ? recoveryMaxMs_ : retryDelayMs_ * 2;
  if (retryDelayMs_ < recoveryMinMs_) {
    retryDelayMs_ = recoveryMinMs_;
  }
  ++recoveryAttempts_;
  if (begin() == DisplayError::None) {
    recovering_ = true;  // counted as a recovery once the redraw succeeds
    forceRedraw_ = true;
  }
  return false;  // this update() has had its backend call; the redraw is next
}

void DisplayManager::setRecoveryTiming(uint32_t minMs, uint32_t maxMs) {
  if (minMs == 0 || maxMs < minMs) {
    return;
  }
  recoveryMinMs_ = minMs;
  recoveryMaxMs_ = maxMs;
  retryDelayMs_ = minMs;
}

DisplayStatus DisplayManager::status() const {
  DisplayStatus s;
  s.state = state_;
  s.lastError = lastError_;
  s.screen = visibleScreen();
  s.framesPresented = framesPresented_;
  s.renderFailures = renderFailures_;
  s.initFailures = initFailures_;
  s.recoveryAttempts = recoveryAttempts_;
  s.recoveries = recoveries_;
  s.retryDelayMs = retryDelayMs_;
  return s;
}

ViewResult DisplayManager::showStartup(const char* detail) {
  char folded[kStartupDetailLength + 2];
  bool cut = false;
  foldText(detail, folded, sizeof(folded), &cut);
  const bool truncated = copyLine(startupDetail_, kStartupDetailLength, folded) || cut;
  base_ = DisplayScreen::Startup;
  dirty_ = true;
  return storedResult(truncated);
}

ViewResult DisplayManager::showStatus(const StatusView& view) {
  // Validate everything before changing anything.
  if (!isValid(view.camera) || !isValid(view.storage) || !isValid(view.link)) {
    return ViewResult::InvalidArgument;
  }
  char folded[kStatusNoteLength + 2];
  bool cut = false;
  foldText(view.note, folded, sizeof(folded), &cut);
  const bool truncated = copyLine(statusNote_, kStatusNoteLength, folded) || cut;
  camera_ = view.camera;
  storage_ = view.storage;
  link_ = view.link;
  base_ = DisplayScreen::Status;
  dirty_ = true;
  return storedResult(truncated);
}

ViewResult DisplayManager::showMessage(const char* text, uint32_t durationMs) {
  if (text == nullptr) {
    return ViewResult::InvalidArgument;
  }
  if (errorActive_) {
    return ViewResult::ErrorScreenActive;
  }
  char folded[kMessageLines * (kDisplayLineLength + 1) + 2];
  bool cut = false;
  foldText(text, folded, sizeof(folded), &cut);
  const bool truncated = wrapText(messageLines_, kMessageLines, folded) || cut;
  messageActive_ = true;
  messageTimerStarted_ = false;
  messageDurationMs_ = durationMs;
  textPaged_ = false;
  bitmapActive_ = false;
  dirty_ = true;
  return storedResult(truncated);
}

ViewResult DisplayManager::showText(const char* text, uint32_t durationMs) {
  TextPaging none;
  memset(&none, 0, sizeof(none));
  return showTextWindow(text, durationMs, none);
}

ViewResult DisplayManager::showTextWindow(const char* text, uint32_t durationMs,
                                          const TextPaging& paging) {
  if (text == nullptr) {
    return ViewResult::InvalidArgument;
  }
  if (errorActive_) {
    return ViewResult::ErrorScreenActive;
  }
  char folded[kTextLines * (kDisplayLineLength + 1) + 2];
  bool cut = false;
  foldText(text, folded, sizeof(folded), &cut);
  size_t used = 0;
  const bool truncated = wrapWords(textLines_, kTextLines, folded, &used) || cut;
  bitmapActive_ = false;
  window_ = paging;
  const bool windowed = paging.answerId != 0;
  if (!windowed) {
    memset(&window_, 0, sizeof(window_));
  }
  if (used <= kMessageLines && !(windowed && paging.totalPages > 1)) {
    // Fits on one screen: an ordinary message.
    for (size_t i = 0; i < kMessageLines; ++i) {
      memcpy(messageLines_[i], textLines_[i], sizeof(messageLines_[i]));
    }
    textPaged_ = false;
    textPageCount_ = 0;
  } else {
    textPaged_ = true;
    const size_t lines = used == 0 ? 1 : used;
    textPageCount_ = static_cast<uint8_t>((lines + kTextPageLines - 1) / kTextPageLines);
  }
  textPage_ = 0;
  if (windowed && textPaged_ && paging.initialPage > paging.firstPage) {
    const uint32_t local = static_cast<uint32_t>(paging.initialPage - paging.firstPage);
    textPage_ = static_cast<uint8_t>(local < textPageCount_ ? local : textPageCount_ - 1);
  }
  pageTimerStarted_ = false;
  messageActive_ = true;
  messageTimerStarted_ = false;
  messageDurationMs_ = durationMs;
  dirty_ = true;
  return storedResult(truncated);
}

ViewResult DisplayManager::showBitmapPages(const uint8_t* pixels, size_t pageCount,
                                           uint32_t durationMs) {
  if (pixels == nullptr || pageCount == 0) {
    return ViewResult::InvalidArgument;
  }
  if (errorActive_) {
    return ViewResult::ErrorScreenActive;
  }
  const bool truncated = pageCount > kMaxBitmapPages;
  const size_t pages = truncated ? kMaxBitmapPages : pageCount;
  memcpy(bitmap_, pixels, pages * kDisplayBitmapBytes);
  bitmapActive_ = true;
  bitmapPresented_ = false;
  textPaged_ = false;
  textPage_ = 0;
  textPageCount_ = static_cast<uint8_t>(pages);
  memset(&window_, 0, sizeof(window_));
  pageTimerStarted_ = false;
  messageActive_ = true;
  messageTimerStarted_ = false;
  messageDurationMs_ = durationMs;
  dirty_ = true;
  return storedResult(truncated);
}

bool DisplayManager::bitmapShown() const {
  return messageActive_ && bitmapActive_;
}

ScrollResult DisplayManager::scrollText(int32_t pages) {
  if (!messageActive_ || !(textPaged_ || bitmapActive_) || textPageCount_ == 0) {
    return ScrollResult::NotPaged;
  }
  if (pages == 0) {
    return ScrollResult::Moved;  // nothing asked; nothing to report
  }
  int32_t page = static_cast<int32_t>(textPage_) + pages;
  if (page < 0) {
    page = 0;
  }
  if (page >= static_cast<int32_t>(textPageCount_)) {
    page = static_cast<int32_t>(textPageCount_) - 1;
  }
  pageTimerStarted_ = false;  // the automatic interval restarts at the next update()
  if (window_.answerId != 0 && window_.manual) {
    messageTimerStarted_ = false;  // being read: the duration starts again
  }
  if (static_cast<uint8_t>(page) == textPage_) {
    return pages < 0 ? ScrollResult::AtFirst : ScrollResult::AtLast;
  }
  textPage_ = static_cast<uint8_t>(page);
  dirty_ = true;
  return ScrollResult::Moved;
}

TextPaging DisplayManager::textWindow() const {
  if (messageActive_ && textPaged_ && window_.answerId != 0) {
    return window_;
  }
  TextPaging none;
  memset(&none, 0, sizeof(none));
  return none;
}

uint16_t DisplayManager::textWindowPage() const {
  return static_cast<uint16_t>(textWindow().firstPage + textPage_);
}

void DisplayManager::clearMessage() {
  if (messageActive_) {
    messageActive_ = false;
    textPaged_ = false;
    bitmapActive_ = false;
    dirty_ = true;
  }
}

bool DisplayManager::textPaged() const {
  return messageActive_ && textPaged_;
}

uint8_t DisplayManager::textPageCount() const {
  return (textPaged() || bitmapShown()) ? textPageCount_ : 0;
}

ViewResult DisplayManager::showError(const char* text, uint16_t code) {
  if (text == nullptr) {
    return ViewResult::InvalidArgument;
  }
  char folded[kErrorTextLines * (kDisplayLineLength + 1) + 2];
  bool cut = false;
  foldText(text, folded, sizeof(folded), &cut);
  const bool truncated = wrapText(errorLines_, kErrorTextLines, folded) || cut;
  errorCode_ = code;
  errorActive_ = true;
  messageActive_ = false;  // the error replaces any message
  textPaged_ = false;
  bitmapActive_ = false;
  dirty_ = true;
  return storedResult(truncated);
}

void DisplayManager::clearError() {
  if (errorActive_) {
    errorActive_ = false;
    dirty_ = true;
  }
}

void DisplayManager::clear() {
  base_ = DisplayScreen::None;
  messageActive_ = false;
  textPaged_ = false;
  bitmapActive_ = false;
  errorActive_ = false;
  dirty_ = true;
}

void DisplayManager::invalidate() {
  forceRedraw_ = true;
}

DisplayScreen DisplayManager::visibleScreen() const {
  if (errorActive_) {
    return DisplayScreen::Error;
  }
  if (messageActive_) {
    return DisplayScreen::Message;
  }
  return base_;
}

void DisplayManager::compose(DisplayFrame& frame) const {
  // Zero every byte so that frames compare deterministically with memcmp.
  memset(&frame, 0, sizeof(frame));
  FrameLine* lines = frame.lines;

  switch (visibleScreen()) {
    case DisplayScreen::Startup:
      append(lines[0], kProductName);
      append(lines[1], kStartupLabel);
      append(lines[3], startupDetail_);
      break;

    case DisplayScreen::Status:
      append(lines[0], kProductName);
      append(lines[1], "Cam:");
      append(lines[1], availabilityLabel(camera_));
      append(lines[1], "  SD:");
      append(lines[1], availabilityLabel(storage_));
      append(lines[2], "Link:");
      append(lines[2], linkLabel(link_));
      append(lines[3], statusNote_);
      break;

    case DisplayScreen::Message:
      if (textPaged_) {
        const size_t first = static_cast<size_t>(textPage_) * kTextPageLines;
        for (size_t i = 0; i < kTextPageLines && first + i < kTextLines; ++i) {
          append(lines[i], textLines_[first + i]);
        }
        // Whole-text numbers for an answer window, else this text's own.
        const bool windowed = window_.answerId != 0;
        const uint16_t shown = static_cast<uint16_t>((windowed ? window_.firstPage : 0) + textPage_ + 1);
        const uint16_t total =
            (windowed && window_.totalPages >= shown) ? window_.totalPages : textPageCount_;
        // An answer window marks "more above" (^) and "more below" (v).
        if (windowed) {
          append(lines[kDisplayLineCount - 1], shown > 1 ? "   ^ -- " : "     -- ");
        } else {
          append(lines[kDisplayLineCount - 1], "      -- ");
        }
        appendDecimal(lines[kDisplayLineCount - 1], shown);
        append(lines[kDisplayLineCount - 1], "/");
        appendDecimal(lines[kDisplayLineCount - 1], total);
        append(lines[kDisplayLineCount - 1], (windowed && shown < total) ? " -- v" : " --");
      } else {
        for (size_t i = 0; i < kMessageLines; ++i) {
          append(lines[i], messageLines_[i]);
        }
      }
      break;

    case DisplayScreen::Error:
      append(lines[0], kErrorHeading);
      if (errorCode_ != 0) {
        append(lines[0], " ");
        appendDecimal(lines[0], errorCode_);
      }
      for (size_t i = 0; i < kErrorTextLines; ++i) {
        append(lines[i + 1], errorLines_[i]);
      }
      break;

    case DisplayScreen::None:
      break;  // blank frame
  }
}

}  // namespace visionx
