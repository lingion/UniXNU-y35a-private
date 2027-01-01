// SPDX-License-Identifier: BSD-2-Clause-Patent
// y35a_vkey_home_hit_v2.h — coordinate-space fix for v1 (v1 untouched).
// See AWS-buttons-home-vkey-v2-coord-fix.md for the full measurements.
//
// ---------------------------------------------------------------------
// Why v1 was wrong (read-only re-derivation, no device touched):
//
//   v1 fed RAW pre-mapPoint ts-space finger.x/finger.y into rects taken
//   verbatim from dtb10.dts's `ts-virt-key` string (HOME cx=360,cy=1345).
//   That string is NOT raw ts-space (1266x2220); it is rmi::mapPoint's
//   OUTPUT space (LCD 720x1280), UNCLAMPED:
//
//   - X: the 5 vkey zones' outer edges sit at 52 and 668 on a 0..719 LCD
//     grid — margins 52 and 720-668=52, exactly symmetric, and HOME's
//     cx=360==720/2 exactly. On raw ts-space (0..1265) those same edges
//     would be 52 and 1266-668=598 — a button bar jammed into the left
//     half of the sensor, not a plausible physical layout.
//   - Y: HOME's cy=1345 is exactly rmi::mapPoint's own truncating formula,
//     UNCLAMPED, run on a raw ts y beyond ts.h: 2333*1280/2220 == 1345
//     (integer division, verified in the v2 test suite below). This is
//     not a coincidence — RmiCore.h::decodeF11 unpacks x/y as plain
//     12-bit fields (max 4095) with NO bounds check against TS_DIM, so a
//     vkey-zone raw y > ts.h (2220) is a legitimate wire value, not
//     something upstream rejects.
//
//   mapPoint's OWN clamp (`if (ly > lcd.h-1) ly = lcd.h-1;`,
//   RmiCore.h:606-609) is exactly why v1's cited bug symptom happens
//   (untouched HOME taps show up as a ghost contact pinned to LCD row
//   1279): the clamp fires before any rect could ever see y=1345. v1's
//   fix of calling classify() pre-clamp was the right idea, but its
//   rects were in the wrong unit system for that pre-clamp input — raw
//   finger.x/y (~633, ~2219-2340ish) would never land near kHomeRect's
//   (360, 1345) literal DT numbers.
//
//   THE FIX: classify() still takes RAW pre-mapPoint ts finger.x/finger.y
//   (same integration point as v1 — before DigitizerBoot.h::mapContact
//   would call mapPoint), but now reproduces mapPoint's multiply-divide
//   WITHOUT its clamp (scaleUnclamped below), and hit-tests THAT against
//   the DT rects, which are otherwise unchanged from v1.
// ---------------------------------------------------------------------

#ifndef Y35A_VKEY_HOME_HIT_V2_H
#define Y35A_VKEY_HOME_HIT_V2_H

#include <stdint.h>

namespace y35a_vkey_v2 {

// Matches rmi::MAX_FINGERS (RmiCore.h:105). Independent constant, zero
// include dependency on the driver tree, same as v1.
constexpr unsigned kMaxFingerSlots = 10;

struct Dim {
  unsigned w, h;
};

// Matches rmi::TS_DIM / rmi::LCD_DIM (RmiCore.h:596-597) exactly.
constexpr Dim kTsDim = {1266, 2220};
constexpr Dim kLcdDim = {720, 1280};

// Reproduces rmi::mapPoint (RmiCore.h:604-609)'s multiply-divide with NO
// clamp step — that omission is the entire v1 -> v2 fix. Truncating
// unsigned division, identical rounding to RmiCore.h:605-606.
inline void scaleUnclamped(unsigned tx, unsigned ty, unsigned &ux,
                           unsigned &uy) {
  ux = tx * kLcdDim.w / kTsDim.w;
  uy = ty * kLcdDim.h / kTsDim.h;
}

// A virtual-key rectangle, CENTER (cx, cy) + half-extents, in unclamped
// LCD-scaled space (the same space ts-virt-key's numbers already are).
struct Rect {
  unsigned cx, cy, halfW, halfH;
};

// DT-verified ts-virt-key rectangles (dtb10.dts:6879), UNCHANGED from v1 —
// these numbers were always correct; only the space compared against them
// was wrong:
//   MENU (139/0x8b): cx=117 cy=1345 w=130 h=100 -> halfW=65  halfH=50
//   HOME (172/0xac): cx=360 cy=1345 w=140 h=100 -> halfW=70  halfH=50
//   BACK (158/0x9e): cx=603 cy=1345 w=130 h=100 -> halfW=65  halfH=50
//
//   The vendor string also carries two code-251 zones the production
//   hit-tester did not model (dtb10.dts:6879, XINGCHI-P audit):
//   CAPKEY251_A: cx=228 cy=1345 w=90 h=100 -> halfW=45 halfH=50
//   CAPKEY251_B: cx=491 cy=1345 w=90 h=100 -> halfW=45 halfH=50
//   Linux input-event-codes.h names no KEY_* at 251, so their physical
//   meaning stays verified=0 (see y35a_capkeys_251_zones_v1.h). They are
//   captured only behind the default-off captureCapkeys251 gate and are
//   never mapped to a Consumer usage.
constexpr Rect kMenuRect = {117, 1345, 65, 50};
constexpr Rect kCapkey251ARect = {228, 1345, 45, 50};
constexpr Rect kHomeRect = {360, 1345, 70, 50};
constexpr Rect kCapkey251BRect = {491, 1345, 45, 50};
constexpr Rect kBackRect = {603, 1345, 65, 50};

constexpr bool pointInRect(unsigned x, unsigned y, const Rect &r) {
  return x >= r.cx - r.halfW && x <= r.cx + r.halfW && y >= r.cy - r.halfH &&
         y <= r.cy + r.halfH;
}

enum class VKey : uint8_t {
  kNone = 0,
  kHome = 1,
  kMenu = 2,
  kBack = 3,
  kCapkey251 = 4,  // vendor-declared zone, physical meaning verified=0
};

// Boot-arg gate, same convention as v1 (y35a_home_vkey / captureMenu /
// captureBack, all default OFF).
struct Config {
  bool enabled = false;
  bool captureMenu = false;
  bool captureBack = false;
  bool captureCapkeys251 = false;  // default OFF; consumes touch, maps nothing
};

// Per-finger-slot edge state, identical contract to v1's HomeHitTester.
class HomeHitTesterV2 {
 public:
  explicit HomeHitTesterV2(const Config &cfg) : cfg_(cfg) {
    for (unsigned i = 0; i < kMaxFingerSlots; ++i) {
      captured_[i] = false;
      key_[i] = VKey::kNone;
    }
  }

  // Allows the gate to react to a boot-arg flip without reconstructing
  // (and losing) in-flight per-slot capture state; classify() already
  // handles cfg_.enabled going false mid-press by releasing cleanly.
  void setConfig(const Config &cfg) { cfg_ = cfg; }

  // slot/on/outKey/pressEdge/releaseEdge: identical contract to v1.
  //   x, y : RAW pre-mapPoint ts-space finger coordinates (0..1265 x
  //          0..~4095 as decoded by RmiCore.h::decodeF11; NOT LCD-scaled,
  //          NOT clamped). Ignored when !on. This is the fix: v1 took the
  //          same raw input but compared it against rects in the wrong
  //          space; this class scales (unclamped) before comparing.
  bool classify(unsigned slot, bool on, unsigned x, unsigned y,
               VKey *outKey, bool *pressEdge, bool *releaseEdge) {
    bool pressEdgeLocal = false;
    bool releaseEdgeLocal = false;
    VKey outKeyLocal = VKey::kNone;
    bool consumed = false;

    unsigned ux = 0, uy = 0;
    if (on) scaleUnclamped(x, y, ux, uy);

    if (slot < kMaxFingerSlots) {
      if (!cfg_.enabled) {
        if (captured_[slot]) {
          releaseEdgeLocal = true;
          outKeyLocal = key_[slot];
          captured_[slot] = false;
          key_[slot] = VKey::kNone;
        }
      } else if (!on) {
        if (captured_[slot]) {
          releaseEdgeLocal = true;
          outKeyLocal = key_[slot];
          captured_[slot] = false;
          key_[slot] = VKey::kNone;
          consumed = true;  // final report of a captured finger: still ours.
        }
      } else if (captured_[slot]) {
        if (stillInRect(key_[slot], ux, uy)) {
          outKeyLocal = key_[slot];
          consumed = true;
        } else {
          releaseEdgeLocal = true;
          outKeyLocal = key_[slot];
          captured_[slot] = false;
          key_[slot] = VKey::kNone;
          // consumed stays false: this sample is a normal touch again.
        }
      } else {
        VKey hit = hitTest(ux, uy);
        if (hit != VKey::kNone) {
          captured_[slot] = true;
          key_[slot] = hit;
          pressEdgeLocal = true;
          outKeyLocal = hit;
          consumed = true;
        }
      }
    }

    if (outKey) *outKey = outKeyLocal;
    if (pressEdge) *pressEdge = pressEdgeLocal;
    if (releaseEdge) *releaseEdge = releaseEdgeLocal;
    return consumed;
  }

  void reset(unsigned slot) {
    if (slot < kMaxFingerSlots) {
      captured_[slot] = false;
      key_[slot] = VKey::kNone;
    }
  }

  bool isCaptured(unsigned slot) const {
    return slot < kMaxFingerSlots && captured_[slot];
  }

 private:
  VKey hitTest(unsigned x, unsigned y) const {
    if (pointInRect(x, y, kHomeRect)) return VKey::kHome;
    if (cfg_.captureMenu && pointInRect(x, y, kMenuRect)) return VKey::kMenu;
    if (cfg_.captureBack && pointInRect(x, y, kBackRect)) return VKey::kBack;
    if (cfg_.captureCapkeys251 &&
        (pointInRect(x, y, kCapkey251ARect) ||
         pointInRect(x, y, kCapkey251BRect)))
      return VKey::kCapkey251;
    return VKey::kNone;
  }

  bool stillInRect(VKey k, unsigned x, unsigned y) const {
    switch (k) {
      case VKey::kHome:
        return pointInRect(x, y, kHomeRect);
      case VKey::kMenu:
        return cfg_.captureMenu && pointInRect(x, y, kMenuRect);
      case VKey::kBack:
        return cfg_.captureBack && pointInRect(x, y, kBackRect);
      case VKey::kCapkey251:
        return cfg_.captureCapkeys251 &&
               (pointInRect(x, y, kCapkey251ARect) ||
                pointInRect(x, y, kCapkey251BRect));
      default:
        return false;
    }
  }

  Config cfg_;
  bool captured_[kMaxFingerSlots];
  VKey key_[kMaxFingerSlots];
};

}  // namespace y35a_vkey_v2

#endif  // Y35A_VKEY_HOME_HIT_V2_H
