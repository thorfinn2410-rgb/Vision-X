// VisionX V1 - Module 20: HTTP API JSON documents. Pure C++11.
#include "ApiJson.h"

#include <stdio.h>
#include <string.h>

#include "EnumNames.h"
#include "config.h"

namespace visionx {

namespace {

void writeWifi(JsonWriter& w, const NetworkStatus& n) {
  w.key("wifi");
  w.beginObject();
  w.fieldString("state", wifiStateName(n.wifiState));
  w.fieldBool("connected", n.connected);
  w.fieldString("ssid", n.ssid);
  w.fieldString("ipv4", n.ipv4);
  if (n.connected) {
    w.fieldInt("rssiDbm", n.rssiDbm);
    w.fieldUint("channel", n.channel);
    w.fieldUint("connectedForMs", n.connectedForMs);
  } else {
    w.fieldNull("rssiDbm");
    w.fieldNull("channel");
    w.fieldNull("connectedForMs");
  }
  w.fieldUint("reconnectCount", n.reconnectCount);
  w.fieldString("lastError", wifiErrorName(n.lastWifiError));
  w.endObject();
}

void writeSelection(JsonWriter& w, const NetworkStatus& n) {
  w.key("selection");
  w.beginObject();
  w.fieldString("mode", networkModeName(n.mode));
  if (n.manualSlot >= 0) {
    w.fieldInt("manualSlot", n.manualSlot);
  } else {
    w.fieldNull("manualSlot");
  }
  w.fieldString("policyState", networkPolicyStateName(n.policyState));
  w.fieldUint("savedCount", n.savedCount);
  if (n.currentSlot >= 0) {
    w.fieldInt("currentSlot", n.currentSlot);
  } else {
    w.fieldNull("currentSlot");
  }
  w.fieldUint("scanCount", n.scanCount);
  w.fieldUint("waitRemainingMs", n.waitRemainingMs);
  w.endObject();
}

void writeNetworkStatus(JsonWriter& w, const NetworkStatus& n) {
  writeWifi(w, n);
  writeSelection(w, n);

  w.key("gateway");
  w.beginObject();
  w.fieldBool("known", n.qualityKnown);
  if (n.qualityKnown) {
    w.fieldUint("latencyMs", n.latencyMs);
    w.fieldUint("lossPercent", n.lossPercent);
    w.fieldUint("ageMs", n.qualityAgeMs);
  } else {
    w.fieldNull("latencyMs");
    w.fieldNull("lossPercent");
    w.fieldNull("ageMs");
  }
  w.endObject();

  w.key("internet");
  w.beginObject();
  w.fieldString("state", internetStateName(n.internet));
  if (n.internet == InternetState::Reachable || n.internet == InternetState::Unreachable) {
    w.fieldUint("ageMs", n.internetAgeMs);
  } else {
    w.fieldNull("ageMs");
  }
  w.endObject();

  char host[40];
  snprintf(host, sizeof(host), "%s.local", config::kMdnsHostname);
  w.key("mdns");
  w.beginObject();
  w.fieldBool("active", n.mdnsActive);
  w.fieldString("hostname", host);
  w.endObject();

  w.key("setup");  // the setup network's passphrase is never sent
  w.beginObject();
  w.fieldString("phase", setupPhaseName(n.setupPhase));
  w.fieldString("ssid", n.setupSsid);
  w.endObject();
}

// "crc32", "crcOffset", "capturedAt", "timeValid" of one listed file
// (protocol v2). crc32/crcOffset are null when no MEDIA.IDX line matches the
// file; capturedAt is null (timeValid false) when the clock was not valid.
void writeMediaMeta(JsonWriter& w, const StorageMediaMeta& m) {
  if (m.crcKnown) {
    char crc[9];
    formatHex8(m.crc32, crc);
    w.fieldString("crc32", crc);
    w.fieldUint("crcOffset", m.crcOffset);
  } else {
    w.fieldNull("crc32");
    w.fieldNull("crcOffset");
  }
  if (m.capturedAtMs != 0) {
    w.fieldUint("capturedAt", m.capturedAtMs);
  } else {
    w.fieldNull("capturedAt");
  }
  w.fieldBool("timeValid", m.capturedAtMs != 0);
}

// {"valid":..,"epochMs":..|null}: the wall clock now, from the snapshot's
// reading at s.uptimeMs.
void writeTime(JsonWriter& w, const DeviceSnapshot* s, uint32_t nowMs) {
  w.key("time");
  w.beginObject();
  const bool valid = s != nullptr && s->valid && s->timeValid && s->epochMs != 0;
  w.fieldBool("valid", valid);
  if (valid) {
    w.fieldUint("epochMs", s->epochMs + static_cast<uint32_t>(nowMs - s->uptimeMs));
  } else {
    w.fieldNull("epochMs");
  }
  w.endObject();
}

void writeOptionalString(JsonWriter& w, const char* key, const char* value) {
  if (value != nullptr && value[0] != '\0') {
    w.fieldString(key, value);
  } else {
    w.fieldNull(key);
  }
}

void writeBootIdField(JsonWriter& w, const DeviceSnapshot* s) {
  if (s != nullptr && s->valid) {
    char boot[9];
    formatBootId(s->bootId, boot);
    w.fieldString("bootId", boot);
  } else {
    w.fieldNull("bootId");
  }
}

void writeCardIdField(JsonWriter& w, const DeviceSnapshot* s) {
  writeOptionalString(w, "cardId",
                      (s != nullptr && s->valid && s->storage.cardIdKnown) ? s->storage.cardId : "");
}

}  // namespace

void writeStatusJson(JsonWriter& w, const DeviceSnapshot& s, const ApiClientActivity& clients,
                     uint32_t nowMs) {
  w.beginObject();
  w.fieldUint("apiVersion", kApiVersion);

  w.key("device");
  w.beginObject();
  w.fieldString("state", StateMachine::stateName(s.state));
  w.fieldUint("uptimeMs", s.uptimeMs);
  w.fieldString("firmware", config::kFirmwareVersion);
  writeBootIdField(w, &s);
  w.fieldString("fault", (s.faultText != nullptr) ? s.faultText : "");
  w.fieldUint("photosSaved", s.photosSaved);
  w.fieldUint("captureFailures", s.captureFailures);
  w.fieldUint("saveFailures", s.saveFailures);
  w.fieldUint("requestsRejected", s.requestsRejected);
  if (s.lastPhotoSequence != 0) {
    w.fieldUint("lastPhotoId", s.lastPhotoSequence);
  } else {
    w.fieldNull("lastPhotoId");
  }
  if (s.lastVideoSequence != 0) {
    w.fieldUint("lastVideoId", s.lastVideoSequence);
  } else {
    w.fieldNull("lastVideoId");
  }
  w.key("recording");
  w.beginObject();
  w.fieldBool("active", s.state == OperatingState::Recording);
  w.fieldBool("stopping", s.state == OperatingState::Recording && s.recordingStopping);
  w.fieldUint("frames", s.storage.recordingFrames);
  w.fieldUint("elapsedMs", s.recordingElapsedMs);
  w.fieldUint("durationMs", s.recordingDurationMs);
  w.endObject();
  w.endObject();

  w.key("camera");
  w.beginObject();
  w.fieldString("state", cameraStateName(s.camera.state));
  w.fieldString("lastError", cameraErrorName(s.camera.lastError));
  w.fieldUint("captureFailures", s.camera.captureFailures);
  w.fieldUint("sensorPid", s.camera.sensorPid);
  w.endObject();

  w.key("storage");
  w.beginObject();
  w.fieldString("state", storageStateName(s.storage.state));
  w.fieldString("lastResult", storageResultName(s.storage.lastResult));
  w.fieldString("cardType", storageCardTypeName(s.storage.cardType));
  if (s.storage.capacityKnown) {
    w.fieldUint("totalBytes", s.storage.totalBytes);
    w.fieldUint("freeBytes", s.storage.freeBytes);
  } else {
    w.fieldNull("totalBytes");
    w.fieldNull("freeBytes");
  }
  if (s.storage.imageCountKnown) {
    w.fieldUint("imageCount", s.storage.imageCount);
  } else {
    w.fieldNull("imageCount");
  }
  w.fieldString("lastSavedName", s.storage.lastSavedName);
  if (s.storage.videoCountKnown) {
    w.fieldUint("videoCount", s.storage.videoCount);
  } else {
    w.fieldNull("videoCount");
  }
  writeCardIdField(w, &s);
  w.fieldBool("metadataReady", s.storage.metadataReady);
  w.fieldUint("metadataErrors", s.storage.metadataErrors);
  w.endObject();

  writeTime(w, &s, nowMs);

  w.key("display");
  w.beginObject();
  w.fieldString("state", displayStateName(s.display.state));
  w.fieldString("lastError", displayErrorName(s.display.lastError));
  w.fieldBool("panelFound", s.displayPanelFound);
  if (s.displayAddress != 0) {
    w.fieldUint("address", s.displayAddress);
  } else {
    w.fieldNull("address");
  }
  w.fieldUint("framesPresented", s.display.framesPresented);
  w.fieldUint("renderFailures", s.display.renderFailures);
  w.fieldUint("initFailures", s.display.initFailures);
  w.fieldUint("recoveryAttempts", s.display.recoveryAttempts);
  w.fieldUint("recoveries", s.display.recoveries);
  w.fieldUint("retryDelayMs", s.display.retryDelayMs);
  w.fieldBool("textPaged", s.displayTextPaged);
  w.fieldBool("imageShown", s.displayBitmapShown);
  if (s.displayWindow.answerId != 0) {
    w.key("answer");
    w.beginObject();
    w.fieldUint("id", s.displayWindow.answerId);
    w.fieldUint("page", s.displayWindowPage);
    w.fieldUint("pages", s.displayWindow.totalPages);
    w.endObject();
  } else {
    w.fieldNull("answer");
  }
  w.fieldUint("width", kDisplayBitmapWidth);
  w.fieldUint("height", config::kOledHeight);
  w.endObject();

  w.key("input");
  w.beginObject();
  w.key("touch");
  w.beginObject();
  w.fieldString("state", touchStateName(s.touch.state));
  w.fieldString("lastError", touchErrorName(s.touch.lastError));
  w.fieldBool("polarityProvisional", s.touch.polarityProvisional);
  w.fieldString("gestures", gestureStateName(s.gestureState));
  w.fieldUint("edgesReplayed", s.touch.edgesReplayed);
  w.fieldUint("edgeOverflows", s.touch.edgeOverflows);
  w.fieldUint("droppedEvents", s.touch.droppedEvents);
  w.fieldUint("rejectedGlitches", s.touch.rejectedGlitches);
  w.endObject();
  w.key("encoder");
  w.beginObject();
  w.fieldInt("position", s.encoderPosition);
  w.fieldBool("pressed", s.encoderPressed);
  w.endObject();
  w.endObject();

  w.key("analysis");
  w.beginObject();
  w.fieldBool("inFlight", s.analyzeInFlight);
  w.fieldUint("requests", s.analyzeRequests);
  w.fieldUint("ignoredWhileInFlight", s.analyzeIgnored);
  w.endObject();

  w.key("diagnostics");
  w.beginObject();
  const SystemDiagnostics& d = s.diagnostics;
  if (d.memoryValid) {
    w.fieldUint("internalHeapFreeBytes", d.internalHeapFreeBytes);
    w.fieldUint("internalHeapMinFreeBytes", d.internalHeapMinFreeBytes);
    w.fieldUint("internalLargestFreeBlockBytes", d.internalLargestFreeBlockBytes);
    w.fieldUint("psramFreeBytes", d.psramFreeBytes);
  } else {
    w.fieldNull("internalHeapFreeBytes");
    w.fieldNull("internalHeapMinFreeBytes");
    w.fieldNull("internalLargestFreeBlockBytes");
    w.fieldNull("psramFreeBytes");
  }
  w.key("stackFreeBytes");
  w.beginObject();
  const char* const stackNames[] = {"loop", "http", "ble"};
  const int32_t stackValues[] = {d.loopStackFreeBytes, d.httpStackFreeBytes, d.bleStackFreeBytes};
  for (size_t i = 0; i < 3; ++i) {
    if (d.memoryValid && stackValues[i] >= 0) {
      w.fieldUint(stackNames[i], static_cast<uint32_t>(stackValues[i]));
    } else {
      w.fieldNull(stackNames[i]);
    }
  }
  w.endObject();
  w.fieldUint("loopMaxMs", d.loopMaxMs);
  w.fieldUint("loopStalls", d.loopStalls);
  w.fieldUint("loopStallThresholdMs", d.loopStallThresholdMs);
  w.fieldBool("loopWatchdog", false);  // not enabled: see README (watchdog decision)
  w.endObject();

  w.key("network");
  w.beginObject();
  writeNetworkStatus(w, s.network);
  w.key("clients");
  w.beginObject();
  w.fieldUint("webSocket", clients.webSocketClients);
  if (clients.requestSeen) {
    w.fieldUint("lastRequestAgeMs", static_cast<uint32_t>(nowMs - clients.lastRequestMs));
  } else {
    w.fieldNull("lastRequestAgeMs");
  }
  w.fieldUint("bluetooth", clients.bleClients);  // 1.3: authenticated BLE client
  w.endObject();
  w.endObject();

  w.key("errors");
  w.beginObject();
  w.fieldUint("warnings", s.errorStats.warnings);
  w.fieldUint("errors", s.errorStats.errors);
  w.fieldUint("criticals", s.errorStats.criticals);
  w.key("recent");
  w.beginArray();
  const size_t n = (s.recentErrorCount < kApiRecentErrors) ? s.recentErrorCount : kApiRecentErrors;
  for (size_t i = 0; i < n; ++i) {
    const ErrorRecord& r = s.recentErrors[i];
    w.beginObject();
    w.fieldUint("sequence", r.sequence);
    w.fieldUint("timeMs", r.timeMs);
    w.fieldString("source", ErrorManager::sourceName(r.source));
    w.fieldString("severity", ErrorManager::severityName(r.severity));
    w.fieldString("event", ErrorManager::eventName(r.event));
    w.fieldUint("code", r.code);
    w.fieldString("codeName", errorCodeName(r.source, r.code));
    w.endObject();
  }
  w.endArray();
  w.endObject();

  w.endObject();
}

void writeNetworkJson(JsonWriter& w, const NetworkInfo& info, const NetworkStatus& status) {
  w.beginObject();
  w.fieldString("mode", networkModeName(info.mode));
  if (info.manualSlot >= 0) {
    w.fieldInt("manualSlot", info.manualSlot);
  } else {
    w.fieldNull("manualSlot");
  }
  writeNetworkStatus(w, status);

  w.key("saved");
  w.beginArray();
  const size_t saved = (info.savedCount < NetworkStore::kMaxNetworks) ? info.savedCount
                                                                      : NetworkStore::kMaxNetworks;
  for (size_t i = 0; i < saved; ++i) {
    const SavedNetwork& n = info.saved[i];
    w.beginObject();
    w.fieldUint("slot", n.slot);
    w.fieldString("ssid", n.ssid);
    w.fieldBool("phoneHotspot", n.phoneHotspot);
    w.fieldBool("open", n.open);
    w.fieldUint("successes", n.successes);
    w.fieldBool("current", status.currentSlot == static_cast<int>(n.slot));
    const NetworkQuality& q = info.savedQuality[i];
    if (q.known) {
      w.key("gateway");
      w.beginObject();
      w.fieldUint("latencyMs", q.latencyMs);
      w.fieldUint("lossPercent", q.lossPercent);
      w.endObject();
    } else {
      w.fieldNull("gateway");
    }
    if (info.savedScored[i]) {
      w.fieldInt("score", info.savedScore[i]);
    } else {
      w.fieldNull("score");
    }
    w.endObject();
  }
  w.endArray();

  w.key("scan");
  w.beginObject();
  w.fieldUint("id", info.scanId);
  w.key("networks");
  w.beginArray();
  const size_t scanned = (info.scanCount < NetworkSupervisor::kMaxScanEntries)
                             ? info.scanCount
                             : NetworkSupervisor::kMaxScanEntries;
  for (size_t i = 0; i < scanned; ++i) {
    const NetworkScanEntry& e = info.scan[i];
    char ssid[sizeof(e.ssid)];
    memcpy(ssid, e.ssid, sizeof(ssid));
    ssid[sizeof(ssid) - 1] = '\0';
    bool isSaved = false;
    for (size_t j = 0; j < saved; ++j) {
      if (strcmp(info.saved[j].ssid, ssid) == 0) {
        isSaved = true;
        break;
      }
    }
    w.beginObject();
    w.fieldString("ssid", ssid);
    w.fieldInt("rssiDbm", e.rssi);
    w.fieldUint("channel", e.channel);
    w.fieldBool("secured", e.secured);
    w.fieldBool("saved", isSaved);
    w.endObject();
  }
  w.endArray();
  w.endObject();
  w.endObject();
}

void writePhotoJson(JsonWriter& w, uint32_t sequence, const char* name, uint32_t sizeBytes,
                    const StorageMediaMeta& meta) {
  w.beginObject();
  w.fieldUint("id", sequence);
  w.fieldString("name", name);
  w.fieldUint("sizeBytes", sizeBytes);
  writeMediaMeta(w, meta);
  w.endObject();
}

namespace {

void writePageFields(JsonWriter& w, const ListPage& page) {
  if (page.before != 0) {
    w.fieldUint("before", page.before);
  } else {
    w.fieldNull("before");
  }
  if (page.afterMode) {
    w.fieldUint("after", page.after);
  } else {
    w.fieldNull("after");
  }
  w.fieldUint("limit", page.limit);
}

}  // namespace

const char* checkListPaging(MediaKind kind, bool hasBefore, bool beforeValid, uint32_t before,
                            bool hasAfter, bool afterValid, uint32_t after, ListPage& page) {
  const bool photo = kind == MediaKind::Photo;
  if (hasBefore && !beforeValid) {
    return photo ? "before must be a photo id (1-999999)" : "before must be a video id (1-999999)";
  }
  if (hasAfter && !afterValid) {
    return photo ? "after must be a photo id (0-999999)" : "after must be a video id (0-999999)";
  }
  if (hasBefore && hasAfter) {
    return "before and after cannot be combined";
  }
  page.before = hasBefore ? before : 0;
  page.afterMode = hasAfter;
  page.after = hasAfter ? after : 0;
  return nullptr;
}

void writePhotoListJson(JsonWriter& w, const StorageImageInfo* photos, size_t count,
                        uint32_t total, const ListPage& page, bool more) {
  w.beginObject();
  w.fieldUint("total", total);
  w.fieldUint("offset", 0);  // v1 compatibility: paging uses "before"
  writePageFields(w, page);
  w.fieldBool("more", more);
  w.key("photos");
  w.beginArray();
  for (size_t i = 0; photos != nullptr && i < count; ++i) {
    writePhotoJson(w, photos[i].sequence, photos[i].name, photos[i].sizeBytes, photos[i].meta);
  }
  w.endArray();
  w.endObject();
}

void writeVideoListJson(JsonWriter& w, const StorageVideoInfo* videos, size_t count,
                        uint32_t total, const ListPage& page, bool more) {
  w.beginObject();
  w.fieldUint("total", total);
  writePageFields(w, page);
  w.fieldBool("more", more);
  w.key("videos");
  w.beginArray();
  for (size_t i = 0; videos != nullptr && i < count; ++i) {
    const StorageVideoInfo& v = videos[i];
    w.beginObject();
    w.fieldUint("id", v.sequence);
    w.fieldString("name", v.name);
    w.fieldUint("sizeBytes", v.sizeBytes);
    w.fieldUint("width", v.width);
    w.fieldUint("height", v.height);
    w.fieldUint("frames", v.frames);
    w.fieldUint("durationMs", v.durationMs);
    w.fieldString("format", "avi-mjpeg");
    writeMediaMeta(w, v.meta);
    w.endObject();
  }
  w.endArray();
  w.endObject();
}

void writeEventJson(JsonWriter& w, const ApiEvent& e) {
  char text[kApiEventTextLength + 1];
  memcpy(text, e.text, sizeof(text));
  text[sizeof(text) - 1] = '\0';

  w.beginObject();
  w.fieldString("event", apiEventName(e.type));
  w.fieldUint("timeMs", e.timeMs);
  w.fieldString("source", apiEventSourceName(e.source));
  switch (e.type) {
    case ApiEventType::WifiConnected:
    case ApiEventType::WifiDisconnected:
      w.fieldString("ssid", text);
      break;
    case ApiEventType::CaptureComplete:
      w.key("photo");
      writePhotoJson(w, static_cast<uint32_t>(e.value0), text, static_cast<uint32_t>(e.value1),
                     e.media);
      break;
    case ApiEventType::CaptureFailed:
      w.fieldString("stage", e.value0 == 0 ? "camera" : "save");
      w.fieldString("code", e.value0 == 0 ? cameraErrorName(static_cast<CameraError>(e.code))
                                          : storageResultName(static_cast<StorageResult>(e.code)));
      break;
    case ApiEventType::AnalyzeMedia:
      if (e.value0 > 0) {
        w.fieldUint("photoId", static_cast<uint32_t>(e.value0));
      } else {
        w.fieldNull("photoId");
      }
      if (e.value1 > 0) {
        w.fieldUint("videoId", static_cast<uint32_t>(e.value1));
      } else {
        w.fieldNull("videoId");
      }
      w.fieldUint("requestId", static_cast<uint32_t>(e.value2 < 0 ? 0 : e.value2));
      {
        // Random per boot: deviceId + bootId + requestId names one request
        // across restarts.
        char bootId[9];
        formatBootId(static_cast<uint32_t>(e.value3), bootId);
        w.fieldString("bootId", bootId);
      }
      break;
    case ApiEventType::DisplayPageRequest:
      w.fieldUint("answerId", static_cast<uint32_t>(e.value0));
      w.fieldUint("page", static_cast<uint32_t>(e.value1 < 0 ? 0 : e.value1));
      w.fieldInt("direction", e.value2);
      break;
    case ApiEventType::VideoStopping:
      w.fieldUint("elapsedMs", static_cast<uint32_t>(e.value0 < 0 ? 0 : e.value0));
      break;
    case ApiEventType::DisplayUpdate:
      w.fieldBool("cleared", e.value1 != 0);
      w.fieldString("text", text);
      w.fieldUint("pages", static_cast<uint32_t>(e.value0 < 0 ? 0 : e.value0));
      break;
    case ApiEventType::StorageError:
      w.fieldString("code", storageResultName(static_cast<StorageResult>(e.code)));
      break;
    case ApiEventType::EncoderRotation:
      w.fieldInt("delta", e.value0);
      w.fieldInt("position", e.value1);
      break;
    case ApiEventType::EncoderClick:
    case ApiEventType::EncoderLongPress:
      break;
    case ApiEventType::VideoStarted:
      w.fieldUint("durationMs", static_cast<uint32_t>(e.value0));
      break;
    case ApiEventType::VideoComplete:
      w.key("video");
      w.beginObject();
      w.fieldUint("id", static_cast<uint32_t>(e.value0));
      w.fieldString("name", text);
      w.fieldUint("sizeBytes", static_cast<uint32_t>(e.value1));
      w.fieldUint("durationMs", static_cast<uint32_t>(e.value2));
      w.fieldUint("frames", static_cast<uint32_t>(e.value3));
      writeMediaMeta(w, e.media);
      w.endObject();
      break;
    case ApiEventType::VideoFailed:
      w.fieldString("stage", e.value0 == 0 ? "camera" : "storage");
      w.fieldString("code", e.value0 == 0 ? cameraErrorName(static_cast<CameraError>(e.code))
                                          : storageResultName(static_cast<StorageResult>(e.code)));
      break;
  }
  w.endObject();
}

const char* readTextPaging(const char* json, size_t length, TextPaging& paging) {
  memset(&paging, 0, sizeof(paging));
  int64_t answerId = 0;
  if (!JsonReader::getInt(json, length, "answerId", answerId)) {
    return nullptr;  // ordinary text
  }
  if (answerId < 1 || answerId > 0x7FFFFFFF) {
    return "answerId must be 1-2147483647";
  }
  int64_t first = 0;
  int64_t total = 0;
  int64_t page = 0;
  JsonReader::getInt(json, length, "firstPage", first);
  if (!JsonReader::getInt(json, length, "totalPages", total)) {
    return "totalPages is required with answerId";
  }
  if (!JsonReader::getInt(json, length, "page", page)) {
    page = first;
  }
  if (total < 1 || total > kApiMaxAnswerPages || first < 0 || first >= total || page < first ||
      page >= total) {
    return "firstPage <= page < totalPages <= 2000 is required";
  }
  bool manual = true;
  JsonReader::getBool(json, length, "manual", manual);
  paging.answerId = static_cast<uint32_t>(answerId);
  paging.firstPage = static_cast<uint16_t>(first);
  paging.totalPages = static_cast<uint16_t>(total);
  paging.initialPage = static_cast<uint16_t>(page);
  paging.manual = manual;
  return nullptr;
}

const char* readDisplayRequestId(const char* json, size_t length, uint32_t& requestId) {
  requestId = 0;
  int64_t value = 0;
  if (!JsonReader::getInt(json, length, "requestId", value)) {
    return nullptr;  // absent: not an answer to a known request
  }
  if (value < 1 || value > 0x7FFFFFFF) {
    return "requestId must be 1-2147483647";
  }
  requestId = static_cast<uint32_t>(value);
  return nullptr;
}

void formatBootId(uint32_t bootId, char (&out)[9]) {
  formatHex8(bootId, out);
}

void writeHelloJson(JsonWriter& w, uint32_t nowMs, const char* deviceId,
                    const DeviceSnapshot* snapshot) {
  w.beginObject();
  w.fieldString("event", "DEVICE_CONNECTED");
  w.fieldUint("timeMs", nowMs);
  w.fieldString("source", "device");
  w.fieldUint("apiVersion", kApiVersion);
  w.fieldString("firmware", config::kFirmwareVersion);
  writeOptionalString(w, "deviceId", deviceId);
  writeCardIdField(w, snapshot);
  writeBootIdField(w, snapshot);
  w.endObject();
}

void writeInfoFields(JsonWriter& w, bool paired, const char* deviceId,
                     const DeviceSnapshot* snapshot, uint32_t nowMs) {
  w.fieldString("name", "VisionX V1");
  w.fieldUint("apiVersion", kApiVersion);
  w.fieldString("firmware", config::kFirmwareVersion);
  w.fieldBool("authRequired", true);
  w.fieldBool("pairingCodeExists", paired);
  writeOptionalString(w, "deviceId", deviceId);
  writeCardIdField(w, snapshot);
  writeBootIdField(w, snapshot);
  w.fieldUint("displayWindowPages", kApiDisplayWindowPages);
  w.fieldUint("displayTextMaxBytes", kApiMaxTextLength);
  writeTime(w, snapshot, nowMs);
  w.key("features");
  w.beginArray();
  for (size_t i = 0; i < sizeof(kApiFeatures) / sizeof(kApiFeatures[0]); ++i) {
    w.string(kApiFeatures[i]);
  }
  w.endArray();
}

void writeErrorJson(JsonWriter& w, const char* code, const char* message) {
  w.beginObject();
  w.key("error");
  w.beginObject();
  w.fieldString("code", code);
  w.fieldString("message", message);
  w.endObject();
  w.endObject();
}

// ---- Small response documents ----

void writeInfoJson(JsonWriter& w, bool paired, const char* deviceId,
                   const DeviceSnapshot* snapshot, uint32_t nowMs) {
  w.beginObject();
  writeInfoFields(w, paired, deviceId, snapshot, nowMs);
  w.endObject();
}

void writeRootJson(JsonWriter& w) {
  w.beginObject();
  w.fieldString("name", "VisionX V1");
  w.fieldUint("apiVersion", kApiVersion);
  w.fieldString("info", "/api/info");
  w.endObject();
}

void writeCaptureJson(JsonWriter& w, uint32_t id, const char* name, uint32_t sizeBytes,
                      const StorageMediaMeta& meta) {
  w.beginObject();
  w.key("photo");
  writePhotoJson(w, id, name, sizeBytes, meta);
  w.endObject();
}

void writeDisplayResultJson(JsonWriter& w, bool cleared, uint32_t pages, bool truncatedOnDisplay) {
  w.beginObject();
  w.fieldBool("ok", true);
  w.fieldBool("cleared", cleared);
  w.fieldUint("pages", pages);
  w.fieldBool("truncatedOnDisplay", truncatedOnDisplay);
  w.endObject();
}

void writeBitmapResultJson(JsonWriter& w, uint32_t pages) {
  w.beginObject();
  w.fieldBool("ok", true);
  w.fieldUint("pages", pages);
  w.endObject();
}

void writeVideoStartJson(JsonWriter& w, uint32_t durationMs) {
  w.beginObject();
  w.fieldBool("recording", true);
  w.fieldUint("durationMs", durationMs);
  w.endObject();
}

void writeOkJson(JsonWriter& w) {
  w.beginObject();
  w.fieldBool("ok", true);
  w.endObject();
}

void writePairShowJson(JsonWriter& w, uint32_t shownForMs) {
  w.beginObject();
  w.fieldUint("shownForMs", shownForMs);
  w.endObject();
}

void writeNetworkModeJson(JsonWriter& w, NetworkMode mode, int64_t slot) {
  w.beginObject();
  w.fieldBool("ok", true);
  w.fieldString("mode", networkModeName(mode));
  if (mode == NetworkMode::Manual) {
    w.fieldInt("manualSlot", slot);
  } else {
    w.fieldNull("manualSlot");
  }
  w.endObject();
}

const ApiStatusError kErrorUnauthorized = {
    "401 Unauthorized", "Unauthorized",
    "Pair this dashboard: enter the pairing code shown on the glasses"};
const ApiStatusError kErrorTooManyAttempts = {
    "429 Too Many Requests", "TooManyAttempts",
    "Too many wrong pairing codes from this computer; try again later"};
const ApiStatusError kErrorNotPaired = {"503 Service Unavailable", "NotPaired",
                                        "The glasses have no pairing code yet"};
const ApiStatusError kErrorPairShownRecently = {
    "429 Too Many Requests", "TooManyRequests",
    "The code was shown moments ago; look at the glasses"};
const ApiStatusError kErrorStarting = {"503 Service Unavailable", "Starting",
                                       "The device is starting"};
const ApiStatusError kErrorRangeNotSatisfiable = {"416 Range Not Satisfiable",
                                                  "RangeNotSatisfiable",
                                                  "The range starts past the end of the file"};
const ApiStatusError kErrorPayloadTooLarge = {"413 Payload Too Large", "PayloadTooLarge",
                                              "The request body is too large"};
const ApiStatusError kErrorTextTooLong = {"413 Payload Too Large", "TextTooLong",
                                          "text is limited to 480 bytes"};
const ApiStatusError kErrorTextOnErrorScreen = {
    "409 Conflict", "ErrorScreenActive",
    "The OLED shows an error screen; text is shown after recovery"};

bool parseDisplayRequest(const char* body, size_t length, ApiRequest& request,
                         ApiStatusError& error) {
  request.type = ApiRequestType::ShowText;
  bool truncated = false;
  if (!JsonReader::getString(body, length, "text", request.text, sizeof(request.text),
                             &truncated)) {
    error = {"400 Bad Request", "InvalidArgument",
             "The body must be a JSON object with a \"text\" string"};
    return false;
  }
  if (truncated) {
    error = kErrorTextTooLong;
    return false;
  }
  int64_t duration = 0;
  if (JsonReader::getInt(body, length, "durationMs", duration) &&
      (duration < 0 || duration > static_cast<int64_t>(kApiMaxDisplayDurationMs))) {
    error = {"400 Bad Request", "InvalidArgument",
             "durationMs must be 0 (until replaced) to 600000"};
    return false;
  }
  const char* pagingError = readTextPaging(body, length, request.paging);
  if (pagingError != nullptr) {
    error = {"400 Bad Request", "InvalidArgument", pagingError};
    return false;
  }
  const char* requestIdError = readDisplayRequestId(body, length, request.requestId);
  if (requestIdError != nullptr) {
    error = {"400 Bad Request", "InvalidArgument", requestIdError};
    return false;
  }
  if (request.text[0] == '\0') {
    request.type = ApiRequestType::ClearText;
  }
  request.arg0 = static_cast<uint32_t>(duration);
  return true;
}

}  // namespace visionx
