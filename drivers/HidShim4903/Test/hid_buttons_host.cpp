// SPDX-License-Identifier: BSD-2-Clause-Patent
// Consumer-page button injection acceptance for HidEventWire12.h: the
// 16G102 kIOHIDEventTypeKeyboard record layout IOHIDEvent::keyboardEvent
// produces, the Home self-test clamp/state machine, and a source contract on
// HidShimEventService.cpp/.h so the kernel path cannot drift from the policy
// locked here.
// Build:
//   clang++ -std=c++17 -Wall -Wextra -Werror -fsanitize=address,undefined \
//       -pthread drivers/HidShim4903/Test/hid_buttons_host.cpp -o hid_buttons_host
#include "../HidEventWire12.h"

#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#include <string>

using namespace hidwire12;

static unsigned g_checks = 0;
#define CHECK(c)                                                   \
  do {                                                             \
    ++g_checks;                                                    \
    if (!(c)) {                                                    \
      fprintf(stderr, "FAIL %s:%d: %s\n", __FILE__, __LINE__, #c); \
      abort();                                                     \
    }                                                              \
  } while (0)

// Same reference parser as hid_wire12_host.cpp: mirrors IOHIDEventCreateWithBytes
// (0x1c header, then {size,type,options,depth} records) and returns how many
// records it accepted.
static int parseRecords(const uint8_t *b, uint32_t len, int *parent, int maxRec) {
  if (len < 0x1c) return -1;
  const uint32_t avail = len - 0x1c;
  const uint32_t attr = get32(b + 0x14), count = get32(b + 0x18);
  if (!(avail > attr) || count == 0) return -1;
  uint32_t off = attr;
  int n = 0, last = -1;
  int depthOf[16];
  for (uint32_t i = 0; i < count; ++i) {
    if (avail - off < 0x10) break;
    const uint8_t *r = b + 0x1c + off;
    const uint32_t sz = get32(r);
    if (sz < 0x10 || avail - off < sz) break;
    if (n >= maxRec) return -1;
    const int d = r[0xc];
    int p = -1;
    if (n > 0) {
      p = last;
      while (p >= 0 && !(d > depthOf[p])) p = parent[p];
      if (p < 0) p = 0;
    }
    parent[n] = p;
    depthOf[n] = d;
    last = n++;
    off += sz;
    if (!(avail > off)) break;
  }
  return n;
}

static void testKeyboardRecord() {
  uint8_t buf[kKeyboardStreamBytes + 16];
  memset(buf, 0xcc, sizeof buf);
  const uint32_t len = serializeKeyboard(0x1122334455667788ull, 0x00000001000002a5ull,
                                         kConsumerPage, kUsageHome, true, buf, sizeof buf);
  CHECK(len == 0x3c && kKeyboardStreamBytes == 0x3c);
  // Header: timestamp, sender, options (absolute), attr len 0, count 1.
  const uint8_t ts[8] = {0x88, 0x77, 0x66, 0x55, 0x44, 0x33, 0x22, 0x11};
  CHECK(memcmp(buf, ts, 8) == 0);
  CHECK(get64(buf + kStreamOffSender) == 0x00000001000002a5ull);
  CHECK(get32(buf + kStreamOffOptions) == kOptAbsolute && kOptAbsolute == 1);
  CHECK(get32(buf + kStreamOffAttrLen) == 0);
  CHECK(get32(buf + kStreamOffCount) == 1);
  const uint8_t *r = buf + kStreamHeaderBytes;
  CHECK(get32(r + kRecOffSize) == 0x20 && kKeyboardRecordBytes == 0x20);
  CHECK(get32(r + kRecOffType) == 0x03 && kEventTypeKeyboard == 3);
  CHECK(get32(r + kRecOffOptions) == 0);
  CHECK(r[kRecOffDepth] == 0);
  // 16G102 IOHIDKeyboardEventData: usagePage 0x10 (u16), usage 0x12 (u16),
  // down 0x14 (u32), bitfield word 0x18, pressCount 0x1c.
  const uint16_t up16 = uint16_t(r[kKbOffUsagePage]) | uint16_t(r[kKbOffUsagePage + 1]) << 8;
  const uint16_t uu16 = uint16_t(r[kKbOffUsage]) | uint16_t(r[kKbOffUsage + 1]) << 8;
  CHECK(up16 == kConsumerPage && uu16 == kUsageHome);
  CHECK(r[kKbOffUsage] == uint8_t(kUsageHome) && r[kKbOffUsage + 1] == 0);
  CHECK(get32(r + kKbOffDown) == 1);
  CHECK(get32(r + 0x18) == 0);  // no repeat/longPress/clickSpeed bits
  CHECK(r[kKbOffPressCount] == 1);
  for (uint32_t o = len; o < sizeof buf; ++o) CHECK(buf[o] == 0xcc);
  int parent[8];
  CHECK(parseRecords(buf, len, parent, 8) == 1 && parent[0] == -1);
  // Release carries down = 0 and the same identity.
  const uint32_t up = serializeKeyboard(1, 7, kConsumerPage, kUsageHome, false, buf, sizeof buf);
  CHECK(up == 0x3c && get32(buf + kStreamHeaderBytes + kKbOffDown) == 0);
  // Cap check: one byte short must refuse.
  CHECK(serializeKeyboard(1, 7, kConsumerPage, kUsageHome, true, buf, 0x3b) == 0);
  CHECK(serializeKeyboard(1, 7, kConsumerPage, kUsageHome, true, nullptr, 0x3c) == 0);
  // Other consumer usages encode identically shaped records (power/volume).
  for (uint16_t u : {uint16_t(0x30), uint16_t(0xE9), uint16_t(0xEA)}) {
    CHECK(serializeKeyboard(1, 7, kConsumerPage, u, true, buf, sizeof buf) == 0x3c);
    const uint8_t *rr = buf + kStreamHeaderBytes;
    CHECK((uint16_t(rr[kKbOffUsage]) | uint16_t(rr[kKbOffUsage + 1]) << 8) == u);
  }
}

static void testHomeTestPolicy() {
  // Default off; 0 stays off, 1..4 clamp up to 5, 5..120 pass, >120 clamp to 120.
  CHECK(homeTestPeriodSec(0) == 0);
  CHECK(homeTestPeriodSec(1) == 5 && kHomeTestMinPeriodSec == 5);
  CHECK(homeTestPeriodSec(4) == 5);
  CHECK(homeTestPeriodSec(5) == 5);
  CHECK(homeTestPeriodSec(45) == 45);
  CHECK(homeTestPeriodSec(120) == 120 && kHomeTestMaxPeriodSec == 120);
  CHECK(homeTestPeriodSec(121) == 120);
  CHECK(homeTestPeriodSec(0xFFFFFFFFu) == 120);
  // First press waits for AppleLogo (>= 45 s), regardless of period.
  CHECK(kHomeTestMinDelayMs >= 45000 && kHomeTestHoldMs == 100 && kHomeTestMaxPresses == 6);
  CHECK(homeTestFirstDelayMs(0) == 0);
  CHECK(homeTestFirstDelayMs(5) == kHomeTestMinDelayMs);
  CHECK(homeTestFirstDelayMs(120) == kHomeTestMinDelayMs);
}

static void testHomeTestMachine() {
  // Off: no ticks, no presses.
  HomeTestState off;
  off.reset(0);
  bool d = false;
  uint32_t nd = 0;
  CHECK(!off.enabled() && !off.tick(&d, &nd) && off.presses == 0 && !d);
  // Every-5s run: down, +100 ms up, +5 s down ... six presses, then stop.
  HomeTestState s;
  s.reset(5);
  CHECK(s.enabled() && s.periodSec == 5);
  uint32_t downs = 0, ups = 0;
  int guard = 0;
  while (s.tick(&d, &nd)) {
    CHECK(++guard < 64);
    if (d) { ++downs; CHECK(nd == 100); } else { ++ups; CHECK(nd == 5000); }
  }
  CHECK(!d);  // the stopping tick was the release of the sixth press
  ++ups;
  CHECK(downs == 6 && ups == 6 && s.presses == 6 && !s.down && s.finished);
  CHECK(s.presses <= kHomeTestMaxPresses);
  // A single press period of 120 s still stops after six.
  HomeTestState slow;
  slow.reset(120);
  uint32_t n = 0;
  while (slow.tick(&d, &nd)) { ++n; CHECK(n < 64); }
  CHECK(n == 11 && slow.presses == 6);  // 11 wanted ticks + the final release
  // Re-arming after stop restarts the counter.
  slow.reset(30);
  CHECK(slow.presses == 0 && !slow.down);
  // The final press is always released: Home never stays held down.
  HomeTestState tail;
  tail.reset(5);
  uint32_t tailDowns = 0, tailUps = 0;
  while (tail.tick(&d, &nd)) { if (d) ++tailDowns; else ++tailUps; }
  CHECK(!d); ++tailUps;
  CHECK(tailDowns == 6 && tailUps == 6 && tail.presses == 6 && !tail.down);
  CHECK(!tail.tick(&d, &nd) && tail.presses == 6);
}

// Source contract: the kernel button path uses the locked constants and log
// line, never touching PMIC/SPMI.
#ifndef HIDSHIM_SRC
#define HIDSHIM_SRC "drivers/HidShim4903/HidShimEventService.cpp"
#endif
#ifndef HIDSHIM_HDR
#define HIDSHIM_HDR "drivers/HidShim4903/HidShimEventService.h"
#endif
static std::string slurp(const char *p) {
  std::string s;
  FILE *f = fopen(p, "rb");
  if (!f) return s;
  char buf[4096];
  size_t n;
  while ((n = fread(buf, 1, sizeof buf, f)) > 0) s.append(buf, n);
  fclose(f);
  return s;
}

static void testServiceSourceContract() {
  std::string src = slurp(HIDSHIM_SRC);
  if (src.empty()) src = slurp("../HidShimEventService.cpp");
  std::string hdr = slurp(HIDSHIM_HDR);
  if (hdr.empty()) hdr = slurp("../HidShimEventService.h");
  CHECK(!src.empty() && !hdr.empty());
  // Strip // comment lines so prose mentioning hardware blocks is not flagged;
  // the check below is about executable register access only.
  std::string code;
  for (size_t pos = 0; pos <= src.size();) {
    size_t nl = src.find('\n', pos);
    if (nl == std::string::npos) nl = src.size();
    std::string line = src.substr(pos, nl - pos);
    if (line.find("//") >= line.size() || line.find("//") > line.find_first_not_of(" \t"))
      code += line + "\n";
    pos = nl + 1;
  }
  // Default-off boot arg with the exact name.
  CHECK(src.find("\"y35a_hid_home_test\"") != std::string::npos ||
        src.find("kHidShimHomeTestArg") != std::string::npos);
  CHECK(hdr.find("kHidShimHomeTestArg \"y35a_hid_home_test\"") != std::string::npos);
  // Home usage and consumer page come from the shared policy, not literals.
  CHECK(src.find("hidwire12::kUsageHome") != std::string::npos);
  CHECK(src.find("hidwire12::kConsumerPage") != std::string::npos);
  CHECK(src.find("hidwire12::serializeKeyboard(") != std::string::npos);
  // Periodic press is a timer, not a poll of any hardware block.
  CHECK(src.find("HidShimButtons::homeTestFired") != std::string::npos);
  CHECK(src.find("IOTimerEventSource::timerEventSource") != std::string::npos);
  // Locked log line.
  CHECK(src.find("\"Y35A-HID: homeTest press=%u %s rc=%d\\n\"") != std::string::npos);
  // Zero PMIC/SPMI register risk: no such access anywhere in the button path.
  for (const char *bad : {"spmi", "SPMI", "kpdpwr", "resin", "TLMM", "PON_"})
    CHECK(code.find(bad) == std::string::npos);
  // The first delay is applied before the first press, and the machine
  // caps the press count.
  CHECK(src.find("hidwire12::homeTestFirstDelayMs(period)") != std::string::npos);
  CHECK(hdr.find("kHomeTestMaxPresses") != std::string::npos ||
        src.find("kHomeTestMaxPresses") != std::string::npos);
  // Consumer identity on the button service.
  CHECK(hdr.find("uint64_t primaryUsagePage() const override { return hidwire12::kConsumerPage; }") !=
        std::string::npos);
}

// Physical-key gate contract (v143): physicalButtonsRequested() resolves
// y35a_m7 bit 10 through the v2 codec, so y35a_m7=<hex> alone arms the keys,
// y35a_phys_buttons=1 arms them, and y35a_phys_buttons=0 still forces them
// off. The old raw-token scan that demanded a literal "y35a_phys_buttons=1"
// next to bit 10 is gone; it dropped the keys on images that only carried
// y35a_m7. These checks run on comment-stripped executable text.
static void testPhysicalButtonsGateContract() {
  std::string src = slurp(HIDSHIM_SRC);
  if (src.empty()) src = slurp("../HidShimEventService.cpp");
  CHECK(!src.empty());
  std::string code;
  for (size_t pos = 0; pos <= src.size();) {
    size_t nl = src.find('\n', pos);
    if (nl == std::string::npos) nl = src.size();
    std::string line = src.substr(pos, nl - pos);
    if (line.find("//") >= line.size() || line.find("//") > line.find_first_not_of(" \t"))
      code += line + "\n";
    pos = nl + 1;
  }
  // The gate exists exactly once.
  const size_t gate = code.find("static bool physicalButtonsRequested()");
  CHECK(gate != std::string::npos);
  CHECK(code.find("static bool physicalButtonsRequested()", gate + 1) == std::string::npos);
  const size_t gateEnd = code.find("\n}\n", gate);
  CHECK(gateEnd != std::string::npos);
  const std::string gateBody = code.substr(gate, gateEnd - gate);
  // It reads the codec-resolved desktop flags and tests bit 10.
  CHECK(gateBody.find("buttonDesktopFlags(PE_boot_args())") != std::string::npos);
  CHECK(gateBody.find("Y35A_M7_V2_PHYS_BUTTONS") != std::string::npos);
  // It no longer demands the literal opt-in token or a raw scan.
  CHECK(gateBody.find("y35a_phys_buttons=1") == std::string::npos);
  CHECK(gateBody.find("Y35aPhysButtonsBootArgEnabled") == std::string::npos);
  CHECK(gateBody.find("memcmp(") == std::string::npos);
  CHECK(gateBody.find("for (") == std::string::npos);
  // The desktop resolver still goes through the v2 codec on the 256-byte line.
  const size_t flags = code.find("static uint32_t buttonDesktopFlags(const char *args)");
  CHECK(flags != std::string::npos);
  const size_t flagsEnd = code.find("\n}\n", flags);
  CHECK(flagsEnd != std::string::npos);
  const std::string flagsBody = code.substr(flags, flagsEnd - flags);
  CHECK(flagsBody.find("y35a_m7_parse_v2(args, kButtonBootLineBytes, &mask)") != std::string::npos);
  CHECK(code.find("static constexpr size_t kButtonBootLineBytes = 256;") != std::string::npos);
  // vkeyHomeEnabled() keeps its own two-source precedence, untouched.
  const size_t vkey = code.find("bool HidShimEventService::vkeyHomeEnabled()");
  CHECK(vkey != std::string::npos);
  const size_t vkeyEnd = code.find("\n}\n", vkey);
  CHECK(vkeyEnd != std::string::npos);
  const std::string vkeyBody = code.substr(vkey, vkeyEnd - vkey);
  CHECK(vkeyBody.find("\"y35a_vkey_home_v2\"") != std::string::npos);
  CHECK(vkeyBody.find("Y35A_M7_V2_VKEY_HOME_V2") != std::string::npos);
}

int main() {
  testKeyboardRecord();
  testHomeTestPolicy();
  testHomeTestMachine();
  testServiceSourceContract();
  testPhysicalButtonsGateContract();
  printf("hid_buttons_host: %u checks passed\n", g_checks);
  return 0;
}
