// SPDX-License-Identifier: BSD-2-Clause-Patent
// Y35aButtonsHwReadAdapter_v1.h
//
// Tiny standalone, strictly read-only hardware adapter bridging:
//   (a) the existing production SPMI PMIC-arbiter v2 OBSRVR read path
//       (drivers/QcomQupI2c/I2cCore.h's `spmi::` namespace: findApid /
//       readApidOwner / readByte -- the same APID-lookup, EE==0
//       ownership check, and bounded OBS_STATUS poll that
//       NativeQupI2c.cpp's y35a_spmi_probe already uses in production),
//       re-targeted at SID 0 / periph 0x08 / reg 0x10 (PM8916 PON_RT_STS,
//       absolute 0x810 -- re-derived from Linux v6.12 mainline in
//       AWS-v612-pon-rt-sts-and-tlmm-bits.md; NEVER SID_PM8916=1, which is
//       the LDO regulator SID and would silently read the wrong
//       peripheral), and
//   (b) one raw TLMM GPIO 107 MMIO word read (0x01000000 + 107*0x1000 +
//       0x4 = 0x0106b004; GPIO_IN = bit 0, also confirmed against v6.12
//       mainline, NOT bit 1),
// into the two injected-callback shapes Y35aPhysButtonsGlueConfig
// (Y35aPhysButtonsGlue_v2.h) requires a caller to supply: MmioRead32Fn
// and SpmiObserverRead8Fn.
//
// This header does NOT #include anything from unixnu-ci-package-worktree
// (kept dependency-free / standalone, same contract
// y35a_phys_buttons_core_v2.h holds itself to) -- it re-implements the
// same read-only algorithm spmi:: documents (APID lookup, EE==0
// ownership check, CMD-trigger + bounded OBS_STATUS poll, no WDATA path)
// rather than sharing code with it, so the two must be kept in sync by
// review, not by a shared header; AWS-buttons-hw-adapter-v1-report.md
// records that this review was done against the exact I2cCore.h
// constants/line ranges this file mirrors.
//
// Zero writes anywhere except the one CMD-trigger store the SPMI OBSRVR
// read mechanism itself requires: RealSpmiArbiter below has no write-data
// method at all, only ObsWriteCmd, which exists for the exact reason
// spmi::readByte's own banner documents -- "there is no WDATA path", so
// PON cannot be written through this interface. RealMmio (TLMM side) has
// no write method of any kind. Neither this header, nor anything that
// wires it in, touches HidShimEventService.cpp: the spmi/kpdpwr/resin/
// TLMM/PON_ keywords stay confined to this file and the production
// headers, per the locked contract test referenced in
// y35a_phys_buttons_core_v2.h's own banner.
//
// Deny-safe behavior, matching Y35aPhysButtonsGlue_v2.h's own callback
// contract: both read functions below return kDeadReadSentinel
// (0xdeadbeef, numerically identical to
// y35a_phys_buttons_v2::kDeadReadSentinel; duplicated rather than
// included so this header stays dependency-free) on ANY of: a
// sid/periph/reg or addr that does not match the one locked identity this
// file reads, APID not found, ownership EE != 0, OBS_STATUS
// DENIED/FAILURE/DROPPED, or poll timeout. No failure path here is ever
// silently converted into a 0 (released) or 1 (pressed) sample.
//
// C++11, freestanding-friendly: only <cstdint>/<cstddef>, no exceptions,
// no RTTI, no virtual functions, no dynamic allocation -- templated
// accessors only (same style as I2cCore.h's own spmi:: templates), so
// this compiles under arm64 kernel-style flags (-mkernel -fno-rtti
// -fno-exceptions) as well as ordinary userspace/test builds. See
// AWS-buttons-hw-adapter-v1-report.md for the verification run.

#ifndef UNIXNU_Y35A_BUTTONS_HW_READ_ADAPTER_V1_H_
#define UNIXNU_Y35A_BUTTONS_HW_READ_ADAPTER_V1_H_

#include <stddef.h>
#include <stdint.h>

namespace y35a_buttons_hw_adapter_v1 {

// Numerically identical to y35a_phys_buttons_v2::kDeadReadSentinel
// (y35a_phys_buttons_core_v2.h); duplicated here, not included, so this
// header stays dependency-free. Whoever wires ReadTlmmGpio107/
// ReadPonRtSts8 into a Y35aPhysButtonsGlueConfig includes both headers
// together, so a mismatch would be visible at that call site even
// without a cross-header static_assert.
constexpr uint32_t kDeadReadSentinel = 0xdeadbeefu;
static_assert(kDeadReadSentinel == 0xdeadbeefu,
              "must match y35a_phys_buttons_v2::kDeadReadSentinel");

// ---------------------------------------------------------------------
// Locked hardware identities. static_asserts pin every value against the
// two source-of-truth docs so a future edit back to a disproven value
// fails the build instead of silently reading the wrong register.
// ---------------------------------------------------------------------
namespace regs {

// PM8916 PON, SID 0 (USID 0) -- NEVER SID_PM8916 (1, the LDO regulator
// SID; reusing it here would silently read LDO L6/L16, not PON).
constexpr unsigned kPonSid = 0;
constexpr unsigned kSidPm8916LdoDoNotReuse = 1;  // named so a reviewer
                                                  // sees why 1 is wrong
constexpr uint8_t kPonPeriph = 0x08;
// In-peripheral offset of PON_RT_STS. Absolute = PON base 0x800 + 0x10 =
// 0x810 (re-derived from pm8941-pwrkey.c in Linux v6.12 mainline;
// AWS-v612-pon-rt-sts-and-tlmm-bits.md). NOT +0x08 (0x808) -- this
// project's earlier, disproven assumption.
constexpr uint8_t kPonRtStsReg = 0x10;
constexpr uint32_t kPonBaseAddrForDocOnly = 0x800u;
constexpr uint32_t kPonRtStsAbsAddrForDocOnly =
    kPonBaseAddrForDocOnly + kPonRtStsReg;

// Expected APID owner EE. DT qcom,pmic-arb-ee = <0>; a PON sample is only
// trusted when the APID's own ownership word also reports EE 0.
constexpr unsigned kExpectedOwnerEe = 0;

constexpr unsigned kTlmmGpio107Pin = 107;
constexpr uint32_t kTlmmBase = 0x01000000u;
constexpr uint32_t kTlmmPinStride = 0x1000u;
constexpr uint32_t kTlmmIoOffset = 0x4u;
constexpr uint32_t kTlmmGpio107IoAddr =
    kTlmmBase + kTlmmGpio107Pin * kTlmmPinStride + kTlmmIoOffset;
// GPIO_IN bit, confirmed bit 0 against Linux v6.12
// drivers/pinctrl/qcom/pinctrl-msm8916.c (.in_bit = 0); NOT bit 1
// (.out_bit = 1, this project's earlier disproven assumption). Not used
// for bit-extraction by this file (the glue layer above does that per
// its own banner) -- kept here only so the locked identity is complete
// and reviewable in one place.
constexpr unsigned kTlmmInBit = 0;

static_assert(kPonSid == 0 && kPonSid != kSidPm8916LdoDoNotReuse,
              "PON SID must stay 0; SID_PM8916=1 is the LDO SID");
static_assert(kPonPeriph == 0x08, "PON periph locked at 0x08 per DT");
static_assert(kPonRtStsReg == 0x10,
              "PON_RT_STS in-periph offset locked at 0x10 (abs 0x810)");
static_assert(kPonRtStsAbsAddrForDocOnly == 0x810u,
              "PON_RT_STS absolute address must be 0x810, not 0x808");
static_assert(kTlmmGpio107IoAddr == 0x0106b004u,
              "TLMM pin107 io addr must stay 0x01000000+107*0x1000+0x4");
static_assert(kTlmmInBit == 0,
              "TLMM GPIO_IN confirmed bit0 (v6.12 .in_bit=0), not bit1");
static_assert(kExpectedOwnerEe == 0, "PON APID must be owned by EE 0 per DT");

}  // namespace regs

// ---------------------------------------------------------------------
// SPMI PMIC-arbiter v2 constants, mirroring I2cCore.h's spmi:: namespace
// (same names/values, re-derived here so this header has no #include on
// that file). Only the two windows + the one trigger this adapter
// actually needs are reproduced; LDO-specific constants (periph
// 0x45/0x4f etc.) are deliberately not carried over.
// ---------------------------------------------------------------------
namespace arb {
constexpr uint32_t kCoreBase = 0x0200f000u, kCoreSize = 0x1000u;
constexpr uint32_t kCnfgBase = 0x0200a000u, kCnfgSize = 0x1000u;
constexpr uint32_t kObsrvrBase = 0x02c00000u;
constexpr uint32_t kApidMapBase = 0x800u, kApidMapStride = 4u;
constexpr unsigned kPpidShift = 8, kPpidMask = 0xfffu;
constexpr unsigned kMaxPeriphs = 512u;
constexpr uint32_t kObsEeStride = 0x1000u, kObsApidStride = 0x8000u;
constexpr uint32_t kObsCmd = 0x00u, kObsStatus = 0x08u, kObsRdata0 = 0x18u;
constexpr uint32_t kStDone = 1u << 0, kStFailure = 1u << 1,
                   kStDenied = 1u << 2, kStDropped = 1u << 3;
constexpr uint32_t kOpExtReadl = 1u;
constexpr unsigned kTimeoutPolls = 1000u;
constexpr uint32_t kOwnerBase = 0x700u;

constexpr uint32_t Ppid(unsigned sid, unsigned periph) {
  return (sid << 8) | (periph & 0xffu);
}
constexpr uint32_t ObsOffset(unsigned apid, unsigned ee) {
  return kObsEeStride * ee + kObsApidStride * apid;
}
constexpr uint32_t ReadCmd(unsigned reg) {
  return (kOpExtReadl << 27) | ((reg & 0xffu) << 4);
}
constexpr uint32_t OwnerOffset(unsigned apid) { return kOwnerBase + 4u * apid; }
constexpr bool OwnerInWindow(unsigned apid) {
  return apid < kMaxPeriphs && OwnerOffset(apid) + 4u <= kCnfgSize;
}

enum Status {
  kOk = 0, kNotFound = 1, kDenied = 2, kFailure = 3,
  kDropped = 4, kTimeout = 5, kOwnerMismatch = 6, kBadArg = 7
};

}  // namespace arb

// ---------------------------------------------------------------------
// Real, zero-abstraction MMIO accessors. Each struct below is the entire
// set of registers this adapter may ever touch; neither has a write
// method for anything but the one CMD trigger the SPMI OBSRVR read
// mechanism itself requires.
// ---------------------------------------------------------------------

// One raw volatile 32-bit load at an absolute address. No write method
// exists on this struct.
struct RealMmio {
  static uint32_t Read32(uint32_t addr) {
    return *reinterpret_cast<const volatile uint32_t *>(
        static_cast<uintptr_t>(addr));
  }
};

// Real SPMI arbiter accessor: three read-only windows (core/cnfg/obsrvr)
// plus the one CMD-trigger store the OBSRVR read mechanism requires (same
// "no WDATA path" property spmi::readByte's own banner documents). No
// other write path exists on this struct.
struct RealSpmiArbiter {
  static uint32_t CoreRead32(uint32_t off) {
    return RealMmio::Read32(arb::kCoreBase + off);
  }
  static uint32_t CnfgRead32(uint32_t off) {
    return RealMmio::Read32(arb::kCnfgBase + off);
  }
  static uint32_t ObsRead32(uint32_t off) {
    return RealMmio::Read32(arb::kObsrvrBase + off);
  }
  static void ObsWriteCmd(uint32_t off, uint32_t val) {
    *reinterpret_cast<volatile uint32_t *>(
        static_cast<uintptr_t>(arb::kObsrvrBase + off)) = val;
  }
  static void PollDelay() { /* no-op: bounded by kTimeoutPolls, not time */ }
};

// ---------------------------------------------------------------------
// Templated read-only algorithm (mirrors spmi::findApid / readApidOwner /
// readByte from I2cCore.h). `Arb` need only expose CoreRead32/CnfgRead32/
// ObsRead32/ObsWriteCmd/PollDelay as static methods (RealSpmiArbiter
// above, or a test fake) -- no virtual dispatch, no RTTI.
// ---------------------------------------------------------------------
template <class Arb>
int FindApid(uint32_t wantPpid) {
  for (unsigned a = 0; a < arb::kMaxPeriphs; ++a) {
    const uint32_t off = arb::kApidMapBase + arb::kApidMapStride * a;
    if (off + 4u > arb::kCoreSize) break;  // never read past the mapped page
    const uint32_t v = Arb::CoreRead32(off);
    if (!v) continue;  // unmapped APID
    if (((v >> arb::kPpidShift) & arb::kPpidMask) == wantPpid) return int(a);
  }
  return -1;
}

template <class Arb>
unsigned ReadOwnerEe(unsigned apid, unsigned *ownerOut) {
  if (!arb::OwnerInWindow(apid)) return arb::kBadArg;
  const uint32_t raw = Arb::CnfgRead32(arb::OwnerOffset(apid));
  *ownerOut = raw & 0x7u;  // EE = bits[2:0]
  return arb::kOk;
}

template <class Arb>
unsigned ReadByteBoundedPoll(unsigned apid, unsigned reg, uint8_t *out) {
  const uint32_t base = arb::ObsOffset(apid, regs::kExpectedOwnerEe);
  Arb::ObsWriteCmd(base + arb::kObsCmd, arb::ReadCmd(reg));
  for (unsigned i = 0; i < arb::kTimeoutPolls; ++i) {  // bounded: can never hang
    const uint32_t st = Arb::ObsRead32(base + arb::kObsStatus);
    if (st & arb::kStDone) {
      if (st & arb::kStDenied) return arb::kDenied;
      if (st & arb::kStFailure) return arb::kFailure;
      if (st & arb::kStDropped) return arb::kDropped;
      *out = uint8_t(Arb::ObsRead32(base + arb::kObsRdata0));
      return arb::kOk;
    }
    Arb::PollDelay();
  }
  return arb::kTimeout;
}

// Full PON_RT_STS read: identity guard, APID lookup, EE==0 ownership
// check, then the bounded CMD+poll byte read. Returns the raw byte
// (bit0=kpdpwr, bit1=resin) or kDeadReadSentinel on ANY failure,
// including a sid/periph/reg that does not match the one locked PON
// identity (defense in depth -- the public entry point below never
// passes anything else, but this function does not trust its caller
// either).
template <class Arb>
uint32_t ReadPonRtSts8Templated(unsigned sid, uint8_t periph, uint8_t reg) {
  if (sid != regs::kPonSid || periph != regs::kPonPeriph ||
      reg != regs::kPonRtStsReg) {
    return kDeadReadSentinel;  // never silently read a different register
  }

  const int apid = FindApid<Arb>(arb::Ppid(sid, periph));
  if (apid < 0) return kDeadReadSentinel;

  unsigned ownerEe = 0;
  if (ReadOwnerEe<Arb>(unsigned(apid), &ownerEe) != arb::kOk) {
    return kDeadReadSentinel;
  }
  if (ownerEe != regs::kExpectedOwnerEe) {
    return kDeadReadSentinel;  // deny-safe: not owned by the expected EE
  }

  uint8_t byte = 0;
  if (ReadByteBoundedPoll<Arb>(unsigned(apid), reg, &byte) != arb::kOk) {
    return kDeadReadSentinel;
  }
  return uint32_t(byte);
}

// Raw TLMM word read, address-identity-guarded the same way. Returns the
// raw 32-bit register contents (the glue layer above extracts bit 0 per
// its own contract) or kDeadReadSentinel if `addr` is not the one locked
// TLMM pin-107 IO address.
template <class Mmio>
uint32_t ReadTlmmGpio107Templated(uint32_t addr) {
  if (addr != regs::kTlmmGpio107IoAddr) return kDeadReadSentinel;
  return Mmio::Read32(addr);
}

// ---------------------------------------------------------------------
// Public entry points: exactly the two function-pointer shapes
// Y35aPhysButtonsGlueConfig (Y35aPhysButtonsGlue_v2.h) requires --
//   typedef uint32_t (*MmioRead32Fn)(uint32_t addr, void *ctx);
//   typedef uint32_t (*SpmiObserverRead8Fn)(unsigned sid, uint8_t periph,
//                                           uint8_t reg, void *ctx);
// `ctx` is unused by the real path (RealMmio/RealSpmiArbiter carry no
// state); wire these two functions directly into
// Y35aPhysButtonsGlueConfig::mmioRead32/spmiObserverRead8 with ctx left
// null. Both are pure reads: no caller-visible state, nothing retained
// between calls, zero writes except the one CMD trigger documented above.
// ---------------------------------------------------------------------

inline uint32_t ReadTlmmGpio107(uint32_t addr, void * /*ctx*/) {
  return ReadTlmmGpio107Templated<RealMmio>(addr);
}

inline uint32_t ReadPonRtSts8(unsigned sid, uint8_t periph, uint8_t reg,
                               void * /*ctx*/) {
  return ReadPonRtSts8Templated<RealSpmiArbiter>(sid, periph, reg);
}

}  // namespace y35a_buttons_hw_adapter_v1

#endif  // UNIXNU_Y35A_BUTTONS_HW_READ_ADAPTER_V1_H_
