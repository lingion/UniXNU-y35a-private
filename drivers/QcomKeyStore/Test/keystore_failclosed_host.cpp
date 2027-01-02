// SPDX-License-Identifier: BSD-2-Clause-Patent
// Default-build fail-closed check for KeyStoreCore.h. Compile WITHOUT
// QCOM_KEYSTORE_ALLOW_STATIC_XOR_PROTOTYPE (the default for the kernel build).
// clang++ -std=c++17 -Wall -Wextra -Werror -fsanitize=address,undefined \
//   -fno-sanitize-recover=all Test/keystore_failclosed_host.cpp -o keystore_failclosed_host
#include <assert.h>
#include <stdio.h>
#include <string.h>

#include "../KeyStoreCore.h"

using namespace keystorecore;

static Call mk(uint32_t sel, const uint64_t *in, uint32_t nIn, uint64_t *out,
               uint32_t *nOut, const void *st, uint32_t stBytes, void *so,
               uint32_t *soBytes) {
  Call c;
  c.sel = sel; c.in = in; c.nIn = nIn; c.out = out; c.nOut = nOut;
  c.st = st; c.stBytes = stBytes; c.so = so; c.soBytes = soBytes;
  return c;
}

int main() {
  Stats s; memset(&s, 0, sizeof s);
  const uint64_t in2[2] = {5, 9};
  const uint64_t handle[1] = {static_cast<uint64_t>(-1)};
  uint8_t key[32], blob[72], back[32];
  memset(key, 0x42, sizeof key);

  puts("1 wrap 0x0a refused with ErrSelector, output untouched");
  {
    uint64_t out[1] = {0}; uint32_t n = 1, sz = 72;
    memset(blob, 0xAA, sizeof blob);
    assert(dispatch(s, mk(SelWrapKey, in2, 2, out, &n, key, 32, blob, &sz)) == ErrSelector);
    for (uint32_t i = 0; i < sizeof blob; ++i) assert(blob[i] == 0xAA);
    assert(sz == 72 && n == 1 && out[0] == 0);
  }

  puts("2 unwrap 0x0b refused with ErrSelector, key buffer untouched");
  {
    memset(blob, 0, sizeof blob);
    memcpy(blob, "Y35AAKS1", 8);
    memset(back, 0xBB, sizeof back);
    uint64_t out[1] = {0}; uint32_t n = 1, sz = 32;
    assert(dispatch(s, mk(SelUnwrapKey, in2, 2, out, &n, blob, 72, back, &sz)) == ErrSelector);
    for (uint32_t i = 0; i < sizeof back; ++i) assert(back[i] == 0xBB);
  }

  puts("3 shape checks still precede the gate (ErrShape, not ErrSelector)");
  {
    uint64_t out[1] = {0}; uint32_t n = 1, sz = 72;
    assert(dispatch(s, mk(SelWrapKey, in2, 1, out, &n, key, 32, blob, &sz)) == ErrShape);
    assert(dispatch(s, mk(SelUnwrapKey, in2, 2, out, &n, blob, 71, back, &sz)) == ErrShape);
  }

  puts("4 other selectors unaffected: probe and lock state still served");
  {
    uint64_t out[1] = {0}; uint32_t n = 1;
    assert(dispatch(s, mk(SelProbe, 0, 0, 0, 0, 0, 0, 0, 0)) == Ok);
    assert(dispatch(s, mk(SelGetLockState, handle, 1, out, &n, 0, 0, 0, 0)) == Ok);
    assert(out[0] == kLockStateUnlockedSinceBoot);
  }

  puts("5 unknown selector still ErrSelector");
  assert(dispatch(s, mk(0xFFFFFFFFu, 0, 0, 0, 0, 0, 0, 0, 0)) == ErrSelector);

  puts("keystore_failclosed_host OK");
  return 0;
}
