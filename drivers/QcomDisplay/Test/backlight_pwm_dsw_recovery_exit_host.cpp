// SPDX-License-Identifier: BSD-2-Clause-Patent
// Host acceptance for K-2: DSW_RECOVERY must have a safe exit that does not
// depend on a reboot. Pure, no IOKit.
// Build (also -std=c++11 / -std=c++14):
//   clang++ -std=c++17 -Wall -Wextra -Werror -pedantic \
//     -fsanitize=address,undefined -fno-sanitize-recover=all \
//     -fno-omit-frame-pointer -O1 \
//     Test/backlight_pwm_dsw_recovery_exit_host.cpp -o backlight_pwm_dsw_recovery_exit_host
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

static void testRecoveryExitFromQuiescing() {
  BacklightPwmDswBridge b;
  b.init(0);
  b.setEnabled(true);
  CHECK(b.onRequestPowerChange(0, 0) == DSW_OK);
  CHECK(b.onTimeoutTick(DSW_BACKLIGHT_OFF_TIMEOUT_MS) == DSW_OK);
  CHECK(b.dsw.state == DSW_RECOVERY);
  const uint64_t recoveryEnd = DSW_BACKLIGHT_OFF_TIMEOUT_MS + DSW_RECOVERY_TIMEOUT_MS;
  CHECK(b.onTimeoutTick(recoveryEnd - 1) == DSW_REJECTED);
  CHECK(b.dsw.state == DSW_RECOVERY);
  CHECK(b.onRequestPowerChange(1, recoveryEnd - 1) == DSW_REJECTED);
  CHECK(b.touchSuspended());
  CHECK(b.onTimeoutTick(recoveryEnd) == DSW_OK);
  CHECK(b.dsw.state == DSW_ON);
  CHECK(!b.touchSuspended());
  CHECK(b.onRequestPowerChange(0, recoveryEnd + 1) == DSW_OK);
  CHECK(b.dsw.state == DSW_QUIESCING);
}

static void testRecoveryExitFromWaking() {
  BacklightPwmDswBridge b;
  b.init(0);
  b.setEnabled(true);
  CHECK(b.onRequestPowerChange(0, 0) == DSW_OK);
  CHECK(b.onBacklightOffAck(10) == DSW_OK);
  CHECK(b.onRequestPowerChange(1, 20) == DSW_OK);
  CHECK(b.dsw.state == DSW_WAKING);
  CHECK(b.onTimeoutTick(20 + DSW_WAKE_TIMEOUT_MS - 1) == DSW_REJECTED);
  CHECK(b.onTimeoutTick(20 + DSW_WAKE_TIMEOUT_MS) == DSW_OK);
  CHECK(b.dsw.state == DSW_RECOVERY);
  CHECK(b.onTimeoutTick(20 + DSW_WAKE_TIMEOUT_MS + DSW_RECOVERY_TIMEOUT_MS) == DSW_OK);
  CHECK(b.dsw.state == DSW_ON);
  CHECK(!b.touchSuspended());
}

static void testRecoveryExitFromOff() {
  BacklightPwmDswBridge b;
  b.init(0);
  b.setEnabled(true);
  CHECK(b.onRequestPowerChange(0, 0) == DSW_OK);
  CHECK(b.onBacklightOffAck(10) == DSW_OK);
  CHECK(b.onTimeoutTick(10 + DSW_RECOVERY_TIMEOUT_MS) == DSW_OK);
  CHECK(b.dsw.state == DSW_RECOVERY);
  CHECK(b.onTimeoutTick(10 + 2 * DSW_RECOVERY_TIMEOUT_MS) == DSW_OK);
  CHECK(b.dsw.state == DSW_ON);
  CHECK(!b.touchSuspended());
}

int main() {
  testRecoveryExitFromQuiescing();
  testRecoveryExitFromWaking();
  testRecoveryExitFromOff();
  if (gFailures) {
    std::fprintf(stderr, "FAIL: %d check(s) failed\n", gFailures);
    return 1;
  }
  std::puts("PASS backlight_pwm_dsw_recovery_exit_host checks");
  return 0;
}
