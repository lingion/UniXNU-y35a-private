// SPDX-License-Identifier: BSD-2-Clause-Patent
// IOSurfaceCore - pure C++11 core of the Phase-1 IOCoreSurfaceRoot stand-in.
// Shared verbatim by the kernel shell (NativeIOSurfaceRoot.cpp) and the host
// test (Test/iosurface_host.cpp). No libc, no allocation, no kernel headers.
//
// ABI facts were recovered from 16G102 IOSurface.framework (sha256
// ab5b7a75...78a7); see drafts/docs/IOSURFACE-16G102-ABI.md for evidence:
//  - sel 0xd handshake: no input, 0x18-byte _ioSurfaceLimits struct out:
//      +0x00 u32 addressAlignmentMask (15 -> 16-byte alignment)
//      +0x04 u32 rowBytesAlignmentMask (15 -> 16-byte alignment)
//      +0x08 u32 maxBytesPerRow (kMaxBytesPerRow)
//      +0x0c u32 maxWidth (kMaxDim)
//      +0x10 u32 maxHeight (kMaxDim)
//      +0x14 u8  hasDetachModeCode (0)
//      +0x15 u8  reserved (0)
//      +0x16 u16 version (1; framework rejects connection if != 1).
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
constexpr uint32_t kBulkAttachSizeOff = 0x68;
constexpr uint32_t kBulkAttachMaskOff = 0x70;
constexpr uint32_t kBulkAttachIdOff = 0x78;

// --- recovered sizes -------------------------------------------------------
constexpr uint32_t kLockResultBytes = 0xdd0;
constexpr uint32_t kClientObjectBytes = 0xe28;  // framework malloc(0xe28 - trim), NOT an ABI struct
constexpr uint32_t kClientLockResultOff = 0x58;
constexpr uint32_t kHandshakeBytes = 0x18;
constexpr uint32_t kHandshakeAddrAlignMaskOff = 0x00;
constexpr uint32_t kHandshakeRowAlignMaskOff = 0x04;
constexpr uint32_t kHandshakeMaxBytesPerRowOff = 0x08;
constexpr uint32_t kHandshakeMaxWidthOff = 0x0c;
constexpr uint32_t kHandshakeMaxHeightOff = 0x10;
constexpr uint32_t kHandshakeAlignMask = 15u;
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
                   size = 0x14,              // u32
                   bytesPerElement = 0x18,   // u16
                   elementWidth = 0x1a,      // u8
                   elementHeight = 0x1b,     // u8
                   componentCount = 0x1c, compressed = 0x54;
}  // namespace plane
}  // namespace off

// Shared info block (pointed to by lock-result +0x08).
namespace info {
constexpr uint32_t registryID = 0x00;            // u64
constexpr uint32_t seed = 0x0c;                  // u32
constexpr uint32_t useCount = 0x14;              // u32 (IsInUse)
constexpr uint32_t valuesSeed = 0x18;            // u32 (CopyAllValues/SetValue cache seed)
constexpr uint32_t yCbCrMatrix = 0x1c;           // u32 (GetYCbCrMatrix)
constexpr uint32_t valuesSerializedSize = 0x20;  // u32 (non-zero triggers sel=0xa)
constexpr uint32_t allowsPixelSizeCasting = 0x24;  // u8
constexpr uint32_t displayable = 0x25;           // u8
constexpr uint32_t sysMemOnly = 0x26;            // u8
constexpr uint32_t protection = 0x28;            // u64
constexpr uint32_t bulkAttachments = 0x30;       // 0x64 bytes (+0x30..+0x94)
constexpr uint32_t bulkAttachmentsBytes = 0x64;
constexpr uint32_t compressedTileUsed = 0x94;    // u32[32] (+0x94..+0x114)
constexpr uint32_t timestamps = 0x200;           // u64[4] + detachMode @+0x20
constexpr uint32_t bytes = 0x240;
static_assert(bytes <= 4096, "info block fits in tail page");
}  // namespace info

// --- policy limits (fail closed) ---------------------------------------------
constexpr uint32_t kPage = 4096;  // A53 4K build only (!__ARM_16K_PG__)
constexpr uint32_t kMaxSurfaces = 128;
constexpr uint32_t kMaxDim = 8192;
constexpr uint32_t kMaxBytesPerElement = 16;
constexpr uint32_t kMaxBytesPerRow = 1u << 18;
constexpr uint64_t kMaxAllocBytes = 64ull << 20;
constexpr uint64_t kMaxTotalBytes = 160ull << 20;
// Planes the stand-in records per surface (the ABI carries up to kMaxPlanes;
// the create dictionary is only parsed for the first kMaxStoredPlanes).
constexpr uint32_t kMaxStoredPlanes = 4;
constexpr uint32_t kMaxCreatePropsBytes = 64u << 10;
constexpr uint32_t kMaxValuePayloadBytes = 64u << 10;
constexpr uint32_t kMaxCopyValuesOutBytes = 128u << 10;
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
inline uint64_t align16(uint64_t v) { return (v + 15) & ~uint64_t(15); }

// Bi-planar full-range / video-range 4:2:0 fourccs. The create dictionary of
// these surfaces carries a single plane, so the stand-in derives the Y and
// interleaved-UV planes itself.
constexpr uint32_t kFourcc420f = 0x34323066u;  // '420f'
constexpr uint32_t kFourcc420v = 0x34323076u;  // '420v'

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

inline uint32_t bulkAttachId(const uint8_t *buf, uint32_t len) {
  return (buf && len == kBulkAttachBytes) ? get32(buf + kBulkAttachIdOff) : 0;
}

inline Err handshake(uint8_t *out, uint64_t cap) {
  if (!out || cap < kHandshakeBytes) return ErrShape;
  zeroBytes(out, kHandshakeBytes);
  put32(out + kHandshakeAddrAlignMaskOff, kHandshakeAlignMask);
  put32(out + kHandshakeRowAlignMaskOff, kHandshakeAlignMask);
  put32(out + kHandshakeMaxBytesPerRowOff, kMaxBytesPerRow);
  put32(out + kHandshakeMaxWidthOff, kMaxDim);
  put32(out + kHandshakeMaxHeightOff, kMaxDim);
  put16(out + kHandshakeVersionOff, kHandshakeVersion);
  return Ok;
}

// --- surfaces ----------------------------------------------------------------
// One entry of the 0x6c-byte lock-result plane record. 0 on an input plane
// field means "derive"; 0 on the derived output field means "stack after the
// previous plane" (see layout()).
struct PlaneParams {
  uint32_t width, height, bytesPerElement, bytesPerRow, offset, size;
  uint8_t elementWidth, elementHeight;
};

inline void clearPlaneParams(PlaneParams &p) {
  p.width = p.height = p.bytesPerElement = p.bytesPerRow = 0;
  p.offset = p.size = 0;
  p.elementWidth = p.elementHeight = 0;
}

struct CreateParams {
  uint32_t width;
  uint32_t height;
  uint32_t bytesPerElement;
  uint32_t bytesPerRow;  // 0 = derive (16-byte aligned)
  uint32_t pixelFormat;
  uint32_t allocSize;    // 0 = derive (page rounded)
  uint32_t cacheMode;
  uint32_t planeCount;   // 0 = non-planar (or the bi-planar fallback below)
  PlaneParams planes[kMaxStoredPlanes];
  bool hasAddr;  // Presence only. Never retain an IOSurfaceAddress value.
};

struct Trace420 {
  uint32_t rawPlaneCount;
  bool hasAddr, uv80, readPending, writePending;
};

struct Surface {
  bool used;
  uint32_t id, width, height, bytesPerElement, bytesPerRow, pixelFormat, allocSize, cacheMode;
  uint32_t infoOffset;  // page-rounded allocSize
  uint64_t mapBytes;    // infoOffset + kPage
  uint32_t refs, locks, useCount, seed, port;
  uint32_t valuesSeed, valuesSerializedSize, yCbCrMatrix;
  uint8_t bulkAttachments[info::bulkAttachmentsBytes];
  uint8_t *kva;         // backing (mapBytes) or null until attached
  bool kernelOwned;     // holds one permanent kernel ref; userspace can never free it
  uint32_t planeCount;  // 0 = plane[0] mirrors the surface geometry
  PlaneParams planes[kMaxStoredPlanes];
  Trace420 trace420;
};

inline bool planeFits420(const PlaneParams &p, uint32_t allocSize) {
  return p.width && p.height && p.bytesPerElement &&
         uint64_t(p.width) * p.bytesPerElement <= p.bytesPerRow &&
         uint64_t(p.bytesPerRow) * p.height <= p.size &&
         uint64_t(p.offset) + p.size <= allocSize;
}

// Only for fresh, zeroed storage. Preserve row padding, plane slack and the info page.
inline bool init420UV(const Surface &s, uint8_t *base, bool enabled, bool hasAddr) {
  if (!enabled || hasAddr || !base || s.pixelFormat != kFourcc420f || s.planeCount != 2)
    return false;
  const PlaneParams &y = s.planes[0], &uv = s.planes[1];
  if (y.bytesPerElement != 1 || uv.bytesPerElement != 2 ||
      !planeFits420(y, s.allocSize) || !planeFits420(uv, s.allocSize)) return false;
  if (uint64_t(y.offset) + y.size > uv.offset && uint64_t(uv.offset) + uv.size > y.offset)
    return false;
  const uint32_t rowBytes = uv.width * 2;  // bounded by bytesPerRow above
  for (uint32_t row = 0; row < uv.height; ++row) {
    uint8_t *dst = base + uv.offset + uint64_t(row) * uv.bytesPerRow;
    for (uint32_t i = 0; i < rowBytes; ++i) dst[i] = 0x80;
  }
  return true;
}

struct PlaneSample420 {
  uint32_t bytes, nonzero, spots, spotNonzero, head;
};

inline PlaneSample420 sample420Plane(const Surface &s, uint32_t index) {
  PlaneSample420 sample = {};
  if (!s.kva || index >= 2 || index >= s.planeCount) return sample;
  const PlaneParams &p = s.planes[index];
  if (!planeFits420(p, s.allocSize)) return sample;
  const uint8_t *src = s.kva + p.offset;
  sample.bytes = p.size < 4096 ? p.size : 4096;
  for (uint32_t i = 0; i < sample.bytes; ++i) {
    const uint8_t value = src[i];
    if (value) ++sample.nonzero;
    if (i < 4) sample.head |= uint32_t(value) << (24 - 8 * i);
  }
  sample.spots = p.height < 16 ? p.height : 16;
  for (uint32_t row = 0; row < sample.spots; ++row)
    if (src[uint64_t(row) * p.bytesPerRow]) ++sample.spotNonzero;
  return sample;
}

struct Bands420 {
  uint8_t y[5];
  uint16_t uv[5];
  uint8_t yMin, yMax;
  uint32_t midNz;
  bool valid;
};

inline Bands420 sample420Bands(const Surface &s) {
  Bands420 b = {};
  if (!s.kva || s.planeCount < 2) return b;
  const PlaneParams &yp = s.planes[0], &uvp = s.planes[1];
  if (!planeFits420(yp, s.allocSize) || !planeFits420(uvp, s.allocSize)) return b;
  if (!yp.width || !yp.height || !uvp.width || !uvp.height ||
      yp.bytesPerElement < 1 || uvp.bytesPerElement < 2)
    return b;
  const uint8_t *yBase = s.kva + yp.offset;
  const uint8_t *uvBase = s.kva + uvp.offset;
  const uint32_t yRows[5] = {0, yp.height / 4, yp.height / 2, (yp.height * 3) / 4, yp.height - 1};
  const uint32_t uRows[5] = {0, uvp.height / 4, uvp.height / 2, (uvp.height * 3) / 4,
                             uvp.height - 1};
  const uint64_t yCol = uint64_t(yp.width / 2) * yp.bytesPerElement;
  const uint64_t uCol = uint64_t(uvp.width / 2) * uvp.bytesPerElement;
  uint8_t lo = 255, hi = 0;
  for (uint32_t i = 0; i < 5; ++i) {
    const uint8_t yv = yBase[uint64_t(yRows[i]) * yp.bytesPerRow + yCol];
    b.y[i] = yv;
    if (yv < lo) lo = yv;
    if (yv > hi) hi = yv;
    const uint8_t *up = uvBase + uint64_t(uRows[i]) * uvp.bytesPerRow + uCol;
    b.uv[i] = uint16_t((uint16_t(up[0]) << 8) | up[1]);
  }
  const uint8_t *midRow = yBase + uint64_t(yp.height / 2) * yp.bytesPerRow;
  for (uint32_t t = 0; t < 16; ++t) {
    const uint32_t x = (t * yp.width) / 16u;
    if (midRow[uint64_t(x) * yp.bytesPerElement]) ++b.midNz;
  }
  b.yMin = lo;
  b.yMax = hi;
  b.valid = true;
  return b;
}

struct BgraBigSample {
  uint32_t s[5];
  uint32_t nz, total;
  bool valid;
};

inline BgraBigSample sampleBgraBig(const Surface &s) {
  BgraBigSample out = {};
  if (!s.kva || s.pixelFormat != 0x42475241u || s.width < 1000u || s.height < 1000u ||
      s.bytesPerElement != 4u)
    return out;
  if (uint64_t(s.bytesPerRow) < uint64_t(s.width) * 4u) return out;
  if (uint64_t(s.height - 1u) * s.bytesPerRow + uint64_t(s.width) * 4u > s.allocSize) return out;
  const uint32_t rows[5] = {0, s.height / 4, s.height / 2, (s.height * 3) / 4, s.height - 1};
  const uint64_t cx = uint64_t(s.width / 2) * 4u;
  for (uint32_t i = 0; i < 5; ++i)
    out.s[i] = get32(s.kva + uint64_t(rows[i]) * s.bytesPerRow + cx);
  for (uint32_t gy = 0; gy < 16; ++gy) {
    const uint32_t y = (gy * s.height) / 16u;
    const uint8_t *row = s.kva + uint64_t(y) * s.bytesPerRow;
    for (uint32_t gx = 0; gx < 16; ++gx) {
      const uint32_t x = (gx * s.width) / 16u;
      if (get32(row + uint64_t(x) * 4u) & 0x00ffffffu) ++out.nz;
      ++out.total;
    }
  }
  out.valid = true;
  return out;
}

inline uint8_t clampU8(int32_t v) {
  return v < 0 ? 0u : (v > 255 ? 255u : uint8_t(v));
}

// True when a sampled >=1000x1000 BGRA surface has broad coverage and non-white content.
inline bool isVividBgraBig(const BgraBigSample &smp) {
  if (!smp.valid || smp.nz < 200u) return false;
  uint32_t colored = 0;
  for (uint32_t i = 0; i < 5u; ++i) {
    const uint32_t b = smp.s[i] & 0xffu;
    const uint32_t g = (smp.s[i] >> 8) & 0xffu;
    const uint32_t r = (smp.s[i] >> 16) & 0xffu;
    if (r < 0xf0u || g < 0xf0u || b < 0xf0u) ++colored;
  }
  return colored >= 2u;
}

// True when a >=1000x1000 420f buffer matches the blank white ATX placeholder.
inline bool isAllWhite420f(const Surface &plan, const uint8_t *base) {
  if (!base || plan.pixelFormat != kFourcc420f || plan.planeCount < 2u ||
      plan.width < 1000u || plan.height < 1000u || plan.allocSize > plan.mapBytes)
    return false;
  Surface view = plan;
  view.kva = const_cast<uint8_t *>(base);
  const Bands420 b = sample420Bands(view);
  if (!b.valid || b.midNz != 16u) return false;
  for (uint32_t i = 0; i < 5u; ++i) {
    const uint8_t cb = uint8_t(b.uv[i] >> 8);
    const uint8_t cr = uint8_t(b.uv[i] & 0xffu);
    if (b.y[i] < 0xfeu || cb < 0x7eu || cb > 0x82u || cr < 0x7eu || cr > 0x82u)
      return false;
  }
  return true;
}

// Nearest downsample of a >=1000x1000 BGRA surface into a dim x dim BGRA buffer.
inline bool downsampleBgraSquare(const Surface &src, uint8_t *dst, uint32_t dim) {
  if (!src.kva || !dst || dim < 2u || src.pixelFormat != 0x42475241u ||
      src.bytesPerElement != 4u || src.width < 2u || src.height < 2u)
    return false;
  if (uint64_t(src.bytesPerRow) < uint64_t(src.width) * 4u) return false;
  if (uint64_t(src.height - 1u) * src.bytesPerRow + uint64_t(src.width) * 4u > src.allocSize)
    return false;
  for (uint32_t dy = 0; dy < dim; ++dy) {
    const uint32_t sy = uint32_t((uint64_t(dy) * src.height) / dim);
    const uint8_t *sr = src.kva + uint64_t(sy) * src.bytesPerRow;
    uint8_t *dr = dst + uint64_t(dy) * dim * 4u;
    for (uint32_t dx = 0; dx < dim; ++dx) {
      const uint32_t sx = uint32_t((uint64_t(dx) * src.width) / dim);
      copyBytes(dr + dx * 4u, sr + sx * 4u, 4u);
    }
  }
  return true;
}

// Integer BT.601 full-range bilinear BGRA -> biplanar 420f conversion.
// Overwrites only pixel bytes inside planes[0] (Y) and planes[1] (CbCr).
inline bool fill420fFromBgraBilinear(const uint8_t *bgra, uint32_t sw, uint32_t sh,
                                     uint32_t sStride, const Surface &plan, uint8_t *base) {
  if (!bgra || !base || sw < 2u || sh < 2u || sStride < sw * 4u ||
      plan.pixelFormat != kFourcc420f || plan.planeCount < 2u ||
      plan.allocSize > plan.mapBytes)
    return false;
  const PlaneParams &yp = plan.planes[0], &uvp = plan.planes[1];
  if (!planeFits420(yp, plan.allocSize) || !planeFits420(uvp, plan.allocSize)) return false;
  if (yp.width < 2u || yp.height < 2u || uvp.width < 1u || uvp.height < 1u ||
      yp.bytesPerElement < 1u || uvp.bytesPerElement < 2u)
    return false;
  auto sampleBgra = [&](uint32_t u16, uint32_t v16, int32_t &r, int32_t &g, int32_t &b) {
    uint32_t x0 = u16 >> 16, y0 = v16 >> 16;
    if (x0 >= sw) x0 = sw - 1u;
    if (y0 >= sh) y0 = sh - 1u;
    const uint32_t x1 = (x0 + 1u < sw) ? x0 + 1u : x0;
    const uint32_t y1 = (y0 + 1u < sh) ? y0 + 1u : y0;
    const uint32_t fx = (u16 >> 8) & 0xffu;
    const uint32_t fy = (v16 >> 8) & 0xffu;
    const uint32_t w00 = (256u - fx) * (256u - fy);
    const uint32_t w10 = fx * (256u - fy);
    const uint32_t w01 = (256u - fx) * fy;
    const uint32_t w11 = fx * fy;
    const uint8_t *p00 = bgra + uint64_t(y0) * sStride + uint64_t(x0) * 4u;
    const uint8_t *p10 = bgra + uint64_t(y0) * sStride + uint64_t(x1) * 4u;
    const uint8_t *p01 = bgra + uint64_t(y1) * sStride + uint64_t(x0) * 4u;
    const uint8_t *p11 = bgra + uint64_t(y1) * sStride + uint64_t(x1) * 4u;
    b = int32_t((w00 * p00[0] + w10 * p10[0] + w01 * p01[0] + w11 * p11[0] + 32768u) >> 16);
    g = int32_t((w00 * p00[1] + w10 * p10[1] + w01 * p01[1] + w11 * p11[1] + 32768u) >> 16);
    r = int32_t((w00 * p00[2] + w10 * p10[2] + w01 * p01[2] + w11 * p11[2] + 32768u) >> 16);
  };

  uint8_t *yBase = base + yp.offset;
  uint8_t *uvBase = base + uvp.offset;
  const uint32_t yStepX = uint32_t((uint64_t(sw - 1u) << 16) / (yp.width - 1u));
  const uint32_t yStepY = uint32_t((uint64_t(sh - 1u) << 16) / (yp.height - 1u));
  for (uint32_t y = 0; y < yp.height; ++y) {
    const uint32_t v16 = y * yStepY;
    uint8_t *row = yBase + uint64_t(y) * yp.bytesPerRow;
    for (uint32_t x = 0; x < yp.width; ++x) {
      int32_t r = 0, g = 0, b = 0;
      sampleBgra(x * yStepX, v16, r, g, b);
      row[uint64_t(x) * yp.bytesPerElement] =
          clampU8((77 * r + 150 * g + 29 * b + 128) >> 8);
    }
  }
  const uint32_t uStepX = (uvp.width > 1u)
                              ? uint32_t((uint64_t(sw - 1u) << 16) / (uvp.width - 1u))
                              : 0u;
  const uint32_t uStepY = (uvp.height > 1u)
                              ? uint32_t((uint64_t(sh - 1u) << 16) / (uvp.height - 1u))
                              : 0u;
  for (uint32_t y = 0; y < uvp.height; ++y) {
    const uint32_t v16 = y * uStepY;
    uint8_t *row = uvBase + uint64_t(y) * uvp.bytesPerRow;
    for (uint32_t x = 0; x < uvp.width; ++x) {
      int32_t r = 0, g = 0, b = 0;
      sampleBgra(x * uStepX, v16, r, g, b);
      uint8_t *dst = row + uint64_t(x) * uvp.bytesPerElement;
      dst[0] = clampU8(((-43 * r - 85 * g + 128 * b + 128) >> 8) + 128);
      dst[1] = clampU8(((128 * r - 107 * g - 21 * b + 128) >> 8) + 128);
    }
  }
  return true;
}

// Planar path (in.planeCount > 0). Every product is formed in 64 bits, so a
// hostile width/height/stride/size cannot wrap a 32-bit intermediate.
inline Err layoutPlanes(const CreateParams &in, Surface &s) {
  if (in.planeCount == 0 || in.planeCount > kMaxStoredPlanes) return ErrBounds;
  if (in.width == 0 || in.height == 0) return ErrArg;
  if (in.width > kMaxDim || in.height > kMaxDim) return ErrBounds;
  if (in.bytesPerElement > kMaxBytesPerElement) return ErrBounds;

  uint64_t runningEnd = 0;   // end of the highest plane placed so far
  uint64_t maxPlaneEnd = 0;  // end of the highest plane, explicit or stacked
  for (uint32_t i = 0; i < in.planeCount; ++i) {
    const PlaneParams &src = in.planes[i];
    PlaneParams &dst = s.planes[i];
    if (src.width == 0 || src.height == 0) return ErrArg;
    if (src.width > kMaxDim || src.height > kMaxDim) return ErrBounds;
    const uint64_t bpe = src.bytesPerElement ? src.bytesPerElement : 1;
    if (bpe > kMaxBytesPerElement) return ErrBounds;
    const uint8_t ew = src.elementWidth ? src.elementWidth : 1;
    const uint8_t eh = src.elementHeight ? src.elementHeight : 1;
    const uint64_t minRow = uint64_t(src.width) * bpe;
    uint64_t bpr = src.bytesPerRow;
    if (bpr == 0) bpr = align16(minRow);
    if (bpr < minRow || bpr > kMaxBytesPerRow) return ErrBounds;
    const uint64_t minSize = bpr * src.height;
    const uint64_t size = src.size ? src.size : minSize;
    if (size < minSize) return ErrBounds;
    // offset 0 on planes 1..n means "stack after the previous plane"; plane 0
    // starts at 0 either way.
    uint64_t offset = src.offset;
    if (offset == 0 && i > 0) offset = align16(runningEnd);
    const uint64_t end = offset + size;
    if (end > kMaxAllocBytes) return ErrBounds;
    if (end > runningEnd) runningEnd = end;
    if (end > maxPlaneEnd) maxPlaneEnd = end;
    dst.width = src.width;
    dst.height = src.height;
    dst.bytesPerElement = uint32_t(bpe);
    dst.bytesPerRow = uint32_t(bpr);
    dst.offset = uint32_t(offset);
    dst.size = uint32_t(size);
    dst.elementWidth = ew;
    dst.elementHeight = eh;
  }

  // Top-level geometry: 0 means "take it from plane 0". The surface's own
  // stride still bounds the allocation, so a top-level row wider than every
  // plane is honoured (and charged for).
  const uint32_t topBpe = in.bytesPerElement ? in.bytesPerElement : s.planes[0].bytesPerElement;
  if (topBpe == 0 || topBpe > kMaxBytesPerElement) return ErrBounds;
  const uint64_t topMinRow = uint64_t(in.width) * topBpe;
  const uint64_t topBpr = in.bytesPerRow ? in.bytesPerRow : s.planes[0].bytesPerRow;
  if (topBpr < topMinRow || topBpr > kMaxBytesPerRow) return ErrBounds;
  const uint64_t topNeed = topBpr * in.height;
  const uint64_t need = topNeed > maxPlaneEnd ? topNeed : maxPlaneEnd;
  uint64_t alloc = in.allocSize;
  if (alloc == 0) alloc = roundPage(need);
  if (alloc < need || alloc > kMaxAllocBytes) return ErrBounds;

  s.width = in.width;
  s.height = in.height;
  s.bytesPerElement = topBpe;
  s.bytesPerRow = uint32_t(topBpr);
  s.pixelFormat = in.pixelFormat;
  s.allocSize = uint32_t(alloc);
  s.cacheMode = in.cacheMode;
  s.infoOffset = uint32_t(roundPage(alloc));
  s.mapBytes = uint64_t(s.infoOffset) + kPage;
  s.planeCount = in.planeCount;
  return Ok;
}

inline Err layout(const CreateParams &in, Surface &s) {
  s.planeCount = 0;
  for (uint32_t i = 0; i < kMaxStoredPlanes; ++i) clearPlaneParams(s.planes[i]);
  if (in.planeCount > 0) return layoutPlanes(in, s);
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
  // Bi-planar fallback: a single-plane '420f'/'420v' still needs a Y plane and
  // an interleaved UV plane for the framework. Only when the caller's
  // allocation already covers both; otherwise the surface stays single-plane.
  if (in.pixelFormat == kFourcc420f || in.pixelFormat == kFourcc420v) {
    const uint64_t yW = s.width, yH = s.height;
    const uint64_t yBpr = align16(yW);
    const uint64_t ySz = yBpr * yH;
    const uint64_t uvW = (yW + 1) / 2, uvH = (yH + 1) / 2;
    const uint64_t uvBpr = align16(uvW * 2);
    const uint64_t uvOff = align16(ySz);
    const uint64_t uvSz = uvBpr * uvH;
    if (s.allocSize >= uvOff + uvSz) {
      s.planes[0].width = uint32_t(yW);
      s.planes[0].height = uint32_t(yH);
      s.planes[0].bytesPerElement = 1;
      s.planes[0].bytesPerRow = uint32_t(yBpr);
      s.planes[0].offset = 0;
      s.planes[0].size = uint32_t(ySz);
      s.planes[0].elementWidth = 1;
      s.planes[0].elementHeight = 1;
      s.planes[1].width = uint32_t(uvW);
      s.planes[1].height = uint32_t(uvH);
      s.planes[1].bytesPerElement = 2;
      s.planes[1].bytesPerRow = uint32_t(uvBpr);
      s.planes[1].offset = uint32_t(uvOff);
      s.planes[1].size = uint32_t(uvSz);
      s.planes[1].elementWidth = 1;
      s.planes[1].elementHeight = 1;
      s.planeCount = 2;
    }
  }
  return Ok;
}

// Only the uncompressed ImageIO ATX path has snapshot semantics here.
// A client VA is transient. Never publish it in a Surface or a reply.
inline Err planATX(const CreateParams &p, uint64_t addr, uint64_t limit, Surface &s) {
  if (!p.hasAddr || !addr || (addr & (kPage - 1)) || !p.allocSize ||
      addr >= limit || p.allocSize > limit - addr) return ErrArg;
  if (p.pixelFormat != kFourcc420f || p.planeCount != 2) return ErrSelector;
  const Err e = layout(p, s);
  if (e != Ok) return e;
  const PlaneParams &y = s.planes[0], &uv = s.planes[1];
  if (!p.planes[1].offset || !p.planes[0].size || !p.planes[1].size ||
      y.elementWidth != 1 || y.elementHeight != 1 || uv.elementWidth != 1 || uv.elementHeight != 1 ||
      !planeFits420(y, s.allocSize) || !planeFits420(uv, s.allocSize) ||
      y.width != s.width || y.height != s.height || y.bytesPerElement != 1 ||
      s.bytesPerElement != 1 || s.bytesPerRow != y.bytesPerRow ||
      uv.width != (s.width + 1) / 2 || uv.height != (s.height + 1) / 2 || uv.bytesPerElement != 2 ||
      y.offset != 256 || (uv.offset & 255) || uint64_t(y.offset) + y.size + 24 > uv.offset ||
      uint64_t(uv.offset) + uv.size + 8 != s.allocSize) return ErrBounds;
  return Ok;
}

// Requires a successful planATX and a private, zeroed destination. Validate
// the complete declared range in one read, then expose only active pixels.
template <typename Read>
inline Err snapshotATX(const Surface &s, uint64_t addr, uint8_t *dst, uint64_t capacity, Read read) {
  if (!dst || capacity < s.mapBytes || s.allocSize > s.infoOffset) return ErrBounds;
  if (!read(addr, dst, s.allocSize)) return ErrState;
  const PlaneParams &y = s.planes[0], &uv = s.planes[1];
  if (get64(dst) != 0x0a1a0a0d4c504141ull ||               // AAPL signature
      get64(dst + 8) != 0x4441454800000054ull ||           // HEAD
      get64(dst + y.offset - 20) != 0x414d554c66303234ull ||   // 420fLUMA
      get64(dst + uv.offset - 20) != 0x4d52484366303234ull ||  // 420fCHRM
      get64(dst + s.allocSize - 8) != 0x20444e4500000000ull) return ErrSelector;
  uint32_t end = 0;
  for (uint32_t i = 0; i < 2; ++i) {
    const PlaneParams &plane = s.planes[i];
    for (uint32_t row = 0; row < plane.height; ++row) {
      const uint32_t start = plane.offset + row * plane.bytesPerRow;
      zeroBytes(dst + end, start - end);
      end = start + plane.width * plane.bytesPerElement;
    }
  }
  zeroBytes(dst + end, s.allocSize - end);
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

  // Charge pending copies to the same budget without exposing an id.
  bool reserveImport(uint64_t bytes) {
    if (!bytes || bytes > kMaxTotalBytes - totalBytes_) return false;
    totalBytes_ += bytes;
    return true;
  }
  void cancelImport(uint64_t bytes) { totalBytes_ -= bytes; }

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
    tmp.valuesSeed = 1;
    tmp.valuesSerializedSize = sizeof(kEmptyDictBinary);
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

  Err setYCbCrMatrix(uint32_t id, uint32_t matrix) {
    Surface *s = find(id);
    if (!s) return ErrUnknown;
    s->yCbCrMatrix = matrix;
    writeInfo(*s);
    return Ok;
  }

  Err updateValuesMeta(uint32_t id, uint32_t serializedBytes, uint32_t *newSeedOut) {
    Surface *s = find(id);
    if (!s) return ErrUnknown;
    ++s->valuesSeed;
    if (s->valuesSeed == 0) s->valuesSeed = 1;
    s->valuesSerializedSize = serializedBytes ? serializedBytes : uint32_t(sizeof(kEmptyDictBinary));
    writeInfo(*s);
    if (newSeedOut) *newSeedOut = s->valuesSeed;
    return Ok;
  }

  Err getValuesSeed(uint32_t id, uint32_t *seedOut) const {
    if (!seedOut) return ErrArg;
    const Surface *s = find(id);
    if (!s) return ErrUnknown;
    *seedOut = s->valuesSeed;
    return Ok;
  }

  Err setBulkAttachments(const uint8_t *in, uint32_t len, uint32_t *idOut = nullptr) {
    if (!in || len != kBulkAttachBytes) return ErrShape;
    const uint64_t size = get64(in + kBulkAttachSizeOff);
    const uint64_t mask = get64(in + kBulkAttachMaskOff);
    const uint32_t id = get32(in + kBulkAttachIdOff);
    if (idOut) *idOut = id;
    if (size > info::bulkAttachmentsBytes) return ErrBounds;
    Surface *s = find(id);
    if (!s) return ErrUnknown;
    static const struct {
      uint8_t off;
      uint8_t width;
    } kFields[14] = {
        {0x00, 0x20}, {0x20, 0x10}, {0x30, 0x08}, {0x38, 0x01}, {0x39, 0x01},
        {0x3a, 0x01}, {0x3b, 0x01}, {0x3c, 0x01}, {0x3d, 0x01}, {0x3e, 0x01},
        {0x3f, 0x01}, {0x40, 0x18}, {0x58, 0x04}, {0x5c, 0x08},
    };
    for (uint32_t b = 0; b < 14; ++b) {
      if (((mask >> b) & 1ull) == 0) continue;
      const uint32_t off = kFields[b].off;
      const uint32_t width = kFields[b].width;
      if (uint64_t(off) + width <= size) copyBytes(s->bulkAttachments + off, in + off, width);
    }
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
    put32(out + off::planeCount, s->planeCount);
    put16(out + off::bytesPerElement, s->bytesPerElement);
    out[off::elementWidth] = 1;
    out[off::elementHeight] = 1;
    put32(out + off::cacheMode, s->cacheMode);
    if (s->planeCount == 0) {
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
    const uint32_t planes = s->planeCount > kMaxPlanes ? kMaxPlanes : s->planeCount;
    for (uint32_t i = 0; i < planes; ++i) {
      const PlaneParams &pl = s->planes[i];
      uint8_t *p = out + off::plane0 + i * kPlaneBytes;
      put32(p + off::plane::width, pl.width);
      put32(p + off::plane::height, pl.height);
      put32(p + off::plane::offset, pl.offset);
      put32(p + off::plane::bytesPerRow, pl.bytesPerRow);
      put32(p + off::plane::size, pl.size);
      put16(p + off::plane::bytesPerElement, pl.bytesPerElement);
      p[off::plane::elementWidth] = pl.elementWidth;
      p[off::plane::elementHeight] = pl.elementHeight;
      put32(p + off::plane::componentCount, 1);
      p[off::plane::compressed] = 0;
    }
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
    s.valuesSeed = s.valuesSerializedSize = s.yCbCrMatrix = 0;
    zeroBytes(s.bulkAttachments, info::bulkAttachmentsBytes);
    // EDR factor 0.0 for every new surface (M7 v38). QuartzCore computes the
    // factor of a surface as float(u32 @+0x5c) / float(u32 @+0x60) read from
    // this area of the lock result, and keeps 1.0 when +0x60 is 0. A
    // CA::Render::Update always carries 0.0, so 0 over 0 (factor 1.0) made
    // IOMFBDisplay::begin_update discard every page surface. Selector 0x1a
    // field 13 ({0x5c, 8}) still overwrites both words.
    put32(s.bulkAttachments + 0x5c, 0);
    put32(s.bulkAttachments + 0x60, 1);
    s.kva = nullptr;
    s.kernelOwned = false;
    s.trace420 = {};
    s.planeCount = 0;
    for (uint32_t i = 0; i < kMaxStoredPlanes; ++i) clearPlaneParams(s.planes[i]);
  }

  static void writeInfo(Surface &s) {
    if (!s.kva) return;
    uint8_t *p = s.kva + s.infoOffset;
    put64(p + info::registryID, s.id);
    put32(p + info::seed, s.seed);
    put32(p + info::useCount, s.useCount);
    put32(p + info::valuesSeed, s.valuesSeed);
    put32(p + info::yCbCrMatrix, s.yCbCrMatrix);
    put32(p + info::valuesSerializedSize, s.valuesSerializedSize);
    p[info::displayable] = 1;
    p[info::sysMemOnly] = 1;
    copyBytes(p + info::bulkAttachments, s.bulkAttachments, info::bulkAttachmentsBytes);
  }

  Surface s_[kMaxSurfaces];
  uint32_t nextId_;
  uint64_t totalBytes_;
};

}  // namespace iosurfacecore

#endif  // QCOMIOSURFACE_IOSURFACECORE_H
