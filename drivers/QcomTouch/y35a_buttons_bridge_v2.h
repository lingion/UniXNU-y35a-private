// SPDX-License-Identifier: BSD-2-Clause-Patent
// y35a_buttons_bridge_v2.h
//
// v2 of y35a_buttons_bridge_v1.h. The only change from v1 is the single
// core dependency: this file includes y35a_phys_buttons_core_v2.h
// (namespace y35a_phys_buttons_v2) instead of y35a_phys_buttons_core.h
// (namespace y35a_phys_buttons, v1). y35a_phys_buttons_core_v2.h carries
// Linux v6.12-derived static_asserts locking the power-on status
// register's base address (0x810, peripheral SID 0) and the GPIO input
// bit position (bit 0) that superseded v1's three wrong register
// assumptions; this bridge itself never reads a register, so none of
// that changes anything below except which core header's UsageCode enum
// the two static_asserts in this file check against. Everything else --
// the merge-by-count logic, the public API, the default-off/release-all
// safety nets -- is unchanged from v1.
//
// Standalone, default-off bridge that maps debounced edges produced by
// y35a_phys_buttons_core_v2.h (PhysButtonsPoller: Home/Vol+/Vol-/Power,
// namespace y35a_phys_buttons_v2) and by y35a_vkey_home_hit_v2.h
// (HomeHitTesterV2: touchscreen Home virtual key) onto the exact iOS 12
// (16G102) HID Consumer-page usages those two cores already use -- it adds
// no new usage values of its own.
//
// Usage values, cross-checked three ways before being written here:
//   1. y35a_phys_buttons_core_v2.h's UsageCode enum (kUsageHome/
//      kUsagePower/kUsageVolUp/kUsageVolDown), namespace
//      y35a_phys_buttons_v2 -- this header static_asserts equality
//      against it below, so the two can never silently drift apart.
//   2. HidShim4903/HidEventWire12.h:126-127 (this repo, read-only):
//      kConsumerPage = 0x0C, kUsageHome = 0x40 // kHIDUsage_Csmr_Menu.
//   3. Xcode MacOSX SDK IOKit.framework/Headers/hid/IOHIDUsageTables.h
//      (read-only, not shipped in this repo): kHIDPage_Consumer = 0x0C
//      (line 48), kHIDUsage_Csmr_Power = 0x30 (line 991),
//      kHIDUsage_Csmr_Menu = 0x40 (line 999), kHIDUsage_Csmr_
//      VolumeIncrement = 0xE9 (line 1114), kHIDUsage_Csmr_
//      VolumeDecrement = 0xEA (line 1115).
// All three agree exactly; see AWS-buttons-bridge-v1-report.md for the
// consolidated citation -- the usage values themselves do not change in
// v2, only which core header's enum they are checked against here.
//
// Per AWS-buttons-hidshim4903-full-api-audit.md section 1, only Home is
// end-to-end wired in production today (HidShimButtons::homeTestTick,
// boot-arg gated); Power/Vol+/Vol- are correct Consumer-page codes but have
// no production dispatcher yet. This bridge does not change that -- it only
// prepares the mapped, debounced edge stream a future poller/dispatcher
// would forward into HidShimButtons::dispatchKey. It holds no pointer to,
// and includes no header from, HidShimButtons/HidShimEventService: that
// wiring stays out of scope here, exactly as y35a_phys_buttons_core_v2.h's
// own banner already requires of itself.
//
// Why a bridge on top of the two cores, instead of using either one alone:
//   - y35a_phys_buttons_core_v2.h already debounces and edge-fires Home,
//     but its Home input is whatever single raw level a caller feeds into
//     readSynapticsHomeVkey -- it has no idea about touch coordinates.
//   - y35a_vkey_home_hit_v2.h classifies raw touch coordinates per finger
//     slot and edge-fires Home independently, with no knowledge that a
//     *different* raw-level path might also claim Home down at the same
//     time.
//   - A caller wiring up both at once (or wiring up multiple vkey finger
//     slots that each momentarily capture Home) must not let one source's
//     stray edge desync the logical "is Home down" state the automation
//     daemon/dispatcher relies on. This bridge is the single place that
//     merges every source into one count per usage and only fires a
//     press/release edge on a 0<->nonzero transition of that count -- see
//     UsageSlot::activeCount below.
//
// Safety nets (independent of either core's own debounce):
//   - Default-off: a freshly constructed ButtonsBridge is disabled; every
//     On*Edge()/InjectHome*() call is a no-op while disabled. Mirrors
//     PhysButtonsPoller's own default-off contract without sharing state.
//   - release-all on Disable()/OnSuspend(): synchronously fires a
//     down=false edge, once, for every usage this bridge currently
//     considers down (activeCount > 0), then zeroes every count. A button
//     stuck down in one of the two upstream cores, or an automation
//     injection whose matching release never arrived, cannot outlive a
//     Disable() call.
//   - Home virtual injection: InjectHomePress()/InjectHomeRelease() let an
//     automation daemon synthesize a Home tap through the exact same
//     counted path as real hardware/touch edges, so an injected press held
//     concurrently with a real one is still reported as a single logical
//     press, and a single real or injected release cannot prematurely end
//     it while the other source is still holding Home down.
//
// C++11, freestanding-friendly: only <cstdint>/<cstddef> plus the two prep
// headers above (themselves <cstdint>/<cstddef>-only or <stdint.h>-only).
// No exceptions, no RTTI, no virtual functions, no dynamic allocation, no
// libc calls, and none of the PMIC/GPIO register-name tokens the audit doc
// (section 2) forbids inside HidShimEventService.cpp appear anywhere in
// this file either -- this bridge only ever sees already-debounced
// usage/down/ts edges, never a raw register -- safe to compile under arm64
// kernel-style flags (-mkernel -fno-rtti) as well as ordinary
// userspace/test builds.

#ifndef UNIXNU_Y35A_BUTTONS_BRIDGE_V2_H_
#define UNIXNU_Y35A_BUTTONS_BRIDGE_V2_H_

#include <stddef.h>
#include <stdint.h>

#include "y35a_phys_buttons_core_v2.h"
#include "y35a_vkey_home_hit_v2.h"

namespace y35a_buttons_bridge {

// Exact iOS 12 (16G102) HID Consumer-page usages this bridge emits. Kept as
// its own enum (rather than reusing y35a_phys_buttons_v2::UsageCode
// directly) so this header's public API does not force every caller to
// also take a dependency on y35a_phys_buttons_v2's namespace for a usage
// constant; the static_asserts immediately below guarantee the two enums
// can never silently diverge.
enum UsageCode : uint32_t {
  kConsumerPage = 0x0C,
  kUsageHome = 0x40,     // kHIDUsage_Csmr_Menu
  kUsagePower = 0x30,    // kHIDUsage_Csmr_Power
  kUsageVolUp = 0xE9,    // kHIDUsage_Csmr_VolumeIncrement
  kUsageVolDown = 0xEA,  // kHIDUsage_Csmr_VolumeDecrement
};

static_assert(static_cast<uint32_t>(kUsageHome) ==
                  static_cast<uint32_t>(y35a_phys_buttons_v2::kUsageHome),
              "Home usage must match y35a_phys_buttons_core_v2.h exactly");
static_assert(static_cast<uint32_t>(kUsagePower) ==
                  static_cast<uint32_t>(y35a_phys_buttons_v2::kUsagePower),
              "Power usage must match y35a_phys_buttons_core_v2.h exactly");
static_assert(static_cast<uint32_t>(kUsageVolUp) ==
                  static_cast<uint32_t>(y35a_phys_buttons_v2::kUsageVolUp),
              "Vol+ usage must match y35a_phys_buttons_core_v2.h exactly");
static_assert(static_cast<uint32_t>(kUsageVolDown) ==
                  static_cast<uint32_t>(y35a_phys_buttons_v2::kUsageVolDown),
              "Vol- usage must match y35a_phys_buttons_core_v2.h exactly");

enum { kUsageSlotCount = 4 };

// Edge callback fired synchronously from On*Edge()/InjectHome*()/
// Disable()/OnSuspend() on every merged press/release transition. Same
// shape as y35a_phys_buttons_v2::EdgeCallback (usage/down/ts/ctx) by
// design, so one trampoline-free function can serve as the terminal sink
// for both a raw PhysButtonsPoller and this bridge.
typedef void (*EdgeCallback)(uint32_t usage, bool down, uint64_t ts, void *ctx);

namespace detail {

// One merge point per emitted usage. activeCount is incremented by every
// source that currently reports that usage "down" and decremented when
// that same source reports it "up"; the bridge only fires a down/up edge
// to the caller when the count crosses 0 in either direction, so any
// number of concurrently-pressing sources collapse to one logical button.
struct UsageSlot {
  uint32_t usage;
  uint32_t activeCount;
  bool latchedDown;

  UsageSlot() : usage(0), activeCount(0), latchedDown(false) {}
};

}  // namespace detail

// Not copyable/movable: see y35a_phys_buttons_v2::PhysButtonsPoller for the
// identical rationale (no reason to duplicate merge state, doing so risks
// firing the same edge twice from two copies).
class ButtonsBridge {
 public:
  ButtonsBridge() : enabled_(false), onEdge_(nullptr), edgeCtx_(nullptr) {
    slots_[kIdxHome].usage = kUsageHome;
    slots_[kIdxVolUp].usage = kUsageVolUp;
    slots_[kIdxVolDown].usage = kUsageVolDown;
    slots_[kIdxPower].usage = kUsagePower;
  }

  // onEdge may be null (edges are then merged and tracked internally but
  // never reported anywhere -- harmless, just not useful). ctx is passed
  // back verbatim on every call.
  void SetEdgeCallback(EdgeCallback onEdge, void *ctx) {
    onEdge_ = onEdge;
    edgeCtx_ = ctx;
  }

  bool enabled() const { return enabled_; }

  // Default-off: a freshly constructed bridge is disabled; every On*Edge/
  // InjectHome* call below is a no-op until this is called.
  void Enable() { enabled_ = true; }

  // Fires a down=false edge for every usage this bridge currently
  // considers down, zeroes every merge count, then disables. On*Edge()/
  // InjectHome*() no-op after this until Enable() is called again. Safe to
  // call when already disabled or when nothing is down.
  void Disable(uint64_t ts) {
    ReleaseAll(ts);
    enabled_ = false;
  }

  // Alias for Disable(), for suspend-path callers; semantics are identical.
  void OnSuspend(uint64_t ts) { Disable(ts); }

  bool IsDown(uint32_t usage) const {
    const detail::UsageSlot *s = Find(usage);
    return s != nullptr && s->latchedDown;
  }

  // Feed a y35a_phys_buttons_v2::PhysButtonsPoller edge (usage is already
  // one of y35a_phys_buttons_v2::UsageCode's four values, numerically
  // identical to this header's own UsageCode per the static_asserts
  // above). Intended to be wired as that poller's
  // PhysButtonsConfig::onEdge, with edgeCtx pointing at this ButtonsBridge
  // instance and a free function trampoline, e.g.:
  //   void Trampoline(uint32_t u, bool d, uint64_t t, void *ctx) {
  //     static_cast<ButtonsBridge *>(ctx)->OnPhysEdge(u, d, t);
  //   }
  void OnPhysEdge(uint32_t usage, bool down, uint64_t ts) {
    MergeEdge(usage, down, ts);
  }

  // Feed one y35a_vkey_v2::HomeHitTesterV2::classify() result for a given
  // finger slot. Only VKey::kHome maps to a Consumer usage today -- Menu/
  // Back are DT virtual keys with no production Consumer-page mapping per
  // AWS-buttons-hidshim4903-full-api-audit.md section 1, so they are
  // intentionally dropped here rather than invented. Call this once per
  // classify() call whose pressEdge or releaseEdge came back true; calls
  // for a classify() with neither edge set are harmless no-ops but
  // unnecessary.
  void OnVkeyEdge(y35a_vkey_v2::VKey key, bool down, uint64_t ts) {
    if (key != y35a_vkey_v2::VKey::kHome) return;
    MergeEdge(kUsageHome, down, ts);
  }

  // Home virtual injection for the automation daemon: synthesizes a Home
  // press/release through the same merge-by-count path as real edges, so
  // it nests correctly with a concurrently-held physical/touch Home press
  // (see UsageSlot banner above) and is force-released by Disable()/
  // OnSuspend() if the daemon's matching release call never arrives.
  // Paired calls are the caller's responsibility, exactly as for any other
  // edge source; unmatched InjectHomePress() calls will accumulate in
  // activeCount until released or until Disable() clears it.
  void InjectHomePress(uint64_t ts) { MergeEdge(kUsageHome, true, ts); }
  void InjectHomeRelease(uint64_t ts) { MergeEdge(kUsageHome, false, ts); }

 private:
  enum { kIdxHome = 0, kIdxVolUp = 1, kIdxVolDown = 2, kIdxPower = 3 };

  void MergeEdge(uint32_t usage, bool down, uint64_t ts) {
    if (!enabled_) return;
    detail::UsageSlot *s = Find(usage);
    if (s == nullptr) return;  // unknown usage: not one of ours, ignore.

    if (down) {
      ++s->activeCount;
    } else if (s->activeCount > 0) {
      --s->activeCount;
    }
    // else: spurious release with nothing active; clamp at 0, no-op.

    const bool nowDown = s->activeCount > 0;
    if (nowDown != s->latchedDown) {
      s->latchedDown = nowDown;
      FireEdge(s->usage, nowDown, ts);
    }
  }

  void FireEdge(uint32_t usage, bool down, uint64_t ts) {
    if (onEdge_ != nullptr) onEdge_(usage, down, ts, edgeCtx_);
  }

  void ReleaseAll(uint64_t ts) {
    for (size_t i = 0; i < static_cast<size_t>(kUsageSlotCount); ++i) {
      detail::UsageSlot &s = slots_[i];
      const bool wasDown = s.latchedDown;
      s.activeCount = 0;
      s.latchedDown = false;
      if (wasDown) FireEdge(s.usage, false, ts);
    }
  }

  detail::UsageSlot *Find(uint32_t usage) {
    for (size_t i = 0; i < static_cast<size_t>(kUsageSlotCount); ++i) {
      if (slots_[i].usage == usage) return &slots_[i];
    }
    return nullptr;
  }
  const detail::UsageSlot *Find(uint32_t usage) const {
    for (size_t i = 0; i < static_cast<size_t>(kUsageSlotCount); ++i) {
      if (slots_[i].usage == usage) return &slots_[i];
    }
    return nullptr;
  }

  ButtonsBridge(const ButtonsBridge &);
  ButtonsBridge &operator=(const ButtonsBridge &);

  bool enabled_;
  EdgeCallback onEdge_;
  void *edgeCtx_;
  detail::UsageSlot slots_[kUsageSlotCount];
};

}  // namespace y35a_buttons_bridge

#endif  // UNIXNU_Y35A_BUTTONS_BRIDGE_V2_H_
