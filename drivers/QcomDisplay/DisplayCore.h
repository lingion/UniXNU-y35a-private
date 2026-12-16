// SPDX-License-Identifier: BSD-2-Clause-Patent
// DisplayCore — pure, host-testable core of the Y35A Phase-2
// IOMobileFramebuffer shell. No IOKit here: the kernel shell
// (NativeDisplay.cpp) and the host suite (Test/display_host.cpp) run this
// exact code.
//
// ABI facts (selectors, scalar counts, SwapEnd struct size) were extracted
// from the 16G102 IOMobileFramebuffer.framework (dyld cache, sha256
// ee9d6b3c...214) by resolving IOConnectCall* call sites; see
// drafts/docs/IOMFB-16G102-ABI.md. The INTERNAL layout of the 0x278-byte
// SwapEnd transaction is NOT reversed: it is validated by size only.
//
// Retained framebuffer facts: scripts/y35a/boot_layout.py Y35A_SPLASH
// (0x83200000, 720x1280, stride 2160, 24bpp, format 0x2243f) and
// SPLASH_WINDOW (0x83200000..0x83E48000).
//
// Dialect: must compile as host C++17 and kernel gnu++14/gnu++17 (no
// exceptions, no RTTI, no std library, no C++17-only syntax).
#ifndef QCOMDISPLAY_DISPLAYCORE_H
#define QCOMDISPLAY_DISPLAYCORE_H

#include <stdint.h>

namespace displaycore {

constexpr uint64_t kSplashBase = 0x83200000ull;
constexpr uint64_t kWindowEnd = 0x83E48000ull;
constexpr uint32_t kWidth = 720;
constexpr uint32_t kHeight = 1280;
constexpr uint32_t kStride = 2160;
constexpr uint32_t kDepth = 24;
constexpr uint32_t kFormat = 0x2243f;  // lk2nd r8g8b8
constexpr uint64_t kSize = uint64_t(kStride) * kHeight;
static_assert(kSize == 0x2A3000ull, "retained splash size");
static_assert(kSplashBase + kSize <= kWindowEnd, "splash inside window");

// 16G102 user-client selectors (IOMobileFramebuffer.framework kern_*).
enum Selector : uint32_t {
  kSelGetLayerDefaultSurface = 3,
  kSelSwapBegin = 4,
  kSelSwapEnd = 5,
  kSelSwapWait = 6,
  kSelGetID = 7,
  kSelGetDisplaySize = 8,
  kSelIsMainDisplay = 18,
  kSelSwapSignal = 20,
  kSelSwapCancel = 52,
  kSelSetCanvasSize = 53,
  kSelNotifications = 72,
};
constexpr uint32_t kSwapEndStructBytes = 0x278;

struct MethodShape {
  uint32_t sel;
  int32_t scalarIn;   // exact count, -1 = any
  int32_t scalarOut;  // minimum capacity, -1 = any
  int32_t structIn;   // exact bytes
};
// Counts read from the framework call sites (w3 input count, output count
// stored to the stack before the call). Unlisted selectors fail closed.
constexpr MethodShape kMethods[] = {
    {kSelGetLayerDefaultSurface, 2, 1, 0},
    {kSelSwapBegin, 0, 1, 0},
    {kSelSwapEnd, 0, 0, int32_t(kSwapEndStructBytes)},
    {kSelSwapWait, 3, 0, 0},
    {kSelGetID, 0, 1, 0},
    {kSelGetDisplaySize, 0, 2, 0},
    {kSelIsMainDisplay, 0, 1, 0},
    {kSelSwapSignal, -1, -1, 0},
    {kSelSwapCancel, -1, -1, 0},
    {kSelSetCanvasSize, -1, -1, 0},
    {kSelNotifications, -1, -1, 0},
};

enum Err : uint32_t {
  Ok = 0,
  ErrArg = 1,
  ErrBounds = 2,
  ErrState = 3,
  ErrSelector = 4,
  ErrShape = 5,
};

inline bool validateGeometry(uint64_t base, uint32_t w, uint32_t h,
                             uint32_t stride, uint32_t depth) {
  if (depth != kDepth || w != kWidth || h != kHeight || stride != kStride)
    return false;
  if (base % 4096) return false;
  const uint64_t end = base + uint64_t(stride) * h;
  return base >= kSplashBase && end > base && end <= kWindowEnd;
}

struct Rect {
  uint32_t x, y, w, h;
};

// Non-empty and fully inside [0,W)x[0,H); overflow-safe.
inline bool rectInside(const Rect &r, uint32_t W, uint32_t H) {
  return r.w && r.h && r.x <= W && r.w <= W - r.x && r.y <= H &&
         r.h <= H - r.y;
}

enum class Order : uint8_t { RGB, BGR };  // byte order of the 24bpp store

struct Fb {  // 24bpp packed destination
  uint8_t *px;
  uint64_t bytes;
  uint32_t w, h, stride;
  Order order;
};

struct Src {  // 32bpp BGRA (little-endian ARGB8888, IOSurface 'BGRA')
  const uint8_t *px;
  uint64_t bytes;
  uint32_t w, h, stride;
};

inline bool fbSane(const Fb &f) {
  return f.px && f.stride >= uint64_t(f.w) * 3 &&
         uint64_t(f.stride) * f.h <= f.bytes;
}
inline bool srcSane(const Src &s) {
  return s.px && s.stride >= uint64_t(s.w) * 4 &&
         uint64_t(s.stride) * s.h <= s.bytes;
}

// BGRA32 rect -> 24bpp at (dx,dy). Fail-closed: nothing is written unless
// every byte touched is proven in bounds first.
inline uint32_t blitBGRA(const Src &s, const Rect &src, Fb &f, uint32_t dx,
                         uint32_t dy) {
  if (!s.px || !f.px) return ErrArg;
  if (!srcSane(s) || !fbSane(f)) return ErrBounds;
  if (!rectInside(src, s.w, s.h)) return ErrBounds;
  const Rect d = {dx, dy, src.w, src.h};
  if (!rectInside(d, f.w, f.h)) return ErrBounds;
  for (uint32_t y = 0; y < src.h; ++y) {
    const uint8_t *sp =
        s.px + uint64_t(src.y + y) * s.stride + uint64_t(src.x) * 4;
    uint8_t *dp = f.px + uint64_t(dy + y) * f.stride + uint64_t(dx) * 3;
    for (uint32_t x = 0; x < src.w; ++x, sp += 4, dp += 3) {
      const uint8_t b = sp[0], g = sp[1], r = sp[2];
      if (f.order == Order::RGB) {
        dp[0] = r; dp[1] = g; dp[2] = b;
      } else {
        dp[0] = b; dp[1] = g; dp[2] = r;
      }
    }
  }
  return Ok;
}

// 24bpp rect -> tightly packed BGRA32 (alpha 0xff): readback/default surface.
inline uint32_t readBGRA(const Fb &f, const Rect &r, uint8_t *out,
                         uint64_t outBytes) {
  if (!f.px || !out) return ErrArg;
  if (!fbSane(f) || !rectInside(r, f.w, f.h)) return ErrBounds;
  if (uint64_t(r.w) * r.h * 4 > outBytes) return ErrBounds;
  for (uint32_t y = 0; y < r.h; ++y) {
    const uint8_t *sp = f.px + uint64_t(r.y + y) * f.stride + uint64_t(r.x) * 3;
    for (uint32_t x = 0; x < r.w; ++x, sp += 3, out += 4) {
      const bool rgb = f.order == Order::RGB;
      out[0] = rgb ? sp[2] : sp[0];
      out[1] = sp[1];
      out[2] = rgb ? sp[0] : sp[2];
      out[3] = 0xff;
    }
  }
  return Ok;
}

struct Layer {
  bool set;
  Src src;
  Rect rect;
  uint32_t dx, dy;
};

// Single-client swap state machine: Begin -> [SetLayer] -> End | Cancel.
struct Session {
  uint32_t nextId = 1;
  uint32_t active = 0;
  uint32_t completed = 0;
  uint32_t swaps = 0;     // successful SwapEnds
  uint32_t rejected = 0;  // fail-closed rejections
  Layer layer = {};

  uint32_t swapBegin(uint64_t &id) {
    if (active) { ++rejected; return ErrState; }
    active = nextId++;
    if (!nextId) nextId = 1;
    id = active;
    return Ok;
  }
  uint32_t setLayer(uint64_t id, const Src &s, const Rect &r, uint32_t dx,
                    uint32_t dy) {
    if (!active || id != active) { ++rejected; return ErrState; }
    if (!srcSane(s) || !rectInside(r, s.w, s.h)) { ++rejected; return ErrBounds; }
    layer.set = true; layer.src = s; layer.rect = r; layer.dx = dx; layer.dy = dy;
    return Ok;
  }
  uint32_t swapEnd(uint32_t structBytes, Fb *fb) {
    if (!active) { ++rejected; return ErrState; }
    if (structBytes != kSwapEndStructBytes) { ++rejected; return ErrShape; }
    uint32_t rc = Ok;
    if (layer.set && fb) rc = blitBGRA(layer.src, layer.rect, *fb, layer.dx, layer.dy);
    layer.set = false;
    completed = active;
    active = 0;
    if (rc == Ok) ++swaps; else ++rejected;
    return rc;
  }
  uint32_t swapCancel() {
    layer.set = false;
    active = 0;
    return Ok;
  }
};

struct Call {
  uint32_t sel;
  const uint64_t *in;
  uint32_t nIn;
  uint64_t *out;
  uint32_t *nOut;  // in: capacity, out: produced
  const void *st;
  uint32_t stBytes;
};

inline uint32_t checkShape(const Call &c) {
  const MethodShape *m = nullptr;
  for (const MethodShape &k : kMethods)
    if (k.sel == c.sel) { m = &k; break; }
  if (!m) return ErrSelector;
  if (m->scalarIn >= 0 && c.nIn != uint32_t(m->scalarIn)) return ErrShape;
  if (c.nIn && !c.in) return ErrArg;
  if (m->scalarOut > 0 && (!c.nOut || !c.out || *c.nOut < uint32_t(m->scalarOut)))
    return ErrShape;
  if (c.stBytes != uint32_t(m->structIn)) return ErrShape;
  if (c.stBytes && !c.st) return ErrArg;
  return Ok;
}

inline void produce(const Call &c, uint32_t n) {
  if (c.nOut) *c.nOut = n;
}

// Kernel and host share this dispatcher verbatim.
inline uint32_t dispatch(Session &s, Fb *fb, const Call &c) {
  const uint32_t rc = checkShape(c);
  if (rc != Ok) { ++s.rejected; return rc; }
  switch (c.sel) {
    case kSelGetDisplaySize:
      c.out[0] = kWidth; c.out[1] = kHeight; produce(c, 2); return Ok;
    case kSelGetID:
      c.out[0] = 0; produce(c, 1); return Ok;
    case kSelIsMainDisplay:
      c.out[0] = 1; produce(c, 1); return Ok;
    case kSelGetLayerDefaultSurface:
      c.out[0] = 0; produce(c, 1); return Ok;  // no IOSurface yet: id 0
    case kSelSwapBegin: {
      uint64_t id = 0;
      const uint32_t r = s.swapBegin(id);
      if (r != Ok) return r;
      c.out[0] = id; produce(c, 1); return Ok;
    }
    case kSelSwapEnd:
      produce(c, 0); return s.swapEnd(c.stBytes, fb);
    case kSelSwapCancel:
      produce(c, 0); return s.swapCancel();
    default:  // SwapWait (copy is synchronous), Signal, SetCanvasSize, notify
      produce(c, 0); return Ok;
  }
}

}  // namespace displaycore

#endif  // QCOMDISPLAY_DISPLAYCORE_H
