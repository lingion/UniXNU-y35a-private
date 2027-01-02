// SPDX-License-Identifier: BSD-2-Clause-Patent
// Regression for AWS-ZLG MEDIUM findings on DisplayCore.h (offline private copy):
//   F-04: canvasMode==2 selects the canvas blit, but the transform gate was keyed
//         only on logicalCanvasOn, so a rotated layer was composed as unrotated.
//   F-05: blitTransformed bounded dst against the canvas constants, not the real Fb.
// Build (ASan+UBSan, same flags as display_host.cpp):
//   clang++ -std=c++17 -Wall -Wextra -Werror -fsanitize=address,undefined \
//     -fno-sanitize-recover=all Test/display_core_med_fix_host.cpp -o med_fix_host
// Run: ./med_fix_host [f04|f05|all]
#include "../DisplayCore.h"
#include <assert.h>
#include <stdio.h>
#include <string.h>

#include <algorithm>
#include <vector>

using namespace displaycore;

static void put32(std::vector<uint8_t> &t, uint32_t off, uint32_t v) {
  t[off] = uint8_t(v); t[off + 1] = uint8_t(v >> 8);
  t[off + 2] = uint8_t(v >> 16); t[off + 3] = uint8_t(v >> 24);
}

static void putRect(std::vector<uint8_t> &t, uint32_t off, Rect r) {
  put32(t, off, r.x); put32(t, off + 4, r.y);
  put32(t, off + 8, r.w); put32(t, off + 12, r.h);
}

static void addLayer0(std::vector<uint8_t> &t, Rect src, Rect dst, uint32_t xf) {
  put32(t, kOffSurfaceIds, 1u);
  putRect(t, kOffDstRects, dst);
  put32(t, kOffValid, 1u);
  putRect(t, kOffSrcRects, src);
  put32(t, kOffTransform, xf);
  put32(t, kOffEnableMask, 1u);
}

static uint32_t runOneLayer(Session &s, Fb &fb, Rect src, Rect dst, uint32_t xf) {
  uint64_t id = 0;
  assert(s.swapBegin(id) == Ok);
  std::vector<uint8_t> t(kSwapEndStructBytes, 0);
  put32(t, kOffSwapId, uint32_t(id));
  addLayer0(t, src, dst, xf);
  return s.swapEndFrame(t.data(), kSwapEndStructBytes, &fb);
}

static void testF04CanvasMode2TransformFailClosed() {
  const uint32_t sw = 100, sh = 100, sStride = sw * 4u;
  std::vector<uint8_t> srcBuf(size_t(sh) * sStride, 0x5au);
  Src surf = {srcBuf.data(), uint64_t(srcBuf.size()), sw, sh, sStride};
  std::vector<uint8_t> fbBuf(size_t(kStride) * kHeight, 0x7cu);
  Fb fb = {fbBuf.data(), uint64_t(fbBuf.size()), kWidth, kHeight, kStride, Order::RGB};
  const Rect r100 = {0, 0, 100, 100};

  Session canvas2;
  canvas2.resolver = {[](void *ctx, uint32_t, Src *out) { *out = *static_cast<Src *>(ctx); return true; }, &surf};
  canvas2.canvasMode = 2;
  uint32_t rc = runOneLayer(canvas2, fb, r100, r100, 0u);
  assert(rc == Ok);

  std::fill(fbBuf.begin(), fbBuf.end(), 0x7cu);
  canvas2.lastWhy = 0;
  rc = runOneLayer(canvas2, fb, r100, r100, 1u);
  assert(rc == ErrArg);
  assert(canvas2.lastWhy == 3);
  assert(fbBuf[0] == 0x7cu);
  assert(fbBuf[size_t(99) * kStride + 99 * 3u] == 0x7cu);
  puts("F-04 canvasMode=2 transform!=0 fail-closed (logicalCanvasOn=false): ok");

  Session native;
  native.resolver = {[](void *ctx, uint32_t, Src *out) { *out = *static_cast<Src *>(ctx); return true; }, &surf};
  std::fill(fbBuf.begin(), fbBuf.end(), 0x7cu);
  rc = runOneLayer(native, fb, r100, r100, 1u);
  assert(rc == Ok);
  assert(fbBuf[0] != 0x7cu);
  puts("F-04 native (canvasMode=0) transform still composes: ok");
}

static void testF05BlitTransformedDstBoundsAgainstFb() {
  std::vector<uint8_t> srcBuf(400, 0x33u);
  Src s = {srcBuf.data(), uint64_t(srcBuf.size()), 100, 1, 400};
  std::vector<uint8_t> fbBuf(1536, 0x7cu);
  Fb f = {fbBuf.data(), uint64_t(fbBuf.size()), 64, 8, 192, Order::RGB};

  const Rect overflow = {0, 7, 200, 1};
  const uint32_t rcBad = blitTransformed(s, Rect{0, 0, 100, 1}, f, overflow, 1u);
  assert(rcBad == ErrBounds);
  assert(fbBuf[0] == 0x7cu && fbBuf.back() == 0x7cu);

  const Rect inside = {0, 7, 64, 1};
  const uint32_t rcOk = blitTransformed(s, Rect{0, 0, 64, 1}, f, inside, 1u);
  assert(rcOk == Ok);
  puts("F-05 blitTransformed dst rejected against real Fb (ASan overflow pre-fix): ok");
}

int main(int argc, char **argv) {
  const char *which = argc > 1 ? argv[1] : "all";
  if (!strcmp(which, "all") || !strcmp(which, "f04")) testF04CanvasMode2TransformFailClosed();
  if (!strcmp(which, "all") || !strcmp(which, "f05")) testF05BlitTransformedDstBoundsAgainstFb();
  puts("display_core_med_fix_host: passed");
  return 0;
}
