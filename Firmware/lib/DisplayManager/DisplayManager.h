// VisionX V1 - Module 2: DisplayManager.
//
// Decides what the status display shows and when it is redrawn: a base screen
// (startup or status), a transient message above it, and a sticky error screen
// above both. Views are stored as bounded text; update() composes the visible
// screen and passes it to the IDisplayBackend only when it changed.
// No heap, no String, no Serial output, no delays. Not thread-safe: call every
// method from the same task (the main loop).
#pragma once

#include <stddef.h>
#include <stdint.h>

#include "DisplayBackend.h"

namespace visionx {

// Current operating state (what the manager can do now).
enum class DisplayState : uint8_t {
  NotInitialized,  // begin() has not been called
  Ready,           // backend initialized; the last present(), if any, succeeded
  InitFailed,      // the last begin() failed; nothing is drawn
  RenderFailed,    // backend initialized, but the last present() failed
};

// Cause of the most recent failure (history, not current state).
enum class DisplayError : uint8_t {
  None,
  NoBackend,            // begin(): constructed without a backend
  DeviceNotResponding,  // begin() or present(): the device did not acknowledge
  InitFailed,           // begin(): failed for another reason (or unknown result)
  RenderFailed,         // present(): failed for another reason (or unknown result)
};

// Result of a show*() call. Accepted and Truncated mean the view was stored;
// InvalidArgument and ErrorScreenActive mean nothing changed.
enum class ViewResult : uint8_t {
  Accepted,
  Truncated,          // stored, but the text was cut to fit
  InvalidArgument,    // required text was null, or an enum value is out of range
  ErrorScreenActive,  // showMessage() while the error screen is active
};

// Logical screen selected for display.
enum class DisplayScreen : uint8_t { None, Startup, Status, Message, Error };

// Subsystem availability shown on the status screen. Unknown is the default for
// anything that has not been reported.
enum class DisplayAvailability : uint8_t { Unknown, Ready, Unavailable, Failed };

enum class DisplayLinkState : uint8_t { Unknown, Off, Connecting, Connected };

// Input for showStatus(). `note` may be null (no note); it is copied during
// the call. C++11 aggregates cannot have default member values, so set every
// field.
struct StatusView {
  DisplayAvailability camera;
  DisplayAvailability storage;
  DisplayLinkState link;
  const char* note;
};

// Where a text window sits inside a longer text (an AI answer the companion
// keeps in full). The companion sends the answer one window at a time: up to
// kMaxTextPages pages of pre-wrapped lines. Page numbers are 0-based and
// count kTextPageLines-line pages of the whole text.
struct TextPaging {
  uint32_t answerId;     // the companion's answer number; 0 = ordinary text (no window)
  uint16_t firstPage;    // whole-text index of this window's first page
  uint16_t totalPages;   // pages of the whole text; 0 = only this window
  uint16_t initialPage;  // whole-text page shown first (clamped into the window)
  bool manual;           // pages change only with scrollText() (no automatic turning)
};

// Result of scrollText().
enum class ScrollResult : uint8_t {
  NotPaged,  // no paged text or image is shown
  Moved,     // the page changed
  AtFirst,   // already on the window's first page; nothing changed
  AtLast,    // already on the window's last page; nothing changed
};

struct DisplayStatus {
  DisplayState state;        // current operating state
  DisplayError lastError;    // most recent failure since the last successful begin();
                             // a later successful present() does not clear it
  DisplayScreen screen;      // logical screen selected now (same rule update() uses)
  uint32_t framesPresented;  // present() calls that returned Ok, since construction
  uint32_t renderFailures;   // present() calls that did not return Ok, since construction
  uint32_t initFailures;     // begin() calls (incl. automatic retries) that failed
  uint32_t recoveryAttempts; // automatic re-probe / re-initialization attempts
  uint32_t recoveries;       // automatic attempts that brought the panel back
  uint32_t retryDelayMs;     // wait before the next automatic attempt (backoff)
};

class DisplayManager {
 public:
  // Text limits. Longer text is cut and the call returns Truncated.
  static constexpr size_t kStartupDetailLength = kDisplayLineLength;  // one line
  static constexpr size_t kStatusNoteLength = kDisplayLineLength;     // one line
  static constexpr size_t kMessageLines = kDisplayLineCount;          // 4 lines
  static constexpr size_t kErrorTextLines = kDisplayLineCount - 1;    // 3 lines under the heading
  // Paged text (showText()): word-wrapped into up to kTextLines lines and
  // shown kTextPageLines at a time above a page indicator ("-- 2/5 --").
  static constexpr size_t kTextLines = 24;
  static constexpr size_t kTextPageLines = kDisplayLineCount - 1;
  static constexpr size_t kMaxTextPages = kTextLines / kTextPageLines;  // 8
  static constexpr uint32_t kTextPageMs = 4000;  // automatic page change
  static constexpr size_t kMaxBitmapPages = 8;     // showBitmapPages(): 8 KB of images
  // Default bounds of the automatic recovery backoff (setRecoveryTiming()).
  static constexpr uint32_t kRecoveryMinMs = 1000;
  static constexpr uint32_t kRecoveryMaxMs = 30000;

  // `backend` may be null; begin() then fails with NoBackend. The backend is
  // not owned and must outlive this object.
  explicit DisplayManager(IDisplayBackend* backend);

  // One manager per display: copying would make two managers drive one backend.
  DisplayManager(const DisplayManager&) = delete;
  DisplayManager& operator=(const DisplayManager&) = delete;

  // Initializes the backend. Returns None on success, otherwise the cause, which
  // is also stored as status().lastError. Stored views are kept and drawn by
  // the next update() after a success. After a failure (except NoBackend)
  // update() retries by itself (below); the caller may also call begin()
  // again at any time.
  DisplayError begin();

  // The only method that draws. Runs the message timer and, if the visible
  // screen changed or a redraw was requested, presents it. Calls the backend
  // at most once per call and never blocks except inside the backend.
  //
  // Automatic recovery (nonblocking): after a failed begin() (boot included,
  // NoBackend excepted) or a failed present() (DeviceNotResponding or
  // RenderFailed), nothing is drawn; the panel is re-probed and
  // re-initialized with begin() once the retry delay has passed. The delay
  // starts at the minimum (default kRecoveryMinMs) and doubles after every
  // attempt up to the maximum (kRecoveryMaxMs); a successful draw resets it.
  // An update() that re-initializes does not also draw: the current view
  // (all views, an answer window and its page included, stay in RAM) is
  // redrawn by the next update(). An answer window does not expire while
  // the panel cannot draw it.
  void update(uint32_t nowMs);

  // Bounds of the recovery backoff (1 <= minMs <= maxMs); otherwise ignored.
  // Resets the current delay to minMs.
  void setRecoveryTiming(uint32_t minMs, uint32_t maxMs);

  DisplayStatus status() const;

  // ---- Views. Text is copied during the call; views may be set before begin().
  // None of these access the backend. Text is UTF-8, converted by foldText()
  // (unsupported characters are shown as '?'). In showMessage() and
  // showError(), '\n' starts a new line and text wraps every 21 characters;
  // in one-line texts '\n' is shown as '?'. At most 4 x ((lines x 22) + 2)
  // bytes of the input are read.

  // Base screen: product name, "Starting...", and an optional one-line
  // detail (null means none).
  ViewResult showStartup(const char* detail);

  // Base screen: product name, camera/storage availability, link state and an
  // optional note. Rejects out-of-range enum values without changing anything.
  ViewResult showStatus(const StatusView& view);

  // Transient message over the base screen, up to 4 lines. Replaces an earlier
  // message. Its duration starts at the first update() after this call;
  // durationMs == 0 keeps it until replaced or cleared. The timer also runs
  // while the display cannot draw, so a message can expire undrawn.
  // Rejected (ErrorScreenActive) while the error screen is active.
  ViewResult showMessage(const char* text, uint32_t durationMs);

  // Transient text such as an AI answer. Word-wrapped (words longer than a
  // line are split); text that fits in 4 lines is shown like showMessage().
  // Longer text is paged: 3 lines per page plus a page indicator, the pages
  // cycling every kTextPageMs until durationMs ends (0 = until replaced or
  // cleared); scrollText() moves between pages and restarts that interval.
  // Text beyond kTextLines lines is cut (Truncated). Same priority, timing and
  // ErrorScreenActive rule as showMessage(). At most kTextLines * 22 + 1 bytes
  // of the input are read.
  ViewResult showText(const char* text, uint32_t durationMs);

  // showText() for one window of a longer text (see TextPaging). The window
  // is paged whenever the whole text has more than one page, the page
  // indicator counts pages of the whole text ("-- 9/23 --"), and with
  // `manual` the pages never turn on their own; each scroll then also
  // restarts durationMs, so an answer being read does not expire. Same rules
  // as showText() otherwise. paging.answerId == 0 is plain showText().
  ViewResult showTextWindow(const char* text, uint32_t durationMs, const TextPaging& paging);

  // Moves `pages` pages forward (negative: back), clamped to the window's
  // first and last page. AtFirst / AtLast: the page did not change because
  // the window has no page further that way (the companion may hold more).
  ScrollResult scrollText(int32_t pages);

  // The window shown now (answerId 0 when the message is not a text window).
  TextPaging textWindow() const;
  // Whole-text index of the visible page (window first page + local page).
  uint16_t textWindowPage() const;

  // Removes a message or text; the base screen (or the error screen) is
  // visible again. Does not touch the error screen.
  void clearMessage();

  // Full-screen images as a message (1..kMaxBitmapPages pages of
  // kDisplayBitmapBytes each, copied during the call), with the same timing,
  // paging, scrollText() and priority rules as paged text. For scripts the
  // 5x7 font cannot show. Drawn only by a backend with presentBitmap().
  ViewResult showBitmapPages(const uint8_t* pixels, size_t pageCount, uint32_t durationMs);

  // Paged text or images are the active message (it may be hidden by the
  // error screen).
  bool textPaged() const;
  uint8_t textPageCount() const;  // 0 unless textPaged()
  bool bitmapShown() const;       // the active message is an image

  // Converts UTF-8 text to what the 5x7 font can draw: printable ASCII and
  // '\n' are kept; common typographic punctuation and accented Latin
  // letters become ASCII (\u2019 -> ', \u00e9 -> e); combining marks are
  // dropped; every other character becomes one '?'; malformed bytes become
  // '?'. Writes at most capacity - 1 characters plus a terminator and reads
  // at most 4 * capacity bytes. *truncated: input was left over.
  static size_t foldText(const char* src, char* dst, size_t capacity, bool* truncated);

  // Sticky error screen: "ERROR" (followed by the code if it is non-zero) and up
  // to 3 lines of text. Replaces any message, and any earlier error. Stays until
  // clearError() or clear().
  ViewResult showError(const char* text, uint16_t code);

  // Leaves the error screen; the base screen (or a blank screen) is shown again.
  void clearError();

  // Removes the base screen, message and error; the display goes blank.
  void clear();

  // Requests one present() of the visible screen even if it is unchanged. The
  // request is kept until an update() that can draw (Ready or RenderFailed).
  void invalidate();

 private:
  typedef char Line[kDisplayLineLength + 1];

  // The single screen-selection rule: error > message > base screen > blank.
  DisplayScreen visibleScreen() const;
  void compose(DisplayFrame& frame) const;
  // Bookkeeping after a backend call.
  void noteDrawn();
  void noteDrawFailed(DisplayBackendResult result);
  // A due recovery attempt (begin()). False: nothing may be drawn now.
  bool serviceRecovery(uint32_t nowMs);

  IDisplayBackend* backend_;
  DisplayState state_;
  DisplayError lastError_;
  uint32_t framesPresented_;
  uint32_t renderFailures_;

  // Automatic recovery.
  uint32_t initFailures_;
  uint32_t recoveryAttempts_;
  uint32_t recoveries_;
  uint32_t recoveryMinMs_;
  uint32_t recoveryMaxMs_;
  uint32_t retryDelayMs_;  // wait before the next attempt
  bool retryScheduled_;    // nextRetryMs_ is set
  uint32_t nextRetryMs_;
  bool recovering_;        // the last automatic attempt is being confirmed by a draw

  // Base screen.
  DisplayScreen base_;  // None, Startup or Status
  Line startupDetail_;
  DisplayAvailability camera_;
  DisplayAvailability storage_;
  DisplayLinkState link_;
  Line statusNote_;

  // Transient message.
  bool messageActive_;
  bool messageTimerStarted_;
  uint32_t messageDurationMs_;
  uint32_t messageStartMs_;
  Line messageLines_[kMessageLines];

  // Paged text (part of the message: messageActive_ covers both).
  bool textPaged_;
  bool bitmapActive_;      // the message is bitmap_ pages (textPage_/textPageCount_ apply)
  bool bitmapPresented_;   // the panel shows bitmap_[presentedPage_]
  uint8_t presentedPage_;
  uint8_t textPage_;
  uint8_t textPageCount_;
  TextPaging window_;  // answerId 0 unless showTextWindow() set the message
  bool pageTimerStarted_;
  uint32_t pageStartMs_;
  Line textLines_[kTextLines];
  uint8_t bitmap_[kMaxBitmapPages][kDisplayBitmapBytes];

  // Error screen.
  bool errorActive_;
  uint16_t errorCode_;
  Line errorLines_[kErrorTextLines];

  // Rendering.
  bool dirty_;           // a view changed since the last compose
  bool forceRedraw_;     // invalidate() was called and no present() has been attempted since
  bool lastFrameValid_;  // lastFrame_ is what the backend last accepted
  DisplayFrame lastFrame_;
};

}  // namespace visionx
