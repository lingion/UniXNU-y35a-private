// SPDX-License-Identifier: BSD-2-Clause-Patent
// DisplayCore — pure, host-testable core of the Y35A Phase-2
// IOMobileFramebuffer shell. No IOKit here: the kernel shell
// (NativeDisplay.cpp) and the host suite (Test/display_host.cpp) run this
// exact code.
//
// ABI facts (selectors, scalar counts, SwapEnd struct size) were extracted
// from the 16G102 IOMobileFramebuffer.framework (dyld cache, sha256
// ee9d6b3c...214) by resolving IOConnectCall* call sites; see
// docs/IOMFB-16G102-ABI.md. The SwapEnd (sel 5) 0x278-byte transaction
// layout used below is the W8-2 recovery (W8-2-DSC-GRAPHICS-KEYSTORE-AUDIT
// §2, offsets taken from store instructions in kern_SwapSetLayer/SwapBegin):
//   0x40 swap_id, 0x44 surface_ids[3], 0x50 dst_rects[3] {x,y,w,h} i32,
//   0x80 valid[3], 0x98 src_rects[3] {x,y,w,h} i32, 0xc8 enable_mask,
//   0xd8 transform[3]. Every other byte is ignored (W8-2 rule 4).
// The struct carries no pointers; nothing in it is ever dereferenced.
//
// Surface pixels come through SurfaceResolver, a plain function pointer +
// context. QcomDisplay has NO compile dependency on QcomIOSurface: the
// surface provider registers itself at runtime. A null resolver, unknown
// id or insane surface drops the layer (safe no-op).
//
// Retained framebuffer facts: scripts/y35a/boot_layout.py Y35A_SPLASH
// (0x83200000, 720x1280, stride 2160, 24bpp, format 0x2243f) and
// SPLASH_WINDOW (0x83200000..0x83E48000).
//
// Dialect: must compile as host C++11/14/17 and kernel gnu++14/gnu++17 (no
// exceptions, no RTTI, no std library, no C++17-only syntax).
#ifndef QCOMDISPLAY_DISPLAYCORE_H
#define QCOMDISPLAY_DISPLAYCORE_H

#include <stdint.h>

// v143: default-off backlight-PWM RO + lock/wake bridge. Pure header,
// no IOKit, same dialect constraint as the rest of this file.
#include "BacklightPwmDswBridge.h"

namespace displaycore {

constexpr uint64_t kSplashBase = 0x83200000ull;
constexpr uint64_t kWindowEnd = 0x83E48000ull;
constexpr uint32_t kWidth = 720;
constexpr uint32_t kHeight = 1280;
constexpr uint32_t kPhysWidth = kWidth;
constexpr uint32_t kPhysHeight = kHeight;
constexpr uint32_t kCanvasWidth = 1008;
constexpr uint32_t kCanvasHeight = 1792;
// v115: mode 2, iPhone7,2/8,1 native Retina 750x1334 (@2x, 375x667pt). Width
// and height scale up from the 720x1280 panel by slightly different ratios
// (750/720 = 25/24, 1334/1280 = 667/640), so unlike kCanvasWidth/kCanvasHeight
// (both 7/5) this mode has no single shared physToLogical/logicalToPhysStart
// pair; see physToLogicalX2/Y2 below.
constexpr uint32_t kCanvasWidth2 = 750;
constexpr uint32_t kCanvasHeight2 = 1334;
constexpr uint32_t kStride = 2160;

// Shared with drivers/QcomTouch/RmiCore.h::physToLogical (keep in sync).
// Physical index p -> logical index (0->0, 360->504, 719->1007, 1279->1791).
constexpr uint32_t physToLogical(uint32_t p) { return (7u * p + 2u) / 5u; }
// Inverse boundary: smallest physical p with physToLogical(p) >= L.
constexpr uint32_t logicalToPhysStart(uint32_t L) { return (5u * L + 4u) / 7u; }

// v115 mode 2: separate per-axis mapping (kCanvasWidth2/kCanvasHeight2 are
// NOT a uniform 7:5 scale of kWidth/kHeight). Same round-to-nearest integer
// form as physToLogical/logicalToPhysStart (num/den reduced, c = den/2),
// re-derived here for num/den = 25/24 (x) and 667/640 (y):
//   x: 750/720 = 25/24, c = 24/2 = 12; y: 1334/1280 = 667/640, c = 640/2 = 320.
// Shared with drivers/QcomTouch/NativeHidDigitizer.cpp (keep in sync).
constexpr uint32_t physToLogicalX2(uint32_t p) { return (25u * p + 12u) / 24u; }
constexpr uint32_t physToLogicalY2(uint32_t p) { return (667u * p + 320u) / 640u; }
// Inverse boundaries, same derivation as logicalToPhysStart.
constexpr uint32_t logicalToPhysStartX2(uint32_t L) { return (24u * L + 12u) / 25u; }
constexpr uint32_t logicalToPhysStartY2(uint32_t L) { return (640u * L + 346u) / 667u; }

// v115: cw/ch for a y35a_logical_canvas mode (0 native, 1 = 1008x1792,
// 2 = 750x1334). Any other value is treated as mode 0 by the caller before
// this is reached (NativeDisplay.cpp / Session::canvasMode).
inline void canvasDimsForMode(uint32_t mode, uint32_t &cw, uint32_t &ch) {
  if (mode == 2) { cw = kCanvasWidth2; ch = kCanvasHeight2; }
  else if (mode == 1) { cw = kCanvasWidth; ch = kCanvasHeight; }
  else { cw = kWidth; ch = kHeight; }
}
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
  kSelRequestPowerChange = 12,
  kSelEnableStatistics = 13,
  kSelSetFlags = 14,
  kSelSetDebugFlags = 15,
  kSelSetGammaTable = 17,       // struct-in 0xc0c, 0 scalars (kern_SetGammaTable)
  kSelIsMainDisplay = 18,
  kSelSetWhiteOnBlackMode = 19,  // 1 scalar in (kern_SetWhiteOnBlackMode)
  kSelSwapSignal = 20,
  kSelSetDisplayDevice = 22,
  // kSelGetGammaTable (27) is INTENTIONALLY unlisted: it answers with a
  // 0xc0c-byte structureOutput blob (257x3 u32 gamma) whose contents cannot
  // be validated here; a fabricated table could be echoed back by the client
  // into SetGammaTable and applied to real colour. Stays ErrSelector.
  kSelGetDotPitch = 28,          // 0 in, 1 scalar out (kern_GetDotPitch)
  kSelGetDisplayArea = 29,       // 0 in, inline 8-byte structureOutput
  kSelEnableDisableDithering = 30,
  kSelSetUnderrunColor = 31,     // 1 scalar in (kern_SetUnderrunColor)
  kSelEnableDisableVideoPowerSavings = 33,
  kSelSetRenderingAngle = 43,    // struct-in 4 (one f32), 0 scalars
  kSelSurfaceIsReplaceable = 49,
  kSelSetBrightnessCorrection = 50,
  kSelSetColorRemapMode = 51,
  kSelSwapCancel = 52,
  kSelSetCanvasSize = 53,
  // kSelGetMatrix (54) is INTENTIONALLY unlisted: it answers with a 0x48-byte
  // structureOutput matrix that cannot be validated here, so it stays
  // ErrSelector (fail closed) instead of fabricating a matrix.
  kSelSetMatrix = 55,            // 1 scalar in, struct-in 0x48 (SetMatrix)
  kSelGetColorRemapMode = 57,
  kSelSPLCSetBrightness = 66,    // 1 scalar in (kern_SPLCSetBrightness)
  kSelSPLCGetBrightness = 67,    // 0 in, 1 scalar out (kern_SPLCGetBrightness)
  kSelSetParameter = 68,
  kSelNotifications = 72,
  kSelChangeFrameInfo = 73,
  kSelSupportedFrameInfo = 74,
  kSelGetDriverInstance = 76,
};
constexpr uint32_t kNotifyTypeVsync = 5;  // in[2] of kSelNotifications
constexpr uint32_t kSwapEndStructBytes = 0x278;

// W39A-2: sel=55 SetMatrix, from iomfb.dis _IOMobileFramebufferSetMatrix
// (0x1840c14c0): `mov w1,#0x37` (0x1840c14f4), 1 scalar in (the matrix type,
// w3=1 at 0x1840c14f8), the caller's matrix as a 0x48-byte structure input
// (`mov w5,#0x48` at 0x1840c1500), no outputs. Boot 2 logged it as
// `reject sel=55 rc=4 nIn=1 st=72`: the `st=72` is the struct size 0x48, NOT a
// selector 72. The matching getter sel=54 answers a 0x48-byte structure and
// stays refused (see the enum note).
constexpr uint32_t kSetMatrixStructBytes = 0x48;
static_assert(kSetMatrixStructBytes == 72, "Boot 2 logged st=72 for sel=55");

// W38A-2: sel=72 ABI, from iomfb.dis kern_EnableNotifications (0x1840c3938) /
// kern_DisableNotifications (0x1840c39c0). Both issue IOConnectCallAsyncMethod
// (selector 0x48) with 4 scalar inputs. Enable: {table[type] (nonzero async
// ref word), connect, type, 0}; Disable: {0, 0, type, 0}. The user's callback
// and refcon are stored in the client object, not sent. The type (5 = VSync)
// is scalar 2; scalar 0 != 0 means enable. There are NO scalar outputs and NO
// structure in/out; the wake port rides in the IOKit async reference.
constexpr uint32_t kNotifyScalarIn = 4;
constexpr uint32_t kNotifyIdxScalar = 2;  // scalar index holding the type

// W38A-2: synthetic VSync rate policy (boot-arg y35a_vsync_hz).
constexpr uint32_t kVsyncHzDefault = 60;  // unset boot-arg
constexpr uint32_t kVsyncHzMax = 60;      // clamp; 0 = off

// Resolve the effective synthetic VSync rate. `present` says whether the
// boot-arg was given at all; an explicit 0 means off and is honoured.
inline uint32_t resolveVsyncHz(bool present, uint32_t bootArg) {
  uint32_t hz = present ? bootArg : kVsyncHzDefault;
  return hz > kVsyncHzMax ? kVsyncHzMax : hz;
}
// Timer period for a rate: ceil(1000 / hz) ms, 0 when off.
inline uint32_t vsyncPeriodMsFor(uint32_t hz) {
  return hz ? (1000u + hz - 1u) / hz : 0u;
}

// M7 v98: y35a_vsync_fastwake fast re-arm (NativeDisplay::setVsync).
constexpr uint32_t kVsyncFastWakeArmMs = 1;

// elapsedMs: time since the timer's last fire, or ~uint64_t(0) if it has
// never fired (treated as maximally idle). periodMs: vsyncPeriodMsFor(hz).
inline uint32_t decideVsyncArmMs(uint64_t elapsedMs, uint32_t periodMs,
                                 bool fastwakeEnabled) {
  if (!fastwakeEnabled || periodMs == 0) return periodMs;
  return elapsedMs >= uint64_t(periodMs) ? kVsyncFastWakeArmMs : periodMs;
}

// W38A-2: the one display mode QuartzCore's IOMFBDisplay::update_framebuffer
// consumes (key names resolved from qc.dis cfstrings 0x18548eefc..0x18548f69c;
// the outer array key is TimingElements, the per-mode colour list ColorElements,
// both read by _kern_GetSupportedDigitalOutModes via
// IORegistryEntryCreateCFProperties). Rates are 16.16 fixed point. There is
// no 49..61 Hz rate compare in update_framebuffer (W38A-2 report, item 2), so
// exactly 60 Hz is safe.
constexpr uint32_t kModeId = 0;
constexpr uint32_t kModeScore = 1;
constexpr uint32_t kModeSyncRateHz = 60;
constexpr uint32_t kModeSyncRateQ16 = kModeSyncRateHz << 16;
static_assert(kModeSyncRateQ16 == 0x3C0000u, "60 Hz in Q16.16");
constexpr uint32_t kColorElementId = 0;
constexpr uint32_t kColorPixelEncoding = 0;  // RGB
constexpr uint32_t kColorDepth = 8;          // bits per component (r8g8b8)
constexpr uint32_t kColorColorimetry = 0;
constexpr uint32_t kColorEotf = 0;
constexpr uint32_t kColorDynamicRange = 0;

// W8-2 recovered SwapEnd layout (offsets from struct start, fb+0x18).
constexpr uint32_t kMaxLayers = 3;          // kern_SwapSetLayer rejects >= 3
constexpr uint32_t kOffSwapId = 0x40;       // u32
constexpr uint32_t kOffSurfaceIds = 0x44;   // u32 x3
constexpr uint32_t kOffDstRects = 0x50;     // i32[4] x3
constexpr uint32_t kOffValid = 0x80;        // u32 x3, 1 = valid
constexpr uint32_t kOffSrcRects = 0x98;     // i32[4] x3
constexpr uint32_t kOffEnableMask = 0xc8;   // u32, |= 1<<i
// M7 v62: struct+0xcc (object+0xe4), the u32 companion slot of the enable mask.
// kern_SwapSetLayer writes +0xc8 with TWO widths, which is what makes the word
// readable as provenance:
//   1840c2c44  str d0, [x20, #0xe0]   8 bytes, x20 = fb object, #0xe0 = +0xe4
//              relative to the fb+0x18 struct base = struct+0xcc. Taken on the
//              NULL-surface path (`1840c2b7c cbz x2` -> w8 = 1<<index, dup.2s,
//              orr.8b, str d0): BOTH +0xc8 and +0xcc become 1<<index.
//   1840c2c68  str w8, [x20, #0xe0]   4 bytes: only +0xc8 is written, +0xcc
//              keeps whatever it already held.
// So (struct+0xcc & (1<<i)) != 0 alongside mask bit i is sufficient evidence
// that layer i took the null-surface write this frame. Read-only telemetry:
// no decision below consults it (parseSwapEnd keeps deciding on +0xc8 alone).
// The two are per-layer exclusive: one SwapSetLayer takes either the 8-byte
// write or the 4-byte one, never both, so a layer with valid == 1 has a clear
// +0xcc bit and a layer with valid != 1 has it set. A frame where a skipped
// layer is missing from +0xcc would mean the mask bit came from some other
// writer and the valid word was cleared out of band (skippedNotOnNull).
constexpr uint32_t kOffEnableMaskHi = 0xcc;  // u32, 0xcc & mask == mask on 2c44
constexpr uint32_t kOffTransform = 0xd8;    // u32 x3
constexpr uint32_t kLayerMaskAll = 0x7;
constexpr uint32_t kTransformMax = 7;
// W34B-2: lenient SwapEnd (false) clamps stray mask bits and skips layers whose
// valid word != 1 instead of failing the whole frame; true restores the strict
// W9-4 behaviour once the live SwapEndRaw dump shows what 16G102 really sends.
constexpr bool kStrictSwapEnd = false;
static_assert(kOffSurfaceIds + 4 * kMaxLayers <= kOffDstRects, "ids/dst");
static_assert(kOffDstRects + 16 * kMaxLayers <= kOffValid, "dst/valid");
static_assert(kOffValid + 4 * kMaxLayers <= kOffSrcRects, "valid/src");
static_assert(kOffSrcRects + 16 * kMaxLayers <= kOffEnableMask, "src/mask");
static_assert(kOffEnableMask + 4 <= kOffEnableMaskHi, "mask/hi");
static_assert(kOffEnableMaskHi + 4 <= kOffTransform, "hi/xf");
static_assert(kOffTransform + 4 * kMaxLayers <= kSwapEndStructBytes, "xf");

struct MethodShape {
  uint32_t sel;
  int32_t scalarIn;    // exact count, -1 = any
  int32_t scalarOut;   // minimum capacity, -1 = any
  int32_t structIn;    // exact bytes, -1 = any
  int32_t structOut;   // exact inline output bytes, -1 = any, 0 = none
};
// W29-1 measured values (iomfb.dis 16G102):
constexpr uint32_t kDotPitchDpi = 294;            // sel 28 scalar out (unit [UNVERIFIED])
constexpr uint32_t kGammaTableStructBytes = 0xc0c;  // 257 entries x 3 x u32 (LE check in dis)
constexpr uint32_t kDisplayAreaStructBytes = 8;   // sel 29: two u32 (x, y or w, h) [UNVERIFIED]
constexpr uint32_t kRenderingAngleStructBytes = 4;  // sel 43: one f32 angle
// Counts read from the framework call sites (w3 input count, output count
// stored to the stack before the call). Unlisted selectors fail closed.
// structOut == -1 means "no opinion" (W28-1 live telemetry: SupportedFrameInfo
// arrives with 0x40 in the output-struct slot although it outputs scalars);
// only selectors that WRITE a structure are pinned to an exact size.
constexpr MethodShape kMethods[] = {
    {kSelGetLayerDefaultSurface, 2, 1, 0, -1},
    {kSelSwapBegin, 0, 1, 0, -1},
    {kSelSwapEnd, 0, 0, int32_t(kSwapEndStructBytes), -1},
    {kSelSwapWait, 3, 0, 0, -1},
    {kSelGetID, 0, 1, 0, -1},
    {kSelGetDisplaySize, 0, 2, 0, -1},
    {kSelSetGammaTable, 0, 0, int32_t(kGammaTableStructBytes), -1},
    {kSelSetWhiteOnBlackMode, 1, 0, 0, -1},
    {kSelIsMainDisplay, 0, 1, 0, -1},
    {kSelSwapSignal, -1, -1, 0, -1},
    {kSelRequestPowerChange, 1, 0, 0, -1},
    {kSelEnableStatistics, 1, 0, 0, -1},
    {kSelSetFlags, 2, 0, 0, -1},
    {kSelSetDebugFlags, 2, -1, 0, -1},
    {kSelSetDisplayDevice, 1, 0, 0, -1},
    {kSelGetDotPitch, 0, 1, 0, -1},
    {kSelGetDisplayArea, 0, 0, 0, int32_t(kDisplayAreaStructBytes)},
    {kSelEnableDisableDithering, 1, 0, 0, -1},
    {kSelSetUnderrunColor, 1, 0, 0, -1},
    {kSelEnableDisableVideoPowerSavings, 1, 0, 0, -1},
    {kSelSetRenderingAngle, 0, 0, int32_t(kRenderingAngleStructBytes), -1},
    {kSelSurfaceIsReplaceable, 1, 1, 0, -1},
    {kSelSetBrightnessCorrection, 1, 0, 0, -1},
    {kSelSetColorRemapMode, 1, 0, 0, -1},
    {kSelSwapCancel, -1, -1, 0, -1},
    {kSelSetCanvasSize, -1, -1, 0, -1},
    {kSelSetMatrix, 1, 0, int32_t(kSetMatrixStructBytes), -1},
    {kSelGetColorRemapMode, 0, 1, 0, -1},
    {kSelSPLCSetBrightness, 1, 0, 0, -1},
    {kSelSPLCGetBrightness, 0, 1, 0, -1},
    {kSelSetParameter, -1, -1, -1, -1},
    {kSelNotifications, int32_t(kNotifyScalarIn), 0, 0, -1},
    {kSelChangeFrameInfo, 2, 0, 0, -1},
    {kSelSupportedFrameInfo, 1, 1, 0, -1},
    {kSelGetDriverInstance, 0, 1, 0, -1},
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
  return s.px && s.w && s.h && s.stride >= uint64_t(s.w) * 4 &&
         uint64_t(s.stride) * s.h <= s.bytes;
}

// W35B-2: bounded BlitStat telemetry. A fixed 32x32 grid (1024 samples) is
// read from the cached source surface kva (never the write-combined
// framebuffer), so a logged frame costs 1024 uncached reads and an
// unlogged steady-state frame costs nothing.
struct BlitStat {
  uint32_t nz;    // samples with a non-zero 0xRRGGBB value
  uint32_t sum;   // sum of the 24-bit sample values (wraps mod 2^32)
  uint32_t px0;   // pixel at (0, 0), 0xRRGGBB
  uint32_t pxQ1;  // pixel at (w/4, h/4), 0xRRGGBB
  uint32_t pxMid; // pixel at (w/2, h/2), 0xRRGGBB
};

// Fail-closed: an insane Src yields a zeroed stat. Every sample stays inside
// [0, h) x [0, w) because srcSane already proved stride >= w*4 and
// stride*h <= bytes.
inline BlitStat sampleBlitStat(const Src &s) {
  const BlitStat zero = {0, 0, 0, 0, 0};
  if (!srcSane(s)) return zero;
  BlitStat st = zero;
  for (uint32_t gy = 0; gy < 32; ++gy) {
    const uint32_t y = (gy * s.h) / 32;
    const uint8_t *row = s.px + uint64_t(y) * s.stride;
    for (uint32_t gx = 0; gx < 32; ++gx) {
      const uint32_t x = (gx * s.w) / 32;
      const uint8_t *p = row + uint64_t(x) * 4;
      const uint32_t rgb =
          (uint32_t(p[2]) << 16) | (uint32_t(p[1]) << 8) | uint32_t(p[0]);
      if (rgb != 0) ++st.nz;
      st.sum += rgb;
    }
  }
  const uint8_t *p0 = s.px;
  st.px0 = (uint32_t(p0[2]) << 16) | (uint32_t(p0[1]) << 8) | uint32_t(p0[0]);
  const uint8_t *pq =
      s.px + uint64_t(s.h / 4) * s.stride + uint64_t(s.w / 4) * 4;
  st.pxQ1 = (uint32_t(pq[2]) << 16) | (uint32_t(pq[1]) << 8) | uint32_t(pq[0]);
  const uint8_t *pm =
      s.px + uint64_t(s.h / 2) * s.stride + uint64_t(s.w / 2) * 4;
  st.pxMid = (uint32_t(pm[2]) << 16) | (uint32_t(pm[1]) << 8) | uint32_t(pm[0]);
  return st;
}

// W36B-2: full-frame non-zero scan. The 32x32 BlitStat grid misses ~97% of
// pixels (e.g. (1,1)); this walks all h rows x w pixels of the BGRA source
// (alpha ignored: a pixel is non-zero when any of B, G, R is non-zero, the
// same 0xRRGGBB rule as sampleBlitStat). Row bases come from s.stride and are
// proven in bounds by srcSane (stride >= w*4, stride*h <= bytes). Reports the
// first non-zero pixel in row-major order; firstX/firstY are 0 when none.
inline uint32_t countNonZero(const Src &s, uint32_t *firstX, uint32_t *firstY) {
  uint32_t fx = 0, fy = 0, total = 0;
  bool found = false;
  if (srcSane(s)) {
    for (uint32_t y = 0; y < s.h; ++y) {
      const uint8_t *row = s.px + uint64_t(y) * s.stride;
      for (uint32_t x = 0; x < s.w; ++x) {
        const uint8_t *p = row + uint64_t(x) * 4;
        if ((p[0] | p[1] | p[2]) == 0) continue;
        if (!found) { found = true; fx = x; fy = y; }
        ++total;
      }
    }
  }
  if (firstX) *firstX = fx;
  if (firstY) *firstY = fy;
  return total;
}

// W37B-2: bounding box of the non-zero pixels of a BGRA source plus the first
// non-zero colour and 4 quarter-point samples inside the box (2x2 grid at
// 1/4, 3/4 of the box extent). Alpha (p[3]) is ignored, same rule as
// countNonZero. Fail-closed: an insane Src or an all-zero surface yields a
// fully zeroed box (bbox 0,0..0,0). Every access stays inside the range
// proven by srcSane (stride >= w*4, stride*h <= bytes).
struct BlitBox {
  uint32_t nz, minX, minY, maxX, maxY, firstRgb, s[4];
};

inline BlitBox scanBox(const Src &s) {
  BlitBox b = {0, 0, 0, 0, 0, 0, {0, 0, 0, 0}};
  if (!srcSane(s)) return b;
  uint32_t minX = 0xffffffffu, minY = 0xffffffffu, maxX = 0, maxY = 0;
  uint32_t nz = 0, first = 0;
  bool found = false;
  for (uint32_t y = 0; y < s.h; ++y) {
    const uint8_t *row = s.px + uint64_t(y) * s.stride;
    for (uint32_t x = 0; x < s.w; ++x) {
      const uint8_t *p = row + uint64_t(x) * 4;
      if ((p[0] | p[1] | p[2]) == 0) continue;
      ++nz;
      if (!found) {
        found = true;
        first = (uint32_t(p[2]) << 16) | (uint32_t(p[1]) << 8) | uint32_t(p[0]);
      }
      if (x < minX) minX = x;
      if (x > maxX) maxX = x;
      if (y < minY) minY = y;
      if (y > maxY) maxY = y;
    }
  }
  if (!found) return b;
  b.nz = nz;
  b.minX = minX; b.minY = minY; b.maxX = maxX; b.maxY = maxY;
  b.firstRgb = first;
  for (uint32_t i = 0; i < 4; ++i) {
    const uint32_t sx = minX + ((maxX - minX) * (1 + 2 * (i & 1))) / 4;
    const uint32_t sy = minY + ((maxY - minY) * (1 + 2 * (i >> 1))) / 4;
    const uint8_t *p = s.px + uint64_t(sy) * s.stride + uint64_t(sx) * 4;
    b.s[i] = (uint32_t(p[2]) << 16) | (uint32_t(p[1]) << 8) | uint32_t(p[0]);
  }
  return b;
}

inline void storePx(const Fb &f, uint8_t *dp, const uint8_t *sp) {
  const uint8_t b = sp[0], g = sp[1], r = sp[2];
  if (f.order == Order::RGB) {
    dp[0] = r; dp[1] = g; dp[2] = b;
  } else {
    dp[0] = b; dp[1] = g; dp[2] = r;
  }
}

// ---- W36B-2: framebuffer scan-out self-test pattern ----------------------
// 8 horizontal bars of 160 rows (R,G,B,W,K,C,M,Y; 8*160 == kHeight), a 1 px
// border marker on x=0, x=kWidth-1, y=0, y=kHeight-1, and a row-index
// signature at x=1: (y&0xFF, (y>>8)&0xFF, 0xA5) in LOGICAL (r,g,b) channel
// order. Bytes are laid out through the same Order switch as storePx, so an
// RGB and a BGR framebuffer both show identical colours on glass.
constexpr uint32_t kFbBarRows = 160;
constexpr uint32_t kFbBars = 8;
static_assert(kFbBarRows * kFbBars == kHeight, "8 bars cover the panel");

struct Px3 {
  uint8_t c[3];  // memory order of the 24bpp store
};

inline Px3 fbPatternPixel(uint32_t x, uint32_t y, Order order) {
  static const uint8_t kBars[kFbBars][3] = {
      {0xFF, 0x00, 0x00},  // R
      {0x00, 0xFF, 0x00},  // G
      {0x00, 0x00, 0xFF},  // B
      {0xFF, 0xFF, 0xFF},  // W
      {0x00, 0x00, 0x00},  // K
      {0x00, 0xFF, 0xFF},  // C
      {0xFF, 0x00, 0xFF},  // M
      {0xFF, 0xFF, 0x00},  // Y
  };
  uint8_t r, g, b;
  if (x == 0 || x == kWidth - 1 || y == 0 || y == kHeight - 1) {
    r = 0xFF; g = 0xFF; b = 0xFF;  // 1 px white border marker
  } else if (x == 1) {
    r = uint8_t(y & 0xFF); g = uint8_t((y >> 8) & 0xFF); b = 0xA5;
  } else {
    const uint32_t bar = (y / kFbBarRows) % kFbBars;
    r = kBars[bar][0]; g = kBars[bar][1]; b = kBars[bar][2];
  }
  Px3 p;
  if (order == Order::RGB) {
    p.c[0] = r; p.c[1] = g; p.c[2] = b;
  } else {
    p.c[0] = b; p.c[1] = g; p.c[2] = r;
  }
  return p;
}

// Fills every visible pixel; the (stride - w*3) row padding is zeroed so the
// whole kSize range is deterministic (the checksum covers padding too).
inline void fillFbPattern(Fb &fb) {
  if (!fbSane(fb) || fb.w != kWidth || fb.h != kHeight || fb.stride != kStride)
    return;
  for (uint32_t y = 0; y < fb.h; ++y) {
    uint8_t *row = fb.px + uint64_t(y) * fb.stride;
    for (uint32_t x = 0; x < fb.w; ++x) {
      const Px3 p = fbPatternPixel(x, y, fb.order);
      row[uint64_t(x) * 3 + 0] = p.c[0];
      row[uint64_t(x) * 3 + 1] = p.c[1];
      row[uint64_t(x) * 3 + 2] = p.c[2];
    }
    for (uint32_t i = fb.w * 3; i < fb.stride; ++i) row[i] = 0;
  }
}

// FNV-1a 32-bit (shared by the analytical and the read-back checksum).
constexpr uint32_t kFnvBasis = 0x811C9DC5u;
constexpr uint32_t kFnvPrime = 0x01000193u;
inline uint32_t fnv1aStep(uint32_t h, uint8_t b) {
  return (h ^ uint32_t(b)) * kFnvPrime;
}
// Read-back side: FNV-1a over `n` bytes of the caller's mapping.
inline uint32_t fnv1aBytes(const uint8_t *p, uint64_t n) {
  uint32_t h = kFnvBasis;
  for (uint64_t i = 0; i < n; ++i) h = fnv1aStep(h, p[i]);
  return h;
}

// Analytical checksum of the pattern over all kSize (0x2A3000) bytes, computed
// without touching any buffer: this is the "what was written" (wr_sum) side.
inline uint32_t fbPatternChecksum(Order order) {
  uint32_t h = kFnvBasis;
  for (uint32_t y = 0; y < kHeight; ++y) {
    for (uint32_t x = 0; x < kWidth; ++x) {
      const Px3 p = fbPatternPixel(x, y, order);
      h = fnv1aStep(h, p.c[0]);
      h = fnv1aStep(h, p.c[1]);
      h = fnv1aStep(h, p.c[2]);
    }
    for (uint32_t i = kWidth * 3; i < kStride; ++i) h = fnv1aStep(h, 0);
  }
  return h;
}

// Stride-boundary check on a pattern-filled buffer: the last pixel of row 0
// sits at byte (w-1)*3, the first pixel of row 1 at byte `stride`, and the
// padding in between is zero.
inline bool fbStrideOk(const uint8_t *px, uint64_t bytes, Order order) {
  if (!px || bytes < uint64_t(kStride) * 2) return false;
  const Px3 last0 = fbPatternPixel(kWidth - 1, 0, order);
  const Px3 first1 = fbPatternPixel(0, 1, order);
  const uint8_t *a = px + uint64_t(kWidth - 1) * 3;
  const uint8_t *b = px + uint64_t(kStride);
  for (uint32_t i = 0; i < 3; ++i)
    if (a[i] != last0.c[i] || b[i] != first1.c[i]) return false;
  for (uint32_t i = kWidth * 3; i < kStride; ++i)
    if (px[i] != 0) return false;
  return true;
}

// Copy packed 24bpp row chunks into a WC framebuffer using aligned 64-bit stores
// where possible so 720x1280 avoids 2.76M single-byte MMIO transactions.
inline void writeRowWC(uint8_t *dp, const uint8_t *row, uint32_t bytes) {
  uint32_t i = 0;
  while (i < bytes && ((reinterpret_cast<uintptr_t>(dp + i) & 7u) != 0u)) {
    dp[i] = row[i];
    ++i;
  }
  while (i + 8u <= bytes) {
    uint64_t w;
    __builtin_memcpy(&w, row + i, 8);
    *reinterpret_cast<uint64_t *>(dp + i) = w;
    i += 8u;
  }
  while (i < bytes) {
    dp[i] = row[i];
    ++i;
  }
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
  constexpr uint32_t kChunkPx = 256u;  // 768 B stack buffer (L1-hot, <=1 KB frame)
  alignas(8) uint8_t row[kChunkPx * 3u];
  const bool rgb = f.order == Order::RGB;
  for (uint32_t y = 0; y < src.h; ++y) {
    const uint8_t *sp =
        s.px + uint64_t(src.y + y) * s.stride + uint64_t(src.x) * 4;
    uint8_t *dp = f.px + uint64_t(dy + y) * f.stride + uint64_t(dx) * 3;
    uint32_t rem = src.w;
    while (rem) {
      const uint32_t n = rem > kChunkPx ? kChunkPx : rem;
      uint8_t *rp = row;
      if (rgb) {
        for (uint32_t x = 0; x < n; ++x, sp += 4, rp += 3) {
          rp[0] = sp[2];
          rp[1] = sp[1];
          rp[2] = sp[0];
        }
      } else {
        for (uint32_t x = 0; x < n; ++x, sp += 4, rp += 3) {
          rp[0] = sp[0];
          rp[1] = sp[1];
          rp[2] = sp[2];
        }
      }
      writeRowWC(dp, row, n * 3u);
      dp += n * 3u;
      rem -= n;
    }
  }
  return Ok;
}

// Transform enum (0..7). The 16G102 enum is produced by a table lookup on
// SetLayer flags&0xf whose table was not recovered (W8-2), so this driver
// uses the dihedral encoding: bit0 = flip X, bit1 = flip Y, bit2 = transpose
// (applied after the flips, in source space). 0 = identity. >7 rejected.
inline uint32_t checkLayerGeometry(const Src &s, const Rect &src, const Fb &f,
                                   const Rect &dst, uint32_t xf,
                                   uint32_t canvasW = kWidth,
                                   uint32_t canvasH = kHeight) {
  if (!s.px || !f.px) return ErrArg;
  if (xf > kTransformMax) return ErrArg;
  if (!srcSane(s) || !fbSane(f)) return ErrBounds;
  if (!rectInside(src, s.w, s.h) || !rectInside(dst, canvasW, canvasH))
    return ErrBounds;
  return Ok;
}

template <bool RGB>
inline void putCanvasPx24(uint8_t *out, const uint8_t *in) {
  out[0] = in[RGB ? 2u : 0u];
  out[1] = in[1u];
  out[2] = in[RGB ? 0u : 2u];
}

// v101: Exact 5:7 periodic full-width row (720 = 3 * 240 = 3 * 48 * 5).
// physToLogical(5*q + r) = 7*q + {0, 1, 3, 4, 6}[r] -> BGRA offsets 0/4/12/16/24.
// Each 240-pixel block starts at phase 0 (source px 0, 336, 672) and emits 720 B.
template <bool RGB>
inline void fullCanvasRow(const uint8_t *src, uint8_t *dst, uint8_t *row) {
  static_assert(kPhysWidth == 720u && kCanvasWidth == 1008u, "canvas geometry");
  for (unsigned block = 0u; block < 3u; ++block) {
    uint8_t *out = row;
    for (unsigned group = 0u; group < 48u; ++group) {
      putCanvasPx24<RGB>(out,       src);
      putCanvasPx24<RGB>(out + 3u,  src + 4u);
      putCanvasPx24<RGB>(out + 6u,  src + 12u);
      putCanvasPx24<RGB>(out + 9u,  src + 16u);
      putCanvasPx24<RGB>(out + 12u, src + 24u);
      src += 28u;
      out += 15u;
    }
    writeRowWC(dst, row, 720u);
    dst += 720u;
  }
}

inline bool rangesDisjoint(const uint8_t *a, uint64_t aBytes,
                           const uint8_t *b, uint64_t bBytes) {
  const uintptr_t ua = reinterpret_cast<uintptr_t>(a);
  const uintptr_t ub = reinterpret_cast<uintptr_t>(b);
  return ua >= ub ? (uint64_t(ua - ub) >= bBytes) : (uint64_t(ub - ua) >= aBytes);
}

// v98/v101: 1008x1792 logical BGRA32 -> 720x1280 physical 24bpp WC framebuffer.
// Preserves L1-hot row[256*3] staging + aligned 64-bit writeRowWC bursts.
// Full-width disjoint layers use the table-free 5:7 periodic 240px unroll.
inline uint32_t blitCanvasDownscale(const Src &s, const Rect &src, Fb &f,
                                    const Rect &logicalDst) {
  if (!s.px || !f.px) return ErrArg;
  if (!srcSane(s) || !fbSane(f)) return ErrBounds;
  if (!rectInside(src, s.w, s.h)) return ErrBounds;
  if (!rectInside(logicalDst, kCanvasWidth, kCanvasHeight)) return ErrBounds;
  if (src.w != logicalDst.w || src.h != logicalDst.h) return ErrArg;
  // physToLogical(p) >= L iff p >= ceil((5*L - 2)/7) = logicalToPhysStart(L).
  // Both half-open intervals therefore sample inside logicalDst, even after
  // clipping their ends to the framebuffer. No per-sample clamp is needed.
  const uint32_t px0 = logicalToPhysStart(logicalDst.x);
  uint32_t px1 = logicalToPhysStart(logicalDst.x + logicalDst.w);
  const uint32_t py0 = logicalToPhysStart(logicalDst.y);
  uint32_t py1 = logicalToPhysStart(logicalDst.y + logicalDst.h);
  if (px1 > f.w) px1 = f.w;
  if (py1 > f.h) py1 = f.h;
  if (px1 <= px0 || py1 <= py0) return Ok;
  constexpr uint32_t kChunkPx = 256u;
  alignas(8) uint8_t row[kChunkPx * 3u];
  const bool rgb = f.order == Order::RGB;
  const bool fullWidth = (src.x == 0u && logicalDst.w == kCanvasWidth &&
                          px1 == kPhysWidth &&
                          rangesDisjoint(s.px, s.bytes, f.px, f.bytes));
  if (fullWidth) {
    for (uint32_t py = py0; py < py1; ++py) {
      const uint32_t ly = physToLogical(py);
      const uint8_t *srow = s.px + uint64_t(src.y + (ly - logicalDst.y)) * s.stride;
      uint8_t *dp = f.px + uint64_t(py) * f.stride;
      if (rgb) fullCanvasRow<true>(srow, dp, row);
      else     fullCanvasRow<false>(srow, dp, row);
    }
    return Ok;
  }
  // The same integer mapping handles partial rows without a shared lazy table.
  const uint32_t pw = px1 - px0;
  const uint32_t c0 = rgb ? 2u : 0u, c2 = rgb ? 0u : 2u;
  for (uint32_t py = py0; py < py1; ++py) {
    const uint32_t ly = physToLogical(py);
    const uint8_t *srow = s.px + uint64_t(src.y + (ly - logicalDst.y)) * s.stride;
    uint8_t *dp = f.px + uint64_t(py) * f.stride + uint64_t(px0) * 3u;
    uint32_t rem = pw, x0 = px0;
    while (rem) {
      const uint32_t n = rem > kChunkPx ? kChunkPx : rem;
      uint8_t *rp = row;
      for (uint32_t i = 0; i < n; ++i, rp += 3) {
        const uint32_t lx = physToLogical(x0 + i);
        const uint8_t *sp = srow + uint64_t(src.x + (lx - logicalDst.x)) * 4u;
        rp[0] = sp[c0];
        rp[1] = sp[1];
        rp[2] = sp[c2];
      }
      writeRowWC(dp, row, n * 3u);
      dp += n * 3u;
      x0 += n;
      rem -= n;
    }
  }
  return Ok;
}

// v115 mode 2: 750x1334 logical BGRA32 -> 720x1280 physical 24bpp WC
// framebuffer. Width/height scale slightly differently (see
// physToLogicalX2/Y2), so there is no small-period row unroll like
// fullCanvasRow; this always takes the generic bounds-checked per-pixel
// path. Same clipping argument as blitCanvasDownscale: for px in
// [px0, px1), physToLogicalX2(px) stays inside
// [logicalDst.x, logicalDst.x + logicalDst.w), even after px1 is clamped to
// f.w (clamping only shrinks the range); same for py/physToLogicalY2.
inline uint32_t blitCanvasDownscale2(const Src &s, const Rect &src, Fb &f,
                                     const Rect &logicalDst) {
  if (!s.px || !f.px) return ErrArg;
  if (!srcSane(s) || !fbSane(f)) return ErrBounds;
  if (!rectInside(src, s.w, s.h)) return ErrBounds;
  if (!rectInside(logicalDst, kCanvasWidth2, kCanvasHeight2)) return ErrBounds;
  if (src.w != logicalDst.w || src.h != logicalDst.h) return ErrArg;
  const uint32_t px0 = logicalToPhysStartX2(logicalDst.x);
  uint32_t px1 = logicalToPhysStartX2(logicalDst.x + logicalDst.w);
  const uint32_t py0 = logicalToPhysStartY2(logicalDst.y);
  uint32_t py1 = logicalToPhysStartY2(logicalDst.y + logicalDst.h);
  if (px1 > f.w) px1 = f.w;
  if (py1 > f.h) py1 = f.h;
  if (px1 <= px0 || py1 <= py0) return Ok;
  const bool rgb = f.order == Order::RGB;
  const uint32_t c0 = rgb ? 2u : 0u, c2 = rgb ? 0u : 2u;
  for (uint32_t py = py0; py < py1; ++py) {
    const uint32_t ly = physToLogicalY2(py);
    const uint8_t *srow = s.px + uint64_t(src.y + (ly - logicalDst.y)) * s.stride;
    uint8_t *dp = f.px + uint64_t(py) * f.stride + uint64_t(px0) * 3u;
    for (uint32_t px = px0; px < px1; ++px, dp += 3u) {
      const uint32_t lx = physToLogicalX2(px);
      const uint8_t *sp = srow + uint64_t(src.x + (lx - logicalDst.x)) * 4u;
      dp[0] = sp[c0];
      dp[1] = sp[1];
      dp[2] = sp[c2];
    }
  }
  return Ok;
}

// Nearest-neighbour scaled, transformed BGRA32 src rect -> 24bpp dst rect.
inline uint32_t blitTransformed(const Src &s, const Rect &src, Fb &f,
                                const Rect &dst, uint32_t xf) {
  const uint32_t rc = checkLayerGeometry(s, src, f, dst, xf);
  if (rc != Ok) return rc;
  if (!rectInside(dst, f.w, f.h)) return ErrBounds;
  if (xf == 0 && src.w == dst.w && src.h == dst.h)
    return blitBGRA(s, src, f, dst.x, dst.y);
  const bool fx = (xf & 1u) != 0, fy = (xf & 2u) != 0, tr = (xf & 4u) != 0;
  const uint32_t ew = tr ? src.h : src.w;  // extent in dst orientation
  const uint32_t eh = tr ? src.w : src.h;
  for (uint32_t v = 0; v < dst.h; ++v) {
    uint8_t *dp = f.px + uint64_t(dst.y + v) * f.stride + uint64_t(dst.x) * 3;
    uint32_t ey = uint32_t(uint64_t(v) * eh / dst.h);
    if (fy) ey = eh - 1 - ey;
    for (uint32_t u = 0; u < dst.w; ++u, dp += 3) {
      uint32_t ex = uint32_t(uint64_t(u) * ew / dst.w);
      if (fx) ex = ew - 1 - ex;
      const uint32_t sx = tr ? ey : ex, sy = tr ? ex : ey;
      const uint8_t *sp =
          s.px + uint64_t(src.y + sy) * s.stride + uint64_t(src.x + sx) * 4;
      storePx(f, dp, sp);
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

// ---- surface lookup hook (header-decoupled from QcomIOSurface) ----------
// fn(ctx, id, out) fills *out and returns true when `id` names a live
// BGRA32 surface whose pixels stay mapped until the call that invoked it
// returns (the kernel shell calls it under its gate). Must not block.
typedef bool (*SurfaceResolverFn)(void *ctx, uint32_t surfaceId, Src *out);
struct SurfaceResolver {
  SurfaceResolverFn fn;  // null = no surface provider (all layers dropped)
  void *ctx;
};

inline bool resolveSurface(const SurfaceResolver &r, uint32_t id, Src &out) {
  if (!r.fn || !id) return false;  // id 0 = "clear" layer
  Src s = {nullptr, 0, 0, 0, 0};
  if (!r.fn(r.ctx, id, &s) || !srcSane(s)) return false;
  out = s;
  return true;
}

// ---- SwapEnd 0x278 parser -----------------------------------------------
struct SwapLayer {
  uint32_t surface;
  Rect dst;
  Rect src;
  uint32_t transform;
};
struct SwapFrame {
  uint32_t swapId;
  uint32_t mask;
  SwapLayer layer[kMaxLayers];
  // Diagnostics: why 1 = mask, 2 = valid, 3 = transform, 4 = bounds.
  uint32_t why = 0;
  uint32_t maskExtra = 0;
  uint32_t skippedInvalid = 0;
  // M7 v62: maskIn is the enable mask exactly as the wire carries it (f.mask
  // above has every skipped layer's bit cleared, so it cannot tell a frame
  // that named nothing from one whose layers were all dropped); maskHi is
  // struct+0xcc and nullPath the layers set in BOTH words, i.e. the layers
  // corroborated as having taken the null-surface write at 1840c2c44.
  uint32_t maskIn = 0;
  uint32_t maskHi = 0;
  uint32_t nullPath = 0;
  // M7 v62: the falsifiable half of the per-layer exclusion above. One
  // SwapSetLayer takes exactly one branch, so a layer whose valid word is not 1
  // must have come from the 8-byte NULL write and therefore has its bit set in
  // +0xcc. A skipped layer whose +0xcc bit is clear would mean the mask bit was
  // set by some other writer, i.e. the valid word was cleared out of band.
  // Expected 0 on every frame; any other value refutes that reading.
  uint32_t skippedNotOnNull = 0;
};

inline uint32_t rd32(const uint8_t *p, uint32_t off) {  // LE, unaligned-safe
  return uint32_t(p[off]) | uint32_t(p[off + 1]) << 8 |
         uint32_t(p[off + 2]) << 16 | uint32_t(p[off + 3]) << 24;
}
inline Rect rdRect(const uint8_t *p, uint32_t off) {
  const Rect r = {rd32(p, off), rd32(p, off + 4), rd32(p, off + 8),
                  rd32(p, off + 12)};
  return r;
}
// Fields are i32 on the wire: negative (bit 31) is never a valid extent.
inline bool rectNonNegative(const Rect &r) {
  return ((r.x | r.y | r.w | r.h) & 0x80000000u) == 0;
}

// Pure parse + structural validation; reads each field exactly once into
// `f` (no double fetch). Surface-relative src bounds are checked after
// resolution. Integer-only wire format: there is no float to be NaN; the
// i32 sign check is the equivalent fail-closed guard.
inline uint32_t parseSwapEnd(const void *st, uint32_t bytes, SwapFrame &f,
                             uint32_t canvasW = kWidth,
                             uint32_t canvasH = kHeight) {
  if (bytes != kSwapEndStructBytes) return ErrShape;
  if (!st) return ErrArg;
  const uint8_t *p = static_cast<const uint8_t *>(st);
  f = SwapFrame();
  f.swapId = rd32(p, kOffSwapId);
  if (!f.swapId) return ErrState;
  const uint32_t mask = rd32(p, kOffEnableMask);  // read once
  f.maskExtra = mask & ~kLayerMaskAll;
  f.mask = mask;
  f.maskIn = mask;                                 // wire word, kept unclamped
  f.maskHi = rd32(p, kOffEnableMaskHi);             // read once (telemetry)
  f.nullPath = (mask & f.maskHi) & kLayerMaskAll;  // null-surface corroboration
  if (f.maskExtra) {
    f.why = 1;
    if (kStrictSwapEnd) {
      if (mask & ~kLayerMaskAll) return ErrArg;
    }
    f.mask = mask & kLayerMaskAll;  // lenient: clamp stray bits
  }
  for (uint32_t i = 0; i < kMaxLayers; ++i) {
    if (!(f.mask & (1u << i))) continue;
    SwapLayer &L = f.layer[i];
    if (rd32(p, kOffValid + 4 * i) != 1) {
      if (!f.why) f.why = 2;
      if (kStrictSwapEnd) return ErrArg;
      f.mask &= ~(1u << i);  // lenient: treat as disabled
      ++f.skippedInvalid;
      // Telemetry only: +0xcc was read once above, so this is a register test.
      if (!((f.maskHi >> i) & 1u)) ++f.skippedNotOnNull;
      continue;
    }
    L.surface = rd32(p, kOffSurfaceIds + 4 * i);
    L.dst = rdRect(p, kOffDstRects + 16 * i);
    L.src = rdRect(p, kOffSrcRects + 16 * i);
    L.transform = rd32(p, kOffTransform + 4 * i);
    if (L.transform > kTransformMax) { f.why = 3; return ErrArg; }
    if (!rectNonNegative(L.dst) || !rectNonNegative(L.src)) { f.why = 4; return ErrBounds; }
    if (!rectInside(L.dst, canvasW, canvasH)) { f.why = 4; return ErrBounds; }
    if (!L.src.w || !L.src.h) { f.why = 4; return ErrBounds; }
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
  // W115-1: opaque per-connection token set by swapBegin (nullptr from
  // any caller that does not track one, e.g. the host test suite). Lets
  // swapBegin tell its own stale swap from another connection's
  // in-flight swap; cleared by complete()/swapCancel().
  const void *activeOwner = nullptr;
  uint32_t completed = 0;
  uint32_t swaps = 0;     // successful SwapEnds
  uint32_t rejected = 0;  // fail-closed rejections
  uint32_t dropped = 0;   // layers dropped (no/unknown surface)
  Layer layer = {};
  SurfaceResolver resolver = {nullptr, nullptr};
  // IOSurface id answered by GetLayerDefaultSurface (0 = none yet). The
  // kernel shell fills it from a kernel-owned surface outside its gate.
  uint32_t defaultSurface = 0;
  bool logicalCanvasOn = false;  // v98: default-off y35a_logical_canvas=1 (1008x1792)
  // v115: 0 native, 1 = kCanvasWidth/Height (1008x1792), 2 = kCanvasWidth2/
  // Height2 (750x1334). logicalCanvasOn stays "mode != 0" for every existing
  // check below (transform==0 / src==dst size are required by both scaled
  // modes alike); only cw/ch and the blit function choice need the mode.
  uint32_t canvasMode = 0;
  // Last well-formed SwapEnd telemetry: enabled layer count and per-layer
  // surface ids (0 for disabled layers). Written by swapEndFrame.
  uint32_t lastSwapLayers = 0;
  uint32_t lastSwapIds[kMaxLayers] = {0, 0, 0};
  // W34B-2 diagnostics of the last swapEndFrame parse (kept on rejection too).
  uint32_t lastWhy = 0;
  uint32_t lastMaskExtra = 0;
  uint32_t lastSkippedInvalid = 0;
  // M7 v62: lastSwapLayers == 0 has two very different causes and they used to
  // share one silent path. Split them, plus the 0xcc corroboration of the last
  // accepted frame (all four are filled in swapEndFrame, next to lastSwapIds):
  //   lastMaskIn    = enable mask as it arrived, before the lenient clamp
  //   lastMaskHi    = struct+0xcc
  //   lastNullPath  = layers set in BOTH words, i.e. the null-surface write
  //                   at 1840c2c44 this frame (see kOffEnableMaskHi)
  //   emptyMaskFrames   = accepted frames with lastMaskIn == 0 (nothing named)
  //   droppedAllFrames  = accepted frames with lastMaskIn != 0 that still end
  //                       with lastSwapLayers == 0 (every named layer was
  //                       dropped by the valid != 1 leniency or had no surface)
  uint32_t lastMaskIn = 0;
  uint32_t lastMaskHi = 0;
  uint32_t lastNullPath = 0;
  uint32_t lastSkippedNotOnNull = 0;
  uint32_t emptyMaskFrames = 0;
  uint32_t droppedAllFrames = 0;
  // W35B-2 BlitStat telemetry of the last logged swap (lastBlitValid false
  // until a matching swap number composes a layer). Sampled from the source
  // surface, so an unlogged steady-state frame pays zero overhead.
  BlitStat lastBlitStat = {0, 0, 0, 0, 0};
  uint32_t lastBlitSid = 0;
  bool lastBlitValid = false;
  bool sparseFullScan = false;
  bool lastFullValid = false;  // full count and first hit belong to this swap
  // Optional y35a_gap_trace clock. Sum all canvas layers, but only the one
  // countNonZero pass. The shell snapshots both before releasing its gate.
  uint64_t (*traceTicks)() = nullptr;
  uint64_t lastCanvasTicks = 0, lastScanTicks = 0;
  // W36B-2: full-frame scan of the same source on selected swaps and
  // the y35a_fb_pattern=2 hold: the first `holdBlits` accepted SwapEnds skip
  // every framebuffer write (the swap still completes Ok) so a self-test
  // pattern written to the retained FB stays on glass. 0 = never hold.
  uint32_t lastFullNz = 0;
  uint32_t lastFirstX = 0, lastFirstY = 0;
  // W37B-2: bbox/first/4-sample scan of the source on swap 1 and swap 10 only.
  BlitBox lastBox = {0, 0, 0, 0, 0, 0, {0, 0, 0, 0}};
  // v87: kernel blit vs userspace inter-frame gap (nanoseconds -> microseconds).
  struct TimingSnapshot {
    uint32_t n;
    uint32_t blitMinUs, blitAvgUs, blitMaxUs;
    uint32_t gapMinUs, gapAvgUs, gapMaxUs;
  };
  struct TimingStats {
    uint32_t n = 0;
    uint64_t prevExitNs = 0;
    uint32_t blitMinUs = 0, blitMaxUs = 0;
    uint64_t blitSumUs = 0;
    uint32_t gapN = 0, gapMinUs = 0, gapMaxUs = 0;
    uint64_t gapSumUs = 0;
    void record(uint64_t entryNs, uint64_t exitNs) {
      const uint32_t blitUs =
          exitNs >= entryNs ? uint32_t((exitNs - entryNs) / 1000ull) : 0u;
      if (n == 0 || blitUs < blitMinUs) blitMinUs = blitUs;
      if (n == 0 || blitUs > blitMaxUs) blitMaxUs = blitUs;
      blitSumUs += blitUs;
      ++n;
      if (prevExitNs != 0 && entryNs >= prevExitNs) {
        const uint32_t gapUs = uint32_t((entryNs - prevExitNs) / 1000ull);
        if (gapN == 0 || gapUs < gapMinUs) gapMinUs = gapUs;
        if (gapN == 0 || gapUs > gapMaxUs) gapMaxUs = gapUs;
        gapSumUs += gapUs;
        ++gapN;
      }
      prevExitNs = exitNs;
    }
    bool takeIf(uint32_t minSamples, TimingSnapshot &out) {
      if (n < minSamples) return false;
      out.n = n;
      out.blitMinUs = blitMinUs;
      out.blitAvgUs = uint32_t(blitSumUs / n);
      out.blitMaxUs = blitMaxUs;
      out.gapMinUs = gapN ? gapMinUs : 0u;
      out.gapAvgUs = gapN ? uint32_t(gapSumUs / gapN) : 0u;
      out.gapMaxUs = gapN ? gapMaxUs : 0u;
      n = 0;
      blitMinUs = blitMaxUs = 0;
      blitSumUs = 0;
      gapN = 0;
      gapMinUs = gapMaxUs = 0;
      gapSumUs = 0;
      return true;
    }
  };
  TimingStats perfStats;
  uint32_t holdBlits = 0;
  uint32_t heldBlits = 0;  // swaps actually held so far
  // SetColorRemapMode / GetColorRemapMode round-trip value.
  uint32_t colorRemapMode = 0;
  // SPLCSetBrightness / SPLCGetBrightness round-trip value (16G102 scalar).
  uint32_t splcBrightness = 0;

  // v143: default-off backlight-PWM RO + lock/wake bridge state (see
  // BacklightPwmDswBridge.h). blDsw.enabled starts false; NativeDisplay::
  // start() is the only place that may flip it, gated on boot-arg
  // y35a_bl_pwm_ro_dsw. Nothing in dispatch() below consults this field
  // unless NativeDisplay.cpp has already set it, so the default path is
  // unchanged.
  BacklightPwmDswBridge blDsw;

  // W115-1: `caller` isolates concurrent connections sharing this one
  // Session (see NativeDisplay.h: no exclusive open, multiple user
  // clients). nullptr keeps the original self-heal-always contract
  // verbatim (host test suite / any caller that does not track an
  // identity). A tracked caller matching the current owner (or no
  // tracked owner yet) still self-heals its OWN stale open swap; a
  // tracked caller that differs from the current owner is rejected
  // instead of silently dropping that owner's in-flight swap.
  uint32_t swapBegin(uint64_t &id, const void *caller = nullptr) {
    if (active) {
      if (caller && activeOwner && caller != activeOwner) {
        ++rejected;
        return ErrState;
      }
      // Self-healing: a stale open swap (failed End, no Cancel) is dropped.
      ++rejected; layer.set = false; active = 0;
    }
    active = nextId++;
    if (!nextId) nextId = 1;
    activeOwner = caller;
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
  uint32_t complete(uint32_t rc) {
    layer.set = false;
    completed = active;
    active = 0;
    activeOwner = nullptr;
    if (rc == Ok) ++swaps; else ++rejected;
    return rc;
  }
  // Phase-2 size-only SwapEnd (retained API): blits the setLayer layer.
  uint32_t swapEnd(uint32_t structBytes, Fb *fb) {
    if (!active) { ++rejected; return ErrState; }
    if (structBytes != kSwapEndStructBytes) { ++rejected; return ErrShape; }
    uint32_t rc = Ok;
    if (layer.set && fb) rc = blitBGRA(layer.src, layer.rect, *fb, layer.dx, layer.dy);
    return complete(rc);
  }
  // Full SwapEnd: parse -> resolve -> validate every layer -> compose.
  // A malformed struct is refused AND consumes the swap (active = 0): the
  // 16G102 client never retries or cancels, so keeping it open deadlocked
  // every later SwapBegin with ErrState.
  // A well-formed struct whose layer geometry fails is consumed with no
  // byte written (all-or-nothing). Unresolvable layers are dropped.
  uint32_t swapEndFrame(const void *st, uint32_t structBytes, Fb *fb,
                        const void *caller = nullptr) {
    if (!active) { ++rejected; return ErrState; }
    lastCanvasTicks = lastScanTicks = 0;
    lastFullValid = false;
    lastBlitValid = false;
    SwapFrame fr;
    uint32_t cw, ch;
    // v115 rebase: same legacy logicalCanvasOn fallback as the
    // kSelGetDisplaySize/kSelGetDisplayArea dispatch sites, so a Session
    // with canvasMode left at 0 but logicalCanvasOn set directly (the
    // pre-v115 API) still composes against the 1008x1792 canvas here too.
    canvasDimsForMode(canvasMode ? canvasMode : (logicalCanvasOn ? 1u : 0u), cw, ch);
    uint32_t rc = parseSwapEnd(st, structBytes, fr, cw, ch);
    lastWhy = fr.why;
    lastMaskExtra = fr.maskExtra;
    lastSkippedInvalid = fr.skippedInvalid;
    lastMaskIn = fr.maskIn;
    lastMaskHi = fr.maskHi;
    lastNullPath = fr.nullPath;
    lastSkippedNotOnNull = fr.skippedNotOnNull;
    if (rc == Ok && fr.swapId != active) {
      // W115-2: a concurrent caller that does not own `active` (its
      // SwapBegin was itself rejected, or this is a stray retry) fails
      // without touching the real owner's in-flight swap. caller==nullptr
      // (host test suite / no tracked identity) or a caller that matches
      // the tracked owner keeps the original W34B-2 contract verbatim:
      // ANY swapId mismatch still falls through to complete(rc) below, so
      // the failed SwapEnd always consumes the swap (no self-deadlock).
      if (caller && activeOwner && caller != activeOwner) {
        ++rejected;
        return ErrState;
      }
      rc = ErrState;
    }
    if (rc != Ok) return complete(rc);
    lastSwapLayers = 0;
    for (uint32_t i = 0; i < kMaxLayers; ++i) {
      const bool on = (fr.mask & (1u << i)) != 0;
      lastSwapIds[i] = on ? fr.layer[i].surface : 0;
      if (on) ++lastSwapLayers;
    }
    // M7 v62: the two layer-less frames, counted apart. Pure bookkeeping: no
    // branch below reads either counter, so neither can change the verdict.
    if (!lastSwapLayers) {
      if (!lastMaskIn) ++emptyMaskFrames;
      else ++droppedAllFrames;
    }
    Src srcs[kMaxLayers];
    bool use[kMaxLayers] = {false, false, false};
    for (uint32_t i = 0; i < kMaxLayers; ++i) {
      if (!(fr.mask & (1u << i))) continue;
      if (!resolveSurface(resolver, fr.layer[i].surface, srcs[i])) {
        ++dropped;
        continue;
      }
      if (!fb) continue;
      const SwapLayer &L = fr.layer[i];
      if ((canvasMode == 2 || logicalCanvasOn) && L.transform != 0) {
        lastWhy = 3;
        rc = ErrArg;
        break;
      }
      if (logicalCanvasOn && (L.src.w != L.dst.w || L.src.h != L.dst.h)) {
        lastWhy = 4;
        rc = ErrArg;
        break;
      }
      const uint32_t g = checkLayerGeometry(srcs[i], L.src, *fb, L.dst, L.transform, cw, ch);
      if (g != Ok) { rc = g; break; }
      use[i] = true;
    }
    if (rc != Ok) return complete(rc);
    if (fb) {
      // W36B-2 hold (y35a_fb_pattern=2): skip every FB write for the first
      // `holdBlits` accepted SwapEnds; telemetry below still samples `use[]`.
      const bool hold = heldBlits < holdBlits;
      if (hold) ++heldBlits;
      for (uint32_t i = 0; i < kMaxLayers && !hold; ++i)
        if (use[i]) {
          if (canvasMode == 2) {
            const uint64_t start = traceTicks ? traceTicks() : 0;
            blitCanvasDownscale2(srcs[i], fr.layer[i].src, *fb, fr.layer[i].dst);
            if (traceTicks) lastCanvasTicks += traceTicks() - start;
          } else if (logicalCanvasOn) {
            const uint64_t start = traceTicks ? traceTicks() : 0;
            blitCanvasDownscale(srcs[i], fr.layer[i].src, *fb, fr.layer[i].dst);
            if (traceTicks) lastCanvasTicks += traceTicks() - start;
          } else {
            blitTransformed(srcs[i], fr.layer[i].src, *fb, fr.layer[i].dst,
                            fr.layer[i].transform);
          }
        }
      if (!hold && !fr.mask && layer.set)  // Phase-2 host path: no wire layers
        rc = blitBGRA(layer.src, layer.rect, *fb, layer.dx, layer.dy);
    }
    // Keep the grid on every usable layer frame. Only the full scan is
    // optional. The successful swap count advances in complete() below.
    if (swaps < 8 || swaps == 9 || swaps == 14 || swaps == 19 ||
        ((swaps + 1) % 30) == 0 || lastSwapLayers > 0) {
      for (uint32_t i = kMaxLayers; i-- > 0;) {
        if (use[i]) {
          lastBlitStat = sampleBlitStat(srcs[i]);
          lastBlitSid = fr.layer[i].surface;
          lastBlitValid = true;
          const uint32_t swap = swaps + 1;
          if (!sparseFullScan || swap <= 10 || swap == 15 || swap == 20 || swap % 30 == 0) {
            const uint64_t start = traceTicks ? traceTicks() : 0;
            lastFullNz = countNonZero(srcs[i], &lastFirstX, &lastFirstY);
            if (traceTicks) lastScanTicks = traceTicks() - start;
            lastFullValid = true;
          }
          // W37B-2: swaps is the pre-increment count: 0 = Swap 1, 9 = Swap 10.
          if (swaps == 0 || swaps == 9) lastBox = scanBox(srcs[i]);
          break;
        }
      }
    }
    return complete(rc);
  }
  uint32_t swapCancel() {
    layer.set = false;
    active = 0;
    activeOwner = nullptr;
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
  void *stOut;             // inline structure output buffer (null = absent)
  uint32_t *stOutBytes;    // in: capacity, out: produced bytes
  // Keep Call a C++11 aggregate. The kernel supplies its IOUserClient*.
  const void *caller;      // nullptr for callers without a connection token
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
  // structIn == -1 (SetParameter) accepts any size; SwapEnd stays exact 0x278.
  if (m->structIn >= 0 && c.stBytes != uint32_t(m->structIn)) return ErrShape;
  if (c.stBytes && !c.st) return ErrArg;
  // structOut >= 0 pins selectors that WRITE a structure (GetDisplayArea, 8).
  // Capacity must cover it; the driver then answers exactly that many bytes.
  if (m->structOut >= 0) {
    if (!c.stOut || !c.stOutBytes) return ErrShape;
    if (*c.stOutBytes < uint32_t(m->structOut)) return ErrShape;
  }
  return Ok;
}

inline void produce(const Call &c, uint32_t n) {
  if (c.nOut) *c.nOut = n;
}

// Pinned inline structure-output size for a selector: >= 0 means dispatch
// writes exactly that many bytes into Call::stOut, -1 means the selector is
// scalar or struct-in only (unlisted selectors fail closed with ErrSelector
// anyway). The kernel shell consults this BEFORE dispatch to decide whether
// to wire the IOKit structureOutput buffer into the Call at all.
inline int32_t structOutBytesFor(uint32_t sel) {
  for (const MethodShape &k : kMethods)
    if (k.sel == sel) return k.structOut;
  return -1;
}

// LE u32 store (unaligned-safe), mirror of rd32.
inline void wr32le(uint8_t *p, uint32_t off, uint32_t v) {
  p[off] = uint8_t(v); p[off + 1] = uint8_t(v >> 8);
  p[off + 2] = uint8_t(v >> 16); p[off + 3] = uint8_t(v >> 24);
}

// Kernel and host share this dispatcher verbatim.
inline uint32_t dispatch(Session &s, Fb *fb, const Call &c) {
  const uint32_t rc = checkShape(c);
  if (rc != Ok) { ++s.rejected; return rc; }
  switch (c.sel) {
    case kSelGetDisplaySize: {
      uint32_t cw, ch;
      // v115 rebase: a direct ls.logicalCanvasOn=true set (legacy API,
      // predates canvasMode) with canvasMode left at its 0 default must
      // still map to the old 1008x1792 canvas, not native.
      canvasDimsForMode(s.canvasMode ? s.canvasMode : (s.logicalCanvasOn ? 1u : 0u), cw, ch);
      c.out[0] = cw;
      c.out[1] = ch;
      produce(c, 2); return Ok;
    }
    case kSelGetID:
      c.out[0] = 0; produce(c, 1); return Ok;
    case kSelIsMainDisplay:
      c.out[0] = 1; produce(c, 1); return Ok;
    case kSelGetLayerDefaultSurface:
      c.out[0] = s.defaultSurface; produce(c, 1); return Ok;  // 0 = none yet
    case kSelSwapBegin: {
      uint64_t id = 0;
      const uint32_t r = s.swapBegin(id, c.caller);
      if (r != Ok) return r;
      c.out[0] = id; produce(c, 1); return Ok;
    }
    case kSelSwapEnd:
      produce(c, 0); return s.swapEndFrame(c.st, c.stBytes, fb, c.caller);
    case kSelSwapCancel:
      produce(c, 0); return s.swapCancel();
    case kSelSetDebugFlags:
      if (c.nOut && *c.nOut >= 1 && c.out) { c.out[0] = 0; produce(c, 1); }
      else produce(c, 0);
      return Ok;
    case kSelSurfaceIsReplaceable:
      c.out[0] = 1; produce(c, 1); return Ok;
    case kSelSetColorRemapMode:
      s.colorRemapMode = uint32_t(c.in[0]); produce(c, 0); return Ok;
    case kSelGetColorRemapMode:
      c.out[0] = s.colorRemapMode; produce(c, 1); return Ok;
    case kSelGetDotPitch:
      // kern_GetDotPitch reads (u32)scalarOut[0]. 294 is the bring-up value
      // from the W29-1 task; its provenance and unit (DPI, 16.16 fixed or
      // micrometres) are both [UNVERIFIED].
      c.out[0] = kDotPitchDpi; produce(c, 1); return Ok;
    case kSelGetDisplayArea: {
      // kern_GetDisplayArea (sel 29): 0 scalars in, 8-byte inline struct out
      // (x5 = &size preloaded with 8). Two u32; field meaning [UNVERIFIED] —
      // the splash geometry width/height is the safe bring-up answer.
      uint8_t *p = static_cast<uint8_t *>(c.stOut);
      uint32_t cw, ch;
      // v115 rebase: same legacy logicalCanvasOn fallback as kSelGetDisplaySize.
      canvasDimsForMode(s.canvasMode ? s.canvasMode : (s.logicalCanvasOn ? 1u : 0u), cw, ch);
      wr32le(p, 0, cw);
      wr32le(p, 4, ch);
      if (c.stOutBytes) *c.stOutBytes = kDisplayAreaStructBytes;
      produce(c, 0);
      return Ok;
    }
    case kSelSPLCSetBrightness:
      s.splcBrightness = uint32_t(c.in[0]); produce(c, 0); return Ok;
    case kSelSPLCGetBrightness:
      c.out[0] = s.splcBrightness; produce(c, 1); return Ok;
    case kSelSetParameter:
      if (c.nOut) produce(c, 0);
      return Ok;
    case kSelSupportedFrameInfo:
    case kSelGetDriverInstance:
      c.out[0] = 0; produce(c, 1); return Ok;
    default:  // SwapWait (copy is synchronous), Signal, SetCanvasSize, notify,
              // RequestPowerChange/EnableStatistics/SetFlags/SetDisplayDevice/
              // Dithering/VideoPowerSavings/BrightnessCorrection/ChangeFrameInfo
      produce(c, 0); return Ok;
  }
}

inline void encodeLumaThumb(const uint8_t luma[18][32], char out[18][33],
                            uint8_t *loOut, uint8_t *hiOut) {
  static const char kHex[] = "0123456789abcdef";
  uint8_t lo = 255, hi = 0;
  for (uint32_t y = 0; y < 18; ++y) {
    for (uint32_t x = 0; x < 32; ++x) {
      const uint8_t v = luma[y][x];
      if (v < lo) lo = v;
      if (v > hi) hi = v;
    }
  }
  const uint32_t span = uint32_t(hi - lo);
  for (uint32_t y = 0; y < 18; ++y) {
    for (uint32_t x = 0; x < 32; ++x) {
      const uint32_t q = span ? (uint32_t(luma[y][x] - lo) * 15u + span / 2u) / span : 0u;
      out[y][x] = kHex[q > 15u ? 15u : q];
    }
    out[y][32] = '\0';
  }
  if (loOut) *loOut = lo;
  if (hiOut) *hiOut = hi;
}

inline uint32_t estimateMhz(uint64_t cycles, uint64_t elapsedNs) {
  if (!elapsedNs) return 0u;
  return uint32_t((cycles * 1000ull) / elapsedNs);
}

// PM8916 ULT_LO_SMPS (type=0x22, sub=0x0d) voltage decode from Linux
// drivers/regulator/qcom_spmi-regulator.c ult_lo_smps_ranges[].
inline uint32_t ultSmpsMicrovolts(uint8_t vrange, uint8_t vset) {
  if (vrange == 0u && vset <= 95u) return 375000u + uint32_t(vset) * 12500u;
  if (vrange == 1u && vset <= 31u) return 750000u + uint32_t(vset) * 25000u;
  return 0u;
}

// PM8916 ULT_NLDO (type=0x21) voltage decode from ult_nldo_ranges[].
inline uint32_t ultNldoMicrovolts(uint8_t vrange, uint8_t vset) {
  if (vrange == 0u && vset <= 93u) return 375000u + uint32_t(vset) * 12500u;
  return 0u;
}

// Strict allowlist for MSM8916 A53PLL L values present in dtb10.dts OPP tables
// (998.4 / 1094.4 / 1152.0 / 1209.6 MHz). Returns safe TURBO-band 8916_s2
// range-0 vset (1.250..1.2875 V, floor=1.2125 V, ceiling=dtb10 ldoa3 max
// 1.2875 V = 0x49), or 0.
inline uint8_t a53TargetVsetForL(uint32_t pllL) {
  switch (pllL) {
    case 52u: return 0x46u;  // 998.4 MHz  -> 1.2500 V
    case 57u: return 0x48u;  // 1094.4 MHz -> 1.2750 V
    case 60u: return 0x49u;  // 1152.0 MHz -> 1.2875 V (clamped to ldoa3 max)
    case 63u: return 0x49u;  // 1209.6 MHz -> 1.2875 V (clamped to ldoa3 max)
    default: return 0u;
  }
}

// SPMI PMIC arbiter v2 command words (bc=0 -> 1 byte).
constexpr uint32_t spmiWriteCmdV2(uint8_t reg) {
  return (0u << 27) | (uint32_t(reg) << 4);  // PMIC_ARB_OP_EXT_WRITEL = 0
}
constexpr uint32_t spmiReadCmdV2(uint8_t reg) {
  return (1u << 27) | (uint32_t(reg) << 4);  // PMIC_ARB_OP_EXT_READL = 1
}

// Guard rail before raising 8916_s2 (VDD_APC): require valid NOM/TURBO start
// voltage, TURBO target inside [1.2125 V, 1.350 V], non-decreasing ramp, and
// VDD_MX (8916_l3) already at or above the target VDD_APC voltage.
inline bool a53VoltageRampSafe(uint32_t s2Uv, uint32_t targetUv, uint32_t l3Uv) {
  return s2Uv >= 1050000u && s2Uv <= 1350000u &&
         targetUv >= 1212500u && targetUv <= 1350000u &&
         targetUv >= s2Uv && l3Uv >= targetUv;
}

// v145: Stock-aligned SPMI arbiter v2 DONE-first polling + bounded -EBUSY
// read retry + verify-before-rewrite write contract (AGY-H54 / AGY-H55).
constexpr uint32_t kSpmiPollLimit = 1000u;
constexpr uint32_t kSpmiReadMaxRetries = 3u;   // up to 4 total obsrvr reads
constexpr uint32_t kSpmiWriteMaxRetries = 2u;  // up to 3 total writes
constexpr uint8_t kSpmiS2MaxVset = 0x49u;      // dtb10 ldoa3 max 1.2875 V
constexpr uint8_t kSpmiS2MaxStep = 2u;         // max +25 mV per step
constexpr uint8_t kSpmiVregOkBit = 0x80u;      // STATUS1 (0x08) bit7
constexpr uint32_t kSpmiVregOkMaxPolls = 20u;  // read-only settle samples
constexpr uint32_t kSpmiVregOkPollUs = 50u;    // about 1 ms per step at most

enum class SpmiPhase : uint8_t { ReadPmic = 0, Wr = 1, Rb = 2, VregOk = 3 };
enum class SpmiOutcome : uint8_t { Ok = 0, Denied = 1, Failure = 2, Dropped = 3, Timeout = 4 };

inline const char *spmiPhaseName(SpmiPhase phase) {
  switch (phase) {
    case SpmiPhase::ReadPmic: return "rdpmic";
    case SpmiPhase::Wr: return "wr";
    case SpmiPhase::Rb: return "rb";
    case SpmiPhase::VregOk: return "vregok";
    default: return "unk";
  }
}

struct SpmiPollResult {
  SpmiOutcome outcome = SpmiOutcome::Timeout;
  uint32_t rawSt32 = 0u;
  uint32_t polls = 0u;
  bool done = false;
};

struct SpmiDiag {
  SpmiPhase phase = SpmiPhase::Wr;
  uint32_t step = 0u;
  uint32_t tryNo = 0u;
  uint32_t polls = 0u;
  bool done = false;
  uint32_t rawSt32 = 0u;
  uint8_t prevVs = 0u;
  uint8_t nextVs = 0u;
  uint8_t hwVs = 0u;
  bool probeOk = false;
  bool hwVsetUnknown = false;
  bool valid = false;
  uint8_t st1 = 0u;        // last STATUS1 sample
  uint32_t vregPolls = 0u;  // STATUS1 samples taken for this step
};

struct SpmiStepResult {
  uint32_t rc = 0u;         // 0=OK, 0x2x=wr, 0x3x=rb, 0x4x=vregok, 0x52=guard
  uint8_t rb = 0u;          // measured 0x41 value when probeOk
  uint8_t st1 = 0u;         // measured 0x08 value when vregok read succeeded
  bool probeOk = false;
  bool noRollback = false;
  SpmiDiag diag = {};
};

// Matches stock pmic_arb_wait_for_done (0xc04b9f90) priority after bit0 DONE:
// bit2 DENIED (-EPERM) -> bit1 FAILURE (-EIO) -> bit3 DROPPED (-EBUSY) -> OK.
inline SpmiOutcome spmiClassifyStatus(bool done, uint32_t rawSt32) {
  if (!done) return SpmiOutcome::Timeout;
  if (rawSt32 & 0x4u) return SpmiOutcome::Denied;
  if (rawSt32 & 0x2u) return SpmiOutcome::Failure;
  if (rawSt32 & 0x8u) return SpmiOutcome::Dropped;
  return SpmiOutcome::Ok;
}

template <typename ReadStatusFn, typename DelayUsFn>
inline SpmiPollResult spmiPollDone(ReadStatusFn &&readStatus, DelayUsFn &&delayUs,
                                   uint32_t maxPolls = kSpmiPollLimit) {
  SpmiPollResult r;
  for (uint32_t p = 0u; p < maxPolls; ++p) {
    const uint32_t st = readStatus();
    r.rawSt32 = st;
    r.polls = p + 1u;
    if ((st & 0x1u) != 0u) {
      r.done = true;
      r.outcome = spmiClassifyStatus(true, st);
      return r;
    }
    delayUs(1u);
  }
  r.done = false;
  r.outcome = SpmiOutcome::Timeout;
  return r;
}

// Strict 0x9 (DONE | DROPPED) only; DENIED (0x4), FAILURE (0x2), and TIMEOUT
// (bit0 == 0) never retry.
inline bool spmiIsRetryableBusy(const SpmiPollResult &r) {
  return r.done && r.outcome == SpmiOutcome::Dropped &&
         (r.rawSt32 & 0xfu) == 0x9u;
}

inline uint32_t spmiReadRetryBackoffUs(uint32_t tryNo) {
  static const uint32_t kBackoff[kSpmiReadMaxRetries] = {50u, 100u, 200u};
  return (tryNo < kSpmiReadMaxRetries) ? kBackoff[tryNo] : 0u;
}

inline uint32_t spmiWriteRetryBackoffUs(uint32_t tryNo) {
  static const uint32_t kBackoff[kSpmiWriteMaxRetries] = {100u, 250u};
  return (tryNo < kSpmiWriteMaxRetries) ? kBackoff[tryNo] : 0u;
}

inline bool spmiRewriteGuardOk(uint8_t prevVs, uint8_t nextVs,
                               uint8_t targetVs, uint32_t l3Uv) {
  if (nextVs < prevVs) return false;
  if (nextVs > targetVs) return false;
  if (targetVs > kSpmiS2MaxVset) return false;
  if (uint32_t(nextVs - prevVs) > uint32_t(kSpmiS2MaxStep)) return false;
  const uint32_t targetUv = ultSmpsMicrovolts(0u, targetVs);
  const uint32_t nextUv = ultSmpsMicrovolts(0u, nextVs);
  if (targetUv == 0u || nextUv == 0u || l3Uv < targetUv) return false;
  return true;
}

template <typename IssueCmdFn, typename ReadStatusFn, typename ReadDataFn,
          typename DelayUsFn>
inline SpmiPollResult spmiObsReadWithRetry(
    SpmiPhase phase, uint32_t step, uint8_t prevVs, uint8_t nextVs,
    IssueCmdFn &&issueCmd, ReadStatusFn &&readStatus, ReadDataFn &&readData,
    DelayUsFn &&delayUs, uint8_t &outVal, SpmiDiag *outDiag = nullptr) {
  SpmiPollResult last;
  for (uint32_t tryNo = 0u; tryNo <= kSpmiReadMaxRetries; ++tryNo) {
    issueCmd();
    last = spmiPollDone(readStatus, delayUs, kSpmiPollLimit);
    if (outDiag) {
      outDiag->phase = phase;
      outDiag->step = step;
      outDiag->tryNo = tryNo;
      outDiag->polls = last.polls;
      outDiag->done = last.done;
      outDiag->rawSt32 = last.rawSt32;
      outDiag->prevVs = prevVs;
      outDiag->nextVs = nextVs;
      outDiag->valid = true;
    }
    if (last.outcome == SpmiOutcome::Ok) {
      outVal = readData();
      if (outDiag && phase == SpmiPhase::Rb) {
        outDiag->hwVs = outVal;
        outDiag->probeOk = true;
      }
      return last;
    }
    if (!spmiIsRetryableBusy(last) || tryNo == kSpmiReadMaxRetries) {
      if (outDiag && phase == SpmiPhase::Rb) {
        outDiag->probeOk = false;
        outDiag->hwVsetUnknown = true;
      }
      return last;
    }
    delayUs(spmiReadRetryBackoffUs(tryNo));
  }
  return last;
}

// live55-hw-probes-15 rc=0x50: write, readback and STATUS1 all completed
// cleanly, so a single VREG_OK sample taken 50 us after the write is not
// enough. Re-read 0x08 until bit7 or the bound. Reads only, never a rewrite.
template <typename IssueCmdFn, typename ReadStatusFn, typename ReadDataFn,
          typename DelayUsFn>
inline SpmiPollResult spmiWaitVregOk(
    uint32_t step, uint8_t prevVs, uint8_t nextVs, IssueCmdFn &&issueCmd,
    ReadStatusFn &&readStatus, ReadDataFn &&readData, DelayUsFn &&delayUs,
    uint8_t &st1, SpmiDiag *outDiag) {
  SpmiPollResult last;
  for (uint32_t n = 0u; n < kSpmiVregOkMaxPolls; ++n) {
    if (n != 0u) delayUs(kSpmiVregOkPollUs);
    last = spmiObsReadWithRetry(SpmiPhase::VregOk, step, prevVs, nextVs,
                                issueCmd, readStatus, readData, delayUs, st1,
                                outDiag);
    if (outDiag) outDiag->vregPolls = n + 1u;
    if (last.outcome != SpmiOutcome::Ok) return last;
    if (outDiag) outDiag->st1 = st1;
    if ((st1 & kSpmiVregOkBit) != 0u) return last;
  }
  return last;
}

template <typename WriteVsetFn, typename ReadWrStatusFn, typename IssueObsReadFn,
          typename ReadObsStatusFn, typename ReadObsDataFn, typename DelayUsFn>
inline SpmiStepResult spmiWriteVerifyStep(
    uint32_t step, uint8_t prevVs, uint8_t nextVs, uint8_t targetVs,
    uint32_t l3Uv, bool allowWriteRetry, WriteVsetFn &&writeVset,
    ReadWrStatusFn &&readWrStatus, IssueObsReadFn &&issueObsRead,
    ReadObsStatusFn &&readObsStatus, ReadObsDataFn &&readObsData,
    DelayUsFn &&delayUs) {
  SpmiStepResult res;
  res.diag.phase = SpmiPhase::Wr;
  res.diag.step = step;
  res.diag.prevVs = prevVs;
  res.diag.nextVs = nextVs;
  res.diag.valid = true;

  if (allowWriteRetry) {
    if (!spmiRewriteGuardOk(prevVs, nextVs, targetVs, l3Uv)) {
      res.rc = 0x52u;
      res.noRollback = true;
      return res;
    }
  } else {
    if (nextVs > prevVs || prevVs > kSpmiS2MaxVset ||
        uint32_t(prevVs - nextVs) > uint32_t(kSpmiS2MaxStep)) {
      res.rc = 0x52u;
      res.noRollback = true;
      return res;
    }
  }

  const uint32_t maxWrRetries = allowWriteRetry ? kSpmiWriteMaxRetries : 0u;
  for (uint32_t tryNo = 0u; tryNo <= maxWrRetries; ++tryNo) {
    writeVset(nextVs);
    const SpmiPollResult wrRes =
        spmiPollDone(readWrStatus, delayUs, kSpmiPollLimit);
    res.diag.phase = SpmiPhase::Wr;
    res.diag.step = step;
    res.diag.tryNo = tryNo;
    res.diag.polls = wrRes.polls;
    res.diag.done = wrRes.done;
    res.diag.rawSt32 = wrRes.rawSt32;
    res.diag.prevVs = prevVs;
    res.diag.nextVs = nextVs;
    res.diag.hwVs = 0u;
    res.diag.probeOk = false;
    res.diag.hwVsetUnknown = false;
    res.diag.valid = true;

    if (wrRes.outcome == SpmiOutcome::Ok) {
      delayUs(50u);
      uint8_t rbVal = 0u;
      const SpmiPollResult rbRes = spmiObsReadWithRetry(
          SpmiPhase::Rb, step, prevVs, nextVs,
          [&]() { issueObsRead(0x41u); }, readObsStatus, readObsData, delayUs,
          rbVal, &res.diag);
      if (rbRes.outcome != SpmiOutcome::Ok) {
        res.rc = 0x30u | (rbRes.rawSt32 & 0xfu);
        res.probeOk = false;
        res.noRollback = true;
        return res;
      }
      res.probeOk = true;
      res.rb = rbVal;
      if (rbVal != nextVs) {
        res.rc = 0x50u;
        res.noRollback = true;
        return res;
      }
      uint8_t st1Val = 0u;
      const SpmiPollResult okRes = spmiWaitVregOk(
          step, prevVs, nextVs, [&]() { issueObsRead(0x08u); }, readObsStatus,
          readObsData, delayUs, st1Val, &res.diag);
      res.diag.hwVs = rbVal;
      res.diag.probeOk = true;
      if (okRes.outcome != SpmiOutcome::Ok) {
        res.rc = 0x40u | (okRes.rawSt32 & 0xfu);
        return res;
      }
      res.st1 = st1Val;
      res.rc = 0u;
      return res;
    }

    if (!spmiIsRetryableBusy(wrRes)) {
      // DENIED (0x4), FAILURE (0x2), TIMEOUT (bit0==0), or mixed error:
      // hard abort without retry or blind rollback.
      res.rc = 0x20u | (wrRes.rawSt32 & 0xfu);
      res.probeOk = false;
      res.noRollback = true;
      return res;
    }

    if (!allowWriteRetry) {
      res.rc = 0x29u;
      res.probeOk = false;
      res.noRollback = true;
      return res;
    }

    // Write hit strict 0x29 (DONE | DROPPED): wait 100 us and probe hwVs.
    delayUs(100u);
    uint8_t hwVs = 0u;
    const SpmiPollResult rbRes = spmiObsReadWithRetry(
        SpmiPhase::Rb, step, prevVs, nextVs,
        [&]() { issueObsRead(0x41u); }, readObsStatus, readObsData, delayUs,
        hwVs, &res.diag);
    if (rbRes.outcome != SpmiOutcome::Ok) {
      // W4: hardware VSET unknown; hard abort, preserve 0x29, no rewrite/rollback.
      res.rc = 0x29u;
      res.probeOk = false;
      res.noRollback = true;
      res.diag.hwVsetUnknown = true;
      return res;
    }
    res.probeOk = true;
    res.rb = hwVs;
    res.diag.hwVs = hwVs;
    res.diag.probeOk = true;

    if (hwVs == nextVs) {
      // W1: write already landed; do not rewrite; verify 0x08 VREG_OK.
      uint8_t st1Val = 0u;
      const SpmiPollResult okRes = spmiWaitVregOk(
          step, prevVs, nextVs, [&]() { issueObsRead(0x08u); }, readObsStatus,
          readObsData, delayUs, st1Val, &res.diag);
      res.diag.hwVs = hwVs;
      res.diag.probeOk = true;
      if (okRes.outcome != SpmiOutcome::Ok) {
        res.rc = 0x40u | (okRes.rawSt32 & 0xfu);
        return res;
      }
      res.st1 = st1Val;
      res.rc = 0u;
      return res;
    }

    if (hwVs != prevVs) {
      // W3: third value observed; hard abort, no rewrite and no rollback.
      res.rc = 0x29u;
      res.noRollback = true;
      return res;
    }

    // W2: hwVs == prevVs confirmed write did not land.
    if (tryNo == maxWrRetries) {
      res.rc = 0x29u;
      res.diag.phase = SpmiPhase::Wr;
      res.diag.tryNo = tryNo;
      res.diag.polls = wrRes.polls;
      res.diag.done = wrRes.done;
      res.diag.rawSt32 = wrRes.rawSt32;
      res.diag.hwVs = hwVs;
      res.diag.probeOk = true;
      res.noRollback = false;
      return res;
    }
    if (!spmiRewriteGuardOk(prevVs, nextVs, targetVs, l3Uv)) {
      res.rc = 0x52u;
      res.noRollback = true;
      return res;
    }
    delayUs(spmiWriteRetryBackoffUs(tryNo));
  }
  return res;
}

}  // namespace displaycore

#endif  // QCOMDISPLAY_DISPLAYCORE_H
