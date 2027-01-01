// SPDX-License-Identifier: BSD-2-Clause-Patent
// Host acceptance for the default-off digitizer edge-mask annotation
// (y35a_hid_edgemask, HidEventWire12.h serializeFrameEx / edgeMaskFromRaw).
// Build:
//   clang++ -std=c++17 -Wall -Wextra -Werror -fsanitize=address,undefined \
//       -pthread drivers/HidShim4903/Test/hid_edgemask_host.cpp -o hid_edgemask_host
#include "../HidEventWire12.h"

#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#include <string>

using namespace hidwire12;
using hidphaseb::ContactTracker;
using hidphaseb::DigitizerFrame;
using hidphaseb::RawContact;

static unsigned g_checks = 0;
#define CHECK(c)                                                   \
  do {                                                             \
    ++g_checks;                                                    \
    if (!(c)) {                                                    \
      fprintf(stderr, "FAIL %s:%d: %s\n", __FILE__, __LINE__, #c); \
      abort();                                                     \
    }                                                              \
  } while (0)

static RawContact rc(uint32_t slot, uint32_t x, uint32_t y, uint32_t z = 40) {
  RawContact r;
  r.slot = slot; r.x = x; r.y = y; r.z = z;
  return r;
}

// Mirrors __UIEventHIDTouchEdgeTypeForHIDEvent (0x1ad5f2fcc): bit11->1,
// else bit12->2, else bit13->3, else bit18->4, else 0.
static uint32_t uiEdgeType(uint32_t m) {
  if (m & (1u << 11)) return 1;
  if (m & (1u << 12)) return 2;
  if (m & (1u << 13)) return 3;
  if ((m >> 16) & 4u) return 4;
  return 0;
}
// Mirrors __UIEventHIDTouchEdgeAimForHIDEvent (0x1ad5f3014): bits 24..27.
static uint32_t uiEdgeAim(uint32_t m) { return (m >> 24) & 0x0Fu; }

static void testWhitelist() {
  CHECK(kDigEdgeAllowedBits == (0x800u | 0x1000u | 0x2000u | 0x40000u | 0x0F000000u));
  CHECK(edgeMaskFromRaw(0) == 0);
  CHECK(edgeMaskFromRaw(0x800u) == 0x800u);
  CHECK(edgeMaskFromRaw(0x0F000000u) == 0x0F000000u);
  CHECK(edgeMaskFromRaw(0x0F043800u) == 0x0F043800u);
  // force bits (14/15) and anything outside the whitelist fail closed.
  CHECK(edgeMaskFromRaw(1u << 14) == 0);
  CHECK(edgeMaskFromRaw(1u << 15) == 0);
  CHECK(edgeMaskFromRaw(0x800u | (1u << 14)) == 0);
  CHECK(edgeMaskFromRaw(0x0F043800u | (1u << 15)) == 0);
  CHECK(edgeMaskFromRaw(0xFFFFFFFFu) == 0);
  CHECK(edgeMaskFromRaw(1u << 0) == 0);
  CHECK(edgeMaskFromRaw(1u << 28) == 0);
  for (uint32_t t = 1; t <= 4; ++t) {
    const uint32_t code = t == 1 ? 0x800u : t == 2 ? 0x1000u : t == 3 ? 0x2000u : 0x40000u;
    CHECK(uiEdgeType(code) == t);
  }
}

// v142: coordinate classification of a single down-position, independent of
// any latch state.
static void testEdgeBandBitsForY() {
  CHECK(kEdgeBandFixed == hidphaseb::kFixedOne / 20);
  CHECK(kEdgeTypeTop == kDigEdgeBit13 && kEdgeTypeBottom == kDigEdgeBit18);
  CHECK(uiEdgeType(kEdgeTypeTop) == 3);
  CHECK(uiEdgeType(kEdgeTypeBottom) == 4);
  // Top band, inclusive boundary.
  CHECK(edgeBandBitsForY(0) == kEdgeTypeTop);
  CHECK(edgeBandBitsForY(kEdgeBandFixed) == kEdgeTypeTop);
  // First middle-screen value past the top band: no bits (the mutation-red
  // pin -- a >= instead of > here, or vice versa, flips this check).
  CHECK(edgeBandBitsForY(kEdgeBandFixed + 1) == 0);
  CHECK(edgeBandBitsForY(hidphaseb::kFixedOne / 2) == 0);
  // Bottom band, inclusive boundary, both sides of it.
  CHECK(edgeBandBitsForY(hidphaseb::kFixedOne - kEdgeBandFixed - 1) == 0);
  CHECK(edgeBandBitsForY(hidphaseb::kFixedOne - kEdgeBandFixed) == kEdgeTypeBottom);
  CHECK(edgeBandBitsForY(hidphaseb::kFixedOne) == kEdgeTypeBottom);
  CHECK(edgeBandBitsForY(0xFFFFu) == kEdgeTypeBottom);  // post-dispatch-clamp max
}

// v142: a touch's classification is decided once, on its down event, and
// held for its life -- a drag from the edge to mid-screen still reads as
// an edge swipe, and an unrelated concurrent touch never leaks bits.
static void testEdgeLatchLifecycle() {
  EdgeLatch lat;
  // Top-band down -> latched; a move to mid-screen and the eventual lift
  // both keep reporting the top bits; the slot is freed after the lift.
  CHECK(lat.bitsFor(5, 0x27, 10) == kEdgeTypeTop);
  CHECK(lat.bitsFor(5, 4, hidphaseb::kFixedOne / 2) == kEdgeTypeTop);
  CHECK(lat.bitsFor(5, 3, hidphaseb::kFixedOne / 2) == kEdgeTypeTop);
  CHECK(lat.bitsFor(5, 4, hidphaseb::kFixedOne / 2) == 0);  // slot freed, unknown identity now

  // Bottom-band down for one identity; a concurrent middle-screen down for
  // another identity never latches and never picks up the first one's bits.
  CHECK(lat.bitsFor(9, 0x27, hidphaseb::kFixedOne - 1) == kEdgeTypeBottom);
  CHECK(lat.bitsFor(6, 0x27, hidphaseb::kFixedOne / 2) == 0);
  CHECK(lat.bitsFor(6, 4, 0) == 0);          // never latched: 0 even though y=0 looks like "top"
  CHECK(lat.bitsFor(9, 4, 0) == kEdgeTypeBottom);  // unaffected by the other identity
  CHECK(lat.bitsFor(9, 3, 0) == kEdgeTypeBottom);
  CHECK(lat.bitsFor(9, 4, 0) == 0);          // freed after its own lift

  // A held sample (eventMask 0) is never annotated and never disturbs an
  // existing latch -- mirrors serializeFrameEx's own held-child rule.
  EdgeLatch lat2;
  CHECK(lat2.bitsFor(1, 0x27, 0) == kEdgeTypeTop);
  CHECK(lat2.bitsFor(1, 0, 0) == 0);
  CHECK(lat2.bitsFor(1, 4, 0) == kEdgeTypeTop);
  // identity 0 is the sentinel: never reports or latches bits.
  CHECK(lat2.bitsFor(0, 0x27, 0) == 0);
}

static void testDefaultOffByteIdentical() {
  ContactTracker t;
  DigitizerFrame f;
  RawContact c[3] = {rc(0, 10, 20), rc(1, 300, 400), rc(2, 700, 1200)};
  uint8_t a[kMaxStreamBytes], b[kMaxStreamBytes];
  CHECK(t.build(c, 3, 0x1122334455667788ull, f));
  const uint32_t len = serializeFrame(f, 0x00000001000002a5ull, true, a, sizeof a);
  CHECK(len == 28 + 4 * 104);
  CHECK(serializeFrameEx(f, 0x00000001000002a5ull, true, 0, b, sizeof b) == len);
  CHECK(memcmp(a, b, len) == 0);
  // Move frame, lift frame, held frame: still identical with mask 0.
  c[0].x = 11;
  CHECK(t.build(c, 3, 9, f));
  const uint32_t len2 = serializeFrame(f, 7, true, a, sizeof a);
  CHECK(serializeFrameEx(f, 7, true, 0, b, sizeof b) == len2 && memcmp(a, b, len2) == 0);
  CHECK(t.build(c, 1, 10, f));
  const uint32_t len3 = serializeFrame(f, 7, true, a, sizeof a);
  CHECK(serializeFrameEx(f, 7, true, 0, b, sizeof b) == len3 && memcmp(a, b, len3) == 0);
  CHECK(t.build(c, 1, 11, f));  // unchanged: eventMask 0 (held)
  CHECK(f.eventMask == 0);
  const uint32_t len4 = serializeFrame(f, 7, true, a, sizeof a);
  CHECK(serializeFrameEx(f, 7, true, 0, b, sizeof b) == len4 && memcmp(a, b, len4) == 0);
  CHECK(serializeFrameEx(f, 7, true, 0, b, len4 - 1) == 0);
}

static void testMaskOrKeepsOriginalBits() {
  ContactTracker t;
  DigitizerFrame f;
  RawContact c = rc(4, 100, 200);
  uint8_t base[kMaxStreamBytes], out[kMaxStreamBytes];
  const uint32_t bits = kDigEdgeBit11 | (3u << 24);
  CHECK(t.build(&c, 1, 1, f));
  CHECK(f.child[0].eventMask == 0x27u && f.eventMask == 0x27u);
  const uint32_t len = serializeFrame(f, 5, true, base, sizeof base);
  CHECK(serializeFrameEx(f, 5, true, bits, out, sizeof out) == len);
  const uint8_t *p = out + kStreamHeaderBytes;
  const uint8_t *c0 = p + kDigitizerRecordBytes;
  CHECK(get32(p + kDigOffEventMask) == (0x27u | bits));
  CHECK(get32(c0 + kDigOffEventMask) == (0x27u | bits));
  CHECK(get32(c0 + kDigOffEventMask) == (get32(c0 + kDigOffEventMask) | 0x27u));
  CHECK(uiEdgeType(get32(c0 + kDigOffEventMask)) == 1);
  CHECK(uiEdgeAim(get32(c0 + kDigOffEventMask)) == 3);
  // Frame handed to the stats/held logic is untouched.
  CHECK(f.child[0].eventMask == 0x27u && f.eventMask == 0x27u);
  // Every byte outside the two eventMask dwords is identical to the base.
  for (uint32_t o = 0; o < len; ++o) {
    const bool isMask = (o >= 0x1c + kDigOffEventMask && o < 0x1c + kDigOffEventMask + 4) ||
                        (o >= 0x1c + kDigitizerRecordBytes + kDigOffEventMask &&
                         o < 0x1c + kDigitizerRecordBytes + kDigOffEventMask + 4);
    if (!isMask) CHECK(out[o] == base[o]);
  }
  // Move frame: 4 | bits.
  c.x = 150;
  CHECK(t.build(&c, 1, 2, f) && f.child[0].eventMask == 4u);
  CHECK(serializeFrameEx(f, 5, true, bits, out, sizeof out) == len);
  CHECK(get32(out + kStreamHeaderBytes + kDigitizerRecordBytes + kDigOffEventMask) == (4u | bits));
  CHECK(get32(out + kStreamHeaderBytes + kDigOffEventMask) == (4u | bits));
  // Lift frame: 3 | bits on the lift child, parent still annotated.
  CHECK(t.build(nullptr, 0, 3, f) && f.child[0].touch == 0 && f.child[0].eventMask == 3u);
  CHECK(serializeFrameEx(f, 5, true, bits, out, sizeof out) == len);
  CHECK(get32(out + kStreamHeaderBytes + kDigitizerRecordBytes + kDigOffEventMask) == (3u | bits));
  CHECK(get32(out + kStreamHeaderBytes + kDigOffEventMask) == (3u | bits));
  CHECK(get32(out + kStreamHeaderBytes + kDigitizerRecordBytes + kDigOffEventMask) != 0);
}

static void testHeldIsolationAndParentConsistency() {
  ContactTracker t;
  DigitizerFrame f;
  RawContact c = rc(2, 50, 60);
  uint8_t out[kMaxStreamBytes];
  const uint32_t bits = kDigEdgeBit18 | (15u << 24);
  CHECK(t.build(&c, 1, 1, f));
  CHECK(serializeFrameEx(f, 3, true, bits, out, sizeof out) == 28 + 2 * 104);
  // Same position again -> held child, eventMask 0 on both records.
  CHECK(t.build(&c, 1, 2, f) && f.eventMask == 0 && f.child[0].eventMask == 0);
  const uint32_t len = serializeFrameEx(f, 3, true, bits, out, sizeof out);
  CHECK(len == 28 + 2 * 104);
  const uint8_t *p = out + kStreamHeaderBytes;
  const uint8_t *c0 = p + kDigitizerRecordBytes;
  CHECK(get32(p + kDigOffEventMask) == 0);
  CHECK(get32(c0 + kDigOffEventMask) == 0);
  CHECK(f.eventMask == 0 && f.child[0].eventMask == 0);
  // Two children: parent is the union of annotated children, one mask.
  ContactTracker t2;
  DigitizerFrame f2;
  RawContact two[2] = {rc(0, 10, 10), rc(1, 700, 1200)};
  CHECK(t2.build(two, 2, 3, f2));
  CHECK(serializeFrameEx(f2, 3, true, bits, out, sizeof out) == 28 + 3 * 104);
  p = out + kStreamHeaderBytes;
  const uint32_t pm = get32(p + kDigOffEventMask);
  const uint32_t m0 = get32(p + kDigitizerRecordBytes + kDigOffEventMask);
  const uint32_t m1 = get32(p + 2 * kDigitizerRecordBytes + kDigOffEventMask);
  CHECK(pm == (m0 | m1));
  CHECK(m0 == (0x27u | bits) && m1 == (0x27u | bits));
  CHECK(uiEdgeType(pm) == uiEdgeType(m0) && uiEdgeType(pm) == uiEdgeType(m1));
  CHECK(uiEdgeType(pm) == 4 && uiEdgeAim(pm) == 15);
  CHECK(get32(p + kDigOffChildMask) == (0x27u | 0x27u));
  // Mixed: one held child (0) + one down child -> parent union = 0x27|bits.
  CHECK(t2.build(two, 2, 4, f2));  // both unchanged -> all held
  CHECK(f2.eventMask == 0);
  CHECK(serializeFrameEx(f2, 3, true, bits, out, sizeof out) == 28 + 3 * 104);
  p = out + kStreamHeaderBytes;
  CHECK(get32(p + kDigOffEventMask) == 0);
  CHECK(get32(p + kDigitizerRecordBytes + kDigOffEventMask) == 0);
  CHECK(get32(p + 2 * kDigitizerRecordBytes + kDigOffEventMask) == 0);
  two[1].x = 650;
  CHECK(t2.build(two, 2, 5, f2));
  CHECK(serializeFrameEx(f2, 3, true, bits, out, sizeof out) == 28 + 3 * 104);
  p = out + kStreamHeaderBytes;
  CHECK(get32(p + kDigitizerRecordBytes + kDigOffEventMask) == 0);       // held child untouched
  CHECK(get32(p + 2 * kDigitizerRecordBytes + kDigOffEventMask) == (4u | bits));
  CHECK(get32(p + kDigOffEventMask) == (4u | bits));  // union of annotated children
}

// Source contract: the service reads the boot-arg once in start(), uses the
// annotated serializer on the wire path only, and leaves the frame passed to
// logDigitizerStats() unmodified.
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
  CHECK(hdr.find("kHidShimEdgeMaskArg \"y35a_hid_edgemask\"") != std::string::npos);
  CHECK(hdr.find("_edgeMaskForced;") != std::string::npos);
  CHECK(hdr.find("hidwire12::EdgeLatch _edgeLatch;") != std::string::npos);
  CHECK(src.find("PE_parse_boot_argn(kHidShimEdgeMaskArg") != std::string::npos);
  CHECK(src.find("hidwire12::edgeMaskFromRaw(") != std::string::npos);
  const size_t start = src.find("bool HidShimEventService::start(");
  const size_t read = src.find("_edgeMaskForced = hidEdgeMaskBootArg(&bootMask);", start);
  const size_t reg = src.find("registerService();", start);
  CHECK(read != std::string::npos && read > start && read < reg);
  const size_t initFn = src.find("bool HidShimEventService::init(");
  const size_t initZero = src.find("_edgeMask = 0;", initFn);
  const size_t initForcedFalse = src.find("_edgeMaskForced = false;", initFn);
  const size_t initLatchClear = src.find("_edgeLatch.clear();", initFn);
  const size_t initEnd = src.find("\n}\n", initFn);
  CHECK(initZero != std::string::npos && initZero < initEnd);
  CHECK(initForcedFalse != std::string::npos && initForcedFalse > initZero && initForcedFalse < initEnd);
  CHECK(initLatchClear != std::string::npos && initLatchClear > initForcedFalse && initLatchClear < initEnd);
  const size_t disp = src.find("HidShimEventService::dispatchDigitizerEvent(");
  CHECK(disp != std::string::npos);
  // Dynamic mode (the default: no boot-arg) must run through the shared
  // per-touch latch, and the forced/dynamic choice must be decided before
  // the one serializeFrameEx call site -- the same call both injected
  // (injectTap/injectSwipe funnel into this same dispatch) and real-touch
  // frames go through.
  const size_t dynGate = src.find("if (!_edgeMaskForced)", disp);
  const size_t latchCall = src.find("_edgeLatch.bitsFor(", disp);
  const size_t call = src.find("hidwire12::serializeFrameEx(frame, _senderID, true, edgeBits",
                              disp);
  const size_t stats = src.find("logDigitizerStats(frame)", disp);
  CHECK(dynGate != std::string::npos && dynGate < call);
  CHECK(latchCall != std::string::npos && latchCall > dynGate && latchCall < call);
  CHECK(call != std::string::npos && stats != std::string::npos && call < stats);
  CHECK(src.find("serializeFrame(frame, _senderID, true, _wireBuf", disp) == std::string::npos);
  // injectTap and injectSwipe funnel through the very same dispatch call
  // (no separate inject-only edge-mask path), so they share the latch too.
  const size_t tapFn = src.find("HidShimEventService::injectTap(");
  const size_t swipeFn = src.find("HidShimEventService::injectSwipe(");
  CHECK(tapFn != std::string::npos && swipeFn != std::string::npos);
  CHECK(src.find("dispatchDigitizerEvent(", tapFn) != std::string::npos &&
       src.find("dispatchDigitizerEvent(", tapFn) < (swipeFn > tapFn ? swipeFn : src.size()));
  CHECK(src.find("dispatchDigitizerEvent(", swipeFn) != std::string::npos);
}

int main() {
  testWhitelist();
  testEdgeBandBitsForY();
  testEdgeLatchLifecycle();
  testDefaultOffByteIdentical();
  testMaskOrKeepsOriginalBits();
  testHeldIsolationAndParentConsistency();
  testServiceSourceContract();
  printf("hid_edgemask_host: %u checks passed\n", g_checks);
  return 0;
}
