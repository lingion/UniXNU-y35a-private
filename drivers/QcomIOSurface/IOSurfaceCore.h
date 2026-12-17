// SPDX-License-Identifier: BSD-2-Clause-Patent
// IOSurfaceCore - pure C++11 core of the Phase-1 IOCoreSurfaceRoot stand-in.
// Shared verbatim by the kernel shell (NativeIOSurfaceRoot.cpp) and the host
// test (Test/iosurface_host.cpp). No libc, no allocation, no kernel headers.
//
// ABI facts were recovered from 16G102 IOSurface.framework (sha256
// ab5b7a75...78a7); see drafts/docs/IOSURFACE-16G102-ABI.md for evidence:
//  - sel 0xd handshake: no input, 0x18-byte struct out, framework accepts the
//    connection only if u16 @0x16 == 1.
//  - 0xdd0-byte lock result = 0x50 header + 32 planes * 0x6c. The framework
//    copies it to client+0x58 (client object = 0xe28 = 0x58 + 0xdd0; the
//    "0xe20" quoted upstream is a misread of malloc(0xe28 - trim)).
//  - lock-result +0x08 is a USER pointer to a shared info block that the
//    framework dereferences (seed @+0xc, use count @+0x14, ...): it must be
//    valid, so the stand-in places it in a tail page of the surface mapping.
#ifndef QCOMIOSURFACE_IOSURFACECORE_H
#define QCOMIOSURFACE_IOSURFACECORE_H

#include <stddef.h>
#include <stdint.h>

namespace iosurfacecore {

enum Err : uint32_t {
  Ok = 0,
  ErrArg = 1,
  ErrBounds = 2,
  ErrState = 3,
  ErrFull = 4,
  ErrUnknown = 5,
  ErrSelector = 6,
  ErrShape = 7,
};

enum Sel : uint32_t {
  kSelCreate = 0,
  kSelRelease = 1,
  kSelLock = 2,
  kSelUnlock = 3,
  kSelLookup = 4,
  kSelSetValue = 9,
  kSelCopyAllValues = 10,
  kSelRemoveValue = 11,
  kSelHandshake = 0xd,
  kSelIncrementUseCount = 0xe,
  kSelDecrementUseCount = 0xf,
  kSelSetYCbCrMatrix = 5,
  kSelIsTiled = 0x16,
  kSelSetBulkAttachments = 0x1a,
  kSelLookupFromMachPort = 0x21,
  kSelCreateMachPort = 0x22,
};

// 16G102: _IOSurfaceClientSetBulkAttachments passes a fixed 0x80-byte struct.
constexpr uint32_t kBulkAttachBytes = 0x80;

// --- recovered sizes -------------------------------------------------------
constexpr uint32_t kLockResultBytes = 0xdd0;
constexpr uint32_t kClientObjectBytes = 0xe28;  // framework malloc(0xe28 - trim), NOT an ABI struct
constexpr uint32_t kClientLockResultOff = 0x58;
constexpr uint32_t kHandshakeBytes = 0x18;
constexpr uint32_t kHandshakeVersionOff = 0x16;
constexpr uint32_t kHandshakeVersion = 1;
constexpr uint32_t kLockReqBytes = 0xc;  // {u32 id, u32 options, u32 0}
constexpr uint32_t kSeedBytes = 4;
constexpr uint32_t kValueHdrBytes = 8;   // {u32 id, u32 0} before CF payload
constexpr uint32_t kHdrBytes = 0x50;
constexpr uint32_t kPlaneBytes = 0x6c;
constexpr uint32_t kMaxPlanes = 32;
constexpr uint32_t kLockReadOnly = 1;    // kIOSurfaceLockReadOnly
static_assert(kHdrBytes + kMaxPlanes * kPlaneBytes == kLockResultBytes, "0xdd0");
static_assert(kClientObjectBytes - kClientLockResultOff == kLockResultBytes, "0xe28");
// Framework trims (32 - planeCount) planes, but keeps one plane when planeCount == 0.
inline uint32_t usedLockResultBytes(uint32_t planeCount) {
  return planeCount == 0 ? kHdrBytes + kPlaneBytes : kHdrBytes + (planeCount > kMaxPlanes ? kMaxPlanes : planeCount) * kPlaneBytes;
}

// Lock-result offsets (client offset - 0x58), from the framework accessors.
namespace off {
constexpr uint32_t baseAddress = 0x00;      // u64 user VA (GetBaseAddress)
constexpr uint32_t infoBlock = 0x08;        // u64 user VA of shared info block
constexpr uint32_t timestamps = 0x10;       // u64 user VA of u64[] (GetIndexedTimestamp)
constexpr uint32_t surfaceID = 0x18;        // u32 (GetID)
constexpr uint32_t allocSize = 0x1c;        // u32
constexpr uint32_t width = 0x20;            // u32
constexpr uint32_t height = 0x24;           // u32
constexpr uint32_t bytesPerRow = 0x28;      // u32
constexpr uint32_t offset = 0x2c;           // u32, base + offset = pixels
constexpr uint32_t pixelFormat = 0x30;      // u32 fourcc
constexpr uint32_t planeCount = 0x38;       // u32, <= 32
constexpr uint32_t bytesPerElement = 0x40;  // u16
constexpr uint32_t elementWidth = 0x42;     // u8
constexpr uint32_t elementHeight = 0x43;    // u8
constexpr uint32_t cacheMode = 0x44;        // u32
constexpr uint32_t plane0 = kHdrBytes;      // plane[i] = 0x50 + 0x6c*i
namespace plane {
constexpr uint32_t width = 0x00, height = 0x04, offset = 0x0c, bytesPerRow = 0x10,
                   bytesPerElement = 0x18, componentCount = 0x1c, compressed = 0x54;
}
}  // namespace off

// Shared info block (pointed to by lock-result +0x08).
namespace info {
constexpr uint32_t registryID = 0x00;   // u64
constexpr uint32_t seed = 0x0c;         // u32
constexpr uint32_t useCount = 0x14;     // u32 (IsInUse)
constexpr uint32_t detachMode = 0x20;   // u64
constexpr uint32_t displayable = 0x25;  // u8
constexpr uint32_t sysMemOnly = 0x26;   // u8
constexpr uint32_t protection = 0x28;   // u64
constexpr uint32_t timestamps = 0x40;   // u64[8]
constexpr uint32_t bytes = 0x80;
}  // namespace info

// --- policy limits (fail closed) ---------------------------------------------
constexpr uint32_t kPage = 4096;  // A53 4K build only (!__ARM_16K_PG__)
constexpr uint32_t kMaxSurfaces = 64;
constexpr uint32_t kMaxDim = 8192;
constexpr uint32_t kMaxBytesPerElement = 16;
constexpr uint32_t kMaxBytesPerRow = 1u << 18;
constexpr uint64_t kMaxAllocBytes = 64ull << 20;
constexpr uint64_t kMaxTotalBytes = 160ull << 20;
constexpr uint32_t kMaxCreatePropsBytes = 64u << 10;
constexpr uint32_t kMaxValuePayloadBytes = 16u << 10;
constexpr uint32_t kMachPortSalt = 0x49530000u;  // token = id ^ salt

// Empty OSSerialize-binary dictionary (signature 0xd3, dict|end, count 0).
constexpr uint8_t kEmptyDictBinary[8] = {0xd3, 0, 0, 0, 0, 0, 0, 0x81};

// --- little-endian helpers -----------------------------------------------
inline void put16(uint8_t *p, uint32_t v) { p[0] = uint8_t(v); p[1] = uint8_t(v >> 8); }
inline void put32(uint8_t *p, uint32_t v) {
  p[0] = uint8_t(v); p[1] = uint8_t(v >> 8); p[2] = uint8_t(v >> 16); p[3] = uint8_t(v >> 24);
}
inline void put64(uint8_t *p, uint64_t v) { put32(p, uint32_t(v)); put32(p + 4, uint32_t(v >> 32)); }
inline uint32_t get16(const uint8_t *p) { return uint32_t(p[0]) | (uint32_t(p[1]) << 8); }
inline uint32_t get32(const uint8_t *p) {
  return uint32_t(p[0]) | (uint32_t(p[1]) << 8) | (uint32_t(p[2]) << 16) | (uint32_t(p[3]) << 24);
}
inline uint64_t get64(const uint8_t *p) { return uint64_t(get32(p)) | (uint64_t(get32(p + 4)) << 32); }
inline void zeroBytes(uint8_t *p, size_t n) { for (size_t i = 0; i < n; ++i) p[i] = 0; }
inline void copyBytes(uint8_t *d, const uint8_t *s, size_t n) { for (size_t i = 0; i < n; ++i) d[i] = s[i]; }
inline uint64_t roundPage(uint64_t v) { return (v + kPage - 1) & ~uint64_t(kPage - 1); }

// --- selector shapes ---------------------------------------------------------
struct Shape {
  uint32_t sel;
  uint32_t scalarIn;
  uint32_t structInMin;
  uint32_t structInMax;
  uint32_t structOutMin;
  uint32_t scalarOut;
};

inline const Shape *shapeFor(uint32_t sel) {
  static const Shape kShapes[] = {
      {kSelCreate, 0, 1, kMaxCreatePropsBytes, kLockResultBytes, 0},
      {kSelRelease, 1, 0, 0, 0, 0},
      {kSelLock, 0, kLockReqBytes, kLockReqBytes, kLockResultBytes, 0},
      {kSelUnlock, 0, kLockReqBytes, kLockReqBytes, kSeedBytes, 0},
      {kSelLookup, 1, 0, 0, kLockResultBytes, 0},
      {kSelSetValue, 0, kValueHdrBytes + 1, kValueHdrBytes + kMaxValuePayloadBytes, 0, 0},
      {kSelCopyAllValues, 0, kValueHdrBytes, kValueHdrBytes + 256, kValueHdrBytes, 0},
      {kSelRemoveValue, 0, kValueHdrBytes, kValueHdrBytes + 256, 0, 0},
      {kSelHandshake, 0, 0, 0, kHandshakeBytes, 0},
      {kSelIncrementUseCount, 1, 0, 0, 0, 0},
      {kSelDecrementUseCount, 1, 0, 0, 0, 0},
      {kSelSetYCbCrMatrix, 2, 0, 0, 0, 0},
      {kSelIsTiled, 1, 0, 0, 0, 1},
      {kSelSetBulkAttachments, 0, kBulkAttachBytes, kBulkAttachBytes, 0, 0},
      {kSelLookupFromMachPort, 1, 0, 0, kLockResultBytes, 0},
      {kSelCreateMachPort, 1, 0, 0, 0, 1},
  };
  for (size_t i = 0; i < sizeof(kShapes) / sizeof(kShapes[0]); ++i)
    if (kShapes[i].sel == sel) return &kShapes[i];
  return nullptr;
}

inline Err checkShape(uint32_t sel, uint32_t scalarIn, uint64_t structIn, uint64_t structOutCap,
                      uint32_t scalarOutCap) {
  const Shape *s = shapeFor(sel);
  if (!s) return ErrSelector;
  if (scalarIn != s->scalarIn) return ErrShape;
  if (structIn < s->structInMin || structIn > s->structInMax) return ErrShape;
  if (structOutCap < s->structOutMin) return ErrShape;
  if (scalarOutCap < s->scalarOut) return ErrShape;
  return Ok;
}

// SetValue payload split: {u32 id, u32 0} header followed by an OSSerialize binary
// body (OSDictionary on the legacy path, OSArray on 16G102). Pure bounds check;
// the caller unserializes body[0..bodyLen).
inline Err splitSetValue(const uint8_t *buf, uint32_t len, uint32_t *id, const uint8_t **body,
                         uint32_t *bodyLen) {
  if (!buf || !id || !body || !bodyLen) return ErrArg;
  if (len <= kValueHdrBytes || len > kValueHdrBytes + kMaxValuePayloadBytes) return ErrShape;
  *id = get32(buf);
  *body = buf + kValueHdrBytes;
  *bodyLen = len - kValueHdrBytes;
  return Ok;
}

inline Err handshake(uint8_t *out, uint64_t cap) {
  if (!out || cap < kHandshakeBytes) return ErrShape;
  zeroBytes(out, kHandshakeBytes);
  put16(out + kHandshakeVersionOff, kHandshakeVersion);
  return Ok;
}

// --- surfaces ----------------------------------------------------------------
struct CreateParams {
  uint32_t width;
  uint32_t height;
  uint32_t bytesPerElement;
  uint32_t bytesPerRow;  // 0 = derive (16-byte aligned)
  uint32_t pixelFormat;
  uint32_t allocSize;    // 0 = derive (page rounded)
  uint32_t cacheMode;
};

struct Surface {
  bool used;
  uint32_t id, width, height, bytesPerElement, bytesPerRow, pixelFormat, allocSize, cacheMode;
  uint32_t infoOffset;  // page-rounded allocSize
  uint64_t mapBytes;    // infoOffset + kPage
  uint32_t refs, locks, useCount, seed, port;
  uint8_t *kva;         // backing (mapBytes) or null until attached
  bool kernelOwned;     // holds one permanent kernel ref; userspace can never free it
};

inline Err layout(const CreateParams &in, Surface &s) {
  if (in.width == 0 || in.height == 0 || in.bytesPerElement == 0) return ErrArg;
  if (in.width > kMaxDim || in.height > kMaxDim || in.bytesPerElement > kMaxBytesPerElement)
    return ErrBounds;
  const uint64_t minRow = uint64_t(in.width) * in.bytesPerElement;
  uint64_t bpr = in.bytesPerRow;
  if (bpr == 0) bpr = (minRow + 15) & ~uint64_t(15);
  if (bpr < minRow || bpr > kMaxBytesPerRow) return ErrBounds;
  const uint64_t need = bpr * in.height;
  uint64_t alloc = in.allocSize;
  if (alloc == 0) alloc = roundPage(need);
  if (alloc < need || alloc > kMaxAllocBytes) return ErrBounds;
  s.width = in.width;
  s.height = in.height;
  s.bytesPerElement = in.bytesPerElement;
  s.bytesPerRow = uint32_t(bpr);
  s.pixelFormat = in.pixelFormat;
  s.allocSize = uint32_t(alloc);
  s.cacheMode = in.cacheMode;
  s.infoOffset = uint32_t(roundPage(alloc));
  s.mapBytes = uint64_t(s.infoOffset) + kPage;
  return Ok;
}

class Table {
 public:
  Table() { reset(); }

  void reset() {
    for (uint32_t i = 0; i < kMaxSurfaces; ++i) clear(s_[i]);
    nextId_ = 1;
    totalBytes_ = 0;
  }

  int slotOf(uint32_t id) const {
    if (id == 0) return -1;
    for (uint32_t i = 0; i < kMaxSurfaces; ++i)
      if (s_[i].used && s_[i].id == id) return int(i);
    return -1;
  }
  Surface *find(uint32_t id) { const int i = slotOf(id); return i < 0 ? nullptr : &s_[i]; }
  const Surface *find(uint32_t id) const { const int i = slotOf(id); return i < 0 ? nullptr : &s_[i]; }

  Err create(const CreateParams &in, uint32_t *idOut) {
    if (!idOut) return ErrArg;
    Surface tmp;
    clear(tmp);
    const Err e = layout(in, tmp);
    if (e != Ok) return e;
    if (totalBytes_ + tmp.mapBytes > kMaxTotalBytes) return ErrFull;
    int slot = -1;
    for (uint32_t i = 0; i < kMaxSurfaces && slot < 0; ++i)
      if (!s_[i].used) slot = int(i);
    if (slot < 0) return ErrFull;
    uint32_t id = nextId_;
    while (id == 0 || slotOf(id) >= 0) ++id;  // <= kMaxSurfaces collisions
    nextId_ = id + 1;
    tmp.used = true;
    tmp.id = id;
    tmp.refs = 1;
    s_[slot] = tmp;
    totalBytes_ += tmp.mapBytes;
    *idOut = id;
    return Ok;
  }

  Err attachBacking(uint32_t id, uint8_t *kva, uint64_t bytes) {
    Surface *s = find(id);
    if (!s) return ErrUnknown;
    if (!kva || bytes < s->mapBytes) return ErrBounds;
    s->kva = kva;
    writeInfo(*s);
    return Ok;
  }

  Err retain(uint32_t id) {
    Surface *s = find(id);
    if (!s) return ErrUnknown;
    if (s->refs == 0xffffu) return ErrState;
    ++s->refs;
    return Ok;
  }

  Err release(uint32_t id, bool *freed) {
    if (freed) *freed = false;
    Surface *s = find(id);
    if (!s) return ErrUnknown;
    if (s->refs == 0) return ErrState;
    // The kernel's permanent ref is never dropped by userspace release /
    // clientClose cleanup: a kernel-owned surface cannot reach refs == 0.
    if (s->kernelOwned && s->refs <= 1) return ErrState;
    if (--s->refs == 0) {
      totalBytes_ -= s->mapBytes;
      clear(*s);
      if (freed) *freed = true;
    }
    return Ok;
  }

  // Mark a freshly created surface kernel-owned: its creation ref becomes a
  // permanent kernel ref. Userspace lookup by id (kSelLookup) retains/releases
  // on top of it without needing a createPort token.
  Err markKernelOwned(uint32_t id) {
    Surface *s = find(id);
    if (!s) return ErrUnknown;
    if (s->refs == 0) return ErrState;
    s->kernelOwned = true;
    return Ok;
  }
  bool isKernelOwned(uint32_t id) const {
    const Surface *s = find(id);
    return s && s->kernelOwned;
  }

  Err lock(uint32_t id, uint32_t options) {
    (void)options;
    Surface *s = find(id);
    if (!s) return ErrUnknown;
    if (s->locks == 0xffffu) return ErrState;
    ++s->locks;
    return Ok;
  }

  Err unlock(uint32_t id, uint32_t options, uint32_t *seedOut) {
    Surface *s = find(id);
    if (!s) return ErrUnknown;
    if (s->locks == 0) return ErrState;
    --s->locks;
    if (!(options & kLockReadOnly)) ++s->seed;
    writeInfo(*s);
    if (seedOut) *seedOut = s->seed;
    return Ok;
  }

  Err incUse(uint32_t id) {
    Surface *s = find(id);
    if (!s) return ErrUnknown;
    if (s->useCount == 0xffffu) return ErrState;
    ++s->useCount;
    writeInfo(*s);
    return Ok;
  }

  Err decUse(uint32_t id) {
    Surface *s = find(id);
    if (!s) return ErrUnknown;
    if (s->useCount == 0) return ErrState;
    --s->useCount;
    writeInfo(*s);
    return Ok;
  }

  // Phase-1 "mach port": an opaque per-surface token (id ^ salt) handed out
  // only after CreateMachPort; LookupFromMachPort accepts only issued tokens.
  Err createPort(uint32_t id, uint32_t *tok) {
    Surface *s = find(id);
    if (!s || !tok) return s ? ErrArg : ErrUnknown;
    if (s->port == 0) s->port = id ^ kMachPortSalt;
    if (s->port == 0) return ErrState;
    *tok = s->port;
    return Ok;
  }

  Err idFromPort(uint32_t tok, uint32_t *idOut) const {
    if (tok == 0 || !idOut) return ErrArg;
    const Surface *s = find(tok ^ kMachPortSalt);
    if (!s || s->port != tok) return ErrUnknown;
    *idOut = s->id;
    return Ok;
  }

  // 0xdd0 lock result for a surface mapped at userBase in the caller task.
  Err marshal(uint32_t id, uint64_t userBase, uint8_t *out, uint64_t cap) const {
    const Surface *s = find(id);
    if (!s) return ErrUnknown;
    if (!out || cap < kLockResultBytes) return ErrShape;
    if (!s->kva) return ErrState;
    if (userBase == 0 || (userBase & (kPage - 1)) || userBase + s->mapBytes < userBase) return ErrArg;
    zeroBytes(out, kLockResultBytes);
    const uint64_t infoVa = userBase + s->infoOffset;
    put64(out + off::baseAddress, userBase);
    put64(out + off::infoBlock, infoVa);
    put64(out + off::timestamps, infoVa + info::timestamps);
    put32(out + off::surfaceID, s->id);
    put32(out + off::allocSize, s->allocSize);
    put32(out + off::width, s->width);
    put32(out + off::height, s->height);
    put32(out + off::bytesPerRow, s->bytesPerRow);
    put32(out + off::offset, 0);
    put32(out + off::pixelFormat, s->pixelFormat);
    put32(out + off::planeCount, 0);  // non-planar only in Phase 1
    put16(out + off::bytesPerElement, s->bytesPerElement);
    out[off::elementWidth] = 1;
    out[off::elementHeight] = 1;
    put32(out + off::cacheMode, s->cacheMode);
    // planeCount 0 still exposes plane[0]; mirror the surface geometry there.
    uint8_t *p0 = out + off::plane0;
    put32(p0 + off::plane::width, s->width);
    put32(p0 + off::plane::height, s->height);
    put32(p0 + off::plane::offset, 0);
    put32(p0 + off::plane::bytesPerRow, s->bytesPerRow);
    put32(p0 + off::plane::bytesPerElement, s->bytesPerElement);
    put32(p0 + off::plane::componentCount, 1);
    return Ok;
  }

  // Bounds-checked pixel read for the QcomDisplay SwapEnd hook.
  Err copyRect(uint32_t id, uint32_t x, uint32_t y, uint32_t w, uint32_t h, uint8_t *dst,
               uint64_t dstStride, uint64_t dstCap) const {
    const Surface *s = find(id);
    if (!s) return ErrUnknown;
    if (!s->kva) return ErrState;
    if (!dst || w == 0 || h == 0) return ErrArg;
    if (uint64_t(x) + w > s->width || uint64_t(y) + h > s->height) return ErrBounds;
    const uint64_t row = uint64_t(w) * s->bytesPerElement;
    if (dstStride < row || (uint64_t(h) - 1) * dstStride + row > dstCap) return ErrBounds;
    const uint64_t first = uint64_t(y) * s->bytesPerRow + uint64_t(x) * s->bytesPerElement;
    if (first + (uint64_t(h) - 1) * s->bytesPerRow + row > s->allocSize) return ErrBounds;
    for (uint32_t r = 0; r < h; ++r)
      copyBytes(dst + r * dstStride, s->kva + first + uint64_t(r) * s->bytesPerRow, size_t(row));
    return Ok;
  }

  uint32_t live() const {
    uint32_t n = 0;
    for (uint32_t i = 0; i < kMaxSurfaces; ++i) n += s_[i].used ? 1u : 0u;
    return n;
  }
  uint64_t bytesInUse() const { return totalBytes_; }

 private:
  static void clear(Surface &s) {
    s.used = false;
    s.id = s.width = s.height = s.bytesPerElement = s.bytesPerRow = s.pixelFormat = 0;
    s.allocSize = s.cacheMode = s.infoOffset = 0;
    s.mapBytes = 0;
    s.refs = s.locks = s.useCount = s.seed = s.port = 0;
    s.kva = nullptr;
    s.kernelOwned = false;
  }

  static void writeInfo(Surface &s) {
    if (!s.kva) return;
    uint8_t *p = s.kva + s.infoOffset;
    put64(p + info::registryID, s.id);
    put32(p + info::seed, s.seed);
    put32(p + info::useCount, s.useCount);
    p[info::displayable] = 1;
    p[info::sysMemOnly] = 1;
  }

  Surface s_[kMaxSurfaces];
  uint32_t nextId_;
  uint64_t totalBytes_;
};

}  // namespace iosurfacecore

#endif  // QCOMIOSURFACE_IOSURFACECORE_H
