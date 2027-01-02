// SPDX-License-Identifier: BSD-2-Clause-Patent
// NativeDisplay — see NativeDisplay.h. Kernel shell; every decision on the
// user-client path is DisplayCore.h::dispatch (locked by display_host).
//
// Diagnostics: worker TMARK slots 0xE5/0xE6 are mirrored as exported
// checkpoints (native_display_tmark_e5 = splash mapped + service
// registered, native_display_tmark_e6 = first accepted SwapEnd). Wiring
// them into Y35A_TMARK is left to the integrator (slot check [D marker-slots]).
#include <IOKit/IODeviceMemory.h>
#include <IOKit/IOLib.h>
#include <IOKit/IOMemoryDescriptor.h>
#include <IOKit/IOTimerEventSource.h>
#include <IOKit/IOWorkLoop.h>
#include <IOKit/OSMessageNotification.h>
#include <kern/clock.h>
#include <mach/mach_time.h>
#include <pexpert/pexpert.h>
#include <sys/proc.h>

#include "NativeDisplay.h"

extern "C" {
volatile uint32_t native_display_started = 0;
volatile uint32_t native_display_tmark_e5 = 0;
volatile uint32_t native_display_tmark_e6 = 0;
volatile uint32_t native_display_swaps = 0;
volatile uint32_t native_display_rejects = 0;
volatile uint32_t native_display_last_selector = 0;
volatile uint32_t native_display_dropped_layers = 0;
/*
 * Per-pid IOSurface create counts, owned by QcomIOSurface and read here for
 * the SurfCreate line. QcomDisplay and QcomIOSurface are separate translation
 * units, so these declarations are required; they sit in this extern "C" block
 * so the bundle symbol contract sees the same names the IOSurface driver
 * exports.
 */
extern volatile uint32_t native_iosurface_creates;
extern volatile uint32_t native_iosurface_creates_sb;
extern volatile uint32_t native_iosurface_creates_bb;
extern volatile uint32_t native_iosurface_creates_other;
void native_iosurface_copy420(void *ctx, char (&line)[144]);
void native_iosurface_copy_bgra(void *ctx, char (&line)[144]);
}
// M7 v41: XNU user backtrace of the calling thread (patches/xnu/
// native-y35a-cur-bt-v1.patch). Off unless y35a_exec_trace=1; the "swp" tags
// also x-ray the Server/Update/IOMFBDisplay frames of the swap. The archive is
// force-loaded into XNU, so this is a weak reference (null in any kernel that
// does not define it) and the call sites test it.
extern "C" void y35a_log_cur_bt(const char *tag, uint32_t a, uint32_t b)
    __attribute__((weak_import));
// Weak-imported touch/HID status counters from QcomTouch and HidShim4903 so
// reportLate can surface bringUp failure even if pollTimer never ran or the
// early ring wrapped. Kept outside the exported extern "C" block above.
extern "C" {
extern volatile uint32_t native_hid_digitizer_started __attribute__((weak_import));
extern volatile uint32_t native_hid_boot_stage __attribute__((weak_import));
extern volatile uint32_t native_hid_identity_ok __attribute__((weak_import));
extern volatile uint32_t native_hid_error __attribute__((weak_import));
extern volatile uint32_t native_hid_frames __attribute__((weak_import));
extern volatile uint32_t native_hid_frame_failures __attribute__((weak_import));
extern volatile uint32_t native_hid_event_service_started __attribute__((weak_import));
extern volatile uint32_t native_hid_wire12_tmark __attribute__((weak_import));
extern volatile uint32_t native_hid_wire12_events __attribute__((weak_import));
extern volatile uint32_t native_hid_wire12_drops __attribute__((weak_import));
extern volatile uint32_t native_hid_btn_started __attribute__((weak_import));
extern volatile uint32_t native_hid_btn_open __attribute__((weak_import));
extern volatile uint32_t native_hid_btn_presses __attribute__((weak_import));
extern volatile uint32_t native_hid_btn_last_rc __attribute__((weak_import));
extern volatile uint32_t native_hid_btn_waits __attribute__((weak_import));
}

namespace {
// Published once start() has a gate; cleared in stop() before teardown.
NativeDisplay *volatile gNativeDisplay = nullptr;
uint32_t gRejLog = 0;
uint32_t gSwapLog = 0;
bool gDispQuiet = false;  // Set before registerService(), shared by all display clients.
// W29-1 success/clientClose traces. Counted OUTSIDE the display gate with
// atomic RMWs (callers are concurrent client threads); IOLog happens after
// IOLockUnlock in every path that consumes them.
uint32_t gOkLog = 0;     // first 32 successful non-flood calls
uint32_t gOkSwapLog = 0; // SwapBegin/SwapEnd: first 3 consume the budget, rest free
// M7 v39: backboardd (pid 36) trace of three selectors that decide the display
// geometry and the default surface: the first kBBDispatchLogBudget calls of
// each, 12 lines in total. Counted outside the gate with atomic RMWs like
// gOkLog; the scalar words are copied under the gate, IOLog after unlock.
constexpr int kBBPid = 36;  // backboardd
// M7 v48: SpringBoard (pid 35) opens the framebuffer, registers a notification
// port and closes again without ever calling a selector. Trace every call it
// does make so the gap is measurable instead of inferred.
constexpr int kSBPid = 35;
constexpr uint32_t kSBTraceBudget = 24;
uint32_t gSBTraceCount = 0;
// M7 v48: bounded SwapWait observations, counted with an atomic RMW like the
// other driver logs so the IOLog happens outside the gate.
uint32_t gSwapWaitLog = 0;
constexpr uint32_t kBBDispatchLogBudget = 4;
constexpr int kBBDispatchSlots = 3;  // selectors 3, 8 and 53
constexpr uint32_t kBBScalarWordsMax = 16;  // words in the IOKit scalar arrays
uint32_t gBBDispatchLog[kBBDispatchSlots] = {0, 0, 0};
// M7 v40: two bounded traces of backboardd, both printed after the unlock.
// gSwapEndNzDumped makes the SwapEndNZ word dump one-shot per boot, taken on
// the first empty SwapEnd (why == 2, no layers). kBBNonSwapSelBudget bounds
// the accepted non-swap selector lines of pid 36.
constexpr uint32_t kBBNonSwapWords = 2;     // in= and out= words of a bbok line
constexpr uint32_t kBBNonSwapSelBudget = 16;
constexpr uint32_t kSwapEndNzWords = 0x278 / 4;  // 32-bit words of a SwapEnd input
constexpr uint32_t kSwapEndNzPairs = 32;         // non-zero words kept per dump
constexpr uint32_t kSwapEndNzPerLine = 8;        // pairs printed per line
// M7 v56: a one-shot dump misses the sample that matters. The v55 run logged
// zero SwapEndNZ lines because the first empty SwapEnd arrived with a null
// input buffer, which set the flag without producing any output. Take the
// first kSwapEndNzDumps dumps instead, so a null-input first call no longer
// swallows the observation.
constexpr uint32_t kSwapEndNzDumps = 3;
uint32_t gSwapEndNzDumped = 0;
uint32_t gBBNonSwapSel = 0;
// M7 v41: user backtrace budgets, one line per call plus the swpx x-ray lines
// of the XNU side. kSwp0BtBudget backtraces the first two swap 0 SwapEnds (the
// frames of a completed frame), kSwp2BtBudget the first three swap 2 SwapEnds
// (the empty ones). Counted after the unlock like gOkSwapLog.
constexpr uint32_t kSwp0BtBudget = 2;
constexpr uint32_t kSwp2BtBudget = 3;
uint32_t gSwp0Bt = 0;
uint32_t gSwp2Bt = 0;
uint32_t gCloseLog = 0;  // first 12 client closes
}  // namespace

namespace {
uint32_t y35aProfileArg(const char *key, uint32_t profileValue, uint32_t fallback = 0u) {
  uint32_t value = 0;
  if (PE_parse_boot_argn(key, &value, sizeof(value))) return value;
  uint32_t profile = 0;
  // Standalone R208 bundles target T7001 without defining XNU_Y35A_A53.
#if !defined(__ARM_16K_PG__) && \
    (defined(XNU_Y35A_A53) ? XNU_Y35A_A53 : defined(ARM64_BOARD_CONFIG_T7001))
  (void)PE_parse_boot_argn("y35a_p", &profile, sizeof(profile));
#endif
  return profile == 1 ? profileValue : fallback;
}

IOReturn toIOReturn(uint32_t e) {
  switch (e) {
    case displaycore::Ok: return kIOReturnSuccess;
    case displaycore::ErrBounds: return kIOReturnNoSpace;
    case displaycore::ErrState: return kIOReturnNotReady;
    case displaycore::ErrSelector: return kIOReturnUnsupported;
    default: return kIOReturnBadArgument;
  }
}

// W36B-2: ARM full-system data synchronisation barrier. Kept HERE (kernel
// shell), never in the host-testable DisplayCore.h. Orders the CPU's
// write-combined framebuffer stores before anything that follows.
inline void fbBarrier() {
  __asm__ volatile("dsb sy" ::: "memory");
}

struct FbPxProbe {
  uint32_t n, nz, hash, mid, tl, tr, bl, br;
  bool bgr;
};

// Only the instance that took the first sample can claim the second.
// A new instance starts at ordinal zero and cannot reset the boot budget.
uint32_t gFbProbeLines = 0;

uint32_t rgbaAt(const displaycore::Fb &f, uint32_t x, uint32_t y) {
  const volatile uint8_t *p = f.px + uint64_t(y) * f.stride + 3u * x;
  const uint32_t a = p[0], g = p[1], b = p[2];
  const bool bgr = f.order == displaycore::Order::BGR;
  return ((bgr ? b : a) << 24) | (g << 16) | ((bgr ? a : b) << 8) | 0xffu;
}

bool sampleFb(const displaycore::Fb &f, bool full, uint32_t ordinal, FbPxProbe &s) {
  using namespace displaycore;
  if (!fbSane(f) || f.w != kWidth || f.h != kHeight || f.stride != kStride ||
      f.bytes != kSize || (f.order != Order::RGB && f.order != Order::BGR)) return false;
  if (ordinal >= 2 || !__atomic_compare_exchange_n(&gFbProbeLines, &ordinal, ordinal + 1,
                                                   false, __ATOMIC_RELAXED, __ATOMIC_RELAXED))
    return false;

  s.bgr = f.order == Order::BGR;
  s.hash = kFnvBasis;
  const volatile uint8_t *base = f.px;
  const uint32_t rows = full ? f.h : 32, cols = full ? f.w : 32;
  for (uint32_t j = 0; j < rows; ++j) {
    const uint32_t y = full ? j : j * f.h / 32;
    const volatile uint8_t *row = base + uint64_t(y) * f.stride;
    for (uint32_t i = 0; i < cols; ++i) {
      const uint32_t x = full ? i : i * f.w / 32;
      const volatile uint8_t *p = row + 3u * x;
      const uint8_t a = p[0], g = p[1], b = p[2];
      ++s.n;
      if (a | g | b) ++s.nz;
      s.hash = fnv1aStep(fnv1aStep(fnv1aStep(s.hash, a), g), b);
    }
  }
  s.mid = rgbaAt(f, f.w / 2, f.h / 2);
  s.tl = rgbaAt(f, 0, 0);
  s.tr = rgbaAt(f, f.w - 1, 0);
  s.bl = rgbaAt(f, 0, f.h - 1);
  s.br = rgbaAt(f, f.w - 1, f.h - 1);
  return true;
}
}  // namespace

OSDefineMetaClassAndStructors(IOMobileFramebuffer, IOService)
OSDefineMetaClassAndStructors(NativeDisplay, IOMobileFramebuffer)
OSDefineMetaClassAndStructors(IOMobileFramebufferUserClient, IOUserClient)

// Optional one-shot CNTPCT-calibrated ALU loop (default 0 = off).
static uint32_t measureCpuMhz(uint32_t &outCycles, uint64_t &outNs) {
  constexpr uint32_t kIters = 250000u;
  constexpr uint32_t kAddsPerIter = 8u;
  uint32_t acc = 0, step = 1;
  const uint64_t t0 = mach_absolute_time();
  for (uint32_t i = 0; i < kIters; ++i) {
#if defined(__aarch64__)
    __asm__ volatile(
        "add %w0, %w0, %w1\n"
        "add %w0, %w0, %w1\n"
        "add %w0, %w0, %w1\n"
        "add %w0, %w0, %w1\n"
        "add %w0, %w0, %w1\n"
        "add %w0, %w0, %w1\n"
        "add %w0, %w0, %w1\n"
        "add %w0, %w0, %w1\n"
        : "+r"(acc)
        : "r"(step));
#else
    acc += step * kAddsPerIter;
#endif
  }
  const uint64_t t1 = mach_absolute_time();
  uint64_t ns = 0;
  absolutetime_to_nanoseconds(t1 - t0, &ns);
  outCycles = kIters * kAddsPerIter;
  outNs = ns;
  (void)acc;
  return displaycore::estimateMhz(outCycles, ns);
}

// v92/v95: one-shot MSM8916 A53PLL/RCG/S2/L3/efuse/mem-acc probe and guarded
// voltage+clock switch. start() runs before QcomQupI2c::rpmProbe(), so if
// start() hits rc=0x6 (VDD_MX < target VDD_APC), dispatchCall retries once
// under gate at swaps==1 after RPM has had a chance to raise 8916_l3.
// The retry must not re-enter the display, wait for VSync, or log under gate.
void NativeDisplay::runA53ClkProbeAndSet(uint32_t doClkProbe, uint32_t reqClkL, bool isRetry) {
  (void)doClkProbe;
  if (isRetry) clkSetRetried = true;
  cpuClkValid = false;
  s2Valid = false;
  s2Apid = -1;
  s2Owner = 0;
  s2Err = 0;
  s2Uv = 0;
  for (unsigned i = 0; i < 6; ++i) s2Regs[i] = 0;
  l3Valid = false;
  l3Apid = -1;
  l3Owner = 0;
  l3Err = 0;
  l3Uv = 0;
  for (unsigned i = 0; i < 6; ++i) l3Regs[i] = 0;
  auto readWin = [](uint32_t base, uint32_t size, const uint32_t *offs,
                    uint32_t *out, unsigned n) -> bool {
    IODeviceMemory *dm = IODeviceMemory::withRange(base, size);
    IOMemoryMap *mm = dm ? dm->map(kIOMapInhibitCache) : nullptr;
    if (dm) dm->release();
    if (!mm || mm->getLength() < size) {
      if (mm) mm->release();
      return false;
    }
    const uintptr_t va = static_cast<uintptr_t>(mm->getVirtualAddress());
    for (unsigned i = 0; i < n; ++i)
      out[i] = *reinterpret_cast<volatile uint32_t *>(va + offs[i]);
    mm->release();
    return true;
  };
  const uint32_t pllOffs[7] = {0x00u, 0x04u, 0x08u, 0x0cu, 0x10u, 0x14u, 0x1cu};
  const uint32_t rcgOffs[2] = {0x00u, 0x04u};
  const bool okP = readWin(0x0b016000u, 0x40u, pllOffs, cpuClkVals, 7);
  const bool okR = readWin(0x0b011050u, 0x08u, rcgOffs, cpuClkVals + 7, 2);
  cpuClkValid = okP && okR;
  if (!cpuClkValid && !isRetry)  // Retry reports mapping failure as rc=2 after unlock.
    IOLog("Y35A-CPUCLK: map failed pll=%u rcg=%u\n", okP ? 1u : 0u, okR ? 1u : 0u);

  if (!isRetry) {
    const uint32_t efOffs[2] = {0x04u, 0x0cu};
    const uint32_t zeroOff = 0u;
    const bool okEf = readWin(0x0005c000u, 0x1000u, efOffs, fuseVals, 2);
    const bool okMacc = readWin(0x01946000u, 0x04u, &zeroOff, &fuseVals[2], 1);
    fuseValid = okEf && okMacc;
  }

  // Read-only PM8916 peripheral probe via SPMI PMIC arbiter v2 OBSRVR (EE=0).
  auto readPmic = [](uint32_t wantPpid, int &outApid, uint32_t &outOwner,
                     uint8_t outRegs[6], uint32_t &outErr) {
    outApid = -1;
    outOwner = 0;
    outErr = 0;
    IODeviceMemory *cmem = IODeviceMemory::withRange(0x0200f000u, 0x1000u);
    IOMemoryMap *cm = cmem ? cmem->map(kIOMapInhibitCache) : nullptr;
    if (cmem) cmem->release();
    if (cm && cm->getLength() >= 0x1000u) {
      const uintptr_t cva = static_cast<uintptr_t>(cm->getVirtualAddress());
      const uint32_t ver = *reinterpret_cast<volatile uint32_t *>(cva);
      if (ver >= 0x20010000u && ver < 0x30000000u) {
        for (unsigned a = 0; a < 512u; ++a) {
          const uint32_t off = 0x800u + 4u * a;
          if (off + 4u > 0x1000u) break;
          const uint32_t v = *reinterpret_cast<volatile uint32_t *>(cva + off);
          if (v && ((v >> 8) & 0xfffu) == wantPpid) {
            outApid = int(a);
            break;
          }
        }
      } else {
        outErr = 1u;
      }
      cm->release();
    } else {
      if (cm) cm->release();
      outErr = 9u;
    }
    if (outApid < 0 || outApid >= 512) {
      if (!outErr) outErr = 2u;
      return;
    }
    IODeviceMemory *cnfgMem = IODeviceMemory::withRange(0x0200a000u, 0x1000u);
    IOMemoryMap *cnfg = cnfgMem ? cnfgMem->map(kIOMapInhibitCache) : nullptr;
    if (cnfgMem) cnfgMem->release();
    if (cnfg && cnfg->getLength() >= 0x1000u) {
      const uint32_t ooff = 0x700u + 4u * unsigned(outApid);
      if (ooff + 4u <= 0x1000u)
        outOwner = *reinterpret_cast<volatile uint32_t *>(
            static_cast<uintptr_t>(cnfg->getVirtualAddress()) + ooff);
    }
    if (cnfg) cnfg->release();

    const uint32_t obsOff = 0x8000u * unsigned(outApid);  // EE=0
    IODeviceMemory *omem = IODeviceMemory::withRange(0x02c00000u + obsOff, 0x1000u);
    IOMemoryMap *om = omem ? omem->map(kIOMapInhibitCache) : nullptr;
    if (omem) omem->release();
    if (!om || om->getLength() < 0x1000u) {
      if (om) om->release();
      outErr = 10u;
      return;
    }
    const uintptr_t ova = static_cast<uintptr_t>(om->getVirtualAddress());
    static const uint32_t kOffs[6] = {0x04u, 0x05u, 0x08u, 0x40u, 0x41u, 0x46u};
    for (unsigned i = 0; i < 6; ++i) {
      *reinterpret_cast<volatile uint32_t *>(ova + 0x00u) =
          displaycore::spmiReadCmdV2(uint8_t(kOffs[i]));
      const displaycore::SpmiPollResult pr = displaycore::spmiPollDone(
          [&]() { return *reinterpret_cast<volatile uint32_t *>(ova + 0x08u); },
          [](uint32_t us) { IODelay(us); });
      if (pr.outcome != displaycore::SpmiOutcome::Ok) {
        outErr = 0x10u | (i << 1) | ((pr.rawSt32 & 0xeu) ? 1u : 0u);
        IOLog("Y35A-PMIC-ERR: ppid=0x%x phase=%s reg=0x%02x polls=%u done=%u rawSt32=%08x err=0x%x\n",
              unsigned(wantPpid), displaycore::spmiPhaseName(displaycore::SpmiPhase::ReadPmic),
              unsigned(kOffs[i]), pr.polls, pr.done ? 1u : 0u, pr.rawSt32, outErr);
        break;
      }
      outRegs[i] = uint8_t(*reinterpret_cast<volatile uint32_t *>(ova + 0x18u) & 0xffu);
    }
    om->release();
  };
  readPmic(0x117u, s2Apid, s2Owner, s2Regs, s2Err);  // 8916_s2 (VDD_APC)
  if (!s2Err && s2Regs[0] == 0x22u)
    s2Uv = displaycore::ultSmpsMicrovolts(s2Regs[3], s2Regs[4]);
  s2Valid = true;
  readPmic(0x142u, l3Apid, l3Owner, l3Regs, l3Err);  // 8916_l3 (VDD_MX)
  if (!l3Err && l3Regs[0] == 0x21u)
    l3Uv = displaycore::ultNldoMicrovolts(l3Regs[3], l3Regs[4]);
  l3Valid = true;

  // Default-off, guarded A53PLL switch, before publication or under gate.
  if (reqClkL != 0) {
    clkSetActive = true;
    clkSetReqL = reqClkL;
    clkSetS2Orig = s2Regs[4];
    clkSetS2Now = s2Regs[4];
    clkSetRcfgNow = cpuClkVals[8];
    clkSetPllStNow = cpuClkVals[6];
    clkSetSpmiDiag = {};
    clkSetVregPollsMax = 0;
    uint32_t tmpCyc = 0;
    uint64_t tmpNs = 0;
    clkSetMhzBefore = measureCpuMhz(tmpCyc, tmpNs);
    clkSetMhzAfter = clkSetMhzBefore;

    const uint8_t targetVs = displaycore::a53TargetVsetForL(reqClkL);
    const uint32_t targetUv = targetVs ? displaycore::ultSmpsMicrovolts(0u, targetVs) : 0u;
    if (!targetVs) {
      clkSetRc = 1u;  // L not in dtb10 OPP allowlist
    } else if (!cpuClkValid) {
      clkSetRc = 2u;  // PLL/RCG map failed
    } else if (cpuClkVals[8] != 0x401u || (cpuClkVals[0] & 7u) != 0u ||
               cpuClkVals[2] != 0u || cpuClkVals[3] != 1u) {
      clkSetRc = 3u;  // unexpected initial RCG/PLL state
    } else if (s2Err || s2Apid < 0 || (s2Owner & 7u) != 0u ||
               s2Regs[0] != 0x22u || s2Regs[1] != 0x0du ||
               s2Regs[3] != 0x00u || s2Regs[5] != 0x80u || (s2Regs[2] & 0x80u) == 0u) {
      clkSetRc = 4u;  // 8916_s2 preconditions failed
    } else if (l3Err || l3Regs[0] != 0x21u || l3Regs[5] != 0x80u ||
               (l3Regs[2] & 0x80u) == 0u) {
      clkSetRc = 5u;  // 8916_l3 preconditions failed
    } else if (!displaycore::a53VoltageRampSafe(s2Uv, targetUv, l3Uv)) {
      clkSetRc = 6u;  // VDD_MX < target VDD_APC or out of TURBO range
    } else {
      const uint32_t s2Off = 0x8000u * unsigned(s2Apid);  // EE=0
      IODeviceMemory *chDm = IODeviceMemory::withRange(0x02400000u + s2Off, 0x1000u);
      IOMemoryMap *chMm = chDm ? chDm->map(kIOMapInhibitCache) : nullptr;
      if (chDm) chDm->release();
      IODeviceMemory *obDm = IODeviceMemory::withRange(0x02c00000u + s2Off, 0x1000u);
      IOMemoryMap *obMm = obDm ? obDm->map(kIOMapInhibitCache) : nullptr;
      if (obDm) obDm->release();
      IODeviceMemory *pllDm = IODeviceMemory::withRange(0x0b016000u, 0x40u);
      IOMemoryMap *pllMm = pllDm ? pllDm->map(kIOMapInhibitCache) : nullptr;
      if (pllDm) pllDm->release();
      IODeviceMemory *rcgDm = IODeviceMemory::withRange(0x0b011050u, 0x08u);
      IOMemoryMap *rcgMm = rcgDm ? rcgDm->map(kIOMapInhibitCache) : nullptr;
      if (rcgDm) rcgDm->release();

      if (!chMm || chMm->getLength() < 0x1000u || !obMm || obMm->getLength() < 0x1000u ||
          !pllMm || pllMm->getLength() < 0x40u || !rcgMm || rcgMm->getLength() < 0x08u) {
        clkSetRc = 7u;  // map failed
      } else {
        const uintptr_t cva = static_cast<uintptr_t>(chMm->getVirtualAddress());
        const uintptr_t ova = static_cast<uintptr_t>(obMm->getVirtualAddress());
        auto rdChSt = [&]() { return *reinterpret_cast<volatile uint32_t *>(cva + 0x08u); };
        auto wrS2 = [&](uint8_t val) {
          *reinterpret_cast<volatile uint32_t *>(cva + 0x10u) = uint32_t(val);
          __asm__ volatile("dsb sy" ::: "memory");
          *reinterpret_cast<volatile uint32_t *>(cva + 0x00u) =
              displaycore::spmiWriteCmdV2(0x41u);
        };
        auto issueObs = [&](uint8_t reg) {
          *reinterpret_cast<volatile uint32_t *>(ova + 0x00u) =
              displaycore::spmiReadCmdV2(reg);
        };
        auto rdObsSt = [&]() { return *reinterpret_cast<volatile uint32_t *>(ova + 0x08u); };
        auto rdObsData = [&]() {
          return uint8_t(*reinterpret_cast<volatile uint32_t *>(ova + 0x18u) & 0xffu);
        };
        auto delayUs = [](uint32_t us) { IODelay(us); };

        auto rollbackS2 = [&]() {
          uint8_t hwVs = 0u;
          displaycore::SpmiDiag prbDiag;
          const displaycore::SpmiPollResult prb = displaycore::spmiObsReadWithRetry(
              displaycore::SpmiPhase::Rb, 0u, clkSetS2Orig, clkSetS2Now,
              [&]() { issueObs(0x41u); }, rdObsSt, rdObsData, delayUs, hwVs, &prbDiag);
          if (prb.outcome != displaycore::SpmiOutcome::Ok) {
            IOLog("Y35A-CLKSET-RB-SKIP: probeOk=0 phase=%s polls=%u done=%u rawSt32=%08x\n",
                  displaycore::spmiPhaseName(prbDiag.phase), prbDiag.polls,
                  prbDiag.done ? 1u : 0u, prbDiag.rawSt32);
            return;
          }
          if (hwVs <= clkSetS2Orig || hwVs > targetVs) {
            clkSetS2Now = hwVs;
            return;
          }
          uint8_t cur = hwVs;
          clkSetS2Now = cur;
          uint32_t rbStep = 0u;
          while (cur > clkSetS2Orig) {
            const uint8_t next = (cur - clkSetS2Orig > displaycore::kSpmiS2MaxStep)
                                     ? uint8_t(cur - displaycore::kSpmiS2MaxStep)
                                     : clkSetS2Orig;
            const displaycore::SpmiStepResult sr = displaycore::spmiWriteVerifyStep(
                rbStep++, cur, next, targetVs, l3Uv, /*allowWriteRetry=*/false,
                wrS2, rdChSt, issueObs, rdObsSt, rdObsData, delayUs);
            if (sr.rc != 0u || sr.rb != next) break;
            cur = sr.rb;
            clkSetS2Now = cur;
          }
        };

        // Step 8916_s2 up at most +25 mV per step with DONE-first poll, bounded
        // -EBUSY read retry, verify-before-rewrite, and VREG_OK check.
        uint8_t cur = clkSetS2Orig;
        uint32_t wrErr = 0u;
        uint32_t stepIdx = 0u;
        bool noRollback = false;
        while (cur < targetVs) {
          const uint8_t next = (targetVs - cur > displaycore::kSpmiS2MaxStep)
                                   ? uint8_t(cur + displaycore::kSpmiS2MaxStep)
                                   : targetVs;
          const displaycore::SpmiStepResult sr = displaycore::spmiWriteVerifyStep(
              stepIdx++, cur, next, targetVs, l3Uv, /*allowWriteRetry=*/true,
              wrS2, rdChSt, issueObs, rdObsSt, rdObsData, delayUs);
          clkSetSpmiDiag = sr.diag;
          if (sr.diag.vregPolls > clkSetVregPollsMax)
            clkSetVregPollsMax = sr.diag.vregPolls;
          if (sr.rc != 0u || sr.rb != next ||
              (sr.st1 & displaycore::kSpmiVregOkBit) == 0u) {
            // 0x50: readback differs from the write. 0x53: readback matches
            // but VREG_OK stayed clear for the whole settle bound.
            wrErr = sr.rc ? sr.rc : (sr.rb != next ? 0x50u : 0x53u);
            noRollback = sr.noRollback;
            if (sr.probeOk) clkSetS2Now = sr.rb;  // log the measured VSET
            break;
          }
          cur = sr.rb;
          clkSetS2Now = cur;
        }
        if (wrErr != 0u || clkSetS2Now != targetVs) {
          if (!noRollback) rollbackS2();
          clkSetRc = wrErr ? wrErr : 0x51u;
        } else {
          const uintptr_t pva = static_cast<uintptr_t>(pllMm->getVirtualAddress());
          const uintptr_t rva = static_cast<uintptr_t>(rcgMm->getVirtualAddress());
          auto rd32v = [](uintptr_t a) { return *reinterpret_cast<volatile uint32_t *>(a); };
          auto wr32v = [](uintptr_t a, uint32_t v) { *reinterpret_cast<volatile uint32_t *>(a) = v; };
          const uint32_t cmdOld = rd32v(rva + 0x00u);
          wr32v(pva + 0x04u, reqClkL);
          __asm__ volatile("dsb sy" ::: "memory");
          wr32v(pva + 0x00u, 0x2u);  // PLL_BYPASSNL
          IODelay(5);
          wr32v(pva + 0x00u, 0x6u);  // PLL_BYPASSNL | PLL_RESET_N
          IODelay(50);
          uint32_t pst = 0;
          bool locked = false;
          for (unsigned p = 0; p < 500u; ++p) {
            pst = rd32v(pva + 0x1cu);
            if (pst & (1u << 16)) { locked = true; break; }
            IODelay(1);
          }
          clkSetPllStNow = pst;
          if (!locked) {
            wr32v(pva + 0x00u, 0x0u);
            __asm__ volatile("dsb sy" ::: "memory");
            rollbackS2();
            clkSetRc = 0x60u;  // A53PLL lock timeout
          } else {
            wr32v(pva + 0x00u, 0x7u);  // PLL_BYPASSNL | PLL_RESET_N | PLL_OUTCTRL
            __asm__ volatile("dsb sy" ::: "memory");
            wr32v(rva + 0x04u, 0x501u);  // SRC_SEL=5 (A53PLL), HID_DIV=1
            __asm__ volatile("dsb sy" ::: "memory");
            wr32v(rva + 0x00u, cmdOld | 1u);  // UPDATE
            bool updated = false;
            for (unsigned p = 0; p < 1000u; ++p) {
              if ((rd32v(rva + 0x00u) & 1u) == 0u) { updated = true; break; }
              IODelay(1);
            }
            if (!updated) {
              wr32v(rva + 0x04u, 0x401u);
              __asm__ volatile("dsb sy" ::: "memory");
              wr32v(rva + 0x00u, cmdOld | 1u);
              for (unsigned p = 0; p < 1000u; ++p) {
                if ((rd32v(rva + 0x00u) & 1u) == 0u) break;
                IODelay(1);
              }
              wr32v(pva + 0x00u, 0x0u);
              __asm__ volatile("dsb sy" ::: "memory");
              rollbackS2();
              clkSetRc = 0x61u;  // RCG update timeout
            } else {
              IODelay(10);
              clkSetPllStNow = rd32v(pva + 0x1cu);
              clkSetRcfgNow = rd32v(rva + 0x04u);
              clkSetMhzAfter = measureCpuMhz(tmpCyc, tmpNs);
              clkSetRc = 0u;
            }
          }
        }
      }
      if (rcgMm) rcgMm->release();
      if (pllMm) pllMm->release();
      if (obMm) obMm->release();
      if (chMm) chMm->release();
    }
    if (!isRetry) {
      IOLog("Y35A-CLKSET: retry=0 reqL=%u rc=0x%x s2=%02x->%02x l3Uv=%u mhz=%u->%u rcfg=%08x pllSt=%08x\n",
            clkSetReqL, clkSetRc, unsigned(clkSetS2Orig), unsigned(clkSetS2Now),
            l3Uv, clkSetMhzBefore, clkSetMhzAfter, clkSetRcfgNow, clkSetPllStNow);
      if (clkSetSpmiDiag.valid)
        IOLog("Y35A-CLKSET-SPMI: retry=0 phase=%s step=%u tryNo=%u polls=%u done=%u rawSt32=%08x prevVs=%02x nextVs=%02x hwVs=%02x probeOk=%u unk=%u st1=%02x vregPolls=%u vregMax=%u\n",
              displaycore::spmiPhaseName(clkSetSpmiDiag.phase),
              clkSetSpmiDiag.step, clkSetSpmiDiag.tryNo, clkSetSpmiDiag.polls,
              clkSetSpmiDiag.done ? 1u : 0u, clkSetSpmiDiag.rawSt32,
              unsigned(clkSetSpmiDiag.prevVs), unsigned(clkSetSpmiDiag.nextVs),
              unsigned(clkSetSpmiDiag.hwVs), clkSetSpmiDiag.probeOk ? 1u : 0u,
              clkSetSpmiDiag.hwVsetUnknown ? 1u : 0u,
              unsigned(clkSetSpmiDiag.st1), clkSetSpmiDiag.vregPolls,
              clkSetVregPollsMax);
    }
  }
}

bool NativeDisplay::start(IOService *provider) {
  using namespace displaycore;
  if (!IOService::start(provider)) {
    IOLog("Y35A-DISP: start failed reason=super\n");
    return false;
  }
  if (!validateGeometry(kSplashBase, kWidth, kHeight, kStride, kDepth)) {
    IOLog("Y35A-DISP: start failed reason=geometry\n");
    return false;
  }
  gate = IOLockAlloc();
  if (!gate) {
    IOLog("Y35A-DISP: start failed reason=gate-alloc\n");
    return false;
  }
  defaultSurfInitLock = IOLockAlloc();
  if (!defaultSurfInitLock) {
    IOLockFree(gate); gate = nullptr;
    IOLog("Y35A-DISP: start failed reason=defsurf-lock-alloc\n");
    return false;
  }
  IODeviceMemory *mem = IODeviceMemory::withRange(kSplashBase, kSize);
  if (!mem) {
    IOLog("Y35A-DISP: start failed reason=devmem\n");
    return false;
  }
  fbMap = mem->map(kIOMapWriteCombineCache);
  mem->release();
  if (!fbMap || fbMap->getLength() < kSize) {
    IOLog("Y35A-DISP: start failed reason=map len=%llu\n",
          fbMap ? static_cast<unsigned long long>(fbMap->getLength()) : 0ull);
    return false;
  }
  fb.px = reinterpret_cast<uint8_t *>(fbMap->getVirtualAddress());
  fb.bytes = kSize;
  fb.w = kWidth;
  fb.h = kHeight;
  fb.stride = kStride;
  const uint32_t bgr = y35aProfileArg("y35a_fb_bgr", 1, /*fallback=*/1);
  fb.order = bgr ? Order::BGR : Order::RGB;
  setProperty("native-display-order", bgr ? "BGR" : "RGB");
  // v115: y35aProfileArg now carries the mode (0/1/2) itself; any other
  // explicit value falls back to 0 (native), same as an explicit non-1 value
  // did before mode 2 existed.
  const uint32_t canvasModeArg = y35aProfileArg("y35a_logical_canvas", 1);
  session.canvasMode = canvasModeArg <= 2 ? canvasModeArg : 0u;
  session.logicalCanvasOn = session.canvasMode != 0;
  uint32_t cw, ch;
  displaycore::canvasDimsForMode(session.canvasMode, cw, ch);

  // W36B-2: y35a_fb_pattern (0 = off, zero change; >=1 self-test; 2 = also hold
  // the first y35a_fb_hold (default 30) accepted SwapEnds so stripes stay on
  // glass). Runs after the order is known and before the service is published.
  uint32_t pat = 0;
  (void)PE_parse_boot_argn("y35a_fb_pattern", &pat, sizeof(pat));
  if (pat >= 1) {
    if (pat >= 2) {
      uint32_t hold = 30;
      (void)PE_parse_boot_argn("y35a_fb_hold", &hold, sizeof(hold));
      session.holdBlits = hold;
    }
    fbSelfTest(pat);
  }

  uint32_t from = 0, full = 0;
  if (!PE_parse_boot_argn("y35a_fb_thumb", &from, sizeof(from)))
    (void)PE_parse_boot_argn("y35a_fb_probe", &from, sizeof(from));
  (void)PE_parse_boot_argn("y35a_fb_full", &full, sizeof(full));
  if (from && !pat && fbMap->getPhysicalAddress() == kSplashBase) {
    probeFrom = from;
    probeFull = full == 1;
  }

  // Default to sparse full scans on both native and logical canvases.
  // Explicit probes and y35a_fb_perf=0 retain per-frame source diagnostics.
  uint32_t perf = !pat && !from && !full ? 1u : 0u;
  uint32_t gtArg = 0;
  (void)PE_parse_boot_argn("y35a_fb_perf", &perf, sizeof(perf));
  (void)PE_parse_boot_argn("y35a_gap_trace", &gtArg, sizeof(gtArg));
  session.sparseFullScan = perf == 1 && !probeFrom;
  gapTrace = gtArg == 1;
  if (gapTrace && session.logicalCanvasOn) session.traceTicks = mach_absolute_time;

  uint32_t quietArg = 0;
  gDispQuiet = PE_parse_boot_argn("y35a_disp_quiet", &quietArg, sizeof(quietArg)) &&
               quietArg == 1;

  // v143: default-off backlight-PWM RO + lock/wake bridge (see
  // BacklightPwmDswBridge.h). init() always runs so session.blDsw.dsw is a
  // valid DSW_ON context; setEnabled() stays false unless the boot-arg is
  // exactly 1, matching every other y35a_* default-off flag in this file.
  // Never performs an SPMI/MPP/PWM register access either way.
  uint64_t blDswNowNs = 0;
  absolutetime_to_nanoseconds(mach_absolute_time(), &blDswNowNs);
  session.blDsw.init(blDswNowNs / 1000000ull);
  uint32_t blDswArg = 0;
  blPwmDswEnabled = PE_parse_boot_argn("y35a_bl_pwm_ro_dsw", &blDswArg, sizeof(blDswArg)) &&
                    blDswArg == 1;
  session.blDsw.setEnabled(blPwmDswEnabled);

  uint32_t doCpuMhz = 0;
  (void)PE_parse_boot_argn("y35a_cpu_mhz", &doCpuMhz, sizeof(doCpuMhz));
  if (doCpuMhz == 1) {
    cpuMhz = measureCpuMhz(cpuCycles, cpuNs);
    IOLog("Y35A-CPU: est_mhz=%u ns=%llu cycles=%u\n", cpuMhz,
          static_cast<unsigned long long>(cpuNs), cpuCycles);
  }

  // v92/v95: optional MSM8916 A53PLL/RCG/S2/L3/efuse/mem-acc probe and guarded
  // voltage+clock switch. y35a_a53_clk_set is an explicit boot-arg (0 = off)
  // and wins when present. When absent, y35aProfileArg supplies the profile
  // default only under y35a_p=1: 63 (A53PLL 1209.6 MHz, VDD_APC target 0x49 via
  // a53TargetVsetForL, pinned by Test/display_host.cpp). Without y35a_p the
  // default is 0 (off). Retry once at swaps==1 if start() saw pre-RPM 8916_l3
  // < target VDD_APC (rc=0x6).
  uint32_t doClkProbe = 0;
  (void)PE_parse_boot_argn("y35a_cpu_clk_probe", &doClkProbe, sizeof(doClkProbe));
  const uint32_t reqClkL = y35aProfileArg("y35a_a53_clk_set", 63);
  if (doClkProbe == 1 || reqClkL != 0) {
    runA53ClkProbeAndSet(doClkProbe, reqClkL, false);
    if (reqClkL != 0 && clkSetRc == 0x6u) clkSetRetryPending = true;
  }

  // Synthetic VSync: boot-arg y35a_vsync_hz (W38A-2: default 60, clamp <=60,
  // explicit 0 = off). resolveVsyncHz is the host-tested policy.
  uint32_t hzArg = 0;
  const bool hzPresent = PE_parse_boot_argn("y35a_vsync_hz", &hzArg, sizeof(hzArg));
  const uint32_t hz = displaycore::resolveVsyncHz(hzPresent, hzArg);
  vsyncHz = hz;
  vsyncPeriodMs = displaycore::vsyncPeriodMsFor(hz);
  vsyncFastWake = y35aProfileArg("y35a_vsync_fastwake", 1) == 1;
  if (hz) {
    vsyncLoop = IOWorkLoop::workLoop();
    vsyncTimer = vsyncLoop ? IOTimerEventSource::timerEventSource(this, &NativeDisplay::onVsyncTimer)
                           : nullptr;
    if (!vsyncTimer || vsyncLoop->addEventSource(vsyncTimer) != kIOReturnSuccess) {
      // VSync is optional: run without it rather than failing the display.
      IOLog("Y35A-DISP: vsync disabled reason=timer-alloc\n");
      if (vsyncTimer) { vsyncTimer->release(); vsyncTimer = nullptr; }
      if (vsyncLoop) { vsyncLoop->release(); vsyncLoop = nullptr; }
      vsyncHz = 0;
      vsyncPeriodMs = 0;
    }
  }

  setProperty("built-in", true);
  setProperty("external", false);
  setProperty("CanvasWidth", static_cast<unsigned long long>(cw), 32);
  setProperty("CanvasHeight", static_cast<unsigned long long>(ch), 32);
  setProperty("DisplayPipePlaneBase", static_cast<unsigned long long>(kSplashBase), 64);
  setProperty("DisplayPipePlaneBaseAlignment", 4096ull, 32);
  setProperty("DisplayPipeStrideRequirements", static_cast<unsigned long long>(kStride), 32);
  setProperty("IOMFBMaxSrcPixels", static_cast<unsigned long long>(cw) * ch, 32);
  setProperty("MaxSrcRectWidth", static_cast<unsigned long long>(cw), 32);
  setProperty("MaxSrcRectTotal", static_cast<unsigned long long>(cw) * ch, 32);
  setProperty("native-display-format", static_cast<unsigned long long>(kFormat), 32);

  publishDisplayModes();

  gNativeDisplay = this;
  registerService();
  native_display_tmark_e5 = 1;
  native_display_started = 1;
  IOLog("Y35A-DISP: start ok fb=0x%llx %ux%u stride=%u order=%s vsync_hz=%u\n",
        static_cast<unsigned long long>(kSplashBase), cw, ch, kStride,
        bgr ? "BGR" : "RGB", vsyncHz);
  return true;
}

namespace {
// Leak-free OSDictionary/OSArray helpers: each takes ownership of nothing and
// releases the temporary it creates, so a failed allocation never leaks.
void dictSetNum(OSDictionary *d, const char *key, unsigned long long v, uint32_t bits) {
  OSNumber *n = OSNumber::withNumber(v, bits);
  if (n) { d->setObject(key, n); n->release(); }
}
void dictSetBool(OSDictionary *d, const char *key, bool v) {
  d->setObject(key, v ? kOSBooleanTrue : kOSBooleanFalse);
}
// Moves `child` into `parent[key]` and drops the creator's reference.
void dictAdopt(OSDictionary *parent, const char *key, OSObject *child) {
  if (child) { parent->setObject(key, child); child->release(); }
}
}  // namespace

// W38A-2: TimingElements / ColorElements (read by _kern_GetSupportedDigitalOutModes
// through IORegistryEntryCreateCFProperties) and DisplayAttributes (read by
// CA::WindowServer::IOMFBDisplay::update_framebuffer). One 720x1280 60 Hz mode.
void NativeDisplay::publishDisplayModes() {
  using namespace displaycore;
  OSDictionary *color = OSDictionary::withCapacity(6);
  OSArray *colors = OSArray::withCapacity(1);
  if (color && colors) {
    dictSetNum(color, "ID", kColorElementId, 32);
    dictSetNum(color, "PixelEncoding", kColorPixelEncoding, 32);
    dictSetNum(color, "BitDepth", kColorDepth, 32);
    dictSetNum(color, "Colorimetry", kColorColorimetry, 32);
    dictSetNum(color, "EOTF", kColorEotf, 32);
    dictSetNum(color, "DynamicRange", kColorDynamicRange, 32);
    colors->setObject(color);
    setProperty("ColorElements", colors);
  }
  if (color) color->release();
  if (colors) colors->release();

  OSDictionary *mode = OSDictionary::withCapacity(10);
  OSArray *modes = OSArray::withCapacity(1);
  if (mode && modes) {
    dictSetNum(mode, "ID", kModeId, 32);
    dictSetNum(mode, "SyncRate", kModeSyncRateQ16, 32);
    dictSetNum(mode, "PreciseSyncRate", kModeSyncRateQ16, 32);
    dictSetNum(mode, "Score", kModeScore, 32);
    dictSetBool(mode, "Active", true);
    dictSetBool(mode, "IsVirtual", false);
    uint32_t cw, ch;
    canvasDimsForMode(session.canvasMode, cw, ch);
    OSDictionary *h = OSDictionary::withCapacity(1);
    if (h) { dictSetNum(h, "Active", cw, 32); dictAdopt(mode, "HorizontalAttributes", h); }
    OSDictionary *v = OSDictionary::withCapacity(1);
    if (v) { dictSetNum(v, "Active", ch, 32); dictAdopt(mode, "VerticalAttributes", v); }
    modes->setObject(mode);
    setProperty("TimingElements", modes);
  }
  if (mode) mode->release();
  if (modes) modes->release();

  OSDictionary *attrs = OSDictionary::withCapacity(2);
  if (attrs) {
    dictSetBool(attrs, "IsVirtual", false);
    dictSetNum(attrs, "Score", kModeScore, 32);
    setProperty("DisplayAttributes", attrs);
    attrs->release();
  }
  uint32_t cw, ch;
  canvasDimsForMode(session.canvasMode, cw, ch);
  IOLog("Y35A-DISP: modes published id=%u %ux%u rate_q16=0x%x\n", kModeId, cw, ch,
        kModeSyncRateQ16);
}

// W36B-2: framebuffer scan-out self-test (boot-arg y35a_fb_pattern >= 1).
// Writes the 8-bar pattern through the retained write-combined mapping, then
// proves three things independently: (1) the mapping covers kSize and the
// descriptor really is kSplashBase, (2) a read-back checksum of fb.px equals
// the analytical checksum, (3) a second uncached mapping of the same physical
// range (view2) sees the same bytes, i.e. the stores reached memory and not
// just a CPU-local buffer. Runs once, single-threaded, before registerService.
void NativeDisplay::fbSelfTest(uint32_t pat) {
  using namespace displaycore;
  (void)pat;
  fillFbPattern(fb);
  fbBarrier();

  const uint64_t len = fbMap ? static_cast<uint64_t>(fbMap->getLength()) : 0ull;
  const uint64_t phys = fbMap ? static_cast<uint64_t>(fbMap->getPhysicalAddress()) : 0ull;
  const bool lenOk = len >= kSize;
  const bool physOk = phys == kSplashBase;

  const uint32_t wr = fbPatternChecksum(fb.order);                        // wr_sum
  const uint32_t rd = lenOk ? fnv1aBytes(fb.px, kSize) : 0u;              // rd_sum
  const bool strideOk = lenOk && fbStrideOk(fb.px, kSize, fb.order);

  uint32_t v2 = 0;
  IODeviceMemory *mem2 = IODeviceMemory::withRange(kSplashBase, kSize);
  if (mem2) {
    IOMemoryMap *view2 = mem2->map(kIOMapInhibitCache);
    mem2->release();
    if (view2) {
      if (view2->getLength() >= kSize)
        v2 = fnv1aBytes(reinterpret_cast<const uint8_t *>(view2->getVirtualAddress()), kSize);
      view2->release();
    }
  }

  const bool match = lenOk && physOk && rd == wr && v2 == wr;
  setProperty("fbtest-wr-sum", static_cast<unsigned long long>(wr), 32);
  setProperty("fbtest-rd-sum", static_cast<unsigned long long>(rd), 32);
  setProperty("fbtest-view2-sum", static_cast<unsigned long long>(v2), 32);
  setProperty("fbtest-ok", match && strideOk);
  IOLog("Y35A-DISP: FBTEST len=0x%llx phys=0x%llx wr=%08x rd=%08x v2=%08x match=%d stride_ok=%d\n",
        static_cast<unsigned long long>(len), static_cast<unsigned long long>(phys), wr, rd, v2,
        match ? 1 : 0, strideOk ? 1 : 0);
}

void NativeDisplay::stop(IOService *provider) {
  if (gNativeDisplay == this) gNativeDisplay = nullptr;
  // Quiesce VSync first: no re-arm after this, and no tick still running.
  if (gate) {
    IOLockLock(gate);
    vsyncStopping = true;
    for (uint32_t i = 0; i < kMaxDisplayClients; i++) {
      if (clients[i]) clients[i]->vsyncEnabled = false;
    }
    IOLockUnlock(gate);
  }
  if (vsyncTimer) {
    vsyncTimer->cancelTimeout();
    vsyncTimer->disable();
    if (vsyncLoop) vsyncLoop->removeEventSource(vsyncTimer);
    vsyncTimer->release();
    vsyncTimer = nullptr;
  }
  if (vsyncLoop) { vsyncLoop->release(); vsyncLoop = nullptr; }
  setSurfaceResolver(nullptr, nullptr);
  IOService::stop(provider);
}

IOReturn NativeDisplay::setSurfaceResolver(displaycore::SurfaceResolverFn fn,
                                           void *ctx) {
  if (!gate) return kIOReturnNotReady;
  IOLockLock(gate);
  session.resolver.fn = fn;
  session.resolver.ctx = fn ? ctx : nullptr;
  IOLockUnlock(gate);
  return kIOReturnSuccess;
}

extern "C" IOReturn native_display_set_surface_resolver(
    displaycore::SurfaceResolverFn fn, void *ctx) {
  NativeDisplay *d = gNativeDisplay;
  return d ? d->setSurfaceResolver(fn, ctx) : kIOReturnNotReady;
}

bool NativeDisplay::touchSuspended() {
  if (!gate) return false;
  IOLockLock(gate);
  uint64_t blDswNs = 0;
  absolutetime_to_nanoseconds(mach_absolute_time(), &blDswNs);
  const bool suspended = session.blDsw.touchSuspended(blDswNs / 1000000ull);
  IOLockUnlock(gate);
  return suspended;
}

extern "C" int native_display_touch_suspended(void) {
  NativeDisplay *d = gNativeDisplay;
  return d && d->touchSuspended() ? 1 : 0;
}

void NativeDisplay::free() {
  // Defensive: stop() normally released these already.
  if (vsyncTimer) {
    vsyncTimer->cancelTimeout();
    if (vsyncLoop) vsyncLoop->removeEventSource(vsyncTimer);
    vsyncTimer->release();
    vsyncTimer = nullptr;
  }
  if (vsyncLoop) { vsyncLoop->release(); vsyncLoop = nullptr; }
  if (fbMap) { fbMap->release(); fbMap = nullptr; }
  fb.px = nullptr;
  if (gate) { IOLockFree(gate); gate = nullptr; }
  if (defaultSurfInitLock) { IOLockFree(defaultSurfInitLock); defaultSurfInitLock = nullptr; }
  IOService::free();
}

IOReturn NativeDisplay::newUserClient(task_t owningTask, void *securityID,
                                      UInt32 type, IOUserClient **handler) {
  if (!handler || !gate) return kIOReturnBadArgument;
  // Shared, concurrent clients: QuartzCore opens several IOMobileFramebuffer
  // user-client handles (WindowServer AppleDisplay, IOMFBDisplay display links).
  IOMobileFramebufferUserClient *uc = new IOMobileFramebufferUserClient;
  IOReturn rc = kIOReturnSuccess;
  if (!uc || !uc->initWithTask(owningTask, securityID, type) || !uc->attach(this) ||
      !uc->start(this)) {
    if (uc) { uc->detach(this); uc->release(); uc = nullptr; }
    rc = kIOReturnNoMemory;
  }
  uint32_t active = 0;
  if (rc == kIOReturnSuccess) {
    uc->clientTask = owningTask;
    IOLockLock(gate);
    uint32_t slot = kMaxDisplayClients;
    for (uint32_t i = 0; i < kMaxDisplayClients; i++) {
      if (!clients[i]) { slot = i; break; }
    }
    // activeClients always counts the open client; clients[] only feeds VSync
    // delivery, so a full table degrades to "no VSync for this client".
    if (slot < kMaxDisplayClients) clients[slot] = uc;
    active = ++activeClients;
    IOLockUnlock(gate);
    *handler = uc;
  }
  const int pid = owningTask ? proc_selfpid() : -1;
  IOLog("Y35A-DISP: newUserClient type=%u active=%u pid=%d rc=0x%x\n", uint32_t(type), active,
        pid, uint32_t(rc));
  return rc;
}

void NativeDisplay::clientGone(IOMobileFramebufferUserClient *uc) {
  if (!gate) return;
  IOLockLock(gate);
  bool found = false;
  for (uint32_t i = 0; i < kMaxDisplayClients; i++) {
    if (clients[i] == uc) { clients[i] = nullptr; found = true; }
  }
  if (uc) {
    uc->vsyncEnabled = false;
    uc->notifPort = MACH_PORT_NULL;
  }
  // Count only clients that were actually opened through newUserClient.
  if (uc && activeClients) activeClients--;
  // A client that closes or dies mid-swap must not leave the shared Session
  // owned: the other connections' SwapBegin would fail with ErrState for good.
  if (activeClients == 0 || (uc && session.activeOwner == uc)) session.swapCancel();
  const uint32_t active = activeClients;  // copy under gate; IOLog after unlock
  IOLockUnlock(gate);
  if (__atomic_add_fetch(&gCloseLog, 1, __ATOMIC_RELAXED) <= 12)
    IOLog("Y35A-DISP: clientClose active=%u pid=%d\n", active, proc_selfpid());
  (void)found;
}

void NativeDisplay::setVsync(IOMobileFramebufferUserClient *uc, bool enable, mach_port_t port,
                             uint64_t callback, uint64_t refcon) {
  if (!gate || !uc) return;
  bool arm = false;
  IOLockLock(gate);
  if (enable && !vsyncStopping) {
    uc->setVsyncAsyncRef(port, callback, refcon);
    uc->vsyncEnabled = true;
    arm = vsyncHz != 0;
  } else {
    uc->vsyncEnabled = false;
  }
  const uint64_t lastFireAbs = vsyncLastFireAbs;
  const bool fastWake = vsyncFastWake;
  IOLockUnlock(gate);
  if (vsyncEnableLog < 3) {
    vsyncEnableLog++;
    IOLog("Y35A-DISP: vsync enable=%u hz=%u period_ms=%u cb=0x%llx\n", enable ? 1u : 0u, vsyncHz,
          vsyncPeriodMs, static_cast<unsigned long long>(callback));
  }
  if (arm && vsyncTimer) {
    uint64_t elapsedMs = ~uint64_t(0);
    if (lastFireAbs) {
      const uint64_t nowAbs = mach_absolute_time();
      if (nowAbs > lastFireAbs) {
        uint64_t ns = 0;
        absolutetime_to_nanoseconds(nowAbs - lastFireAbs, &ns);
        elapsedMs = ns / 1000000ull;
      } else {
        elapsedMs = 0;
      }
    }
    const uint32_t armMs = displaycore::decideVsyncArmMs(elapsedMs, vsyncPeriodMs, fastWake);
    vsyncTimer->setTimeoutMS(armMs);
  }
  if (gapTrace) {
    const uint64_t now = mach_absolute_time();
    if (enable) {
      __atomic_store_n(&gtSetEn, now, __ATOMIC_RELAXED);
      __atomic_add_fetch(&gtNEn, 1u, __ATOMIC_RELAXED);
    } else {
      __atomic_store_n(&gtSetDis, now, __ATOMIC_RELAXED);
      __atomic_add_fetch(&gtNDis, 1u, __ATOMIC_RELAXED);
    }
  }
}

void NativeDisplay::onVsyncTimer(OSObject *owner, IOTimerEventSource *) {
  NativeDisplay *self = OSDynamicCast(NativeDisplay, owner);
  if (self) self->vsyncTick();
}

void NativeDisplay::vsyncTick() {
  if (!gate) return;
  struct Snap {
    IOMobileFramebufferUserClient *uc;
    OSAsyncReference64 ref;
  } snap[kMaxDisplayClients];
  uint32_t n = 0;
  bool rearm = false;
  uint64_t cnt = 0;
  IOLockLock(gate);
  vsyncLastFireAbs = mach_absolute_time();
  const uint32_t hz = vsyncHz ? vsyncHz : displaycore::kVsyncHzDefault;
  if (!vsyncStopping) {
    for (uint32_t i = 0; i < kMaxDisplayClients; i++) {
      IOMobileFramebufferUserClient *uc = clients[i];
      if (!uc || !uc->vsyncEnabled || uc->notifPort == MACH_PORT_NULL) continue;
      // Retain under gate: clientClose removes the slot under gate before the
      // client's last release, so this pins a live object across the unlock.
      uc->retain();
      snap[n].uc = uc;
      for (uint32_t k = 0; k < kOSAsyncRef64Count; k++) snap[n].ref[k] = uc->vsyncAsyncRef[k];
      n++;
      rearm = true;
    }
    if (n) cnt = ++vsyncCount;
    // Keep ticking while any client is enabled (including a full snapshot).
    rearm = rearm && vsyncHz != 0;
  }
  IOLockUnlock(gate);

  if (n) {
    const uint64_t ts = mach_absolute_time();
    const uint64_t periodNs = (1000000000ULL + hz / 2u) / hz;
    uint64_t periodTicks = 0;
    nanoseconds_to_absolutetime(periodNs, &periodTicks);
    if (periodTicks == 0) periodTicks = 1;
    // IOMFB reassembles each low/high pair as a single 64-bit value.
    io_user_reference_t args[6] = {
        uint32_t(cnt), uint32_t(cnt >> 32),
        uint32_t(ts), uint32_t(ts >> 32),
        uint32_t(periodTicks), uint32_t(periodTicks >> 32)};
    uint32_t lastRc = 0;
    for (uint32_t i = 0; i < n; i++) {
      const IOReturn rc = snap[i].uc->sendVsyncAsync(snap[i].ref, args, 6);
      lastRc = uint32_t(rc);
      IOLockLock(gate);
      const uint32_t logN = vsyncSentLog < 3 ? vsyncSentLog++ : 3;
      IOLockUnlock(gate);
      if (logN < 3) IOLog("Y35A-DISP: vsync sent n=%u rc=0x%x\n", uint32_t(cnt), uint32_t(rc));
      snap[i].uc->release();
    }
    // W75-1: delivery proof past the first three ticks. The first-3 lines above
    // show the timer fires during bring-up; this sparse sample shows it is
    // still firing after client churn (one line per 2048 delivered ticks, about
    // one line per 34 seconds at 60 Hz, so the console ring keeps room for the
    // late y35a_sb_dump lines).
    if ((cnt & 2047u) == 0)
      IOLog("Y35A-DISP: vsync tick cnt=%llu n=%u rc=0x%x\n",
            static_cast<unsigned long long>(cnt), n, lastRc);
    if (gapTrace) {
      __atomic_store_n(&gtTick, ts, __ATOMIC_RELAXED);
      __atomic_add_fetch(&gtNTick, 1u, __ATOMIC_RELAXED);
    }
  }
  if (rearm && vsyncTimer) vsyncTimer->setTimeoutMS(vsyncPeriodMs);
}

// Index of a traced selector in gBBDispatchLog, -1 when it is not traced.
int bbDispatchSlot(uint32_t sel) {
  if (sel == displaycore::kSelGetLayerDefaultSurface) return 0;
  if (sel == displaycore::kSelGetDisplaySize) return 1;
  if (sel == displaycore::kSelSetCanvasSize) return 2;
  return -1;
}

IOReturn NativeDisplay::dispatchCall(const displaycore::Call &call) {
  if (!gate || !fb.px) return kIOReturnNotReady;
  // Bounded backboardd trace; consumes a line only for a traced selector of
  // pid 36 and only while that selector's budget lasts.
  const int bbSlot = bbDispatchSlot(call.sel);
  const bool bbWanted =
      bbSlot >= 0 && proc_selfpid() == kBBPid &&
      __atomic_fetch_add(&gBBDispatchLog[bbSlot], 1, __ATOMIC_RELAXED) < kBBDispatchLogBudget;
  // M7 v40: accepted non-swap calls by pid 36, bounded by kBBNonSwapSelBudget.
  // The line is printed only when the call succeeds; a counted call that is
  // then rejected leaves its number unused.
  const bool bbNonSwapWanted =
      call.sel != displaycore::kSelSwapBegin && call.sel != displaycore::kSelSwapEnd &&
      proc_selfpid() == kBBPid &&
      __atomic_fetch_add(&gBBNonSwapSel, 1, __ATOMIC_RELAXED) < kBBNonSwapSelBudget;
  // M7 v48: every call SpringBoard makes, bounded. The point is to find out
  // whether it calls anything at all between open and close.
  const bool sbWanted =
      proc_selfpid() == kSBPid &&
      __atomic_fetch_add(&gSBTraceCount, 1, __ATOMIC_RELAXED) < kSBTraceBudget;
  // Scalar capacity as handed in; dispatch turns nOut into the produced count.
  const uint32_t bbInCap = call.nIn;
  const uint32_t bbOutCap = call.nOut ? *call.nOut : 0;
  const bool isDefSurf = call.sel == displaycore::kSelGetLayerDefaultSurface;
  // Lazy kernel-owned default surface. Created under defaultSurfInitLock
  // only, NEVER under gate (IOSurface takes its own gate; lock order is
  // display gate -> IOSurface gate for SwapEnd resolution).
  if (isDefSurf && defaultSurfaceId == 0 && defaultSurfInitLock) {
    IOLockLock(defaultSurfInitLock);
    if (defaultSurfaceId == 0 && &qcom_iosurface_create_kernel != nullptr) {
      uint32_t id = 0;
      uint32_t cw, ch;
      displaycore::canvasDimsForMode(session.canvasMode, cw, ch);
      if (qcom_iosurface_create_kernel(cw, ch, 'BGRA', &id) == 0 && id != 0)
        defaultSurfaceId = id;
    }
    IOLockUnlock(defaultSurfInitLock);
  }
  // M7 v48: SwapWait must actually wait. kern_SwapWait (16G102
  // 0x1840c355c) is a synchronous IOConnectCallScalarMethod with inputs
  // {swapId, timeout, flags}; the client blocks until that frame has been
  // consumed by a vsync. The previous default branch answered Ok at once,
  // so SpringBoard's IsMainDisplay -> SwapWait -> Notifications probe saw a
  // "completed" wait for a frame it never submitted, concluded the display
  // stack was unusable and closed the client. Snapshot the vsync clock under
  // the gate, then sleep outside it until the clock advances or the timeout
  // expires. See the argument layout note below for what in[0..2] really are.
  //
  // Argument layout, read off kern_SwapWaitWithTimeout (16G102 0x1840c35cc):
  //   in[0] = swapId (w1), in[1] = flags (w2), in[2] = timeout already an
  //   integer (d0 scaled then fcvtzu). The earlier reading of in[1] as a
  //   seconds double was wrong; the device trace shows SpringBoard passing
  //   {0, 0x80000003, 0}: swapId 0, flags 3|0x80000000, timeout 0.
  //
  // swapId 0 is the documented "no pending swap" case: virt_SwapWait hardcodes
  // a 0.0 timeout for it, and waiting for a frame that was never submitted can
  // never complete. Answer it at once instead of burning the budget.
  const bool isSwapWait = call.sel == displaycore::kSelSwapWait;
  bool swapWaitTrivial = false;
  uint64_t waitStartVsync = 0;
  uint64_t swapIdIn = 0;
  uint32_t waitTimeoutMs = 0;
  if (isSwapWait) {
    swapIdIn = call.nIn > 0 && call.in ? call.in[0] : 0;
    const uint64_t tRaw = call.nIn > 2 && call.in ? call.in[2] : 0;
    swapWaitTrivial = (swapIdIn == 0);
    // Integer timeout straight from the wire. The framework hands it over in
    // the unit d1 scales to (microseconds); convert to ms with a plain integer
    // divide, clamp to [1 ms, 500 ms]. No floating point anywhere: the XNU
    // link has no libgcc soft-float helpers.
    uint64_t ms = tRaw / 1000ull;
    if (ms < 1) ms = 1;
    if (ms > 500) ms = 500;
    waitTimeoutMs = static_cast<uint32_t>(ms);
  }
  IOLockLock(gate);
  if (isSwapWait) waitStartVsync = vsyncCount;  // snapshot under the gate
  session.defaultSurface = defaultSurfaceId;
  native_display_last_selector = call.sel;
  const uint32_t before = session.swaps;
  const uint32_t rejBefore = session.rejected;
  const uint32_t dropsBefore = session.dropped;
  const bool holding = session.heldBlits < session.holdBlits;
  const uint64_t entryTicks =
      call.sel == displaycore::kSelSwapEnd ? mach_absolute_time() : 0ull;
  // externalMethod may still be running while clientClose clears `owner`. If
  // clientGone has already reclaimed, a SwapBegin that arrives late must not
  // hand the swap to the closed client again.
  const bool closedCaller =
      call.sel == displaycore::kSelSwapBegin && call.caller &&
      !static_cast<const IOMobileFramebufferUserClient *>(call.caller)->owner;
  if (closedCaller) ++session.rejected;
  const uint32_t rc = closedCaller ? uint32_t(displaycore::ErrState)
                                   : displaycore::dispatch(session, &fb, call);
  // W36B-2: the SwapEnd blit above wrote the write-combined FB; fence it before
  // the gate is released and the swap is reported complete to userspace.
  if (call.sel == displaycore::kSelSwapEnd) {
    __asm__ volatile("dsb sy" ::: "memory");
  }
  // v143: default-off backlight-PWM RO + lock/wake bridge. Both arms are a
  // no-op while session.blDsw.enabled is false (the default), so rc and
  // every session field touched above are unaffected either way. Selector
  // 12 (RequestPowerChange)'s own reply is untouched: it still falls into
  // dispatch()'s default: case and still does produce(c,0); return Ok;.
  if (session.blDsw.enabled) {
    uint64_t blDswNs = 0;
    absolutetime_to_nanoseconds(mach_absolute_time(), &blDswNs);
    const uint64_t blDswNowMs = blDswNs / 1000000ull;
    if (call.sel == displaycore::kSelRequestPowerChange && call.nIn >= 1 && call.in) {
      (void)session.blDsw.onRequestPowerChange(uint32_t(call.in[0]), blDswNowMs);
    } else if (call.sel == displaycore::kSelSwapEnd && rc == displaycore::Ok &&
               session.swaps != before) {
      (void)session.blDsw.onFrameComposited(blDswNowMs);
    }
  }
  // W36B-2: kernel clock sampled at SwapEnd, to compare against the userspace
  // hdr0 step (0x1115f311) with real elapsed kernel time.
  const uint64_t ktime = call.sel == displaycore::kSelSwapEnd ? mach_absolute_time() : 0ull;
  if (session.swaps != before && !native_display_tmark_e6) native_display_tmark_e6 = 1;
  native_display_swaps = session.swaps;
  native_display_rejects = session.rejected;
  native_display_dropped_layers = session.dropped;
  // copy log fields under gate; IOLog only after unlock
  const uint32_t swaps = session.swaps, dropped = session.dropped;
  const uint32_t layers = session.lastSwapLayers;
  displaycore::Session::TimingSnapshot perfSnap = {};
  bool havePerf = false;
  if (call.sel == displaycore::kSelSwapEnd && swaps != before && layers > 0) {
    uint64_t entryNs = 0, exitNs = 0;
    absolutetime_to_nanoseconds(entryTicks, &entryNs);
    absolutetime_to_nanoseconds(ktime, &exitNs);
    session.perfStats.record(entryNs, exitNs);
    havePerf = session.perfStats.takeIf(10u, perfSnap);
  }
  const bool isSwapBegin = call.sel == displaycore::kSelSwapBegin;
  const uint32_t id0 = session.lastSwapIds[0], id1 = session.lastSwapIds[1],
                 id2 = session.lastSwapIds[2];
  const uint32_t defId = session.defaultSurface;
  const bool isSwapEnd = call.sel == displaycore::kSelSwapEnd;
  const bool isSwapCall = call.sel == displaycore::kSelSwapBegin || isSwapEnd;
  const uint32_t swapN = isSwapEnd ? gSwapLog++ : 0;
  const bool rejected = rc != displaycore::Ok || session.rejected != rejBefore;
  const uint32_t rejN = rejected ? gRejLog++ : 0;
  const uint32_t why = session.lastWhy, maskExtra = session.lastMaskExtra,
                 skipInv = session.lastSkippedInvalid;
  // M7 v62: cause of a layer-less frame (mask as received, struct+0xcc, the
  // layers corroborated as null-surface) and the two running counters.
  const uint32_t maskIn = session.lastMaskIn, maskHi = session.lastMaskHi,
                 nullPath = session.lastNullPath;
  const uint32_t emptyFrames = session.emptyMaskFrames,
                 dropAllFrames = session.droppedAllFrames;
  // M7 v62: skipped layers whose +0xcc bit is clear. 0 on every well-behaved
  // frame (see skippedNotOnNull in DisplayCore.h); any other value refutes the
  // per-layer exclusion between the mask and the null-surface write.
  const uint32_t nonNull = session.lastSkippedNotOnNull;
  // W35B-2 BlitStat telemetry: copy under gate, IOLog only after unlock.
  const bool blitValid = session.lastBlitValid;
  const uint32_t blitSid = session.lastBlitSid;
  const uint32_t bnz = session.lastBlitStat.nz,
                 bsum = session.lastBlitStat.sum,
                 bpx0 = session.lastBlitStat.px0,
                 bpxQ1 = session.lastBlitStat.pxQ1,
                 bpxMid = session.lastBlitStat.pxMid;
  // A shape rejection can bypass swapEndFrame and leave the last sample set.
  const bool fullValid = isSwapEnd && swaps != before && session.lastFullValid;
  const bool traceCanvas = isSwapEnd && swaps != before && blitValid && session.traceTicks;
  const uint64_t canvasTicks = session.lastCanvasTicks, scanTicks = session.lastScanTicks;
  // A timer firing after unlock belongs to a later interval.
  const uint64_t lastFire = vsyncLastFireAbs;
  const uint32_t fullNz = session.lastFullNz, firstX = session.lastFirstX,
                 firstY = session.lastFirstY;
  // W37B-2: bbox/first/4-sample box of swap 1 and 10, copied under the gate.
  const displaycore::BlitBox box = session.lastBox;
  // Sample only complete wire frames, after the barrier and before unlock.
  FbPxProbe probe = {};
  static char thumb[18][33];  // Only the first successful probe at the exact target writes.
  static char lumaThumb[18][33];
  static char hiThumb[64][109];   // 36x64 upright portrait RGB444 hex (~7.6 KB)
  static char cropThumb[28][133]; // 44x28 upright crop of top icons (x=140..570, y=80..350)
  static uint8_t lumaLo = 0, lumaHi = 0;
  char last420[144];
  char lastBgra[144];
  last420[0] = 0;
  lastBgra[0] = 0;
  const bool reportLate =
      isSwapEnd && swaps != before &&
      (swaps == 15 || swaps == 60 || swaps == 90 || swaps % 150 == 0);
  if (reportLate) {
    native_iosurface_copy420(session.resolver.ctx, last420);
    native_iosurface_copy_bgra(session.resolver.ctx, lastBgra);
  }
  if (probeFrom && probeLines < 2 && isSwapEnd && !rejected && swaps != before &&
      swaps >= probeFrom && (!probeLines || uint32_t(swaps - probeLast) >= 60) &&
      !holding && layers && blitValid && !why && !skipInv && dropped == dropsBefore &&
      sampleFb(fb, probeFull, probeLines, probe)) {
    if (swaps == probeFrom) {
      for (unsigned y = 0; y < 18; ++y) {
        for (unsigned x = 0; x < 32; ++x) {
          const uint32_t c = rgbaAt(fb, 40 * y + 20, fb.h - 1 - (40 * x + 20));
          const unsigned rgb = (c >> 26 & 48) | (c >> 20 & 12) | (c >> 14 & 3);
          thumb[y][x] = "ABCDEFGHIJKLMNOPQRSTUVWXYZabcdefghijklmnopqrstuvwxyz0123456789+/"[rgb];
        }
        thumb[y][32] = '\0';
      }
      static const char kHex[] = "0123456789abcdef";
      for (unsigned row = 0; row < 64; ++row) {
        const uint32_t fy = 20 * row + 10;  // lk2nd fb row 0 is top of upright panel
        for (unsigned col = 0; col < 36; ++col) {
          const uint32_t c = rgbaAt(fb, 20 * col + 10, fy);
          hiThumb[row][col * 3 + 0] = kHex[(c >> 28) & 0xfu];
          hiThumb[row][col * 3 + 1] = kHex[(c >> 20) & 0xfu];
          hiThumb[row][col * 3 + 2] = kHex[(c >> 12) & 0xfu];
        }
        hiThumb[row][108] = '\0';
      }
      for (unsigned row = 0; row < 28; ++row) {
        const uint32_t fy = 80u + 10u * row;
        for (unsigned col = 0; col < 44; ++col) {
          const uint32_t c = rgbaAt(fb, 140u + 10u * col, fy);
          cropThumb[row][col * 3 + 0] = kHex[(c >> 28) & 0xfu];
          cropThumb[row][col * 3 + 1] = kHex[(c >> 20) & 0xfu];
          cropThumb[row][col * 3 + 2] = kHex[(c >> 12) & 0xfu];
        }
        cropThumb[row][132] = '\0';
      }
    }
    {
      uint8_t luma[18][32];
      for (unsigned y = 0; y < 18; ++y) {
        for (unsigned x = 0; x < 32; ++x) {
          const uint32_t c = rgbaAt(fb, 40 * y + 20, fb.h - 1 - (40 * x + 20));
          const uint32_t r = (c >> 24) & 0xffu;
          const uint32_t g = (c >> 16) & 0xffu;
          const uint32_t b = (c >> 8) & 0xffu;
          luma[y][x] = uint8_t((r * 3u + g * 6u + b) / 10u);
        }
      }
      displaycore::encodeLumaThumb(luma, lumaThumb, &lumaLo, &lumaHi);
    }
    probeLast = swaps;
    ++probeLines;
  }
  // W34B-2: raw SwapEnd words, each read ONCE (bounded: first 8 SwapEnds,
  // every 256th, first 16 rejected SwapEnds).
  const bool rawWanted = isSwapEnd && call.st &&
                         call.stBytes >= displaycore::kSwapEndStructBytes &&
                         (swapN < 8 || (swapN & 0xff) == 0 ||
                          (rejected && rejN < 16));
  uint32_t rw[40] = {0};
  // W36B-2: hdr0..3 (struct bytes 0x00..0x0f, userspace-owned timestamps),
  // each read ONCE under the gate, also on traced frames without a full scan.
  uint32_t hdr[4] = {0, 0, 0, 0};
  if ((fullValid || traceCanvas) && call.st &&
      call.stBytes >= displaycore::kSwapEndStructBytes) {
    const uint8_t *hp = static_cast<const uint8_t *>(call.st);
    for (uint32_t i = 0; i < 4; i++) hdr[i] = displaycore::rd32(hp, 4 * i);
  }
  if (rawWanted) {
    using namespace displaycore;
    const uint8_t *sp = static_cast<const uint8_t *>(call.st);
    uint32_t k = 0;
    rw[k++] = rd32(sp, kOffSwapId);
    rw[k++] = rd32(sp, kOffEnableMask); rw[k++] = rd32(sp, 0xcc);
    for (uint32_t i = 0; i < 3; i++) rw[k++] = rd32(sp, kOffValid + 4 * i);
    for (uint32_t i = 0; i < 3; i++) rw[k++] = rd32(sp, kOffSurfaceIds + 4 * i);
    for (uint32_t i = 0; i < 3; i++) rw[k++] = rd32(sp, kOffTransform + 4 * i);
    for (uint32_t i = 0; i < 4; i++) rw[k++] = rd32(sp, kOffDstRects + 4 * i);
    for (uint32_t i = 0; i < 4; i++) rw[k++] = rd32(sp, kOffSrcRects + 4 * i);
    for (uint32_t i = 0; i < 4; i++) rw[k++] = rd32(sp, 4 * i);
    for (uint32_t i = 0; i < 3; i++) rw[k++] = rd32(sp, 0x8c + 4 * i);
  }
  // M7 v39: the two scalar inputs and outputs of a traced pid 36 call, read
  // under the gate and only as far as the caller's arrays and the produced
  // count allow.
  uint64_t bbIn[2] = {0, 0}, bbOut[2] = {0, 0};
  if (bbWanted) {
    const uint32_t produced = call.nOut ? *call.nOut : 0;
    for (uint32_t i = 0; i < 2; i++) {
      if (call.in && i < bbInCap && i < kBBScalarWordsMax) bbIn[i] = call.in[i];
      if (call.out && i < bbOutCap && i < produced && i < kBBScalarWordsMax)
        bbOut[i] = call.out[i];
    }
  }
  // M7 v40: one-time dump of the non-zero words of the first empty SwapEnd
  // input. Each word is read only while its byte offset lies inside the
  // structure the caller declared, so no read leaves the input buffer.
  bool swapNzWanted = false;
  uint32_t swapNzId = 0, swapNzCount = 0;
  uint32_t swapNzPair[kSwapEndNzPairs] = {0};
  uint32_t swapNzWord[kSwapEndNzPairs] = {0};
  if (isSwapEnd && gSwapEndNzDumped < kSwapEndNzDumps && why == 2 &&
      layers == 0 && call.st) {
    using namespace displaycore;
    ++gSwapEndNzDumped;
    swapNzWanted = true;
    const uint8_t *zp = static_cast<const uint8_t *>(call.st);
    swapNzId = rd32(zp, kOffSwapId);
    for (uint32_t off = 0; off < kSwapEndNzWords * 4 && off + 4 <= call.stBytes; off += 4) {
      const uint32_t v = rd32(zp, off);
      if (v == 0 || swapNzCount == kSwapEndNzPairs) continue;
      swapNzPair[swapNzCount] = off;
      swapNzWord[swapNzCount] = v;
      ++swapNzCount;
    }
  }
  // M7 v40: the first two scalar inputs of an accepted non-swap call by
  // pid 36, guarded by the caller's input count as the bb line is.
  uint64_t bkokIn[kBBNonSwapWords] = {0, 0};
  if (bbNonSwapWanted) {
    for (uint32_t i = 0; i < kBBNonSwapWords; i++)
      if (call.in && i < bbInCap && i < kBBScalarWordsMax) bkokIn[i] = call.in[i];
  }
  // Finish the one-shot transition before another dispatch or VSync can enter.
  // The resolver has returned. Hardware polls are bounded and need no timer callback.
  const bool doClkRetry = isSwapEnd && swaps != before && swaps == 1 && clkSetRetryPending;
  if (doClkRetry) {
    clkSetRetryPending = false;
    runA53ClkProbeAndSet(0u, clkSetReqL, true);
  }
  IOLockUnlock(gate);
  // M7 v48: the real SwapWait. Sleeping happens here, outside the gate, so the
  // vsync timer can keep running and advance vsyncCount. Wait for one vsync
  // past the snapshot (a frame submitted before this call is consumed by the
  // next tick) or until the timeout. vsyncHz == 0 means no timer is armed; in
  // that case fall back to a single frame period so the caller still observes
  // the synchronous-blocking contract instead of an instant return.
  uint32_t swapWaitResult = 0;  // 0 = satisfied, 1 = timed out
  uint32_t swapWaitSlept = 0;
  uint32_t swapWaitBudget = 0;
  if (isSwapWait && !swapWaitTrivial) {
    const uint32_t periodMs = vsyncPeriodMs ? vsyncPeriodMs : 17u;
    swapWaitBudget = waitTimeoutMs ? waitTimeoutMs : periodMs;
    // The wait is for "swapId's frame has been consumed", not "the vsync clock
    // moved". session.swaps counts completed SwapEnds, so a swapId at or below
    // it is already done and must answer at once. Without this the wait spins
    // to its budget whenever no client holds vsync enabled, because vsyncTick
    // only advances vsyncCount while at least one client is collecting (n > 0):
    // backboardd disables vsync after its bring-up swaps, vsyncCount freezes at
    // 14336, and every later SwapWait burns its whole budget for a frame that
    // was finished long ago.
    const uint32_t swapsDone = swaps;
    const bool alreadyDone = swapIdIn != 0 && swapIdIn <= swapsDone;
    // Lock-free reads on purpose: vsyncCount and swaps are written only under
    // the gate, so plain loads are atomic on arm64 and this loop adds no second
    // IOLockUnlock to dispatchCall (the v41 contract splits the function on the
    // first unlock and forbids another one after it).
    while (!alreadyDone) {
      __atomic_thread_fence(__ATOMIC_ACQUIRE);
      const uint64_t now = vsyncCount;
      if (now != waitStartVsync) break;
      if (swapWaitSlept >= swapWaitBudget) { swapWaitResult = 1; break; }
      IOSleep(1);
      ++swapWaitSlept;
    }
  }
  // Periodic swaps must not eat the W29-1 success-trace budget: their first 3
  // hits log (bring-up signal), hits after that are free. RMW outside the gate.
  const bool swapPastBudget =
      isSwapCall && __atomic_add_fetch(&gOkSwapLog, 1, __ATOMIC_RELAXED) > 3;
  const int pid = proc_selfpid();  // after unlock: simple current-task read
  if (isSwapWait && __atomic_add_fetch(&gSwapWaitLog, 1, __ATOMIC_RELAXED) <= 12)
    IOLog("Y35A-DISP: swapwait trivial=%u start=%llu slept=%u budget=%u rc=%u pid=%d\n",
          swapWaitTrivial ? 1u : 0u,
          static_cast<unsigned long long>(waitStartVsync), swapWaitSlept, swapWaitBudget,
          swapWaitResult, pid);
  if (bbWanted)
    IOLog("Y35A-DISP: bb sel=%u in=%llu,%llu out=%llu,%llu rc=0x%x pid=%d\n", call.sel,
          static_cast<unsigned long long>(bbIn[0]), static_cast<unsigned long long>(bbIn[1]),
          static_cast<unsigned long long>(bbOut[0]), static_cast<unsigned long long>(bbOut[1]),
          rc, pid);
  if (bbNonSwapWanted && rc == displaycore::Ok)
    IOLog("Y35A-DISP: bbok sel=%u in=%llu,%llu rc=0x%x pid=%d\n", call.sel,
          static_cast<unsigned long long>(bkokIn[0]),
          static_cast<unsigned long long>(bkokIn[1]), rc, pid);
  // M7 v48: every call SpringBoard makes, accepted or not. If this prints
  // nothing at all the client closed without ever reaching dispatch, which
  // moves the suspect to newUserClient's return path.
  if (sbWanted)
    IOLog("Y35A-DISP: sb sel=%u nIn=%u st=%u so=%u rc=0x%x pid=%d in=%llx,%llx,%llx\n", call.sel,
          call.nIn, call.stBytes, call.nOut ? uint32_t(*call.nOut) : 0u, rc, pid,
          static_cast<unsigned long long>(call.nIn > 0 && call.in ? call.in[0] : 0),
          static_cast<unsigned long long>(call.nIn > 1 && call.in ? call.in[1] : 0),
          static_cast<unsigned long long>(call.nIn > 2 && call.in ? call.in[2] : 0));
  const uint64_t in0 = call.nIn > 0 && call.in ? call.in[0] : 0;
  const uint64_t in1 = call.nIn > 1 && call.in ? call.in[1] : 0;
  if (isDefSurf)
    IOLog("Y35A-DISP: GetLayerDefaultSurface in0=%llu in1=%llu id=%u\n",
          static_cast<unsigned long long>(in0), static_cast<unsigned long long>(in1), defId);
  // W75-1: by default log every layered frame and sample empty calls.
  const bool sampleSwap = swapN < 5 || swapN == 9 || swapN == 14 ||
                          swapN == 19 || swapN % 30 == 0;
  // Rejections must not consume the first five completed swaps.
  const bool earlySwap = swapN < 5 || (swaps != before && swaps <= 5);
  // Empty-mask bookkeeping stays sparse. Only new drops flag this call.
  const bool emptyMask = why == 2 && layers == 0 && maskIn == 0;
  const bool swapError = rejected || dropped != dropsBefore || maskExtra || skipInv ||
                         nonNull || (why && !emptyMask);
  const bool logSwap = gDispQuiet ? (earlySwap || swapError || (emptyMask && sampleSwap))
                                  : (layers > 0 || sampleSwap);
  if (isSwapEnd && logSwap)
    IOLog("Y35A-DISP: SwapEnd swaps=%u layers=%u ids=%u,%u,%u rc=%u dropped=%u why=%u "
          "maskExtra=%x skip=%u nonNull=%u\n",
          swaps, layers, id0, id1, id2, rc, dropped, why, maskExtra, skipInv, nonNull);
  // M7 v62: the layer-less SwapEnd split by cause, one grep-able line on the
  // SurfCreate sparse gate. maskIn is the enable mask as it arrived (f.mask has
  // the dropped layers' bits cleared, so it cannot tell the two cases apart),
  // maskHi is struct+0xcc and null the layers whose bit is set in BOTH words,
  // which only the 8-byte null-surface write at 1840c2c44 produces; empty and
  // dropAll are the per-session counts of maskIn == 0 and maskIn != 0 with no
  // layer left. Telemetry only: nothing here feeds back into rc.
  if (isSwapEnd && layers == 0 &&
      (swapN < 5 || swapN == 9 || swapN == 14 || swapN == 19 || swapN % 30 == 0))
    IOLog("Y35A-DISP: SwapEndZero swaps=%u why=%u maskIn=%08x maskHi=%08x null=%u "
          "empty=%u dropAll=%u\n",
          swaps, why, maskIn, maskHi, nullPath, emptyFrames, dropAllFrames);
  const bool logBlit = isSwapEnd && blitValid && (!gDispQuiet || earlySwap);
  if (logBlit)
    IOLog("Y35A-DISP: BlitStat swap=%u sid=%u nz=%u/1024 sum=%08x px0=%06x "
          "pxQ1=%06x pxMid=%06x\n",
          swaps, blitSid, bnz, bsum, bpx0, bpxQ1, bpxMid);
  if (probe.n)
    IOLog("Y35A-DISP: FbPxProbe swap=%u sid=%u ktime=%08x,%08x order=%s nz=%u/%u "
          "fnv=%08x mid=%08x tl=%08x tr=%08x bl=%08x br=%08x\n",
          swaps, blitSid, uint32_t(ktime >> 32), uint32_t(ktime), probe.bgr ? "BGR" : "RGB",
          probe.nz, probe.n, probe.hash, probe.mid, probe.tl, probe.tr, probe.bl, probe.br);
  if (havePerf)
    IOLog("Y35A-DISP: Perf swap=%u n=%u blitUs=%u/%u/%u gapUs=%u/%u/%u\n",
          swaps, perfSnap.n, perfSnap.blitMinUs, perfSnap.blitAvgUs, perfSnap.blitMaxUs,
          perfSnap.gapMinUs, perfSnap.gapAvgUs, perfSnap.gapMaxUs);
  if (gapTrace) {
    if (isSwapBegin) {
      __atomic_store_n(&gtBegin, mach_absolute_time(), __ATOMIC_RELAXED);
    } else if (isSwapWait) {
      __atomic_add_fetch(&gtWaitUs, uint64_t(swapWaitSlept) * 1000ull, __ATOMIC_RELAXED);
    } else if (isSwapEnd && swaps != before && layers > 0) {
      const uint64_t prev = __atomic_exchange_n(&gtPrevExit, ktime, __ATOMIC_RELAXED);
      const uint64_t dis = __atomic_exchange_n(&gtSetDis, 0ull, __ATOMIC_RELAXED);
      const uint64_t en = __atomic_exchange_n(&gtSetEn, 0ull, __ATOMIC_RELAXED);
      const uint64_t tk = __atomic_exchange_n(&gtTick, 0ull, __ATOMIC_RELAXED);
      const uint64_t bg = __atomic_exchange_n(&gtBegin, 0ull, __ATOMIC_RELAXED);
      const uint64_t wu = __atomic_exchange_n(&gtWaitUs, 0ull, __ATOMIC_RELAXED);
      const uint32_t nDis = __atomic_exchange_n(&gtNDis, 0u, __ATOMIC_RELAXED);
      const uint32_t nEn = __atomic_exchange_n(&gtNEn, 0u, __ATOMIC_RELAXED);
      const uint32_t nTk = __atomic_exchange_n(&gtNTick, 0u, __ATOMIC_RELAXED);
      if (traceCanvas) {
        const uint64_t hdrTime = (uint64_t(hdr[1]) << 32) | hdr[0];
        IOLog("Y35A-DISP: FrameTicks swap=%u hdr=%llu entry=%llu ktime=%llu canvas=%llu scan=%llu fire=%llu\n",
              swaps, static_cast<unsigned long long>(hdrTime),
              static_cast<unsigned long long>(entryTicks), static_cast<unsigned long long>(ktime),
              static_cast<unsigned long long>(canvasTicks), static_cast<unsigned long long>(scanTicks),
              static_cast<unsigned long long>(lastFire));
      }
      if (prev && (swaps % 10u == 0u || swaps <= 5u)) {
        auto deltaUs = [&](uint64_t t) -> uint32_t {
          if (!t || t < prev) return 0u;
          uint64_t ns = 0;
          absolutetime_to_nanoseconds(t - prev, &ns);
          return uint32_t(ns / 1000ull);
        };
        IOLog("Y35A-GAP: sw=%u dis=%u en=%u tick=%u beg=%u end=%u wait=%u nTick=%u nEn=%u nDis=%u\n",
              swaps, deltaUs(dis), deltaUs(en), deltaUs(tk), deltaUs(bg),
              deltaUs(ktime), uint32_t(wu), nTk, nEn, nDis);
      }
    }
  }
  if (probe.n) {
    if (swaps == probeFrom) {
      for (unsigned y = 0; y < 18; ++y) IOLog("FbThumb %u %02u:%s\n", swaps, y, thumb[y]);
      for (unsigned row = 0; row < 64; ++row)
        IOLog("FbHi %u %02u:%s\n", swaps, row, hiThumb[row]);
      for (unsigned row = 0; row < 28; ++row)
        IOLog("FbCrop %u %02u:%s\n", swaps, row, cropThumb[row]);
    }
    IOLog("LumaThumb %u range=%02x..%02x\n", swaps, unsigned(lumaLo), unsigned(lumaHi));
    for (unsigned y = 0; y < 18; ++y) IOLog("LumaThumb %u %02u:%s\n", swaps, y, lumaThumb[y]);
  }
  if (reportLate) {
    IOLog("Y35A-IOSURF: 420last swap=%u %s\n", swaps, last420[0] ? last420 : "none");
    IOLog("Y35A-IOSURF: BgraLast swap=%u %s\n", swaps, lastBgra[0] ? lastBgra : "none");
    if (cpuNs)
      IOLog("Y35A-CPU: est_mhz=%u ns=%llu cycles=%u\n", cpuMhz,
            static_cast<unsigned long long>(cpuNs), cpuCycles);
    if (cpuClkValid)
      IOLog("Y35A-CPUCLK: mode=%08x l=%08x m=%08x n=%08x uctl=%08x cfg=%08x st=%08x cmd=%08x rcfg=%08x\n",
            cpuClkVals[0], cpuClkVals[1], cpuClkVals[2], cpuClkVals[3],
            cpuClkVals[4], cpuClkVals[5], cpuClkVals[6], cpuClkVals[7], cpuClkVals[8]);
  }
  // Clock fields are final once the first accepted SwapEnd releases gate.
  if (doClkRetry || reportLate) {
    if (s2Valid)
      IOLog("Y35A-S2: apid=%d own=0x%08x ee=%u type=%02x sub=%02x st=%02x vr=%02x vs=%02x en=%02x uv=%u err=0x%x\n",
            s2Apid, s2Owner, s2Owner & 7u, s2Regs[0], s2Regs[1], s2Regs[2],
            s2Regs[3], s2Regs[4], s2Regs[5], s2Uv, s2Err);
    if (l3Valid)
      IOLog("Y35A-L3: apid=%d own=0x%08x ee=%u type=%02x sub=%02x st=%02x vr=%02x vs=%02x en=%02x uv=%u err=0x%x\n",
            l3Apid, l3Owner, l3Owner & 7u, l3Regs[0], l3Regs[1], l3Regs[2],
            l3Regs[3], l3Regs[4], l3Regs[5], l3Uv, l3Err);
    if (reportLate && fuseValid)
      IOLog("Y35A-FUSE: ef1=%08x ef2=%08x macc=%08x\n",
            fuseVals[0], fuseVals[1], fuseVals[2]);
    if (clkSetActive) {
      IOLog("Y35A-CLKSET: retry=%u reqL=%u rc=0x%x s2=%02x->%02x l3Uv=%u mhz=%u->%u rcfg=%08x pllSt=%08x\n",
            clkSetRetried ? 1u : 0u, clkSetReqL, clkSetRc, unsigned(clkSetS2Orig),
            unsigned(clkSetS2Now), l3Uv, clkSetMhzBefore, clkSetMhzAfter,
            clkSetRcfgNow, clkSetPllStNow);
      if (clkSetSpmiDiag.valid)
        IOLog("Y35A-CLKSET-SPMI: retry=%u phase=%s step=%u tryNo=%u polls=%u done=%u rawSt32=%08x prevVs=%02x nextVs=%02x hwVs=%02x probeOk=%u unk=%u st1=%02x vregPolls=%u vregMax=%u\n",
              clkSetRetried ? 1u : 0u,
              displaycore::spmiPhaseName(clkSetSpmiDiag.phase),
              clkSetSpmiDiag.step, clkSetSpmiDiag.tryNo, clkSetSpmiDiag.polls,
              clkSetSpmiDiag.done ? 1u : 0u, clkSetSpmiDiag.rawSt32,
              unsigned(clkSetSpmiDiag.prevVs), unsigned(clkSetSpmiDiag.nextVs),
              unsigned(clkSetSpmiDiag.hwVs), clkSetSpmiDiag.probeOk ? 1u : 0u,
              clkSetSpmiDiag.hwVsetUnknown ? 1u : 0u,
              unsigned(clkSetSpmiDiag.st1), clkSetSpmiDiag.vregPolls,
              clkSetVregPollsMax);
    }
  }
  if (reportLate) {
    const unsigned hs = (&native_hid_digitizer_started != nullptr)
                            ? unsigned(native_hid_digitizer_started)
                            : 0xeeu;
    const unsigned hst = (&native_hid_boot_stage != nullptr)
                             ? unsigned(native_hid_boot_stage)
                             : 0xeeu;
    const unsigned hok = (&native_hid_identity_ok != nullptr)
                             ? unsigned(native_hid_identity_ok)
                             : 0xeeu;
    const unsigned herr = (&native_hid_error != nullptr)
                              ? unsigned(native_hid_error)
                              : 0xeeu;
    const unsigned hf = (&native_hid_frames != nullptr)
                            ? unsigned(native_hid_frames)
                            : 0xeeu;
    const unsigned hff = (&native_hid_frame_failures != nullptr)
                             ? unsigned(native_hid_frame_failures)
                             : 0xeeu;
    const unsigned hev = (&native_hid_event_service_started != nullptr)
                             ? unsigned(native_hid_event_service_started)
                             : 0xeeu;
    const unsigned htm = (&native_hid_wire12_tmark != nullptr)
                             ? unsigned(native_hid_wire12_tmark)
                             : 0xeeu;
    const unsigned he = (&native_hid_wire12_events != nullptr)
                            ? unsigned(native_hid_wire12_events)
                            : 0xeeu;
    const unsigned hd = (&native_hid_wire12_drops != nullptr)
                            ? unsigned(native_hid_wire12_drops)
                            : 0xeeu;
    const unsigned bs = (&native_hid_btn_started != nullptr)
                            ? unsigned(native_hid_btn_started)
                            : 0xeeu;
    const unsigned bo = (&native_hid_btn_open != nullptr)
                            ? unsigned(native_hid_btn_open)
                            : 0xeeu;
    const unsigned bp = (&native_hid_btn_presses != nullptr)
                            ? unsigned(native_hid_btn_presses)
                            : 0xeeu;
    const unsigned brc = (&native_hid_btn_last_rc != nullptr)
                             ? unsigned(native_hid_btn_last_rc)
                             : 0xeeu;
    const unsigned bw = (&native_hid_btn_waits != nullptr)
                            ? unsigned(native_hid_btn_waits)
                            : 0xeeu;
    IOLog("Y35A-TOUCH: last swap=%u ds=%u st=%u ok=%u err=0x%x f=%u ff=%u ev=%u tm=%u e=%u d=%u "
          "bs=%u bo=%u bp=%u brc=0x%x bw=%u\n",
          swaps, hs, hst, hok, herr, hf, hff, hev, htm, he, hd, bs, bo, bp, brc, bw);
  }
  /*
   * Per-pid IOSurface create counts. The IOLog ring is a fixed window, so the
   * create lines from SpringBoard's bring-up are gone by capture time; these
   * counters are not. Printed on the same sparse SwapEnd gate as the lines
   * above so a steady-state frame pays nothing.
   */
  if (isSwapEnd && (swapN < 5 || swapN == 9 || swapN == 14 ||
                    swapN == 19 || swapN % 30 == 0)) {
    /* The four counters are declared in the IOSurface driver's extern "C"
     * block; a local extern here would add no symbol and the declaration
     * is already visible through that block in the linked bundle. */
    IOLog("Y35A-DISP: SurfCreate swap=%u total=%u sb=%u bb=%u other=%u\n",
          swaps, (unsigned int)native_iosurface_creates,
          (unsigned int)native_iosurface_creates_sb,
          (unsigned int)native_iosurface_creates_bb,
          (unsigned int)native_iosurface_creates_other);
  }
  // W36B-2: emit only fresh whole-surface results.
  if (fullValid)
    IOLog("Y35A-DISP: BlitFull swap=%u sid=%u fullNz=%u first=%u,%u ktime=%08x,%08x "
          "hdr0..3=%08x,%08x,%08x,%08x\n",
          swaps, blitSid, fullNz, firstX, firstY, uint32_t(ktime >> 32), uint32_t(ktime),
          hdr[0], hdr[1], hdr[2], hdr[3]);
  // W37B-2: bounding box of non-zero pixels, only for swap 1 and swap 10.
  if (logBlit && (swapN == 1 || swapN == 10))
    IOLog("Y35A-DISP: BlitBox swap=%u bbox=%u,%u..%u,%u first=%06x s=%06x,%06x,%06x,%06x\n",
          swapN, box.minX, box.minY, box.maxX, box.maxY, box.firstRgb, box.s[0], box.s[1],
          box.s[2], box.s[3]);
  if (rawWanted) {
    IOLog("Y35A-DISP: SwapEndRaw rc=%u why=%u maskExtra=%08x skip=%u id=%08x mask=%08x,%08x "
          "valid=%08x,%08x,%08x sid=%08x,%08x,%08x xf=%08x,%08x,%08x\n",
          rc, why, maskExtra, skipInv, rw[0], rw[1], rw[2], rw[3], rw[4], rw[5], rw[6], rw[7],
          rw[8], rw[9], rw[10], rw[11]);
    IOLog("Y35A-DISP: SwapEndRaw dst0=%08x,%08x,%08x,%08x src0=%08x,%08x,%08x,%08x "
          "hdr=%08x,%08x,%08x,%08x x8c=%08x,%08x,%08x\n",
          rw[12], rw[13], rw[14], rw[15], rw[16], rw[17], rw[18], rw[19], rw[20], rw[21],
          rw[22], rw[23], rw[24], rw[25], rw[26]);
  }
  // M7 v40: the non-zero words of the first empty SwapEnd input, 8 pairs a
  // line, at most 4 lines; the count line shows a truncated list.
  if (swapNzWanted) {
    IOLog("Y35A-DISP: SwapEndNZ id=%u n=%u shown=%u\n", swapNzId, swapNzCount, swapNzCount);
    for (uint32_t b = 0; b < swapNzCount; b += kSwapEndNzPerLine) {
      char line[kSwapEndNzPerLine * 20 + 1];
      uint32_t pos = 0;
      for (uint32_t k = b; k < b + kSwapEndNzPerLine && k < swapNzCount; k++)
        pos += snprintf(line + pos, sizeof line - pos, k == b ? "%x=%08x" : " %x=%08x",
                        swapNzPair[k], swapNzWord[k]);
      line[pos] = '\0';
      IOLog("Y35A-DISP: SwapEndNZ id=%u %s\n", swapNzId, line);
    }
  }
  if (call.sel == displaycore::kSelSwapCancel)
    IOLog("Y35A-DISP: SwapCancel rc=%u\n", rc);
  // M7 v41: user backtrace of the first two swap 0 and first three swap 2
  // SwapEnds, after the unlock (the walk copies from user memory). Budgets are
  // taken only for a matching SwapEnd; no display decision changes.
  if (isSwapEnd && why == 0 && __atomic_fetch_add(&gSwp0Bt, 1, __ATOMIC_RELAXED) < kSwp0BtBudget) {
    if (&y35a_log_cur_bt != nullptr) y35a_log_cur_bt("swp0", swaps, why);
  }
  if (isSwapEnd && why == 2 && __atomic_fetch_add(&gSwp2Bt, 1, __ATOMIC_RELAXED) < kSwp2BtBudget) {
    if (&y35a_log_cur_bt != nullptr) y35a_log_cur_bt("swp2", swaps, why);
  }
  if (rejected && (rejN < 16 || (rejN & 0xff) == 0))
    IOLog("Y35A-DISP: reject sel=%u rc=%u nIn=%u st=%u so=%u pid=%d\n", call.sel, rc, call.nIn,
          call.stBytes, call.nOut ? uint32_t(*call.nOut) : 0u, pid);
  if (!rejected && !swapPastBudget &&
      __atomic_fetch_add(&gOkLog, 1, __ATOMIC_RELAXED) < 32)
    IOLog("Y35A-DISP: ok sel=%u nIn=%u st=%u so=%u pid=%d\n", call.sel, call.nIn,
          call.stBytes, call.nOut ? uint32_t(*call.nOut) : 0u, pid);
  return toIOReturn(rc);
}

bool IOMobileFramebufferUserClient::start(IOService *provider) {
  owner = OSDynamicCast(NativeDisplay, provider);
  if (!owner) return false;
  return IOUserClient::start(provider);
}

IOReturn IOMobileFramebufferUserClient::clientClose() {
  // Unregister from the display (under its gate) BEFORE terminate()/release so
  // the VSync tick can never pick up or still hold a dying client's slot.
  NativeDisplay *d = owner;
  owner = nullptr;
  if (d) d->clientGone(this);
  terminate();
  return kIOReturnSuccess;
}

IOReturn IOMobileFramebufferUserClient::registerNotificationPort(mach_port_t port, UInt32 type,
                                                                UInt32 refCon) {
  (void)refCon;
  NativeDisplay *d = owner;
  if (!d || !d->gate) return kIOReturnNotAttached;
  IOLockLock(d->gate);
  notifPort = port;
  IOLockUnlock(d->gate);
  IOLog("Y35A-DISP: regNotifPort type=%u port=%p\n", uint32_t(type),
        static_cast<const void *>(port));
  return kIOReturnSuccess;
}

void IOMobileFramebufferUserClient::setVsyncAsyncRef(mach_port_t port, uint64_t callback,
                                                     uint64_t refcon) {
  if (clientTask) {
    IOUserClient::setAsyncReference64(vsyncAsyncRef, port, callback, refcon, clientTask);
  } else {
    IOUserClient::setAsyncReference64(vsyncAsyncRef, port, callback, refcon);
  }
}

IOReturn IOMobileFramebufferUserClient::sendVsyncAsync(OSAsyncReference64 ref,
                                                       io_user_reference_t *args, UInt32 n) {
  return IOUserClient::sendAsyncResult64(ref, kIOReturnSuccess, args, n);
}

IOReturn IOMobileFramebufferUserClient::externalMethod(
    uint32_t selector, IOExternalMethodArguments *args,
    IOExternalMethodDispatch *, OSObject *, void *) {
  NativeDisplay *d = owner;
  if (!d) return kIOReturnNotAttached;
  if (!args) return kIOReturnBadArgument;
  // 0x278 < 4 KiB, so the framework passes SwapEnd inline (IOKit has
  // already copied it into kernel memory; parseSwapEnd reads each field
  // once). An out-of-line descriptor is outside the extracted ABI: refuse.
  if (args->structureInputDescriptor || args->structureOutputDescriptor)
    return kIOReturnUnsupported;
  // NOTE: structureOutputSize is deliberately NOT rejected when unexpected.
  // W28-1 observed SupportedFrameInfo (sel 74: 1 in, 1 scalar out, 0 struct in)
  // arriving with 0x40 in the output-struct-size slot. Selectors that DO answer
  // with a structure (GetDisplayArea, 8 bytes) pin the size inside dispatch.
  if (selector == displaycore::kSelNotifications &&
      args->scalarInputCount == displaycore::kNotifyScalarIn && args->scalarInput) {
    const uint64_t *in = args->scalarInput;
    if (!gDispQuiet) {
      IOLog("Y35A-DISP: notify idx=%llu fn=0x%llx ref=0x%llx\n",
            static_cast<unsigned long long>(in[displaycore::kNotifyIdxScalar]),
            static_cast<unsigned long long>(in[0]), static_cast<unsigned long long>(in[1]));
    }
    if (in[displaycore::kNotifyIdxScalar] == displaycore::kNotifyTypeVsync) {
      mach_port_t port = MACH_PORT_NULL;
      if (d->gate) {
        IOLockLock(d->gate);
        port = notifPort;
        IOLockUnlock(d->gate);
      }
      d->setVsync(this, in[0] != 0, port, in[0], in[1]);
    }
  }
  displaycore::Call call;
  call.sel = selector;
  call.in = args->scalarInput;
  call.nIn = args->scalarInputCount;
  call.out = args->scalarOutput;
  call.nOut = &args->scalarOutputCount;
  call.st = args->structureInput;
  call.stBytes = args->structureInputSize;
  // IOKit already validated structureOutput as a kernel buffer of at least
  // structureOutputSize bytes. Feed it through only when a size fits a u32;
  // the pinned-shape check inside dispatch refuses an undersized buffer.
  uint32_t stOutSize = 0;
  uint32_t stOutProduced = 0;
  const bool wantStructOut = displaycore::structOutBytesFor(selector) >= 0;
  if (wantStructOut && args->structureOutput &&
      args->structureOutputSize <= 0xFFFFFFFFull) {
    stOutSize = uint32_t(args->structureOutputSize);
    stOutProduced = stOutSize;
    call.stOut = args->structureOutput;
    call.stOutBytes = &stOutProduced;
  } else {
    call.stOut = nullptr;
    call.stOutBytes = nullptr;
  }
  // W115-1: per-connection identity so a concurrent SwapBegin from a
  // different client is isolated instead of silently clobbering this
  // client's in-flight swap (DisplayCore.h::Session::swapBegin).
  call.caller = this;
  const IOReturn rc = d->dispatchCall(call);
  if (rc == kIOReturnSuccess && wantStructOut && call.stOutBytes &&
      *call.stOutBytes != stOutSize)
    args->structureOutputSize = *call.stOutBytes;  // e.g. 8-byte area written
  return rc;
}
