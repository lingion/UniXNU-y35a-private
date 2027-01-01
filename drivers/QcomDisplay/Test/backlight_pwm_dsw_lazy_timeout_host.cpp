// SPDX-License-Identifier: BSD-2-Clause-Patent
// Host acceptance for K-1: timeouts must advance without any external timer
// or onTimeoutTick() caller, via the clock-aware touchSuspended(nowMs). Pure,
// no IOKit.
// Build (also -std=c++11 / -std=c++14):
//   clang++ -std=c++17 -Wall -Wextra -Werror -pedantic \
//     -fsanitize=address,undefined -fno-sanitize-recover=all \
//     -fno-omit-frame-pointer -O1 \
//     Test/backlight_pwm_dsw_lazy_timeout_host.cpp -o backlight_pwm_dsw_lazy_timeout_host
#include "../BacklightPwmDswBridge.h"

#include <cstdio>

using displaycore::BacklightPwmDswBridge;

static int gFailures = 0;
#define CHECK(x)                                                         \
  do {                                                                   \
    if (!(x)) {                                                         \
      std::fprintf(stderr, "FAIL:%d %s\n", __LINE__, #x);               \
      ++gFailures;                                                      \
    }                                                                   \
  } while (0)

static void testDefaultOffLazyPathIsNoOp() {
  BacklightPwmDswBridge b;
  b.init(0);
  CHECK(!b.touchSuspended(10000));
  CHECK(b.dsw.state == DSW_ON);
}

static void testLazyTimeoutFromQuiescingSelfHeals() {
  BacklightPwmDswBridge b;
  b.init(0);
  b.setEnabled(true);
  CHECK(b.onRequestPowerChange(0, 0) == DSW_OK);
  CHECK(b.touchSuspended(DSW_BACKLIGHT_OFF_TIMEOUT_MS - 1));
  CHECK(b.dsw.state == DSW_QUIESCING);
  CHECK(b.touchSuspended(DSW_BACKLIGHT_OFF_TIMEOUT_MS));
  CHECK(b.dsw.state == DSW_RECOVERY);
  const uint64_t recoveryEnd = DSW_BACKLIGHT_OFF_TIMEOUT_MS + DSW_RECOVERY_TIMEOUT_MS;
  CHECK(b.touchSuspended(recoveryEnd - 1));
  CHECK(!b.touchSuspended(recoveryEnd));
  CHECK(b.dsw.state == DSW_ON);
}

static void testLazyTimeoutFromOffSelfHeals() {
  BacklightPwmDswBridge b;
  b.init(0);
  b.setEnabled(true);
  CHECK(b.onRequestPowerChange(0, 0) == DSW_OK);
  CHECK(b.onBacklightOffAck(10) == DSW_OK);
  CHECK(b.touchSuspended(10 + DSW_RECOVERY_TIMEOUT_MS - 1));
  CHECK(b.dsw.state == DSW_OFF);
  CHECK(b.touchSuspended(10 + DSW_RECOVERY_TIMEOUT_MS));
  CHECK(b.dsw.state == DSW_RECOVERY);
  CHECK(!b.touchSuspended(10 + 2 * DSW_RECOVERY_TIMEOUT_MS));
  CHECK(b.dsw.state == DSW_ON);
}

static void testLazyTimeoutDoesNotFireEarly() {
  BacklightPwmDswBridge b;
  b.init(0);
  b.setEnabled(true);
  CHECK(b.onRequestPowerChange(0, 1000) == DSW_OK);
  CHECK(b.touchSuspended(1000 + DSW_BACKLIGHT_OFF_TIMEOUT_MS - 1));
  CHECK(b.dsw.state == DSW_QUIESCING);
  CHECK(b.onBacklightOffAck(1000 + DSW_BACKLIGHT_OFF_TIMEOUT_MS - 1) == DSW_OK);
  CHECK(b.dsw.state == DSW_OFF);
  CHECK(b.touchSuspended(1000 + DSW_BACKLIGHT_OFF_TIMEOUT_MS + 1));
  CHECK(b.dsw.state == DSW_OFF);
}

int main() {
  testDefaultOffLazyPathIsNoOp();
  testLazyTimeoutFromQuiescingSelfHeals();
  testLazyTimeoutFromOffSelfHeals();
  testLazyTimeoutDoesNotFireEarly();
  if (gFailures) {
    std::fprintf(stderr, "FAIL: %d check(s) failed\n", gFailures);
    return 1;
  }
  std::puts("PASS backlight_pwm_dsw_lazy_timeout_host checks");
  return 0;
}
