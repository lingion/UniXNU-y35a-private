// SPDX-License-Identifier: BSD-2-Clause-Patent
// NativeHidDigitizer — IOHIDDevice shell for the Synaptics S3202 (RMI4) on
// the NativeQupI2c bus (personality T4.2 entry 2: IOProviderClass =
// NativeQupI2c). handleStart runs the REAL bring-up sequence from
// DigitizerBoot.h over rmi::RmiXport<NativeQupI2c>; the base class then
// fetches the static MT1-style report descriptor (newReportDescriptor),
// publishes HID properties and registerService()s (the 1090.270.6 start
// flow documented in the certified shim). Silicon telemetry: handleStart logs
// the whole PDT ("Y35A-TOUCH: pdt ...") and the F01 identity ("Y35A-TOUCH: id
// ...") on success AND failure; boot-arg y35a_touch_any_prod=1 clears the F01
// product-prefix gate (manufacturer/F01/F11/has_abs stay mandatory).
// Each frame path is polled
// attention (no IRQ registration in T3.2; T5 owns that): decode through
// RmiCore, pack the MT1 blob, publish the snapshot under one IOLock.
//
// Shim dialect: IOHIDFamily 1090.270.6 headers in build/hid-abi/include
// (certified T3.1). publishReport-style later-generation APIs and
// OSSharedPtr do NOT exist here; signatures verbatim from the shim.
#ifndef QCOMTOUCH_NATIVEHIDDIGITIZER_H
#define QCOMTOUCH_NATIVEHIDDIGITIZER_H

#include <IOKit/IOLocks.h>
#include <IOKit/hid/IOHIDDevice.h>

#include "DigitizerBoot.h"
#include "y35a_buttons_bridge_v2.h"
#include "y35a_leftkey_recents_v1.h"

class IOWorkLoop;
class IOTimerEventSource;
class NativeQupI2c;
class HidShimEventService;  // Phase-B event path (HidShim4903)

class NativeHidDigitizer : public IOHIDDevice {
  OSDeclareDefaultStructors(NativeHidDigitizer)

 public:
  // Input report geometry = the MT1 blob exactly (DigitizerBoot.h):
  // [0] contact count, then five 7-byte slots {index, x LE16, y LE16, z,
  // flags(bit0 tipswitch, bit1 confidence)}.
  static constexpr unsigned kReportBytes = digitizerboot::kBlobBytes;

  IOService *probe(IOService *provider, SInt32 *score) override;
  bool start(IOService *provider) override;
  void stop(IOService *provider) override;
  void free() override;

  IOReturn newReportDescriptor(IOMemoryDescriptor **descriptor) const override;

  // Polled attention intake. Returns false on transport failure (error is
  // readable via bus->lastError(); the caller may issue resetBus()).
  bool pollFrame();
  // Copy the consistent snapshot under the gate; returns byte length.
  unsigned snapshot(uint8_t *out, unsigned outLen) const;

 protected:
  // The bring-up sequence runs here, before the base class fetches the
  // report descriptor (shym IOHIDDevice.h handleStart contract).
  bool handleStart(IOService *provider) override;

 private:
  static constexpr unsigned kPollMs = 8;  // ReportInterval = 8000 us
  static void pollTick(OSObject *owner, IOTimerEventSource *timer);
  // v2: single-source activeCount dedup sink for homeBridge's merged
  // edges (replaces the v1 draft's direct buttonsPeer()->dispatchKey()
  // bypass call from inside pollFrame()).
  static void HomeBridgeTrampoline(uint32_t usage, bool down, uint64_t ts, void *ctx);
  // Left capacitive key (MENU/139) -> App Switcher double-Home emitter.
  static void LeftKeyEmitTrampoline(bool down, uint64_t ts, void *ctx);
  void pumpLeftKey(uint64_t now);
  // LeftKeyRecents works in milliseconds; these convert to/from the mach
  // absolute-time ticks used everywhere else in the driver.
  void configureLeftKeyTiming();
  uint64_t leftNowMs(uint64_t ticks) const;
  uint64_t leftTicks(uint64_t ms) const;
  uint32_t leftTicksPerSec = 0;
  uint32_t leftDiagCount = 0;     // bounded leftkey edge diag logs
  uint32_t leftEmitLogCount = 0;  // bounded leftkey emit diag logs
  uint32_t leftReArmMs = 0;       // pending timer shortening from pumpLeftKey
  void stopPolling();
  bool selfTestFrame();
  IOWorkLoop *pollLoop = nullptr;
  IOTimerEventSource *pollTimer = nullptr;
  NativeQupI2c *bus = nullptr;  // borrowed from the attach (provider())
  digitizerboot::Config cfg;
  digitizerboot::Result boot;
  uint8_t *pkt = nullptr;             // attention window staging (256 cap)
  uint8_t report[kReportBytes] = {};  // current input report, under gate
  IOLock *gate = nullptr;
  uint64_t startTicks = 0;            // set once in start() for late stat summary
  uint32_t lateStatMask = 0;          // bits 0/1/2 = 30s/60s/120s emitted
  bool evSvcOk = false;
  bool online = false;
  HidShimEventService *events = nullptr;  // owned child service, Phase B
  // v120 Home v2 draft (AWS-buttons-digitizer-hook-v2-report.md, builds on
  // v1's AWS-buttons-digitizer-hook-v1-report.md): default-off via
  // y35a_vkey_home_v2=1, parsed once in handleStart(); only read/fed in
  // pollFrame() under #if NATIVE_HID_PHASEB. homeBridge is the single-
  // source activeCount dedup sink (y35a_buttons_bridge_v2.h) -- v1's
  // direct buttonsPeer()->dispatchKey(0x40) bypass is gone.
  y35a_vkey_v2::Config homeHitCfg;
  y35a_vkey_v2::HomeHitTesterV2 homeHit{homeHitCfg};
  y35a_buttons_bridge::ButtonsBridge homeBridge;
  // v1: y35a_menu_switcher=0 disables (default ON, logged explicitly at
  // boot); feeds VKey::kMenu edges only and emits 0x40 down/up directly,
  // never through homeBridge. Timing overrides: see y35a_leftkey_recents_v1.h.
  y35a_leftkey_recents::LeftKeyRecents leftKeyRecents;
  bool selfTestOn = false;       // y35a_hid_selftest=1 (default OFF, one-shot)
  unsigned selfTestTick = 0;     // absolute 8 ms tick count since armed
};

#endif  // QCOMTOUCH_NATIVEHIDDIGITIZER_H
