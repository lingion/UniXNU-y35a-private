// SPDX-License-Identifier: BSD-2-Clause-Patent
// Host ASan/UBSan contract test for the PD1502 capacitive-key zones and the
// Back/code-251 gap at eb64c5c. Draft only: exercises the draft headers in
// temp-repo (y35a_vkey_home_hit_v2.h captureCapkeys251, y35a_capkeys_251_zones_v1.h)
// plus the unchanged production bridge / leftkey / digitizer sources.
//
// Build (from temp-repo):
//   clang++ -std=c++17 -Wall -Wextra -Werror -fsanitize=address,undefined \
//     -fno-sanitize-recover=all -fno-omit-frame-pointer \
//     -I drivers/QcomTouch/Test drivers/QcomTouch/Test/capkeys_251_host.cpp \
//     -DDIGITIZER_SRC=\".../NativeHidDigitizer.cpp\" -o capkeys_251_host

#include <stdio.h>
#include <stdint.h>
#include <string.h>

#include <string>

#include "../y35a_vkey_home_hit_v2.h"
#include "../y35a_buttons_bridge_v2.h"
#include "../y35a_leftkey_recents_v1.h"
#include "../y35a_capkeys_251_zones_v1.h"

#ifndef DIGITIZER_SRC
#define DIGITIZER_SRC "drivers/QcomTouch/NativeHidDigitizer.cpp"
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

using y35a_vkey_v2::Config;
using y35a_vkey_v2::HomeHitTesterV2;
using y35a_vkey_v2::Rect;
using y35a_vkey_v2::VKey;
using y35a_vkey_v2::kBackRect;
using y35a_vkey_v2::kCapkey251ARect;
using y35a_vkey_v2::kCapkey251BRect;
using y35a_vkey_v2::kHomeRect;
using y35a_vkey_v2::kMenuRect;
using y35a_vkey_v2::scaleUnclamped;

namespace z = y35a_capkeys251;

// Vendor string, byte-for-byte from dtb10.dts:6879 (XINGCHI-P audit).
static const char kTsVirtKey[] =
    "0x01:139:117:1345:130:100:0x01:251:228:1345:90:100:0x01:172:360:1345:140:100:"
    "0x01:251:491:1345:90:100:0x01:158:603:1345:130:100";

struct VendorZone {
  uint32_t type, code, cx, cy, w, h;
};

static unsigned parseVendor(VendorZone *out, unsigned cap) {
  unsigned n = 0;
  const char *p = kTsVirtKey;
  while (*p && n < cap) {
    // One group: type:code:cx:cy:w:h (type is 0x01 = EV_KEY).
    unsigned v[6] = {0, 0, 0, 0, 0, 0};
    for (unsigned i = 0; i < 6; ++i) {
      const bool hex = (p[0] == '0' && (p[1] == 'x' || p[1] == 'X'));
      if (hex) p += 2;
      unsigned acc = 0;
      while ((*p >= '0' && *p <= '9') ||
             (hex && ((*p >= 'a' && *p <= 'f') || (*p >= 'A' && *p <= 'F')))) {
        const unsigned d = (*p >= 'a') ? unsigned(*p - 'a' + 10)
                          : (*p >= 'A') ? unsigned(*p - 'A' + 10)
                                        : unsigned(*p - '0');
        acc = acc * (hex ? 16u : 10u) + d;
        ++p;
      }
      v[i] = acc;
      if (*p == ':') ++p;
    }
    out[n].type = v[0];
    out[n].code = v[1];
    out[n].cx = v[2];
    out[n].cy = v[3];
    out[n].w = v[4];
    out[n].h = v[5];
    ++n;
  }
  return n;
}

// Raw ts -> unclamped LCD for the four corners of a rect plus one pixel out.
static void toRaw(unsigned lx, unsigned ly, unsigned *rx, unsigned *ry) {
  // Inverse of scaleUnclamped (truncating): smallest raw that maps to lx/ly.
  *rx = (lx * 1266u + 719u) / 720u;
  *ry = (ly * 2220u + 1279u) / 1280u;
}

static void testVendorStringOrderAndGeometry() {
  VendorZone vz[8];
  const unsigned n = parseVendor(vz, 8);
  CHECK(n == 5u);
  CHECK(n == z::kZoneCount);
  for (unsigned i = 0; i < z::kZoneCount && i < n; ++i) {
    const z::Zone &zn = z::kZones[i];
    CHECK(vz[i].type == 0x01u);  // EV_KEY
    CHECK(zn.linuxCode == vz[i].code);
    CHECK(zn.rect.cx == vz[i].cx);
    CHECK(zn.rect.cy == vz[i].cy);
    CHECK(zn.rect.halfW * 2u == vz[i].w);
    CHECK(zn.rect.halfH * 2u == vz[i].h);
    CHECK(zn.dtbConfirmed == 1u);
    CHECK(zn.verified == 0u);
  }
  // Order invariant: Menu, 251, Home, 251, Back.
  CHECK(z::kZones[0].linuxCode == 139u);
  CHECK(z::kZones[1].linuxCode == 251u);
  CHECK(z::kZones[2].linuxCode == 172u);
  CHECK(z::kZones[3].linuxCode == 251u);
  CHECK(z::kZones[4].linuxCode == 158u);
  CHECK(z::isUnknownMeaning(z::kZones[1]));
  CHECK(z::isUnknownMeaning(z::kZones[3]));
  CHECK(!z::isUnknownMeaning(z::kZones[0]));
  CHECK(!z::isUnknownMeaning(z::kZones[2]));
  CHECK(!z::isUnknownMeaning(z::kZones[4]));
}

// Boundary contract in unclamped LCD space: each zone's inclusive edges hit,
// one pixel outside does not, and no two zones overlap.
static void testBoundaries() {
  for (unsigned i = 0; i < z::kZoneCount; ++i) {
    const Rect r = z::kZones[i].rect;
    const unsigned xs[4] = {r.cx - r.halfW, r.cx + r.halfW, r.cx - r.halfW,
                            r.cx + r.halfW};
    const unsigned ys[4] = {r.cy - r.halfH, r.cy - r.halfH, r.cy + r.halfH,
                            r.cy + r.halfH};
    for (unsigned k = 0; k < 4; ++k) {
      CHECK(y35a_vkey_v2::pointInRect(xs[k], ys[k], r));
      CHECK(z::zoneAt(xs[k], ys[k]) == i);
    }
    CHECK(!y35a_vkey_v2::pointInRect(r.cx - r.halfW - 1u, r.cy, r));
    CHECK(!y35a_vkey_v2::pointInRect(r.cx + r.halfW + 1u, r.cy, r));
    CHECK(!y35a_vkey_v2::pointInRect(r.cx, r.cy - r.halfH - 1u, r));
    CHECK(!y35a_vkey_v2::pointInRect(r.cx, r.cy + r.halfH + 1u, r));
    // Centre and a point above the bar (touch body) are not key zones.
    CHECK(z::zoneAt(r.cx, r.cy) == i);
    CHECK(z::zoneAt(r.cx, 1200u) == z::kNoZone);
  }
  // No zone overlaps another (the five vendor zones are disjoint).
  for (unsigned i = 0; i < z::kZoneCount; ++i) {
    for (unsigned j = i + 1u; j < z::kZoneCount; ++j) {
      const Rect a = z::kZones[i].rect, b = z::kZones[j].rect;
      const bool xo = a.cx + a.halfW >= b.cx - b.halfW &&
                      b.cx + b.halfW >= a.cx - a.halfW;
      const bool yo = a.cy + a.halfH >= b.cy - b.halfH &&
                      b.cy + b.halfH >= a.cy - a.halfH;
      CHECK(!(xo && yo));
    }
  }
  // Raw ts-space round trip: the four corners survive scaleUnclamped.
  unsigned ux = 0, uy = 0;
  for (unsigned i = 0; i < z::kZoneCount; ++i) {
    const Rect r = z::kZones[i].rect;
    unsigned rx = 0, ry = 0;
    toRaw(r.cx - r.halfW, r.cy - r.halfH, &rx, &ry);
    scaleUnclamped(rx, ry, ux, uy);
    CHECK(z::zoneAt(ux, uy) == i);
    toRaw(r.cx + r.halfW, r.cy + r.halfH, &rx, &ry);
    scaleUnclamped(rx, ry, ux, uy);
    CHECK(z::zoneAt(ux, uy) == i);
    toRaw(r.cx - r.halfW - 1u, r.cy, &rx, &ry);
    scaleUnclamped(rx, ry, ux, uy);
    CHECK(z::zoneAt(ux, uy) != i);
  }
}

// Default-off gate and the existing Home/Recents feel must not change.
static void testDefaultGateNoRegression() {
  Config def;
  CHECK(def.enabled == false);
  CHECK(def.captureMenu == false);
  CHECK(def.captureBack == false);
  CHECK(def.captureCapkeys251 == false);

  Config on;
  on.enabled = true;
  HomeHitTesterV2 hit(on);
  VKey key = VKey::kNone;
  bool press = false, release = false, consumed = false;
  unsigned ux = 0, uy = 0;

  // Home still captures by default.
  consumed = hit.classify(0, true, 633, 2333, &key, &press, &release);
  CHECK(consumed && press && key == VKey::kHome);
  consumed = hit.classify(0, false, 0, 0, &key, &press, &release);
  CHECK(consumed && release && key == VKey::kHome);

  // Menu/Back/251 are not captured with the default Config.
  consumed = hit.classify(0, true, 206, 2333, &key, &press, &release);
  CHECK(!consumed && key == VKey::kNone);
  consumed = hit.classify(0, true, 1061, 2333, &key, &press, &release);
  CHECK(!consumed && key == VKey::kNone);
  consumed = hit.classify(0, true, 401, 2333, &key, &press, &release);
  CHECK(!consumed && key == VKey::kNone);
  consumed = hit.classify(0, true, 864, 2333, &key, &press, &release);
  CHECK(!consumed && key == VKey::kNone);

  // captureMenu alone: Menu captured, Back/251 untouched.
  Config menu = on;
  menu.captureMenu = true;
  HomeHitTesterV2 hitMenu(menu);
  consumed = hitMenu.classify(0, true, 206, 2333, &key, &press, &release);
  CHECK(consumed && press && key == VKey::kMenu);
  consumed = hitMenu.classify(1, true, 1061, 2333, &key, &press, &release);
  CHECK(!consumed && key == VKey::kNone);
  consumed = hitMenu.classify(2, true, 401, 2333, &key, &press, &release);
  CHECK(!consumed && key == VKey::kNone);

  // captureBack alone: Back captured (the bridge still drops it).
  Config back = on;
  back.captureBack = true;
  HomeHitTesterV2 hitBack(back);
  consumed = hitBack.classify(0, true, 1061, 2333, &key, &press, &release);
  CHECK(consumed && press && key == VKey::kBack);
  consumed = hitBack.classify(0, false, 0, 0, &key, &press, &release);
  CHECK(consumed && release && key == VKey::kBack);

  // captureCapkeys251 alone: the two 251 zones captured, no key meaning.
  Config ck = on;
  ck.captureCapkeys251 = true;
  HomeHitTesterV2 hitCk(ck);
  consumed = hitCk.classify(0, true, 401, 2333, &key, &press, &release);
  CHECK(consumed && press && key == VKey::kCapkey251);
  consumed = hitCk.classify(1, true, 864, 2333, &key, &press, &release);
  CHECK(consumed && press && key == VKey::kCapkey251);
  consumed = hitCk.classify(0, false, 0, 0, &key, &press, &release);
  CHECK(consumed && release && key == VKey::kCapkey251);
  // Dragging out of the zone releases and stops consuming.
  consumed = hitCk.classify(2, true, 401, 2333, &key, &press, &release);
  CHECK(consumed && press);
  consumed = hitCk.classify(2, true, 401, 1200, &key, &press, &release);
  CHECK(!consumed && release && key == VKey::kCapkey251);
  // Boundary in raw space: x=322 maps to 183 (A left edge) and hits.
  scaleUnclamped(322, 2333, ux, uy);
  CHECK(ux == 183u && uy == 1345u);
  consumed = hitCk.classify(3, true, 322, 2333, &key, &press, &release);
  CHECK(consumed && press && key == VKey::kCapkey251);
  scaleUnclamped(321, 2333, ux, uy);
  CHECK(ux == 182u);
  consumed = hitCk.classify(4, true, 321, 2333, &key, &press, &release);
  CHECK(!consumed && key == VKey::kNone);
}

static void testBridgeDropsBackAnd251() {
  using namespace y35a_buttons_bridge;
  static unsigned emitted = 0;
  static uint32_t lastUsage = 0;
  static bool lastDown = false;
  auto cb = [](uint32_t usage, bool down, uint64_t, void *ctx) {
    (void)ctx;
    ++emitted;
    lastUsage = usage;
    lastDown = down;
  };
  ButtonsBridge br;
  br.SetEdgeCallback(cb, nullptr);
  CHECK(!br.enabled());
  br.Enable();
  br.OnVkeyEdge(VKey::kBack, true, 1);
  br.OnVkeyEdge(VKey::kBack, false, 2);
  br.OnVkeyEdge(VKey::kCapkey251, true, 3);
  br.OnVkeyEdge(VKey::kCapkey251, false, 4);
  br.OnVkeyEdge(VKey::kMenu, true, 5);
  br.OnVkeyEdge(VKey::kMenu, false, 6);
  br.OnVkeyEdge(VKey::kNone, true, 7);
  CHECK(emitted == 0u);
  CHECK(!br.IsDown(kUsageHome));
  br.OnVkeyEdge(VKey::kHome, true, 8);
  CHECK(emitted == 1u && lastUsage == kUsageHome && lastDown == true);
  br.OnVkeyEdge(VKey::kHome, false, 9);
  CHECK(emitted == 2u && lastUsage == kUsageHome && lastDown == false);
  // Back and 251 never become a usage even while Home is held.
  br.OnVkeyEdge(VKey::kHome, true, 10);
  br.OnVkeyEdge(VKey::kBack, true, 11);
  br.OnVkeyEdge(VKey::kCapkey251, true, 12);
  CHECK(emitted == 3u);
  br.Disable(13);
  CHECK(emitted == 4u && lastDown == false);
}

static void testLeftKeyRecents260ms() {
  using y35a_leftkey_recents::LeftKeyRecents;
  using y35a_leftkey_recents::kDefaultTiming;
  CHECK(kDefaultTiming.downMs == 60u);
  CHECK(kDefaultTiming.gapMs == 200u);
  CHECK(kDefaultTiming.downMs + kDefaultTiming.gapMs == 260u);
  CHECK(2u * kDefaultTiming.downMs + kDefaultTiming.gapMs == 320u);

  LeftKeyRecents lk;
  static unsigned n = 0;
  static bool downs[8];
  static uint64_t tss[8];
  auto cb = [](bool down, uint64_t ts, void *) {
    if (n < 8) {
      downs[n] = down;
      tss[n] = ts;
    }
    ++n;
  };
  lk.setEmit(cb, nullptr);
  CHECK(lk.onEdge(VKey::kMenu, true, 1000));
  CHECK(lk.onEdge(VKey::kMenu, false, 1100));
  CHECK(n == 1u && downs[0] == true && tss[0] == 1100);
  CHECK(lk.tick(1160) == 200u);
  CHECK(n == 2u && downs[1] == false && tss[1] == 1160);
  CHECK(lk.tick(1360) == 60u);
  CHECK(n == 3u && downs[2] == true && tss[2] == 1360);
  CHECK(tss[2] - tss[0] == 260u);
  CHECK(lk.tick(1420) == 0u);
  CHECK(n == 4u && downs[3] == false && tss[3] == 1420);
  CHECK(!lk.busy());
  // Back / 251 / Home edges are never consumed by the left-key mapping.
  CHECK(!lk.onEdge(VKey::kBack, true, 5000));
  CHECK(!lk.onEdge(VKey::kCapkey251, true, 5000));
  CHECK(!lk.onEdge(VKey::kHome, true, 5000));
  // Disabled mapping passes Menu through.
  lk.setBootArg(0);
  CHECK(!lk.onEdge(VKey::kMenu, true, 6000));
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

static void testSourceContracts() {
  const std::string dig = readFile(DIGITIZER_SRC);
  CHECK(!dig.empty());
  CHECK(dig.find("y35a_capkeys251") != std::string::npos);
  CHECK(dig.find("homeHitCfg.captureCapkeys251") != std::string::npos);
  CHECK(dig.find("captureCapkeys251 = (capkeys251 != 0)") != std::string::npos);
  CHECK(dig.find("verified=0") != std::string::npos);
  // Existing Home/Menu/Back lines untouched by this draft.
  CHECK(dig.find("if (menuSwitcher != 0) homeHitCfg.captureMenu = true;") !=
        std::string::npos);
  CHECK(dig.find("homeHitCfg.captureBack = true") == std::string::npos);
}

int main() {
  testVendorStringOrderAndGeometry();
  testBoundaries();
  testDefaultGateNoRegression();
  testBridgeDropsBackAnd251();
  testLeftKeyRecents260ms();
  testSourceContracts();
  printf("capkeys_251_host: %u checks, %u failures\n", g_checks, g_fail);
  return g_fail == 0 ? 0 : 1;
}
