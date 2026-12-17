// SPDX-License-Identifier: BSD-2-Clause-Patent
// Host test for IOSurfaceCore.h (C++11/14/17, ASan+UBSan).
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <vector>

#include "../IOSurfaceCore.h"

using namespace iosurfacecore;

static int gFail = 0, gPass = 0;
#define CHECK(c)                                                         \
  do {                                                                   \
    if (c) ++gPass;                                                      \
    else { ++gFail; std::fprintf(stderr, "FAIL %s:%d %s\n", __FILE__, __LINE__, #c); } \
  } while (0)

static CreateParams P(uint32_t w, uint32_t h, uint32_t bpe = 4) {
  CreateParams p = {w, h, bpe, 0, 0x42475241u /*BGRA*/, 0, 0};
  return p;
}

static void testOffsets() {
  CHECK(kLockResultBytes == 0xdd0);
  CHECK(kHdrBytes + kMaxPlanes * kPlaneBytes == 0xdd0);
  CHECK(kClientLockResultOff + kLockResultBytes == 0xe28);
  CHECK(usedLockResultBytes(0) == 0xbc && usedLockResultBytes(32) == 0xdd0);
  CHECK(0xdd0 - (32 - 0 - 1) * 0x6c == usedLockResultBytes(0));  // 3536-3348
  CHECK(off::surfaceID == 0x18 && off::width == 0x20 && off::height == 0x24);
  CHECK(off::bytesPerRow == 0x28 && off::pixelFormat == 0x30 && off::bytesPerElement == 0x40);
  CHECK(off::plane0 + (kMaxPlanes - 1) * kPlaneBytes + kPlaneBytes == kLockResultBytes);
}

static void testHandshake() {
  uint8_t out[kHandshakeBytes];
  std::memset(out, 0xaa, sizeof out);
  CHECK(handshake(out, sizeof out) == Ok);
  CHECK(get16(out + kHandshakeVersionOff) == 1);
  for (uint32_t i = 0; i < kHandshakeVersionOff; ++i) CHECK(out[i] == 0);
  CHECK(handshake(out, kHandshakeBytes - 1) == ErrShape);
  CHECK(handshake(nullptr, 64) == ErrShape);
  CHECK(checkShape(kSelHandshake, 0, 0, kHandshakeBytes, 0) == Ok);
  CHECK(checkShape(kSelHandshake, 1, 0, kHandshakeBytes, 0) == ErrShape);
  CHECK(checkShape(kSelHandshake, 0, 0, kHandshakeBytes - 1, 0) == ErrShape);
  CHECK(checkShape(0x7, 0, 0, 0, 0) == ErrSelector);
  CHECK(checkShape(kSelLock, 0, kLockReqBytes, kLockResultBytes - 1, 0) == ErrShape);
  CHECK(checkShape(kSelLock, 0, kLockReqBytes + 1, kLockResultBytes, 0) == ErrShape);
  CHECK(checkShape(kSelUnlock, 0, kLockReqBytes, kSeedBytes, 0) == Ok);
  CHECK(checkShape(kSelCreateMachPort, 1, 0, 0, 0) == ErrShape);
  CHECK(checkShape(kSelCreateMachPort, 1, 0, 0, 1) == Ok);
  CHECK(checkShape(kSelCreate, 0, 0, kLockResultBytes, 0) == ErrShape);
  CHECK(checkShape(kSelCreate, 0, kMaxCreatePropsBytes + 1, kLockResultBytes, 0) == ErrShape);
}

static void testW34Selectors() {
  // sel 5: SetYCbCrMatrix, 2 scalars in, nothing else.
  CHECK(kSelSetYCbCrMatrix == 5);
  CHECK(checkShape(kSelSetYCbCrMatrix, 2, 0, 0, 0) == Ok);
  CHECK(checkShape(kSelSetYCbCrMatrix, 1, 0, 0, 0) == ErrShape);
  CHECK(checkShape(kSelSetYCbCrMatrix, 3, 0, 0, 0) == ErrShape);
  CHECK(checkShape(kSelSetYCbCrMatrix, 2, 1, 0, 0) == ErrShape);
  // sel 0x16: IsTiled, 1 scalar in, 1 scalar out.
  CHECK(kSelIsTiled == 0x16);
  CHECK(checkShape(kSelIsTiled, 1, 0, 0, 1) == Ok);
  CHECK(checkShape(kSelIsTiled, 1, 0, 0, 0) == ErrShape);
  CHECK(checkShape(kSelIsTiled, 0, 0, 0, 1) == ErrShape);
  CHECK(checkShape(kSelIsTiled, 1, 4, 0, 1) == ErrShape);
  // sel 0x1a: SetBulkAttachments, exactly 0x80 struct bytes.
  CHECK(kSelSetBulkAttachments == 0x1a && kBulkAttachBytes == 0x80);
  CHECK(checkShape(kSelSetBulkAttachments, 0, kBulkAttachBytes, 0, 0) == Ok);
  CHECK(checkShape(kSelSetBulkAttachments, 0, kBulkAttachBytes - 1, 0, 0) == ErrShape);
  CHECK(checkShape(kSelSetBulkAttachments, 0, kBulkAttachBytes + 1, 0, 0) == ErrShape);
  CHECK(checkShape(kSelSetBulkAttachments, 1, kBulkAttachBytes, 0, 0) == ErrShape);
  // Unknown selectors stay ErrSelector.
  CHECK(checkShape(0x7, 0, 0, 0, 0) == ErrSelector);
  CHECK(checkShape(0x17, 0, 0, 0, 0) == ErrSelector);
}

static void testSplitSetValue() {
  uint8_t buf[kValueHdrBytes + 4] = {};
  put32(buf, 0x1234);
  uint32_t id = 0, bl = 0;
  const uint8_t *body = nullptr;
  CHECK(splitSetValue(buf, sizeof buf, &id, &body, &bl) == Ok);
  CHECK(id == 0x1234 && body == buf + kValueHdrBytes && bl == 4);
  CHECK(splitSetValue(buf, kValueHdrBytes, &id, &body, &bl) == ErrShape);
  CHECK(splitSetValue(buf, kValueHdrBytes + kMaxValuePayloadBytes + 1, &id, &body, &bl) == ErrShape);
  CHECK(splitSetValue(nullptr, sizeof buf, &id, &body, &bl) == ErrArg);
  CHECK(splitSetValue(buf, sizeof buf, nullptr, &body, &bl) == ErrArg);
}

struct Backed {
  Table t;
  std::vector<std::vector<uint8_t>> mem;
  uint32_t make(const CreateParams &p, Err *err = nullptr) {
    uint32_t id = 0;
    Err e = t.create(p, &id);
    if (err) *err = e;
    if (e != Ok) return 0;
    const Surface *s = t.find(id);
    mem.emplace_back(size_t(s->mapBytes), 0);
    CHECK(t.attachBacking(id, mem.back().data(), mem.back().size()) == Ok);
    return id;
  }
};

static void testCreateLookupRelease() {
  Backed *b = new Backed;
  const uint32_t id = b->make(P(640, 480));
  CHECK(id != 0);
  const Surface *s = b->t.find(id);
  CHECK(s && s->bytesPerRow == 2560 && s->allocSize == 2560u * 480u);
  CHECK(s->infoOffset % kPage == 0 && s->mapBytes == s->infoOffset + kPage);
  CHECK(b->t.retain(id) == Ok);
  bool freed = true;
  CHECK(b->t.release(id, &freed) == Ok && !freed);
  CHECK(b->t.release(id, &freed) == Ok && freed);
  CHECK(b->t.find(id) == nullptr);
  CHECK(b->t.release(id, &freed) == ErrUnknown);
  CHECK(b->t.bytesInUse() == 0 && b->t.live() == 0);
  const uint32_t id2 = b->make(P(16, 16));
  CHECK(id2 != id);  // ids not immediately reused
  CHECK(b->t.attachBacking(id2, b->mem.back().data(), 10) == ErrBounds);
  delete b;
}

static void testLockMarshal() {
  Backed *b = new Backed;
  CreateParams p = P(100, 50, 2);
  p.cacheMode = 3;
  const uint32_t id = b->make(p);
  uint8_t out[kLockResultBytes];
  const uint64_t base = 0x100000000ull;
  CHECK(b->t.marshal(id, base, out, kLockResultBytes - 1) == ErrShape);
  CHECK(b->t.marshal(id, base + 1, out, sizeof out) == ErrArg);
  CHECK(b->t.marshal(id, 0, out, sizeof out) == ErrArg);
  CHECK(b->t.marshal(999, base, out, sizeof out) == ErrUnknown);
  CHECK(b->t.lock(id, 0) == Ok);
  CHECK(b->t.marshal(id, base, out, sizeof out) == Ok);
  const Surface *s = b->t.find(id);
  CHECK(get64(out + off::baseAddress) == base);
  CHECK(get64(out + off::infoBlock) == base + s->infoOffset);
  CHECK(get64(out + off::timestamps) == base + s->infoOffset + info::timestamps);
  CHECK(get32(out + off::surfaceID) == id);
  CHECK(get32(out + off::width) == 100 && get32(out + off::height) == 50);
  CHECK(get32(out + off::bytesPerRow) == 208);  // 200 -> 16-aligned
  CHECK(get32(out + off::allocSize) == s->allocSize);
  CHECK(get32(out + off::pixelFormat) == 0x42475241u);
  CHECK(get16(out + off::bytesPerElement) == 2);
  CHECK(out[off::elementWidth] == 1 && out[off::elementHeight] == 1);
  CHECK(get32(out + off::cacheMode) == 3 && get32(out + off::planeCount) == 0);
  bool zeroTail = true;
  CHECK(get32(out + off::plane0 + off::plane::width) == 100);
  CHECK(get32(out + off::plane0 + off::plane::bytesPerRow) == 208);
  for (uint32_t i = off::plane0 + kPlaneBytes; i < kLockResultBytes; ++i) zeroTail = zeroTail && out[i] == 0;
  CHECK(zeroTail);
  uint32_t seed = 0;
  CHECK(b->t.unlock(id, 0, &seed) == Ok && seed == 1);
  CHECK(b->t.unlock(id, 0, &seed) == ErrState);
  CHECK(b->t.lock(id, kLockReadOnly) == Ok);
  CHECK(b->t.unlock(id, kLockReadOnly, &seed) == Ok && seed == 1);
  const uint8_t *infoBlk = b->mem.back().data() + s->infoOffset;
  CHECK(get32(infoBlk + info::seed) == 1);
  CHECK(b->t.incUse(id) == Ok && get32(infoBlk + info::useCount) == 1);
  CHECK(b->t.decUse(id) == Ok && b->t.decUse(id) == ErrState);
  delete b;
}

static void testMachPort() {
  Backed *b = new Backed;
  const uint32_t id = b->make(P(8, 8));
  uint32_t tok = 0, out = 0;
  CHECK(b->t.idFromPort(id ^ kMachPortSalt, &out) == ErrUnknown);  // not issued yet
  CHECK(b->t.createPort(id, &tok) == Ok && tok != 0 && tok != id);
  uint32_t tok2 = 0;
  CHECK(b->t.createPort(id, &tok2) == Ok && tok2 == tok);
  CHECK(b->t.idFromPort(tok, &out) == Ok && out == id);
  CHECK(b->t.idFromPort(0, &out) == ErrArg);
  CHECK(b->t.idFromPort(tok + 1, &out) == ErrUnknown);
  CHECK(b->t.createPort(12345, &tok) == ErrUnknown);
  bool f = false;
  CHECK(b->t.release(id, &f) == Ok && f);
  CHECK(b->t.idFromPort(tok2, &out) == ErrUnknown);
  delete b;
}

static void testBounds() {
  Backed *b = new Backed;
  Err e = Ok;
  CHECK(b->make(P(0, 10), &e) == 0 && e == ErrArg);
  CHECK(b->make(P(10, 0), &e) == 0 && e == ErrArg);
  CHECK(b->make(P(10, 10, 0), &e) == 0 && e == ErrArg);
  CHECK(b->make(P(kMaxDim + 1, 10), &e) == 0 && e == ErrBounds);
  CHECK(b->make(P(10, 10, 17), &e) == 0 && e == ErrBounds);
  CHECK(b->make(P(0xffffffffu, 0xffffffffu), &e) == 0 && e == ErrBounds);
  CreateParams p = P(100, 10);
  p.bytesPerRow = 399;  // < width*bpe
  CHECK(b->make(p, &e) == 0 && e == ErrBounds);
  p = P(100, 10);
  p.allocSize = 100;  // < need
  CHECK(b->make(p, &e) == 0 && e == ErrBounds);
  CHECK(b->make(P(8192, 8192, 4), &e) == 0 && e == ErrBounds);  // 256MiB > alloc cap
  // copyRect bounds
  const uint32_t id = b->make(P(4, 4));
  uint8_t *px = b->mem.back().data();
  for (uint32_t i = 0; i < 64; ++i) px[i] = uint8_t(i);
  uint8_t dst[64] = {};
  CHECK(b->t.copyRect(id, 1, 1, 2, 2, dst, 8, sizeof dst) == Ok);
  CHECK(dst[0] == 16 + 4 && dst[8] == 32 + 4);
  CHECK(b->t.copyRect(id, 3, 0, 2, 1, dst, 8, sizeof dst) == ErrBounds);
  CHECK(b->t.copyRect(id, 0, 0xffffffffu, 1, 2, dst, 8, sizeof dst) == ErrBounds);
  CHECK(b->t.copyRect(id, 0, 0, 4, 4, dst, 16, 47) == ErrBounds);
  CHECK(b->t.copyRect(id, 0, 0, 4, 4, dst, 15, sizeof dst) == ErrBounds);
  CHECK(b->t.copyRect(id, 0, 0, 0, 1, dst, 16, sizeof dst) == ErrArg);
  delete b;
}

static void testExhaustion() {
  Backed *b = new Backed;
  std::vector<uint32_t> ids;
  for (uint32_t i = 0; i < kMaxSurfaces; ++i) {
    const uint32_t id = b->make(P(16, 16));
    CHECK(id != 0);
    ids.push_back(id);
  }
  Err e = Ok;
  CHECK(b->make(P(16, 16), &e) == 0 && e == ErrFull);
  CHECK(b->t.live() == kMaxSurfaces);
  bool f = false;
  CHECK(b->t.release(ids[5], &f) == Ok && f);
  CHECK(b->make(P(16, 16)) != 0);
  b->t.reset();
  // byte budget exhaustion
  uint32_t n = 0;
  for (;;) {
    uint32_t id = 0;
    e = b->t.create(P(4096, 4096, 4), &id);  // 64MiB
    if (e != Ok) break;
    ++n;
  }
  CHECK(e == ErrFull && n == 2 && b->t.bytesInUse() <= kMaxTotalBytes);
  delete b;
}

// Kernel-owned surface (qcom_iosurface_create_kernel path): created + marked
// by the kernel; userspace lookup by id works without a port token; userspace
// client close (release of every client ref) and stray releases never free it.
static void testKernelOwned() {
  Backed *b = new Backed;
  const uint32_t id = b->make(P(720, 1280));
  CHECK(id != 0);
  CHECK(!b->t.isKernelOwned(id));
  CHECK(b->t.markKernelOwned(id) == Ok);
  CHECK(b->t.isKernelOwned(id));
  CHECK(b->t.markKernelOwned(0x7fff) == ErrUnknown);
  const Surface *s = b->t.find(id);
  CHECK(s && s->refs == 1 && s->port == 0);
  // userspace lookup by id (kSelLookup): retain + marshal, no createPort token
  CHECK(b->t.retain(id) == Ok);
  CHECK(b->t.retain(id) == Ok);
  std::vector<uint8_t> out(kLockResultBytes, 0);
  CHECK(b->t.marshal(id, 0x100000000ull, out.data(), out.size()) == Ok);
  CHECK(get32(out.data() + off::surfaceID) == id);
  CHECK(get32(out.data() + off::width) == 720 && get32(out.data() + off::height) == 1280);
  // client close: drop every userspace ref
  bool freed = true;
  CHECK(b->t.release(id, &freed) == Ok && !freed);
  CHECK(b->t.release(id, &freed) == Ok && !freed);
  // further userspace release cannot steal the kernel ref
  CHECK(b->t.release(id, &freed) == ErrState && !freed);
  CHECK(b->t.find(id) != nullptr && b->t.find(id)->refs == 1);
  // a second client can still look it up after the first closed
  CHECK(b->t.retain(id) == Ok);
  CHECK(b->t.marshal(id, 0x200000000ull, out.data(), out.size()) == Ok);
  CHECK(b->t.release(id, &freed) == Ok && !freed);
  CHECK(b->t.live() == 1);
  // ordinary surfaces still free normally alongside it
  const uint32_t u = b->make(P(16, 16));
  CHECK(b->t.release(u, &freed) == Ok && freed);
  CHECK(b->t.live() == 1 && b->t.isKernelOwned(id));
  b->t.reset();
  CHECK(b->t.live() == 0 && !b->t.isKernelOwned(id));
  delete b;
}

// sel 0x21 (LookupFromMachPort) resolution semantics locked by the dispatch
// path in NativeIOSurfaceRoot.cpp: strict idFromPort first, raw-id fallback
// only when a live kernel-owned surface carries exactly that id.
static void testLookupFromMachPortResolution() {
  Backed *b = new Backed;
  const uint32_t ko = b->make(P(320, 480));
  const uint32_t ordinary = b->make(P(16, 16));
  uint32_t idOut = 0;
  // Kernel-owned surface: raw id (id=2 shape used by backboardd) resolves even
  // though no CreateMachPort token was ever issued.
  CHECK(b->t.markKernelOwned(ko) == Ok);
  CHECK(b->t.idFromPort(ko, &idOut) == ErrUnknown);  // token not issued
  CHECK(b->t.isKernelOwned(ko));
  // Ordinary surface: raw id must NOT resolve via the kernel-owned fallback.
  CHECK(!b->t.isKernelOwned(ordinary));
  CHECK(b->t.idFromPort(ordinary, &idOut) == ErrUnknown);
  // A valid issued token still resolves strictly (idFromPort unchanged).
  uint32_t tok = 0;
  CHECK(b->t.createPort(ko, &tok) == Ok);
  CHECK(b->t.idFromPort(tok, &idOut) == Ok && idOut == ko);
  // Token of an ordinary surface also resolves strictly.
  uint32_t tokOrd = 0;
  CHECK(b->t.createPort(ordinary, &tokOrd) == Ok);
  CHECK(b->t.idFromPort(tokOrd, &idOut) == Ok && idOut == ordinary);
  // Garbage values never fall back.
  CHECK(b->t.idFromPort(0xdeadbeefu, &idOut) == ErrUnknown);
  CHECK(!b->t.isKernelOwned(0xdeadbeefu));
  // isKernelOwned is false for unknown ids and after the surface is freed.
  CHECK(!b->t.isKernelOwned(0x7fff));
  bool f = false;
  CHECK(b->t.release(ko, &f) == ErrState && !f);  // kernel ref keeps it alive
  CHECK(b->t.isKernelOwned(ko));
  b->t.release(ordinary, &f);
  CHECK(f && !b->t.isKernelOwned(ordinary));
  b->t.reset();
  CHECK(!b->t.isKernelOwned(ko));
  delete b;
}

// W36B-3: seed bumps only on a read-write unlock; a read-only lock/unlock pair
// leaves it untouched. This is the "was userspace writing?" signal the new
// Y35A-IOSURF lock/unlock/resolve lines expose on device.
static void test_seed_bumps_on_rw_unlock_only() {
  Backed *b = new Backed;
  const uint32_t id = b->make(P(32, 32));
  CHECK(id != 0);
  const Surface *s = b->t.find(id);
  CHECK(s && s->seed == 0 && s->locks == 0);
  uint32_t seed = 99;
  // read-write lock/unlock: seed 0 -> 1 -> 2
  CHECK(b->t.lock(id, 0) == Ok && s->locks == 1 && s->seed == 0);
  CHECK(b->t.unlock(id, 0, &seed) == Ok && seed == 1 && s->seed == 1 && s->locks == 0);
  CHECK(b->t.lock(id, 0) == Ok);
  CHECK(b->t.unlock(id, 0, &seed) == Ok && seed == 2 && s->seed == 2);
  // read-only lock/unlock: seed stays 2, locks balance back to 0
  CHECK(b->t.lock(id, kLockReadOnly) == Ok && s->locks == 1 && s->seed == 2);
  CHECK(b->t.unlock(id, kLockReadOnly, &seed) == Ok && seed == 2 && s->seed == 2 && s->locks == 0);
  // nested: two locks, only the rw unlock bumps
  CHECK(b->t.lock(id, kLockReadOnly) == Ok && b->t.lock(id, 0) == Ok && s->locks == 2);
  CHECK(b->t.unlock(id, kLockReadOnly, &seed) == Ok && seed == 2 && s->locks == 1);
  CHECK(b->t.unlock(id, 0, &seed) == Ok && seed == 3 && s->locks == 0);
  // unlock without a lock is rejected and must not bump the seed
  CHECK(b->t.unlock(id, 0, &seed) == ErrState && s->seed == 3);
  // seed is mirrored into the shared info block the framework dereferences
  const uint8_t *infoBlk = b->mem.back().data() + s->infoOffset;
  CHECK(get32(infoBlk + info::seed) == 3);
  delete b;
}

// W36B-3: mirrors the predicate in NativeIOSurfaceRoot.cpp resolveForDisplay:
// a surface resolves for the display only when it has backing, pixelFormat is
// 'BGRA' and bytesPerElement == 4. Anything else must be rejected.
static bool resolvableForDisplay(const Table &t, uint32_t id) {
  const Surface *s = t.find(id);
  return s && s->kva && s->pixelFormat == 0x42475241u && s->bytesPerElement == 4;
}

static void test_resolve_rejects_non_bgra() {
  Backed *b = new Backed;
  const uint32_t ok = b->make(P(64, 64));  // BGRA, 4 bytes per element
  CHECK(ok != 0 && resolvableForDisplay(b->t, ok));
  CreateParams rgb = P(64, 64);
  rgb.pixelFormat = 0x52474241u;  // 'RGBA' is not BGRA
  const uint32_t bad = b->make(rgb);
  CHECK(bad != 0 && !resolvableForDisplay(b->t, bad));
  CreateParams y8 = P(64, 64, 1);  // 8-bit element, BGRA tag
  const uint32_t bad2 = b->make(y8);
  CHECK(bad2 != 0 && !resolvableForDisplay(b->t, bad2));
  CreateParams zero = P(64, 64);
  zero.pixelFormat = 0;
  const uint32_t bad3 = b->make(zero);
  CHECK(bad3 != 0 && !resolvableForDisplay(b->t, bad3));
  CHECK(!resolvableForDisplay(b->t, 0x7fff));  // unknown id
  // a surface with no backing attached never resolves
  uint32_t nb = 0;
  CHECK(b->t.create(P(16, 16), &nb) == Ok);
  CHECK(!resolvableForDisplay(b->t, nb));
  delete b;
}

int main() {
  testOffsets();
  testKernelOwned();
  testLookupFromMachPortResolution();
  testHandshake();
  testW34Selectors();
  testSplitSetValue();
  testCreateLookupRelease();
  testLockMarshal();
  testMachPort();
  testBounds();
  testExhaustion();
  test_seed_bumps_on_rw_unlock_only();
  test_resolve_rejects_non_bgra();
  std::printf("iosurface_host: %d passed, %d failed\n", gPass, gFail);
  return gFail ? 1 : 0;
}
