// SPDX-License-Identifier: BSD-2-Clause-Patent
// EdgeLatch::bitsFor regression (F-07): a down event must replace whatever the
// identity already holds, 0 included, so a later move cannot inherit a stale
// edge classification.
#include "../HidEventWire12.h"

#include <stdint.h>
#include <stdio.h>
#include <string.h>

namespace {

unsigned g_checks = 0;
unsigned g_failures = 0;

#define CHECK(c)                                                   \
  do {                                                             \
    ++g_checks;                                                    \
    if (!(c)) {                                                    \
      ++g_failures;                                                \
      fprintf(stderr, "FAIL %s:%d: %s\n", __FILE__, __LINE__, #c); \
    }                                                              \
  } while (0)

constexpr uint32_t kDown = hidphaseb::kDigitizerEventRange | hidphaseb::kDigitizerEventTouch |
                           hidphaseb::kDigitizerEventPosition | hidphaseb::kDigitizerEventIdentity;
constexpr uint32_t kMove = hidphaseb::kDigitizerEventPosition;
constexpr uint32_t kLift = hidphaseb::kDigitizerEventRange | hidphaseb::kDigitizerEventTouch;
constexpr uint32_t kTop = 0;
constexpr uint32_t kMid = hidphaseb::kFixedOne / 2;
constexpr uint32_t kBottom = hidphaseb::kFixedOne - 1;

void caseStaleSlotDownMidClears() {
  hidwire12::EdgeLatch latch;
  CHECK(latch.bitsFor(7, kDown, kTop) != 0);
  CHECK(latch.bitsFor(7, kDown, kMid) == 0);
  CHECK(latch.bitsFor(7, kMove, kMid) == 0);
}

void caseEdgeDragKept() {
  hidwire12::EdgeLatch latch;
  const uint32_t top = latch.bitsFor(3, kDown, kTop);
  CHECK(top != 0);
  CHECK(latch.bitsFor(3, kMove, kMid) == top);
  CHECK(latch.bitsFor(3, kMove, kMid) == top);
}

void caseMiddleDownUnannotated() {
  hidwire12::EdgeLatch latch;
  CHECK(latch.bitsFor(4, kDown, kMid) == 0);
  CHECK(latch.bitsFor(4, kMove, kMid) == 0);
}

void caseLiftFreesSlot() {
  hidwire12::EdgeLatch latch;
  const uint32_t bottom = latch.bitsFor(9, kDown, kBottom);
  CHECK(bottom != 0);
  CHECK(latch.bitsFor(9, kLift, kMid) == bottom);
  CHECK(latch.bitsFor(9, kMove, kMid) == 0);
}

void caseReuseAfterLiftMid() {
  hidwire12::EdgeLatch latch;
  const uint32_t top = latch.bitsFor(9, kDown, kTop);
  CHECK(top != 0);
  CHECK(latch.bitsFor(9, kLift, kMid) == top);
  CHECK(latch.bitsFor(9, kDown, kMid) == 0);
  CHECK(latch.bitsFor(9, kMove, kMid) == 0);
}

void caseStaleSlotsFull() {
  hidwire12::EdgeLatch latch;
  for (uint32_t id = 1; id <= hidphaseb::kMaxContacts; ++id) {
    CHECK(latch.bitsFor(id, kDown, kTop) != 0);
  }
  for (uint32_t id = 1; id <= hidphaseb::kMaxContacts; ++id) {
    CHECK(latch.bitsFor(id, kDown, kMid) == 0);
    CHECK(latch.bitsFor(id, kMove, kMid) == 0);
  }
}

struct Case {
  const char *name;
  void (*fn)();
};

const Case kCases[] = {
    {"stale_slot_down_mid_clears", caseStaleSlotDownMidClears},
    {"edge_drag_kept", caseEdgeDragKept},
    {"middle_down_unannotated", caseMiddleDownUnannotated},
    {"lift_frees_slot", caseLiftFreesSlot},
    {"reuse_after_lift_mid", caseReuseAfterLiftMid},
    {"stale_slots_full", caseStaleSlotsFull},
};

}  // namespace

int main(int argc, char **argv) {
  const char *want = argc > 1 ? argv[1] : "all";
  unsigned ran = 0;
  for (const Case &c : kCases) {
    if (strcmp(want, "all") != 0 && strcmp(want, c.name) != 0) continue;
    const unsigned before = g_failures;
    c.fn();
    ++ran;
    printf("case %s: %s\n", c.name, g_failures == before ? "PASS" : "FAIL");
  }
  if (ran == 0) {
    fprintf(stderr, "unknown case: %s\n", want);
    return 2;
  }
  printf("checks=%u failures=%u\n", g_checks, g_failures);
  return g_failures == 0 ? 0 : 1;
}
