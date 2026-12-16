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
  puts("keystore_host OK");
  return 0;
}
