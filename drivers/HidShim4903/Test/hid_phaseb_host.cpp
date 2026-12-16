// SPDX-License-Identifier: BSD-2-Clause-Patent
// Phase-B host acceptance for HidEventCore.h (IOHID-PHASEB-DESIGN.md 3/4):
// tracker press/move/lift + forced lift-off, identity stability, clamping,
// ring wrap-around, overflow policy (lift reserve), notification
// coalescing, and a concurrent writer/reader run over the same ring code the
// kernel HidShimEventService maps into user space.
// Build:
//   clang++ -std=c++17 -Wall -Wextra -Werror -fsanitize=address,undefined \
//       -pthread drivers/HidShim4903/Test/hid_phaseb_host.cpp -o hid_phaseb_host
#include "../HidEventCore.h"

#include <stdio.h>
#include <stdlib.h>

#include <atomic>
#include <thread>
#include <vector>

using namespace hidphaseb;

static unsigned g_checks = 0;
#define CHECK(c)                                                         \
  do {                                                                   \
    ++g_checks;                                                          \
    if (!(c)) {                                                          \
      fprintf(stderr, "FAIL %s:%d: %s\n", __FILE__, __LINE__, #c);       \
      abort();                                                           \
    }                                                                    \
  } while (0)

static const uint32_t kFull = kDigitizerEventRange | kDigitizerEventTouch |
                              kDigitizerEventPosition | kDigitizerEventIdentity;
static const uint32_t kLift = kDigitizerEventRange | kDigitizerEventTouch;

static RawContact rc(uint32_t slot, uint32_t x, uint32_t y, uint32_t z = 40) {
  RawContact r;
  r.slot = slot; r.x = x; r.y = y; r.z = z;
  return r;
}

static DigitizerFrame seqFrame(uint32_t seq) {
  DigitizerFrame f;
  memset(&f, 0, sizeof f);
  f.seq = seq;
  f.count = 1;
  f.child[0].x = seq * 7u;
  f.child[0].touch = 1;
  f.checksum = frameChecksum(f);
  return f;
}

struct Ring {
  std::vector<uint32_t> mem;
  HidEventRing ring;
  Ring(uint32_t cap, uint32_t reserve) : mem(HidEventRing::bytesFor(cap) / 4 + 1, 0xA5A5A5A5u) {
    CHECK(ring.attach(mem.data(), uint32_t(mem.size() * 4), true, cap, reserve));
  }
};

static void caseClamp() {
  CHECK(normalize(0, 720) == 0);
  CHECK(normalize(719, 720) == kFixedOne);
  CHECK(normalize(5000, 720) == kFixedOne);
  CHECK(normalize(1279, 1280) == kFixedOne);
  CHECK(normalize(0xFFFFFFFFu, 1280) == kFixedOne);
  CHECK(normalize(359, 719 + 1) == uint32_t((359ull << 16) / 719));
  CHECK(normalize(50, 1) == 0 && normalize(50, 0) == 0);
  ContactTracker t;
  DigitizerFrame f;
  RawContact in[1] = {rc(0, 9999, 99999, 999)};
  CHECK(t.build(in, 1, 1, f));
  CHECK(f.child[0].x == kFixedOne && f.child[0].y == kFixedOne);
  CHECK(f.child[0].tipPressure == 0xff);
}

static void casePressMoveLift() {
  ContactTracker t;
  t.setExtent(720, 1280);
  DigitizerFrame f;
  RawContact a[1] = {rc(0, 0, 0)};
  CHECK(t.build(a, 1, 0x1122334455667788ull, f));
  CHECK(f.count == 1 && f.seq == 1 && f.transducer == kTransducerHand && f.isBuiltIn == 1);
  CHECK(f.timestampLo == 0x55667788u && f.timestampHi == 0x11223344u);
  CHECK(f.child[0].eventMask == kFull && f.eventMask == kFull);
  CHECK(f.child[0].identity == 1 && f.child[0].range == 1 && f.child[0].touch == 1);
  CHECK(f.checksum == frameChecksum(f) && !frameHasLift(f));
  RawContact b[1] = {rc(0, 719, 1279)};
  CHECK(t.build(b, 1, 2, f));
  CHECK(f.child[0].eventMask == kDigitizerEventPosition && f.child[0].identity == 1);
  CHECK(f.child[0].x == kFixedOne && f.child[0].y == kFixedOne);
  CHECK(t.build(b, 1, 3, f));  // stationary: still one parent, empty child mask
  CHECK(f.count == 1 && f.child[0].eventMask == 0 && f.eventMask == 0);
  CHECK(t.build(nullptr, 0, 4, f));  // lift-off
  CHECK(f.count == 1 && f.child[0].eventMask == kLift && f.child[0].identity == 1);
  CHECK(f.child[0].range == 0 && f.child[0].touch == 0 && f.child[0].x == kFixedOne);
  CHECK(frameHasLift(f) && !t.active(0));
  CHECK(!t.build(nullptr, 0, 5, f));  // nothing left to report
  CHECK(t.build(a, 1, 6, f));
  CHECK(f.child[0].identity == 2 && f.child[0].eventMask == kFull);
}

static void caseMultiTouchOrderAndForcedLift() {
  ContactTracker t;
  DigitizerFrame f;
  RawContact two[2] = {rc(3, 100, 200), rc(1, 300, 400)};
  CHECK(t.build(two, 2, 1, f));
  CHECK(f.count == 2 && f.child[0].index == 3 && f.child[1].index == 1);
  CHECK(f.child[0].identity == 1 && f.child[1].identity == 2);
  // controller silently drops slot 3: reported first, synthesized lift after
  RawContact one[1] = {rc(1, 310, 400)};
  CHECK(t.build(one, 1, 2, f));
  CHECK(f.count == 2);
  CHECK(f.child[0].index == 1 && f.child[0].eventMask == kDigitizerEventPosition);
  CHECK(f.child[1].index == 3 && f.child[1].eventMask == kLift && f.child[1].touch == 0);
  CHECK(f.child[1].identity == 1);
  CHECK(f.eventMask == (kDigitizerEventPosition | kLift));
  // duplicate slot in one frame and out-of-range slot are ignored
  RawContact dup[3] = {rc(1, 310, 400), rc(1, 0, 0), rc(12, 5, 5)};
  CHECK(t.build(dup, 3, 3, f));
  CHECK(f.count == 1 && f.child[0].index == 1 && f.child[0].x == normalize(310, 720));
  // ten simultaneous contacts, extra slots dropped
  RawContact many[12];
  for (uint32_t i = 0; i < 12; ++i) many[i] = rc(i, i * 10, i * 20);
  CHECK(t.build(many, 12, 4, f));
  CHECK(f.count == kMaxContacts);
  for (uint32_t i = 0; i < kMaxContacts; ++i) CHECK(f.child[i].index == i);
  CHECK(t.build(nullptr, 0, 5, f));
  CHECK(f.count == kMaxContacts);
  for (uint32_t i = 0; i < kMaxContacts; ++i) CHECK(f.child[i].touch == 0);
}

static void caseRingWrap() {
  Ring r(4, 1);
  DigitizerFrame out;
  uint32_t next = 1, expect = 1;
  for (int round = 0; round < 500; ++round) {
    bool n;
    CHECK(r.ring.push(seqFrame(next++), false, &n));
    CHECK(r.ring.push(seqFrame(next++), false, &n));
    CHECK(r.ring.pop(out) && out.seq == expect++ && out.checksum == frameChecksum(out));
    CHECK(r.ring.pop(out) && out.seq == expect++);
    CHECK(!r.ring.pop(out));
  }
  CHECK(r.ring.dropped() == 0 && r.ring.size() == 0);
  // reattach as a client over the same memory
  HidEventRing client;
  CHECK(client.attach(r.mem.data(), uint32_t(r.mem.size() * 4), false, 0, 0));
  CHECK(!client.attach(r.mem.data(), 16, false, 0, 0));
  HidEventRing bad;
  CHECK(!bad.attach(r.mem.data(), uint32_t(r.mem.size() * 4), true, 3, 0));
  CHECK(!bad.attach(r.mem.data(), 8, true, 4, 0));
}

static void caseOverflowPolicy() {
  Ring r(4, 1);
  DigitizerFrame out;
  bool n;
  CHECK(r.ring.push(seqFrame(1), false, &n));
  CHECK(r.ring.push(seqFrame(2), false, &n));
  CHECK(r.ring.push(seqFrame(3), false, &n));
  CHECK(r.ring.push(seqFrame(4), false, &n));  // evicts 1
  CHECK(r.ring.push(seqFrame(5), true, &n));   // lift uses the reserve
  CHECK(r.ring.size() == 4);
  CHECK(r.ring.push(seqFrame(6), false, &n));  // evicts 2 and 3
  CHECK(r.ring.push(seqFrame(7), false, &n));  // evicts 4
  CHECK(!r.ring.push(seqFrame(8), false, &n)); // oldest is a lift: newcomer dropped
  CHECK(r.ring.dropped() == 5 && r.ring.liftDrops() == 0);
  CHECK(r.ring.pop(out) && out.seq == 5);
  CHECK(r.ring.pop(out) && out.seq == 6);
  CHECK(r.ring.pop(out) && out.seq == 7);
  CHECK(!r.ring.pop(out));
  Ring l(4, 1);
  for (uint32_t i = 10; i < 15; ++i) CHECK(l.ring.push(seqFrame(i), true, &n));
  CHECK(l.ring.liftDrops() == 1);
  CHECK(l.ring.pop(out) && out.seq == 11);
}

static void caseNotifyCoalescing() {
  Ring r(8, 1);
  DigitizerFrame out;
  unsigned wakes = 0;
  bool n;
  for (uint32_t i = 1; i <= 5; ++i) {
    CHECK(r.ring.push(seqFrame(i), false, &n));
    wakes += n;
  }
  CHECK(wakes == 1);
  CHECK(r.ring.pop(out));  // partial read keeps the wake-up consumed
  CHECK(r.ring.push(seqFrame(6), false, &n) && !n);
  while (r.ring.pop(out)) {}
  CHECK(r.ring.push(seqFrame(7), false, &n) && n);  // drained -> re-armed
  CHECK(r.ring.notifies() == 2);
}

static void caseConcurrent() {
  Ring r(16, 2);
  const uint32_t kN = 200000;
  std::atomic<bool> done(false);
  std::atomic<uint32_t> wakes(0);
  uint32_t popped = 0, last = 0;
  bool bad = false;
  std::thread writer([&] {
    for (uint32_t i = 1; i <= kN; ++i) {
      bool n = false;
      r.ring.push(seqFrame(i), (i % 97) == 0, &n);
      if (n) wakes.fetch_add(1);
    }
    done.store(true);
  });
  DigitizerFrame out;
  for (;;) {
    bool finished = done.load();
    while (r.ring.pop(out)) {
      if (out.checksum != frameChecksum(out) || out.seq <= last || out.child[0].x != out.seq * 7u)
        bad = true;
      last = out.seq;
      ++popped;
    }
    if (finished) break;
  }
  writer.join();
  while (r.ring.pop(out)) { ++popped; }
  CHECK(!bad);
  CHECK(popped + r.ring.dropped() == kN);
  CHECK(wakes.load() == r.ring.notifies() && wakes.load() >= 1);
  printf("concurrent: popped=%u dropped=%u liftDrops=%u wakes=%u\n", popped,
         r.ring.dropped(), r.ring.liftDrops(), wakes.load());
}

int main() {
  caseClamp();
  casePressMoveLift();
  caseMultiTouchOrderAndForcedLift();
  caseRingWrap();
  caseOverflowPolicy();
  caseNotifyCoalescing();
  caseConcurrent();
  printf("hid_phaseb_host: all %u checks passed\n", g_checks);
  return 0;
}
