// SPDX-License-Identifier: BSD-2-Clause-Patent
// Host acceptance test for the default-off synthetic HomeScreen swipe probe
// (y35a_hid_swipe_test=<N>) in HidEventWire12.h and HidShimEventService.{h,cpp}.
// Build:
//   clang++ -std=c++17 -Wall -Wextra -Werror -fsanitize=address,undefined \
//       -pthread drivers/HidShim4903/Test/hid_swipe_test_host.cpp -o hid_swipe_test_host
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

static void testSwipeTestPolicy() {
  CHECK(swipeTestPeriodSec(0) == 0);
  CHECK(swipeTestPeriodSec(1) == kSwipeTestMinPeriodSec && kSwipeTestMinPeriodSec == 5);
  CHECK(swipeTestPeriodSec(4) == 5);
  CHECK(swipeTestPeriodSec(5) == 5);
  CHECK(swipeTestPeriodSec(15) == 15);
  CHECK(swipeTestPeriodSec(120) == 120 && kSwipeTestMaxPeriodSec == 120);
  CHECK(swipeTestPeriodSec(121) == 120);
  CHECK(swipeTestPeriodSec(0xFFFFFFFFu) == 120);
  CHECK(swipeTestFirstDelayMs(0) == 0);
  CHECK(swipeTestFirstDelayMs(5) == kSwipeTestFirstDelayMs && kSwipeTestFirstDelayMs >= 45000);
  CHECK(kSwipeStepMs == 8 && kSwipeDragSteps == 20 && kSwipeLiftStep == 21);
  CHECK(kSwipeTestMaxSwipes == 6 && kSwipeSyntheticSlot == 9);
}

static void testSwipeTestMachine() {
  SwipeTestState off;
  off.reset(0);
  bool lift = false;
  uint32_t x = 0, y = 0, nd = 0;
  CHECK(!off.enabled() && !off.tick(720, 1280, &lift, &x, &y, &nd));
  CHECK(off.swipes == 0 && !lift && nd == kSwipeTestNoDelayMs);

  // Zero extent fails closed without advancing state.
  SwipeTestState zeroExt;
  zeroExt.reset(5);
  CHECK(zeroExt.enabled() && !zeroExt.tick(0, 1280, &lift, &x, &y, &nd));
  CHECK(!zeroExt.tick(720, 0, &lift, &x, &y, &nd));
  CHECK(zeroExt.swipes == 0 && zeroExt.step == 0 && !zeroExt.finished);

  // Full 6-swipe cycle at physical 720x1280.
  SwipeTestState s;
  s.reset(5);
  CHECK(s.enabled() && s.periodSec == 5);
  uint32_t lifts = 0;
  uint32_t downs = 0;
  for (uint32_t sw = 0; sw < kSwipeTestMaxSwipes; ++sw) {
    uint32_t prevX = 720;
    for (uint32_t st = 0; st <= kSwipeDragSteps; ++st) {
      CHECK(s.step == st);
      CHECK(s.tick(720, 1280, &lift, &x, &y, &nd));
      CHECK(!lift && nd == kSwipeStepMs);
      CHECK(y == 640 && x < 720);
      if (st == 0) {
        CHECK(x == 720u * 85u / 100u);
        ++downs;
      } else {
        CHECK(x <= prevX);
      }
      prevX = x;
    }
    CHECK(prevX == 720u * 15u / 100u);
    CHECK(s.step == kSwipeLiftStep);
    bool more = s.tick(720, 1280, &lift, &x, &y, &nd);
    CHECK(lift && s.step == 0 && s.swipes == sw + 1);
    ++lifts;
    if (sw + 1 < kSwipeTestMaxSwipes) {
      CHECK(more && nd == 5000);
    } else {
      CHECK(!more && nd == kSwipeTestNoDelayMs && s.finished);
    }
  }
  CHECK(downs == kSwipeTestMaxSwipes && lifts == kSwipeTestMaxSwipes);
  CHECK(!s.enabled() && !s.tick(720, 1280, &lift, &x, &y, &nd));

  // Logical canvas geometry (1008x1792) adapts automatically.
  SwipeTestState lc;
  lc.reset(10);
  CHECK(lc.tick(1008, 1792, &lift, &x, &y, &nd));
  CHECK(!lift && x == 1008u * 85u / 100u && y == 1792u * 50u / 100u);
}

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
  std::string code;
  for (size_t pos = 0; pos <= src.size();) {
    size_t nl = src.find('\n', pos);
    if (nl == std::string::npos) nl = src.size();
    std::string line = src.substr(pos, nl - pos);
    if (line.find("//") >= line.size() || line.find("//") > line.find_first_not_of(" \t"))
      code += line + "\n";
    pos = nl + 1;
  }
  CHECK(hdr.find("kHidShimSwipeTestArg \"y35a_hid_swipe_test\"") != std::string::npos);
  CHECK(src.find("PE_parse_boot_argn(kHidShimSwipeTestArg") != std::string::npos);
  const size_t gatePos = src.find("if (primaryUsagePage() == 0x0D)");
  const size_t armPos = src.find("PE_parse_boot_argn(kHidShimSwipeTestArg");
  CHECK(gatePos != std::string::npos && armPos != std::string::npos && gatePos < armPos);
  CHECK(src.find("_tracker.active(hidwire12::kSwipeSyntheticSlot)") != std::string::npos);
  CHECK(src.find("if (_swipe.step == 0 && slotBusy)") != std::string::npos);
  CHECK(src.find("hidwire12::mergeSyntheticContact(") != std::string::npos);
  CHECK(src.find("_swipeHeld") != std::string::npos);
  CHECK(src.find("dispatchDigitizerEvent(nullptr, 0, mach_absolute_time())") != std::string::npos);
  CHECK(src.find("\"Y35A-HID: swipeTest n=%u step=%u x=%u y=%u lift=%u\\n\"") != std::string::npos);
  for (const char *bad : {"spmi", "SPMI", "kpdpwr", "resin", "TLMM", "PON_"})
    CHECK(code.find(bad) == std::string::npos);
}

static void testMergeSyntheticContact() {
  hidphaseb::RawContact synth = {kSwipeSyntheticSlot, 500, 640, kSwipeTipPressure};
  hidphaseb::RawContact out[hidphaseb::kMaxContacts];
  // Empty real poll while held keeps slot 9 alive (zero spurious lift).
  CHECK(mergeSyntheticContact(nullptr, 0, true, synth, out, hidphaseb::kMaxContacts) == 1);
  CHECK(out[0].slot == kSwipeSyntheticSlot && out[0].x == 500 && out[0].y == 640);
  // Real finger on slot 0 coexists with synthetic slot 9.
  hidphaseb::RawContact real0 = {0, 100, 200, 0x40};
  CHECK(mergeSyntheticContact(&real0, 1, true, synth, out, hidphaseb::kMaxContacts) == 2);
  CHECK(out[0].slot == 0 && out[1].slot == kSwipeSyntheticSlot);
  // Incoming synthetic update is not duplicated.
  CHECK(mergeSyntheticContact(&synth, 1, true, synth, out, hidphaseb::kMaxContacts) == 1);
  // Released: empty poll stays empty so ContactTracker auto-lifts slot 9.
  CHECK(mergeSyntheticContact(nullptr, 0, false, synth, out, hidphaseb::kMaxContacts) == 0);
  // End-to-end with ContactTracker: empty poll mid-drag emits NO lift-off.
  hidphaseb::ContactTracker tr;
  tr.setExtent(720, 1280);
  hidphaseb::DigitizerFrame f;
  CHECK(tr.build(&synth, 1, 1, f) && f.count == 1 && f.child[0].touch == 1);
  uint32_t n = mergeSyntheticContact(nullptr, 0, true, synth, out, hidphaseb::kMaxContacts);
  CHECK(tr.build(out, n, 2, f) && f.count == 1 && f.child[0].touch == 1 && f.eventMask == 0);
  hidphaseb::RawContact move = {kSwipeSyntheticSlot, 400, 640, kSwipeTipPressure};
  CHECK(tr.build(&move, 1, 3, f) && f.count == 1 && f.child[0].touch == 1 &&
        (f.child[0].eventMask & hidphaseb::kDigitizerEventTouch) == 0 &&
        (f.child[0].eventMask & hidphaseb::kDigitizerEventPosition) != 0);
  n = mergeSyntheticContact(nullptr, 0, false, move, out, hidphaseb::kMaxContacts);
  CHECK(tr.build(out, n, 4, f) && f.count == 1 && f.child[0].touch == 0);
}

int main() {
  testSwipeTestPolicy();
  testSwipeTestMachine();
  testMergeSyntheticContact();
  testServiceSourceContract();
  printf("hid_swipe_test_host: %u checks passed\n", g_checks);
  return 0;
}
