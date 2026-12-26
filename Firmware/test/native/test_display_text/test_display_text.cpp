// Module 2 host tests (paged text): word wrapping, paging, the page
// indicator, automatic and manual page changes, and clearMessage(), through
// a fake IDisplayBackend.
#include <string.h>
#include <unity.h>

#include "DisplayManager.h"

using namespace visionx;

void setUp() {}
void tearDown() {}

namespace {

class FakeBackend : public IDisplayBackend {
 public:
  FakeBackend() : presents(0), bitmaps(0), last(), lastBitmapFirstByte(0) {}
  DisplayBackendResult begin() override { return DisplayBackendResult::Ok; }
  DisplayBackendResult present(const DisplayFrame& frame) override {
    ++presents;
    last = frame;
    return DisplayBackendResult::Ok;
  }
  DisplayBackendResult presentBitmap(const uint8_t* pixels, size_t length) override {
    ++bitmaps;
    lastBitmapFirstByte = (length == kDisplayBitmapBytes) ? pixels[0] : 0xEE;
    return DisplayBackendResult::Ok;
  }
  int presents;
  int bitmaps;
  DisplayFrame last;
  uint8_t lastBitmapFirstByte;
};

// Test strings for the language support claims (docs/HARDWARE.md, "OLED languages").
const char kEnglish[] = "The door is on your left.";
const char kHindi[] = "\u0928\u092E\u0938\u094D\u0924\u0947";           // namaste (5 code points + virama)
const char kTelugu[] = "\u0C28\u0C2E\u0C38\u0C4D\u0C15\u0C3E\u0C30\u0C02";  // namaskaram

// 8 lines of word-wrapped text: 3 pages of 3 lines.
const char kAnswer[] =
    "The photo shows a red bicycle leaning against a brick wall next to a "
    "green door. There is a small dog sitting on the pavement in front of it.";

}  // namespace

void test_short_text_is_an_ordinary_message() {
  FakeBackend backend;
  DisplayManager d(&backend);
  d.begin();
  TEST_ASSERT_TRUE(d.showText("Hello there, this wraps by words", 0) == ViewResult::Accepted);
  d.update(0);
  TEST_ASSERT_FALSE(d.textPaged());
  TEST_ASSERT_EQUAL_STRING("Hello there, this", backend.last.lines[0]);
  TEST_ASSERT_EQUAL_STRING("wraps by words", backend.last.lines[1]);
}

void test_long_text_is_paged_with_indicator() {
  FakeBackend backend;
  DisplayManager d(&backend);
  d.begin();
  TEST_ASSERT_TRUE(d.showText(kAnswer, 0) == ViewResult::Accepted);
  d.update(0);
  TEST_ASSERT_TRUE(d.textPaged());
  TEST_ASSERT_EQUAL_UINT8(3, d.textPageCount());
  TEST_ASSERT_EQUAL_STRING("The photo shows a red", backend.last.lines[0]);
  TEST_ASSERT_EQUAL_STRING("bicycle leaning", backend.last.lines[1]);
  TEST_ASSERT_EQUAL_STRING("      -- 1/3 --", backend.last.lines[3]);
  for (size_t i = 0; i < kDisplayLineCount; ++i) {
    TEST_ASSERT_TRUE(strlen(backend.last.lines[i]) <= kDisplayLineLength);
  }
}

void test_pages_advance_automatically_and_by_scrolling() {
  FakeBackend backend;
  DisplayManager d(&backend);
  d.begin();
  d.showText(kAnswer, 0);
  d.update(1000);  // timers start here
  d.update(1000 + DisplayManager::kTextPageMs - 1);
  TEST_ASSERT_EQUAL_STRING("      -- 1/3 --", backend.last.lines[3]);
  d.update(1000 + DisplayManager::kTextPageMs);
  TEST_ASSERT_EQUAL_STRING("      -- 2/3 --", backend.last.lines[3]);
  d.scrollText(5);  // clamped to the last page
  d.update(1000 + DisplayManager::kTextPageMs + 10);
  TEST_ASSERT_EQUAL_STRING("      -- 3/3 --", backend.last.lines[3]);
  d.scrollText(-1);
  d.update(1000 + DisplayManager::kTextPageMs + 20);
  TEST_ASSERT_EQUAL_STRING("      -- 2/3 --", backend.last.lines[3]);
  // Pages wrap around automatically after the last one.
  uint32_t t = 1000 + DisplayManager::kTextPageMs + 20;
  d.update(t + 1);  // restart the interval after the scroll
  d.update(t + 1 + DisplayManager::kTextPageMs);
  TEST_ASSERT_EQUAL_STRING("      -- 3/3 --", backend.last.lines[3]);
  d.update(t + 1 + 2 * DisplayManager::kTextPageMs);
  TEST_ASSERT_EQUAL_STRING("      -- 1/3 --", backend.last.lines[3]);
}

void test_duration_and_clear_and_error_priority() {
  FakeBackend backend;
  DisplayManager d(&backend);
  d.begin();
  StatusView v = {DisplayAvailability::Ready, DisplayAvailability::Ready,
                  DisplayLinkState::Connected, "Idle"};
  d.showStatus(v);
  d.showText(kAnswer, 10000);
  d.update(0);
  TEST_ASSERT_TRUE(d.status().screen == DisplayScreen::Message);
  d.update(10000);
  TEST_ASSERT_TRUE(d.status().screen == DisplayScreen::Status);
  TEST_ASSERT_FALSE(d.textPaged());

  d.showText(kAnswer, 0);
  d.update(20000);
  d.clearMessage();
  d.update(20001);
  TEST_ASSERT_TRUE(d.status().screen == DisplayScreen::Status);

  d.showError("Camera init failed", 3);
  TEST_ASSERT_TRUE(d.showText(kAnswer, 0) == ViewResult::ErrorScreenActive);
  TEST_ASSERT_TRUE(d.showText(nullptr, 0) == ViewResult::InvalidArgument);
}

void test_long_words_are_split_and_overflow_is_truncated() {
  FakeBackend backend;
  DisplayManager d(&backend);
  d.begin();
  d.showText("abcdefghijklmnopqrstuvwxyz0123456789", 0);
  d.update(0);
  TEST_ASSERT_EQUAL_STRING("abcdefghijklmnopqrstu", backend.last.lines[0]);
  TEST_ASSERT_EQUAL_STRING("vwxyz0123456789", backend.last.lines[1]);
  char huge[700];
  for (size_t i = 0; i < sizeof(huge) - 1; ++i) {
    huge[i] = (i % 6 == 5) ? ' ' : 'w';
  }
  huge[sizeof(huge) - 1] = '\0';
  TEST_ASSERT_TRUE(d.showText(huge, 0) == ViewResult::Truncated);
  TEST_ASSERT_EQUAL_UINT8(DisplayManager::kMaxTextPages, d.textPageCount());
}

void test_fold_keeps_english_and_maps_typography() {
  char out[64];
  bool cut = true;
  DisplayManager::foldText(kEnglish, out, sizeof(out), &cut);
  TEST_ASSERT_EQUAL_STRING(kEnglish, out);
  TEST_ASSERT_FALSE(cut);
  DisplayManager::foldText("It\u2019s \u201Cok\u201D \u2014 caf\u00E9\u2026 na\u00EFve \u00C6", out,
                           sizeof(out), &cut);
  TEST_ASSERT_EQUAL_STRING("It's \"ok\" - cafe... naive AE", out);
  DisplayManager::foldText("e\u0301", out, sizeof(out), &cut);  // combining accent dropped
  TEST_ASSERT_EQUAL_STRING("e", out);
}

void test_fold_marks_unsupported_scripts_honestly() {
  char out[64];
  bool cut = true;
  // Hindi: base letters become '?', the virama and vowel sign are dropped.
  DisplayManager::foldText(kHindi, out, sizeof(out), &cut);
  TEST_ASSERT_EQUAL_STRING("????", out);
  DisplayManager::foldText(kTelugu, out, sizeof(out), &cut);
  TEST_ASSERT_EQUAL_STRING("?????", out);
  // One '?' per character, not per byte; malformed bytes also give '?'.
  DisplayManager::foldText("\xF0\x9F\x98\x80!", out, sizeof(out), &cut);  // emoji
  TEST_ASSERT_EQUAL_STRING("?!", out);
  DisplayManager::foldText("a\xC3(b\xE2\x82", out, sizeof(out), &cut);  // cut sequences
  TEST_ASSERT_EQUAL_STRING("a?(b??", out);
  DisplayManager::foldText("\xED\xA0\x80x", out, sizeof(out), &cut);    // UTF-16 surrogate
  TEST_ASSERT_EQUAL_STRING("???x", out);
}

void test_fold_bounds_output() {
  char out[6];
  bool cut = false;
  DisplayManager::foldText("abcdefgh", out, sizeof(out), &cut);
  TEST_ASSERT_EQUAL_STRING("abcde", out);
  TEST_ASSERT_TRUE(cut);
  DisplayManager::foldText("ab...", out, 4, &cut);
  TEST_ASSERT_TRUE(cut);
  char tiny[4];
  DisplayManager::foldText("x\u2026", tiny, sizeof(tiny), &cut);  // "..." does not fit after x
  TEST_ASSERT_EQUAL_STRING("x", tiny);
  TEST_ASSERT_TRUE(cut);
}

void test_message_uses_folding() {
  FakeBackend backend;
  DisplayManager d(&backend);
  d.begin();
  d.showText("Caf\u00E9 \u2019ok\u2019", 0);
  d.update(0);
  TEST_ASSERT_EQUAL_STRING("Cafe 'ok'", backend.last.lines[0]);
}

void test_bitmap_pages_are_drawn_paged_and_replaced_by_text() {
  FakeBackend backend;
  DisplayManager d(&backend);
  d.begin();
  static uint8_t pages[3 * kDisplayBitmapBytes];
  for (size_t p = 0; p < 3; ++p) {
    memset(pages + p * kDisplayBitmapBytes, static_cast<int>(0x10 + p), kDisplayBitmapBytes);
  }
  TEST_ASSERT_TRUE(d.showBitmapPages(pages, 3, 0) == ViewResult::Accepted);
  TEST_ASSERT_TRUE(d.bitmapShown());
  TEST_ASSERT_EQUAL_UINT8(3, d.textPageCount());
  d.update(100);
  TEST_ASSERT_EQUAL_INT(1, backend.bitmaps);
  TEST_ASSERT_EQUAL_UINT8(0x10, backend.lastBitmapFirstByte);
  d.update(200);
  TEST_ASSERT_EQUAL_INT(1, backend.bitmaps);  // unchanged: not redrawn
  d.scrollText(1);
  d.update(300);
  TEST_ASSERT_EQUAL_UINT8(0x11, backend.lastBitmapFirstByte);
  d.update(300 + DisplayManager::kTextPageMs + 1);  // pages turn on their own too
  TEST_ASSERT_EQUAL_UINT8(0x12, backend.lastBitmapFirstByte);
  // Text afterwards is drawn even if it equals the frame drawn before the image.
  const int presentsBefore = backend.presents;
  d.showMessage("Hello", 0);
  d.update(400 + DisplayManager::kTextPageMs);
  TEST_ASSERT_FALSE(d.bitmapShown());
  TEST_ASSERT_EQUAL_INT(presentsBefore + 1, backend.presents);
  TEST_ASSERT_EQUAL_STRING("Hello", backend.last.lines[0]);
  // Limits and priority.
  TEST_ASSERT_TRUE(d.showBitmapPages(nullptr, 1, 0) == ViewResult::InvalidArgument);
  TEST_ASSERT_TRUE(d.showBitmapPages(pages, 0, 0) == ViewResult::InvalidArgument);
  d.showError("Camera init failed", 3);
  TEST_ASSERT_TRUE(d.showBitmapPages(pages, 1, 0) == ViewResult::ErrorScreenActive);
}

void test_backend_without_bitmap_support_reports_failure() {
  class TextOnly : public IDisplayBackend {
   public:
    DisplayBackendResult begin() override { return DisplayBackendResult::Ok; }
    DisplayBackendResult present(const DisplayFrame&) override { return DisplayBackendResult::Ok; }
  };
  TextOnly backend;
  DisplayManager d(&backend);
  d.begin();
  static uint8_t page[kDisplayBitmapBytes];
  d.showBitmapPages(page, 1, 0);
  d.update(0);
  TEST_ASSERT_TRUE(d.status().state == DisplayState::RenderFailed);
}

int main(int, char**) {
  UNITY_BEGIN();
  RUN_TEST(test_short_text_is_an_ordinary_message);
  RUN_TEST(test_long_text_is_paged_with_indicator);
  RUN_TEST(test_pages_advance_automatically_and_by_scrolling);
  RUN_TEST(test_duration_and_clear_and_error_priority);
  RUN_TEST(test_long_words_are_split_and_overflow_is_truncated);
  RUN_TEST(test_fold_keeps_english_and_maps_typography);
  RUN_TEST(test_fold_marks_unsupported_scripts_honestly);
  RUN_TEST(test_fold_bounds_output);
  RUN_TEST(test_message_uses_folding);
  RUN_TEST(test_bitmap_pages_are_drawn_paged_and_replaced_by_text);
  RUN_TEST(test_backend_without_bitmap_support_reports_failure);
  return UNITY_END();
}
