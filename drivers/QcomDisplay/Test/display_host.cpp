// SPDX-License-Identifier: BSD-2-Clause-Patent
// Host acceptance for DisplayCore.h (the code the kernel shell runs).
// Build (also -std=c++11 / -std=c++14):
//   clang++ -std=c++17 -Wall -Wextra -Werror -fsanitize=address,undefined \
//     -fno-sanitize-recover=all Test/display_host.cpp -o display_host
#include "../DisplayCore.h"
#include <assert.h>
#include <stdio.h>
#include <string.h>

#include <vector>

using namespace displaycore;

// W35B-2: BlitStat has no operator== (header stays a plain C++11 POD).
static bool blitStatEqual(const BlitStat &a, const BlitStat &b) {
  return a.nz == b.nz && a.sum == b.sum && a.px0 == b.px0 && a.pxQ1 == b.pxQ1 &&
         a.pxMid == b.pxMid;
}

static uint32_t call(Session &s, Fb *fb, uint32_t sel, const uint64_t *in,
                     uint32_t nIn, uint64_t *out, uint32_t cap, uint32_t *got,
                     const void *st = nullptr, uint32_t stBytes = 0) {
  uint32_t n = cap;
  Call c = {sel, in, nIn, out, &n, st, stBytes, nullptr, nullptr, nullptr};
  const uint32_t rc = dispatch(s, fb, c);
  if (got) *got = n;
  return rc;
}

// Struct-output variant (W29-1): `soCap` seeds *stOutBytes, `soGot` receives
// the produced byte count. A null so means the client passed no struct buffer.
static uint32_t callS(Session &s, Fb *fb, uint32_t sel, void *so,
                      uint32_t soCap, uint32_t *soGot, uint32_t *structOutSize,
                      const uint64_t *in = nullptr, uint32_t nIn = 0,
                      uint64_t *out = nullptr, uint32_t cap = 0) {
  uint32_t n = cap, sz = soCap;
  Call c = {sel, in, nIn, out, &n, nullptr, 0, so, so ? &sz : nullptr, nullptr};
  const uint32_t rc = dispatch(s, fb, c);
  if (soGot) *soGot = sz;
  if (structOutSize) *structOutSize = n;
  return rc;
}

// ---- SwapEnd wire builder (W8-2 offsets) ----
static void put32(std::vector<uint8_t> &t, uint32_t off, uint32_t v) {
  t[off] = uint8_t(v); t[off + 1] = uint8_t(v >> 8);
  t[off + 2] = uint8_t(v >> 16); t[off + 3] = uint8_t(v >> 24);
}
static void putRect(std::vector<uint8_t> &t, uint32_t off, Rect r) {
  put32(t, off, r.x); put32(t, off + 4, r.y);
  put32(t, off + 8, r.w); put32(t, off + 12, r.h);
}
static std::vector<uint8_t> frame(uint32_t swapId) {
  std::vector<uint8_t> t(kSwapEndStructBytes, 0);
  put32(t, kOffSwapId, swapId);
  return t;
}
static void addLayer(std::vector<uint8_t> &t, uint32_t i, uint32_t surf,
                     Rect src, Rect dst, uint32_t xf = 0) {
  put32(t, kOffSurfaceIds + 4 * i, surf);
  putRect(t, kOffDstRects + 16 * i, dst);
  put32(t, kOffValid + 4 * i, 1);
  putRect(t, kOffSrcRects + 16 * i, src);
  put32(t, kOffTransform + 4 * i, xf);
  uint32_t m = 0;
  memcpy(&m, &t[kOffEnableMask], 4);
  put32(t, kOffEnableMask, m | (1u << i));
}

// ---- test surface provider (stands in for QcomIOSurface) ----
struct Surf { uint32_t id; Src s; };
static std::vector<Surf> gSurf;
static int gResolverCalls = 0;
static bool resolver(void *ctx, uint32_t id, Src *out) {
  ++gResolverCalls;
  assert(ctx == &gSurf);
  for (size_t i = 0; i < gSurf.size(); ++i)
    if (gSurf[i].id == id) { *out = gSurf[i].s; return true; }
  return false;
}

static const uint32_t W = 4, H = 3, SS = W * 4 + 8;
// BGRA pattern: b = 0x10+x, g = 0x20+y, r = tag
static std::vector<uint8_t> pattern(uint8_t tag) {
  std::vector<uint8_t> v(SS * H, 0xee);
  for (uint32_t y = 0; y < H; ++y)
    for (uint32_t x = 0; x < W; ++x) {
      uint8_t *p = &v[y * SS + x * 4];
      p[0] = uint8_t(0x10 + x); p[1] = uint8_t(0x20 + y); p[2] = tag; p[3] = 0x80;
    }
  return v;
}

static std::vector<uint8_t> *gMem = nullptr;
// r8g8b8 store of source pixel (sx,sy) with tag
static bool pxIs(uint32_t x, uint32_t y, uint8_t tag, uint32_t sx, uint32_t sy) {
  const uint8_t *d = &(*gMem)[y * kStride + x * 3];
  return d[0] == tag && d[1] == 0x20 + sy && d[2] == 0x10 + sx;
}

static uint64_t begin(Session &s, Fb &fb) {
  uint64_t out[1]; uint32_t got;
  assert(call(s, &fb, kSelSwapBegin, nullptr, 0, out, 1, &got) == Ok);
  return out[0];
}
static uint32_t end(Session &s, Fb &fb, const std::vector<uint8_t> &t,
                    uint32_t bytes = kSwapEndStructBytes) {
  uint64_t out[1]; uint32_t got;
  return call(s, &fb, kSelSwapEnd, nullptr, 0, out, 0, &got, t.data(), bytes);
}

// Scripted SPMI channel: each CMD write starts the next attempt, and every
// STATUS read consumes that attempt's script (the last value then repeats).
struct SpmiFake {
  std::vector<std::vector<uint32_t>> attempts;
  uint32_t cmdWrites = 0, wdataWrites = 0, statusReads = 0, barriers = 0;
  uint32_t lastWdata = 0, lastCmd = 0;
  size_t pos = 0;
  uint32_t read32(uint32_t off) {
    assert(off == kSpmiOffStatus);
    ++statusReads;
    assert(cmdWrites >= 1 && cmdWrites <= attempts.size());
    const std::vector<uint32_t> &a = attempts[cmdWrites - 1];
    const uint32_t v = a[pos < a.size() ? pos : a.size() - 1];
    ++pos;
    return v;
  }
  void write32(uint32_t off, uint32_t v) {
    if (off == kSpmiOffWdata0) {
      ++wdataWrites;
      lastWdata = v;
    } else {
      assert(off == kSpmiOffCmd);
      ++cmdWrites;
      lastCmd = v;
      pos = 0;
    }
  }
  void barrier() { ++barriers; }
  void delayUs(uint32_t) {}
};

static void testSpmiTransact() {
  const uint8_t vs = 0x40u;
  const uint32_t cmd = spmiWriteCmdV2(0x41u);
  auto run = [&](const std::vector<std::vector<uint32_t>> &script, SpmiFake &io) {
    io.attempts = script;
    return spmiTransact(io, cmd, &vs);
  };
  {  // plain completion after two busy polls
    SpmiFake io;
    const SpmiXfer x = run({{0u, 0u, 1u}}, io);
    assert(x.ok && x.st == 1u && x.drops == 0u);
    assert(io.cmdWrites == 1 && io.wdataWrites == 1 && io.statusReads == 3);
    assert(io.lastCmd == cmd && io.lastWdata == vs && io.barriers == 1);
  }
  {  // live52d: STATUS 0x8 without DONE must not end the wait
    SpmiFake io;
    const SpmiXfer x = run({{8u, 8u, 1u}}, io);
    assert(x.ok && x.st == 1u && x.drops == 0u);
    assert(io.cmdWrites == 1 && io.statusReads == 3);
  }
  {  // DONE never follows 0x8: re-issue, second attempt completes
    SpmiFake io;
    const SpmiXfer x = run({{8u}, {1u}}, io);
    assert(x.ok && x.st == 1u && x.drops == 1u);
    assert(io.cmdWrites == 2 && io.wdataWrites == 2);
    assert(io.statusReads == kSpmiDonePolls + 1u);
  }
  {  // DONE|DROPPED: re-issued, bounded
    SpmiFake io;
    const SpmiXfer x = run({{9u}, {9u}, {9u}, {9u}, {1u}}, io);
    assert(!x.ok && x.st == 9u && x.drops == kSpmiMaxAttempts);
    assert(io.cmdWrites == kSpmiMaxAttempts);
  }
  {  // FAILURE and DENIED are final, even next to DROPPED
    const uint32_t fatal[4] = {3u, 5u, 11u, 2u};
    for (int i = 0; i < 4; ++i) {
      SpmiFake io;
      const SpmiXfer x = run({{fatal[i]}, {1u}}, io);
      assert(!x.ok && x.st == fatal[i] && io.cmdWrites == 1);
    }
  }
  {  // silent timeout: no re-issue while the command may still be in flight
    SpmiFake io;
    const SpmiXfer x = run({{0u}, {1u}}, io);
    assert(!x.ok && x.st == 0u && x.drops == 0u);
    assert(io.cmdWrites == 1 && io.statusReads == kSpmiDonePolls);
  }
  {  // read command writes no WDATA and issues no barrier
    SpmiFake io;
    io.attempts = {{1u}};
    const SpmiXfer x = spmiTransact(io, spmiReadCmdV2(0x41u), nullptr);
    assert(x.ok && io.wdataWrites == 0 && io.barriers == 0);
    assert(io.lastCmd == 0x08000410u);
  }
  assert(a53ProbeOnRamp(0x3eu, 0x49u, 0x3eu));
  assert(a53ProbeOnRamp(0x3eu, 0x49u, 0x49u));
  assert(!a53ProbeOnRamp(0x3eu, 0x49u, 0x3du));
  assert(!a53ProbeOnRamp(0x3eu, 0x49u, 0x4au));
  puts("35. SPMI arbiter wait-for-DONE, bounded DROPPED re-issue, probe range: ok");
}

int main() {
  // exact-size heap buffer: ASan flags any byte past the retained window.
  std::vector<uint8_t> mem(kSize, 0x5a);
  gMem = &mem;
  Fb fb = {mem.data(), kSize, kWidth, kHeight, kStride, Order::RGB};

  // 1. retained splash geometry
  assert(validateGeometry(kSplashBase, 720, 1280, 2160, 24));
  assert(!validateGeometry(kSplashBase, 720, 1280, 2160, 32));
  assert(!validateGeometry(kSplashBase, 1080, 1920, 3240, 24));
  assert(!validateGeometry(kSplashBase + 1, 720, 1280, 2160, 24));
  assert(!validateGeometry(kSplashBase - 0x1000, 720, 1280, 2160, 24));
  assert(!validateGeometry(kWindowEnd - 0x1000, 720, 1280, 2160, 24));
  assert(!validateGeometry(0xFFFFFFFFFFFFF000ull, 720, 1280, 2160, 24));
  assert(validateGeometry(kWindowEnd - kSize, 720, 1280, 2160, 24) ==
         ((kWindowEnd - kSize) % 4096 == 0));
  puts("1. splash 0x83200000 720x1280x24 bounds: ok");

  Session s;
  uint64_t out[4];
  uint32_t got;
  // 2. open-time queries
  assert(call(s, &fb, kSelGetDisplaySize, nullptr, 0, out, 2, &got) == Ok);
  assert(got == 2 && out[0] == 720 && out[1] == 1280);
  assert(call(s, &fb, kSelGetID, nullptr, 0, out, 1, &got) == Ok && out[0] == 0);
  assert(call(s, &fb, kSelIsMainDisplay, nullptr, 0, out, 1, &got) == Ok && out[0] == 1);
  uint64_t lin[2] = {0, 0};
  out[0] = 0xdead;
  assert(call(s, &fb, kSelGetLayerDefaultSurface, lin, 2, out, 1, &got) == Ok);
  assert(got == 1 && out[0] == 0);  // unset -> 0
  s.defaultSurface = 0x1234;
  assert(call(s, &fb, kSelGetLayerDefaultSurface, lin, 2, out, 1, &got) == Ok);
  assert(got == 1 && out[0] == 0x1234);  // configured id
  s.defaultSurface = 0;
  assert(s.lastSwapLayers == 0 && s.lastSwapIds[0] == 0);
  puts("2. GetDisplaySize/GetID/IsMainDisplay/GetLayerDefaultSurface: ok");

  // 3. shape enforcement (fail closed)
  assert(call(s, &fb, kSelGetDisplaySize, nullptr, 0, out, 1, &got) == ErrShape);
  assert(call(s, &fb, kSelGetDisplaySize, lin, 1, out, 2, &got) == ErrShape);
  assert(call(s, &fb, 999, nullptr, 0, out, 4, &got) == ErrSelector);
  assert(call(s, &fb, kSelGetDisplaySize, nullptr, 1, out, 2, &got) == ErrShape);
  assert(call(s, &fb, kSelSwapEnd, nullptr, 0, out, 0, &got, nullptr, kSwapEndStructBytes) == ErrArg);
  puts("3. selector/scalar/struct shape rejection: ok");

  // 4. Phase-2 path: SetLayer + empty-mask SwapEnd -> BGRA32->r8g8b8 blit
  std::vector<uint8_t> src = pattern(0x30);
  Src sv = {src.data(), src.size(), W, H, SS};
  const uint64_t id = begin(s, fb);
  assert(id == 1);
  // W34B-2: a second Begin self-heals (drops the stale swap) instead of failing.
  assert(call(s, &fb, kSelSwapBegin, nullptr, 0, out, 1, &got) == Ok);
  assert(out[0] != id && s.active == out[0] && !s.layer.set);
  const uint64_t id2 = out[0];
  assert(s.setLayer(id + 7, sv, Rect{0, 0, W, H}, 10, 20) == ErrState);
  assert(s.setLayer(id, sv, Rect{0, 0, W, H}, 10, 20) == ErrState);  // stale id
  assert(s.setLayer(id2, sv, Rect{0, 0, W, H}, 10, 20) == Ok);
  std::vector<uint8_t> tx = frame(uint32_t(id2));
  assert(end(s, fb, tx, 0x277) == ErrShape);
  assert(s.active == id2);  // shape failure is refused in dispatch, swap stays
  assert(end(s, fb, tx) == Ok);
  assert(s.swaps == 1 && s.active == 0 && s.completed == id2);
  for (uint32_t y = 0; y < H; ++y)
    for (uint32_t x = 0; x < W; ++x) assert(pxIs(10 + x, 20 + y, 0x30, x, y));
  assert(mem[20 * kStride + 9 * 3 + 2] == 0x5a && mem[20 * kStride + 14 * 3] == 0x5a);
  assert(mem[19 * kStride + 10 * 3] == 0x5a);
  puts("4. SwapBegin/SetLayer/SwapEnd BGRA32->r8g8b8 blit: ok");

  // 5. round trip 24bpp -> BGRA32, both byte orders
  std::vector<uint8_t> back(W * H * 4);
  assert(readBGRA(fb, Rect{10, 20, W, H}, back.data(), back.size()) == Ok);
  for (uint32_t y = 0; y < H; ++y)
    for (uint32_t x = 0; x < W; ++x)
      assert(memcmp(&back[(y * W + x) * 4], &src[y * SS + x * 4], 3) == 0 &&
             back[(y * W + x) * 4 + 3] == 0xff);
  Fb bgr = fb; bgr.order = Order::BGR;
  assert(blitBGRA(sv, Rect{0, 0, W, H}, bgr, 0, 0) == Ok);
  assert(mem[0] == 0x10 && mem[2] == 0x30);
  assert(readBGRA(bgr, Rect{0, 0, W, H}, back.data(), back.size()) == Ok);
  assert(memcmp(&back[0], &src[0], 3) == 0);
  assert(readBGRA(fb, Rect{0, 0, W, H}, back.data(), back.size() - 1) == ErrBounds);
  puts("5. BGR888<->BGRA32 conversion both orders: ok");

  // 6. fail-closed OOB: nothing written
  std::vector<uint8_t> snap = mem;
  const Rect bad[] = {{720, 0, 1, 1}, {0, 1280, 1, 1}, {0xFFFFFFFFu, 0, 1, 1},
                      {0, 0xFFFFFFF0u, 1, 1}};
  for (const Rect &r : bad)
    assert(blitBGRA(sv, Rect{0, 0, 1, 1}, fb, r.x, r.y) == ErrBounds);
  assert(!rectInside(Rect{0, 0xFFFFFFF0u, 1, 0x20}, 720, 1280));
  assert(blitBGRA(sv, Rect{0, 0, W, H}, fb, 717, 0) == ErrBounds);
  assert(blitBGRA(sv, Rect{0, 0, W, H}, fb, 0, 1278) == ErrBounds);
  assert(blitBGRA(sv, Rect{0, 0, W, H}, fb, 0xFFFFFFFFu, 0) == ErrBounds);
  assert(blitBGRA(sv, Rect{1, 0, W, H}, fb, 0, 0) == ErrBounds);
  assert(blitBGRA(sv, Rect{0, 0, 0, H}, fb, 0, 0) == ErrBounds);
  Src shortSrc = {src.data(), src.size() - 1, W, H, SS};
  assert(blitBGRA(shortSrc, Rect{0, 0, W, H}, fb, 0, 0) == ErrBounds);
  Src thin = {src.data(), src.size(), W, H, W * 4 - 1};
  assert(blitBGRA(thin, Rect{0, 0, 1, 1}, fb, 0, 0) == ErrBounds);
  Fb shortFb = fb; shortFb.bytes = kSize - 1;
  assert(blitBGRA(sv, Rect{0, 0, 1, 1}, shortFb, 0, 0) == ErrBounds);
  Fb nul = fb; nul.px = nullptr;
  assert(blitBGRA(sv, Rect{0, 0, 1, 1}, nul, 0, 0) == ErrArg);
  assert(mem == snap);
  {  // OOB Phase-2 layer through the session: swap completes, no write
    const uint64_t i2 = begin(s, fb);
    assert(s.setLayer(i2, sv, Rect{0, 0, W + 1, H}, 0, 0) == ErrBounds);
    assert(s.setLayer(i2, sv, Rect{0, 0, W, H}, 718, 0) == Ok);
    std::vector<uint8_t> t2 = frame(uint32_t(i2));
    assert(end(s, fb, t2) == ErrBounds);
    assert(mem == snap && s.active == 0 && s.swaps == 1);
    assert(end(s, fb, t2) == ErrState);
  }
  puts("6. fail-closed OOB rejection (no byte written): ok");

  // 7. cancel + id wrap
  begin(s, fb);
  assert(call(s, &fb, kSelSwapCancel, nullptr, 0, out, 0, &got) == Ok && s.active == 0);
  s.nextId = 0xFFFFFFFFu;
  uint64_t a, b;
  assert(s.swapBegin(a) == Ok && s.swapCancel() == Ok && s.swapBegin(b) == Ok);
  assert(a == 0xFFFFFFFFu && b == 1);
  s.swapCancel();
  puts("7. SwapCancel and swap-id wrap (never 0): ok");

  // 8. full-frame blit touches exactly the window
  {
    std::vector<uint8_t> full(720u * 4 * 1280, 0xcc);
    Src fs = {full.data(), full.size(), 720, 1280, 720 * 4};
    assert(blitBGRA(fs, Rect{0, 0, 720, 1280}, fb, 0, 0) == Ok);
    assert(mem.front() == 0xcc && mem.back() == 0xcc);
  }
  puts("8. full 720x1280 frame inside retained window: ok");

  // ---- W9-4: SwapEnd 0x278 wire parser + surface resolver ----
  std::vector<uint8_t> pa = pattern(0xa1), pb = pattern(0xb2), pc = pattern(0xc3);
  gSurf.push_back(Surf{7, Src{pa.data(), pa.size(), W, H, SS}});
  gSurf.push_back(Surf{8, Src{pb.data(), pb.size(), W, H, SS}});
  gSurf.push_back(Surf{9, Src{pc.data(), pc.size(), W, H, SS}});
  // a provider whose surface is insane (stride too small) must be dropped
  gSurf.push_back(Surf{10, Src{pa.data(), pa.size(), W, H, 4}});
  s.resolver.fn = resolver;
  s.resolver.ctx = &gSurf;
  std::fill(mem.begin(), mem.end(), 0x5a);

  // 9. valid 1-layer
  {
    const uint64_t i = begin(s, fb);
    std::vector<uint8_t> t = frame(uint32_t(i));
    addLayer(t, 0, 7, Rect{0, 0, W, H}, Rect{100, 200, W, H});
    const uint32_t sw = s.swaps;
    assert(end(s, fb, t) == Ok && s.swaps == sw + 1 && s.active == 0);
    assert(s.lastSwapLayers == 1 && s.lastSwapIds[0] == 7 && s.lastSwapIds[1] == 0 &&
           s.lastSwapIds[2] == 0);
    for (uint32_t y = 0; y < H; ++y)
      for (uint32_t x = 0; x < W; ++x) assert(pxIs(100 + x, 200 + y, 0xa1, x, y));
    assert(mem[200 * kStride + 99 * 3] == 0x5a && mem[200 * kStride + 104 * 3] == 0x5a);
    assert(mem[203 * kStride + 100 * 3] == 0x5a);
  }
  puts("9. SwapEnd 1-layer (surface@0x44 dst@0x50 src@0x98 mask@0xc8): ok");

  // 10. 3-layer composite, layer order 0 -> 2 (2 on top where overlapping)
  {
    const uint64_t i = begin(s, fb);
    std::vector<uint8_t> t = frame(uint32_t(i));
    addLayer(t, 0, 7, Rect{0, 0, W, H}, Rect{0, 400, W, H});
    addLayer(t, 1, 8, Rect{0, 0, W, H}, Rect{20, 400, W, H});
    addLayer(t, 2, 9, Rect{0, 0, W, H}, Rect{2, 400, W, H});  // overlaps 0
    assert(end(s, fb, t) == Ok);
    assert(s.lastSwapLayers == 3 && s.lastSwapIds[0] == 7 && s.lastSwapIds[1] == 8 &&
           s.lastSwapIds[2] == 9);
    assert(pxIs(0, 400, 0xa1, 0, 0) && pxIs(1, 402, 0xa1, 1, 2));
    for (uint32_t y = 0; y < H; ++y)
      for (uint32_t x = 0; x < W; ++x) {
        assert(pxIs(20 + x, 400 + y, 0xb2, x, y));
        assert(pxIs(2 + x, 400 + y, 0xc3, x, y));
      }
  }
  puts("10. SwapEnd 3-layer composite (mask 0x7): ok");

  // 11. transformed / scaled / clipped dst rects
  {
    const uint64_t i = begin(s, fb);
    std::vector<uint8_t> t = frame(uint32_t(i));
    addLayer(t, 0, 7, Rect{0, 0, W, H}, Rect{300, 300, W, H}, 1);      // flip X
    addLayer(t, 1, 8, Rect{0, 0, W, H}, Rect{400, 400, 2 * W, 2 * H});  // 2x
    addLayer(t, 2, 9, Rect{0, 0, W, H}, Rect{500, 500, H, W}, 4);      // transpose
    assert(end(s, fb, t) == Ok);
    for (uint32_t v = 0; v < H; ++v)
      for (uint32_t u = 0; u < W; ++u) assert(pxIs(300 + u, 300 + v, 0xa1, W - 1 - u, v));
    for (uint32_t v = 0; v < 2 * H; ++v)
      for (uint32_t u = 0; u < 2 * W; ++u) assert(pxIs(400 + u, 400 + v, 0xb2, u / 2, v / 2));
    for (uint32_t v = 0; v < W; ++v)
      for (uint32_t u = 0; u < H; ++u) assert(pxIs(500 + u, 500 + v, 0xc3, v, u));
    assert(mem[500 * kStride + 503 * 3] == 0x5a);
    // clipped source sub-rect + flip Y, at the panel's bottom-right corner
    const uint64_t j = begin(s, fb);
    std::vector<uint8_t> t2 = frame(uint32_t(j));
    addLayer(t2, 0, 8, Rect{1, 1, 2, 2}, Rect{718, 1278, 2, 2}, 2);
    assert(end(s, fb, t2) == Ok);
    assert(s.lastSwapLayers == 1 && s.lastSwapIds[0] == 8 && s.lastSwapIds[2] == 0);
    assert(pxIs(718, 1278, 0xb2, 1, 2) && pxIs(719, 1279, 0xb2, 2, 1));
    assert(mem[1277 * kStride + 718 * 3] == 0x5a);  // row above untouched
    assert(mem[1278 * kStride + 717 * 3] == 0x5a);  // column left untouched
  }
  puts("11. transform 0xd8 (flipX/2x scale/transpose/flipY clip): ok");

  // 12-14: malformed structs. Nothing may be written.
  snap = mem;
  {
    const uint64_t i = begin(s, fb);
    std::vector<uint8_t> t = frame(uint32_t(i));
    addLayer(t, 0, 7, Rect{0, 0, W, H}, Rect{0, 0, W, H});
    // 12. struct size < 0x278 (and > 0x278): refused, swap stays open
    assert(end(s, fb, t, 0x277) == ErrShape && s.active == i);
    assert(end(s, fb, t, 0x40) == ErrShape && s.active == i);
    std::vector<uint8_t> big(0x279, 0);
    memcpy(big.data(), t.data(), t.size());
    assert(end(s, fb, big, 0x279) == ErrShape && s.active == i);
    SwapFrame pf;
    assert(parseSwapEnd(nullptr, kSwapEndStructBytes, pf) == ErrArg);
    assert(parseSwapEnd(t.data(), kSwapEndStructBytes, pf) == Ok);
    assert(pf.swapId == uint32_t(i) && pf.mask == 1 && pf.layer[0].surface == 7);
    puts("12. SwapEnd size != 0x278 / null struct rejected: ok");

    // 13. W34B-2: a failed SwapEnd CONSUMES the swap (active == 0) so the
    // next SwapBegin can never deadlock. Strict-mask/valid checks are lenient
    // (kStrictSwapEnd == false): see section 18. transform > 7 still fails.
    static_assert(!kStrictSwapEnd, "host suite locks the lenient default");
    std::vector<uint8_t> m = t;
    put32(m, kOffTransform, 8);
    assert(end(s, fb, m) == ErrArg && s.active == 0);
    uint64_t i13 = begin(s, fb);
    // invalid swap id: 0 and stale, both consume the open swap
    m = frame(0);
    addLayer(m, 0, 7, Rect{0, 0, W, H}, Rect{0, 0, W, H});
    assert(end(s, fb, m) == ErrState && s.active == 0);
    i13 = begin(s, fb);
    m = frame(uint32_t(i13) + 1);
    addLayer(m, 0, 7, Rect{0, 0, W, H}, Rect{0, 0, W, H});
    assert(end(s, fb, m) == ErrState && s.active == 0);
    assert(end(s, fb, m) == ErrState);  // no open swap: still refused
    puts("13. transform/swap id rejected, swap consumed (active==0): ok");

    // 14. OOB rects (dst panel 720x1280, negative i32, src vs surface)
    const Rect oob[] = {{718, 0, W, H}, {0, 1278, W, H}, {720, 0, 1, 1},
                        {0, 0, 0, 1}, {0, 0, 721, 1}, {0xFFFFFFFFu, 0, 1, 1},
                        {0, 0x80000000u, 1, 1}, {0, 0, 0x7FFFFFFFu, 0x7FFFFFFFu}};
    for (const Rect &r : oob) {
      const uint64_t ib = begin(s, fb);
      m = frame(uint32_t(ib));
      addLayer(m, 0, 7, Rect{0, 0, W, H}, r);
      assert(end(s, fb, m) == ErrBounds && s.active == 0);
    }
    {
      uint64_t ib = begin(s, fb);
      m = frame(uint32_t(ib));
      addLayer(m, 0, 7, Rect{0xFFFFFFFCu, 0, 4, 3}, Rect{0, 0, W, H});
      assert(end(s, fb, m) == ErrBounds && s.active == 0);
      ib = begin(s, fb);
      m = frame(uint32_t(ib));
      addLayer(m, 0, 7, Rect{0, 0, 0, 3}, Rect{0, 0, W, H});
      assert(end(s, fb, m) == ErrBounds && s.active == 0);
    }
    assert(mem == snap);
    {  // re-open for the resolved-surface case below
      const uint64_t ib = begin(s, fb);
      t = frame(uint32_t(ib));
      addLayer(t, 0, 7, Rect{0, 0, W, H}, Rect{0, 0, W, H});
    }
    // src exceeds the *resolved* surface: well-formed -> consumed, no write
    // (all-or-nothing: a valid layer 1 is not drawn either)
    m = t; putRect(m, kOffSrcRects, Rect{1, 0, W, H});
    addLayer(m, 1, 8, Rect{0, 0, W, H}, Rect{50, 50, W, H});
    const uint32_t rj = s.rejected;
    assert(end(s, fb, m) == ErrBounds && s.active == 0 && s.rejected == rj + 1);
    assert(mem == snap);
    assert(end(s, fb, m) == ErrState);
  }
  puts("14. OOB / negative / overflow rects fail closed (no byte written): ok");

  // 15. null surface fallback -> safe no-op
  {
    // unknown id, id 0 (clear) and insane provider surface: dropped, Ok
    uint64_t i = begin(s, fb);
    std::vector<uint8_t> t = frame(uint32_t(i));
    addLayer(t, 0, 99, Rect{0, 0, W, H}, Rect{0, 0, W, H});
    addLayer(t, 1, 0, Rect{0, 0, W, H}, Rect{8, 0, W, H});
    addLayer(t, 2, 10, Rect{0, 0, W, H}, Rect{16, 0, W, H});
    const uint32_t d0 = s.dropped, sw = s.swaps;
    assert(end(s, fb, t) == Ok && s.dropped == d0 + 3 && s.swaps == sw + 1);
    assert(mem == snap);
    // no resolver registered at all: never called, dropped, Ok
    s.resolver.fn = nullptr; s.resolver.ctx = nullptr;
    const int calls = gResolverCalls;
    i = begin(s, fb);
    t = frame(uint32_t(i));
    addLayer(t, 0, 7, Rect{0, 0, W, H}, Rect{0, 0, W, H});
    assert(end(s, fb, t) == Ok && gResolverCalls == calls);
    assert(mem == snap);
    // null framebuffer: parse/resolve still run, nothing touched
    s.resolver.fn = resolver; s.resolver.ctx = &gSurf;
    i = begin(s, fb);
    t = frame(uint32_t(i));
    addLayer(t, 0, 7, Rect{0, 0, W, H}, Rect{0, 0, W, H});
    uint32_t n = 0;
    Call c = {kSelSwapEnd, nullptr, 0, out, &n, t.data(), kSwapEndStructBytes,
              nullptr, nullptr, nullptr};
    assert(dispatch(s, nullptr, c) == Ok && s.active == 0);
    assert(mem == snap);
  }
  puts("15. null/unknown surface + null resolver -> safe no-op: ok");

  // 16. W28B-1 verified IOMobileFramebuffer selectors
  {
    Session q;
    uint64_t o[4] = {0, 0, 0, 0};
    uint32_t g = 0;
    const uint64_t one[1] = {1};
    const uint64_t two[2] = {1, 2};
    // scalar-only "Ok" selectors: shape (in, out, struct) is enforced
    assert(call(q, &fb, kSelRequestPowerChange, one, 1, o, 0, &g) == Ok && g == 0);
    assert(call(q, &fb, kSelEnableStatistics, one, 1, o, 0, &g) == Ok && g == 0);
    assert(call(q, &fb, kSelSetFlags, two, 2, o, 0, &g) == Ok && g == 0);
    assert(call(q, &fb, kSelSetDisplayDevice, one, 1, o, 0, &g) == Ok && g == 0);
    assert(call(q, &fb, kSelEnableDisableDithering, one, 1, o, 0, &g) == Ok && g == 0);
    assert(call(q, &fb, kSelEnableDisableVideoPowerSavings, one, 1, o, 0, &g) == Ok && g == 0);
    assert(call(q, &fb, kSelSetBrightnessCorrection, one, 1, o, 0, &g) == Ok && g == 0);
    assert(call(q, &fb, kSelChangeFrameInfo, two, 2, o, 0, &g) == Ok && g == 0);
    // wrong arity fails closed
    assert(call(q, &fb, kSelRequestPowerChange, two, 2, o, 0, &g) == ErrShape);
    assert(call(q, &fb, kSelSetFlags, one, 1, o, 0, &g) == ErrShape);
    assert(call(q, &fb, kSelChangeFrameInfo, nullptr, 0, o, 0, &g) == ErrShape);
    // SetDebugFlags: (2 in, -1 out): capacity>=1 -> one zero; capacity 0 -> none
    o[0] = 0xdead;
    assert(call(q, &fb, kSelSetDebugFlags, two, 2, o, 1, &g) == Ok && g == 1 && o[0] == 0);
    assert(call(q, &fb, kSelSetDebugFlags, two, 2, o, 0, &g) == Ok && g == 0);
    // SurfaceIsReplaceable -> 1
    o[0] = 0xdead;
    assert(call(q, &fb, kSelSurfaceIsReplaceable, one, 1, o, 1, &g) == Ok && g == 1 && o[0] == 1);
    // SupportedFrameInfo -> 0 (1 in, 1 out, 0 struct)
    o[0] = 0xdead;
    assert(call(q, &fb, kSelSupportedFrameInfo, one, 1, o, 1, &g) == Ok && g == 1 && o[0] == 0);
    // GetDriverInstance -> 0 (0 in, 1 out)
    o[0] = 0xdead;
    assert(call(q, &fb, kSelGetDriverInstance, nullptr, 0, o, 1, &g) == Ok && g == 1 && o[0] == 0);
    // ColorRemapMode round-trip
    assert(q.colorRemapMode == 0);
    assert(call(q, &fb, kSelGetColorRemapMode, nullptr, 0, o, 1, &g) == Ok && g == 1 && o[0] == 0);
    const uint64_t mode[1] = {3};
    assert(call(q, &fb, kSelSetColorRemapMode, mode, 1, o, 0, &g) == Ok && g == 0);
    assert(q.colorRemapMode == 3);
    o[0] = 0xdead;
    assert(call(q, &fb, kSelGetColorRemapMode, nullptr, 0, o, 1, &g) == Ok && g == 1 && o[0] == 3);
    // SetParameter (-1/-1/-1): any scalar count and any struct size accepted
    uint8_t blob[64] = {0};
    assert(call(q, &fb, kSelSetParameter, two, 2, o, 0, &g, blob, sizeof blob) == Ok && g == 0);
    assert(call(q, &fb, kSelSetParameter, nullptr, 0, o, 0, &g) == Ok && g == 0);
    assert(call(q, &fb, kSelSetParameter, one, 1, o, 2, &g, blob, 8) == Ok && g == 0);
    // ...while SwapEnd still demands exactly 0x278 struct bytes
    assert(call(q, &fb, kSelSwapEnd, nullptr, 0, o, 0, &g, blob, 8) == ErrShape);
    assert(call(q, &fb, kSelSwapEnd, nullptr, 0, o, 0, &g, blob, sizeof blob) == ErrShape);
    // unlisted neighbours stay fail-closed
    assert(call(q, &fb, 11, one, 1, o, 1, &g) == ErrSelector);
    assert(call(q, &fb, 75, one, 1, o, 1, &g) == ErrSelector);
    assert(call(q, &fb, 77, one, 1, o, 1, &g) == ErrSelector);
    // GetGammaTable (27) stays unlisted on purpose: a fabricated 0xc0c-byte
    // gamma blob could be echoed back through SetGammaTable and applied.
    assert(call(q, &fb, 27, one, 1, o, 1, &g) == ErrSelector);
  }
  puts("16. new selectors 12/13/14/15/22/30/33/49/50/51/57/68/73/74/76: ok");

  // 17. W29-1 selectors: 28/17/19/29/31/43/66/67 (shapes from iomfb.dis)
  {
    Session q;
    uint64_t o[4] = {0, 0, 0, 0};
    uint32_t g = 0;
    const uint64_t one[1] = {7};
    // GetDotPitch (28): 0 in, 1 out, reads (u32)out[0]
    o[0] = 0xdead;
    assert(call(q, &fb, kSelGetDotPitch, nullptr, 0, o, 1, &g) == Ok && g == 1);
    assert(o[0] == 294);
    // wrong arity fails closed (framework passes exactly 0 scalars in)
    assert(call(q, &fb, kSelGetDotPitch, one, 1, o, 1, &g) == ErrShape);
    assert(call(q, &fb, kSelGetDotPitch, nullptr, 0, o, 0, &g) == ErrShape);
    // SetGammaTable (17): 0 scalars, struct-in exactly 0xc0c; no-op accepted
    std::vector<uint8_t> gamma(kGammaTableStructBytes, 0);
    assert(call(q, &fb, kSelSetGammaTable, nullptr, 0, o, 0, &g, gamma.data(),
                uint32_t(gamma.size())) == Ok && g == 0);
    assert(call(q, &fb, kSelSetGammaTable, nullptr, 0, o, 0, &g, gamma.data(),
                8) == ErrShape);
    assert(call(q, &fb, kSelSetGammaTable, one, 1, o, 0, &g, gamma.data(),
                uint32_t(gamma.size())) == ErrShape);
    assert(call(q, &fb, kSelSetGammaTable, nullptr, 0, o, 0, &g) == ErrShape);
    // SetWhiteOnBlackMode (19) / SetUnderrunColor (31) / SPLCSetBrightness (66):
    // 1 scalar in, 0 out; wrong arity rejected
    assert(call(q, &fb, kSelSetWhiteOnBlackMode, one, 1, o, 0, &g) == Ok && g == 0);
    assert(call(q, &fb, kSelSetWhiteOnBlackMode, nullptr, 0, o, 0, &g) == ErrShape);
    assert(call(q, &fb, kSelSetUnderrunColor, one, 1, o, 0, &g) == Ok && g == 0);
    assert(call(q, &fb, kSelSetUnderrunColor, one, 1, o, 1, &g) == Ok && g == 0);
    assert(call(q, &fb, kSelSPLCSetBrightness, one, 1, o, 0, &g) == Ok && g == 0);
    assert(call(q, &fb, kSelSPLCSetBrightness, one, 1, o, 0, &g) == Ok);
    // SPLC round-trip (66 -> 67): 0 in, 1 out
    o[0] = 0xdead;
    assert(call(q, &fb, kSelSPLCGetBrightness, nullptr, 0, o, 1, &g) == Ok && g == 1);
    assert(o[0] == 7);
    assert(call(q, &fb, kSelSPLCGetBrightness, one, 1, o, 1, &g) == ErrShape);
    // SetRenderingAngle (43): struct-in exactly 4 (one f32), 0 scalars.
    // Userspace validates multiples of 90; kernel answers Ok as a no-op.
    const uint8_t ang[4] = {0, 0, 0x20, 0x42};  // f32 40.0
    assert(call(q, &fb, kSelSetRenderingAngle, nullptr, 0, o, 0, &g, ang, 4) == Ok && g == 0);
    assert(call(q, &fb, kSelSetRenderingAngle, nullptr, 0, o, 0, &g, ang, 8) == ErrShape);
    assert(call(q, &fb, kSelSetRenderingAngle, one, 1, o, 0, &g, ang, 4) == ErrShape);
    // GetDisplayArea (29): inline 8-byte struct output {kWidth, kHeight} LE.
    uint8_t area[16];
    memset(area, 0xA5, sizeof area);
    uint32_t produced = 0, scalarGot = 0;
    assert(callS(q, &fb, kSelGetDisplayArea, area, 8, &produced, &scalarGot) == Ok);
    assert(produced == 8 && scalarGot == 0);
    assert(rd32(area, 0) == kWidth && rd32(area, 4) == kHeight);
    assert(area[8] == 0xA5 && area[15] == 0xA5);  // nothing beyond 8 bytes
    // capacity below the pinned size, or no buffer at all -> fail closed
    assert(callS(q, &fb, kSelGetDisplayArea, area, 4, &produced, &scalarGot) == ErrShape);
    assert(callS(q, &fb, kSelGetDisplayArea, nullptr, 0, &produced, &scalarGot) == ErrShape);
    assert(call(q, &fb, kSelGetDisplayArea, nullptr, 0, o, 0, &g) == ErrShape);
    // oversized caller buffer: dispatch writes exactly 8, keeps capacity shape
    memset(area, 0x5A, sizeof area);
    assert(callS(q, &fb, kSelGetDisplayArea, area, 16, &produced, &scalarGot) == Ok);
    assert(produced == 8 && rd32(area, 0) == kWidth && rd32(area, 4) == kHeight);
    // SwapEnd still demands exactly 0x278 struct bytes through all this
    uint8_t blob[64] = {0};
    assert(call(q, &fb, kSelSwapEnd, nullptr, 0, o, 0, &g, blob, sizeof blob) == ErrShape);
  }
  puts("17. W29-1 selectors 17/19/28/29/31/43/66/67 + struct-out: ok");
  // 18. W34B-2: lenient SwapEnd (kStrictSwapEnd == false) + self-healing
  {
    Session q;
    q.resolver.fn = resolver; q.resolver.ctx = &gSurf;
    std::fill(mem.begin(), mem.end(), 0x5a);
    const std::vector<uint8_t> clean = mem;
    // 18a. failed SwapEnd clears active; next SwapBegin succeeds
    uint64_t i1 = begin(q, fb);
    std::vector<uint8_t> t = frame(uint32_t(i1));
    addLayer(t, 0, 7, Rect{0, 0, W, H}, Rect{0, 0, W, H}, 8);  // xf > 7
    const uint32_t rj = q.rejected;
    assert(end(q, fb, t) == ErrArg && q.active == 0 && q.rejected == rj + 1);
    assert(q.lastWhy == 3);
    uint64_t i2 = begin(q, fb);
    assert(i2 != 0 && q.active == i2);
    // 18b. self-healing swapBegin: stale open swap is dropped
    uint64_t i3 = 0;
    const uint32_t rj2 = q.rejected;
    assert(q.setLayer(i2, Src{src.data(), src.size(), W, H, SS}, Rect{0, 0, W, H}, 0, 0) == Ok);
    assert(q.swapBegin(i3) == Ok && i3 != i2 && q.active == i3 &&
           q.rejected == rj2 + 1 && !q.layer.set);
    assert(q.swapCancel() == Ok && q.active == 0);
    // 18c. stray mask bits are clamped: why=1, maskExtra != 0, frame drawn
    i1 = begin(q, fb);
    t = frame(uint32_t(i1));
    addLayer(t, 0, 7, Rect{0, 0, W, H}, Rect{100, 100, W, H});
    put32(t, kOffEnableMask, 0x8u | 0x1u);
    const uint32_t sw = q.swaps;
    assert(end(q, fb, t) == Ok && q.swaps == sw + 1 && q.active == 0);
    assert(q.lastWhy == 1 && q.lastMaskExtra == 0x8 && q.lastSkippedInvalid == 0);
    assert(q.lastSwapLayers == 1 && q.lastSwapIds[0] == 7);
    assert(pxIs(100, 100, 0xa1, 0, 0));
    // all-ones mask: bits 3..31 reported, layers 1/2 have valid==0 -> skipped
    i1 = begin(q, fb);
    t = frame(uint32_t(i1));
    addLayer(t, 0, 7, Rect{0, 0, W, H}, Rect{200, 100, W, H});
    put32(t, kOffEnableMask, 0xFFFFFFFFu);
    assert(end(q, fb, t) == Ok && q.lastWhy == 1 && q.lastMaskExtra == 0xFFFFFFF8u);
    assert(q.lastSkippedInvalid == 2 && q.lastSwapLayers == 1);
    assert(pxIs(200, 100, 0xa1, 0, 0));
    // 18d. valid != 1 layer is skipped: why=2, skippedInvalid != 0
    i1 = begin(q, fb);
    t = frame(uint32_t(i1));
    addLayer(t, 0, 7, Rect{0, 0, W, H}, Rect{300, 100, W, H});
    addLayer(t, 1, 8, Rect{0, 0, W, H}, Rect{400, 100, W, H});
    put32(t, kOffValid + 4, 0);
    assert(end(q, fb, t) == Ok && q.active == 0);
    assert(q.lastWhy == 2 && q.lastSkippedInvalid == 1 && q.lastMaskExtra == 0);
    assert(q.lastSwapLayers == 1 && q.lastSwapIds[0] == 7 && q.lastSwapIds[1] == 0);
    assert(pxIs(300, 100, 0xa1, 0, 0));
    assert(mem[100 * kStride + 400 * 3] == 0x5a);  // skipped layer not drawn
    // 18e. leniency never relaxes shape or bounds
    i1 = begin(q, fb);
    t = frame(uint32_t(i1));
    addLayer(t, 0, 7, Rect{0, 0, W, H}, Rect{0, 0, W, H});
    put32(t, kOffEnableMask, 0x9u);
    assert(end(q, fb, t, 0x277) == ErrShape && q.active == i1);
    assert(end(q, fb, t, 0x279) == ErrShape && q.active == i1);
    std::vector<uint8_t> oobT = frame(uint32_t(i1));
    addLayer(oobT, 0, 7, Rect{0, 0, W, H}, Rect{719, 0, W, H});
    put32(oobT, kOffEnableMask, 0x9u);
    assert(end(q, fb, oobT) == ErrBounds && q.active == 0 && q.lastWhy == 4);
    assert(q.lastMaskExtra == 0x8);
    // 18f. M7 v62: mask != 0 with every layer valid != 1 is the lenient drop,
    // not an empty frame. The frame still completes Ok with no layer left, the
    // two layer-less causes are counted apart, and +0xcc (the 8-byte null
    // surface write at 1840c2c44 carries the same bit as +0xc8) shows up as
    // null == mask without touching the decision.
    uint64_t i4 = begin(q, fb);
    t = frame(uint32_t(i4));
    addLayer(t, 0, 7, Rect{0, 0, W, H}, Rect{100, 110, W, H});
    put32(t, kOffValid, 0);          // named by the mask, but not valid
    put32(t, kOffEnableMaskHi, 1u);  // as the null-surface path writes it
    const uint32_t e0 = q.emptyMaskFrames, d0 = q.droppedAllFrames, s0 = q.swaps;
    assert(end(q, fb, t) == Ok && q.active == 0 && q.swaps == s0 + 1);
    assert(q.lastSwapLayers == 0 && q.lastWhy == 2);
    assert(q.lastSwapIds[0] == 0 && q.lastSkippedInvalid == 1);
    assert(q.lastMaskIn == 1 && q.lastMaskHi == 1 && q.lastNullPath == 1);
    assert(q.droppedAllFrames == d0 + 1 && q.emptyMaskFrames == e0);
    assert(q.lastSkippedNotOnNull == 0);  // +0xcc bit set: null-surface write
    assert(mem[110 * kStride + 100 * 3] == 0x5a);  // dropped layer not drawn
    // the exclusion is falsifiable: a skipped layer whose +0xcc bit is clear
    // would mean the mask bit came from some other writer
    i4 = begin(q, fb);
    t = frame(uint32_t(i4));
    addLayer(t, 0, 7, Rect{0, 0, W, H}, Rect{100, 120, W, H});
    put32(t, kOffValid, 0);
    // kOffEnableMaskHi stays 0 here: mask bit 0 set, +0xcc bit 0 clear
    assert(end(q, fb, t) == Ok);
    assert(q.lastNullPath == 0 && q.lastSkippedNotOnNull == 1);
    assert(q.lastSwapLayers == 0 && q.lastWhy == 2);
    assert(q.droppedAllFrames == d0 + 2 && q.emptyMaskFrames == e0);
    // the empty-mask twin counts on the other side and has no 0xcc evidence
    i4 = begin(q, fb);
    t = frame(uint32_t(i4));
    assert(end(q, fb, t) == Ok);
    assert(q.lastSwapLayers == 0 && q.lastMaskIn == 0 && q.lastMaskHi == 0);
    assert(q.lastNullPath == 0 && q.lastWhy == 0);
    assert(q.emptyMaskFrames == e0 + 1 && q.droppedAllFrames == d0 + 2);
    assert(begin(q, fb) != 0);
    (void)clean;
  }
  puts("18. W34B-2 lenient SwapEnd + consume-on-reject + self-healing: ok");

  // ---- W35B-2: BlitStat sampling + sparse swapEndFrame telemetry gate ----
  // 19. opaque black BGRA surface: every 24-bit sample is 0
  {
    std::vector<uint8_t> black(SS * H, 0);
    for (uint32_t i = 0; i + 3 < black.size(); i += 4) black[i + 3] = 0xff;
    Src bs = {black.data(), black.size(), W, H, SS};
    const BlitStat st = sampleBlitStat(bs);
    assert(st.nz == 0 && st.sum == 0);
    assert(st.px0 == 0 && st.pxQ1 == 0 && st.pxMid == 0);
    puts("19. sampleBlitStat opaque black -> nz=0 sum=0: ok");
  }
  // 20. colored pattern: nz == 1024, px0/pxQ1/pxMid carry 0xRRGGBB order
  {
    std::vector<uint8_t> col = pattern(0x3c);
    Src cs = {col.data(), col.size(), W, H, SS};
    const BlitStat st = sampleBlitStat(cs);
    assert(st.nz == 1024);  // every sample is non-black (r = 0x3c)
    // memory order is B,G,R,A: rgb = (r<<16)|(g<<8)|b
    assert(st.px0 == (uint32_t(0x3c) << 16 | uint32_t(0x20) << 8 | 0x10));
    assert(st.pxQ1 == (uint32_t(0x3c) << 16 | uint32_t(0x20) << 8 | 0x11));
    assert(st.pxMid == (uint32_t(0x3c) << 16 | uint32_t(0x21) << 8 | 0x12));
    // independent oracle: recompute the sum straight from the buffer
    uint32_t want = 0;
    for (uint32_t gy = 0; gy < 32; ++gy) {
      const uint32_t y = (gy * H) / 32;
      for (uint32_t gx = 0; gx < 32; ++gx) {
        const uint32_t x = (gx * W) / 32;
        const uint8_t *p = &col[y * SS + x * 4];
        want += (uint32_t(p[2]) << 16) | (uint32_t(p[1]) << 8) | uint32_t(p[0]);
      }
    }
    assert(st.sum == want);
    puts("20. sampleBlitStat colored pattern -> nz=1024, RRGGBB px0/pxQ1/pxMid: ok");
  }
  // 21. null / insane Src: zeroed stat, no read
  {
    std::vector<uint8_t> col2 = pattern(0x3c);
    Src nul = {nullptr, 0, 0, 0, 0};
    Src thin = {col2.data(), col2.size(), W, H, W * 4 - 1};  // stride too small
    Src trunc = {col2.data(), col2.size() - 1, W, H, SS};   // bytes too small
    Src empty = {col2.data(), col2.size(), 0, 0, SS};        // w == 0
    for (const Src &bad : {nul, thin, trunc, empty}) {
      const BlitStat st = sampleBlitStat(bad);
      assert(st.nz == 0 && st.sum == 0 && st.px0 == 0 && st.pxQ1 == 0 &&
             st.pxMid == 0);
    }
    puts("21. sampleBlitStat null/insane Src -> zeroed {0,0,0,0,0}: ok");
  }
  // 22. swapEndFrame BlitStat sampling, W75-1 contract: a SwapEnd that carries
  //     layers is ALWAYS sampled (late frames can never be logged without their
  //     BlitStat/BlitFull); a SwapEnd with no layers keeps the sparse gate
  //     (swaps before completion: <8, 9, 14, 19, every 30th).
  {
    Session q;
    q.resolver.fn = resolver; q.resolver.ctx = &gSurf;
    // swaps 1..20 all carry a layer -> valid on every swap, gate or not
    for (uint32_t k = 0; k < 20; ++k) {
      const uint64_t i = begin(q, fb);
      std::vector<uint8_t> t = frame(uint32_t(i));
      addLayer(t, 0, 7, Rect{0, 0, W, H}, Rect{0, 0, W, H});
      assert(end(q, fb, t) == Ok);
      assert(q.lastBlitValid);
      assert(q.lastBlitSid == 7);
      assert(blitStatEqual(q.lastBlitStat, sampleBlitStat(gSurf[0].s)));
      (void)k;
    }
    // swaps 21..29 carry a layer too: still valid, still sampled
    for (uint32_t k = 20; k < 29; ++k) {
      const uint64_t i = begin(q, fb);
      std::vector<uint8_t> t = frame(uint32_t(i));
      addLayer(t, 0, 7, Rect{0, 0, W, H}, Rect{0, 0, W, H});
      assert(end(q, fb, t) == Ok);
      assert(q.lastBlitValid && q.lastBlitSid == 7);
    }
    // a layer-LESS SwapEnd never marks the stat valid: there is no composed
    // layer to sample, whether or not the swap falls on a sparse gate slot
    // (swaps==28 -> off the pattern; swaps==29 -> (29+1)%30 == 0 on it)
    {
      q.swaps = 28;
      const uint64_t i = begin(q, fb);
      std::vector<uint8_t> t = frame(uint32_t(i));  // no layers
      assert(end(q, fb, t) == Ok);
      assert(!q.lastBlitValid);
      assert(q.lastSwapLayers == 0);
    }
    {
      const uint64_t i = begin(q, fb);
      std::vector<uint8_t> t = frame(uint32_t(i));  // no layers
      assert(end(q, fb, t) == Ok);
      assert(!q.lastBlitValid);
      assert(q.lastSwapLayers == 0);
    }
    // a layer-carrying SwapEnd off the sparse pattern is now sampled:
    // the two layer-less swaps above leave swaps==30 -> (30+1)%30 != 0
    {
      assert(q.swaps == 30);
      const uint64_t i = begin(q, fb);
      std::vector<uint8_t> t = frame(uint32_t(i));
      addLayer(t, 0, 8, Rect{0, 0, W, H}, Rect{0, 0, W, H});
      assert(end(q, fb, t) == Ok);
      assert(q.lastBlitValid && q.lastBlitSid == 8);
      assert(blitStatEqual(q.lastBlitStat, sampleBlitStat(gSurf[1].s)));
    }
    // a frame whose layers are all dropped never marks the stat valid,
    // even when the gate would otherwise log it (swaps reset to a gate slot)
    {
      q.swaps = 0;
      const uint64_t i = begin(q, fb);
      std::vector<uint8_t> t = frame(uint32_t(i));
      addLayer(t, 0, 99, Rect{0, 0, W, H}, Rect{0, 0, W, H});  // unknown id
      assert(end(q, fb, t) == Ok);
      assert(!q.lastBlitValid);
    }
    // a failed SwapEnd resets the flag at frame start: prime it with one
    // logged success (swaps reset to a gate slot), then fail the next frame
    {
      q.swaps = 0;
      const uint64_t i1 = begin(q, fb);
      std::vector<uint8_t> t1 = frame(uint32_t(i1));
      addLayer(t1, 0, 7, Rect{0, 0, W, H}, Rect{0, 0, W, H});
      assert(end(q, fb, t1) == Ok && q.lastBlitValid);
      const uint64_t i2 = begin(q, fb);
      std::vector<uint8_t> t2 = frame(uint32_t(i2));
      addLayer(t2, 0, 7, Rect{0, 0, W, H}, Rect{0, 0, W, H}, 8);  // xf > 7
      assert(end(q, fb, t2) == ErrArg);
      assert(!q.lastBlitValid);
    }
    puts("22. swapEndFrame BlitStat always sampled when layers>0, sparse gate when layers==0: ok");
  }

  // ---- W36B-2: full-frame scan, FB pattern, hold ----
  // 23. test_countNonZero_finds_pixel_outside_grid: (1,1) is off the 32x32 grid
  {
    const uint32_t w = 720, h = 1280, stride = w * 4;
    std::vector<uint8_t> big(uint64_t(stride) * h, 0);
    Src bs = {big.data(), big.size(), w, h, stride};
    uint32_t fx = 99, fy = 99;
    assert(countNonZero(bs, &fx, &fy) == 0 && fx == 0 && fy == 0);
    big[uint64_t(1) * stride + 1 * 4 + 2] = 0x7f;  // R of pixel (1,1)
    const BlitStat st = sampleBlitStat(bs);
    assert(st.nz == 0 && st.sum == 0);  // the grid is blind to it
    assert(countNonZero(bs, &fx, &fy) == 1 && fx == 1 && fy == 1);
    // alpha alone is not "non-zero"; a second pixel raises the count, first stays
    big[uint64_t(0) * stride + 5 * 4 + 3] = 0xff;
    big[uint64_t(1279) * stride + 719 * 4 + 0] = 0x01;
    assert(countNonZero(bs, &fx, &fy) == 2 && fx == 1 && fy == 1);
    assert(countNonZero(bs, nullptr, nullptr) == 2);  // null out-params ok
    // stride padding is never read: poison it, count must not change
    std::vector<uint8_t> pad(uint64_t(w * 4 + 16) * 2, 0);
    pad[w * 4 + 3] = 0xff;  // padding byte of row 0
    Src ps = {pad.data(), pad.size(), w, 2, w * 4 + 16};
    assert(countNonZero(ps, &fx, &fy) == 0);
    Src bad = {big.data(), big.size() - 1, w, h, stride};  // insane -> 0
    assert(countNonZero(bad, &fx, &fy) == 0 && fx == 0 && fy == 0);
    puts("23. countNonZero finds (1,1) that the 32x32 grid misses: ok");
  }
  // 24. test_fb_pattern_checksum_and_stride_marker (RGB and BGR)
  {
    const Order orders[2] = {Order::RGB, Order::BGR};
    uint32_t sums[2] = {0, 0};
    for (int k = 0; k < 2; ++k) {
      std::vector<uint8_t> buf(kSize, 0xCC);  // exact size: ASan guards the end
      Fb f = {buf.data(), kSize, kWidth, kHeight, kStride, orders[k]};
      fillFbPattern(f);
      sums[k] = fbPatternChecksum(orders[k]);
      assert(fnv1aBytes(buf.data(), kSize) == sums[k]);
      assert(fbStrideOk(buf.data(), kSize, orders[k]));
      // stride boundary: last px of row 0 / first px of row 1, from raw bytes
      const uint8_t wr = orders[k] == Order::RGB ? 0 : 2;  // index of logical R
      const uint8_t *last0 = &buf[(kWidth - 1) * 3];
      const uint8_t *first1 = &buf[kStride];
      assert(last0[0] == 0xFF && last0[1] == 0xFF && last0[2] == 0xFF);  // border
      assert(first1[0] == 0xFF && first1[1] == 0xFF && first1[2] == 0xFF);
      for (uint32_t i = kWidth * 3; i < kStride; ++i) assert(buf[i] == 0);
      // bars: y=80 R, 240 G, 400 B, 560 W, 720 K, 880 C, 1040 M, 1200 Y at x=100
      const uint8_t want[8][3] = {{255, 0, 0}, {0, 255, 0}, {0, 0, 255}, {255, 255, 255},
                                  {0, 0, 0},   {0, 255, 255}, {255, 0, 255}, {255, 255, 0}};
      for (uint32_t b = 0; b < 8; ++b) {
        const uint8_t *p = &buf[uint64_t(b * 160 + 80) * kStride + 100 * 3];
        const uint8_t r = p[wr], g = p[1], bl = p[2 - wr];
        assert(r == want[b][0] && g == want[b][1] && bl == want[b][2]);
      }
      // row-index signature at x=1: (y&0xFF, (y>>8)&0xFF, 0xA5) as logical r,g,b
      const uint32_t ys[4] = {1, 255, 256, 1278};
      for (uint32_t y : ys) {
        const uint8_t *p = &buf[uint64_t(y) * kStride + 1 * 3];
        assert(p[wr] == (y & 0xFF) && p[1] == ((y >> 8) & 0xFF) && p[2 - wr] == 0xA5);
      }
      // 1px border on all four edges
      for (uint32_t x : {0u, 5u, kWidth - 1}) {
        const uint8_t *t = &buf[x * 3];
        const uint8_t *bt = &buf[uint64_t(kHeight - 1) * kStride + x * 3];
        assert(t[0] == 0xFF && t[1] == 0xFF && t[2] == 0xFF);
        assert(bt[0] == 0xFF && bt[1] == 0xFF && bt[2] == 0xFF);
      }
      // read-back through readBGRA agrees on logical colour in both orders
      uint8_t bgra[4];
      assert(readBGRA(f, Rect{100, 80, 1, 1}, bgra, 4) == Ok);
      assert(bgra[2] == 0xFF && bgra[1] == 0x00 && bgra[0] == 0x00);  // red bar
      // a corrupted byte must change the read-back checksum
      buf[uint64_t(300) * kStride + 400] ^= 0x01;
      assert(fnv1aBytes(buf.data(), kSize) != sums[k]);
    }
    assert(sums[0] != sums[1]);  // RGB and BGR layouts differ byte-wise
    // fail-closed: wrong geometry writes nothing; short stride buffer rejected
    std::vector<uint8_t> small(64, 0x11);
    Fb bad = {small.data(), small.size(), kWidth, kHeight, kStride, Order::RGB};
    fillFbPattern(bad);
    for (size_t i = 0; i < small.size(); ++i) assert(small[i] == 0x11);
    assert(!fbStrideOk(small.data(), small.size(), Order::RGB));
    assert(!fbStrideOk(nullptr, 0, Order::RGB));
    puts("24. fb pattern checksum (RGB/BGR) + stride boundary marker: ok");
  }
  // 25. hold (y35a_fb_pattern=2): first N SwapEnds complete Ok but write nothing
  {
    Session q;
    q.resolver.fn = resolver; q.resolver.ctx = &gSurf;
    q.holdBlits = 3;
    std::vector<uint8_t> hb(kSize, 0x5a);
    Fb hf = {hb.data(), kSize, kWidth, kHeight, kStride, Order::RGB};
    fillFbPattern(hf);
    const uint32_t before = fbPatternChecksum(Order::RGB);
    for (uint32_t k = 0; k < 5; ++k) {
      const uint64_t i = begin(q, hf);
      std::vector<uint8_t> t = frame(uint32_t(i));
      addLayer(t, 0, 7, Rect{0, 0, W, H}, Rect{0, 0, W, H});
      assert(end(q, hf, t) == Ok);
      if (k < 3) assert(fnv1aBytes(hb.data(), kSize) == before);  // held
      else       assert(fnv1aBytes(hb.data(), kSize) != before);  // blitted
    }
    assert(q.heldBlits == 3 && q.swaps == 5);
    // fullNz telemetry rides the same sparse gate as BlitStat: swap 5 (swaps==4
    // before completion) is a logged frame; the surface has no zero pixel in its
    // r channel (tag), so every pixel is non-zero and first hit is (0,0).
    assert(q.lastBlitValid && q.lastFullNz == W * H);
    assert(q.lastFirstX == 0 && q.lastFirstY == 0);
    puts("25. hold: first N SwapEnds skip the blit, then compose: ok");
  }

  // 26. W37B-2 scanBox / BlitBox (REPORT W37A-1 section 5).
  {
    const uint32_t BW = 720, BH = 1280, BS = BW * 4;
    std::vector<uint8_t> buf(uint64_t(BS) * BH, 0);
    const Src bs = {buf.data(), buf.size(), BW, BH, BS};
    // (a) blank surface: zeroed box. Alpha alone never counts as non-zero.
    BlitBox b = scanBox(bs);
    assert(b.nz == 0 && b.minX == 0 && b.minY == 0 && b.maxX == 0 && b.maxY == 0);
    assert(b.firstRgb == 0 && b.s[0] == 0 && b.s[1] == 0 && b.s[2] == 0 && b.s[3] == 0);
    for (size_t i = 3; i < buf.size(); i += 4) buf[i] = 0xff;
    b = scanBox(bs);
    assert(b.nz == 0 && b.maxX == 0 && b.maxY == 0 && b.firstRgb == 0);
    for (size_t i = 3; i < buf.size(); i += 4) buf[i] = 0;
    // (b) single pixel (139,673) = 0x112233 (BGRA bytes 33 22 11).
    {
      uint8_t *p = &buf[uint64_t(673) * BS + uint64_t(139) * 4];
      p[0] = 0x33; p[1] = 0x22; p[2] = 0x11; p[3] = 0x80;
      b = scanBox(bs);
      assert(b.nz == 1);
      assert(b.minX == 139 && b.minY == 673 && b.maxX == 139 && b.maxY == 673);
      assert(b.firstRgb == 0x112233u);
      for (uint32_t i = 0; i < 4; ++i) assert(b.s[i] == 0x112233u);
      p[0] = p[1] = p[2] = p[3] = 0;
    }
    // (c) 2652-pixel rect 139..580 x 673..678 (442 x 6), per-pixel colour.
    {
      for (uint32_t y = 673; y <= 678; ++y)
        for (uint32_t x = 139; x <= 580; ++x) {
          uint8_t *p = &buf[uint64_t(y) * BS + uint64_t(x) * 4];
          p[0] = uint8_t(0x40 + (x & 0x3f)); p[1] = uint8_t(0x80 + (y & 0x3f));
          p[2] = 0x11; p[3] = 0;
        }
      b = scanBox(bs);
      assert(b.nz == 2652u && 442u * 6u == 2652u);
      assert(b.minX == 139 && b.minY == 673 && b.maxX == 580 && b.maxY == 678);
      assert(b.firstRgb == ((0x11u << 16) | (uint32_t(0x80 + (673 & 0x3f)) << 8) |
                            uint32_t(0x40 + (139 & 0x3f))));
      for (uint32_t i = 0; i < 4; ++i) {
        const uint32_t sx = b.minX + ((b.maxX - b.minX) * (1 + 2 * (i & 1))) / 4;
        const uint32_t sy = b.minY + ((b.maxY - b.minY) * (1 + 2 * (i >> 1))) / 4;
        assert(sx >= b.minX && sx <= b.maxX && sy >= b.minY && sy <= b.maxY);
        const uint8_t *p = &buf[uint64_t(sy) * BS + uint64_t(sx) * 4];
        const uint32_t want =
            (uint32_t(p[2]) << 16) | (uint32_t(p[1]) << 8) | uint32_t(p[0]);
        assert(want != 0 && b.s[i] == want);
      }
    }
    // (d) insane Src: stride < w*4, null px, zero extent -> zeroed box, no read.
    {
      const Src bad = {buf.data(), buf.size(), BW, BH, BW * 4 - 1};
      b = scanBox(bad);
      assert(b.nz == 0 && b.minX == 0 && b.minY == 0 && b.maxX == 0 && b.maxY == 0);
      assert(b.firstRgb == 0 && b.s[0] == 0 && b.s[3] == 0);
      const Src shortBuf = {buf.data(), uint64_t(BS) * BH - 1, BW, BH, BS};
      assert(scanBox(shortBuf).nz == 0);
      const Src nul = {nullptr, 0, BW, BH, BS};
      assert(scanBox(nul).nz == 0);
      const Src zw = {buf.data(), buf.size(), 0, BH, BS};
      assert(scanBox(zw).nz == 0);
    }
    puts("26. scanBox BlitBox: blank, single px, 2652 rect, insane Src: ok");
  }

  // 27. W37B-2 Session::lastBox is filled on swap 1 (swaps==0) and swap 10
  // (swaps==9) only; intermediate logged swaps leave it untouched.
  {
    std::vector<uint8_t> m2(kSize, 0x5a);
    Fb fb2 = {m2.data(), kSize, kWidth, kHeight, kStride, Order::RGB};
    std::vector<uint8_t> px = pattern(0x77);
    gSurf.clear();
    gSurf.push_back({9, Src{px.data(), px.size(), W, H, SS}});
    Session q;
    q.resolver.fn = resolver;
    q.resolver.ctx = &gSurf;
    assert(q.lastBox.nz == 0 && q.lastBox.maxX == 0);
    for (uint32_t n = 1; n <= 10; ++n) {
      const uint64_t id = begin(q, fb2);
      std::vector<uint8_t> t = frame(uint32_t(id));
      addLayer(t, 0, 9, Rect{0, 0, W, H}, Rect{0, 0, W, H});
      assert(end(q, fb2, t) == Ok);
      if (n == 1 || n == 10) {
        assert(q.lastBox.nz == W * H);
        assert(q.lastBox.minX == 0 && q.lastBox.minY == 0);
        assert(q.lastBox.maxX == W - 1 && q.lastBox.maxY == H - 1);
        assert(q.lastBox.firstRgb == ((0x77u << 16) | (0x20u << 8) | 0x10u));
      }
      if (n == 1) q.lastBox.nz = 0xdeadu;  // sentinel: swaps 2..9 must not touch
      if (n == 9) assert(q.lastBox.nz == 0xdeadu);
    }
    puts("27. Session::lastBox populated on swap 1 and swap 10 only: ok");
  }

  // 28. W38A-2: sel=72 (EnableNotifications) shape, enable/disable, sel=6 and the
  // vsync-rate policy + 60 Hz mode constants.
  {
    Session q;
    uint64_t out[2] = {0xdeadu, 0xdeadu};
    uint32_t got = 99;
    // enable: {table[type] != 0, connect, type=5, 0} -> Ok, no scalar outputs
    const uint64_t en[4] = {0x1840c0000ull, 0x1234u, kNotifyTypeVsync, 0};
    assert(call(q, &fb, kSelNotifications, en, 4, out, 2, &got) == Ok);
    assert(got == 0 && out[0] == 0xdeadu);
    // disable: {0, 0, type=5, 0}
    const uint64_t dis[4] = {0, 0, kNotifyTypeVsync, 0};
    assert(call(q, &fb, kSelNotifications, dis, 4, out, 2, &got) == Ok);
    assert(got == 0);
    // wrong arity (the old >=3 form) and a stray struct input are refused
    assert(call(q, &fb, kSelNotifications, en, 3, out, 2, &got) == ErrShape);
    assert(call(q, &fb, kSelNotifications, en, 0, out, 2, &got) == ErrShape);
    assert(call(q, &fb, kSelNotifications, en, 4, out, 2, &got, en, 8) == ErrShape);
    // a non-VSync type still dispatches Ok (the shell only arms type 5)
    const uint64_t other[4] = {0x1u, 0x2u, 7, 0};
    assert(call(q, &fb, kSelNotifications, other, 4, out, 2, &got) == Ok);
    // sel=6 SwapWait: 3 scalars in, answered immediately, never blocks
    const uint64_t sw[3] = {1, 0, 0};
    assert(call(q, &fb, kSelSwapWait, sw, 3, out, 2, &got) == Ok && got == 0);
    assert(call(q, &fb, kSelSwapWait, sw, 2, out, 2, &got) == ErrShape);
    assert(kNotifyScalarIn == 4 && kNotifyIdxScalar == 2 && kNotifyTypeVsync == 5);

    // rate policy: unset -> 60, explicit 0 -> off, clamp at 60, overridable
    assert(resolveVsyncHz(false, 0) == 60);
    assert(resolveVsyncHz(false, 999) == 60);
    assert(resolveVsyncHz(true, 0) == 0);
    assert(resolveVsyncHz(true, 30) == 30);
    assert(resolveVsyncHz(true, 60) == 60);
    assert(resolveVsyncHz(true, 61) == 60);
    assert(resolveVsyncHz(true, 0xFFFFFFFFu) == 60);
    assert(vsyncPeriodMsFor(0) == 0);
    assert(vsyncPeriodMsFor(60) == 17);  // ceil(1000/60)
    assert(vsyncPeriodMsFor(30) == 34);
    assert(vsyncPeriodMsFor(1) == 1000);

    // 60 Hz mode in Q16.16; geometry matches the retained splash
    assert(kModeSyncRateHz == 60 && kModeSyncRateQ16 == 0x3C0000u);
    assert((kModeSyncRateQ16 >> 16) == 60 && (kModeSyncRateQ16 & 0xFFFFu) == 0);
    assert(kModeScore == 1 && kWidth == 720 && kHeight == 1280);
    puts("28. sel=72 shape/enable/disable, sel=6, vsync policy, 60Hz mode: ok");
  }

  // 29. W39A-2: sel=55 SetMatrix (1 scalar in, 0x48-byte struct in, no output)
  // is an exact-shape accepted no-op; sel=54 GetMatrix and sel=27 GetGammaTable
  // stay refused (they would have to fabricate a structure output). Boot 2
  // logged `reject sel=55 rc=4 nIn=1 st=72` and `reject sel=27 rc=4 nIn=0 st=0`.
  {
    Session q;
    uint64_t out[2] = {0xdeadu, 0xdeadu};
    uint32_t got = 99;
    std::vector<uint8_t> mtx(kSetMatrixStructBytes, 0xa5);
    const uint64_t type[1] = {2};

    assert(kSelSetMatrix == 55 && kSetMatrixStructBytes == 0x48 &&
           kSetMatrixStructBytes == 72);
    // exact Boot 2 shape: nIn=1 st=72 so=0 -> Ok, no scalar output, no state
    assert(call(q, &fb, kSelSetMatrix, type, 1, out, 2, &got, mtx.data(),
                kSetMatrixStructBytes) == Ok);
    assert(got == 0 && out[0] == 0xdeadu && out[1] == 0xdeadu);
    assert(q.rejected == 0 && q.swaps == 0 && q.active == 0);
    // also fine with a zero-capacity scalar output (client passes none)
    got = 99;
    assert(call(q, &fb, kSelSetMatrix, type, 1, nullptr, 0, &got, mtx.data(),
                kSetMatrixStructBytes) == Ok);
    assert(got == 0);

    // wrong scalar arity / wrong or missing struct size are ErrShape
    const uint64_t two[2] = {2, 0};
    assert(call(q, &fb, kSelSetMatrix, two, 2, out, 2, &got, mtx.data(),
                kSetMatrixStructBytes) == ErrShape);
    assert(call(q, &fb, kSelSetMatrix, nullptr, 0, out, 2, &got, mtx.data(),
                kSetMatrixStructBytes) == ErrShape);
    assert(call(q, &fb, kSelSetMatrix, type, 1, out, 2, &got, mtx.data(),
                kSetMatrixStructBytes - 4) == ErrShape);
    assert(call(q, &fb, kSelSetMatrix, type, 1, out, 2, &got, mtx.data(),
                kSetMatrixStructBytes + 4) == ErrShape);
    assert(call(q, &fb, kSelSetMatrix, type, 1, out, 2, &got, nullptr, 0) ==
           ErrShape);
    // a declared struct size with a null buffer is ErrArg, never dereferenced
    assert(call(q, &fb, kSelSetMatrix, type, 1, out, 2, &got, nullptr,
                kSetMatrixStructBytes) == ErrArg);
    // a stray struct OUTPUT request is refused: sel=55 writes nothing
    uint8_t so[kSetMatrixStructBytes] = {0};
    uint32_t soGot = 0, nOut = 0;
    assert(structOutBytesFor(kSelSetMatrix) == -1);
    (void)callS(q, &fb, kSelSetMatrix, so, sizeof(so), &soGot, &nOut);

    // the getter and the gamma getter stay fail-closed (ErrSelector)
    assert(call(q, &fb, 54, type, 1, out, 2, &got, nullptr, 0) == ErrSelector);
    assert(call(q, &fb, 27, nullptr, 0, out, 2, &got, nullptr, 0) == ErrSelector);
    assert(structOutBytesFor(54) == -1 && structOutBytesFor(27) == -1);

    // every pre-existing selector shape is untouched by the new table entry
    assert(call(q, &fb, kSelSetColorRemapMode, type, 1, out, 2, &got) == Ok);
    assert(call(q, &fb, kSelGetColorRemapMode, nullptr, 0, out, 2, &got) == Ok &&
           got == 1 && out[0] == 2);
    assert(call(q, &fb, kSelSetCanvasSize, nullptr, 0, out, 2, &got) == Ok);
    const uint64_t en[4] = {0x1840c0000ull, 0x1234u, kNotifyTypeVsync, 0};
    assert(call(q, &fb, kSelNotifications, en, 4, out, 2, &got) == Ok);
    puts("29. sel=55 SetMatrix exact-shape no-op; sel=54/27 stay refused: ok");
  }

  // 30. v87: TimingStats, encodeLumaThumb stretch/flat, estimateMhz.
  {
    Session::TimingStats ts;
    Session::TimingSnapshot snap = {};
    assert(!ts.takeIf(2, snap));
    ts.record(1000000ull, 1020000ull);  // blit=20us, no gap yet
    assert(!ts.takeIf(2, snap));
    ts.record(1520000ull, 1560000ull);  // gap=500us, blit=40us
    assert(ts.takeIf(2, snap));
    assert(snap.n == 2 && snap.blitMinUs == 20 && snap.blitAvgUs == 30 && snap.blitMaxUs == 40);
    assert(snap.gapMinUs == 500 && snap.gapAvgUs == 500 && snap.gapMaxUs == 500);
    assert(!ts.takeIf(1, snap));

    uint8_t luma[18][32] = {};
    for (uint32_t y = 0; y < 18; ++y)
      for (uint32_t x = 0; x < 32; ++x) luma[y][x] = 0xde;
    char out[18][33] = {};
    uint8_t lo = 0, hi = 0;
    encodeLumaThumb(luma, out, &lo, &hi);
    assert(lo == 0xde && hi == 0xde && out[0][0] == '0' && out[17][31] == '0' && out[0][32] == '\0');
    luma[0][0] = 0xde;
    luma[17][31] = 0xff;
    luma[9][15] = 0xef;
    encodeLumaThumb(luma, out, &lo, &hi);
    assert(lo == 0xde && hi == 0xff && out[0][0] == '0' && out[17][31] == 'f');
    assert(out[9][15] >= '7' && out[9][15] <= '9');

    assert(estimateMhz(2000000ull, 0ull) == 0u);
    assert(estimateMhz(2000000ull, 1666666ull) == 1200u);
    puts("30. v87 TimingStats, encodeLumaThumb, estimateMhz: ok");
  }

  // 31. v92: PM8916 ULT SMPS/NLDO decode, A53PLL allowlist, SPMI v2 cmds, ramp guard.
  {
    assert(ultSmpsMicrovolts(0u, 0x3eu) == 1150000u);
    assert(ultSmpsMicrovolts(0u, 0x46u) == 1250000u);
    assert(ultSmpsMicrovolts(0u, 0x48u) == 1275000u);
    assert(ultSmpsMicrovolts(0u, 0x4cu) == 1325000u);
    assert(ultSmpsMicrovolts(0u, 0x4eu) == 1350000u);
    assert(ultSmpsMicrovolts(0u, 96u) == 0u);
    assert(ultSmpsMicrovolts(1u, 16u) == 1150000u);
    assert(ultSmpsMicrovolts(2u, 0u) == 0u);

    assert(ultNldoMicrovolts(0u, 0x3eu) == 1150000u);
    assert(ultNldoMicrovolts(0u, 0x49u) == 1287500u);
    assert(ultNldoMicrovolts(0u, 94u) == 0u);
    assert(ultNldoMicrovolts(1u, 0u) == 0u);

    assert(a53TargetVsetForL(52u) == 0x46u);
    assert(a53TargetVsetForL(57u) == 0x48u);
    assert(a53TargetVsetForL(60u) == 0x49u);
    assert(a53TargetVsetForL(63u) == 0x49u);
    assert(a53TargetVsetForL(62u) == 0u);
    assert(a53TargetVsetForL(71u) == 0u);
    assert(a53TargetVsetForL(0u) == 0u);

    assert(spmiWriteCmdV2(0x41u) == 0x00000410u);
    assert(spmiReadCmdV2(0x41u) == 0x08000410u);

    assert(a53VoltageRampSafe(1150000u, 1250000u, 1287500u));
    assert(a53VoltageRampSafe(1150000u, 1287500u, 1287500u));
    assert(a53VoltageRampSafe(1150000u, 1325000u, 1325000u));
    assert(!a53VoltageRampSafe(1150000u, 1250000u, 1150000u));  // VDD_MX too low
    assert(!a53VoltageRampSafe(1150000u, 1200000u, 1350000u));  // below TURBO floor
    assert(!a53VoltageRampSafe(1150000u, 1362500u, 1362500u));  // above ceiling
    assert(!a53VoltageRampSafe(1300000u, 1250000u, 1350000u));  // downward ramp refused
    assert(!a53VoltageRampSafe(0u, 1250000u, 1350000u));
    puts("31. v92 ULT SMPS/NLDO decode, A53PLL allowlist, SPMI v2 cmds, ramp guard: ok");
  }

  // 32. blitBGRA byte-for-byte parity (RGB/BGR, aligned/unaligned, tails, overlap).
  {
    for (int ord = 0; ord < 2; ++ord) {
      const Order order = ord ? Order::BGR : Order::RGB;
      const uint32_t widths[] = {1u, 7u, 8u, 9u, 15u, 16u, 720u};
      for (uint32_t w : widths) {
        const uint32_t h = (w == 720u) ? 4u : 3u;
        const uint32_t sStride = w * 4u + 16u;
        std::vector<uint8_t> srcBuf(size_t(h) * sStride);
        for (size_t i = 0; i < srcBuf.size(); ++i) srcBuf[i] = uint8_t((i * 73u + ord * 19u + w) & 0xffu);
        const uint32_t fStride = 2160u;
        std::vector<uint8_t> fbBuf(size_t(h + 2u) * fStride + 16u, 0xa5u);
        for (uint32_t dx : {0u, 1u, 2u, 3u}) {
          if (dx + w > 720u) continue;
          std::fill(fbBuf.begin(), fbBuf.end(), 0xa5u);
          uint8_t *base = fbBuf.data() + ((16u - (reinterpret_cast<uintptr_t>(fbBuf.data()) & 15u)) & 15u);
          Fb fb2 = {base, uint64_t(h + 2u) * fStride, 720u, h + 2u, fStride, order};
          Src s = {srcBuf.data(), uint64_t(h) * sStride, w, h, sStride};
          Rect r = {0u, 0u, w, h};
          assert(blitBGRA(s, r, fb2, dx, 1u) == Ok);
          for (uint32_t y = 0; y < h; ++y) {
            const uint8_t *sp = srcBuf.data() + size_t(y) * sStride;
            const uint8_t *dp = base + size_t(y + 1u) * fStride + dx * 3u;
            for (uint32_t x = 0; x < w; ++x) {
              const uint8_t e0 = (order == Order::RGB) ? sp[4 * x + 2] : sp[4 * x + 0];
              const uint8_t e1 = sp[4 * x + 1];
              const uint8_t e2 = (order == Order::RGB) ? sp[4 * x + 0] : sp[4 * x + 2];
              assert(dp[3 * x + 0] == e0 && dp[3 * x + 1] == e1 && dp[3 * x + 2] == e2);
            }
            if (dx + w < 720u)
              assert(base[size_t(y + 1u) * fStride + (dx + w) * 3u] == 0xa5u);
          }
          assert(base[0] == 0xa5u);
        }
      }
    }
    // Overlapping src/dst fallback stays correct without clobbering.
    std::vector<uint8_t> ov(1024u, 0u);
    for (size_t i = 0; i < 64u; ++i) ov[i] = uint8_t(i + 1u);
    Fb ovFb = {ov.data() + 3u, 512u, 16u, 1u, 64u, Order::RGB};
    Src ovSrc = {ov.data(), 64u, 16u, 1u, 64u};
    assert(blitBGRA(ovSrc, {0u, 0u, 16u, 1u}, ovFb, 0u, 0u) == Ok);
    assert(ov[3] == 3u && ov[4] == 2u && ov[5] == 1u);
    puts("32. blitBGRA row[]+writeRowWC parity (RGB/BGR, aligned/unaligned, overlap): ok");
  }

  // 33. v98: decideVsyncArmMs (y35a_vsync_fastwake) — off unchanged, fast-arm only after >=1 period.
  {
    const uint64_t kNever = ~uint64_t(0);
    assert(decideVsyncArmMs(0, 17, false) == 17);
    assert(decideVsyncArmMs(1000, 17, false) == 17);
    assert(decideVsyncArmMs(kNever, 17, false) == 17);
    assert(decideVsyncArmMs(0, 0, true) == 0);
    assert(decideVsyncArmMs(kNever, 0, true) == 0);
    assert(decideVsyncArmMs(kNever, 17, true) == kVsyncFastWakeArmMs);
    assert(decideVsyncArmMs(0, 17, true) == 17);
    assert(decideVsyncArmMs(16, 17, true) == 17);
    assert(decideVsyncArmMs(17, 17, true) == kVsyncFastWakeArmMs);
    assert(decideVsyncArmMs(18, 17, true) == kVsyncFastWakeArmMs);
    assert(decideVsyncArmMs(1000, 17, true) == kVsyncFastWakeArmMs);
    assert(decideVsyncArmMs(33, 34, true) == 34);
    assert(decideVsyncArmMs(34, 34, true) == kVsyncFastWakeArmMs);
    assert(kVsyncFastWakeArmMs == 1);
    puts("33. v98 decideVsyncArmMs: off unchanged, fast-arm only after >=1 idle period: ok");
  }

  // 34. v98: y35a_logical_canvas=1 (1008x1792 -> 720x1280 integer map, RGB/BGR, sub-rect, transform fail-closed).
  {
    assert(physToLogical(0) == 0);
    assert(physToLogical(360) == 504);
    assert(physToLogical(719) == 1007);
    assert(physToLogical(1279) == 1791);
    assert(logicalToPhysStart(0) == 0);
    assert(logicalToPhysStart(504) == 360);
    assert(logicalToPhysStart(1008) == 720);
    assert(logicalToPhysStart(1792) == 1280);
    for (uint32_t p = 0; p < kPhysWidth; ++p) {
      const uint32_t L = physToLogical(p);
      assert(logicalToPhysStart(L) <= p && p - logicalToPhysStart(L) <= 1u);
    }

    const uint32_t sStride = kCanvasWidth * 4u;
    std::vector<uint8_t> srcBuf(size_t(kCanvasHeight) * sStride, 0u);
    auto putPx = [&](uint32_t sx, uint32_t sy, uint8_t r, uint8_t g, uint8_t b) {
      uint8_t *p = srcBuf.data() + size_t(sy) * sStride + size_t(sx) * 4u;
      p[0] = b; p[1] = g; p[2] = r; p[3] = 0xffu;
    };
    putPx(0, 0, 0x11, 0x22, 0x33);
    putPx(1007, 0, 0x44, 0x55, 0x66);
    putPx(0, 1791, 0x77, 0x88, 0x99);
    putPx(1007, 1791, 0xaa, 0xbb, 0xcc);
    putPx(504, 896, 0xde, 0xad, 0xbe);
    Src bigSrc = {srcBuf.data(), uint64_t(kCanvasHeight) * sStride, kCanvasWidth, kCanvasHeight, sStride};
    std::vector<uint8_t> fbBuf(kSize, 0x5au);
    Fb dstRgb = {fbBuf.data(), kSize, kPhysWidth, kPhysHeight, kStride, Order::RGB};
    assert(blitCanvasDownscale(bigSrc, {0, 0, kCanvasWidth, kCanvasHeight}, dstRgb, {0, 0, kCanvasWidth, kCanvasHeight}) == Ok);
    auto chk = [&](const uint8_t *base, uint32_t px, uint32_t py, uint8_t e0, uint8_t e1, uint8_t e2) {
      const uint8_t *d = base + size_t(py) * kStride + size_t(px) * 3u;
      assert(d[0] == e0 && d[1] == e1 && d[2] == e2);
    };
    chk(fbBuf.data(), 0, 0, 0x11, 0x22, 0x33);
    chk(fbBuf.data(), 719, 0, 0x44, 0x55, 0x66);
    chk(fbBuf.data(), 0, 1279, 0x77, 0x88, 0x99);
    chk(fbBuf.data(), 719, 1279, 0xaa, 0xbb, 0xcc);
    chk(fbBuf.data(), 360, 640, 0xde, 0xad, 0xbe);
    Fb dstBgr = {fbBuf.data(), kSize, kPhysWidth, kPhysHeight, kStride, Order::BGR};
    assert(blitCanvasDownscale(bigSrc, {0, 0, kCanvasWidth, kCanvasHeight}, dstBgr, {0, 0, kCanvasWidth, kCanvasHeight}) == Ok);
    chk(fbBuf.data(), 0, 0, 0x33, 0x22, 0x11);
    chk(fbBuf.data(), 360, 640, 0xbe, 0xad, 0xde);

    // v101: Full-frame 921,600-px oracle check (RGB & BGR, stride 4032 and 4096).
    for (uint32_t stBytes : {kCanvasWidth * 4u, 4096u}) {
      std::vector<uint8_t> pat(size_t(kCanvasHeight) * stBytes, 0xaau);
      for (uint32_t y = 0; y < kCanvasHeight; ++y) {
        uint8_t *rowp = pat.data() + size_t(y) * stBytes;
        for (uint32_t x = 0; x < kCanvasWidth; ++x) {
          rowp[x * 4u + 0u] = uint8_t(x & 0xffu);
          rowp[x * 4u + 1u] = uint8_t(y & 0xffu);
          rowp[x * 4u + 2u] = uint8_t(((x >> 8u) | ((y >> 8u) << 2u)) ^ 0xa5u);
          rowp[x * 4u + 3u] = uint8_t((x + y) & 0xffu);
        }
      }
      Src pSrc = {pat.data(), uint64_t(kCanvasHeight) * stBytes, kCanvasWidth, kCanvasHeight, stBytes};
      for (Order ord : {Order::RGB, Order::BGR}) {
        std::fill(fbBuf.begin(), fbBuf.end(), 0x5au);
        Fb pDst = {fbBuf.data(), kSize, kPhysWidth, kPhysHeight, kStride, ord};
        assert(blitCanvasDownscale(pSrc, {0, 0, kCanvasWidth, kCanvasHeight}, pDst, {0, 0, kCanvasWidth, kCanvasHeight}) == Ok);
        for (uint32_t py = 0; py < kPhysHeight; ++py) {
          const uint64_t sy = (7ULL * py + 2ULL) / 5ULL;
          const uint8_t *srow = pat.data() + sy * stBytes;
          const uint8_t *drow = fbBuf.data() + size_t(py) * kStride;
          for (uint32_t px = 0; px < kPhysWidth; ++px) {
            const uint64_t sx = (7ULL * px + 2ULL) / 5ULL;
            const uint8_t *sp = srow + sx * 4ULL;
            const uint8_t *dp = drow + size_t(px) * 3u;
            const uint8_t e0 = ord == Order::RGB ? sp[2] : sp[0];
            const uint8_t e1 = sp[1];
            const uint8_t e2 = ord == Order::RGB ? sp[0] : sp[2];
            assert(dp[0] == e0 && dp[1] == e1 && dp[2] == e2);
          }
          for (uint32_t tail = kPhysWidth * 3u; tail < kStride; ++tail) {
            assert(drow[tail] == 0x5au);
          }
        }
      }
    }

    // Sub-rect leaves outside untouched.
    std::fill(fbBuf.begin(), fbBuf.end(), 0x5au);
    putPx(140, 140, 0xfe, 0xca, 0x01);
    assert(blitCanvasDownscale(bigSrc, {140, 140, 280, 280}, dstRgb, {140, 140, 280, 280}) == Ok);
    chk(fbBuf.data(), 100, 100, 0xfe, 0xca, 0x01);
    chk(fbBuf.data(), 0, 0, 0x5a, 0x5a, 0x5a);
    chk(fbBuf.data(), 719, 1279, 0x5a, 0x5a, 0x5a);

    // Session dispatch + transform != 0 fail-closed (zero bytes written).
    Session ls;
    ls.logicalCanvasOn = true;
    uint64_t szOut[2] = {};
    uint32_t nSz = 2;
    Call szCall = {kSelGetDisplaySize, nullptr, 0, szOut, &nSz, nullptr, 0, nullptr, nullptr, nullptr};
    assert(dispatch(ls, &dstRgb, szCall) == Ok && nSz == 2 && szOut[0] == kCanvasWidth && szOut[1] == kCanvasHeight);
    uint8_t areaBuf[8] = {};
    uint32_t areaLen = 8, nZero = 0;
    Call areaCall = {kSelGetDisplayArea, nullptr, 0, nullptr, &nZero, nullptr, 0, areaBuf, &areaLen, nullptr};
    assert(dispatch(ls, &dstRgb, areaCall) == Ok && rd32(areaBuf, 0) == kCanvasWidth && rd32(areaBuf, 4) == kCanvasHeight);
    ls.resolver = {[](void *ctx, uint32_t, Src *out) { *out = *static_cast<Src *>(ctx); return true; }, &bigSrc};
    std::fill(fbBuf.begin(), fbBuf.end(), 0x7cu);
    uint64_t bid = 0;
    assert(ls.swapBegin(bid) == Ok);
    std::vector<uint8_t> st(kSwapEndStructBytes, 0);
    auto wr = [&](uint32_t o, uint32_t v) { wr32le(st.data(), o, v); };
    wr(kOffSwapId, uint32_t(bid));
    wr(kOffEnableMask, 1u);
    wr(kOffValid, 1u);
    wr(kOffSurfaceIds, 1u);
    wr(kOffDstRects + 8, kCanvasWidth); wr(kOffDstRects + 12, kCanvasHeight);
    wr(kOffSrcRects + 8, kCanvasWidth); wr(kOffSrcRects + 12, kCanvasHeight);
    wr(kOffTransform, 1u);  // non-zero transform must fail-closed
    assert(ls.swapEndFrame(st.data(), kSwapEndStructBytes, &dstRgb) == ErrArg);
    assert(ls.lastWhy == 3);
    assert(fbBuf[0] == 0x7cu && fbBuf[kSize - 1] == 0x7cu);
    puts("34. v98 logical canvas 1008x1792->720x1280 (RGB/BGR, endpoints, sub-rect, transform fail-closed): ok");
  }

  testSpmiTransact();
  puts("display_host: all passed");
  return 0;
}
