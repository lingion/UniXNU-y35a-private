// SPDX-License-Identifier: BSD-2-Clause-Patent
// Phase-C host acceptance for HidEventWire12.h: exact 16G102 IOHIDEvent
// stream offsets/endianness, a reference parser that mirrors
// IOHIDEventCreateWithBytes acceptance rules and depth-tree insertion,
// IODataQueue wrap-around (marker and no-marker cases), overflow, multi
// finger lift-off, and a concurrent producer/consumer run.
// Build:
//   clang++ -std=c++17 -Wall -Wextra -Werror -fsanitize=address,undefined \
//       -pthread drivers/HidShim4903/Test/hid_wire12_host.cpp -o hid_wire12_host
#include "../HidEventWire12.h"

#include <stdio.h>
#include <stdlib.h>

#include <atomic>
#include <string>
#include <thread>
#include <vector>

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

// Mirror of IOHIDEventCreateWithBytes (16G102 0x181144f4c): returns record
// count accepted, fills parent index per record (-1 for root).
static int parseLikeIOKit(const uint8_t *b, uint32_t len, int *parent, int maxRec) {
  if (len < 0x1c) return -1;
  const uint32_t avail = len - 0x1c;
  const uint32_t attr = get32(b + 0x14), count = get32(b + 0x18);
  if (!(avail > attr) || count == 0) return -1;
  uint32_t off = attr;
  int n = 0;
  std::vector<int> depthOf;
  int last = -1;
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
      if (p < 0) p = 0;  // IOKit appends to the root when the chain ends
    }
    parent[n] = p;
    depthOf.push_back(d);
    last = n++;
    off += sz;
    if (!(avail > off)) break;
  }
  return n;
}

static void testOffsets() {
  CHECK(kStreamHeaderBytes == 28 && kDigitizerRecordBytes == 104 && kMaxStreamBytes == 1172);
  ContactTracker t;
  DigitizerFrame f;
  RawContact c[2] = {rc(3, 719, 0, 255), rc(5, 0, 1279, 1000)};
  CHECK(t.build(c, 2, 0x1122334455667788ull, f));
  uint8_t buf[kMaxStreamBytes];
  memset(buf, 0xcc, sizeof buf);
  const uint32_t len = serializeFrame(f, 0x00000001000002a5ull, true, buf, sizeof buf);
  CHECK(len == 28 + 3 * 104);
  // little-endian timestamp bytes
  const uint8_t ts[8] = {0x88, 0x77, 0x66, 0x55, 0x44, 0x33, 0x22, 0x11};
  CHECK(memcmp(buf, ts, 8) == 0);
  CHECK(get64(buf + 8) == 0x00000001000002a5ull);
  CHECK(get32(buf + 0x10) == (kOptAbsolute | kOptRange | kOptTouch));
  CHECK(get32(buf + 0x14) == 0 && get32(buf + 0x18) == 3);
  const uint8_t *p = buf + 0x1c;
  CHECK(get32(p) == 0x68 && get32(p + 4) == 0xb && p[0xc] == 0);
  CHECK(p[0xd] == 0 && p[0xe] == 0 && p[0xf] == 0);
  CHECK(get32(p + kDigOffTransducer) == hidphaseb::kTransducerHand);
  CHECK(get32(p + kDigOffOrientType) == 0);
  const uint8_t *c0 = p + 0x68, *c1 = p + 0xd0;
  CHECK(c0[0xc] == 1 && c1[0xc] == 1);
  CHECK(get32(c0 + kDigOffIndex) == 3 && get32(c1 + kDigOffIndex) == 5);
  CHECK(get32(c0 + kDigOffX) == 0x10000 && get32(c0 + kDigOffY) == 0);
  CHECK(get32(c1 + kDigOffX) == 0 && get32(c1 + kDigOffY) == 0x10000);
  CHECK(get32(c0 + kDigOffTransducer) == 2 && get32(c0 + kDigOffOrientType) == 2);
  CHECK(get32(c0 + kDigOffTipPressure) == 0x10000);
  CHECK(get32(c0 + kDigOffIdentity) != 0 && get32(c0 + kDigOffIdentity) != get32(c1 + kDigOffIdentity));
  CHECK(get32(c0 + kDigOffEventMask) == (1u | 2u | 4u | 32u));
  CHECK(get32(p + kDigOffChildMask) == (1u | 2u | 4u | 32u));
  for (uint32_t o = 0x5c; o < 0x68; ++o) CHECK(c0[o] == 0);
  for (uint32_t o = len; o < sizeof buf; ++o) CHECK(buf[o] == 0xcc);
  int parent[16];
  CHECK(parseLikeIOKit(buf, len, parent, 16) == 3);
  CHECK(parent[0] == -1 && parent[1] == 0 && parent[2] == 0);
  // Rejections IOKit applies.
  CHECK(serializeFrame(f, 0, true, buf, len - 1) == 0);
  CHECK(parseLikeIOKit(buf, 0x1b, parent, 16) == -1);
  put32(buf + 0x18, 0);
  CHECK(parseLikeIOKit(buf, len, parent, 16) == -1);
  DigitizerFrame empty;
  memset(&empty, 0, sizeof empty);
  CHECK(serializeFrame(empty, 0, true, buf, sizeof buf) == 0);
  // displayIntegrated has no wire bit in 16G102: streams must be byte-identical
  {
    uint8_t a[kMaxStreamBytes], b[kMaxStreamBytes];
    CHECK(serializeFrame(f, 7, true, a, sizeof a) == len);
    CHECK(serializeFrame(f, 7, false, b, sizeof b) == len);
    CHECK(memcmp(a, b, len) == 0);
    CHECK(get32(a + 0x10) == (kOptAbsolute | kOptRange | kOptTouch));
  }
}

static void testLiftoff() {
  ContactTracker t;
  DigitizerFrame f;
  uint8_t buf[kMaxStreamBytes];
  RawContact all[10];
  for (uint32_t i = 0; i < 10; ++i) all[i] = rc(i, i * 70, i * 120);
  CHECK(t.build(all, 10, 1, f));
  CHECK(serializeFrame(f, 7, true, buf, sizeof buf) == kMaxStreamBytes);
  CHECK(t.build(all, 4, 2, f));  // six fingers vanish silently
  const uint32_t len = serializeFrame(f, 7, true, buf, sizeof buf);
  CHECK(len == 28 + 11 * 104);
  uint32_t lifts = 0;
  for (uint32_t i = 0; i < 10; ++i) {
    const uint8_t *c = buf + 0x1c + (1 + i) * 0x68;
    const uint32_t opt = get32(c + 8);
    if (!(opt & kOptTouch)) {
      ++lifts;
      CHECK(!(opt & kOptRange));
      CHECK(get32(c + kDigOffEventMask) == 3u);
      CHECK(get32(c + kDigOffTipPressure) == 0);
      CHECK(get32(c + kDigOffIndex) >= 4);
    }
  }
  CHECK(lifts == 6);
  CHECK(get32(buf + 0x10) & kOptTouch);  // parent still touching
  CHECK(t.build(nullptr, 0, 3, f));
  CHECK(serializeFrame(f, 7, true, buf, sizeof buf) == 28 + 5 * 104);
  CHECK((get32(buf + 0x10) & (kOptRange | kOptTouch)) == 0);  // final parent up
  CHECK(!t.build(nullptr, 0, 4, f));
}

static void testQueueWrap() {
  for (uint32_t qs = 64; qs <= 512; qs += 4) {
    std::vector<uint8_t> mem(DataQueueProducer::bytesFor(qs) + 16, 0xab);
    DataQueueProducer pq;
    CHECK(pq.attach(mem.data(), uint32_t(DataQueueProducer::bytesFor(qs)), qs));
    CHECK(get32(mem.data()) == qs);
    DataQueueConsumer cq(mem.data());
    uint32_t next = 0, expect = 0;
    for (int round = 0; round < 400; ++round) {
      const uint32_t sz = 4 + ((round * 7) % 9) * 4;  // 4..36 bytes
      uint8_t data[40];
      for (uint32_t i = 0; i < sz; ++i) data[i] = uint8_t(next + i);
      bool notify = false;
      const bool wasEmpty = cq.peek(nullptr) == nullptr;
      if (pq.enqueueStream(data, sz, false, &notify)) {
        CHECK(notify == wasEmpty || notify);
        if (wasEmpty) CHECK(notify);
        ++next;
      }
      if (round % 3 != 0) {
        uint32_t got = 0;
        const uint8_t *e = cq.peek(&got);
        if (e) {
          CHECK(got >= 4 && got <= 36 && got % 4 == 0);
          for (uint32_t i = 0; i < got; ++i) CHECK(e[i] == uint8_t(expect + i));
          CHECK(e + got <= mem.data() + 12 + qs);
          CHECK(cq.dequeueStream());
          ++expect;
        }
      }
    }
    while (const uint8_t *e = cq.peek(nullptr)) {
      (void)e;
      CHECK(cq.dequeueStream());
      ++expect;
    }
    CHECK(expect == next);
    for (size_t i = DataQueueProducer::bytesFor(qs); i < mem.size(); ++i) CHECK(mem[i] == 0xab);
  }
}

static void testOverflow() {
  std::vector<uint8_t> mem(DataQueueProducer::bytesFor(2048));
  DataQueueProducer pq;
  CHECK(!pq.attach(mem.data(), 100, 2048));
  CHECK(!pq.attach(mem.data(), uint32_t(mem.size()), 2046));
  CHECK(pq.attach(mem.data(), uint32_t(mem.size()), 2048));
  ContactTracker t;
  DigitizerFrame f;
  RawContact c = rc(0, 10, 10);
  uint8_t buf[kMaxStreamBytes];
  uint32_t ok = 0;
  for (int i = 0; i < 40; ++i) {
    c.x = 10 + i;
    CHECK(t.build(&c, 1, i, f));
    const uint32_t len = serializeFrame(f, 1, true, buf, sizeof buf);
    bool n = false;
    if (pq.enqueueStream(buf, len, false, &n)) ++ok;
  }
  CHECK(ok == 2048 / (4 + 28 + 2 * 104));  // 8 entries of 244 bytes
  CHECK(pq.dropped() == 40 - ok && pq.liftDrops() == 0);
  CHECK(t.build(nullptr, 0, 99, f));
  const uint32_t len = serializeFrame(f, 1, true, buf, sizeof buf);
  bool n = false;
  CHECK(!pq.enqueueStream(buf, len, true, &n));
  CHECK(pq.liftDrops() == 1);
  DataQueueConsumer cq(mem.data());
  CHECK(cq.dequeueStream());
  CHECK(!pq.enqueueStream(buf, len, true, &n));  // 244 free but needs strict < head
  CHECK(cq.dequeueStream());
  CHECK(pq.enqueueStream(buf, len, true, &n));
  uint32_t got = 0;
  const uint8_t *e = cq.peek(&got);
  int parent[16];
  CHECK(e && parseLikeIOKit(e, got, parent, 16) == 2);
}

static void testConcurrent() {
  const uint32_t qs = 4096;
  std::vector<uint8_t> mem(DataQueueProducer::bytesFor(qs));
  DataQueueProducer pq;
  CHECK(pq.attach(mem.data(), uint32_t(mem.size()), qs));
  std::atomic<bool> done(false);
  std::atomic<uint32_t> produced(0);
  uint32_t consumed = 0;
  std::thread prod([&] {
    uint8_t data[64];
    for (uint32_t i = 0; i < 200000; ++i) {
      const uint32_t sz = 8 + (i % 14) * 4;
      put32(data, i);
      put32(data + 4, sz);
      for (uint32_t k = 8; k < sz; ++k) data[k] = uint8_t(i ^ k);
      bool n;
      while (!pq.enqueueStream(data, sz, false, &n)) std::this_thread::yield();
      produced.store(i + 1, std::memory_order_release);
    }
    done.store(true, std::memory_order_release);
  });
  DataQueueConsumer cq(mem.data());
  for (;;) {
    uint32_t got;
    const uint8_t *e = cq.peek(&got);
    if (!e) {
      if (done.load(std::memory_order_acquire) && consumed == produced.load()) break;
      std::this_thread::yield();
      continue;
    }
    if (get32(e) != consumed || get32(e + 4) != got) {
      fprintf(stderr, "FAIL concurrent seq %u got %u\n", get32(e), consumed);
      abort();
    }
    for (uint32_t k = 8; k < got; ++k)
      if (e[k] != uint8_t(consumed ^ k)) abort();
    cq.dequeueStream();
    ++consumed;
  }
  prod.join();
  CHECK(consumed == 200000);
}

// W42B-2: IOCFPlugInTypes contract (values verified against 16G102
// IOHIDLib.plugin/Info.plist) and the bounded user-client log budget.
static void testPlugInTypes() {
  CHECK(strcmp(kCFPlugInTypesKey, "IOCFPlugInTypes") == 0);
  CHECK(strcmp(kServicePlugInTypeUUID, "0516B563-B15B-11DA-96EB-0014519758EF") == 0);
  CHECK(strcmp(kIOHIDLibPluginPath, "IOHIDFamily.kext/PlugIns/IOHIDLib.plugin") == 0);
  CHECK(strcmp(kHIDServiceSupportKey, "HIDServiceSupport") == 0);
  CHECK(strlen(kServicePlugInTypeUUID) == 36);
  LogBudget b = {0};
  unsigned allowed = 0;
  for (int i = 0; i < 1000; ++i) allowed += b.allow(kUserClientLogLimit) ? 1u : 0u;
  CHECK(allowed == kUserClientLogLimit && kUserClientLogLimit == 16);
  CHECK(!b.allow(kUserClientLogLimit));
}

// Source contract: start() publishes the plug-in types; newUserClient logs
// on entry before any early return and logs ok/fail; user client calls go
// through the bounded logger.
#ifndef HIDSHIM_SRC
#define HIDSHIM_SRC "drivers/HidShim4903/HidShimEventService.cpp"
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
  CHECK(!src.empty());
  const size_t start = src.find("bool HidShimEventService::start(");
  const size_t pub = src.find("publishPlugInTypes();", start);
  const size_t reg = src.find("registerService();", start);
  CHECK(start != std::string::npos && pub != std::string::npos && pub < reg);
  CHECK(src.find("types->setObject(hidwire12::kServicePlugInTypeUUID, path)") != std::string::npos);
  CHECK(src.find("setProperty(hidwire12::kCFPlugInTypesKey, types)") != std::string::npos);
  const size_t nuc = src.find("IOUserClient **handler) {\n  IOLog(\"Y35A-HID: newUserClient enter type=0x%x pid=%d\\n\"");
  CHECK(nuc != std::string::npos);
  const size_t ret = src.find("return", nuc);
  CHECK(src.find("newUserClient ok type=0x%x client=%p", nuc) < src.find("return kIOReturnSuccess", nuc));
  CHECK(src.find("newUserClient fail type=0x%x ret=0x%x", nuc) != std::string::npos);
  CHECK(ret > nuc);
  for (const char *m : {"uc externalMethod sel=", "uc clientMemory type=", "uc notifyPort type="})
    CHECK(src.find(std::string("HIDSHIM_UC_LOG(\"Y35A-HID: ") + m) != std::string::npos);
}

int main() {
  testOffsets();
  testLiftoff();
  testQueueWrap();
  testOverflow();
  testConcurrent();
  testPlugInTypes();
  testServiceSourceContract();
  printf("hid_wire12_host: %u checks passed\n", g_checks);
  return 0;
}
