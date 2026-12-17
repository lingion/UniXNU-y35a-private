// SPDX-License-Identifier: BSD-2-Clause-Patent
// Host acceptance test for KeyStoreCore.h.
// clang++ -std=c++17 -Wall -Wextra -Werror -fsanitize=address,undefined \
//   -fno-sanitize-recover=all Test/keystore_host.cpp -o keystore_host
#include <assert.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#include "../KeyStoreCore.h"

using namespace keystorecore;

static Call mk(uint32_t sel, const uint64_t *in, uint32_t nIn, uint64_t *out,
               uint32_t *nOut, void *so, uint32_t *soBytes) {
  Call c;
  c.sel = sel; c.in = in; c.nIn = nIn; c.out = out; c.nOut = nOut;
  c.st = 0; c.stBytes = 0; c.so = so; c.soBytes = soBytes;
  return c;
}

int main() {
  Stats s; memset(&s, 0, sizeof s);
  const uint64_t handle[1] = {static_cast<uint64_t>(-1)};

  puts("1 probe selector 0 succeeds with no args");
  { uint32_t n = 0; assert(dispatch(s, mk(0, 0, 0, 0, &n, 0, 0)) == Ok); }
  { assert(dispatch(s, mk(0, 0, 0, 0, 0, 0, 0)) == Ok); }

  puts("2 lock state: unlocked since boot, nothing else set");
  {
    uint64_t *out = static_cast<uint64_t *>(malloc(sizeof(uint64_t)));
    uint32_t n = 1;
    assert(dispatch(s, mk(7, handle, 1, out, &n, 0, 0)) == Ok);
    assert(n == 1 && out[0] == 4);
    assert(((out[0] >> 2) & 1) == 1);  // MKBDeviceUnlockedSinceBoot
    assert((out[0] & ~4ull) == 0);     // unlocked, no passcode, no timeout
    free(out);
  }

  puts("3 lock state shape rejection");
  {
    uint64_t out[2]; uint32_t n = 0;
    assert(dispatch(s, mk(7, handle, 1, out, &n, 0, 0)) == ErrShape);
    n = 1;
    assert(dispatch(s, mk(7, handle, 0, out, &n, 0, 0)) == ErrShape);
    assert(dispatch(s, mk(7, 0, 1, out, &n, 0, 0)) == ErrArg);
    assert(dispatch(s, mk(7, handle, 1, 0, &n, 0, 0)) == ErrArg);
  }

  puts("4 device state 0x11 and extended 0x23 return DER into 0x1000 buffer");
  for (uint32_t sel = 0x11; sel <= 0x23; sel += 0x12) {
    uint8_t *buf = static_cast<uint8_t *>(malloc(0x1000));
    memset(buf, 0xAA, 0x1000);
    uint32_t sz = 0x1000, n = 0;
    assert(dispatch(s, mk(sel, handle, 1, 0, &n, buf, &sz)) == Ok);
    assert(sz == sizeof(kDeviceStateDer));
    assert(memcmp(buf, kDeviceStateDer, sz) == 0);
    assert(buf[0] == 0x31 && buf[1] == sz - 2);
    assert(buf[sz] == 0xAA);
    free(buf);
  }

  puts("5 DER is well formed: every SEQUENCE holds UTF8 key + INTEGER 0");
  {
    size_t i = 2;
    while (i < sizeof(kDeviceStateDer)) {
      assert(kDeviceStateDer[i] == 0x30);
      size_t len = kDeviceStateDer[i + 1], j = i + 2;
      assert(kDeviceStateDer[j] == 0x0c);
      j += 2 + kDeviceStateDer[j + 1];
      assert(kDeviceStateDer[j] == 0x02 && kDeviceStateDer[j + 1] == 1 &&
             kDeviceStateDer[j + 2] == 0);
      assert(j + 3 == i + 2 + len);
      i += 2 + len;
    }
    assert(i == sizeof(kDeviceStateDer));
  }

  puts("6 device state bounds: exact-size buffer ok, short/oversize refused");
  {
    const uint32_t need = sizeof(kDeviceStateDer);
    uint8_t *buf = static_cast<uint8_t *>(malloc(need));
    uint32_t sz = need;
    assert(dispatch(s, mk(0x11, handle, 1, 0, 0, buf, &sz)) == Ok);
    sz = need - 1;
    assert(dispatch(s, mk(0x11, handle, 1, 0, 0, buf, &sz)) == ErrBounds);
    sz = 0x1001;
    assert(dispatch(s, mk(0x11, handle, 1, 0, 0, buf, &sz)) == ErrBounds);
    assert(dispatch(s, mk(0x11, handle, 1, 0, 0, 0, &sz)) == ErrArg);
    free(buf);
  }

  puts("7 every other selector fails closed");
  {
    uint64_t out[16]; uint32_t n = 16;
    for (uint32_t sel = 0; sel < 256; ++sel) {
      if (sel == 0 || sel == 7 || sel == 0x11 || sel == 0x23) continue;
      if (sel == 0x0a || sel == 0x0b || sel == 0x0e || sel == 0x1a ||
          sel == 0x1b || sel == 0x22 || sel == 0x61)
        continue;  // served selectors, covered by checks 10-17
      assert(dispatch(s, mk(sel, handle, 1, out, &n, 0, 0)) == ErrSelector);
    }
    assert(dispatch(s, mk(0xFFFFFFFFu, 0, 0, 0, 0, 0, 0)) == ErrSelector);
  }

  puts("8 struct input never accepted");
  {
    uint8_t blob[8] = {0}; uint32_t n = 1; uint64_t out[1];
    Call c = mk(7, handle, 1, out, &n, 0, 0);
    c.st = blob; c.stBytes = 8;
    assert(dispatch(s, c) == ErrShape);
  }

  puts("9 stats");
  assert(s.lockQueries == 1 && s.stateQueries == 3);
  assert(s.calls > s.rejected && s.rejected > 0);

  puts("10 sel 0xe get-system: nIn=0 and nIn=1 both answer out[0]=0");
  {
    uint64_t out[1] = {0xFF}; uint32_t n = 1;
    assert(dispatch(s, mk(0x0e, 0, 0, out, &n, 0, 0)) == Ok);
    assert(n == 1 && out[0] == 0);
    out[0] = 0xFF; n = 1;
    assert(dispatch(s, mk(0x0e, handle, 1, out, &n, 0, 0)) == Ok);
    assert(n == 1 && out[0] == 0);
    n = 1;  // nIn=2 has no shape: fail closed, not a selector error
    assert(dispatch(s, mk(0x0e, handle, 2, out, &n, 0, 0)) == ErrShape);
    n = 0;  // no scalar-out capacity
    assert(dispatch(s, mk(0x0e, 0, 0, out, &n, 0, 0)) == ErrShape);
  }

  puts("11 sel 0x1a assert-hold (nIn=3) ok, wrong count refused");
  {
    const uint64_t in3[3] = {1, 2, 3}; uint32_t n = 0;
    assert(dispatch(s, mk(0x1a, in3, 3, 0, &n, 0, 0)) == Ok);
    assert(dispatch(s, mk(0x1a, in3, 2, 0, &n, 0, 0)) == ErrShape);
    assert(dispatch(s, mk(0x1a, 0, 3, 0, &n, 0, 0)) == ErrArg);
  }

  puts("12 sel 0x1b assert-drop and 0x61 assert-consume (nIn=1) ok");
  {
    uint32_t n = 0;
    assert(dispatch(s, mk(0x1b, handle, 1, 0, &n, 0, 0)) == Ok);
    assert(dispatch(s, mk(0x1b, handle, 0, 0, &n, 0, 0)) == ErrShape);
    assert(dispatch(s, mk(0x61, handle, 1, 0, &n, 0, 0)) == Ok);
    assert(dispatch(s, mk(0x61, handle, 3, 0, &n, 0, 0)) == ErrShape);
  }

  puts("13 sel 0x22 stash-load (nIn=2) returns out[0]=0");
  {
    const uint64_t in2[2] = {1, 2}; uint64_t out[1] = {0xFF}; uint32_t n = 1;
    assert(dispatch(s, mk(0x22, in2, 2, out, &n, 0, 0)) == Ok);
    assert(n == 1 && out[0] == 0);
    n = 1;
    assert(dispatch(s, mk(0x22, in2, 1, out, &n, 0, 0)) == ErrShape);
    n = 0;
    assert(dispatch(s, mk(0x22, in2, 2, out, &n, 0, 0)) == ErrShape);
  }

  puts("14 wrap 0xa -> unwrap 0xb round-trip recovers the exact key");
  {
    uint8_t key[32], blob[72], back[32];
    for (uint32_t i = 0; i < 32; ++i) key[i] = static_cast<uint8_t>(i * 7 + 3);
    memset(blob, 0xAA, sizeof blob);
    memset(back, 0xBB, sizeof back);
    const uint64_t in2[2] = {5, 9};
    uint64_t out[1] = {0}; uint32_t n = 1, sz = 72;
    Call w = mk(0x0a, in2, 2, out, &n, blob, &sz);
    w.st = key; w.stBytes = 32;
    assert(dispatch(s, w) == Ok);
    assert(sz == 72 && out[0] == 72 && n == 1);
    assert(memcmp(blob, "Y35AAKS1", 8) == 0);
    assert(blob[8] == 5 && blob[16] == 9);
    assert(memcmp(blob + 40, key, 32) != 0);  // key is not stored in clear
    for (uint32_t i = 0; i < 32; ++i)
      assert((blob[40 + i] ^ kWrapDeviceConst[i]) == key[i]);
    uint64_t out2[1] = {0}; uint32_t n2 = 1, sz2 = 32;
    Call u = mk(0x0b, in2, 2, out2, &n2, back, &sz2);
    u.st = blob; u.stBytes = 72;
    assert(dispatch(s, u) == Ok);
    assert(sz2 == 32 && out2[0] == 32 && n2 == 1);
    assert(memcmp(back, key, 32) == 0);
  }

  puts("15 unwrap with bad magic refused (ErrArg), key buffer untouched");
  {
    uint8_t blob[72], back[32];
    memset(blob, 0, sizeof blob);
    memcpy(blob, "Y35AAKS2", 8);
    memset(back, 0xBB, sizeof back);
    const uint64_t in2[2] = {5, 9};
    uint64_t out[1] = {0}; uint32_t n = 1, sz = 32;
    Call u = mk(0x0b, in2, 2, out, &n, back, &sz);
    u.st = blob; u.stBytes = 72;
    assert(dispatch(s, u) == ErrArg);
    assert(back[0] == 0xBB && back[31] == 0xBB && sz == 32);
  }

  puts("16 wrap/unwrap wrong struct size refused (ErrShape)");
  {
    uint8_t key[72], dst[72];
    memset(key, 1, sizeof key);
    const uint64_t in2[2] = {1, 2};
    uint64_t out[1] = {0}; uint32_t n = 1, sz = 72;
    const uint32_t badWrap[] = {0, 31, 33, 72};
    for (size_t i = 0; i < sizeof badWrap / sizeof badWrap[0]; ++i) {
      Call w = mk(0x0a, in2, 2, out, &n, dst, &sz);
      w.st = key; w.stBytes = badWrap[i];
      assert(dispatch(s, w) == ErrShape);
    }
    const uint32_t badUnwrap[] = {0, 32, 71, 73};
    for (size_t i = 0; i < sizeof badUnwrap / sizeof badUnwrap[0]; ++i) {
      sz = 32;
      Call u = mk(0x0b, in2, 2, out, &n, dst, &sz);
      u.st = key; u.stBytes = badUnwrap[i];
      assert(dispatch(s, u) == ErrShape);
    }
    // wrap with undersized output buffer refused; null struct refused
    sz = 71;
    Call w = mk(0x0a, in2, 2, out, &n, dst, &sz);
    w.st = key; w.stBytes = 32;
    assert(dispatch(s, w) == ErrBounds);
    sz = 72;
    w.st = 0;
    assert(dispatch(s, w) == ErrArg);
  }

  puts("17 selectors expecting stIn=0 reject any struct input");
  {
    uint8_t blob[8] = {0};
    const uint64_t in3[3] = {1, 2, 3}; const uint64_t in2[2] = {1, 2};
    uint64_t out[1]; uint32_t n = 1;
    Call a = mk(0x1a, in3, 3, 0, &n, 0, 0); a.st = blob; a.stBytes = 8;
    assert(dispatch(s, a) == ErrShape);
    Call b = mk(0x22, in2, 2, out, &n, 0, 0); b.st = blob; b.stBytes = 8;
    assert(dispatch(s, b) == ErrShape);
    Call g = mk(0x0e, 0, 0, out, &n, 0, 0); g.st = blob; g.stBytes = 8;
    assert(dispatch(s, g) == ErrShape);
    Call d = mk(0x61, handle, 1, 0, &n, 0, 0); d.st = blob; d.stBytes = 8;
    assert(dispatch(s, d) == ErrShape);
  }

  puts("keystore_host OK");
  return 0;
}
