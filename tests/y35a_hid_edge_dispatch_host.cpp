// SPDX-License-Identifier: BSD-2-Clause-Patent
// Regression for the edge latch in HidShimEventService::dispatchDigitizerEvent.
// The function body is extracted verbatim from the source tree under test and
// compiled here against the real HidEventCore.h / HidEventWire12.h.
#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#include <string>
#include <vector>

#include "HidEventWire12.h"

#define HIDSHIM_PHASEC_WIRE12 1
typedef int IOReturn;
static const IOReturn kIOReturnSuccess = 0;
static const IOReturn kIOReturnNotReady = 1;
struct IOLock { int held; };
static void check(bool ok, const char *what);
static void IOLockLock(IOLock *l) { check(l->held == 0, "lock not recursive"); l->held = 1; }
static void IOLockUnlock(IOLock *l) { check(l->held == 1, "unlock while held"); l->held = 0; }

static uint32_t native_hid_wire12_events, native_hid_wire12_drops, native_hid_wire12_tmark,
    native_hid_event_frames;

struct HidShimWireClient { hidwire12::DataQueueProducer queue; };

static void logDigitizerStats(const hidphaseb::DigitizerFrame &) {}

struct HidShimEventService {
  IOReturn dispatchDigitizerEvent(const hidphaseb::RawContact *contacts, uint32_t count,
                                  uint64_t timestamp, bool syntheticStep = false);
  void sendNotificationLocked() {}
  void wireNotifyLocked() {}

  IOLock lockStorage = {0};
  IOLock *_lock = &lockStorage;
  hidphaseb::ContactTracker _tracker;
  hidphaseb::HidEventRing _ring;
  HidShimWireClient *_wireClient = nullptr;
  bool _retryWireWake = false;
  uint64_t _senderID = 0x1234;
  uint32_t _edgeMask = 0;
  bool _edgeMaskForced = false;
  hidwire12::EdgeLatch _edgeLatch;
  uint8_t _wireBuf[hidwire12::kMaxStreamBytes];
  hidphaseb::RawContact _lastHeld[hidphaseb::kMaxContacts];
  uint32_t _lastHeldCount = 0;
  bool _swipeHeld = false;
  bool _swipeKeepHeld = false;
  hidphaseb::RawContact _swipeContact = {0, 0, 0, 0};
};

#include "dispatch_extracted.inc"

static int g_checks, g_fails;
static const char *g_case = "";
static void check(bool ok, const char *what) {
  ++g_checks;
  if (!ok) {
    ++g_fails;
    printf("FAIL [%s] %s\n", g_case, what);
  }
}

static const uint32_t kTop = hidwire12::kEdgeTypeTop;
static const uint32_t kBottom = hidwire12::kEdgeTypeBottom;
static const uint32_t kYTop = 5, kYMid = 640, kYBottom = 1275;

// Service plus ring and wire queue, drained after every dispatch.
struct Rig {
  HidShimEventService svc;
  HidShimWireClient client;
  std::vector<uint8_t> ringMem, wireMem;
  uint64_t ts = 1000;

  Rig() {
    ringMem.resize(hidphaseb::HidEventRing::bytesFor(32));
    check(svc._ring.attach(ringMem.data(), uint32_t(ringMem.size()), true, 32, 4), "ring attach");
    const uint32_t qs = 16384 - 12;
    wireMem.resize(hidwire12::DataQueueProducer::bytesFor(qs));
    check(client.queue.attach(wireMem.data(), uint32_t(wireMem.size()), qs), "queue attach");
    svc._wireClient = &client;
  }

  // Edge-type bits per RMI slot in the frame this dispatch enqueued. A slot
  // absent from the map has no child record in the frame.
  struct Out {
    bool emitted = false;
    uint32_t count = 0;
    uint32_t identity[16] = {};
    uint32_t edge[16] = {};
    bool has[16] = {};
  };

  Out send(const std::vector<hidphaseb::RawContact> &in) {
    ts += 8;
    check(svc.dispatchDigitizerEvent(in.empty() ? nullptr : in.data(), uint32_t(in.size()), ts) ==
              kIOReturnSuccess, "dispatch rc");
    Out o;
    hidwire12::DataQueueConsumer consumer(wireMem.data());
    uint32_t size = 0;
    if (const uint8_t *p = consumer.peek(&size)) {
      o.emitted = true;
      const uint32_t records = hidwire12::get32(p + hidwire12::kStreamOffCount);
      for (uint32_t i = 1; i < records; ++i) {
        const uint8_t *r = p + hidwire12::kStreamHeaderBytes + i * hidwire12::kDigitizerRecordBytes;
        const uint32_t slot = hidwire12::get32(r + hidwire12::kDigOffIndex);
        if (slot >= 16) continue;
        o.has[slot] = true;
        o.edge[slot] = hidwire12::get32(r + hidwire12::kDigOffEventMask) & hidwire12::kDigEdgeTypeBits;
        ++o.count;
      }
      consumer.dequeueStream();
    }
    hidphaseb::DigitizerFrame f;
    while (svc._ring.pop(f)) {}
    return o;
  }
};

static hidphaseb::RawContact C(uint32_t slot, uint32_t x, uint32_t y) {
  hidphaseb::RawContact c = {slot, x, y, 40};
  return c;
}

// A fresh bottom-edge swipe on an idle controller must keep its edge type on
// the move frame. It only can if the latch still has a free slot.
static void expectFreshEdgeSwipeAnnotated(Rig &r) {
  Rig::Out d = r.send({C(0, 300, kYBottom)});
  check(d.has[0] && d.edge[0] == kBottom, "fresh swipe down carries bottom edge");
  Rig::Out m = r.send({C(0, 300, 900)});
  check(m.has[0] && m.edge[0] == kBottom, "fresh swipe move keeps bottom edge");
  r.send({});
}

// All ten latch slots must be free on an idle controller: put ten fingers in
// the bottom band, lift nine, and the tenth must still have its latch.
static void expectAllSlotsFree(Rig &r) {
  std::vector<hidphaseb::RawContact> all;
  for (uint32_t s = 0; s < 10; ++s) all.push_back(C(s, 40 + 60 * s, kYBottom));
  r.send(all);
  r.send({C(9, 580, kYBottom)});
  Rig::Out m = r.send({C(9, 580, 900)});
  check(m.has[9] && m.edge[9] == kBottom, "all ten latch slots free when idle");
  r.send({});
}

// A new edge finger lands in the same controller frame in which the old one
// vanishes. Enough of these fill the table and even a lone swipe loses its edge.
static void case_handoff_exhaustion() {
  g_case = "handoff_exhaustion";
  Rig r;
  for (uint32_t i = 0; i < 12; ++i) {
    r.send({C(0, 100, kYBottom)});
    r.send({C(1, 500, kYBottom)});
    r.send({});
  }
  expectFreshEdgeSwipeAnnotated(r);
}

// One finger keeps moving (non-zero bits) while another one lifts. The lift
// child is appended after the moving child.
static void case_lift_behind_moving_finger() {
  g_case = "lift_behind_moving_finger";
  Rig r;
  for (uint32_t i = 0; i < 12; ++i) {
    r.send({C(0, 100, kYBottom)});
    r.send({C(0, 100, kYBottom), C(1, 500, kYBottom)});
    r.send({C(0, 120 + i, kYBottom)});  // slot 0 moves, slot 1 lifts
    r.send({});
  }
  expectAllSlotsFree(r);
}

// A mid-screen finger lifts while an edge finger moves. Only matters once a
// down with zero bits also takes a latch slot (the F-07 change to bitsFor).
static void case_mid_lift_behind_moving_edge_finger() {
  g_case = "mid_lift_behind_moving_edge_finger";
  Rig r;
  for (uint32_t i = 0; i < 12; ++i) {
    r.send({C(0, 100, kYBottom)});
    r.send({C(0, 100, kYBottom), C(1, 500, kYMid)});
    r.send({C(0, 120 + i, kYBottom)});
    r.send({});
  }
  expectAllSlotsFree(r);
}

static void case_simultaneous_lifts() {
  g_case = "simultaneous_lifts";
  Rig r;
  for (uint32_t i = 0; i < 12; ++i) {
    r.send({C(0, 100, kYBottom), C(1, 500, kYBottom)});
    r.send({});
  }
  expectAllSlotsFree(r);
}

// Second finger lands in the top band in a frame where the first one moves.
static void case_second_down_is_latched() {
  g_case = "second_down_is_latched";
  Rig r;
  r.send({C(0, 100, kYBottom)});
  r.send({C(0, 110, kYBottom), C(1, 500, kYTop)});
  r.send({C(1, 500, kYTop + 1)});  // slot 0 lifts, slot 1 moves
  Rig::Out m = r.send({C(1, 500, kYMid)});
  check(m.has[1] && m.edge[1] == kTop, "second finger keeps its own top edge after first lifts");
  r.send({});
  expectFreshEdgeSwipeAnnotated(r);
}

// Finger lifts while no HIDD client is connected (client closed mid-touch).
static void case_lift_without_wire_client() {
  g_case = "lift_without_wire_client";
  Rig r;
  for (uint32_t i = 0; i < 12; ++i) {
    r.send({C(0, 100, kYBottom)});
    r.svc._wireClient = nullptr;
    r.send({});
    r.svc._wireClient = &r.client;
  }
  expectFreshEdgeSwipeAnnotated(r);
}

// The scalar frame mask is still the first non-zero one in child order.
static void case_first_nonzero_mask_kept() {
  g_case = "first_nonzero_mask_kept";
  Rig r;
  Rig::Out d = r.send({C(0, 100, kYTop), C(1, 500, kYBottom)});
  check(d.edge[0] == kTop && d.edge[1] == kTop, "down frame uses first child's mask");
  Rig::Out m = r.send({C(0, 110, kYTop), C(1, 510, kYBottom)});
  check(m.edge[0] == kTop && m.edge[1] == kTop, "move frame uses first child's mask");
  r.send({});
}

// Middle touch first must not hide a later child's edge bits.
static void case_middle_then_edge() {
  g_case = "middle_then_edge";
  Rig r;
  Rig::Out d = r.send({C(0, 100, kYMid), C(1, 500, kYBottom)});
  check(d.edge[0] == kBottom && d.edge[1] == kBottom, "edge child behind middle child picked");
  r.send({});
}

// Boot-arg forced mode is untouched by the latch.
static void case_forced_mode_verbatim() {
  g_case = "forced_mode_verbatim";
  Rig r;
  r.svc._edgeMaskForced = true;
  r.svc._edgeMask = hidwire12::kDigEdgeBit11;
  Rig::Out d = r.send({C(0, 100, kYBottom), C(1, 500, kYMid)});
  check(d.edge[0] == hidwire12::kDigEdgeBit11 && d.edge[1] == hidwire12::kDigEdgeBit11,
        "forced mask on every child");
  Rig::Out m = r.send({C(0, 110, kYBottom), C(1, 510, kYMid)});
  check(m.edge[0] == hidwire12::kDigEdgeBit11 && m.edge[1] == hidwire12::kDigEdgeBit11,
        "forced mask on move");
  r.send({});
}

int main() {
  case_handoff_exhaustion();
  case_lift_behind_moving_finger();
  case_mid_lift_behind_moving_edge_finger();
  case_simultaneous_lifts();
  case_second_down_is_latched();
  case_lift_without_wire_client();
  case_first_nonzero_mask_kept();
  case_middle_then_edge();
  case_forced_mode_verbatim();
  printf("hid_residual_lift: %d checks, %d failed\n", g_checks, g_fails);
  return g_fails ? 1 : 0;
}
