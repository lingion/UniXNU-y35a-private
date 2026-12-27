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
  CreateParams p = {};
  p.width = w;
  p.height = h;
  p.bytesPerElement = bpe;
  p.pixelFormat = 0x42475241u;  // 'BGRA'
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
  CHECK(info::registryID == 0x00 && info::seed == 0x0c && info::useCount == 0x14);
  CHECK(info::valuesSeed == 0x18 && info::yCbCrMatrix == 0x1c);
  CHECK(info::valuesSerializedSize == 0x20 && info::bulkAttachments == 0x30);
  CHECK(info::bulkAttachmentsBytes == 0x64 && info::compressedTileUsed == 0x94);
  CHECK(info::timestamps == 0x200 && info::bytes <= kPage);
}

static void testHandshake() {
  uint8_t out[kHandshakeBytes];
  std::memset(out, 0xaa, sizeof out);
  CHECK(handshake(out, sizeof out) == Ok);
  CHECK(get32(out + kHandshakeAddrAlignMaskOff) == kHandshakeAlignMask);
  CHECK(get32(out + kHandshakeRowAlignMaskOff) == kHandshakeAlignMask);
  CHECK(get32(out + kHandshakeMaxBytesPerRowOff) == kMaxBytesPerRow);
  CHECK(get32(out + kHandshakeMaxWidthOff) == kMaxDim);
  CHECK(get32(out + kHandshakeMaxHeightOff) == kMaxDim);
  CHECK(out[0x14] == 0 && out[0x15] == 0);
  CHECK(get16(out + kHandshakeVersionOff) == 1);
  {
    const uint32_t mask = get32(out + kHandshakeRowAlignMaskOff);
    const uint32_t addrmask = get32(out + kHandshakeAddrAlignMaskOff);
    const uint64_t vals[] = {0u, 1u, 15u, 16u, 17u, 200u, 720u * 4u, 4096u};
    for (uint64_t v : vals) {
      CHECK(((v + mask) & ~uint64_t(mask)) == align16(v));
      CHECK(((v + addrmask) & ~uint64_t(addrmask)) == align16(v));
    }
  }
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
  // CopyAllValues & SetValue descriptor-sized shapes
  CHECK(kMaxValuePayloadBytes == 64u << 10 && kMaxCopyValuesOutBytes == 128u << 10);
  CHECK(checkShape(kSelSetValue, 0, kValueHdrBytes + kMaxValuePayloadBytes, 4, 0) == Ok);
  CHECK(checkShape(kSelSetValue, 0, kValueHdrBytes + kMaxValuePayloadBytes + 1, 4, 0) == ErrShape);
  CHECK(checkShape(kSelCopyAllValues, 0, 9, 0x4000, 0) == Ok);
  CHECK(checkShape(kSelCopyAllValues, 0, kValueHdrBytes - 1, 0x4000, 0) == ErrShape);
  CHECK(checkShape(kSelCopyAllValues, 0, 9, kValueHdrBytes - 1, 0) == ErrShape);
  CHECK(checkShape(kSelRemoveValue, 0, kValueHdrBytes, 4, 0) == Ok);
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

// --- W54 multi-plane ------------------------------------------------------
// Plane record fields are read back at their 16G102 offsets, not just via the
// struct: the framework consumes the marshalled bytes.
static void checkPlaneBytes(const uint8_t *out, uint32_t i, uint32_t w, uint32_t h,
                            uint32_t offset, uint32_t bpr, uint32_t bpe, uint8_t ew, uint8_t eh) {
  const uint8_t *p = out + off::plane0 + i * kPlaneBytes;
  CHECK(get32(p + off::plane::width) == w);
  CHECK(get32(p + off::plane::height) == h);
  CHECK(get32(p + off::plane::offset) == offset);
  CHECK(get32(p + off::plane::bytesPerRow) == bpr);
  CHECK(get32(p + 0x14) == bpr * h);
  CHECK(get16(p + off::plane::bytesPerElement) == bpe);
  CHECK(p[off::plane::elementWidth] == ew);
  CHECK(p[off::plane::elementHeight] == eh);
  CHECK(get32(p + off::plane::componentCount) == 1);
  CHECK(p[off::plane::compressed] == 0);
}

static void testPlaneOffsets() {
  // Locked against 16G102 IOSurface.framework.
  CHECK(off::plane::width == 0x00 && off::plane::height == 0x04);
  CHECK(off::plane::offset == 0x0c && off::plane::bytesPerRow == 0x10);
  CHECK(off::plane::size == 0x14);
  CHECK(off::plane::bytesPerElement == 0x18 && off::plane::elementWidth == 0x1a);
  CHECK(off::plane::elementHeight == 0x1b && off::plane::componentCount == 0x1c);
  CHECK(off::plane::compressed == 0x54);
  CHECK(kMaxStoredPlanes == 4);
  CHECK(kFourcc420f == 0x34323066u && kFourcc420v == 0x34323076u);
}

// Explicit two-plane '420f': top-level bytesPerElement 0 (taken from plane 0),
// derived strides/sizes and plane 1 stacked 16-byte aligned after plane 0.
static void test_explicit_two_plane_420f() {
  Backed *b = new Backed;
  CreateParams p = {};
  p.width = 128;
  p.height = 128;
  p.bytesPerElement = 0;  // must come from plane 0
  p.pixelFormat = kFourcc420f;
  p.planeCount = 2;
  p.planes[0].width = 128;
  p.planes[0].height = 128;  // bpe/bpr/offset/size all 0 = derive
  p.planes[1].width = 64;
  p.planes[1].height = 64;
  p.planes[1].bytesPerElement = 2;
  Err e = Ok;
  const uint32_t id = b->make(p, &e);
  CHECK(e == Ok && id != 0);
  const Surface *s = b->t.find(id);
  CHECK(s && s->planeCount == 2);
  CHECK(s && s->bytesPerElement == 1);           // inherited from plane 0
  CHECK(s && s->bytesPerRow == 128);             // inherited from plane 0
  CHECK(s && s->width == 128 && s->height == 128);
  CHECK(s && s->planes[0].offset == 0 && s->planes[0].size == 128u * 128u);
  CHECK(s && s->planes[0].bytesPerRow == 128 && s->planes[0].bytesPerElement == 1);
  CHECK(s && s->planes[1].offset == 16384 && s->planes[1].size == 128u * 64u);
  CHECK(s && s->planes[1].bytesPerRow == 128 && s->planes[1].bytesPerElement == 2);
  CHECK(s && s->planes[1].elementWidth == 1 && s->planes[1].elementHeight == 1);
  CHECK(s && s->allocSize >= 16384u + 128u * 64u);

  std::vector<uint8_t> out(kLockResultBytes, 0);
  CHECK(b->t.marshal(id, 0x100000000ull, out.data(), out.size()) == Ok);
  CHECK(get32(out.data() + off::planeCount) == 2);
  checkPlaneBytes(out.data(), 0, 128, 128, 0, 128, 1, 1, 1);
  checkPlaneBytes(out.data(), 1, 64, 64, 16384, 128, 2, 1, 1);
  // plane[2..] stay zeroed: the framework trims by planeCount but the buffer
  // is fully written.
  bool zeroTail = true;
  for (uint32_t i = off::plane0 + 2 * kPlaneBytes; i < kLockResultBytes; ++i)
    zeroTail = zeroTail && out[i] == 0;
  CHECK(zeroTail);
  delete b;
}

// Explicit planes with caller-supplied offsets/sizes are preserved verbatim,
// including a top-level stride wider than any plane.
static void test_explicit_plane_offsets_preserved() {
  Backed *b = new Backed;
  CreateParams p = {};
  p.width = 64;
  p.height = 64;
  p.bytesPerElement = 4;
  p.bytesPerRow = 256;  // wider than 64 * 4
  p.pixelFormat = 0x42475241u;
  p.planeCount = 3;
  for (uint32_t i = 0; i < 3; ++i) {
    p.planes[i].width = 64;
    p.planes[i].height = 64;
    p.planes[i].bytesPerElement = 4;
    p.planes[i].bytesPerRow = 256;
    p.planes[i].offset = 0x1000u * (i + 1);
    p.planes[i].size = 256u * 64u;
    p.planes[i].elementWidth = 2;
    p.planes[i].elementHeight = 1;
  }
  Err e = Ok;
  const uint32_t id = b->make(p, &e);
  CHECK(e == Ok && id != 0);
  const Surface *s = b->t.find(id);
  CHECK(s && s->planeCount == 3);
  CHECK(s && s->bytesPerRow == 256 && s->bytesPerElement == 4);
  // max plane end = 0x3000 + 16384 = 28672; alloc is page-rounded from there.
  CHECK(s && s->allocSize >= 28672u);
  for (uint32_t i = 0; i < 3; ++i) {
    CHECK(s && s->planes[i].offset == 0x1000u * (i + 1));
    CHECK(s && s->planes[i].size == 256u * 64u);
  }
  std::vector<uint8_t> out(kLockResultBytes, 0);
  CHECK(b->t.marshal(id, 0x200000000ull, out.data(), out.size()) == Ok);
  CHECK(get32(out.data() + off::planeCount) == 3);
  for (uint32_t i = 0; i < 3; ++i)
    checkPlaneBytes(out.data(), i, 64, 64, 0x1000u * (i + 1), 256, 4, 2, 1);
  delete b;
}

// Fallback bi-planar: a single-plane '420f' whose allocation already covers
// Y + interleaved UV is promoted to two planes by layout().
static void test_fallback_two_plane_420f() {
  Backed *b = new Backed;
  CreateParams p = {};
  p.width = 128;
  p.height = 128;
  p.bytesPerElement = 1;
  p.bytesPerRow = 196;
  p.pixelFormat = kFourcc420f;
  p.allocSize = 25096;
  p.planeCount = 0;
  Err e = Ok;
  const uint32_t id = b->make(p, &e);
  CHECK(e == Ok && id != 0);
  const Surface *s = b->t.find(id);
  CHECK(s && s->planeCount == 2);
  // Top-level geometry is untouched by the fallback.
  CHECK(s && s->width == 128 && s->height == 128);
  CHECK(s && s->bytesPerRow == 196 && s->allocSize == 25096);
  // Y: 128 x 128, bpe 1, stride 128 -> 16384 bytes at 0.
  CHECK(s && s->planes[0].width == 128 && s->planes[0].height == 128);
  CHECK(s && s->planes[0].bytesPerElement == 1 && s->planes[0].bytesPerRow == 128);
  CHECK(s && s->planes[0].offset == 0 && s->planes[0].size == 16384);
  // UV: 64 x 64, bpe 2, stride 128 -> 8192 bytes at 16384.
  CHECK(s && s->planes[1].width == 64 && s->planes[1].height == 64);
  CHECK(s && s->planes[1].bytesPerElement == 2 && s->planes[1].bytesPerRow == 128);
  CHECK(s && s->planes[1].offset == 16384 && s->planes[1].size == 8192);
  // Non-overlapping and inside the caller's allocation.
  CHECK(s && s->planes[0].offset + s->planes[0].size <= s->planes[1].offset);
  CHECK(s && uint64_t(s->planes[1].offset) + s->planes[1].size <= 25096u);

  std::vector<uint8_t> out(kLockResultBytes, 0);
  CHECK(b->t.marshal(id, 0x100000000ull, out.data(), out.size()) == Ok);
  CHECK(get32(out.data() + off::planeCount) == 2);
  checkPlaneBytes(out.data(), 0, 128, 128, 0, 128, 1, 1, 1);
  checkPlaneBytes(out.data(), 1, 64, 64, 16384, 128, 2, 1, 1);
  delete b;
}

// The fallback only fires when the allocation covers both planes; a '420v'
// surface too small for UV stays single-plane, and non-420 formats never fire.
static void test_fallback_guards() {
  Backed *b = new Backed;
  Err e = Ok;
  CreateParams p = {};
  p.width = 128;
  p.height = 128;
  p.bytesPerElement = 1;
  p.bytesPerRow = 196;
  p.pixelFormat = kFourcc420f;
  // Y + UV = 16384 + 8192 = 24576, but the top-level row alone needs
  // 196 * 128 = 25088, so the boundary is allocSize >= 24576 AND >= 25088.
  p.allocSize = 24576;  // short of the top-level need: rejected outright
  CHECK(b->make(p, &e) == 0 && e == ErrBounds);
  p.allocSize = 25088;  // smallest allocation that still fits both planes
  uint32_t id = b->make(p, &e);
  CHECK(e == Ok && b->t.find(id)->planeCount == 2);
  // With a 128-byte row the top-level need equals the Y plane, so the UV
  // boundary is reachable: 24576 promotes, 24575 does not.
  p.bytesPerRow = 128;
  p.allocSize = 24576;
  id = b->make(p, &e);
  CHECK(e == Ok && b->t.find(id)->planeCount == 2);
  p.allocSize = 24575;  // one byte short: no promotion, still a valid surface
  id = b->make(p, &e);
  CHECK(e == Ok && b->t.find(id)->planeCount == 0);
  // '420v' with allocSize 0 derives only roundPage(128 * 128) = 16384, which
  // does not cover UV, so it stays single-plane; giving it room promotes it.
  p.allocSize = 0;
  p.pixelFormat = kFourcc420v;
  p.bytesPerRow = 0;  // 128 -> 128
  id = b->make(p, &e);
  CHECK(e == Ok && b->t.find(id)->planeCount == 0);
  CHECK(b->t.find(id)->allocSize == 16384);
  p.allocSize = 24576;
  id = b->make(p, &e);
  CHECK(e == Ok && b->t.find(id)->planeCount == 2);
  // 'BGRA' keeps the plain single-plane path.
  id = b->make(P(128, 128), &e);
  CHECK(e == Ok && b->t.find(id)->planeCount == 0);
  // A top-level row too narrow for the derived Y plane is still rejected.
  p = P(128, 128, 1);
  p.bytesPerRow = 64;  // < 128
  CHECK(b->make(p, &e) == 0 && e == ErrBounds);
  delete b;
}

static void test_420_probe_and_uv80() {
  CreateParams p = P(256, 256, 1);
  p.pixelFormat = kFourcc420f;
  p.planeCount = 2;
  p.planes[0].width = p.planes[0].height = 256;
  p.planes[1].width = p.planes[1].height = 128;
  p.planes[1].bytesPerElement = 2;
  p.planes[1].bytesPerRow = 272;
  p.planes[1].offset = 65552;
  p.planes[1].size = 272 * 128 + 7;
  Backed *b = new Backed;
  Err e = Ok;
  const uint32_t id = b->make(p, &e);
  Surface *s = b->t.find(id);
  CHECK(e == Ok && s && s->kva);
  if (!s || !s->kva) { delete b; return; }
  const PlaneParams &uv = s->planes[1];
  std::vector<uint8_t> out(kLockResultBytes);
  CHECK(b->t.marshal(id, 0x100000000ull, out.data(), out.size()) == Ok);
  CHECK(get32(out.data() + off::plane0 + kPlaneBytes + 0x14) == 272 * 128 + 7);

  zeroBytes(s->kva, s->allocSize);
  CHECK(!init420UV(*s, s->kva, false, false));
  CHECK(!init420UV(*s, s->kva, true, true));
  Surface bad = *s;
  bad.pixelFormat = kFourcc420v;
  CHECK(!init420UV(bad, s->kva, true, false));
  bad = *s;
  bad.planes[1].offset = 65535;
  CHECK(!init420UV(bad, s->kva, true, false));
  bad.planes[1].offset = 0xfffffff0u;
  CHECK(!init420UV(bad, s->kva, true, false));
  bad = *s;
  bad.planes[1].bytesPerElement = 1;
  CHECK(!init420UV(bad, s->kva, true, false));
  bad = *s;
  bad.planes[1].bytesPerRow = 255;
  CHECK(!init420UV(bad, s->kva, true, false));
  bad = *s;
  bad.planes[1].size = 272 * 128 - 1;
  CHECK(!init420UV(bad, s->kva, true, false));
  bad = *s;
  bad.allocSize = uv.offset + uv.size - 1;
  CHECK(!init420UV(bad, s->kva, true, false));
  CHECK(sample420Plane(bad, 1).bytes == 0);
  bad = *s;
  bad.planeCount = 1;
  CHECK(!init420UV(bad, s->kva, true, false));
  CHECK(sample420Plane(bad, 1).bytes == 0);
  CHECK(sample420Plane(*s, 1).nonzero == 0);
  CHECK(init420UV(*s, s->kva, true, false));
  bool exact = true;
  for (uint32_t i = 0; i < s->allocSize; ++i) {
    const bool active = i >= uv.offset && i < uv.offset + 272 * 128 && (i - uv.offset) % 272 < 256;
    if (s->kva[i] != (active ? 0x80 : 0)) exact = false;
  }
  CHECK(exact);
  const PlaneSample420 chroma = sample420Plane(*s, 1);
  CHECK(chroma.bytes == 4096 && chroma.nonzero == 3856);
  CHECK(chroma.spots == 16 && chroma.spotNonzero == 16 && chroma.head == 0x80808080u);
  put32(s->kva, 0x04030201);
  s->kva[4096] = 1;
  const PlaneSample420 y = sample420Plane(*s, 0);
  CHECK(y.bytes == 4096 && y.nonzero == 4 && y.head == 0x01020304u);
  CHECK(y.spots == 16 && y.spotNonzero == 1);
  delete b;
}

// Every rejection the planar path must fail closed on.
static void test_plane_bounds() {
  Backed *b = new Backed;
  Err e = Ok;
  CreateParams p = {};
  p.width = 128;
  p.height = 128;
  p.bytesPerElement = 1;
  p.pixelFormat = kFourcc420f;
  p.planeCount = kMaxStoredPlanes + 1;  // 5 > 4
  CHECK(b->make(p, &e) == 0 && e == ErrBounds);
  CHECK(kMaxStoredPlanes + 1 == 5);

  // Zero plane geometry is an argument error, not a bounds error.
  p.planeCount = 1;
  p.planes[0].width = 0;
  p.planes[0].height = 16;
  CHECK(b->make(p, &e) == 0 && e == ErrArg);
  p.planes[0].width = 16;
  p.planes[0].height = 0;
  CHECK(b->make(p, &e) == 0 && e == ErrArg);

  // Plane dimensions beyond kMaxDim.
  p.planes[0].height = 16;
  p.planes[0].width = kMaxDim + 1;
  CHECK(b->make(p, &e) == 0 && e == ErrBounds);
  p.planes[0].width = 16;
  p.planes[0].height = kMaxDim + 1;
  CHECK(b->make(p, &e) == 0 && e == ErrBounds);

  // bytesPerElement over the cap (0 derives to 1, so the cap is only hit by
  // an explicit value).
  p.planes[0].width = 16;
  p.planes[0].height = 16;
  p.planes[0].bytesPerElement = kMaxBytesPerElement + 1;
  CHECK(b->make(p, &e) == 0 && e == ErrBounds);
  p.planes[0].bytesPerElement = 0;

  // Explicit stride narrower than width * bpe.
  p.planes[0].bytesPerRow = 15;  // < 16 * 1
  CHECK(b->make(p, &e) == 0 && e == ErrBounds);
  // Explicit stride beyond kMaxBytesPerRow.
  p.planes[0].bytesPerRow = kMaxBytesPerRow + 1;
  CHECK(b->make(p, &e) == 0 && e == ErrBounds);
  p.planes[0].bytesPerRow = 0;

  // Explicit size smaller than bpr * height.
  p.planes[0].size = 16u * 16u - 1;
  CHECK(b->make(p, &e) == 0 && e == ErrBounds);
  p.planes[0].size = 0;

  // Integer overflow: the product is formed in 64 bits, so a value that
  // wraps in 32 bits is caught as "over the allocation cap".
  p.planes[0].width = kMaxDim;        // 8192
  p.planes[0].height = kMaxDim;       // 8192
  p.planes[0].bytesPerElement = 16;   // 8192*16 = 131072 <= kMaxBytesPerRow
  p.planes[0].bytesPerRow = 0;        // derived 131072
  CHECK(b->make(p, &e) == 0 && e == ErrBounds);  // 131072*8192 = 1 GiB > 64 MiB
  p.planes[0].bytesPerElement = 1;
  p.planes[0].bytesPerRow = kMaxBytesPerRow;
  CHECK(b->make(p, &e) == 0 && e == ErrBounds);  // 262144*8192 = 2 GiB > cap

  // offset + size beyond the allocation cap.
  p = {};
  p.width = 16;
  p.height = 16;
  p.bytesPerElement = 1;
  p.pixelFormat = kFourcc420f;
  p.planeCount = 1;
  p.planes[0].width = 16;
  p.planes[0].height = 16;
  p.planes[0].offset = uint32_t(kMaxAllocBytes);  // exactly at the cap
  CHECK(b->make(p, &e) == 0 && e == ErrBounds);
  // end == kMaxAllocBytes: the cap itself is allowed (the size must still
  // cover bpr * height, so the offset does the work).
  p.planes[0].offset = uint32_t(kMaxAllocBytes) - 256u;
  p.planes[0].size = 256;
  const uint32_t atCap = b->make(p, &e);
  CHECK(e == Ok && atCap != 0);
  CHECK(b->t.find(atCap)->planes[0].offset == uint32_t(kMaxAllocBytes) - 256u);
  bool freed = false;
  CHECK(b->t.release(atCap, &freed) == Ok && freed);

  // allocSize smaller than the highest plane end.
  p = {};
  p.width = 16;
  p.height = 16;
  p.bytesPerElement = 1;
  p.pixelFormat = kFourcc420f;
  p.planeCount = 2;
  p.planes[0].width = 16;
  p.planes[0].height = 16;   // 256 bytes at 0
  p.planes[1].width = 8;
  p.planes[1].height = 8;
  p.planes[1].bytesPerElement = 2;
  p.planes[1].offset = 0x1000;  // explicit
  p.planes[1].size = 128;
  p.allocSize = 0x1000 + 127;  // < max_plane_end
  CHECK(b->make(p, &e) == 0 && e == ErrBounds);
  p.allocSize = 0x1000 + 128;  // exactly max_plane_end
  const uint32_t okId = b->make(p, &e);
  CHECK(e == Ok && okId != 0 && b->t.find(okId)->planeCount == 2);

  // allocSize above the cap.
  p.allocSize = uint32_t(kMaxAllocBytes + 1);
  CHECK(b->make(p, &e) == 0 && e == ErrBounds);
  delete b;
}

// Non-planar surfaces keep the exact Phase-1 shape (plane[0] mirror, count 0).
static void test_non_planar_unchanged() {
  Backed *b = new Backed;
  Err e = Ok;
  const uint32_t id = b->make(P(100, 50, 2), &e);
  CHECK(e == Ok && b->t.find(id)->planeCount == 0);
  std::vector<uint8_t> out(kLockResultBytes, 0);
  CHECK(b->t.marshal(id, 0x100000000ull, out.data(), out.size()) == Ok);
  CHECK(get32(out.data() + off::planeCount) == 0);
  CHECK(get32(out.data() + off::plane0 + off::plane::width) == 100);
  CHECK(get32(out.data() + off::plane0 + off::plane::bytesPerRow) == 208);
  CHECK(get32(out.data() + off::plane0 + off::plane::componentCount) == 1);
  delete b;
}

static void test_shared_info_values_and_bulk_attachments() {
  Backed *b = new Backed;
  const uint32_t id = b->make(P(64, 64));
  CHECK(id != 0);
  const Surface *s = b->t.find(id);
  const uint8_t *infoBlk = b->mem.back().data() + s->infoOffset;

  // Initial values metadata: valuesSeed=1, valuesSerializedSize=8 so sel=0xa is enabled.
  CHECK(s->valuesSeed == 1 && s->valuesSerializedSize == sizeof(kEmptyDictBinary));
  CHECK(get32(infoBlk + info::valuesSeed) == 1);
  CHECK(get32(infoBlk + info::valuesSerializedSize) == sizeof(kEmptyDictBinary));
  CHECK(get32(infoBlk + info::yCbCrMatrix) == 0);

  uint32_t vseed = 0;
  CHECK(b->t.getValuesSeed(id, &vseed) == Ok && vseed == 1);
  CHECK(b->t.getValuesSeed(id, nullptr) == ErrArg);
  CHECK(b->t.getValuesSeed(0x7fff, &vseed) == ErrUnknown);

  // Update values metadata and YCbCr matrix.
  CHECK(b->t.updateValuesMeta(id, 128, &vseed) == Ok && vseed == 2);
  CHECK(get32(infoBlk + info::valuesSeed) == 2);
  CHECK(get32(infoBlk + info::valuesSerializedSize) == 128);
  CHECK(b->t.updateValuesMeta(id, 0, &vseed) == Ok && vseed == 3);
  CHECK(get32(infoBlk + info::valuesSerializedSize) == sizeof(kEmptyDictBinary));
  CHECK(b->t.setYCbCrMatrix(id, 2) == Ok && get32(infoBlk + info::yCbCrMatrix) == 2);
  CHECK(b->t.setYCbCrMatrix(0x7fff, 1) == ErrUnknown);

  // Bulk attachments: write sentinel to timestamps (+0x200) to confirm no overlap.
  put64(b->mem.back().data() + s->infoOffset + info::timestamps, 0x1122334455667788ull);
  uint8_t req[kBulkAttachBytes] = {};
  for (uint32_t i = 0; i < info::bulkAttachmentsBytes; ++i) req[i] = uint8_t(0xa0 + (i & 0x3f));
  put64(req + kBulkAttachSizeOff, info::bulkAttachmentsBytes);
  put64(req + kBulkAttachMaskOff, (1ull << 0) | (1ull << 3) | (1ull << 11) | (1ull << 13));
  put32(req + kBulkAttachIdOff, id);

  uint32_t parsedId = 0;
  CHECK(bulkAttachId(req, sizeof req) == id);
  CHECK(b->t.setBulkAttachments(req, sizeof req, &parsedId) == Ok && parsedId == id);
  // Bit 0 (0x00..0x20), bit 3 (0x38), bit 11 (0x40..0x58), bit 13 (0x5c..0x64) updated.
  for (uint32_t i = 0; i < 0x20; ++i) CHECK(infoBlk[info::bulkAttachments + i] == req[i]);
  CHECK(infoBlk[info::bulkAttachments + 0x20] == 0);  // bit 1 not set
  CHECK(infoBlk[info::bulkAttachments + 0x30] == 0);  // bit 2 not set
  CHECK(infoBlk[info::bulkAttachments + 0x38] == req[0x38]);  // bit 3 set
  CHECK(infoBlk[info::bulkAttachments + 0x39] == 0);  // bit 4 not set
  for (uint32_t i = 0x40; i < 0x58; ++i) CHECK(infoBlk[info::bulkAttachments + i] == req[i]);
  CHECK(get32(infoBlk + info::bulkAttachments + 0x58) == 0);  // bit 12 not set
  for (uint32_t i = 0x5c; i < 0x64; ++i) CHECK(infoBlk[info::bulkAttachments + i] == req[i]);
  CHECK(get64(infoBlk + info::timestamps) == 0x1122334455667788ull);

  // Guard checks on setBulkAttachments.
  CHECK(b->t.setBulkAttachments(req, kBulkAttachBytes - 1) == ErrShape);
  put64(req + kBulkAttachSizeOff, info::bulkAttachmentsBytes + 1);
  CHECK(b->t.setBulkAttachments(req, sizeof req) == ErrBounds);
  put64(req + kBulkAttachSizeOff, info::bulkAttachmentsBytes);
  put32(req + kBulkAttachIdOff, 0x7fff);
  CHECK(b->t.setBulkAttachments(req, sizeof req) == ErrUnknown);
  delete b;
}

// --- M7 v38: new surfaces report an EDR factor of 0 over 1 -----------------
// QuartzCore CA::Render::iosurface_get_edr_factor copies the attachment area of
// the cached lock result and computes float(u32 at +0x5c) / float(u32 at +0x60),
// keeping 1.0 when the denominator is 0. A CA::Render::Update always carries
// 0.0, and IOMFBDisplay::begin_update drops a page surface whose factor
// differs, so a zeroed area (0 over 0, factor 1.0) lost every page surface.
// New surfaces must therefore carry numerator 0 and denominator 1.
static uint32_t attachU32(const uint8_t *infoBlk, uint32_t off) {
  return get32(infoBlk + info::bulkAttachments + off);
}

static float quartzcoreEdrFactor(const uint8_t *infoBlk) {
  const uint32_t num = attachU32(infoBlk, 0x5c), den = attachU32(infoBlk, 0x60);
  return den != 0 ? float(int32_t(num)) / float(int32_t(den)) : 1.0f;
}

static void test_new_surfaces_report_edr_factor_zero_over_one() {
  Backed *b = new Backed;
  // A client surface (the shape backboardd creates for a page) and a
  // kernel-created default surface take the same create() path.
  const uint32_t client = b->make(P(720, 1280));
  const uint32_t kernel = b->make(P(720, 1280));
  CHECK(client != 0 && kernel != 0 && b->t.markKernelOwned(kernel) == Ok);
  const uint32_t ids[] = {client, kernel};
  for (size_t i = 0; i < 2; ++i) {
    const Surface *s = b->t.find(ids[i]);
    const uint8_t *infoBlk = b->mem[i].data() + s->infoOffset;
    CHECK(attachU32(infoBlk, 0x5c) == 0);  // numerator
    CHECK(attachU32(infoBlk, 0x60) == 1);  // denominator
    CHECK(quartzcoreEdrFactor(infoBlk) == 0.0f);
    // Everything else in the attachment area is still zero.
    bool restZero = true;
    for (uint32_t o = 0; o < info::bulkAttachmentsBytes; ++o)
      if (o < 0x5c || o >= 0x64) restZero = restZero && infoBlk[info::bulkAttachments + o] == 0;
    CHECK(restZero);
    // The defaults survive every later rewrite of the info page.
    uint32_t seed = 0;
    CHECK(b->t.lock(ids[i], 0) == Ok);
    CHECK(b->t.unlock(ids[i], 0, &seed) == Ok && seed == 1);
    CHECK(b->t.incUse(ids[i]) == Ok && b->t.decUse(ids[i]) == Ok);
    CHECK(attachU32(infoBlk, 0x5c) == 0 && attachU32(infoBlk, 0x60) == 1);
    std::vector<uint8_t> out(kLockResultBytes, 0);
    CHECK(b->t.marshal(ids[i], 0x100000000ull, out.data(), out.size()) == Ok);
  }
  // A freed slot that is reused, and a reset table, start again at 0 over 1.
  bool freed = false;
  CHECK(b->t.release(client, &freed) == Ok && freed);
  const uint32_t again = b->make(P(64, 64));
  CHECK(again != 0);
  const uint8_t *info2 = b->mem.back().data() + b->t.find(again)->infoOffset;
  CHECK(attachU32(info2, 0x5c) == 0 && attachU32(info2, 0x60) == 1);
  b->t.reset();
  const uint32_t after = b->make(P(64, 64));
  CHECK(after != 0);
  const uint8_t *info3 = b->mem.back().data() + b->t.find(after)->infoOffset;
  CHECK(attachU32(info3, 0x5c) == 0 && attachU32(info3, 0x60) == 1);
  delete b;
}

// Selector 0x1a (SetBulkAttachments) stays the one way to change the pair:
// field 13 covers {0x5c, 8} and replaces both words exactly.
static void test_set_bulk_attachments_overwrites_edr_pair() {
  Backed *b = new Backed;
  const uint32_t id = b->make(P(64, 64));
  const Surface *s = b->t.find(id);
  const uint8_t *infoBlk = b->mem.back().data() + s->infoOffset;
  uint8_t req[kBulkAttachBytes] = {};
  put64(req + kBulkAttachSizeOff, info::bulkAttachmentsBytes);
  put64(req + kBulkAttachMaskOff, 1ull << 13);
  put32(req + kBulkAttachIdOff, id);
  // A request without field 13 leaves the defaults alone.
  put64(req + kBulkAttachMaskOff, 1ull << 1);
  CHECK(b->t.setBulkAttachments(req, sizeof req) == Ok);
  CHECK(attachU32(infoBlk, 0x5c) == 0 && attachU32(infoBlk, 0x60) == 1);
  // Field 13: numerator 2, denominator 0 (QuartzCore then reports 1.0).
  put64(req + kBulkAttachMaskOff, 1ull << 13);
  put32(req + 0x5c, 2);
  put32(req + 0x60, 0);
  CHECK(b->t.setBulkAttachments(req, sizeof req) == Ok);
  CHECK(attachU32(infoBlk, 0x5c) == 2 && attachU32(infoBlk, 0x60) == 0);
  CHECK(quartzcoreEdrFactor(infoBlk) == 1.0f);
  // Field 13 again puts 0 over 1 back, byte for byte.
  put32(req + 0x5c, 0);
  put32(req + 0x60, 1);
  CHECK(b->t.setBulkAttachments(req, sizeof req) == Ok);
  CHECK(attachU32(infoBlk, 0x5c) == 0 && attachU32(infoBlk, 0x60) == 1);
  CHECK(quartzcoreEdrFactor(infoBlk) == 0.0f);
  // A short attachment size skips field 13 (0x5c + 8 > size).
  put32(req + 0x5c, 7);
  put64(req + kBulkAttachSizeOff, 0x60);
  CHECK(b->t.setBulkAttachments(req, sizeof req) == Ok);
  CHECK(attachU32(infoBlk, 0x5c) == 0);
  delete b;
}

static void testATXSnapshot() {
  CreateParams p = {};
  p.hasAddr = true;
  p.width = p.height = 1756;
  p.pixelFormat = kFourcc420f;
  p.allocSize = 4646920;
  p.planeCount = 2;
  p.planes[0] = {1756, 1756, 1, 1760, 256, 3097600, 1, 1};
  p.planes[1] = {878, 878, 2, 1760, 3098112, 1548800, 1, 1};
  const uint64_t address = 0x100004000ull, limit = 0xfc0000000ull;
  Surface plan = {};
  CHECK(planATX(p, 0, limit, plan) == ErrArg);
  CHECK(planATX(p, address + 16, limit, plan) == ErrArg);
  CHECK(planATX(p, limit - kPage, limit, plan) == ErrArg);
  CHECK(planATX(p, ~uint64_t(kPage - 1), ~uint64_t(0), plan) == ErrArg);
  CreateParams bad = p;
  bad.planes[1].offset -= 256;
  CHECK(planATX(bad, address, limit, plan) == ErrBounds);
  bad = p;
  bad.allocSize = 0;
  CHECK(planATX(bad, address, limit, plan) == ErrArg);
  bad = p;
  bad.planeCount = 0;
  CHECK(planATX(bad, address, limit, plan) == ErrSelector);
  CHECK(planATX(p, address, limit, plan) == Ok);
  CHECK(plan.infoOffset == 4648960 && plan.mapBytes == 4653056);
  Table table;
  CHECK(table.reserveImport(plan.mapBytes));
  CHECK(table.live() == 0 && !table.reserveImport(kMaxTotalBytes));
  std::vector<uint8_t> src(p.allocSize, 0xab), dst(plan.mapBytes, 0);
  std::memcpy(src.data(), "AAPL\r\n\032\nT\0\0\0HEAD", 16);
  std::memcpy(src.data() + 256 - 20, "420fLUMA", 8);
  std::memcpy(src.data() + 3098112 - 20, "420fCHRM", 8);
  std::memcpy(src.data() + 4646912, "\0\0\0\0END ", 8);
  src[256] = 70;
  src[3098112] = 94;
  src[3098113] = 159;
  const auto read = [&](uint64_t va, uint8_t *out, size_t n) {
    if (va != address || n != src.size()) return false;
    std::memcpy(out, src.data(), n);
    return true;
  };
  CHECK(snapshotATX(plan, address, dst.data(), plan.mapBytes - 1, read) == ErrBounds);
  CHECK(snapshotATX(plan, address, dst.data(), dst.size(),
                    [](uint64_t, uint8_t *out, size_t) { out[0] = 1; return false; }) == ErrState);
  table.cancelImport(plan.mapBytes);
  CHECK(table.bytesInUse() == 0 && !table.live());
  src[0] = 0;
  CHECK(snapshotATX(plan, address, dst.data(), dst.size(), read) == ErrSelector);
  src[0] = 'A';
  CHECK(snapshotATX(plan, address, dst.data(), dst.size(), read) == Ok);
  src[256] = 0;
  CHECK(dst[256] == 70 && dst[3098112] == 94 && dst[3098113] == 159);
  CHECK(!dst[0] && !dst[256 + 1756] && !dst[3098111] && !dst[4646912]);
  CHECK(dst[3098112 + 877 * 1760 + 1755] == 0xab && !dst[3098112 + 878 * 1760]);
  CHECK(!dst[p.allocSize] && !dst[plan.infoOffset] && !dst.back());
  uint32_t id = 0;
  CHECK(table.create(p, &id) == Ok);
  CHECK(table.attachBacking(id, dst.data(), dst.size()) == Ok);
  CHECK(get64(dst.data() + plan.infoOffset + info::registryID) == id);
  CHECK(table.release(id, nullptr) == Ok && table.bytesInUse() == 0);
}

static void testV87MultiSample() {
  // Odd-dimension 420f 5-band sample + compact <=143 byte format check.
  Surface s = {};
  s.pixelFormat = kFourcc420f;
  s.width = 1755;
  s.height = 1755;
  s.planeCount = 2;
  s.planes[0] = {1755, 1755, 1, 1760, 256, 1760 * 1755, 1, 1};
  s.planes[1] = {878, 878, 2, 1760, 256 + 1760 * 1760 + 256, 1760 * 878, 1, 1};
  s.allocSize = s.planes[1].offset + s.planes[1].size + 8;
  std::vector<uint8_t> mem(s.allocSize, 0);
  s.kva = mem.data();
  const uint32_t yr[5] = {0, 1755 / 4, 1755 / 2, (1755 * 3) / 4, 1754};
  const uint8_t yv[5] = {0x11, 0x44, 0x88, 0xcc, 0xff};
  for (uint32_t i = 0; i < 5; ++i) mem[s.planes[0].offset + yr[i] * 1760u + 1755u / 2u] = yv[i];
  const uint32_t ur[5] = {0, 878 / 4, 878 / 2, (878 * 3) / 4, 877};
  for (uint32_t i = 0; i < 5; ++i) {
    uint8_t *up = mem.data() + s.planes[1].offset + ur[i] * 1760u + (878u / 2u) * 2u;
    up[0] = uint8_t(0x80 + i);
    up[1] = uint8_t(0x70 + i);
  }
  const Bands420 b = sample420Bands(s);
  CHECK(b.valid && b.yMin == 0x11 && b.yMax == 0xff && b.midNz == 1);
  for (uint32_t i = 0; i < 5; ++i)
    CHECK(b.y[i] == yv[i] && b.uv[i] == uint16_t(((0x80 + i) << 8) | (0x70 + i)));
  char line[144] = {};
  const int n = std::snprintf(
      line, sizeof(line),
      "%s rc=%x a=%u al=%u u=%u p0=%u p1=%u y=%02x,%02x,%02x,%02x,%02x uv=%04x,%04x,%04x,%04x,%04x",
      "ok", 0u, 1u, 1u, 0u, s.planes[0].offset, s.planes[1].offset,
      b.y[0], b.y[1], b.y[2], b.y[3], b.y[4], b.uv[0], b.uv[1], b.uv[2], b.uv[3], b.uv[4]);
  CHECK(n > 0 && n < 144);
  // BgraBig filters small surfaces and samples 5 rows at x=w/2.
  Surface small = {};
  small.kva = mem.data();
  small.pixelFormat = 0x42475241u;
  small.width = 999;
  small.height = 1000;
  small.bytesPerElement = 4;
  small.bytesPerRow = 999 * 4;
  small.allocSize = 999 * 4 * 1000;
  CHECK(!sampleBgraBig(small).valid);
  Surface big = small;
  big.width = 1000;
  big.bytesPerRow = 4000;
  big.allocSize = 4000u * 1000u;
  std::vector<uint8_t> bmem(big.allocSize, 0);
  big.kva = bmem.data();
  put32(bmem.data() + 0 * 4000u + 500u * 4u, 0xff112233u);
  put32(bmem.data() + 500u * 4000u + 500u * 4u, 0xff445566u);
  put32(bmem.data() + 999u * 4000u + 500u * 4u, 0xff778899u);
  const BgraBigSample bs = sampleBgraBig(big);
  CHECK(bs.valid && bs.total == 256u && bs.s[0] == 0xff112233u &&
        bs.s[2] == 0xff445566u && bs.s[4] == 0xff778899u && bs.nz >= 1u);
}

static void testV93WallpaperFallback() {
  // Pure-white vs vivid checks.
  BgraBigSample white = {};
  white.valid = true;
  white.nz = 256u;
  for (uint32_t i = 0; i < 5u; ++i) white.s[i] = 0xffffffffu;
  CHECK(!isVividBgraBig(white));
  BgraBigSample wwdc = white;
  wwdc.s[0] = 0xff3c5979u;
  wwdc.s[2] = 0xffd64c73u;
  CHECK(isVividBgraBig(wwdc));

  // Build synthetic 1000x1000 BGRA with solid coral (R=0xd6, G=0x4c, B=0x73).
  Surface src = {};
  src.pixelFormat = 0x42475241u;
  src.width = 1000u;
  src.height = 1000u;
  src.bytesPerElement = 4u;
  src.bytesPerRow = 4000u;
  src.allocSize = 4000u * 1000u;
  std::vector<uint8_t> smem(src.allocSize, 0);
  for (uint32_t i = 0; i < 1000u * 1000u; ++i) {
    smem[i * 4u + 0u] = 0x73u;  // B
    smem[i * 4u + 1u] = 0x4cu;  // G
    smem[i * 4u + 2u] = 0xd6u;  // R
    smem[i * 4u + 3u] = 0xffu;  // A
  }
  src.kva = smem.data();
  std::vector<uint8_t> sq(16u * 16u * 4u, 0);
  CHECK(downsampleBgraSquare(src, sq.data(), 16u));
  CHECK(sq[0] == 0x73u && sq[1] == 0x4cu && sq[2] == 0xd6u && sq[3] == 0xffu);

  // Build synthetic 1000x1000 biplanar 420f initialized to pure white.
  Surface plan = {};
  plan.pixelFormat = kFourcc420f;
  plan.planeCount = 2u;
  plan.width = 1000u;
  plan.height = 1000u;
  plan.planes[0] = {1000u, 1000u, 1u, 1008u, 256u, 1008u * 1000u, 1u, 1u};
  plan.planes[1] = {500u, 500u, 2u, 1008u, 256u + 1008u * 1000u + 256u, 1008u * 500u, 1u, 1u};
  plan.allocSize = plan.planes[1].offset + plan.planes[1].size + 8u;
  plan.mapBytes = plan.allocSize;
  std::vector<uint8_t> dst(plan.mapBytes, 0);
  std::memset(dst.data() + plan.planes[0].offset, 0xff, plan.planes[0].size);
  for (uint32_t i = 0; i < plan.planes[1].size; i += 2u) {
    dst[plan.planes[1].offset + i + 0u] = 0x80u;
    dst[plan.planes[1].offset + i + 1u] = 0x80u;
  }
  CHECK(isAllWhite420f(plan, dst.data()));
  CHECK(fill420fFromBgraBilinear(sq.data(), 16u, 16u, 64u, plan, dst.data()));
  CHECK(!isAllWhite420f(plan, dst.data()));
  // Expected BT.601 full-range for (R=214, G=76, B=115):
  // Y  = (77*214 + 150*76 + 29*115 + 128) >> 8 = 122
  // Cb = ((-43*214 - 85*76 + 128*115 + 128) >> 8) + 128 = 125
  // Cr = ((128*214 - 107*76 - 21*115 + 128) >> 8) + 128 = 194
  const uint8_t y0 = dst[plan.planes[0].offset];
  const uint8_t cb0 = dst[plan.planes[1].offset];
  const uint8_t cr0 = dst[plan.planes[1].offset + 1u];
  CHECK(y0 >= 121u && y0 <= 123u);
  CHECK(cb0 >= 124u && cb0 <= 126u);
  CHECK(cr0 >= 193u && cr0 <= 195u);
  // ATX prefix/tail bytes untouched.
  CHECK(dst[0] == 0u && dst[plan.planes[1].offset - 1u] == 0u && dst.back() == 0u);
}

int main() {
  testV93WallpaperFallback();
  testV87MultiSample();
  testATXSnapshot();
  testOffsets();
  testPlaneOffsets();
  test_explicit_two_plane_420f();
  test_explicit_plane_offsets_preserved();
  test_fallback_two_plane_420f();
  test_fallback_guards();
  test_420_probe_and_uv80();
  test_plane_bounds();
  test_non_planar_unchanged();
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
  test_shared_info_values_and_bulk_attachments();
  test_new_surfaces_report_edr_factor_zero_over_one();
  test_set_bulk_attachments_overwrites_edr_pair();
  std::printf("iosurface_host: %d passed, %d failed\n", gPass, gFail);
  return gFail ? 1 : 0;
}
