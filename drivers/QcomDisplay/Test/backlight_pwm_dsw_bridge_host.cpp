// SPDX-License-Identifier: BSD-2-Clause-Patent
// Host acceptance for BacklightPwmDswBridge.h (pure, no IOKit).
// Build (also -std=c++11 / -std=c++14):
//   clang++ -std=c++17 -Wall -Wextra -Werror -pedantic \
//     -fsanitize=address,undefined -fno-sanitize-recover=all \
//     -fno-omit-frame-pointer -O1 \
//     Test/backlight_pwm_dsw_bridge_host.cpp -o backlight_pwm_dsw_bridge_host
//
// Covers: illegal state-transition rejection, the anti-stuck timeout
// fallback, screen-off touch suppression, the default-off no-op contract,
// the pure PMIC-window accessor, and the project's mutation red-check
// convention (build with -DBPDB_MUTANT_DEFAULT_ON to intentionally break
// the default-off guarantee and confirm CHECK below goes red at runtime,
// not at compile time or via a sanitizer fault).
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

// 1. Default-off contract: a freshly-init()'d bridge ignores every event
// and reports no touch suppression, regardless of how many events arrive,
// until setEnabled(true) is called. This is the guarantee the rest of the
// driver patch relies on for "zero behaviour change unless opted in".
static void testDefaultOffIsNoOp() {
  BacklightPwmDswBridge b;
  b.init(0);
#ifdef BPDB_MUTANT_DEFAULT_ON
  b.enabled = true;  // intentionally broken: default-off invariant removed
#endif
  CHECK(!b.enabled);
  CHECK(!b.touchSuspended());
  CHECK(b.onRequestPowerChange(0, 1) == DSW_IGNORED);
  CHECK(b.onRequestPowerChange(1, 2) == DSW_IGNORED);
  CHECK(b.onFrameComposited(3) == DSW_IGNORED);
  CHECK(b.onTimeoutTick(10000) == DSW_IGNORED);
  CHECK(b.onBacklightOffAck(4) == DSW_IGNORED);
  CHECK(b.onBacklightOnAck(5) == DSW_IGNORED);
  CHECK(b.dsw.state == DSW_ON);        // never mutated while disabled
  CHECK(!b.touchSuspended());          // still false: disabled wins
}

// 2. Illegal state-transition rejection once enabled: a wake edge while ON,
// a backlight-on ack without a frame, and any event after RECOVERY must all
// be rejected by the underlying contract (display_sleep_wake_contract.h),
// and the bridge must not silently swallow or reinterpret that rejection.
static void testIllegalTransitionsRejected() {
  BacklightPwmDswBridge b;
  b.init(10);
  b.setEnabled(true);
  CHECK(b.onFrameComposited(11) == DSW_REJECTED);       // ON: no frame event
  CHECK(b.onBacklightOffAck(12) == DSW_REJECTED);        // ON: no ack expected
  CHECK(b.onRequestPowerChange(0, 20) == DSW_OK);        // -> QUIESCING
  CHECK(b.onRequestPowerChange(0, 21) == DSW_REJECTED);  // QUIESCING: no 2nd lock
  CHECK(b.onFrameComposited(22) == DSW_REJECTED);        // QUIESCING: no frame yet
  CHECK(b.onBacklightOffAck(30) == DSW_OK);              // -> OFF
  CHECK(b.onRequestPowerChange(1, 40) == DSW_OK);        // wake edge -> WAKING
  CHECK(b.onBacklightOnAck(41) == DSW_REJECTED);         // WAKING: frame not ready
  CHECK(b.onFrameComposited(42) == DSW_OK);
  CHECK(b.onBacklightOnAck(43) == DSW_OK);               // -> ON
  CHECK(b.dsw.state == DSW_ON);
}

// 3. Anti-black-screen-stuck timeout fallback: if the (not-yet-wired)
// backlight-off ack never arrives, the driver must not hang in QUIESCING
// forever. onTimeoutTick() must carry it to DSW_RECOVERY once
// DSW_BACKLIGHT_OFF_TIMEOUT_MS has elapsed, and RECOVERY must reject
// everything afterwards (fail closed, not fail silent).
static void testTimeoutFallback() {
  BacklightPwmDswBridge b;
  b.init(0);
  b.setEnabled(true);
  CHECK(b.onRequestPowerChange(0, 0) == DSW_OK);  // -> QUIESCING @ t=0
  CHECK(b.onTimeoutTick(DSW_BACKLIGHT_OFF_TIMEOUT_MS - 1) == DSW_REJECTED);
  CHECK(b.dsw.state == DSW_QUIESCING);
  CHECK(b.onTimeoutTick(DSW_BACKLIGHT_OFF_TIMEOUT_MS) == DSW_OK);
  CHECK(b.dsw.state == DSW_RECOVERY);
  CHECK(b.onRequestPowerChange(1, DSW_BACKLIGHT_OFF_TIMEOUT_MS + 1) == DSW_REJECTED);
  CHECK(b.onTimeoutTick(DSW_BACKLIGHT_OFF_TIMEOUT_MS + 2) == DSW_REJECTED);
  CHECK(b.touchSuspended());  // RECOVERY != DSW_ON, so dsw_touch_allowed()
                               // is false and touch stays suspended
}

// 4. Screen-off touch suppression hook: touch must read as suspended in
// every non-ON state reachable from a normal lock/wake cycle, and as NOT
// suspended only in ON. This is the exact predicate QcomTouch would read
// through native_display_touch_suspended().
static void testTouchSuppression() {
  BacklightPwmDswBridge b;
  b.init(0);
  b.setEnabled(true);
  CHECK(!b.touchSuspended());  // ON
  CHECK(b.onRequestPowerChange(0, 1) == DSW_OK);  // -> QUIESCING
  CHECK(b.touchSuspended());
  CHECK(b.onBacklightOffAck(2) == DSW_OK);  // -> OFF
  CHECK(b.touchSuspended());
  CHECK(b.onRequestPowerChange(1, 3) == DSW_OK);  // -> WAKING
  CHECK(b.touchSuspended());
  CHECK(b.onFrameComposited(4) == DSW_OK);
  CHECK(b.onBacklightOnAck(5) == DSW_OK);  // -> ON
  CHECK(!b.touchSuspended());
}

// 5. Pure PMIC-window accessor: matches the read-only spec table exactly,
// and touches nothing else (blro_hardware_access_allowed() stays 0; this
// function never had a way to read or write a register in the first place).
static void testPmicWindowInfo() {
  uint32_t sid = 0, base = 0, length = 0;
  CHECK(BacklightPwmDswBridge::pmicWindowInfo(BLRO_PWM, &sid, &base, &length));
  CHECK(sid == 1 && base == 0xbc00u && length == 0x100u);
  CHECK(BacklightPwmDswBridge::pmicWindowInfo(BLRO_MPP4, &sid, &base, &length));
  CHECK(sid == 0 && base == 0xa300u && length == 0x100u);
  CHECK(!BacklightPwmDswBridge::pmicWindowInfo(BLRO_PMIC_COUNT, &sid, &base, &length));
  CHECK(!BacklightPwmDswBridge::pmicWindowInfo(BLRO_PWM, nullptr, &base, &length));
  CHECK(blro_hardware_access_allowed() == 0);
}

int main() {
  testDefaultOffIsNoOp();
  testIllegalTransitionsRejected();
  testTimeoutFallback();
  testTouchSuppression();
  testPmicWindowInfo();
  if (gFailures) {
    std::fprintf(stderr, "FAIL: %d check(s) failed\n", gFailures);
    return 1;
  }
  std::puts("PASS backlight_pwm_dsw_bridge_host checks");
  return 0;
}
