// SPDX-License-Identifier: BSD-2-Clause-Patent
// y35a_ctl_inject_selectors_v1.h
//
// Standalone selector numbers + bounds/enum validation for the v120 live
// control-injection gap identified in AWS-ctl-live-hooks-silicon-spec-v1.md
// section (3) touch_tap/touch_swipe and section (4) hid_dispatch_key: the
// real HidShimUserClient::externalMethod (drivers/HidShim4903/
// HidShimEventService.cpp) implements only hidwire12::kSelectorOpen=0 and
// kSelectorClose=1 (HidEventWire12.h:29-30) -- no injection selector exists.
// This header adds the 3 next selector numbers (kSelectorInjectKey/Tap/
// Swipe = 2/3/4), a 4-value button enum for home/vol_up/vol_down/power, and
// pure bounds-checking functions for tap/swipe coordinates and durations.
// It is paired with v120-hidshim-ctl-inject-selectors-draft.patch, which
// wires these into HidShimUserClient::externalMethod,
// HidShimEventService::injectTap/injectSwipe (new, built from
// swipeTestTick's contact-stepping primitives -- RawContact on
// hidwire12::kSwipeSyntheticSlot, dispatchDigitizerEvent), and
// HidShimButtons::dispatchKey (existing, unchanged) via
// OSDynamicCast(HidShimButtons, _owner), exactly as the spec's section (4)
// describes.
//
// Default off: every call site the patch adds checks
// CtlInjectBootArgEnabled() (boot-arg "y35a_ctl_inject", parsed fresh per
// call, same PE_parse_boot_argn convention as kHidShimHomeTestArg /
// kHidShimSwipeTestArg in HidShimEventService.h) before doing anything else;
// absent, a parse failure, or value 0 all keep every one of the 3 selectors
// returning kIOReturnUnsupported. Zero MMIO: nothing in this header or its
// companion patch reads or writes a hardware register -- injectTap/Swipe
// reuse the existing software-only dispatchDigitizerEvent() path (the same
// one swipeTestTick already drives) and injectKey reuses the existing
// software-only HidShimButtons::dispatchKey() -> wire-queue serialization
// path (the same one homeTestTick already drives). No PMIC/SPMI/TLMM/GIC
// token appears anywhere below (grep-verified, see the v1 report).
//
// This header depends only on HidEventWire12.h and HidEventCore.h -- both
// already "pure header, shared by the kernel ... and the host suite"
// (their own banners) with zero IOKit/libkern includes -- so it stays
// standalone and compiles under a hosted toolchain with sanitizers as well
// as -mkernel, exactly like y35a_buttons_bridge_v2.h's own standalone-header
// convention in this same prep tree. extern "C" PE_parse_boot_argn below is
// declared, not defined, the same way y35a_phys_buttons_bootarg_v1.h
// declares it: a host/unit-test translation unit may supply its own
// definition of this exact signature to fake the kernel's boot-arg table.
//
// C++11, no exceptions, no RTTI, no dynamic allocation, no virtual
// functions -- compiles under arm64 kernel-style flags (-mkernel -fno-rtti
// -fno-exceptions) as well as ordinary userspace/sanitizer test builds. See
// AWS-hidshim-ctl-inject-v1-report.md for the verification run.

#ifndef UNIXNU_Y35A_CTL_INJECT_SELECTORS_V1_H_
#define UNIXNU_Y35A_CTL_INJECT_SELECTORS_V1_H_

#include <stdint.h>

#include "HidEventCore.h"
#include "HidEventWire12.h"

namespace y35a_ctl_inject_v1 {

// ---- Boot-arg gate (default off) ----
// Declared, not defined, here -- the real symbol lives in the XNU kernel
// (same forward-declare convention this project's other WIRED boot-arg
// call sites already use, e.g. y35a_phys_buttons_bootarg_v1.h /
// NativeSdcc.cpp's sdccGptRoEnabled()). A host/unit-test translation unit
// is free to supply its own definition of this exact signature to fake
// the kernel's boot-arg table.
extern "C" int PE_parse_boot_argn(const char *arg_string, void *arg_ptr,
                                   int max_len);

// Checked fresh on every externalMethod call that reaches one of the 3
// selectors below (no new persistent member state needed on
// HidShimEventService/HidShimButtons for this gate). Absent, a parse
// failure, or value 0 all keep the stack dark; only a nonzero parsed
// value opens it. The only unconditional side effect of calling this is
// the boot-arg read itself -- no MMIO/SPMI/TLMM touched, no IOLog, no
// other state changed.
inline bool CtlInjectBootArgEnabled() {
  int v = 0;
  return PE_parse_boot_argn("y35a_ctl_inject", &v, sizeof(v)) != 0 && v != 0;
}

// ---- externalMethod selector numbers ----
// hidwire12::kSelectorOpen=0 / kSelectorClose=1 (HidEventWire12.h:29-30)
// are the only selectors HidShimUserClient::externalMethod currently
// implements. The static_asserts below make a silent future collision
// (e.g. someone bumping kSelectorClose) a build break here instead of a
// kernel dispatch bug.
static constexpr uint32_t kSelectorInjectKey = 2;
static constexpr uint32_t kSelectorInjectTap = 3;
static constexpr uint32_t kSelectorInjectSwipe = 4;

static_assert(kSelectorInjectKey > hidwire12::kSelectorClose,
              "kSelectorInjectKey collides with an existing wire selector");
static_assert(kSelectorInjectTap > kSelectorInjectKey,
              "kSelectorInjectTap collides with kSelectorInjectKey");
static_assert(kSelectorInjectSwipe > kSelectorInjectTap,
              "kSelectorInjectSwipe collides with kSelectorInjectTap");

// ---- injectKey button enum ----
// Wire-format values for kSelectorInjectKey's first scalar input. NOT HID
// usage codes -- UsageForButton() below maps each one to the Consumer
// Control (page 0x0C) usage dispatchKey() actually serializes.
enum class InjectButton : uint32_t {
  kHome = 0,
  kVolUp = 1,
  kVolDown = 2,
  kPower = 3,
};

static constexpr uint32_t kInjectButtonCount = 4;

// Strict enum-range validation: externalMethod must reject any raw value
// outside [0, kInjectButtonCount) before it is ever cast to InjectButton.
inline bool ValidButton(uint32_t raw) { return raw < kInjectButtonCount; }

// hidwire12::kUsageHome (0x40, kHIDUsage_Csmr_Menu) is the only Consumer
// usage HidEventWire12.h declares today; kUsageVolUp/kUsageVolDown/
// kUsagePower are the 3 standard USB HID Consumer-page usages (0xE9 Volume
// Increment, 0xEA Volume Decrement, 0x30 Power) added by this patch's
// HidEventWire12.h hunk, right next to kUsageHome. dispatchKey() always
// serializes on hidwire12::kConsumerPage (HidShimEventService.cpp's
// dispatchKey body hardcodes it), so Power must be the Consumer-page code
// (0x30), not Generic-Desktop kHIDUsage_GD_SystemPowerDown (0x81).
// ValidButton() must be called first; this function has no fallback for
// an out-of-range InjectButton (unreachable once the caller validates).
inline uint32_t UsageForButton(InjectButton b) {
  switch (b) {
    case InjectButton::kHome: return hidwire12::kUsageHome;
    case InjectButton::kVolUp: return hidwire12::kUsageVolUp;
    case InjectButton::kVolDown: return hidwire12::kUsageVolDown;
    case InjectButton::kPower: return hidwire12::kUsagePower;
  }
  return 0;
}

// ---- injectTap / injectSwipe bounds ----
// Mirrors the real extent contract: HidShimEventService::setExtent()
// stores _extentW/_extentH, and swipeTestTick()'s own readiness check
// requires both to be nonzero before it ever builds a RawContact. A
// coordinate must be a real pixel inside that extent (v < extent), never
// equal to or beyond it, matching the half-open [0, extent) convention
// mapContact()/mapPoint() already use elsewhere in this driver family.
// kMaxExtent is a generic sanity/overflow ceiling (independent of any one
// panel's real resolution) so a corrupt or absurd extent cannot pass
// arithmetic downstream unnoticed. kMaxDurationMs is deliberately small
// (5 s, not the 60 s a naive "generous" bound might pick): injectTap/Swipe
// run synchronously on the calling externalMethod thread (IOSleep()
// between legs, never under _lock) specifically so this patch needs no
// new timer/state-machine plumbing, so an unbounded duration would be an
// unbounded kernel-thread block, not just an input-validation nicety.
static constexpr uint32_t kMinExtent = 1;
static constexpr uint32_t kMaxExtent = 1u << 16;  // 65536; generic ceiling
static constexpr uint32_t kMinDurationMs = 1;
static constexpr uint32_t kMaxDurationMs = 5000;  // 5 s hard ceiling, see above

inline bool ValidExtent(uint32_t extent) {
  return extent >= kMinExtent && extent <= kMaxExtent;
}

inline bool ValidCoord(uint32_t v, uint32_t extent) {
  return ValidExtent(extent) && v < extent;
}

inline bool ValidDurationMs(uint32_t ms) {
  return ms >= kMinDurationMs && ms <= kMaxDurationMs;
}

// kSelectorInjectTap: (x, y, durationMs) against the service's live
// (extentW, extentH).
inline bool ValidTap(uint32_t x, uint32_t y, uint32_t durationMs, uint32_t extentW,
                      uint32_t extentH) {
  return ValidCoord(x, extentW) && ValidCoord(y, extentH) && ValidDurationMs(durationMs);
}

// kSelectorInjectSwipe: (x0, y0, x1, y1, durationMs) against the service's
// live (extentW, extentH). Both endpoints are validated independently --
// a swipe is not required to stay within any smaller sub-region.
inline bool ValidSwipe(uint32_t x0, uint32_t y0, uint32_t x1, uint32_t y1, uint32_t durationMs,
                        uint32_t extentW, uint32_t extentH) {
  return ValidCoord(x0, extentW) && ValidCoord(y0, extentH) && ValidCoord(x1, extentW) &&
         ValidCoord(y1, extentH) && ValidDurationMs(durationMs);
}

}  // namespace y35a_ctl_inject_v1

#endif  // UNIXNU_Y35A_CTL_INJECT_SELECTORS_V1_H_
