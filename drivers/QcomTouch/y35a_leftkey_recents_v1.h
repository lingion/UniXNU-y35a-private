// SPDX-License-Identifier: BSD-2-Clause-Patent
// y35a_leftkey_recents_v1.h
//
// Maps the Y35A left capacitive key (MENU / keycode 139 / 0x8b, DT rect
// MENU cx=117 cy=1345 w=130 h=100 in y35a_vkey_home_hit_v2.h) to the iOS
// App Switcher by emitting one synthetic double-tap of the Consumer Home
// usage (0x0C page, 0x40 = kHIDUsage_Csmr_Menu):
//
//   down -> 60 ms -> up -> 200 ms -> down -> 60 ms -> up
//
// Default press-to-press interval is 60 + 200 = 260 ms, inside the empirical
// iOS 12.4.1 / 16G102 SpringBoard Home double-press window ([250 ms, 350 ms]);
// each press (60 ms) stays well below minimumLongPressTimeInterval (200 ms),
// and the full down-to-final-up span is 320 ms (<= 350 ms).
//
// Timestamps passed to onEdge()/tick()/abort() are MILLISECONDS. The kernel
// caller converts mach_absolute_time ticks with ticksToMs() before feeding
// this class and converts emitted timestamps back with msToTicks(); feeding
// raw ticks here makes every tap look like a long press and collapses the
// synthetic 60/80 ms steps into microseconds (see KIMITK-leftkey-recents-
// and-phys-vol-rca.md).
//
// Timing is tunable per boot (all values in milliseconds):
//   y35a_menu_switcher_down_ms       (default 60,   range 5..500)
//   y35a_menu_switcher_gap_ms        (default 200,  range 5..1000)
//   y35a_menu_switcher_longpress_ms  (default 1000, range 100..5000)
//   y35a_menu_switcher_refractory_ms (default 300,  range 0..5000)
//
// A trigger is the press edge of a touch captured as VKey::kMenu. A long
// press (held for at least kLongPressMs) is discarded without emitting.
// Menu releases never emit anything: the original release is swallowed so
// SpringBoard only ever sees the synthesized double tap. Physical Home,
// Back, Power and Vol+/- are never touched by this header; it only consumes
// the kMenu key it is fed.
//
// Debounce: after a sequence ends, further triggers are ignored until
// kRefractoryMs after the last emitted release, and a trigger is dropped
// while a sequence is still in flight (re-entry guard). There is no heap,
// no threads and no libc: the owner calls tick(now) from an IOTimerEventSource
// on its work loop; every public call is single-threaded by contract.
//
// Standalone, C++11, freestanding-friendly: <stdint.h> only, and the single
// VKey enum dependency on y35a_vkey_home_hit_v2.h (already in the build).

#ifndef Y35A_LEFTKEY_RECENTS_V1_H
#define Y35A_LEFTKEY_RECENTS_V1_H

#include <stdint.h>

#include "y35a_vkey_home_hit_v2.h"

namespace y35a_leftkey_recents {

// Boot-arg: y35a_menu_switcher=0 disables the mapping (default ON).
// Absent token or any nonzero value keeps it enabled.
constexpr char kBootArg[] = "y35a_menu_switcher";
constexpr char kDownMsArg[] = "y35a_menu_switcher_down_ms";
constexpr char kGapMsArg[] = "y35a_menu_switcher_gap_ms";
constexpr char kLongPressMsArg[] = "y35a_menu_switcher_longpress_ms";
constexpr char kRefractoryMsArg[] = "y35a_menu_switcher_refractory_ms";

struct Timing {
  uint32_t downMs;       // length of each Home down
  uint32_t gapMs;        // up -> next down gap
  uint32_t refractoryMs; // quiet time after the sequence ends
  uint32_t longPressMs;  // held at least this long: not a tap, no emit
};

constexpr Timing kDefaultTiming = {60, 200, 300, 1000};

// Mach absolute time ticks <-> milliseconds without libm/c. ticksPerSec is
// the timebase frequency (24 MHz = 24000000 on this ARM64 target), obtained
// on the device with clock_interval_to_absolutetime_interval(1, 1e9, &tps).
// Split multiply/divide keeps 64-bit intermediates far from overflow.
inline uint64_t ticksToMs(uint64_t ticks, uint32_t ticksPerSec) {
  if (ticksPerSec == 0) return 0;
  const uint64_t sec = ticks / ticksPerSec;
  const uint64_t rem = ticks % ticksPerSec;
  return sec * 1000ull + (rem * 1000ull) / ticksPerSec;
}

inline uint64_t msToTicks(uint64_t ms, uint32_t ticksPerSec) {
  if (ticksPerSec == 0) return 0;
  const uint64_t sec = ms / 1000ull;
  const uint64_t rem = ms % 1000ull;
  return sec * ticksPerSec + (rem * ticksPerSec) / 1000ull;
}

// Number of down-up pairs in one synthetic double tap.
enum { kSteps = 2 };

enum Phase : uint8_t {
  kIdle = 0,
  kWaitRelease = 1,  // menu finger held; waiting for its release
  kFiring = 2,       // synthetic Home sequence in progress
};

typedef void (*EmitCallback)(bool down, uint64_t ts, void *ctx);

class LeftKeyRecents {
 public:
  LeftKeyRecents() : cfg_(kDefaultTiming), onEmit_(nullptr), ctx_(nullptr) {
    reset();
  }

  void setConfig(const Timing &cfg) { cfg_ = cfg; }
  const Timing &config() const { return cfg_; }
  void setEnabled(bool enabled) {
    if (!enabled) abort(0);
    enabled_ = enabled;
  }
  // Boot-arg parser result (y35a_menu_switcher): 0 turns the mapping off,
  // anything else leaves it on. Mirrors setEnabled(value != 0) without the
  // release side effect of a live toggle.
  void setBootArg(uint32_t value) {
    if (value == 0) abort(0);
    enabled_ = value != 0;
  }
  bool enabled() const { return enabled_; }
  void setEmit(EmitCallback cb, void *ctx) {
    onEmit_ = cb;
    ctx_ = ctx;
  }

  bool busy() const { return phase_ == kFiring; }

  // Feed one edge from HomeHitTesterV2::classify(). Only VKey::kMenu is
  // looked at; Home/Back/None edges are ignored and never block or alter
  // the sequence. Returns true when the edge was consumed by this mapping
  // (it must not be forwarded anywhere else), false when the caller keeps
  // its normal handling.
  bool onEdge(y35a_vkey_v2::VKey key, bool down, uint64_t ts) {
    if (key != y35a_vkey_v2::VKey::kMenu) return false;
    if (!enabled_) return false;
    if (down) {
      if (phase_ == kIdle) {
        if (!hasLastRelease_ || ts < lastRelease_ ||
            ts - lastRelease_ >= uint64_t(cfg_.refractoryMs)) {
          phase_ = kWaitRelease;
          pressTs_ = ts;
        }
        // else: inside refractory, or already waiting/firing -> swallow.
      } else if (phase_ == kWaitRelease) {
        // Duplicate down for the same held finger: swallow.
      } else {
        // Re-entry while firing: restart only from a fresh press that is
        // itself held to the trigger point (see startSequence).
        pendingRestart_ = true;
        pendingPressTs_ = ts;
      }
      return true;
    }
    if (phase_ == kWaitRelease) {
      const uint64_t held = ts >= pressTs_ ? ts - pressTs_ : 0;
      lastRelease_ = ts;
      hasLastRelease_ = true;
      if (held >= uint64_t(cfg_.longPressMs)) {
        phase_ = kIdle;  // long press: no emission
      } else {
        startSequence(ts);
      }
    } else if (phase_ == kFiring && pendingRestart_) {
      // A menu press happened mid-sequence: keep it as the next trigger
      // only if it was released inside the long-press window.
      pendingRestart_ = false;
      const uint64_t held = ts >= pendingPressTs_ ? ts - pendingPressTs_ : 0;
      pendingNext_ = held < uint64_t(cfg_.longPressMs);
      pendingNextTs_ = ts;
    }
    // Firing without a pending press, or Idle: release is swallowed.
    return true;
  }

  // Drive the synthetic sequence. Call with the current time on every timer
  // tick and once right after an edge. Returns the ms until the next event,
  // or 0 when idle.
  uint32_t tick(uint64_t now) {
    if (!enabled_) {
      abort(now);
      return 0;
    }
    if (phase_ != kFiring) return 0;
    while (phase_ == kFiring && now >= nextAt_) {
      emit(down_, nextAt_);
      if (!down_) {
        ++step_;
        if (step_ >= kSteps) {
          finish(nextAt_);
          break;
        }
        down_ = true;
        nextAt_ += cfg_.gapMs;
      } else {
        down_ = false;
        nextAt_ += cfg_.downMs;
      }
    }
    return phase_ == kFiring ? remaining(now) : 0;
  }

  // Suspend / stop: release a held synthetic Home at `ts`, clear all state.
  void abort(uint64_t ts) {
    if (phase_ == kFiring && !down_) emit(false, ts);
    reset();
  }

 private:
  void reset() {
    phase_ = kIdle;
    step_ = 0;
    down_ = false;
    nextAt_ = 0;
    pressTs_ = 0;
    lastRelease_ = 0;
    hasLastRelease_ = false;
    pendingRestart_ = false;
    pendingPressTs_ = 0;
    pendingNext_ = false;
    pendingNextTs_ = 0;
  }

  void startSequence(uint64_t ts) {
    phase_ = kFiring;
    step_ = 0;
    down_ = true;
    nextAt_ = ts;
    pendingRestart_ = false;
    tick(ts);  // emits the first down immediately
  }

  void finish(uint64_t ts) {
    const bool again = pendingNext_;
    const uint64_t againTs = pendingNextTs_;
    reset();
    lastRelease_ = ts;  // refractory is measured from the final synthetic up
    hasLastRelease_ = true;
    if (again) startSequence(againTs > ts ? againTs : ts);
  }

  uint32_t remaining(uint64_t now) const {
    const uint64_t left = nextAt_ > now ? nextAt_ - now : 0;
    return left > 0xffffffffull ? 0xffffffffu : uint32_t(left);
  }

  void emit(bool d, uint64_t ts) {
    if (onEmit_ != nullptr) onEmit_(d, ts, ctx_);
  }

  Timing cfg_;
  EmitCallback onEmit_;
  void *ctx_;
  bool enabled_ = true;
  Phase phase_;
  uint8_t step_;
  bool down_;
  uint64_t nextAt_;
  uint64_t pressTs_;
  uint64_t lastRelease_;
  bool hasLastRelease_;
  bool pendingRestart_;
  uint64_t pendingPressTs_;
  bool pendingNext_;
  uint64_t pendingNextTs_;
};

}  // namespace y35a_leftkey_recents

#endif  // Y35A_LEFTKEY_RECENTS_V1_H
