// SPDX-License-Identifier: BSD-2-Clause-Patent
// Host acceptance for DisplayCore.h (the code the kernel shell runs).
// Build:
//   clang++ -std=c++17 -Wall -Wextra -Werror -fsanitize=address,undefined \
//     -fno-sanitize-recover=all Test/display_host.cpp -o display_host
#include "../DisplayCore.h"
#include <assert.h>
#include <stdio.h>
#include <string.h>

#include <vector>

using namespace displaycore;

static uint32_t call(Session &s, Fb *fb, uint32_t sel, const uint64_t *in,
                     uint32_t nIn, uint64_t *out, uint32_t cap, uint32_t *got,
                     const void *st = nullptr, uint32_t stBytes = 0) {
  uint32_t n = cap;
  Call c = {sel, in, nIn, out, &n, st, stBytes};
  const uint32_t rc = dispatch(s, fb, c);
  if (got) *got = n;
  return rc;
}

int main() {
  // exact-size heap buffer: ASan flags any byte past the retained window.
  std::vector<uint8_t> mem(kSize, 0x5a);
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
  assert(call(s, &fb, kSelGetLayerDefaultSurface, lin, 2, out, 1, &got) == Ok);
  puts("2. GetDisplaySize/GetID/IsMainDisplay/GetLayerDefaultSurface: ok");

  // 3. shape enforcement (fail closed)
  assert(call(s, &fb, kSelGetDisplaySize, nullptr, 0, out, 1, &got) == ErrShape);
  assert(call(s, &fb, kSelGetDisplaySize, lin, 1, out, 2, &got) == ErrShape);
  assert(call(s, &fb, 999, nullptr, 0, out, 4, &got) == ErrSelector);
  assert(call(s, &fb, kSelGetDisplaySize, nullptr, 1, out, 2, &got) == ErrShape);
  assert(call(s, &fb, kSelSwapEnd, nullptr, 0, out, 0, &got, nullptr, kSwapEndStructBytes) == ErrArg);
  puts("3. selector/scalar/struct shape rejection: ok");

  // 4. BGRA32 -> r8g8b8 swap blit
  const uint32_t W = 4, H = 3, SS = W * 4 + 8;
  std::vector<uint8_t> src(SS * H);
  for (uint32_t y = 0; y < H; ++y)
    for (uint32_t x = 0; x < W; ++x) {
      uint8_t *p = &src[y * SS + x * 4];
      p[0] = uint8_t(0x10 + x); p[1] = uint8_t(0x20 + y); p[2] = 0x30; p[3] = 0x80;
    }
  Src sv = {src.data(), src.size(), W, H, SS};
  std::vector<uint8_t> tx(kSwapEndStructBytes, 0);
  assert(call(s, &fb, kSelSwapBegin, nullptr, 0, out, 1, &got) == Ok && out[0] == 1);
  const uint64_t id = out[0];
  assert(call(s, &fb, kSelSwapBegin, nullptr, 0, out, 1, &got) == ErrState);
  assert(s.setLayer(id + 1, sv, Rect{0, 0, W, H}, 10, 20) == ErrState);
  assert(s.setLayer(id, sv, Rect{0, 0, W, H}, 10, 20) == Ok);
  assert(call(s, &fb, kSelSwapEnd, nullptr, 0, out, 0, &got, tx.data(), 0x277) == ErrShape);
  assert(s.active == id);
  assert(call(s, &fb, kSelSwapEnd, nullptr, 0, out, 0, &got, tx.data(), kSwapEndStructBytes) == Ok);
  assert(s.swaps == 1 && s.active == 0 && s.completed == id);
  for (uint32_t y = 0; y < H; ++y)
    for (uint32_t x = 0; x < W; ++x) {
      const uint8_t *d = &mem[(20 + y) * kStride + (10 + x) * 3];
      assert(d[0] == 0x30 && d[1] == 0x20 + y && d[2] == 0x10 + x);
    }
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
  // OOB layer through the session: swap completes, frame rejected, no write
  assert(call(s, &fb, kSelSwapBegin, nullptr, 0, out, 1, &got) == Ok);
  assert(s.setLayer(out[0], sv, Rect{0, 0, W + 1, H}, 0, 0) == ErrBounds);
  assert(s.setLayer(out[0], sv, Rect{0, 0, W, H}, 718, 0) == Ok);
  assert(call(s, &fb, kSelSwapEnd, nullptr, 0, out, 0, &got, tx.data(), kSwapEndStructBytes) == ErrBounds);
  assert(mem == snap && s.active == 0 && s.swaps == 1);
  assert(call(s, &fb, kSelSwapEnd, nullptr, 0, out, 0, &got, tx.data(), kSwapEndStructBytes) == ErrState);
  puts("6. fail-closed OOB rejection (no byte written): ok");

  // 7. cancel + id wrap
  assert(call(s, &fb, kSelSwapBegin, nullptr, 0, out, 1, &got) == Ok);
  assert(call(s, &fb, kSelSwapCancel, nullptr, 0, out, 0, &got) == Ok && s.active == 0);
  s.nextId = 0xFFFFFFFFu;
  uint64_t a, b;
  assert(s.swapBegin(a) == Ok && s.swapCancel() == Ok && s.swapBegin(b) == Ok);
  assert(a == 0xFFFFFFFFu && b == 1);
  puts("7. SwapCancel and swap-id wrap (never 0): ok");

  // 8. full-frame blit touches exactly the window
  std::vector<uint8_t> full(720u * 4 * 1280, 0xcc);
  Src fs = {full.data(), full.size(), 720, 1280, 720 * 4};
  assert(blitBGRA(fs, Rect{0, 0, 720, 1280}, fb, 0, 0) == Ok);
  assert(mem.front() == 0xcc && mem.back() == 0xcc);
  puts("8. full 720x1280 frame inside retained window: ok");
  puts("display_host: all passed");
  return 0;
}
