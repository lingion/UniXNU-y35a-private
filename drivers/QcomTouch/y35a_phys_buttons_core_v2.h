// SPDX-License-Identifier: BSD-2-Clause-Patent
// y35a_phys_buttons_core_v2.h
//
// v2 of y35a_phys_buttons_core.h. Same standalone, default-off debounced
// physical/virtual button poller CORE for vivo Y35A (PD1502, MSM8916): pure
// header, no .cpp, no real MMIO, no IOKit, no linkage to
// HidShimButtons/HidShimEventService. The caller still samples real
// hardware (or test fixtures) via injected read callbacks; this core still
// performs zero MMIO itself. The poller/debounce/watchdog logic below is
// unchanged from v1 -- v2 only adds the `regs` namespace at the bottom,
// which did not exist in v1 at all.
//
// Why a v2 instead of editing y35a_phys_buttons_core.h in place: this
// project previously carried two wrong hardware-register assumptions for
// the Vol-/Power inputs this core's readPm8916Pon08 callback is meant to
// back (see AWS-buttons-v120-integration-patch-plan.md's usage/code map
// table: "PON 0x808 bit1/bit0", SID implicitly 1/SID_PM8916) and one wrong
// assumption for the Vol+ input readTlmmGpio107 is meant to back (GPIO_IN
// treated as BIT(1)). AWS-v612-pon-rt-sts-and-tlmm-bits.md re-derived all
// three directly from Linux v6.12 mainline and found all three wrong:
//   - PM8916 PON_RT_STS absolute address is 0x810 (0x800 + 0x10), not 0x808.
//   - The PON SPMI peripheral is at SID 0 (USID 0), not SID 1/SID_PM8916.
//   - TLMM GPIO_IN is bit 0 of the io_reg, not bit 1 (out_bit is 1).
// Those three corrected values, plus the two that were already right
// (KPDPWR_ON=BIT(0), RESIN_ON=BIT(1), both unchanged from v1's own prose),
// are locked below in `regs` with static_asserts that fail the build if
// anyone ever edits a value back to one of the three disproven ones. This
// core's own design (callback-injected reads, no MMIO here) does not
// change in v2; `regs` exists purely as the one compile-time-checked
// source of truth for whatever glue code (e.g. Y35aPhysButtonsGlue.cpp per
// AWS-buttons-v120-integration-patch-plan-v2.md) implements
// readTlmmGpio107/readPm8916Pon08 for real.
//
// Single-source dedup: per AWS-buttons-v120-integration-patch-plan-v2.md,
// the integration plan for this core now routes every edge this poller
// fires -- Home/Vol+/Vol-/Power alike -- through a single
// y35a_buttons_bridge::ButtonsBridge (y35a_buttons_bridge_v1.h) via
// ButtonsBridge::OnPhysEdge(), rather than letting this poller's onEdge
// reach HidShimButtons::dispatchKey directly. That keeps this poller the
// sole physical/PON/TLMM source while still collapsing it with the
// touch-driven Home source (y35a_vkey_home_hit_v2.h) behind one merged
// per-usage count, exactly as the bridge's own banner describes. This core
// has no bridge dependency itself -- it still only knows EdgeCallback -- the
// dedup is entirely the caller's wiring choice, unchanged by this file.
//
// Why this core exists as its own header instead of living in
// HidShimEventService.cpp: Test/hid_buttons_host.cpp::testServiceSourceContract
// asserts HidShimEventService.cpp contains NONE of "spmi"/"SPMI"/"kpdpwr"/
// "resin"/"TLMM"/"PON_". This header (and its v1 predecessor) is the only
// place those keywords (and the register semantics behind them) may
// legitimately appear; it must not be included from, or have its logic
// inlined into, HidShimEventService.cpp or that locked contract test
// starts failing. (AWS-buttons-hidshim4903-full-api-audit.md section 2.)
//
// Button -> usage -> hardware source, per AWS-buttons-w56-dt-home-vol-pwr-map.md
// and re-verified against Linux v6.12 mainline in
// AWS-v612-pon-rt-sts-and-tlmm-bits.md (see `regs` below for the exact
// addresses/bits):
//   Home   usage 0x40 (kHIDUsage_Csmr_Menu) -- NOT a TLMM GPIO. Reported by
//          the Synaptics rmi_i2c@20 touch controller as virtual key code 172
//          (KEY_HOMEPAGE) via qcom,gen-vkeys / ts-virt-key. There is no
//          register for this core to poll; the caller must supply the
//          current pressed level from its own Synaptics touch/vkey callback
//          via readSynapticsHomeVkey. It is still run through the same
//          debounce/stuck-high/sentinel machinery as the other three, for
//          uniformity and defense in depth.
//   Vol+   usage 0xE9 -- real TLMM GPIO key, gpio-chip phandle 72, pin 107,
//          ACTIVE_LOW (gpios=<72 107 1>), TLMM window base 0x01000000, IO
//          register at regs::kTlmmGpio107IoAddr, GPIO_IN = regs::kTlmmInBit
//          (bit 0, confirmed against v6.12, NOT bit 1). The caller's
//          readTlmmGpio107 callback owns the real MMIO decode and must
//          return the pin-107 level in bit0 of its result (0/1), or
//          kDeadReadSentinel on a bus fault. This core performs zero MMIO
//          itself.
//   Vol-   usage 0xEA -- PM8916 PON "resin" line, SID 0 (regs::kPm8916PonSid,
//          NOT SID 1), at regs::kPonRtStsAddr (0x810, NOT 0x808); bit
//          regs::kPonResinOnBit (bit 1) = resin.
//   Power  usage 0x30 -- PM8916 PON "kpdpwr" line, same register as Vol-
//          (regs::kPonRtStsAddr), bit regs::kPonKpdpwrOnBit (bit 0) =
//          kpdpwr.
//          Vol- and Power share one PON register, so this core calls
//          readPm8916Pon08 exactly once per poll() tick and extracts both
//          bits from that single sample -- important if the real register
//          backing it is clear-on-read.
//
// Debounce: classic N-consecutive-matching-raw-samples-to-commit. Default
// debounceSamples = 2. The *time* a debounce spans is entirely a function of
// how often the caller invokes poll(); callers wanting ~20-30ms of debounce
// (matching the w56 dt's debounce-interval=15ms for vol_up and
// qcom,pon-dbc-delay=15625 (~15.6ms) for the PON lines) should call poll()
// roughly every 10-15ms with the default debounceSamples=2.
//
// Safety nets, independent of the debounce above:
//   - 0xdeadbeef sentinel reject: any raw read callback may return
//     kDeadReadSentinel (0xdeadbeef) to mean "bus/read fault, no sample" in
//     place of a real value. This core then skips that tick for the
//     affected button(s) entirely -- it does not advance debounce state,
//     does not start/continue a stuck-high timer, and does not fire an
//     edge. A null callback pointer is treated the same way (always-fault),
//     so a caller that only wires up some buttons still gets safe behavior
//     for the rest.
//   - Stuck-high watchdog: if a button stays debounced-down for
//     stuckHighMaxTicks consecutive ts units (ticks measured in whatever
//     unit the caller's ts argument uses -- e.g. mach_absolute_time() ticks
//     or milliseconds; default is OFF (0) because this core does not know
//     the caller's ts units), it is forced to release (a synthetic
//     down=false edge fires) and locked out: further "pressed" raw samples
//     are ignored until debounceSamples consecutive "released" raw samples
//     are observed, so a line stuck asserted by a hardware fault cannot
//     immediately re-trip a press.
//   - release-all on suspend/disable: disable()/onSuspend() synchronously
//     fire a down=false edge for every button currently latched down, then
//     clear all internal state. poll() is a no-op while disabled.
//
// Default-off: a freshly constructed PhysButtonsPoller is disabled; poll()
// does nothing until enable() is called explicitly. This mirrors the
// existing y35a_hid_home_test boot-arg-gated style (HidShimEventService.h/
// .cpp) without sharing any code or symbols with it.
//
// C++11, freestanding-friendly: only <cstdint>/<cstddef>, no exceptions, no
// RTTI, no virtual functions, no dynamic allocation, no libc calls -- safe
// to compile under arm64 kernel-style flags (-mkernel -fno-rtti) as well as
// ordinary userspace/test builds.

#ifndef UNIXNU_Y35A_PHYS_BUTTONS_CORE_V2_H_
#define UNIXNU_Y35A_PHYS_BUTTONS_CORE_V2_H_

#include <stddef.h>
#include <stdint.h>

namespace y35a_phys_buttons_v2 {

// HID usage codes this core emits. Values per
// AWS-buttons-hidshim4903-full-api-audit.md / AWS-buttons-w56-dt-home-vol-pwr-map.md.
// Numerically identical to y35a_phys_buttons::UsageCode (v1); kept as a
// separate enum (rather than reusing v1's) so this header has no #include
// dependency on y35a_phys_buttons_core.h and the two can be compiled
// together without redefinition conflicts.
enum UsageCode : uint32_t {
  kUsageHome = 0x40,   // kHIDUsage_Csmr_Menu, Synaptics vkey code 172 (KEY_HOMEPAGE)
  kUsagePower = 0x30,  // PM8916 PON kpdpwr, code 116 (KEY_POWER)
  kUsageVolUp = 0xE9,  // TLMM GPIO 107 active-low, code 115 (KEY_VOLUMEUP)
  kUsageVolDown = 0xEA // PM8916 PON resin, code 114 (KEY_VOLUMEDOWN)
};

enum { kButtonCount = 4 };

// Caller-injected read callbacks must return this exact value to signal a
// bus/read fault in place of a real sample. A real sample is always a plain
// 0/1 level in bit0 (Home, Vol+) or the raw PON RT_STS byte (bits 0/1 used,
// Vol-/Power) and can never legitimately equal this sentinel.
const uint32_t kDeadReadSentinel = 0xdeadbeefu;

const uint32_t kDefaultDebounceSamples = 2;
// 0 == stuck-high watchdog disabled (default: this core does not know the
// caller's ts units, so it cannot pick a safe non-zero default).
const uint64_t kDefaultStuckHighMaxTicks = 0;

// Edge callback: fired synchronously from poll()/disable()/onSuspend() on
// every debounced press/release transition. usage is one of the UsageCode
// values above; down is true on press, false on release; ts is whatever the
// caller passed into the poll()/disable() call that produced this edge.
typedef void (*EdgeCallback)(uint32_t usage, bool down, uint64_t ts, void *ctx);

// Caller-injected raw sample read. Returns a 0/1 level in bit0 (for the
// single-bit Home/Vol+ callbacks) or the raw PON RT_STS byte (for
// readPm8916Pon08, bit0=kpdpwr/bit1=resin per `regs` below), or
// kDeadReadSentinel on fault. Must not block and must not itself touch
// anything other than the one register/level it is responsible for.
typedef uint32_t (*RawReadCallback)(void *ctx);

struct PhysButtonsConfig {
  // Bit0 = Synaptics vkey level for Home (code 172), 1 == pressed.
  RawReadCallback readSynapticsHomeVkey;
  // Bit0 = raw TLMM GPIO-in level for pin 107 (Vol+), per regs::kTlmmInBit;
  // this core applies the active-low inversion itself, the callback just
  // reports the raw line.
  RawReadCallback readTlmmGpio107;
  // Raw PM8916 PON RT_STS sample (regs::kPonRtStsAddr); bit0=kpdpwr (Power),
  // bit1=resin (Vol-). Called exactly once per poll() tick and reused for
  // both bits.
  RawReadCallback readPm8916Pon08;

  EdgeCallback onEdge;

  void *readCtx;
  void *edgeCtx;

  uint32_t debounceSamples;     // consecutive matching raw samples to commit
  uint64_t stuckHighMaxTicks;   // 0 disables the watchdog; see file banner

  PhysButtonsConfig()
      : readSynapticsHomeVkey(nullptr),
        readTlmmGpio107(nullptr),
        readPm8916Pon08(nullptr),
        onEdge(nullptr),
        readCtx(nullptr),
        edgeCtx(nullptr),
        debounceSamples(kDefaultDebounceSamples),
        stuckHighMaxTicks(kDefaultStuckHighMaxTicks) {}
};

namespace detail {

enum RawSample { kSampleReleased = 0, kSamplePressed = 1, kSampleFault = 2 };

inline RawSample BitSample(uint32_t raw, unsigned bit, bool activeLow) {
  const bool bitSet = ((raw >> bit) & 1u) != 0u;
  const bool pressed = activeLow ? !bitSet : bitSet;
  return pressed ? kSamplePressed : kSampleReleased;
}

struct ButtonState {
  uint32_t usage;
  bool debouncedDown;
  bool candidateDown;
  uint32_t matchCount;
  bool stuckLockedOut;
  bool haveDownSinceTs;
  uint64_t downSinceTs;

  ButtonState()
      : usage(0),
        debouncedDown(false),
        candidateDown(false),
        matchCount(0),
        stuckLockedOut(false),
        haveDownSinceTs(false),
        downSinceTs(0) {}
};

}  // namespace detail

// Not copyable/movable: holds caller-visible identity via its own address
// only incidentally; there is no reason to duplicate poller state, and
// doing so would risk firing the same edge twice from two copies.
class PhysButtonsPoller {
 public:
  PhysButtonsPoller() : enabled_(false) {
    buttons_[kIdxHome].usage = kUsageHome;
    buttons_[kIdxVolUp].usage = kUsageVolUp;
    buttons_[kIdxVolDown].usage = kUsageVolDown;
    buttons_[kIdxPower].usage = kUsagePower;
  }

  // Replaces the injected callbacks/tunables. Safe to call while
  // enabled, but doing so between poll() calls can change debounce timing
  // for in-flight candidates; callers normally configure() once before the
  // first enable().
  void Configure(const PhysButtonsConfig &cfg) { cfg_ = cfg; }

  const PhysButtonsConfig &config() const { return cfg_; }

  bool enabled() const { return enabled_; }

  // Default-off: poll() is a no-op until this is called.
  void Enable() { enabled_ = true; }

  // Emits a down=false edge for every currently-down button, clears all
  // debounce/watchdog/lockout state, then disables. poll() will no-op after
  // this until Enable() is called again. Safe to call when already
  // disabled or when nothing is down (no spurious edges in that case).
  void Disable(uint64_t ts) {
    ReleaseAll(ts);
    enabled_ = false;
  }

  // Alias for Disable(), for suspend-path callers; semantics are identical.
  void OnSuspend(uint64_t ts) { Disable(ts); }

  bool IsDown(uint32_t usage) const {
    const detail::ButtonState *b = Find(usage);
    return b != nullptr && b->debouncedDown;
  }

  // Samples all four inputs once and fires 0+ edge callbacks synchronously.
  // No-op when disabled. ts is forwarded verbatim to any edge fired from
  // this call and is also what the stuck-high watchdog measures against.
  void Poll(uint64_t ts) {
    if (!enabled_) return;

    const detail::RawSample home =
        SampleSingle(cfg_.readSynapticsHomeVkey, /*bit=*/0, /*activeLow=*/false);
    const detail::RawSample volUp =
        SampleSingle(cfg_.readTlmmGpio107, /*bit=*/0, /*activeLow=*/true);

    detail::RawSample volDown = detail::kSampleFault;
    detail::RawSample power = detail::kSampleFault;
    SamplePon(&volDown, &power);

    PollOne(&buttons_[kIdxHome], home, ts);
    PollOne(&buttons_[kIdxVolUp], volUp, ts);
    PollOne(&buttons_[kIdxVolDown], volDown, ts);
    PollOne(&buttons_[kIdxPower], power, ts);
  }

 private:
  enum { kIdxHome = 0, kIdxVolUp = 1, kIdxVolDown = 2, kIdxPower = 3 };

  detail::RawSample SampleSingle(RawReadCallback cb, unsigned bit,
                                  bool activeLow) const {
    if (cb == nullptr) return detail::kSampleFault;
    const uint32_t raw = cb(cfg_.readCtx);
    if (raw == kDeadReadSentinel) return detail::kSampleFault;
    return detail::BitSample(raw, bit, activeLow);
  }

  // Reads the shared PON register at most once per call and extracts both
  // bits from the single sample (see PhysButtonsConfig::readPm8916Pon08).
  void SamplePon(detail::RawSample *volDown, detail::RawSample *power) const {
    if (cfg_.readPm8916Pon08 == nullptr) {
      *volDown = detail::kSampleFault;
      *power = detail::kSampleFault;
      return;
    }
    const uint32_t raw = cfg_.readPm8916Pon08(cfg_.readCtx);
    if (raw == kDeadReadSentinel) {
      *volDown = detail::kSampleFault;
      *power = detail::kSampleFault;
      return;
    }
    *volDown = detail::BitSample(raw, /*bit=*/1, /*activeLow=*/false);  // resin
    *power = detail::BitSample(raw, /*bit=*/0, /*activeLow=*/false);    // kpdpwr
  }

  void FireEdge(uint32_t usage, bool down, uint64_t ts) {
    if (cfg_.onEdge != nullptr) cfg_.onEdge(usage, down, ts, cfg_.edgeCtx);
  }

  void PollOne(detail::ButtonState *b, detail::RawSample sample, uint64_t ts) {
    if (sample == detail::kSampleFault) {
      // Reject this tick for this button only: no debounce progress, no
      // watchdog progress, no edge. A real still-asserted line will be
      // caught by the watchdog on a later, valid sample.
      return;
    }

    const bool rawDown = (sample == detail::kSamplePressed);

    if (b->stuckLockedOut) {
      if (rawDown) {
        b->matchCount = 0;  // no progress towards recovery while re-asserted
        return;
      }
      b->matchCount++;
      if (b->matchCount >= cfg_.debounceSamples) {
        b->stuckLockedOut = false;
        b->matchCount = 0;
        b->candidateDown = false;
      }
      return;
    }

    if (rawDown != b->candidateDown) {
      b->candidateDown = rawDown;
      b->matchCount = 1;
    } else if (b->matchCount < cfg_.debounceSamples) {
      b->matchCount++;
    }

    if (b->matchCount >= cfg_.debounceSamples &&
        b->candidateDown != b->debouncedDown) {
      b->debouncedDown = b->candidateDown;
      if (b->debouncedDown) {
        b->downSinceTs = ts;
        b->haveDownSinceTs = true;
      } else {
        b->haveDownSinceTs = false;
      }
      FireEdge(b->usage, b->debouncedDown, ts);
    }

    if (b->debouncedDown && b->haveDownSinceTs && cfg_.stuckHighMaxTicks != 0 &&
        ts >= b->downSinceTs &&
        (ts - b->downSinceTs) >= cfg_.stuckHighMaxTicks) {
      b->debouncedDown = false;
      b->candidateDown = false;
      b->matchCount = 0;
      b->haveDownSinceTs = false;
      b->stuckLockedOut = true;
      FireEdge(b->usage, false, ts);
    }
  }

  void ReleaseAll(uint64_t ts) {
    for (size_t i = 0; i < static_cast<size_t>(kButtonCount); ++i) {
      detail::ButtonState &b = buttons_[i];
      const bool wasDown = b.debouncedDown;
      b.debouncedDown = false;
      b.candidateDown = false;
      b.matchCount = 0;
      b.stuckLockedOut = false;
      b.haveDownSinceTs = false;
      if (wasDown) FireEdge(b.usage, false, ts);
    }
  }

  const detail::ButtonState *Find(uint32_t usage) const {
    for (size_t i = 0; i < static_cast<size_t>(kButtonCount); ++i) {
      if (buttons_[i].usage == usage) return &buttons_[i];
    }
    return nullptr;
  }

  PhysButtonsPoller(const PhysButtonsPoller &);
  PhysButtonsPoller &operator=(const PhysButtonsPoller &);

  PhysButtonsConfig cfg_;
  detail::ButtonState buttons_[kButtonCount];
  bool enabled_;
};

// Reference-only hardware register layout for whatever glue code implements
// readTlmmGpio107/readPm8916Pon08 for real (e.g. Y35aPhysButtonsGlue.cpp).
// Nothing in PhysButtonsPoller above reads these addresses; they live here
// purely as one locked, compile-time-checked source of truth, re-derived
// from Linux v6.12 mainline in AWS-v612-pon-rt-sts-and-tlmm-bits.md, so a
// glue-code author cannot silently regress to either of the two wrong
// assumptions this project previously carried (PON_RT_STS at 0x808 instead
// of 0x810; SID 1/SID_PM8916 instead of SID 0) or the one wrong assumption
// for TLMM (GPIO_IN at bit 1 instead of bit 0).
namespace regs {

// --- PM8916 PON (power-on) SPMI peripheral: RT_STS (status) register. ---
// Source: pm8916.dtsi:44-46 (pon@800, SID 0) + pm8941-pwrkey.c:33-36
// (PON_RT_STS = 0x10 relative to baseaddr; PON_KPDPWR_N_SET = BIT(0);
// PON_RESIN_N_SET = BIT(1)). See AWS-v612-pon-rt-sts-and-tlmm-bits.md
// section 1.
static const unsigned kPm8916PonSid = 0u;         // SID 0; NOT SID_PM8916=1
static const uint32_t kPm8916PonBase = 0x800u;    // pm8916.dtsi pon@800
static const uint32_t kPonRtStsOffset = 0x10u;    // pm8941-pwrkey.c PON_RT_STS
static const uint32_t kPonRtStsAddr =
    kPm8916PonBase + kPonRtStsOffset;              // 0x810; NOT 0x808

static const unsigned kPonKpdpwrOnBit = 0u;  // PON_KPDPWR_N_SET, BIT(0), Power
static const unsigned kPonResinOnBit = 1u;   // PON_RESIN_N_SET, BIT(1), Vol-

// --- MSM8916 TLMM GPIO 107 (Vol+): IO (GPIO_IN/OUT) register. ---
// Source: pinctrl-msm8916.c:306-307,315-316 (.io_reg = 0x4 + 0x1000*id,
// .in_bit = 0, .out_bit = 1) + pinctrl-msm.c:627-635 (msm_gpio_get() reads
// BIT(in_bit)). See AWS-v612-pon-rt-sts-and-tlmm-bits.md section 3.
static const uint32_t kTlmmWindowBase = 0x01000000u;
static const unsigned kTlmmGpio107Pin = 107u;
static const uint32_t kTlmmRegStride = 0x1000u;
static const uint32_t kTlmmIoRegOffset = 0x4u;   // io_reg = ctl_reg + 0x4
static const uint32_t kTlmmGpio107IoAddr =
    kTlmmWindowBase + kTlmmGpio107Pin * kTlmmRegStride + kTlmmIoRegOffset;

static const unsigned kTlmmInBit = 0u;   // GPIO_IN; NOT bit 1
static const unsigned kTlmmOutBit = 1u;  // GPIO_OUT (not used by this core)

// --- Locks: fail the build if any value above is ever edited back to one
// of the three mistakes AWS-v612-pon-rt-sts-and-tlmm-bits.md disproved. ---
static_assert(kPm8916PonSid == 0u,
              "PM8916 PON SID must be 0 (v6.12 pm8916.dtsi pon@800)");
static_assert(kPm8916PonSid != 1u,
              "SID=1 (SID_PM8916) is the disproven assumption -- see "
              "AWS-v612-pon-rt-sts-and-tlmm-bits.md section 1");
static_assert(kPonRtStsAddr == 0x810u,
              "PON_RT_STS absolute address must be 0x810 (0x800+0x10), "
              "per pm8941-pwrkey.c v6.12");
static_assert(kPonRtStsAddr != 0x808u,
              "0x808 is the disproven PON_RT_STS offset -- see "
              "AWS-v612-pon-rt-sts-and-tlmm-bits.md section 1");
static_assert(kTlmmInBit == 0u,
              "TLMM GPIO_IN bit must be bit 0 (pinctrl-msm8916.c in_bit=0)");
static_assert(kTlmmInBit != 1u,
              "bit 1 is the disproven TLMM GPIO_IN bit position -- see "
              "AWS-v612-pon-rt-sts-and-tlmm-bits.md section 3");
static_assert(kTlmmGpio107IoAddr == 0x01000000u + 107u * 0x1000u + 0x4u,
              "GPIO107 IO register address arithmetic sanity check");

}  // namespace regs

}  // namespace y35a_phys_buttons_v2

#endif  // UNIXNU_Y35A_PHYS_BUTTONS_CORE_V2_H_
