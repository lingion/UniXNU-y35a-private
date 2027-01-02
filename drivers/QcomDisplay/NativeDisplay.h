// SPDX-License-Identifier: BSD-2-Clause-Patent
// NativeDisplay — Phase-2 IOMobileFramebuffer shell over the retained lk2nd
// splash (0x83200000, 720x1280 r8g8b8). The class chain carries the name
// IOMobileFramebuffer so the 16G102 framework's
// IOServiceMatching("IOMobileFramebuffer") finds it; the user client
// answers the extracted selectors through DisplayCore.h::dispatch.
// No MDP/DSI register is touched: memory writes only (design doc §3.4).
#ifndef QCOMDISPLAY_NATIVEDISPLAY_H
#define QCOMDISPLAY_NATIVEDISPLAY_H

#include <IOKit/IOLocks.h>
#include <IOKit/IOService.h>
#include <IOKit/IOUserClient.h>

#include "DisplayCore.h"

class IOMemoryMap;
class IOWorkLoop;
class IOTimerEventSource;
class IOMobileFramebufferUserClient;

// Max concurrently tracked IOMobileFramebufferUserClient handles (QuartzCore
// opens several: WindowServer AppleDisplay + one per IOMFBDisplay link).
static const uint32_t kMaxDisplayClients = 8;

// Kernel-owned default-layer surface from QcomIOSurface (weak: QcomDisplay
// loads and works without it). Never called while holding NativeDisplay::gate.
extern "C" uint32_t qcom_iosurface_create_kernel(uint32_t w, uint32_t h, uint32_t fourcc,
                                                 uint32_t *outId) __attribute__((weak_import));

class IOMobileFramebuffer : public IOService {
  OSDeclareDefaultStructors(IOMobileFramebuffer)
};

class NativeDisplay : public IOMobileFramebuffer {
  OSDeclareDefaultStructors(NativeDisplay)

 public:
  bool start(IOService *provider) override;
  void stop(IOService *provider) override;
  void free() override;
  IOReturn newUserClient(task_t owningTask, void *securityID, UInt32 type,
                         IOUserClient **handler) override;

  IOReturn dispatchCall(const displaycore::Call &call);
  // Called by a user client on clientClose (and on a failed open). Removes
  // `uc` from clients[] and drops its VSync registration under gate.
  void clientGone(IOMobileFramebufferUserClient *uc);
  // Per-client VSync registration (sel=72, type 5). Arms/disarms the timer.
  void setVsync(IOMobileFramebufferUserClient *uc, bool enable, mach_port_t port,
                uint64_t callback, uint64_t refcon);
  // Timer action: snapshot enabled clients under gate, send after unlock.
  static void onVsyncTimer(OSObject *owner, IOTimerEventSource *sender);
  void vsyncTick();
  // Runtime surface provider hook (QcomIOSurface registers here; no header
  // dependency). fn == nullptr unregisters: every layer is then dropped.
  IOReturn setSurfaceResolver(displaycore::SurfaceResolverFn fn, void *ctx);

  // v143: default-off backlight-PWM RO + lock/wake bridge query, for
  // QcomTouch's optional screen-off touch-suppression hook (see
  // native_display_touch_suspended() below and BacklightPwmDswBridge.h).
  // Always false unless y35a_bl_pwm_ro_dsw=1 was set at start().
  bool touchSuspended();

 private:
  friend class IOMobileFramebufferUserClient;
  // W36B-2: y35a_fb_pattern self-test (start() only; see NativeDisplay.cpp).
  void fbSelfTest(uint32_t pat);
  // W38A-2: publishes TimingElements / ColorElements / DisplayAttributes.
  void publishDisplayModes();
  // v92/v95: one-shot MSM8916 A53PLL/RCG/S2/L3/efuse/mem-acc probe & guarded
  // voltage+clock switch (retried once after rpmProbe() when start() saw rc=6).
  void runA53ClkProbeAndSet(uint32_t doClkProbe, uint32_t reqClkL, bool isRetry);
  IOMemoryMap *fbMap = nullptr;
  IOLock *gate = nullptr;
  IOLock *defaultSurfInitLock = nullptr;  // serialises lazy default-surface create
  volatile uint32_t defaultSurfaceId = 0;
  displaycore::Session session;
  displaycore::Fb fb = {};
  uint32_t probeFrom = 0, probeLast = 0, probeLines = 0;  // gate
  bool probeFull = false;
  bool gapTrace = false;               // default-off y35a_gap_trace=1
  // v143: default-off y35a_bl_pwm_ro_dsw=1. Mirrored into
  // session.blDsw.enabled under gate at the end of start(); read back here
  // only for logging, never consulted directly by dispatchCall().
  bool blPwmDswEnabled = false;
  uint64_t gtPrevExit = 0;             // relaxed atomics: microsecond gap breakdown
  uint64_t gtSetDis = 0, gtSetEn = 0, gtTick = 0, gtBegin = 0, gtWaitUs = 0;
  uint32_t gtNDis = 0, gtNEn = 0, gtNTick = 0;
  uint32_t cpuMhz = 0, cpuCycles = 0;  // set once in start() when y35a_cpu_mhz=1
  uint64_t cpuNs = 0;
  bool cpuClkValid = false;            // set once in start() when y35a_cpu_clk_probe=1 or clk_set
  uint32_t cpuClkVals[9] = {};         // MODE,L,M,N,USER_CTL,CONFIG_CTL,STATUS,CMD_RCGR,CFG_RCGR
  bool s2Valid = false;                // PM8916 8916_s2 (VDD_APC, ppid=0x117)
  int s2Apid = -1;
  uint32_t s2Owner = 0, s2Err = 0, s2Uv = 0;
  uint8_t s2Regs[6] = {};              // type,subtype,status1,vrange,vset,enable
  bool l3Valid = false;                // PM8916 8916_l3 (VDD_MX, ppid=0x142)
  int l3Apid = -1;
  uint32_t l3Owner = 0, l3Err = 0, l3Uv = 0;
  uint8_t l3Regs[6] = {};              // type,subtype,status1,vrange,vset,enable
  bool fuseValid = false;              // efuse1/efuse + mem-acc
  uint32_t fuseVals[3] = {};           // 0x5c004, 0x5c00c, 0x1946000
  bool clkSetActive = false;           // set when y35a_a53_clk_set != 0
  bool clkSetRetryPending = false;     // gate: true if start() hit rc=0x6 before rpmProbe()
  bool clkSetRetried = false;          // set by single-shot retry outside gate
  uint32_t clkSetReqL = 0, clkSetRc = 0;
  uint8_t clkSetS2Orig = 0, clkSetS2Now = 0;
  uint32_t clkSetSpmiDrops = 0;        // SPMI attempts that ended DROPPED
  uint8_t clkSetS2Probe = 0;           // VSET read back after a failed ramp
  uint8_t clkSetS2End = 0;             // VSET read back after the rollback
  uint8_t clkSetProbeMask = 0;         // bit0 probe valid, bit1 end valid
  uint32_t clkSetMhzBefore = 0, clkSetMhzAfter = 0;
  uint32_t clkSetRcfgNow = 0, clkSetPllStNow = 0;
  // Shared concurrent clients (no exclusive open). All guarded by gate.
  uint32_t activeClients = 0;
  IOMobileFramebufferUserClient *clients[kMaxDisplayClients] = {};
  // Synthetic VSync source (boot-arg y35a_vsync_hz, default 60, <=60, 0 off).
  IOWorkLoop *vsyncLoop = nullptr;
  IOTimerEventSource *vsyncTimer = nullptr;
  uint32_t vsyncHz = 0;
  uint32_t vsyncPeriodMs = 0;
  bool vsyncStopping = false;   // gate: set in stop() so the timer never re-arms
  uint64_t vsyncCount = 0;      // gate
  uint32_t vsyncSentLog = 0;    // gate, first-3 delivery log counter
  uint32_t vsyncEnableLog = 0;  // gate, first-3 enable/disable log counter
  uint64_t vsyncLastFireAbs = 0;  // gate, mach_absolute_time at last fire (any n)
  bool vsyncFastWake = false;     // set once in start() from y35a_vsync_fastwake
};

class IOMobileFramebufferUserClient : public IOUserClient {
  OSDeclareDefaultStructors(IOMobileFramebufferUserClient)

 public:
  bool start(IOService *provider) override;
  IOReturn clientClose() override;
  IOReturn registerNotificationPort(mach_port_t port, UInt32 type, UInt32 refCon) override;
  IOReturn externalMethod(uint32_t selector, IOExternalMethodArguments *args,
                          IOExternalMethodDispatch *dispatch, OSObject *target,
                          void *reference) override;
  void setVsyncAsyncRef(mach_port_t port, uint64_t callback, uint64_t refcon);
  IOReturn sendVsyncAsync(OSAsyncReference64 ref, io_user_reference_t *args, UInt32 n);

 private:
  friend class NativeDisplay;
  NativeDisplay *owner = nullptr;
  task_t clientTask = nullptr;
  // VSync registration; all fields below are guarded by owner->gate.
  mach_port_t notifPort = MACH_PORT_NULL;
  bool vsyncEnabled = false;
  OSAsyncReference64 vsyncAsyncRef = {};
};

// C-linkage registration entry for a surface provider. A provider declares
// this prototype itself, so neither driver includes the other's headers.
extern "C" IOReturn native_display_set_surface_resolver(
    displaycore::SurfaceResolverFn fn, void *ctx);

// v143: optional cross-driver hook, same weak-callable convention as
// native_display_set_surface_resolver above. QcomTouch may call this before
// delivering a touch event; returns 0 (not suspended) whenever NativeDisplay
// has not started yet or the default-off bridge gate is closed, so an
// un-migrated QcomTouch build calling nothing here sees no behaviour change
// and a migrated one calling this on the default boot-arg sees nothing
// different either.
extern "C" int native_display_touch_suspended(void);

#endif  // QCOMDISPLAY_NATIVEDISPLAY_H
