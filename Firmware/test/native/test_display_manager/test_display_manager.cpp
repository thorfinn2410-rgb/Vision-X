// Module 2 host tests: DisplayManager screen selection (error > message >
// base), frame composition, redraw-only-on-change, message timing and
// backend failures, through a fake IDisplayBackend. No OLED is involved.
#include <string.h>
#include <unity.h>

#include "DisplayManager.h"

using namespace visionx;

void setUp() {}
void tearDown() {}

namespace {

// Test double only: records the last frame it was given.
class FakeBackend : public IDisplayBackend {
 public:
  FakeBackend()
      : beginResult(DisplayBackendResult::Ok), presentResult(DisplayBackendResult::Ok),
        begins(0), presents(0), last() {}
  DisplayBackendResult begin() override {
    ++begins;
    return beginResult;
  }
  DisplayBackendResult present(const DisplayFrame& frame) override {
    ++presents;
    last = frame;
    return presentResult;
  }

  DisplayBackendResult beginResult;
  DisplayBackendResult presentResult;
  int begins;
  int presents;
  DisplayFrame last;
};

StatusView statusView(DisplayAvailability camera, DisplayAvailability storage,
                      DisplayLinkState link, const char* note) {
  StatusView v;
  v.camera = camera;
  v.storage = storage;
  v.link = link;
  v.note = note;
  return v;
}

}  // namespace

static void test_no_backend_reports_no_backend_and_draws_nothing() {
  DisplayManager display(nullptr);
  TEST_ASSERT_EQUAL(DisplayState::NotInitialized, display.status().state);
  TEST_ASSERT_EQUAL(DisplayError::NoBackend, display.begin());
  TEST_ASSERT_EQUAL(DisplayState::InitFailed, display.status().state);
  // Views are still accepted (the controller keeps calling them).
  TEST_ASSERT_EQUAL(ViewResult::Accepted, display.showStartup("Starting"));
  display.update(0);
  TEST_ASSERT_EQUAL_UINT32(0, display.status().framesPresented);
  TEST_ASSERT_EQUAL(DisplayScreen::Startup, display.status().screen);
}

static void test_backend_init_failures() {
  FakeBackend backend;
  DisplayManager display(&backend);
  backend.beginResult = DisplayBackendResult::NotResponding;
  TEST_ASSERT_EQUAL(DisplayError::DeviceNotResponding, display.begin());
  backend.beginResult = DisplayBackendResult::Failed;
  TEST_ASSERT_EQUAL(DisplayError::InitFailed, display.begin());
  display.showStartup(nullptr);
  display.update(0);
  TEST_ASSERT_EQUAL_INT(0, backend.presents);
  backend.beginResult = DisplayBackendResult::Ok;
  TEST_ASSERT_EQUAL(DisplayError::None, display.begin());
  display.update(1);
  TEST_ASSERT_EQUAL_INT(1, backend.presents);
}

static void test_startup_and_status_frames() {
  FakeBackend backend;
  DisplayManager display(&backend);
  display.begin();
  display.showStartup("Restarting");
  display.update(0);
  TEST_ASSERT_EQUAL_STRING("VisionX V1", backend.last.lines[0]);
  TEST_ASSERT_EQUAL_STRING("Starting...", backend.last.lines[1]);
  TEST_ASSERT_EQUAL_STRING("", backend.last.lines[2]);
  TEST_ASSERT_EQUAL_STRING("Restarting", backend.last.lines[3]);

  TEST_ASSERT_EQUAL(ViewResult::Accepted,
                    display.showStatus(statusView(DisplayAvailability::Ready,
                                                  DisplayAvailability::Failed,
                                                  DisplayLinkState::Off, "Idle")));
  display.update(1);
  TEST_ASSERT_EQUAL_STRING("VisionX V1", backend.last.lines[0]);
  TEST_ASSERT_EQUAL_STRING("Cam:OK  SD:ERR", backend.last.lines[1]);
  TEST_ASSERT_EQUAL_STRING("Link:off", backend.last.lines[2]);
  TEST_ASSERT_EQUAL_STRING("Idle", backend.last.lines[3]);
}

static void test_redraw_only_on_change() {
  FakeBackend backend;
  DisplayManager display(&backend);
  display.begin();
  const StatusView v =
      statusView(DisplayAvailability::Ready, DisplayAvailability::Ready, DisplayLinkState::Off, "Idle");
  display.showStatus(v);
  display.update(0);
  display.update(1);
  display.update(2);
  TEST_ASSERT_EQUAL_INT(1, backend.presents);
  display.showStatus(v);  // same content: composed but not presented again
  display.update(3);
  TEST_ASSERT_EQUAL_INT(1, backend.presents);
  display.invalidate();
  display.update(4);
  TEST_ASSERT_EQUAL_INT(2, backend.presents);
}

static void test_invalid_status_is_rejected_without_change() {
  FakeBackend backend;
  DisplayManager display(&backend);
  display.begin();
  display.showStartup(nullptr);
  StatusView v =
      statusView(DisplayAvailability::Ready, DisplayAvailability::Ready, DisplayLinkState::Off, nullptr);
  v.link = static_cast<DisplayLinkState>(99);
  TEST_ASSERT_EQUAL(ViewResult::InvalidArgument, display.showStatus(v));
  TEST_ASSERT_EQUAL(DisplayScreen::Startup, display.status().screen);
}

static void test_message_timer_starts_at_first_update() {
  FakeBackend backend;
  DisplayManager display(&backend);
  display.begin();
  display.showStartup(nullptr);
  TEST_ASSERT_EQUAL(ViewResult::Accepted, display.showMessage("Saved IMG_000001.jpg", 2000));
  TEST_ASSERT_EQUAL(DisplayScreen::Message, display.status().screen);
  display.update(5000);  // timer starts here
  TEST_ASSERT_EQUAL_STRING("Saved IMG_000001.jpg", backend.last.lines[0]);
  display.update(6999);
  TEST_ASSERT_EQUAL(DisplayScreen::Message, display.status().screen);
  display.update(7000);
  TEST_ASSERT_EQUAL(DisplayScreen::Startup, display.status().screen);
  TEST_ASSERT_EQUAL_STRING("VisionX V1", backend.last.lines[0]);
}

static void test_error_screen_has_priority_and_blocks_messages() {
  FakeBackend backend;
  DisplayManager display(&backend);
  display.begin();
  display.showStartup(nullptr);
  display.showMessage("Capture failed", 0);
  TEST_ASSERT_EQUAL(ViewResult::Accepted, display.showError("Storage card error", 5));
  TEST_ASSERT_EQUAL(DisplayScreen::Error, display.status().screen);
  display.update(0);
  TEST_ASSERT_EQUAL_STRING("ERROR 5", backend.last.lines[0]);
  TEST_ASSERT_EQUAL_STRING("Storage card error", backend.last.lines[1]);

  // While the error is up, a message is refused and a status change stays underneath.
  TEST_ASSERT_EQUAL(ViewResult::ErrorScreenActive, display.showMessage("Saved", 1000));
  display.showStatus(statusView(DisplayAvailability::Ready, DisplayAvailability::Ready,
                                DisplayLinkState::Off, "Fault"));
  display.update(1);
  TEST_ASSERT_EQUAL(DisplayScreen::Error, display.status().screen);
  TEST_ASSERT_EQUAL_STRING("ERROR 5", backend.last.lines[0]);

  // The error replaced the earlier message, so clearing it shows the base screen.
  display.clearError();
  display.update(2);
  TEST_ASSERT_EQUAL(DisplayScreen::Status, display.status().screen);
  TEST_ASSERT_EQUAL_STRING("Fault", backend.last.lines[3]);

  display.showError("Internal state error", 0);
  display.update(3);
  TEST_ASSERT_EQUAL_STRING("ERROR", backend.last.lines[0]);  // no code shown for 0
}

static void test_text_wrapping_sanitizing_and_truncation() {
  FakeBackend backend;
  DisplayManager display(&backend);
  display.begin();
  TEST_ASSERT_EQUAL(ViewResult::Accepted, display.showMessage("ab\ncd\x01", 0));
  display.update(0);
  TEST_ASSERT_EQUAL_STRING("ab", backend.last.lines[0]);
  TEST_ASSERT_EQUAL_STRING("cd?", backend.last.lines[1]);

  // 21 characters per line; the 22nd wraps.
  TEST_ASSERT_EQUAL(ViewResult::Accepted, display.showMessage("ABCDEFGHIJKLMNOPQRSTUV", 0));
  display.update(1);
  TEST_ASSERT_EQUAL_STRING("ABCDEFGHIJKLMNOPQRSTU", backend.last.lines[0]);
  TEST_ASSERT_EQUAL_STRING("V", backend.last.lines[1]);

  TEST_ASSERT_EQUAL(ViewResult::Truncated, display.showMessage("1\n2\n3\n4\n5", 0));
  TEST_ASSERT_EQUAL(ViewResult::Truncated, display.showStartup("0123456789012345678901"));
  TEST_ASSERT_EQUAL(ViewResult::InvalidArgument, display.showMessage(nullptr, 0));
  TEST_ASSERT_EQUAL(ViewResult::InvalidArgument, display.showError(nullptr, 0));
}

static void test_render_failure_and_recovery() {
  FakeBackend backend;
  DisplayManager display(&backend);
  display.begin();
  display.showStartup(nullptr);
  backend.presentResult = DisplayBackendResult::NotResponding;
  display.update(0);
  TEST_ASSERT_EQUAL(DisplayState::RenderFailed, display.status().state);
  TEST_ASSERT_EQUAL(DisplayError::DeviceNotResponding, display.status().lastError);
  TEST_ASSERT_EQUAL_UINT32(1, display.status().renderFailures);
  display.update(1);
  TEST_ASSERT_EQUAL_INT(1, backend.presents);  // nothing drawn while waiting
  backend.presentResult = DisplayBackendResult::Ok;
  display.invalidate();
  display.update(2);
  TEST_ASSERT_EQUAL_INT(1, backend.presents);  // still waiting for the retry delay
  display.update(1001);                        // due: re-probe and re-initialize
  TEST_ASSERT_EQUAL_INT(2, backend.begins);
  TEST_ASSERT_EQUAL_INT(1, backend.presents);  // one backend call per update
  display.update(1002);                        // the current view is redrawn
  TEST_ASSERT_EQUAL(DisplayState::Ready, display.status().state);
  TEST_ASSERT_EQUAL_UINT32(1, display.status().framesPresented);
  TEST_ASSERT_EQUAL_UINT32(1, display.status().recoveries);
}

// Backend calls of one update() at a time: `begins` and `presents` deltas.
static void test_recovery_backoff_doubles_to_30_s_and_redraws() {
  FakeBackend backend;
  DisplayManager display(&backend);
  display.begin();
  display.showStartup("x");
  display.update(0);
  TEST_ASSERT_EQUAL_INT(1, backend.presents);
  backend.presentResult = DisplayBackendResult::NotResponding;
  backend.beginResult = DisplayBackendResult::NotResponding;
  TEST_ASSERT_EQUAL(ViewResult::Accepted, display.showMessage("Hello", 0));
  display.update(10);  // the draw fails
  TEST_ASSERT_EQUAL(DisplayState::RenderFailed, display.status().state);
  TEST_ASSERT_EQUAL(DisplayError::DeviceNotResponding, display.status().lastError);

  uint32_t attempts[8];
  size_t n = 0;
  int begins = backend.begins;
  int presents = backend.presents;
  for (uint32_t t = 11; t <= 200000 && n < 8; ++t) {
    display.update(t);
    TEST_ASSERT_TRUE(backend.begins - begins + backend.presents - presents <= 1);
    TEST_ASSERT_EQUAL_INT(presents, backend.presents);  // nothing drawn while failing
    if (backend.begins != begins) attempts[n++] = t;
    begins = backend.begins;
  }
  TEST_ASSERT_EQUAL_UINT(8, n);
  // First try 1 s after the failure was seen, then 2, 4, 8, 16, 30, 30 s apart
  // (each wait is scheduled by the update after the failed try: +1 ms).
  TEST_ASSERT_EQUAL_UINT32(1011, attempts[0]);
  const uint32_t gaps[] = {2001, 4001, 8001, 16001, 30001, 30001, 30001};
  for (size_t i = 1; i < n; ++i) TEST_ASSERT_EQUAL_UINT32(gaps[i - 1], attempts[i] - attempts[i - 1]);
  TEST_ASSERT_EQUAL_UINT32(8, display.status().recoveryAttempts);
  TEST_ASSERT_EQUAL_UINT32(8, display.status().initFailures);
  TEST_ASSERT_EQUAL_UINT32(30000, display.status().retryDelayMs);

  // The panel answers again: re-initialized at the next due try, redrawn on
  // the update after, and the backoff starts again from 1 s.
  backend.beginResult = DisplayBackendResult::Ok;
  backend.presentResult = DisplayBackendResult::Ok;
  display.update(attempts[n - 1] + 1);  // schedules the next try
  const uint32_t due = attempts[n - 1] + 30001;
  display.update(due - 1);
  TEST_ASSERT_EQUAL_INT(begins, backend.begins);
  display.update(due);
  TEST_ASSERT_EQUAL_INT(begins + 1, backend.begins);
  TEST_ASSERT_EQUAL_INT(presents, backend.presents);
  display.update(due + 1);
  TEST_ASSERT_EQUAL_INT(presents + 1, backend.presents);
  TEST_ASSERT_EQUAL_STRING("Hello", backend.last.lines[0]);
  TEST_ASSERT_EQUAL(DisplayState::Ready, display.status().state);
  TEST_ASSERT_EQUAL_UINT32(1, display.status().recoveries);
  TEST_ASSERT_EQUAL_UINT32(1000, display.status().retryDelayMs);
}

static void test_boot_init_failure_is_retried() {
  FakeBackend backend;
  DisplayManager display(&backend);
  display.setRecoveryTiming(500, 4000);
  backend.beginResult = DisplayBackendResult::NotResponding;
  TEST_ASSERT_EQUAL(DisplayError::DeviceNotResponding, display.begin());  // no panel at boot
  display.showStartup("Starting");
  display.update(0);
  display.update(499);
  TEST_ASSERT_EQUAL_INT(1, backend.begins);
  display.update(500);
  TEST_ASSERT_EQUAL_INT(2, backend.begins);  // first retry after the minimum
  backend.beginResult = DisplayBackendResult::Ok;
  display.update(501);   // schedules the next try (1 s: doubled)
  display.update(1500);
  TEST_ASSERT_EQUAL_INT(2, backend.begins);
  display.update(1501);
  TEST_ASSERT_EQUAL_INT(3, backend.begins);
  TEST_ASSERT_EQUAL_INT(0, backend.presents);
  display.update(1502);
  TEST_ASSERT_EQUAL_INT(1, backend.presents);
  TEST_ASSERT_EQUAL_STRING("VisionX V1", backend.last.lines[0]);
  TEST_ASSERT_EQUAL_UINT32(1, display.status().recoveries);
}

static void test_clear_shows_blank() {
  FakeBackend backend;
  DisplayManager display(&backend);
  display.begin();
  display.showStartup(nullptr);
  display.update(0);
  display.clear();
  display.update(1);
  TEST_ASSERT_EQUAL(DisplayScreen::None, display.status().screen);
  for (size_t i = 0; i < kDisplayLineCount; ++i) {
    TEST_ASSERT_EQUAL_STRING("", backend.last.lines[i]);
  }
}

static TextPaging paging(uint32_t id, uint16_t first, uint16_t total, uint16_t page, bool manual) {
  TextPaging p;
  p.answerId = id;
  p.firstPage = first;
  p.totalPages = total;
  p.initialPage = page;
  p.manual = manual;
  return p;
}

static void test_answer_window_paging_and_edges() {
  FakeBackend backend;
  DisplayManager display(&backend);
  display.begin();
  // Whole-answer pages 4..5 of 7 (two pages of three pre-wrapped lines).
  TEST_ASSERT_EQUAL(ViewResult::Accepted,
                    display.showTextWindow("l10\nl11\nl12\nl13\nl14\nl15", 0,
                                           paging(9, 3, 7, 3, true)));
  display.update(100);
  TEST_ASSERT_EQUAL_STRING("l10", backend.last.lines[0]);
  TEST_ASSERT_EQUAL_STRING("l12", backend.last.lines[2]);
  TEST_ASSERT_EQUAL_STRING("   ^ -- 4/7 -- v", backend.last.lines[3]);
  TEST_ASSERT_EQUAL_UINT16(3, display.textWindowPage());
  TEST_ASSERT_EQUAL_UINT32(9, display.textWindow().answerId);

  TEST_ASSERT_EQUAL(ScrollResult::AtFirst, display.scrollText(-1));
  TEST_ASSERT_EQUAL(ScrollResult::Moved, display.scrollText(1));
  display.update(200);
  TEST_ASSERT_EQUAL_STRING("l13", backend.last.lines[0]);
  TEST_ASSERT_EQUAL_STRING("   ^ -- 5/7 -- v", backend.last.lines[3]);
  TEST_ASSERT_EQUAL(ScrollResult::AtLast, display.scrollText(1));
  TEST_ASSERT_EQUAL_UINT16(4, display.textWindowPage());

  // A manual window never cycles by itself.
  display.update(60000);
  TEST_ASSERT_EQUAL_STRING("l13", backend.last.lines[0]);

  // The last page of the whole answer has no "v"; the first has no "^".
  display.showTextWindow("a\nb\nc", 0, paging(9, 6, 7, 6, true));
  display.update(60100);
  TEST_ASSERT_EQUAL_STRING("   ^ -- 7/7 --", backend.last.lines[3]);
  display.showTextWindow("a\nb\nc\nd", 0, paging(9, 0, 7, 0, true));
  display.update(60200);
  TEST_ASSERT_EQUAL_STRING("     -- 1/7 -- v", backend.last.lines[3]);
}

static void test_answer_window_initial_page_is_clamped() {
  FakeBackend backend;
  DisplayManager display(&backend);
  display.begin();
  // initialPage beyond the window's pages starts on its last one.
  display.showTextWindow("a\nb\nc\nd\ne\nf", 0, paging(2, 0, 9, 5, true));
  display.update(10);
  TEST_ASSERT_EQUAL_STRING("d", backend.last.lines[0]);
  TEST_ASSERT_EQUAL_UINT16(1, display.textWindowPage());
}

static void test_plain_text_clears_the_window() {
  FakeBackend backend;
  DisplayManager display(&backend);
  display.begin();
  display.showTextWindow("a\nb\nc\nd", 0, paging(2, 0, 2, 0, true));
  display.showText("plain", 0);
  TEST_ASSERT_EQUAL_UINT32(0, display.textWindow().answerId);
  display.update(10);
  TEST_ASSERT_EQUAL_STRING("plain", backend.last.lines[0]);
  TEST_ASSERT_EQUAL(ScrollResult::NotPaged, display.scrollText(1));
}

static void test_answer_window_survives_a_panel_outage() {
  FakeBackend backend;
  DisplayManager display(&backend);
  display.begin();
  display.showTextWindow("l1\nl2\nl3\nl4\nl5\nl6", 5000, paging(4, 0, 9, 0, true));
  display.update(0);
  display.scrollText(1);
  display.update(10);
  TEST_ASSERT_EQUAL_STRING("l4", backend.last.lines[0]);
  backend.presentResult = DisplayBackendResult::Failed;
  backend.beginResult = DisplayBackendResult::NotResponding;
  display.invalidate();
  display.update(20);  // the draw fails
  TEST_ASSERT_EQUAL(DisplayState::RenderFailed, display.status().state);
  for (uint32_t t = 21; t < 60000; t += 7) display.update(t);  // 60 s without a panel
  TEST_ASSERT_EQUAL_UINT32(4, display.textWindow().answerId);  // still in RAM
  TEST_ASSERT_EQUAL_UINT16(1, display.textWindowPage());       // same position
  backend.beginResult = DisplayBackendResult::Ok;
  backend.presentResult = DisplayBackendResult::Ok;
  uint32_t t = 60000;
  for (; display.status().state != DisplayState::Ready && t < 120000; ++t) display.update(t);
  display.update(t);
  TEST_ASSERT_EQUAL_STRING("l4", backend.last.lines[0]);  // the same page, redrawn
  TEST_ASSERT_NOT_NULL(strstr(backend.last.lines[3], "2/9"));
}

int main(int, char**) {
  UNITY_BEGIN();
  RUN_TEST(test_no_backend_reports_no_backend_and_draws_nothing);
  RUN_TEST(test_backend_init_failures);
  RUN_TEST(test_startup_and_status_frames);
  RUN_TEST(test_redraw_only_on_change);
  RUN_TEST(test_invalid_status_is_rejected_without_change);
  RUN_TEST(test_message_timer_starts_at_first_update);
  RUN_TEST(test_error_screen_has_priority_and_blocks_messages);
  RUN_TEST(test_text_wrapping_sanitizing_and_truncation);
  RUN_TEST(test_render_failure_and_recovery);
  RUN_TEST(test_recovery_backoff_doubles_to_30_s_and_redraws);
  RUN_TEST(test_boot_init_failure_is_retried);
  RUN_TEST(test_answer_window_survives_a_panel_outage);
  RUN_TEST(test_clear_shows_blank);
  RUN_TEST(test_answer_window_paging_and_edges);
  RUN_TEST(test_answer_window_initial_page_is_clamped);
  RUN_TEST(test_plain_text_clears_the_window);
  return UNITY_END();
}
