// VXB2 cross-check, firmware side: lib/BleLink/BleFraming behind the line
// protocol of run_crosscheck.py (crosscheck.mjs is the website side).
//   E <maxFrame> <counter> <hex>   frames of the message, hex, space-separated ("-" if none)
//   F <hex>                        feed one frame: result name, plus ":<hex>" for a message
//   A / R                          abandon() / reset()
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#include <string>
#include <vector>

#include "BleFraming.h"

using namespace visionx;

namespace {

const size_t kCapacity = 4096;  // run_crosscheck.py uses the same on both sides

std::vector<uint8_t> fromHex(const char* s) {
  std::vector<uint8_t> out;
  for (; s[0] != '\0' && s[1] != '\0'; s += 2) {
    char b[3] = {s[0], s[1], '\0'};
    out.push_back(static_cast<uint8_t>(strtoul(b, nullptr, 16)));
  }
  return out;
}

void printHex(const uint8_t* p, size_t n) {
  for (size_t i = 0; i < n; ++i) printf("%02x", p[i]);
}

const char* name(ble::FeedResult r) {
  switch (r) {
    case ble::FeedResult::Partial: return "partial";
    case ble::FeedResult::Message: return "message";
    case ble::FeedResult::BadHeader: return "badHeader";
    case ble::FeedResult::BadVersion: return "badVersion";
    case ble::FeedResult::OutOfSequence: return "outOfSequence";
    case ble::FeedResult::Missing: return "missing";
    case ble::FeedResult::Duplicate: return "duplicate";
    case ble::FeedResult::TooLarge: return "tooLarge";
    case ble::FeedResult::Discarded: return "discarded";
  }
  return "?";
}

}  // namespace

int main() {
  static uint8_t buffer[kCapacity];
  ble::Reassembler r(buffer, sizeof(buffer));
  static char line[1 << 20];
  while (fgets(line, sizeof(line), stdin) != nullptr) {
    line[strcspn(line, "\r\n")] = '\0';
    if (line[0] == 'E') {
      unsigned maxFrame = 0, counter = 0;
      static char hex[sizeof(line)];
      hex[0] = '\0';
      sscanf(line + 1, "%u %u %s", &maxFrame, &counter, hex);
      const std::vector<uint8_t> m = fromHex(hex);
      const size_t count = ble::frameCount(m.size(), maxFrame);
      if (count == 0) printf("-");
      uint8_t frame[ble::kMaxFrame];
      for (size_t i = 0; i < count; ++i) {
        const size_t n = ble::buildFrame(m.data(), m.size(), i, maxFrame,
                                         static_cast<uint8_t>(counter), frame, sizeof(frame));
        if (i > 0) printf(" ");
        printHex(frame, n);
      }
      printf("\n");
    } else if (line[0] == 'F') {
      const std::vector<uint8_t> f = fromHex(line[1] == ' ' ? line + 2 : line + 1);
      const ble::FeedResult res = r.feed(f.empty() ? nullptr : f.data(), f.size());
      printf("%s", name(res));
      if (res == ble::FeedResult::Message) {
        printf(":");
        printHex(r.data(), r.length());
      }
      printf("\n");
    } else if (line[0] == 'A') {
      r.abandon();
      printf("ok\n");
    } else if (line[0] == 'R') {
      r.reset();
      printf("ok\n");
    }
  }
  return 0;
}
