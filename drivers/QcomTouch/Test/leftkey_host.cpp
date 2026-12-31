// SPDX-License-Identifier: BSD-2-Clause-Patent
// Host ASan/UBSan test for the left-key recents fix (y35a_leftkey_recents_v1.h),
// SpringBoard 16G102 double-Home timing contract (press-to-press 260 ms inside
// [250 ms, 350 ms], down 60 ms < 200 ms minLongPress), physical-key polling core
// (y35a_phys_buttons_core_v2.h + y35a_buttons_bridge_v2.h +
// y35a_vkey_home_hit_v2.h), and source contracts on NativeHidDigitizer.cpp and
// Y35aPhysicalKeys.cpp.
//
// Build (from repo root):
//   clang++ -std=c++17 -Wall -Wextra -Werror -fsanitize=address,undefined \
//     -fno-sanitize-recover=all drivers/QcomTouch/Test/leftkey_host.cpp \
//     -o /tmp/leftkey_host && /tmp/leftkey_host

#include <stdio.h>
#include <stdint.h>
#include <string.h>

#include <string>

#include "../y35a_leftkey_recents_v1.h"
#include "../y35a_vkey_home_hit_v2.h"
#include "../y35a_buttons_bridge_v2.h"

#ifndef DIGITIZER_SRC
#define DIGITIZER_SRC "drivers/QcomTouch/NativeHidDigitizer.cpp"
#endif
#ifndef PHYS_KEYS_SRC
#define PHYS_KEYS_SRC "drivers/HidShim4903/Y35aPhysicalKeys.cpp"
#endif

static unsigned g_checks = 0;
static unsigned g_fail = 0;

#define CHECK(cond)                                                          \
  do {                                                                       \
    ++g_checks;                                                              \
    if (!(cond)) {                                                           \
      ++g_fail;                                                              \
      printf("FAIL %s:%d: %s\n", __FILE__, __LINE__, #cond);                 \
    }                                                                        \
  } while (0)

using y35a_leftkey_recents::LeftKeyRecents;
using y35a_leftkey_recents::Timing;
using y35a_leftkey_recents::kDefaultTiming;
using y35a_leftkey_recents::ticksToMs;
using y35a_leftkey_recents::msToTicks;
using y35a_vkey_v2::HomeHitTesterV2;
using y35a_vkey_v2::VKey;
using y35a_vkey_v2::Config;
using y35a_vkey_v2::scaleUnclamped;

struct EmitLog {
  bool down[16];
  uint64_t ts[16];
  unsigned n;
};

static void RecordEmit(bool down, uint64_t ts, void *ctx) {
  EmitLog *log = static_cast<EmitLog *>(ctx);
  if (log->n < 16) {
    log->down[log->n] = down;
    log->ts[log->n] = ts;
  }
  ++log->n;
}

static std::string readFile(const char *path) {
  FILE *f = fopen(path, "rb");
  if (!f) return "";
  std::string out;
  char buf[4096];
  size_t n = 0;
  while ((n = fread(buf, 1, sizeof(buf), f)) != 0) out.append(buf, n);
  fclose(f);
  return out;
}

// ---- 1. Tick <-> ms conversion (the v135 unit-mismatch breakpoint) --------
static void testTickMsConversion() {
  const uint32_t tps = 24000000u;  // ARM64 24 MHz timebase
  CHECK(ticksToMs(0, tps) == 0);
  CHECK(ticksToMs(24000, tps) == 1);       // 1 ms
  CHECK(ticksToMs(1440000, tps) == 60);    // 60 ms Home down
  CHECK(ticksToMs(4800000, tps) == 200);   // 200 ms gap
  CHECK(ticksToMs(6240000, tps) == 260);   // 260 ms press-to-press
  CHECK(ticksToMs(24000000ull, tps) == 1000);
  CHECK(msToTicks(60, tps) == 1440000ull);
  CHECK(msToTicks(200, tps) == 4800000ull);
  CHECK(msToTicks(260, tps) == 6240000ull);
  CHECK(msToTicks(1000, tps) == 24000000ull);
  // Zero frequency must not divide by zero.
  CHECK(ticksToMs(12345, 0) == 0);
  CHECK(msToTicks(12345, 0) == 0);
  // A 100 ms human tap in ticks converts to 100 ms, not 2.4M ms.
  const uint64_t pressTicks = 5000000000ull;
  const uint64_t releaseTicks = pressTicks + msToTicks(100, tps);
  CHECK(ticksToMs(releaseTicks, tps) - ticksToMs(pressTicks, tps) == 100);
  // Old defect reproduced: raw tick delta (2,400,000) fed as ms looks held
  // for >= longPressMs(1000), silently discarding every human tap.
  CHECK((msToTicks(100, tps) >= kDefaultTiming.longPressMs) == true);
  CHECK((ticksToMs(msToTicks(100, tps), tps) >= kDefaultTiming.longPressMs) == false);
}

// ---- 2. SpringBoard 16G102 default double-Home timing window ---------------
static void testDefaultSpringBoardWindow() {
  // Empirical 16G102 SBHomeHardwareButton (0x1003bd23c) contract:
  //   minDoublePress=250 ms, maxDoublePress=350 ms, minLongPress=200 ms.
  CHECK(kDefaultTiming.downMs == 60u);
  CHECK(kDefaultTiming.gapMs == 200u);
  CHECK(kDefaultTiming.refractoryMs == 300u);
  CHECK(kDefaultTiming.longPressMs == 1000u);
  const uint32_t pressToPress = kDefaultTiming.downMs + kDefaultTiming.gapMs;
  const uint32_t totalSpan = 2u * kDefaultTiming.downMs + kDefaultTiming.gapMs;
  CHECK(kDefaultTiming.downMs < 200u);
  CHECK(pressToPress == 260u);
  CHECK(pressToPress >= 250u && pressToPress <= 350u);
  CHECK(totalSpan == 320u && totalSpan <= 350u);
}

// ---- 3. Double-tap sequence in the ms domain -------------------------------
static void testDoubleTapMs() {
  LeftKeyRecents lk;
  EmitLog log = {};
  lk.setEmit(&RecordEmit, &log);
  // Press at 1000 ms, release at 1100 ms (100 ms tap).
  CHECK(lk.onEdge(VKey::kMenu, true, 1000) == true);
  CHECK(log.n == 0);
  CHECK(lk.onEdge(VKey::kMenu, false, 1100) == true);
  // First down emitted immediately at release ts.
  CHECK(log.n == 1 && log.down[0] == true && log.ts[0] == 1100);
  CHECK(lk.busy());
  // 8 ms poll ticks advance nothing until 60 ms.
  CHECK(lk.tick(1108) == 52);
  CHECK(lk.tick(1152) == 8);
  CHECK(lk.tick(1159) == 1);
  CHECK(lk.tick(1160) == 200);  // first up at 1160, 200 ms gap
  CHECK(log.n == 2 && log.down[1] == false && log.ts[1] == 1160);
  CHECK(lk.tick(1352) == 8);
  CHECK(lk.tick(1359) == 1);
  CHECK(lk.tick(1360) == 60);   // second down at 1360 (+260 ms press-to-press)
  CHECK(log.n == 3 && log.down[2] == true && log.ts[2] == 1360);
  CHECK(lk.tick(1419) == 1);
  CHECK(lk.tick(1420) == 0);    // final up at 1420 (+320 ms total), idle
  CHECK(log.n == 4 && log.down[3] == false && log.ts[3] == 1420);
  CHECK(log.ts[2] - log.ts[0] == 260);
  CHECK(!lk.busy());
  // Non-menu keys never consume.
  CHECK(lk.onEdge(VKey::kHome, true, 5000) == false);
  CHECK(lk.onEdge(VKey::kBack, true, 5000) == false);

  // Runtime timing override (matching boot-arg tunable fields).
  Timing custom = {50, 240, 150, 800};
  lk.setConfig(custom);
  CHECK(lk.config().downMs == 50u && lk.config().gapMs == 240u);
  EmitLog clog = {};
  lk.setEmit(&RecordEmit, &clog);
  CHECK(lk.onEdge(VKey::kMenu, true, 2000) == true);
  CHECK(lk.onEdge(VKey::kMenu, false, 2050) == true);
  CHECK(lk.tick(3000) == 0);
  CHECK(clog.n == 4);
  CHECK(clog.ts[0] == 2050 && clog.ts[1] == 2100 &&
        clog.ts[2] == 2340 && clog.ts[3] == 2390);
}

// ---- 4. Long press discarded, refractory, re-entry -------------------------
static void testLongPressAndRefractory() {
  LeftKeyRecents lk;
  EmitLog log = {};
  lk.setEmit(&RecordEmit, &log);
  // Held exactly longPressMs: no emission.
  CHECK(lk.onEdge(VKey::kMenu, true, 100) == true);
  CHECK(lk.onEdge(VKey::kMenu, false, 1100) == true);
  CHECK(log.n == 0);
  CHECK(!lk.busy());
  // Held one ms less than longPressMs: emits.
  CHECK(lk.onEdge(VKey::kMenu, true, 2000) == true);
  CHECK(lk.onEdge(VKey::kMenu, false, 2999) == true);
  CHECK(log.n == 1);
  CHECK(lk.tick(4000) == 0);
  CHECK(log.n == 4);
  // Final up at 2999 + 60 + 200 + 60 = 3319.
  CHECK(log.ts[3] == 3319);
  // Refractory 300 ms from final release (3319): press at 3618 swallowed.
  CHECK(lk.onEdge(VKey::kMenu, true, 3618) == true);
  CHECK(lk.onEdge(VKey::kMenu, false, 3630) == true);
  CHECK(log.n == 4);
  // Press at 3619 (300 ms after) triggers.
  CHECK(lk.onEdge(VKey::kMenu, true, 3619) == true);
  CHECK(lk.onEdge(VKey::kMenu, false, 3630) == true);
  CHECK(log.n == 5);
  lk.tick(4500);
  CHECK(log.n == 8);
  // Disabled mapping: edges pass through unconsumed.
  lk.setBootArg(0);
  CHECK(lk.enabled() == false);
  CHECK(lk.onEdge(VKey::kMenu, true, 10000) == false);
  // Default constructor is enabled (absent boot-arg -> default ON).
  LeftKeyRecents def;
  CHECK(def.enabled() == true);
  def.setBootArg(1);
  CHECK(def.enabled() == true);
}

// ---- 5. Re-entry while firing ----------------------------------------------
static void testReentry() {
  LeftKeyRecents lk;
  EmitLog log = {};
  lk.setEmit(&RecordEmit, &log);
  lk.onEdge(VKey::kMenu, true, 0);
  lk.onEdge(VKey::kMenu, false, 50);   // down@50, up@110, down@310, up@370
  lk.onEdge(VKey::kMenu, true, 100);   // mid-sequence press
  lk.onEdge(VKey::kMenu, false, 150);  // short release -> queued restart
  lk.tick(1000);
  // First sequence ends at 370; finish() restarts from max(pending ts, end)
  // = 370 and breaks the outer tick loop after the restart's first down.
  CHECK(log.n == 5);
  CHECK(log.down[4] == true && log.ts[4] == 370);
  lk.tick(2000);
  CHECK(log.n == 8);                   // second full sequence
  CHECK(log.ts[7] == 690);             // 370+60+200+60
}

// ---- 6. HomeHitTesterV2 MENU rect in raw ts space --------------------------
static void testMenuRect() {
  unsigned ux = 0, uy = 0;
  scaleUnclamped(206, 2332, ux, uy);
  CHECK(ux >= 117 - 65 && ux <= 117 + 65);
  CHECK(uy >= 1345 - 50 && uy <= 1345 + 50);
  Config cfg;
  cfg.enabled = true;
  cfg.captureMenu = true;
  HomeHitTesterV2 hit(cfg);
  VKey key = VKey::kNone;
  bool press = false, release = false;
  bool consumed = hit.classify(0, true, 206, 2332, &key, &press, &release);
  CHECK(consumed && press && !release && key == VKey::kMenu);
  consumed = hit.classify(0, true, 210, 2335, &key, &press, &release);
  CHECK(consumed && !press && !release && key == VKey::kMenu);
  consumed = hit.classify(0, false, 0, 0, &key, &press, &release);
  CHECK(consumed && !press && release && key == VKey::kMenu);
  consumed = hit.classify(1, true, 10, 2332, &key, &press, &release);
  CHECK(!consumed && key == VKey::kNone && !press);
  Config cfgOff;
  cfgOff.enabled = true;
  cfgOff.captureMenu = false;
  HomeHitTesterV2 hitOff(cfgOff);
  consumed = hitOff.classify(0, true, 206, 2332, &key, &press, &release);
  CHECK(!consumed && key == VKey::kNone);
  scaleUnclamped(91, 2332, ux, uy);
  CHECK(ux == 51);
  scaleUnclamped(92, 2332, ux, uy);
  CHECK(ux == 52);
}

// ---- 7. Physical keys: Vol+ GPIO107 active-low, Vol- PON bit1 --------------
struct FakeRegs {
  uint32_t gpio;
  uint32_t pon;
};
static uint32_t ReadGpio(void *ctx) {
  return static_cast<FakeRegs *>(ctx)->gpio;
}
static uint32_t ReadPon(void *ctx) {
  return static_cast<FakeRegs *>(ctx)->pon;
}
struct EdgeLog {
  uint32_t usage[16];
  bool down[16];
  unsigned n;
};
static void RecordEdge(uint32_t usage, bool down, uint64_t ts, void *ctx) {
  (void)ts;
  EdgeLog *log = static_cast<EdgeLog *>(ctx);
  if (log->n < 16) {
    log->usage[log->n] = usage;
    log->down[log->n] = down;
  }
  ++log->n;
}
static void testPhysicalKeys() {
  using namespace y35a_phys_buttons_v2;
  FakeRegs regs = {1u, 0u};
  EdgeLog log = {};
  PhysButtonsConfig cfg;
  cfg.readSynapticsHomeVkey = nullptr;
  cfg.readTlmmGpio107 = &ReadGpio;
  cfg.readPm8916Pon08 = &ReadPon;
  cfg.onEdge = &RecordEdge;
  cfg.readCtx = &regs;
  cfg.edgeCtx = &log;
  PhysButtonsPoller poller;
  poller.Configure(cfg);
  poller.Poll(0);
  CHECK(log.n == 0);
  poller.Enable();
  for (uint64_t t = 0; t < 5; ++t) poller.Poll(t * 8);
  CHECK(log.n == 0);
  regs.gpio = 0u;
  poller.Poll(40);
  CHECK(log.n == 0);
  poller.Poll(48);
  CHECK(log.n == 1 && log.usage[0] == kUsageVolUp && log.down[0] == true);
  regs.gpio = 1u;
  poller.Poll(56);
  poller.Poll(64);
  CHECK(log.n == 2 && log.usage[1] == kUsageVolUp && log.down[1] == false);
  regs.pon = 0x2u;
  poller.Poll(72);
  poller.Poll(80);
  CHECK(log.n == 3 && log.usage[2] == kUsageVolDown && log.down[2] == true);
  regs.pon = 0x3u;
  poller.Poll(88);
  poller.Poll(96);
  CHECK(log.n == 4 && log.usage[3] == kUsagePower && log.down[3] == true);
  regs.pon = 0u;
  poller.Poll(104);
  poller.Poll(112);
  CHECK(log.n == 6);
  cfg.readPm8916Pon08 = nullptr;
  poller.Configure(cfg);
  poller.Poll(120);
  poller.Poll(128);
  CHECK(log.n == 6);
  cfg.readPm8916Pon08 = &ReadPon;
  cfg.readTlmmGpio107 = &ReadGpio;
  poller.Configure(cfg);
  regs.gpio = 0u;
  poller.Poll(136);
  poller.Poll(144);
  CHECK(log.n == 7);
  poller.Disable(152);
  CHECK(log.n == 8 && log.usage[7] == kUsageVolUp && log.down[7] == false);
}

// ---- 8. Bridge merge-by-count ----------------------------------------------
static void testBridgeMerge() {
  using namespace y35a_buttons_bridge;
  EdgeLog log = {};
  ButtonsBridge bridge;
  CHECK(!bridge.enabled());
  bridge.OnVkeyEdge(VKey::kHome, true, 0);
  CHECK(!bridge.IsDown(kUsageHome));
  bridge.SetEdgeCallback(&RecordEdge, &log);
  bridge.Enable();
  bridge.OnVkeyEdge(VKey::kMenu, true, 0);
  bridge.OnVkeyEdge(VKey::kBack, true, 0);
  CHECK(log.n == 0);
  bridge.OnVkeyEdge(VKey::kHome, true, 10);
  bridge.OnPhysEdge(kUsageHome, true, 11);
  CHECK(log.n == 1 && log.usage[0] == kUsageHome && log.down[0] == true);
  bridge.OnVkeyEdge(VKey::kHome, false, 12);
  CHECK(log.n == 1);
  bridge.OnPhysEdge(kUsageHome, false, 13);
  CHECK(log.n == 2 && log.down[1] == false);
}

// ---- 9. Kernel-side wiring and bounded diagnostic log contracts ------------
static void testSourceContracts() {
  const std::string dig = readFile(DIGITIZER_SRC);
  CHECK(!dig.empty());
  CHECK(dig.find("leftKeyRecents.onEdge(hitKey, true, leftNowMs(readDone))") !=
        std::string::npos);
  CHECK(dig.find("leftKeyRecents.onEdge(hitKey, false, leftNowMs(readDone))") !=
        std::string::npos);
  CHECK(dig.find("self->pumpLeftKey(mach_absolute_time());") != std::string::npos);
  CHECK(dig.find("self->leftTicks(ts)") != std::string::npos);
  CHECK(dig.find("self->leftReArmMs") != std::string::npos);
  CHECK(dig.find("Y35A-TOUCH: leftkey cfg ") != std::string::npos);
  CHECK(dig.find("Y35A-TOUCH: leftkey edge ") != std::string::npos);
  CHECK(dig.find("Y35A-TOUCH: leftkey emit home ") != std::string::npos);
  CHECK(dig.find("Y35A-TOUCH: leftkey emit dropped: no buttons peer ") !=
        std::string::npos);

  const std::string phys = readFile(PHYS_KEYS_SRC);
  CHECK(!phys.empty());
  CHECK(phys.find("peer->wireOpen()") != std::string::npos);
  CHECK(phys.find("if (edges < 32)") != std::string::npos);
  CHECK(phys.find("Y35A-HID: phys key usage=0x%x down=%d wire=%d rc=%d ts=%llu") !=
        std::string::npos);
}

int main() {
  testTickMsConversion();
  testDefaultSpringBoardWindow();
  testDoubleTapMs();
  testLongPressAndRefractory();
  testReentry();
  testMenuRect();
  testPhysicalKeys();
  testBridgeMerge();
  testSourceContracts();
  printf("leftkey_host: %u checks, %u failures\n", g_checks, g_fail);
  return g_fail == 0 ? 0 : 1;
}
