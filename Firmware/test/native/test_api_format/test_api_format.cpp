// Module 20 host tests: JsonWriter, JsonReader and the HTTP API documents.
#include <string.h>
#include <unity.h>

#include "ApiJson.h"
#include "DeviceId.h"
#include "EnumNames.h"
#include "Json.h"

using namespace visionx;

void setUp() {}
void tearDown() {}

void test_writer_structure_and_escapes() {
  char buf[256];
  JsonWriter w(buf, sizeof(buf));
  w.beginObject();
  w.fieldString("s", "a\"b\\c\nd\x01");
  w.fieldInt("neg", -42);
  w.fieldUint("big", 18446744073709551615ull);
  w.fieldBool("t", true);
  w.fieldNull("n");
  w.key("arr");
  w.beginArray();
  w.integer(1);
  w.string("x");
  w.beginObject();
  w.endObject();
  w.endArray();
  w.endObject();
  TEST_ASSERT_TRUE(w.ok());
  TEST_ASSERT_EQUAL_STRING(
      "{\"s\":\"a\\\"b\\\\c\\nd\\u0001\",\"neg\":-42,\"big\":18446744073709551615,\"t\":true,"
      "\"n\":null,\"arr\":[1,\"x\",{}]}",
      buf);
}

void test_writer_int64_min_and_utf8() {
  char buf[64];
  JsonWriter w(buf, sizeof(buf));
  w.beginArray();
  w.integer(INT64_MIN);
  w.string("Nirupam\xE2\x80\x99s");
  w.endArray();
  TEST_ASSERT_TRUE(w.ok());
  TEST_ASSERT_EQUAL_STRING("[-9223372036854775808,\"Nirupam\xE2\x80\x99s\"]", buf);
}

void test_writer_overflow_and_unclosed() {
  char small[8];
  JsonWriter w(small, sizeof(small));
  w.beginObject();
  w.fieldString("key", "value");
  w.endObject();
  TEST_ASSERT_FALSE(w.ok());
  TEST_ASSERT_TRUE(strlen(small) < sizeof(small));  // still terminated, never past the end
  char buf[32];
  JsonWriter open(buf, sizeof(buf));
  open.beginObject();
  TEST_ASSERT_FALSE(open.ok());
}

void test_reader_strings_and_escapes() {
  const char json[] =
      " { \"skip\": {\"text\": \"nested\"}, \"list\": [1, {\"a\": null}], "
      "\"text\": \"Line 1\\nCaf\\u00e9 \\\"q\\\" \\ud83d\\ude00\" } ";
  char out[64];
  bool truncated = true;
  TEST_ASSERT_TRUE(JsonReader::getString(json, strlen(json), "text", out, sizeof(out), &truncated));
  TEST_ASSERT_FALSE(truncated);
  TEST_ASSERT_EQUAL_STRING("Line 1\nCaf\xC3\xA9 \"q\" \xF0\x9F\x98\x80", out);
  char tiny[5];
  TEST_ASSERT_TRUE(JsonReader::getString(json, strlen(json), "text", tiny, sizeof(tiny), &truncated));
  TEST_ASSERT_TRUE(truncated);
  TEST_ASSERT_EQUAL_STRING("Line", tiny);
  TEST_ASSERT_FALSE(JsonReader::getString(json, strlen(json), "missing", out, sizeof(out), nullptr));
  TEST_ASSERT_FALSE(JsonReader::getString(json, strlen(json), "a", out, sizeof(out), nullptr));
}

void test_reader_numbers_bools_and_malformed() {
  const char json[] = "{\"durationMs\": 15000, \"slot\": -2, \"f\": 1.5, \"on\": true}";
  int64_t v = 0;
  TEST_ASSERT_TRUE(JsonReader::getInt(json, strlen(json), "durationMs", v));
  TEST_ASSERT_EQUAL_INT64(15000, v);
  TEST_ASSERT_TRUE(JsonReader::getInt(json, strlen(json), "slot", v));
  TEST_ASSERT_EQUAL_INT64(-2, v);
  TEST_ASSERT_FALSE(JsonReader::getInt(json, strlen(json), "f", v));  // not an integer
  bool b = false;
  TEST_ASSERT_TRUE(JsonReader::getBool(json, strlen(json), "on", b));
  TEST_ASSERT_TRUE(b);
  char out[8];
  TEST_ASSERT_FALSE(JsonReader::getString(json, strlen(json), "slot", out, sizeof(out), nullptr));
  const char broken[] = "{\"text\" \"x\"}";
  TEST_ASSERT_FALSE(JsonReader::getString(broken, strlen(broken), "text", out, sizeof(out), nullptr));
  const char notObject[] = "[\"text\"]";
  TEST_ASSERT_FALSE(
      JsonReader::getString(notObject, strlen(notObject), "text", out, sizeof(out), nullptr));
  const char big[] = "{\"n\": 99999999999999999999}";
  TEST_ASSERT_FALSE(JsonReader::getInt(big, strlen(big), "n", v));
  // Only the given length is read (no terminator needed).
  const char cut[] = "{\"text\":\"abc\"}";
  TEST_ASSERT_FALSE(JsonReader::getString(cut, 10, "text", out, sizeof(out), nullptr));
}

void test_status_document_is_complete_json() {
  DeviceSnapshot s;
  memset(&s, 0, sizeof(s));
  s.valid = true;
  s.uptimeMs = 1234;
  s.state = OperatingState::Idle;
  s.faultText = "";
  s.camera.state = CameraState::Ready;
  s.storage.state = StorageState::Ready;
  s.storage.capacityKnown = true;
  s.storage.totalBytes = 31914983424ull;
  s.storage.freeBytes = 30700000000ull;
  s.storage.imageCountKnown = true;
  s.storage.imageCount = 37;
  s.network.wifiState = WiFiState::StationConnected;
  s.network.connected = true;
  strcpy(s.network.ssid, "Nirupam_2.4G");
  strcpy(s.network.ipv4, "192.168.1.23");
  s.network.rssiDbm = -54;
  s.network.manualSlot = -1;
  s.network.currentSlot = 0;
  s.recentErrorCount = 1;
  s.recentErrors[0].sequence = 1;
  s.recentErrors[0].source = ErrorSource::Camera;
  s.recentErrors[0].severity = ErrorSeverity::Error;
  s.recentErrors[0].event = ErrorEvent::CaptureFailed;
  s.recentErrors[0].code = static_cast<uint16_t>(CameraError::CaptureFailed);
  ApiClientActivity clients;
  memset(&clients, 0, sizeof(clients));
  clients.webSocketClients = 1;
  clients.requestSeen = true;
  clients.lastRequestMs = 1000;

  static char buf[6144];
  JsonWriter w(buf, sizeof(buf));
  writeStatusJson(w, s, clients, 1234);
  TEST_ASSERT_TRUE(w.ok());
  TEST_ASSERT_NOT_NULL(strstr(buf, "{\"apiVersion\":2,\"device\":{\"state\":\"Idle\",\"uptimeMs\":1234"));
  TEST_ASSERT_NOT_NULL(strstr(buf, "\"totalBytes\":31914983424"));
  TEST_ASSERT_NOT_NULL(strstr(buf, "\"imageCount\":37"));
  TEST_ASSERT_NOT_NULL(strstr(buf, "\"ssid\":\"Nirupam_2.4G\""));
  TEST_ASSERT_NOT_NULL(strstr(buf, "\"rssiDbm\":-54"));
  TEST_ASSERT_NOT_NULL(strstr(buf, "\"mode\":\"automatic\",\"manualSlot\":null"));
  TEST_ASSERT_NOT_NULL(strstr(buf, "\"webSocket\":1,\"lastRequestAgeMs\":234,\"bluetooth\":0"));
  TEST_ASSERT_NOT_NULL(strstr(buf, "\"codeName\":\"CaptureFailed\""));
  TEST_ASSERT_NULL(strstr(buf, "assword"));  // no passphrase field exists
  TEST_ASSERT_NOT_NULL(strstr(buf, "\"lastVideoId\":null"));
  TEST_ASSERT_NOT_NULL(strstr(buf, "\"active\":false,\"stopping\":false"));
  TEST_ASSERT_NOT_NULL(strstr(buf, "\"answer\":null"));
  TEST_ASSERT_NULL(strstr(buf, "sleeping"));  // standby no longer exists
  // Diagnostics not read yet: every value is null, never a made-up zero.
  TEST_ASSERT_NOT_NULL(strstr(buf, "\"analysis\":{\"inFlight\":false,\"requests\":0,"
                                   "\"ignoredWhileInFlight\":0}"));
  TEST_ASSERT_NOT_NULL(strstr(buf, "\"internalHeapFreeBytes\":null"));
  TEST_ASSERT_NOT_NULL(
      strstr(buf, "\"stackFreeBytes\":{\"loop\":null,\"http\":null,\"ble\":null}"));
  TEST_ASSERT_NOT_NULL(strstr(buf, "\"loopWatchdog\":false"));

  // Recording, finalizing, with an answer window on the display.
  s.state = OperatingState::Recording;
  s.recordingStopping = true;
  s.lastVideoSequence = 4;
  s.displayWindow.answerId = 12;
  s.displayWindow.firstPage = 6;
  s.displayWindow.totalPages = 9;
  s.displayWindowPage = 7;
  JsonWriter w2(buf, sizeof(buf));
  writeStatusJson(w2, s, clients, 1234);
  TEST_ASSERT_TRUE(w2.ok());
  TEST_ASSERT_NOT_NULL(strstr(buf, "\"lastVideoId\":4"));
  TEST_ASSERT_NOT_NULL(strstr(buf, "\"active\":true,\"stopping\":true"));
  TEST_ASSERT_NOT_NULL(strstr(buf, "\"answer\":{\"id\":12,\"page\":7,\"pages\":9}"));
}

void test_status_reports_diagnostics_display_health_and_analysis() {
  DeviceSnapshot s;
  memset(&s, 0, sizeof(s));
  s.valid = true;
  s.faultText = "";
  s.network.manualSlot = -1;
  s.network.currentSlot = -1;
  s.display.state = DisplayState::RenderFailed;
  s.display.renderFailures = 2;
  s.display.initFailures = 3;
  s.display.recoveryAttempts = 4;
  s.display.recoveries = 1;
  s.display.retryDelayMs = 8000;
  s.touch.edgesReplayed = 120;
  s.touch.edgeOverflows = 1;
  s.touch.droppedEvents = 0;
  s.touch.rejectedGlitches = 5;
  s.analyzeInFlight = true;
  s.analyzeRequests = 6;
  s.analyzeIgnored = 2;
  SystemDiagnostics& d = s.diagnostics;
  d.memoryValid = true;
  d.internalHeapFreeBytes = 181234;
  d.internalHeapMinFreeBytes = 150000;
  d.internalLargestFreeBlockBytes = 110592;
  d.psramFreeBytes = 8000000;
  d.loopStackFreeBytes = 4100;
  d.httpStackFreeBytes = 2900;
  d.bleStackFreeBytes = -1;  // BLE worker not running
  d.loopMaxMs = 412;
  d.loopStalls = 3;
  d.loopStallThresholdMs = 200;
  ApiClientActivity clients;
  memset(&clients, 0, sizeof(clients));

  static char buf[6144];
  JsonWriter w(buf, sizeof(buf));
  writeStatusJson(w, s, clients, 1234);
  TEST_ASSERT_TRUE(w.ok());
  TEST_ASSERT_NOT_NULL(strstr(buf, "\"state\":\"RenderFailed\""));
  TEST_ASSERT_NOT_NULL(strstr(buf, "\"renderFailures\":2,\"initFailures\":3,"
                                   "\"recoveryAttempts\":4,\"recoveries\":1,"
                                   "\"retryDelayMs\":8000"));
  TEST_ASSERT_NOT_NULL(strstr(buf, "\"edgesReplayed\":120,\"edgeOverflows\":1,"
                                   "\"droppedEvents\":0,\"rejectedGlitches\":5"));
  TEST_ASSERT_NOT_NULL(strstr(buf, "\"analysis\":{\"inFlight\":true,\"requests\":6,"
                                   "\"ignoredWhileInFlight\":2}"));
  TEST_ASSERT_NOT_NULL(strstr(
      buf, "\"diagnostics\":{\"internalHeapFreeBytes\":181234,"
           "\"internalHeapMinFreeBytes\":150000,\"internalLargestFreeBlockBytes\":110592,"
           "\"psramFreeBytes\":8000000,"
           "\"stackFreeBytes\":{\"loop\":4100,\"http\":2900,\"ble\":null},"
           "\"loopMaxMs\":412,\"loopStalls\":3,\"loopStallThresholdMs\":200,"
           "\"loopWatchdog\":false}"));
}

void test_device_and_boot_ids() {
  const uint8_t mac[6] = {0x34, 0x85, 0x18, 0x0A, 0xBC, 0xEF};
  char id[kDeviceIdLength + 1];
  formatDeviceId(mac, id);
  TEST_ASSERT_EQUAL_STRING("vx-3485180abcef", id);
  TEST_ASSERT_EQUAL_UINT32(15, strlen(id));

  char boot[9];
  formatBootId(0x0000ABCDu, boot);
  TEST_ASSERT_EQUAL_STRING("0000abcd", boot);
  formatBootId(0xDEADBEEFu, boot);
  TEST_ASSERT_EQUAL_STRING("deadbeef", boot);

  char buf[256];
  JsonWriter h(buf, sizeof(buf));
  writeHelloJson(h, 500, id, nullptr);
  TEST_ASSERT_TRUE(h.ok());
  TEST_ASSERT_NOT_NULL(strstr(buf, "\"event\":\"DEVICE_CONNECTED\""));
  TEST_ASSERT_NOT_NULL(strstr(buf, "\"apiVersion\":2"));
  // v2: cardId and bootId follow deviceId (null without a snapshot).
  TEST_ASSERT_NOT_NULL(
      strstr(buf, "\"deviceId\":\"vx-3485180abcef\",\"cardId\":null,\"bootId\":null}"));
  JsonWriter h2(buf, sizeof(buf));
  writeHelloJson(h2, 500, "", nullptr);
  TEST_ASSERT_NOT_NULL(strstr(buf, "\"deviceId\":null,"));
  static DeviceSnapshot snap;
  memset(&snap, 0, sizeof(snap));
  snap.valid = true;
  snap.bootId = 0x00C0FFEEu;
  snap.storage.cardIdKnown = true;
  strcpy(snap.storage.cardId, "0123456789abcdef");
  JsonWriter h3(buf, sizeof(buf));
  writeHelloJson(h3, 500, id, &snap);
  TEST_ASSERT_TRUE(h3.ok());
  TEST_ASSERT_NOT_NULL(strstr(
      buf, "\"deviceId\":\"vx-3485180abcef\",\"cardId\":\"0123456789abcdef\",\"bootId\":\"00c0ffee\"}"));
}

void test_display_request_id_is_optional_and_bounded() {
  uint32_t id = 99;
  const char* absent = "{\"text\":\"hi\"}";
  TEST_ASSERT_NULL(readDisplayRequestId(absent, strlen(absent), id));
  TEST_ASSERT_EQUAL_UINT32(0, id);
  const char* ok = "{\"text\":\"hi\",\"requestId\":7}";
  TEST_ASSERT_NULL(readDisplayRequestId(ok, strlen(ok), id));
  TEST_ASSERT_EQUAL_UINT32(7, id);
  const char* top = "{\"requestId\":2147483647}";
  TEST_ASSERT_NULL(readDisplayRequestId(top, strlen(top), id));
  TEST_ASSERT_EQUAL_UINT32(2147483647u, id);
  const char* zero = "{\"requestId\":0}";
  TEST_ASSERT_NOT_NULL(readDisplayRequestId(zero, strlen(zero), id));
  TEST_ASSERT_EQUAL_UINT32(0, id);
  const char* big = "{\"requestId\":2147483648}";
  TEST_ASSERT_NOT_NULL(readDisplayRequestId(big, strlen(big), id));
  const char* neg = "{\"requestId\":-3}";
  TEST_ASSERT_NOT_NULL(readDisplayRequestId(neg, strlen(neg), id));
}

void test_new_v1_control_events() {
  char buf[256];
  ApiEvent e;
  memset(&e, 0, sizeof(e));
  e.type = ApiEventType::AnalyzeMedia;
  e.source = ApiEventSource::Encoder;
  e.timeMs = 9000;
  e.value0 = 41;
  e.value1 = 0;
  e.value2 = 3;
  e.value3 = 0x0000ABCD;  // bootId
  JsonWriter a(buf, sizeof(buf));
  writeEventJson(a, e);
  TEST_ASSERT_TRUE(a.ok());
  TEST_ASSERT_EQUAL_STRING(
      "{\"event\":\"ANALYZE_MEDIA\",\"timeMs\":9000,\"source\":\"encoder\",\"photoId\":41,"
      "\"videoId\":null,\"requestId\":3,\"bootId\":\"0000abcd\"}",
      buf);
  e.value3 = static_cast<int32_t>(0xDEADBEEFu);
  JsonWriter a2(buf, sizeof(buf));
  writeEventJson(a2, e);
  TEST_ASSERT_NOT_NULL(strstr(buf, "\"requestId\":3,\"bootId\":\"deadbeef\"}"));

  e.type = ApiEventType::DisplayPageRequest;
  e.value0 = 12;
  e.value1 = 6;
  e.value2 = 1;
  JsonWriter d(buf, sizeof(buf));
  writeEventJson(d, e);
  TEST_ASSERT_EQUAL_STRING(
      "{\"event\":\"DISPLAY_PAGE_REQUEST\",\"timeMs\":9000,\"source\":\"encoder\","
      "\"answerId\":12,\"page\":6,\"direction\":1}",
      buf);

  e.type = ApiEventType::VideoStopping;
  e.source = ApiEventSource::Touch;
  e.value0 = 4321;
  JsonWriter v(buf, sizeof(buf));
  writeEventJson(v, e);
  TEST_ASSERT_EQUAL_STRING(
      "{\"event\":\"VIDEO_STOPPING\",\"timeMs\":9000,\"source\":\"touch\",\"elapsedMs\":4321}",
      buf);
}

void test_read_text_paging() {
  TextPaging p;
  const char plain[] = "{\"text\":\"hi\"}";
  TEST_ASSERT_NULL(readTextPaging(plain, strlen(plain), p));
  TEST_ASSERT_EQUAL_UINT32(0, p.answerId);

  const char ok[] = "{\"text\":\"x\",\"answerId\":5,\"firstPage\":6,\"totalPages\":9,\"page\":7}";
  TEST_ASSERT_NULL(readTextPaging(ok, strlen(ok), p));
  TEST_ASSERT_EQUAL_UINT32(5, p.answerId);
  TEST_ASSERT_EQUAL_UINT16(6, p.firstPage);
  TEST_ASSERT_EQUAL_UINT16(9, p.totalPages);
  TEST_ASSERT_EQUAL_UINT16(7, p.initialPage);
  TEST_ASSERT_TRUE(p.manual);  // default

  const char autoCycle[] = "{\"answerId\":5,\"totalPages\":2,\"manual\":false}";
  TEST_ASSERT_NULL(readTextPaging(autoCycle, strlen(autoCycle), p));
  TEST_ASSERT_FALSE(p.manual);
  TEST_ASSERT_EQUAL_UINT16(0, p.firstPage);

  const char* bad[] = {
      "{\"answerId\":0,\"totalPages\":2}",
      "{\"answerId\":5}",
      "{\"answerId\":5,\"totalPages\":0}",
      "{\"answerId\":5,\"totalPages\":2001}",
      "{\"answerId\":5,\"totalPages\":4,\"firstPage\":4}",
      "{\"answerId\":5,\"totalPages\":4,\"firstPage\":2,\"page\":1}",
      "{\"answerId\":5,\"totalPages\":4,\"page\":4}",
      "{\"answerId\":-3,\"totalPages\":4}",
  };
  for (size_t i = 0; i < sizeof(bad) / sizeof(bad[0]); ++i) {
    TEST_ASSERT_NOT_NULL_MESSAGE(readTextPaging(bad[i], strlen(bad[i]), p), bad[i]);
  }
}

void test_event_and_list_documents() {
  char buf[512];
  ApiEvent e;
  memset(&e, 0, sizeof(e));
  e.type = ApiEventType::CaptureComplete;
  e.source = ApiEventSource::Touch;
  e.timeMs = 5000;
  e.value0 = 38;
  e.value1 = 48211;
  strcpy(e.text, "IMG_000038.jpg");
  JsonWriter w(buf, sizeof(buf));
  writeEventJson(w, e);
  TEST_ASSERT_TRUE(w.ok());
  TEST_ASSERT_EQUAL_STRING(
      "{\"event\":\"CAPTURE_COMPLETE\",\"timeMs\":5000,\"source\":\"touch\",\"photo\":{\"id\":38,"
      "\"name\":\"IMG_000038.jpg\",\"sizeBytes\":48211,\"crc32\":null,\"crcOffset\":null,"
      "\"capturedAt\":null,\"timeValid\":false}}",
      buf);
  e.media.crcKnown = true;
  e.media.crc32 = 0x0A1B2C3Du;
  e.media.crcOffset = 0;
  e.media.capturedAtMs = 1767225600123ull;
  JsonWriter wm(buf, sizeof(buf));
  writeEventJson(wm, e);
  TEST_ASSERT_TRUE(wm.ok());
  TEST_ASSERT_NOT_NULL(strstr(buf, "\"sizeBytes\":48211,\"crc32\":\"0a1b2c3d\",\"crcOffset\":0,"
                                   "\"capturedAt\":1767225600123,\"timeValid\":true}}"));
  memset(&e.media, 0, sizeof(e.media));

  e.type = ApiEventType::EncoderRotation;
  e.source = ApiEventSource::Encoder;
  e.value0 = -2;
  e.value1 = 7;
  JsonWriter r(buf, sizeof(buf));
  writeEventJson(r, e);
  TEST_ASSERT_EQUAL_STRING(
      "{\"event\":\"ENCODER_ROTATION\",\"timeMs\":5000,\"source\":\"encoder\",\"delta\":-2,"
      "\"position\":7}",
      buf);

  StorageImageInfo photos[2];
  memset(photos, 0, sizeof(photos));
  strcpy(photos[0].name, "IMG_000037.jpg");
  photos[0].sequence = 37;
  photos[0].sizeBytes = 100;
  strcpy(photos[1].name, "IMG_000036.jpg");
  photos[1].sequence = 36;
  photos[1].sizeBytes = 200;
  JsonWriter l(buf, sizeof(buf));
  photos[0].meta.crcKnown = true;
  photos[0].meta.crc32 = 0xCBF43926u;
  photos[0].meta.capturedAtMs = 1767225600000ull;
  const ListPage page = {0, false, 0, 2};
  writePhotoListJson(l, photos, 2, 37, page, true);
  TEST_ASSERT_TRUE(l.ok());
  TEST_ASSERT_EQUAL_STRING(
      "{\"total\":37,\"offset\":0,\"before\":null,\"after\":null,\"limit\":2,\"more\":true,"
      "\"photos\":["
      "{\"id\":37,\"name\":\"IMG_000037.jpg\",\"sizeBytes\":100,\"crc32\":\"cbf43926\","
      "\"crcOffset\":0,\"capturedAt\":1767225600000,\"timeValid\":true},"
      "{\"id\":36,\"name\":\"IMG_000036.jpg\",\"sizeBytes\":200,\"crc32\":null,"
      "\"crcOffset\":null,\"capturedAt\":null,\"timeValid\":false}]}",
      buf);

  StorageVideoInfo videos[1];
  memset(videos, 0, sizeof(videos));
  strcpy(videos[0].name, "VID_000004.avi");
  videos[0].sequence = 4;
  videos[0].sizeBytes = 9000;
  videos[0].meta.crcKnown = true;
  videos[0].meta.crc32 = 0x01020304u;
  videos[0].meta.crcOffset = 224;
  const ListPage after = {0, true, 3, 10};
  JsonWriter v(buf, sizeof(buf));
  writeVideoListJson(v, videos, 1, 4, after, false);
  TEST_ASSERT_TRUE(v.ok());
  TEST_ASSERT_NOT_NULL(strstr(buf, "{\"total\":4,\"before\":null,\"after\":3,\"limit\":10,\"more\":false,"));
  TEST_ASSERT_NOT_NULL(strstr(buf, "\"crc32\":\"01020304\",\"crcOffset\":224,\"capturedAt\":null,"
                                   "\"timeValid\":false}"));
}

// ---- protocol v2 -----------------------------------------------------------

void test_info_fields_v2() {
  static DeviceSnapshot s;
  memset(&s, 0, sizeof(s));
  static char buf[1024];
  JsonWriter w(buf, sizeof(buf));
  w.beginObject();
  writeInfoFields(w, true, "vx-3485180abcef", nullptr, 1000);
  w.endObject();
  TEST_ASSERT_TRUE(w.ok());
  TEST_ASSERT_EQUAL_STRING(
      "{\"name\":\"VisionX V1\",\"apiVersion\":2,\"firmware\":\"1.5.0\",\"authRequired\":true,"
      "\"pairingCodeExists\":true,\"deviceId\":\"vx-3485180abcef\",\"cardId\":null,"
      "\"bootId\":null,\"displayWindowPages\":7,\"displayTextMaxBytes\":480,"
      "\"time\":{\"valid\":false,\"epochMs\":null},"
      "\"features\":[\"range\",\"crc32\",\"mediaIndex\",\"after\",\"analysisGuard\"]}",
      buf);

  s.valid = true;
  s.uptimeMs = 1000;
  s.bootId = 0xDEADBEEFu;
  s.storage.cardIdKnown = true;
  strcpy(s.storage.cardId, "00ff00ff00ff00ff");
  s.timeValid = true;
  s.epochMs = 1767225600000ull;
  JsonWriter w2(buf, sizeof(buf));
  w2.beginObject();
  writeInfoFields(w2, false, "", &s, 1250);  // 250 ms after the snapshot
  w2.endObject();
  TEST_ASSERT_TRUE(w2.ok());
  TEST_ASSERT_NOT_NULL(strstr(buf, "\"pairingCodeExists\":false,\"deviceId\":null,"
                                   "\"cardId\":\"00ff00ff00ff00ff\",\"bootId\":\"deadbeef\","));
  TEST_ASSERT_NOT_NULL(strstr(buf, "\"time\":{\"valid\":true,\"epochMs\":1767225600250}"));

  // displayWindowPages: how many 3x21 pages one POST /api/display text holds.
  TEST_ASSERT_EQUAL_UINT32(66, kApiDisplayPageBytes);
  TEST_ASSERT_EQUAL_UINT32(7, kApiDisplayWindowPages);
}

void test_status_v2_fields() {
  static DeviceSnapshot s;
  memset(&s, 0, sizeof(s));
  s.valid = true;
  s.uptimeMs = 5000;
  s.faultText = "";
  s.bootId = 0x00000001u;
  s.storage.cardIdKnown = true;
  strcpy(s.storage.cardId, "0123456789abcdef");
  s.storage.metadataReady = true;
  s.storage.metadataErrors = 2;
  ApiClientActivity clients;
  memset(&clients, 0, sizeof(clients));
  static char buf[6144];
  JsonWriter w(buf, sizeof(buf));
  writeStatusJson(w, s, clients, 5000);
  TEST_ASSERT_TRUE(w.ok());
  TEST_ASSERT_NOT_NULL(strstr(buf, "\"firmware\":\"1.5.0\",\"bootId\":\"00000001\","));
  TEST_ASSERT_NOT_NULL(strstr(buf, "\"cardId\":\"0123456789abcdef\",\"metadataReady\":true,"
                                   "\"metadataErrors\":2},\"time\":{\"valid\":false,\"epochMs\":null}"));
  s.storage.cardIdKnown = false;
  s.timeValid = true;
  s.epochMs = 1767225600000ull;
  JsonWriter w2(buf, sizeof(buf));
  writeStatusJson(w2, s, clients, 6000);
  TEST_ASSERT_TRUE(w2.ok());
  TEST_ASSERT_NOT_NULL(strstr(buf, "\"cardId\":null,"));
  TEST_ASSERT_NOT_NULL(strstr(buf, "\"time\":{\"valid\":true,\"epochMs\":1767225601000}"));
  s.epochMs = 0;  // valid flag without a value is never reported as a time
  JsonWriter w3(buf, sizeof(buf));
  writeStatusJson(w3, s, clients, 6000);
  TEST_ASSERT_NOT_NULL(strstr(buf, "\"time\":{\"valid\":false,\"epochMs\":null}"));
}

void test_list_paging_arguments() {
  ListPage p = {0, false, 0, 50};
  TEST_ASSERT_NULL(checkListPaging(MediaKind::Photo, false, true, 0, false, true, 0, p));
  TEST_ASSERT_EQUAL_UINT32(0, p.before);
  TEST_ASSERT_FALSE(p.afterMode);
  TEST_ASSERT_EQUAL_UINT32(50, p.limit);  // untouched
  TEST_ASSERT_NULL(checkListPaging(MediaKind::Photo, true, true, 40, false, true, 0, p));
  TEST_ASSERT_EQUAL_UINT32(40, p.before);
  TEST_ASSERT_FALSE(p.afterMode);
  // after=0 is valid: everything, oldest first.
  TEST_ASSERT_NULL(checkListPaging(MediaKind::Video, false, true, 0, true, true, 0, p));
  TEST_ASSERT_EQUAL_UINT32(0, p.before);
  TEST_ASSERT_TRUE(p.afterMode);
  TEST_ASSERT_EQUAL_UINT32(0, p.after);
  TEST_ASSERT_NULL(checkListPaging(MediaKind::Video, false, true, 0, true, true, 999999, p));
  TEST_ASSERT_EQUAL_UINT32(999999, p.after);
  TEST_ASSERT_EQUAL_STRING("before and after cannot be combined",
                           checkListPaging(MediaKind::Photo, true, true, 9, true, true, 3, p));
  TEST_ASSERT_EQUAL_STRING("after must be a photo id (0-999999)",
                           checkListPaging(MediaKind::Photo, false, true, 0, true, false, 0, p));
  TEST_ASSERT_EQUAL_STRING("after must be a video id (0-999999)",
                           checkListPaging(MediaKind::Video, false, true, 0, true, false, 0, p));
  TEST_ASSERT_EQUAL_STRING("before must be a photo id (1-999999)",
                           checkListPaging(MediaKind::Photo, true, false, 0, false, true, 0, p));
  // An invalid value is reported before the combination.
  TEST_ASSERT_EQUAL_STRING("before must be a video id (1-999999)",
                           checkListPaging(MediaKind::Video, true, false, 0, true, true, 1, p));
}

void test_enum_names() {
  TEST_ASSERT_EQUAL_STRING("MountFailed", storageResultName(StorageResult::MountFailed));
  TEST_ASSERT_EQUAL_STRING("Unknown", storageResultName(static_cast<StorageResult>(200)));
  TEST_ASSERT_EQUAL_STRING("StationIdle", wifiStateName(WiFiState::StationIdle));
  TEST_ASSERT_EQUAL_STRING("InvalidFrame", errorCodeName(ErrorSource::Camera, 7));
  TEST_ASSERT_EQUAL_STRING("ModeError", cameraStateName(CameraState::ModeError));
  TEST_ASSERT_EQUAL_STRING("ResolutionFailed",
                           errorCodeName(ErrorSource::Camera,
                                         static_cast<uint16_t>(CameraError::ResolutionFailed)));
  TEST_ASSERT_EQUAL_STRING("", errorCodeName(ErrorSource::Controller, 0));
  NetworkMode m = NetworkMode::Automatic;
  TEST_ASSERT_TRUE(parseNetworkMode("phonePriority", m));
  TEST_ASSERT_TRUE(m == NetworkMode::PhonePriority);
  TEST_ASSERT_TRUE(parseNetworkMode("manual", m));
  TEST_ASSERT_FALSE(parseNetworkMode("fastest", m));
  TEST_ASSERT_EQUAL_STRING("phonePriority", networkModeName(NetworkMode::PhonePriority));
  const ApiStatusError& limited = apiStatusError(ApiStatus::RateLimited);
  TEST_ASSERT_EQUAL_STRING("429 Too Many Requests", limited.httpStatus);
  TEST_ASSERT_EQUAL_STRING("TooManyRequests", limited.code);
}

int main(int, char**) {
  UNITY_BEGIN();
  RUN_TEST(test_writer_structure_and_escapes);
  RUN_TEST(test_writer_int64_min_and_utf8);
  RUN_TEST(test_writer_overflow_and_unclosed);
  RUN_TEST(test_reader_strings_and_escapes);
  RUN_TEST(test_reader_numbers_bools_and_malformed);
  RUN_TEST(test_status_document_is_complete_json);
  RUN_TEST(test_status_reports_diagnostics_display_health_and_analysis);
  RUN_TEST(test_device_and_boot_ids);
  RUN_TEST(test_display_request_id_is_optional_and_bounded);
  RUN_TEST(test_event_and_list_documents);
  RUN_TEST(test_new_v1_control_events);
  RUN_TEST(test_read_text_paging);
  RUN_TEST(test_info_fields_v2);
  RUN_TEST(test_status_v2_fields);
  RUN_TEST(test_list_paging_arguments);
  RUN_TEST(test_enum_names);
  return UNITY_END();
}
