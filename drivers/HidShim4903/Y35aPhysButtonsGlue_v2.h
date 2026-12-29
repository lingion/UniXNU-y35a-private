// SPDX-License-Identifier: BSD-2-Clause-Patent
// Y35aPhysButtonsGlue_v2.h
//
// v2 of Y35aPhysButtonsGlue_v1.h. The only change from v1 is the single
// bridge dependency: this file includes y35a_buttons_bridge_v2.h
// (namespace y35a_buttons_bridge, now itself backed by
// y35a_phys_buttons_core_v2.h / namespace y35a_phys_buttons_v2) instead of
// y35a_buttons_bridge_v1.h (namespace y35a_buttons_bridge backed by v1's
// y35a_phys_buttons_core.h). y35a_buttons_bridge_v1.h and
// y35a_buttons_bridge_v2.h share the exact same namespace and public API
// (see y35a_buttons_bridge_v2.h's own banner: "the merge-by-count logic,
// the public API, the default-off/release-all safety nets -- is unchanged
// from v1"), so swapping this one #include is also the only change this
// file's .cpp needs: with the v2 bridge header swapped in here, this
// header and its .cpp already depended on y35a_phys_buttons_core_v2.h and
// y35a_vkey_home_hit_v2.h directly (see v1's own banner), so with this
// swap the entire v120 buttons stack this file wires together --
// y35a_phys_buttons_core_v2.h, y35a_buttons_bridge_v2.h,
// y35a_vkey_home_hit_v2.h, and this Glue_v2 file itself -- has zero
// remaining dependency on any v1 header. Everything else below --
// callback contracts, wiring, safety properties -- is unchanged from v1.
//
// Standalone glue module for vivo Y35A (PD1502, MSM8916) physical/virtual
// button handling. Implements the real injected-callback plumbing that
// y35a_phys_buttons_core_v2.h's own banner says belongs to "whatever glue
// code (e.g. Y35aPhysButtonsGlue.cpp per
// AWS-buttons-v120-integration-patch-plan-v2.md) implements
// readTlmmGpio107/readPm8916Pon08 for real", and wires that core, the
// touch/vkey Home path (y35a_vkey_home_hit_v2.h), and the single-source
// dedup bridge (y35a_buttons_bridge_v2.h) together into one owner object,
// per that integration plan's "Files to add" section. This file (plus its
// .cpp) is its own translation unit and is never meant to be #included by
// HidShimEventService.cpp -- unchanged from the plan's contract-test note.
//
// What this module reads, and ONLY what it reads -- four injected
// callbacks, none of which this module or its .cpp performs any real I/O
// behind itself (mmioRead32/spmiObserverRead8/touchSample/dispatchKey are
// all caller-supplied function pointers; this file owns no MMIO/SPMI/
// touch-driver/HID-dispatch code of its own):
//   - mmioRead32(addr, ctx): raw 32-bit MMIO read. Called at exactly
//     y35a_phys_buttons_v2::regs::kTlmmGpio107IoAddr (TLMM window base
//     0x01000000 + pin 107 * 0x1000 + IO offset 0x4) for Vol+. Bit
//     regs::kTlmmInBit (bit 0) is GPIO_IN; this file extracts it and lets
//     y35a_phys_buttons_v2::PhysButtonsPoller apply the active-low
//     inversion itself, per that core's own callback contract.
//   - spmiObserverRead8(sid, periph, reg, ctx): raw 8-bit SPMI peripheral
//     read. Called at SID regs::kPm8916PonSid (0), periph 0x08, reg 0x10 --
//     i.e. regs::kPonRtStsAddr (0x810) split into its periph/reg halves,
//     statically asserted in the .cpp so a future regs change cannot
//     silently desync this file's periph/reg constants from the locked
//     address. bit0 = kpdpwr (Power), bit1 = resin (Vol-); both read from
//     one sample, same as PhysButtonsPoller::SamplePon expects.
//   - touchSample(slot, &on, &x, &y, ctx): raw pre-mapPoint ts-space finger
//     sample for one finger slot (RAW x/y, NOT LCD-scaled, NOT clamped --
//     same input space y35a_vkey_v2::HomeHitTesterV2::classify() expects).
//     Returns false on read failure (fail-safe: this file skips that slot
//     for that tick rather than classifying stale/undefined x/y).
//   - dispatchKey(usage, down, ts, ctx): the one place a HID key event
//     ever leaves this module. Wired as y35a_buttons_bridge::ButtonsBridge
//     own SetEdgeCallback() target ONLY -- nothing in this file ever calls
//     it directly; every call to it happens from inside ButtonsBridge's
//     own FireEdge(), reached only via OnPhysEdge()/OnVkeyEdge()/
//     ReleaseAll(), exactly as the integration plan's single-source-dedup
//     section requires ("one ButtonsBridge instance ... serves both wiring
//     points").
//
// Wiring, per AWS-buttons-v120-integration-patch-plan-v2.md:
//   - Vol+/Vol-/Power: y35a_phys_buttons_v2::PhysButtonsPoller is
//     configured with this file's TlmmTrampoline/PonTrampoline as its
//     readTlmmGpio107/readPm8916Pon08 callbacks, and this file's
//     PhysEdgeTrampoline (-> ButtonsBridge::OnPhysEdge) as its onEdge --
//     never straight into dispatchKey. readSynapticsHomeVkey is left null
//     (always-fault, a safe no-op per that core's own contract): this
//     module's only Home source is the touch/vkey path below, so the
//     poller's independent Home debounce channel is deliberately left
//     unwired rather than wired to anything that could race it.
//   - Home: this file feeds raw touch samples into one
//     y35a_vkey_v2::HomeHitTesterV2 per finger slot and forwards any
//     pressEdge/releaseEdge straight into ButtonsBridge::OnVkeyEdge(),
//     per the plan's wiring-point-1 requirement.
//   - ButtonsBridge merges both paths by per-usage activeCount (see its
//     own banner) and is the only caller of the injected dispatchKey.
//
// Safety properties required of this module:
//   - Default-off runtime gate: a freshly constructed/Configure()'d
//     instance touches no callback until Enable() succeeds. Mirrors the
//     default-off contract already carried by PhysButtonsPoller,
//     ButtonsBridge, and HomeHitTesterV2's own Config::enabled -- this
//     file adds no new always-on path around any of the three.
//   - EE==0 deny-safe abort: Enable() takes an opaque non-zero execution-
//     environment/entitlement token (ee); this file does not define what
//     produces that token -- it is the caller's own authorization check,
//     passed in verbatim. ee == 0 is always treated as "no authorized
//     environment": Enable() refuses (returns false), runs a full
//     release-all/disable pass defensively, and leaves every callback
//     unreached. "Abort" here means this module aborts *that Enable()
//     request*, never a process abort()/trap -- calling the real libc
//     abort() from freestanding/kernel-style code on a bad gate check
//     would itself be an availability hazard, which is exactly the
//     failure mode "deny-safe" is written to avoid.
//   - 0xdeadbeef/read-error fail-safe: mmioRead32/spmiObserverRead8 must
//     return y35a_phys_buttons_v2::kDeadReadSentinel (0xdeadbeef) on a
//     bus/read fault; this file forwards that sentinel verbatim into
//     PhysButtonsPoller, which already skips the faulting tick for that
//     button only (no forced release, no forced press). touchSample
//     signals failure via its own bool return (its sampled value space has
//     no single reserved sentinel); this file skips classify() for that
//     slot on that tick in that case. No callback failure here is ever
//     treated as, or silently converted into, a press or a release.
//   - release-all on suspend: Disable()/OnSuspend() drains
//     PhysButtonsPoller's own release-all, force-releases every currently
//     -captured touch/vkey slot (via HomeHitTesterV2::classify()'s own
//     release branch, the only public API that reports what was
//     captured), then runs ButtonsBridge's own release-all/disable -- in
//     that order, so every release reaches dispatchKey (if anything was
//     actually down) before the bridge itself goes disabled.
//
// C++11, freestanding-friendly: only <cstdint>/<cstddef> plus the three
// prep headers above (themselves equally freestanding-friendly per their
// own banners). No exceptions, no RTTI, no virtual functions, no dynamic
// allocation, no libc calls beyond what those three headers already use
// (none) -- safe to compile under arm64 kernel-style flags (-mkernel,
// -fno-rtti, -fno-exceptions) as well as ordinary userspace/test builds;
// see AWS-buttons-glue-v2-report.md for the verification run.

#ifndef UNIXNU_Y35A_PHYS_BUTTONS_GLUE_V2_H_
#define UNIXNU_Y35A_PHYS_BUTTONS_GLUE_V2_H_

#include <stddef.h>
#include <stdint.h>

#include "y35a_buttons_bridge_v2.h"
#include "y35a_phys_buttons_core_v2.h"
#include "y35a_vkey_home_hit_v2.h"

namespace y35a_buttons_glue_v2 {

// --- Injected callback contracts. This file performs none of the real
// register/touch/dispatch work itself; these four function pointers are
// the entire interface to whatever does. ---

// Raw 32-bit MMIO read at `addr`. Must return
// y35a_phys_buttons_v2::kDeadReadSentinel (0xdeadbeef) on a bus/read
// fault; any other value is taken as a real register sample.
typedef uint32_t (*MmioRead32Fn)(uint32_t addr, void *ctx);

// Raw 8-bit SPMI peripheral-register read, SID `sid`, peripheral `periph`,
// register `reg`. Must return y35a_phys_buttons_v2::kDeadReadSentinel on a
// bus/read fault; otherwise the real byte value (0-255) in the low 8 bits.
typedef uint32_t (*SpmiObserverRead8Fn)(unsigned sid, uint8_t periph,
                                        uint8_t reg, void *ctx);

// Raw pre-mapPoint ts-space sample for one finger slot (same input space
// y35a_vkey_v2::HomeHitTesterV2::classify() expects: NOT LCD-scaled, NOT
// clamped). Returns false on read failure (*on/*x/*y are unused in that
// case); true with *on/*x/*y populated otherwise.
typedef bool (*TouchSampleFn)(unsigned slot, bool *on, unsigned *x,
                              unsigned *y, void *ctx);

// Same shape as y35a_phys_buttons_v2::EdgeCallback /
// y35a_buttons_bridge::EdgeCallback by design. The only call site for this
// callback anywhere in this module is inside ButtonsBridge's own
// FireEdge(); see the file banner.
typedef void (*DispatchKeyFn)(uint32_t usage, bool down, uint64_t ts,
                              void *ctx);

struct Y35aPhysButtonsGlueConfig {
  MmioRead32Fn mmioRead32;
  SpmiObserverRead8Fn spmiObserverRead8;
  TouchSampleFn touchSample;
  DispatchKeyFn dispatchKey;

  void *mmioCtx;
  void *spmiCtx;
  void *touchCtx;
  void *dispatchCtx;

  // Number of finger slots to poll/release, 1..kMaxFingerSlots. 0 means
  // "use y35a_vkey_v2::kMaxFingerSlots (10)"; any out-of-range value is
  // clamped the same way.
  unsigned maxTouchSlots;

  // Forwarded to HomeHitTesterV2::setConfig(); its own `enabled` field is
  // overridden by this module's Enable()/Disable() and need not be set
  // here. captureMenu/captureBack stay caller-controlled (both default
  // off, same as HomeHitTesterV2's own Config default).
  y35a_vkey_v2::Config vkeyConfig;

  // Forwarded to PhysButtonsConfig; 0 means "use that core's own default
  // (kDefaultDebounceSamples=2)". stuckHighMaxTicks 0 keeps that core's
  // own watchdog-disabled default.
  uint32_t debounceSamples;
  uint64_t stuckHighMaxTicks;

  Y35aPhysButtonsGlueConfig();
};

// Owns one PhysButtonsPoller, one ButtonsBridge, and one HomeHitTesterV2;
// the sole translation-unit-local implementation of
// readTlmmGpio107/readPm8916Pon08 those three headers require a caller to
// supply. Not copyable/movable, for the same reason PhysButtonsPoller and
// ButtonsBridge are not: there is no reason to duplicate merge/poll state,
// and doing so would risk firing (or dispatching) the same edge twice.
class Y35aPhysButtonsGlue {
 public:
  Y35aPhysButtonsGlue();

  // Replaces the injected callbacks/tunables and (re)wires the internal
  // poller/bridge/vkey tester to use them. Safe to call while enabled, but
  // doing so can change in-flight debounce/capture timing; callers
  // normally configure() once before the first Enable().
  void Configure(const Y35aPhysButtonsGlueConfig &cfg);

  // Default-off runtime gate + EE==0 deny-safe abort (see file banner).
  // ee == 0 always refuses: returns false, performs a defensive
  // release-all/disable pass, and leaves this instance disabled. A
  // nonzero ee enables the poller, the bridge, and the vkey tester
  // together and returns true.
  bool Enable(uint32_t ee);

  bool enabled() const { return enabled_; }

  // Release-all on suspend (see file banner), then disable. Safe to call
  // repeatedly, or when already disabled, or when nothing is down.
  void Disable(uint64_t ts);
  void OnSuspend(uint64_t ts) { Disable(ts); }

  // Samples Vol+/Vol-/Power via the injected mmioRead32/spmiObserverRead8
  // callbacks and feeds PhysButtonsPoller. No-op while disabled. Callers
  // wanting ~10-15ms debounce granularity should call this on that cadence
  // (see y35a_phys_buttons_core_v2.h's own banner).
  void PollPhys(uint64_t ts);

  // Samples every configured finger slot via the injected touchSample
  // callback and feeds HomeHitTesterV2. No-op while disabled or when no
  // touchSample callback is configured.
  void PollTouch(uint64_t ts);

  // Passthrough to the underlying ButtonsBridge: true if `usage` (one of
  // y35a_buttons_bridge::kUsageHome/kUsagePower/kUsageVolUp/kUsageVolDown)
  // is currently latched down from any merged source.
  bool IsDown(uint32_t usage) const { return bridge_.IsDown(usage); }

 private:
  unsigned ActiveTouchSlots() const;

  static uint32_t TlmmTrampoline(void *ctx);
  static uint32_t PonTrampoline(void *ctx);
  static void PhysEdgeTrampoline(uint32_t usage, bool down, uint64_t ts,
                                 void *ctx);
  static void DispatchTrampoline(uint32_t usage, bool down, uint64_t ts,
                                 void *ctx);

  uint32_t ReadTlmmRaw() const;
  uint32_t ReadPonRaw() const;

  Y35aPhysButtonsGlue(const Y35aPhysButtonsGlue &);
  Y35aPhysButtonsGlue &operator=(const Y35aPhysButtonsGlue &);

  Y35aPhysButtonsGlueConfig cfg_;
  y35a_phys_buttons_v2::PhysButtonsPoller poller_;
  y35a_buttons_bridge::ButtonsBridge bridge_;
  y35a_vkey_v2::HomeHitTesterV2 vkey_;
  bool enabled_;
};

}  // namespace y35a_buttons_glue_v2

#endif  // UNIXNU_Y35A_PHYS_BUTTONS_GLUE_V2_H_
