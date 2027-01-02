// SPDX-License-Identifier: BSD-2-Clause-Patent
// Phase-B event service / user client plus the Phase-C 16G102 wire bridge.
// Compiled as part of the HidShim4903 InputBundle component (unity-included
// from IOHIDDevice4903.cpp so the component keeps a single entry
// translation unit).
#include <IOKit/IOLib.h>
#include <IOKit/IOTimerEventSource.h>
#include <IOKit/IOWorkLoop.h>
#include <libkern/c++/OSArray.h>
#include <libkern/c++/OSDictionary.h>
#include <libkern/c++/OSNumber.h>
#include <libkern/c++/OSString.h>
#include <kern/clock.h>
#include <mach/mach_time.h>
#include <mach/message.h>
#include <pexpert/pexpert.h>

#include "HidShimEventService.h"

#include "y35a_ctl_inject_selectors_v1.h"
#if HIDSHIM_PHASEC_WIRE12
#include "y35a_m7_boot_mask_v2.h"
#include "y35a_phys_buttons_bootarg_v1.h"
#if Y35A_K7_TELEMETRY
#include <kern/thread.h>
#include <mach/thread_act.h>
#include <mach/thread_policy.h>
#include <libkern/libkern.h>
#endif
#endif

extern "C" {
mach_msg_return_t mach_msg_send_from_kernel_with_options(mach_msg_header_t *msg,
                                                         mach_msg_size_t send_size,
                                                         mach_msg_option_t option,
                                                         mach_msg_timeout_t timeout_val);
int proc_selfpid(void);
volatile uint32_t native_hid_event_service_started = 0;  // ring mapped + registered
volatile uint32_t native_hid_event_frames = 0;           // frames queued
volatile uint32_t native_hid_event_notifies = 0;         // Mach wake-ups sent
#if HIDSHIM_PHASEC_WIRE12
// TMARK 0xEA: Phase-C wire queue state, 0 = off, 1 = queue mapped,
// 2 = 'HIDD' client opened (selector 0), 3 = first stream enqueued.
volatile uint32_t native_hid_wire12_tmark = 0;
volatile uint32_t native_hid_wire12_events = 0;  // streams enqueued
volatile uint32_t native_hid_wire12_drops = 0;   // streams dropped (queue full)
volatile uint32_t native_hid_btn_started = 0;    // HidShimButtons::start completed
volatile uint32_t native_hid_btn_open = 0;       // HidShimButtons wire opened
volatile uint32_t native_hid_btn_presses = 0;    // Home presses executed
volatile uint32_t native_hid_btn_last_rc = 0;    // last dispatchKey return code
volatile uint32_t native_hid_btn_waits = 0;      // 5s waits for wireOpen + swaps>=40
volatile uint32_t native_hid_swipe_started = 0;  // synthetic swipe timer armed
volatile uint32_t native_hid_swipe_n = 0;        // synthetic swipes completed
volatile uint32_t native_hid_swipe_waits = 0;    // 5s waits for wireOpen + swaps>=40
#endif
}
#if HIDSHIM_PHASEC_WIRE12
extern "C" {
extern volatile uint32_t native_display_swaps __attribute__((weak_import));
}
#endif

OSDefineMetaClassAndStructors(IOHIDEventService, IOService)

#pragma push_macro("super")
#undef super
#define super IOHIDEventService
OSDefineMetaClassAndStructors(HidShimEventService, IOHIDEventService)

bool HidShimEventService::init(OSDictionary *dictionary) {
  if (!super::init(dictionary)) return false;
  _lock = nullptr;
  _ringMem = nullptr;
  _port = MACH_PORT_NULL;
  _refCon = 0;
#if HIDSHIM_PHASEC_WIRE12
  _wireClient = nullptr;
  _wireStopped = false;
  _retryWireWake = false;
  _senderID = 0;
  _edgeMask = 0;
  _edgeMaskForced = false;
  _edgeLatch.clear();
  _buttons = nullptr;
  _swipeLoop = nullptr;
  _swipeTimer = nullptr;
  _swipe.reset(0);
  _swipeHeld = false;
  _swipeKeepHeld = false;
  memset(&_swipeContact, 0, sizeof _swipeContact);
  _extentW = 0;
  _extentH = 0;
#endif
  return true;
}

#if HIDSHIM_PHASEC_WIRE12
// y35a_hid_edgemask: read once in start(). Returns true when the boot-arg
// was present (forced mode: *outMask is the whitelisted value to OR into
// every frame's wire record, 0 for an explicit off or an out-of-range/
// negative raw value) and false when absent (dynamic mode: dispatch
// classifies each touch from its down-position via _edgeLatch instead;
// *outMask is left untouched).
static bool hidEdgeMaskBootArg(uint32_t *outMask) {
  int raw = 0;
  if (!PE_parse_boot_argn(kHidShimEdgeMaskArg, &raw, int(sizeof(raw)))) return false;
  *outMask = raw < 0 ? 0 : hidwire12::edgeMaskFromRaw(uint32_t(raw));
  return true;
}

// _IOHIDServiceCreate -> IOCreatePlugInInterfaceForService looks up
// Decode the whole line: y35a_m7=800 is hexadecimal even without 0x.
// The codec validates reserved bits and applies explicit zero overrides.
static constexpr size_t kButtonBootLineBytes = 256;
static uint32_t buttonDesktopFlags(const char *args) {
  y35a_m7_boot_mask_v2 mask = {};
  return y35a_m7_parse_v2(args, kButtonBootLineBytes, &mask) == 0 ? mask.desktop : 0;
}

// Physical keys are armed when the v2 codec resolves bit 10 from either
// y35a_m7=<hex> or an explicit y35a_phys_buttons=1 token; an explicit
// y35a_phys_buttons=0 clears bit 10 in that same resolved mask, so it still
// forces the keys off even when y35a_m7 sets bit 10. The raw-token scan that
// used to demand a literal y35a_phys_buttons=1 alongside bit 10 is gone: it
// dropped the keys on every image whose cmdline only carried y35a_m7.
static bool physicalButtonsRequested() {
  return (buttonDesktopFlags(PE_boot_args()) & Y35A_M7_V2_PHYS_BUTTONS) != 0;
}

bool HidShimEventService::vkeyHomeEnabled() {
  uint32_t value = 0;
  if (PE_parse_boot_argn("y35a_vkey_home_v2", &value, int(sizeof(value))))
    return value != 0;
  return (buttonDesktopFlags(PE_boot_args()) & Y35A_M7_V2_VKEY_HOME_V2) != 0;
}

// _IOHIDServiceCreate -> IOCreatePlugInInterfaceForService looks up
// IOCFPlugInTypes[<service plugin type>] and loads that kext-relative bundle;
// without it IOServiceOpen('HIDD') is never issued (W42A root cause).
void HidShimEventService::publishPlugInTypes() {
  OSDictionary *types = OSDictionary::withCapacity(1);
  OSString *path = OSString::withCString(hidwire12::kIOHIDLibPluginPath);
  if (types && path && types->setObject(hidwire12::kServicePlugInTypeUUID, path))
    setProperty(hidwire12::kCFPlugInTypesKey, types);
  if (path) path->release();
  if (types) types->release();
  setProperty(hidwire12::kHIDServiceSupportKey, true);
}

bool HidShimWireClient::allocateQueue() {
  const uint32_t capacity = HidShimEventService::kWireQueueSize;
  const vm_size_t bytes = round_page(hidwire12::DataQueueProducer::bytesFor(capacity));
  memory = IOBufferMemoryDescriptor::withOptions(
      kIODirectionInOut | kIOMemoryKernelUserShared, bytes, page_size);
  return memory && queue.attach(memory->getBytesNoCopy(), uint32_t(bytes), capacity);
}
#endif

bool HidShimEventService::start(IOService *provider) {
  if (!super::start(provider)) return false;
  const uint32_t bytes = hidphaseb::HidEventRing::bytesFor(kRingCapacity);
  const vm_size_t mapped = round_page(bytes);
  _lock = IOLockAlloc();
  _ringMem = IOBufferMemoryDescriptor::withOptions(
      kIODirectionInOut | kIOMemoryKernelUserShared, mapped, page_size);
  if (!_lock || !_ringMem) {
    super::stop(provider);
    return false;
  }
  if (!_ring.attach(_ringMem->getBytesNoCopy(), uint32_t(mapped), true, kRingCapacity,
                    kLiftReserve)) {
    super::stop(provider);
    return false;
  }
#if HIDSHIM_PHASEC_WIRE12
  {
    if (!_firstWire.allocateQueue()) {
      super::stop(provider);
      return false;
    }
    uint32_t bootMask = 0;
    _edgeMaskForced = hidEdgeMaskBootArg(&bootMask);
    _edgeMask = bootMask;
    _senderID = getRegistryEntryID();
    setProperty(kHidShimEventWireKey, kHidShimEventWire12);
    // IOHIDEventServiceClass::start maps memory only when QueueSize != 0.
    setProperty("QueueSize", (unsigned long long)kWireQueueSize, 32);
    setProperty("ReportInterval", 8000ull, 32);  // us, 125 Hz RMI F11
    setProperty("DeviceUsagePage", (unsigned long long)primaryUsagePage(), 32);
    setProperty("DeviceUsage", (unsigned long long)primaryUsage(), 32);
    publishPlugInTypes();
    native_hid_wire12_tmark = 1;
  }
#endif
  setProperty(kHidShimEventDialectKey, kHidShimEventDialect4903);
  const unsigned long long page = primaryUsagePage();
  const unsigned long long usage = primaryUsage();
  setProperty("PrimaryUsagePage", page, 32);
  setProperty("PrimaryUsage", usage, 32);
  if (!getProperty("DeviceUsagePairs")) {
    // IOHIDFamily matching shape: [{DeviceUsagePage, DeviceUsage}].
    OSArray *pairs = OSArray::withCapacity(1);
    OSDictionary *pair = OSDictionary::withCapacity(2);
    OSNumber *pageNum = OSNumber::withNumber(page, 32);
    OSNumber *usageNum = OSNumber::withNumber(usage, 32);
    if (pairs && pair && pageNum && usageNum && pair->setObject("DeviceUsagePage", pageNum) &&
        pair->setObject("DeviceUsage", usageNum) && pairs->setObject(pair))
      setProperty("DeviceUsagePairs", pairs);
    if (usageNum) usageNum->release();
    if (pageNum) pageNum->release();
    if (pair) pair->release();
    if (pairs) pairs->release();
  }
  setProperty("Built-In", true);
  if (displayIntegrated()) setProperty("DisplayIntegrated", true);
  setProperty("Transport", "I2C");
  setProperty("Product", productName());
  setProperty("UniXNUEventRingBytes", (unsigned long long)mapped, 32);
  registerService();
  native_hid_event_service_started = 1;
  IOLog("Y35A-HID: event service started page=0x%x usage=0x%x ring=%u\n",
        unsigned(page), unsigned(usage), unsigned(mapped));
#if HIDSHIM_PHASEC_WIRE12
  // The button service is a sibling IOHIDEventService, not a property of
  // this one; a digitizer provider cannot publish a Consumer Control usage
  // pair. Created here because the touch service is the only instance the
  // input bundle starts, and only when the boot arg opts in. Failure is not
  // fatal: the touch path keeps running without button injection.
  if (primaryUsagePage() == 0x0D) {
    uint32_t raw = 0;
    const bool opt = PE_parse_boot_argn(kHidShimHomeTestArg, &raw, int(sizeof(raw)));
    const bool physical = physicalButtonsRequested();
    if ((opt && raw != 0) || vkeyHomeEnabled() || physical) {
      HidShimButtons *btn = new HidShimButtons;
      if (btn && btn->init() && btn->attach(this)) {
        if (btn->start(this)) {
          _buttons = btn;
          if (physical) btn->startPhysicalKeys();
        } else {
          IOLog("Y35A-HID: buttons start fail\n");
          btn->detach(this);
          btn->release();
        }
      } else {
        IOLog("Y35A-HID: buttons start fail (alloc/init/attach)\n");
        if (btn) btn->release();
      }
    }
    uint32_t swipeRaw = 0;
    const bool swipeOpt = PE_parse_boot_argn(kHidShimSwipeTestArg, &swipeRaw, int(sizeof(swipeRaw)));
    const uint32_t swipePeriod = hidwire12::swipeTestPeriodSec(swipeOpt ? swipeRaw : 0);
    if (swipePeriod) {
      _swipe.reset(swipePeriod);
      _swipeLoop = IOWorkLoop::workLoop();
      _swipeTimer = _swipeLoop
          ? IOTimerEventSource::timerEventSource(this, &HidShimEventService::swipeTestFired)
          : nullptr;
      if (!_swipeTimer || _swipeLoop->addEventSource(_swipeTimer) != kIOReturnSuccess) {
        IOLog("Y35A-HID: swipeTest timer unavailable period=%u\n", unsigned(swipePeriod));
        if (_swipeTimer) { _swipeTimer->release(); _swipeTimer = nullptr; }
        if (_swipeLoop) { _swipeLoop->release(); _swipeLoop = nullptr; }
        _swipe.reset(0);
      } else if (_swipeTimer->setTimeoutMS(hidwire12::swipeTestFirstDelayMs(swipePeriod)) !=
                 kIOReturnSuccess) {
        IOLog("Y35A-HID: swipeTest arm failed period=%u\n", unsigned(swipePeriod));
        _swipeLoop->removeEventSource(_swipeTimer);
        _swipeTimer->release();
        _swipeTimer = nullptr;
        _swipeLoop->release();
        _swipeLoop = nullptr;
        _swipe.reset(0);
      } else {
        native_hid_swipe_started = 1;
        IOLog("Y35A-HID: swipeTest armed period=%u swipes=%u\n",
              unsigned(swipePeriod), unsigned(hidwire12::kSwipeTestMaxSwipes));
      }
    }
  }
#endif
  return true;
}

void HidShimEventService::stop(IOService *provider) {
  native_hid_event_service_started = 0;
#if HIDSHIM_PHASEC_WIRE12
  native_hid_swipe_started = 0;
  if (_swipeTimer) {
    _swipeTimer->cancelTimeout();
    _swipeTimer->disable();
    if (_swipeLoop) _swipeLoop->removeEventSource(_swipeTimer);
    _swipeTimer->release();
    _swipeTimer = nullptr;
  }
  if (_swipeLoop) { _swipeLoop->release(); _swipeLoop = nullptr; }
  _swipe.reset(0);
  _swipeHeld = false;
  _swipeKeepHeld = false;
  if (_buttons) {
    _buttons->stop(this);
    _buttons->detach(this);
    _buttons->release();
    _buttons = nullptr;
  }
#endif
  setNotifyPort(MACH_PORT_NULL, 0);
#if HIDSHIM_PHASEC_WIRE12
  if (_lock) {
    IOLockLock(_lock);
    _wireStopped = true;
    mach_port_t old = MACH_PORT_NULL;
    if (_wireClient) old = closeWireClientLocked(*_wireClient);
    IOLockUnlock(_lock);
    if (old != MACH_PORT_NULL) IOUserClient::releaseNotificationPort(old);
  }
  native_hid_wire12_tmark = 0;
#endif
  super::stop(provider);
}

void HidShimEventService::free() {
  if (_ringMem) { _ringMem->release(); _ringMem = nullptr; }
#if HIDSHIM_PHASEC_WIRE12
  if (_swipeTimer) {
    _swipeTimer->cancelTimeout();
    if (_swipeLoop) _swipeLoop->removeEventSource(_swipeTimer);
    _swipeTimer->release();
    _swipeTimer = nullptr;
  }
  if (_swipeLoop) { _swipeLoop->release(); _swipeLoop = nullptr; }
  if (_buttons) {
    _buttons->stop(this);
    _buttons->detach(this);
    _buttons->release();
    _buttons = nullptr;
  }
  if (_firstWire.memory) { _firstWire.memory->release(); _firstWire.memory = nullptr; }
#endif
  if (_lock) { IOLockFree(_lock); _lock = nullptr; }
  super::free();
}

void HidShimEventService::setExtent(uint32_t width, uint32_t height) {
  if (!_lock) {
    _tracker.setExtent(width, height);
#if HIDSHIM_PHASEC_WIRE12
    _extentW = width;
    _extentH = height;
#endif
    return;
  }
  IOLockLock(_lock);
  _tracker.setExtent(width, height);
#if HIDSHIM_PHASEC_WIRE12
  _extentW = width;
  _extentH = height;
#endif
  IOLockUnlock(_lock);
}

void HidShimEventService::sendNotificationLocked() {
  if (_port == MACH_PORT_NULL) return;
  mach_msg_header_t msg;
  bzero(&msg, sizeof msg);
  msg.msgh_bits = MACH_MSGH_BITS(MACH_MSG_TYPE_COPY_SEND, 0);
  msg.msgh_size = sizeof msg;
  msg.msgh_remote_port = _port;
  msg.msgh_id = int(_refCon);
  // Non-blocking: a full port queue already holds an undelivered wake-up.
  mach_msg_return_t kr = mach_msg_send_from_kernel_with_options(
      &msg, sizeof msg, MACH_SEND_TIMEOUT, MACH_MSG_TIMEOUT_NONE);
  if (kr == MACH_MSG_SUCCESS) __atomic_fetch_add(&native_hid_event_notifies, 1, __ATOMIC_RELAXED);
}

#if HIDSHIM_PHASEC_WIRE12
// Same message IOSharedDataQueue::sendDataAvailableNotification sends: a
// bare header, msgh_id 0. IOHIDLib only mach_msg-receives it and drains.
void HidShimEventService::wireNotifyLocked() {
  _retryWireWake = false;
  if (!_wireClient || _wireClient->port == MACH_PORT_NULL || !_wireClient->queue.pending()) return;
  mach_msg_header_t msg;
  bzero(&msg, sizeof msg);
  msg.msgh_bits = MACH_MSGH_BITS(MACH_MSG_TYPE_COPY_SEND, 0);
  msg.msgh_size = sizeof msg;
  msg.msgh_remote_port = _wireClient->port;
  msg.msgh_id = 0;
  // Never wait for a receiver while holding _lock. A dead right needs replacement.
  const mach_msg_return_t kr = mach_msg_send_from_kernel_with_options(
      &msg, sizeof msg, MACH_SEND_TIMEOUT, MACH_MSG_TIMEOUT_NONE);
  _retryWireWake = kr != MACH_MSG_SUCCESS && kr != MACH_SEND_INVALID_DEST &&
                   kr != MACH_SEND_INVALID_RIGHT;
}

void HidShimEventService::swipeTestFired(OSObject *owner, IOTimerEventSource *) {
  HidShimEventService *self = static_cast<HidShimEventService *>(owner);
  if (self) self->swipeTestTick();
}

void HidShimEventService::swipeTestTick() {
  bool open = false;
  bool slotBusy = false;
  uint32_t extentW = 0;
  uint32_t extentH = 0;
  if (_lock) {
    IOLockLock(_lock);
    open = _wireClient != nullptr;
    slotBusy = _tracker.active(hidwire12::kSwipeSyntheticSlot);
    extentW = _extentW;
    extentH = _extentH;
    IOLockUnlock(_lock);
  }
  const bool ready = open && extentW > 0 && extentH > 0 &&
      (&native_display_swaps == nullptr || native_display_swaps >= 40u);
  if (!ready) {
    __atomic_fetch_add(&native_hid_swipe_waits, 1, __ATOMIC_RELAXED);
    if (_swipeTimer) _swipeTimer->setTimeoutMS(5000);
    return;
  }
  // Never steal slot 9 from an active real finger on finger-down (step 0).
  // Steps 1..20 hold slot 9 intentionally because step 0 placed our contact there.
  if (_swipe.step == 0 && slotBusy) {
    if (_swipeTimer) _swipeTimer->setTimeoutMS(hidwire12::kSwipeStepMs);
    return;
  }
  const uint32_t curStep = _swipe.step;
  bool isLift = false;
  uint32_t x = 0, y = 0, nextDelayMs = hidwire12::kSwipeTestNoDelayMs;
  const bool more = _swipe.tick(extentW, extentH, &isLift, &x, &y, &nextDelayMs);
  const uint32_t swipeNum = _swipe.swipes;
  if (isLift) {
    if (_lock) {
      IOLockLock(_lock);
      _swipeHeld = false;
      IOLockUnlock(_lock);
    }
    (void)dispatchDigitizerEvent(nullptr, 0, mach_absolute_time());
    native_hid_swipe_n = swipeNum;
  } else if (more) {
    hidphaseb::RawContact c = {};
    c.slot = hidwire12::kSwipeSyntheticSlot;
    c.x = x;
    c.y = y;
    c.z = hidwire12::kSwipeTipPressure;
    if (_lock) {
      IOLockLock(_lock);
      _swipeHeld = true;
      _swipeContact = c;
      IOLockUnlock(_lock);
    }
    (void)dispatchDigitizerEvent(&c, 1, mach_absolute_time());
  }
  IOLog("Y35A-HID: swipeTest n=%u step=%u x=%u y=%u lift=%u\n",
        unsigned(swipeNum), unsigned(curStep), unsigned(x), unsigned(y), unsigned(isLift));
  if (!_swipeTimer) return;
  if (more) {
    _swipeTimer->setTimeoutMS(nextDelayMs);
  } else {
    _swipeTimer->cancelTimeout();
  }
}

// y35a_ctl_inject v1 (default-off, y35a_ctl_inject=1): see
// y35a_ctl_inject_selectors_v1.h for the selector numbers, button enum and
// bounds functions this reuses. Runs synchronously on the calling
// externalMethod thread (IOSleep() between legs, never under _lock) so no
// new timer/state-machine is needed; shares kSwipeSyntheticSlot with
// swipeTestTick but never while either side is already using it (busy
// check below). Zero MMIO: both legs go through the existing
// dispatchDigitizerEvent() software path, exactly as swipeTestTick already
// does.
// y35a_ctl_inject v3 debug knobs. Each is read fresh from the boot-arg table
// on every injectSwipe call. Absent, unparsable, or out of range keeps the
// v2-edge default, so a device without these arguments emits exactly the
// v2-edge frames, timestamps and log line. Flip one at a time on device.
static uint32_t swipeKnobU32(const char *name, uint32_t defVal, uint32_t lo, uint32_t hi) {
  int raw = 0;
  if (!PE_parse_boot_argn(name, &raw, int(sizeof(raw)))) return defVal;
  if (raw < 0 || uint32_t(raw) < lo || uint32_t(raw) > hi) return defVal;
  return uint32_t(raw);
}

IOReturn HidShimEventService::injectTap(uint32_t x, uint32_t y, uint32_t durationMs) {
  if (!_lock) return kIOReturnNotReady;
  IOLockLock(_lock);
  const bool ready = _wireClient != nullptr && _extentW > 0 && _extentH > 0;
  const bool busy = _swipeHeld || _tracker.active(hidwire12::kSwipeSyntheticSlot);
  const uint32_t extentW = _extentW, extentH = _extentH;
  IOLockUnlock(_lock);
  if (!ready) return kIOReturnNotReady;
  if (busy) return kIOReturnBusy;
  if (!y35a_ctl_inject_v1::ValidTap(x, y, durationMs, extentW, extentH))
    return kIOReturnBadArgument;

  hidphaseb::RawContact c = {};
  c.slot = hidwire12::kSwipeSyntheticSlot;
  c.x = x;
  c.y = y;
  c.z = hidwire12::kSwipeTipPressure;
  IOLockLock(_lock);
  _swipeHeld = true;
  _swipeContact = c;
  IOLockUnlock(_lock);
  IOReturn rc = dispatchDigitizerEvent(&c, 1, mach_absolute_time());
  IOSleep(durationMs);
  IOLockLock(_lock);
  _swipeHeld = false;
  IOLockUnlock(_lock);
  if (rc == kIOReturnSuccess) rc = dispatchDigitizerEvent(nullptr, 0, mach_absolute_time());
  return rc;
}

IOReturn HidShimEventService::injectSwipe(uint32_t x0, uint32_t y0, uint32_t x1, uint32_t y1,
                                          uint32_t durationMs) {
  if (!_lock) return kIOReturnNotReady;
  // v3 knobs: slot (which contact index the synthetic finger occupies),
  // pressure (raw 0..255 tip pressure), dwell (ms the finger stays still at
  // the start point before moving) and realtime (timestamp each frame with
  // mach_absolute_time() at dispatch instead of a pre-scheduled t0 + i*8 ms).
  const uint32_t slot = swipeKnobU32(kHidShimSwipeSlotArg, hidwire12::kSwipeSyntheticSlot,
                                     0, hidphaseb::kMaxContacts - 1);
  const uint32_t tipPressure = swipeKnobU32(kHidShimSwipePressureArg,
                                            hidwire12::kSwipeTipPressure, 0, 255);
  const uint32_t dwellMs = swipeKnobU32(kHidShimSwipeDwellArg, 0, 0, 500);
  const bool realtime = swipeKnobU32(kHidShimSwipeRealtimeArg, 0, 0, 1) != 0;
  IOLockLock(_lock);
  const bool ready = _wireClient != nullptr && _extentW > 0 && _extentH > 0;
  const bool busy = _swipeHeld || _tracker.active(slot);
  const uint32_t extentW = _extentW, extentH = _extentH;
  IOLockUnlock(_lock);
  if (!ready) return kIOReturnNotReady;
  if (busy) return kIOReturnBusy;
  if (!y35a_ctl_inject_v1::ValidSwipe(x0, y0, x1, y1, durationMs, extentW, extentH))
    return kIOReturnBadArgument;

  static_assert(hidwire12::kSwipeSyntheticSlot < hidphaseb::kMaxContacts,
                "synthetic swipe slot must be a legal ContactTracker slot");
  const uint32_t enq0 = __atomic_load_n(&native_hid_wire12_events, __ATOMIC_RELAXED);
  const uint32_t drop0 = __atomic_load_n(&native_hid_wire12_drops, __ATOMIC_RELAXED);
  constexpr uint64_t kSwipeStepNs = uint64_t(hidwire12::kSwipeStepMs) * 1000000ull;
  uint64_t stepTicks = 0;
  nanoseconds_to_absolutetime(kSwipeStepNs, &stepTicks);
  if (!stepTicks) stepTicks = 1;
  const uint64_t t0 = mach_absolute_time();
  // Dwell frames repeat the start point at the 8 ms poll cadence, the way a
  // real finger resting before it moves shows up as held (eventMask 0)
  // samples. Zero dwell keeps the v2-edge down-then-move sequence.
  uint32_t dwellFrames = (dwellMs + hidwire12::kSwipeStepMs - 1) / hidwire12::kSwipeStepMs;
  if (!dwellMs) dwellFrames = 0;

  hidphaseb::RawContact c = {};
  c.slot = slot;
  c.x = x0;
  c.y = y0;
  c.z = tipPressure;
  IOLockLock(_lock);
  _swipeHeld = true;
  _swipeKeepHeld = dwellFrames != 0;
  _swipeContact = c;
  IOLockUnlock(_lock);
  IOReturn rc = dispatchDigitizerEvent(&c, 1, t0, true);

  // Dwell: hold the start point, publishing the eventMask 0 samples that
  // dispatchDigitizerEvent otherwise drops while the synthetic finger is held.
  for (uint32_t d = 1; rc == kIOReturnSuccess && d <= dwellFrames; ++d) {
    IOSleep(hidwire12::kSwipeStepMs);
    const uint64_t ts = realtime ? mach_absolute_time() : t0 + uint64_t(d) * stepTicks;
    rc = dispatchDigitizerEvent(&c, 1, ts, true);
  }
  if (dwellFrames) {
    IOLockLock(_lock);
    _swipeKeepHeld = false;
    IOLockUnlock(_lock);
  }

  // Step the contact across the full duration at kSwipeStepMs (8 ms), the same
  // 125 Hz cadence swipeTestTick uses, so SpringBoard receives a continuous
  // pan trajectory instead of a down, a still hold, a jump and an instant lift.
  // A duration below one step still emits one interpolated move.
  uint32_t steps = durationMs / hidwire12::kSwipeStepMs;
  if (steps < 1) steps = 1;
  const int64_t dx = int64_t(x1) - int64_t(x0);
  const int64_t dy = int64_t(y1) - int64_t(y0);
  const int64_t wholeX = dx / int64_t(steps);
  const int64_t wholeY = dy / int64_t(steps);
  const int64_t fracX = dx % int64_t(steps);
  const int64_t fracY = dy % int64_t(steps);
  for (uint32_t i = 1; rc == kIOReturnSuccess && i <= steps; ++i) {
    // Split the division so no product of displacement and step index can
    // overflow, and land exactly on the requested endpoint on the last step.
    c.x = i == steps ? x1
                     : uint32_t(int64_t(x0) + wholeX * int64_t(i) +
                                fracX * int64_t(i) / int64_t(steps));
    c.y = i == steps ? y1
                     : uint32_t(int64_t(y0) + wholeY * int64_t(i) +
                                fracY * int64_t(i) / int64_t(steps));
    // Do not publish the next position before IOSleep: a concurrent poll
    // during the sleep then sees the previous position and its unchanged
    // sample is dropped below, so this step's frame is the only one emitted.
    IOSleep(hidwire12::kSwipeStepMs);
    // Pre-scheduled timestamps keep the 8 ms grid through the dwell frames;
    // realtime takes the clock at dispatch, after the sleep overshoot, which
    // is where QcomTouch stamps a real finger sample.
    const uint64_t ts = realtime ? mach_absolute_time()
                                 : t0 + uint64_t(dwellFrames + i) * stepTicks;
    rc = dispatchDigitizerEvent(&c, 1, ts, true);
  }

  // Keep the final move in its own event batch before the lift.
  IOSleep(hidwire12::kSwipeStepMs);
  IOLockLock(_lock);
  _swipeHeld = false;
  _swipeKeepHeld = false;
  IOLockUnlock(_lock);
  if (rc == kIOReturnSuccess) {
    const uint64_t liftTs = realtime
        ? mach_absolute_time()
        : t0 + uint64_t(dwellFrames + steps + 1) * stepTicks;
    rc = dispatchDigitizerEvent(nullptr, 0, liftTs);
  }
  const uint32_t enq = __atomic_load_n(&native_hid_wire12_events, __ATOMIC_RELAXED) - enq0;
  const uint32_t drops = __atomic_load_n(&native_hid_wire12_drops, __ATOMIC_RELAXED) - drop0;
  IOLog("Y35A-HID: injectSwipe x0=%u y0=%u x1=%u y1=%u ms=%u steps=%u slot=%u rc=%u enq=%u drop=%u\n",
        unsigned(x0), unsigned(y0), unsigned(x1), unsigned(y1), unsigned(durationMs),
        unsigned(steps), unsigned(slot), unsigned(rc),
        unsigned(enq), unsigned(drops));
  if (slot != hidwire12::kSwipeSyntheticSlot ||
      tipPressure != hidwire12::kSwipeTipPressure || dwellFrames != 0 || realtime)
    IOLog("Y35A-HID: injectSwipe v3 pressure=%u dwell=%u realtime=%u\n",
          unsigned(tipPressure), unsigned(dwellFrames), unsigned(realtime));
  return rc;
}
#endif

// One atomic snapshot across service instances, including stop/start cycles.
static void logDigitizerStats(const hidphaseb::DigitizerFrame &frame) {
  struct alignas(8) Counts { uint16_t down, move, up, total; };
  static Counts boot = {};
  Counts current;
  __atomic_load(&boot, &current, __ATOMIC_RELAXED);
  for (uint32_t i = 0; i < frame.count; ++i) {
    const hidphaseb::ChildEvent &child = frame.child[i];
    if (!child.eventMask) continue;
    Counts next;
    do {
      if (current.total >= 8 * 32) return;
      next = current;
      if (!child.touch) ++next.up;
      else if (child.eventMask & hidphaseb::kDigitizerEventTouch) ++next.down;
      else ++next.move;
      ++next.total;
    } while (!__atomic_compare_exchange(&boot, &current, &next, false,
                                         __ATOMIC_RELAXED, __ATOMIC_RELAXED));
    current = next;
    if (next.total <= 4 || next.total == 8 || next.total == 16 || next.total % 32 == 0)
      IOLog("Y35A-HID: DigitizerStat down=%u move=%u up=%u last=(%u,%u)\n",
            unsigned(next.down), unsigned(next.move), unsigned(next.up), child.x, child.y);
  }
}

IOReturn HidShimEventService::dispatchDigitizerEvent(const hidphaseb::RawContact *contacts,
                                                     uint32_t count, uint64_t timestamp,
                                                     bool syntheticStep) {
  if (!_lock || !_ring.attached()) return kIOReturnNotReady;
  hidphaseb::DigitizerFrame frame;
  IOLockLock(_lock);
  bool notify = false;
  bool queued = false;
#if HIDSHIM_PHASEC_WIRE12
  bool wakeWire = false;
  hidphaseb::RawContact merged[hidphaseb::kMaxContacts];
  const hidphaseb::RawContact *buildIn = contacts;
  uint32_t buildCount = count;
  if (_swipeHeld && syntheticStep && contacts && count == 1) _swipeContact = contacts[0];
  if (_swipeHeld) {
    buildCount = hidwire12::mergeSyntheticContact(
        contacts, count, true, _swipeContact, merged, hidphaseb::kMaxContacts);
    buildIn = merged;
  }
  bool built = _tracker.build(buildIn, buildCount, timestamp, frame);
  // While the synthetic contact is held, an unchanged sample (an empty real
  // poll or a duplicate synthetic step) rebuilds eventMask 0. It is not a
  // touch event: drop it instead of pushing a spurious empty frame. The v3
  // dwell phase (_swipeKeepHeld) publishes these samples instead.
  if (built && _swipeHeld && !_swipeKeepHeld && frame.eventMask == 0) built = false;
#else
  bool built = _tracker.build(contacts, count, timestamp, frame);
#endif
  if (built) {
#if HIDSHIM_PHASEC_WIRE12
    // normalize() emits 0x10000 at the extent-1 endpoint; clamp every
    // dispatched child to the 0..65535 Q16.16 range. ContactTracker and
    // serializeFrame are left untouched, so the existing wire12 tests that
    // expect 0x10000 from those pure helpers keep passing.
    for (uint32_t i = 0; i < frame.count; ++i) {
      hidphaseb::ChildEvent &ch = frame.child[i];
      if (ch.x > 0xFFFFu) ch.x = 0xFFFFu;
      if (ch.y > 0xFFFFu) ch.y = 0xFFFFu;
    }
    frame.checksum = hidphaseb::frameChecksum(frame);
#endif
    const bool lift = hidphaseb::frameHasLift(frame);
    queued = _ring.push(frame, lift, &notify);
    if (notify) sendNotificationLocked();
#if HIDSHIM_PHASEC_WIRE12
    // Dynamic edge mode: feed every changed child to the per-touch latch, even
    // after a mask has been picked and even with no wire client, so each down
    // is latched and each lift frees its slot. Identities are never reused, so
    // a skipped lift would hold its slot until restart. The frame's mask stays
    // the first non-zero one in child order.
    uint32_t dynamicEdgeBits = 0;
    if (!_edgeMaskForced) {
      for (uint32_t i = 0; i < frame.count; ++i) {
        const hidphaseb::ChildEvent &ch = frame.child[i];
        if (!ch.eventMask) continue;
        const uint32_t bits = _edgeLatch.bitsFor(ch.identity, ch.eventMask, ch.y);
        if (!dynamicEdgeBits) dynamicEdgeBits = bits;
      }
    }
    // Coalesce only an identical held sample still waiting for IOHIDLib.
    // eventMask alone misses pressure changes. Keep the full Phase-B stream.
    const bool held = !frame.eventMask && buildCount == frame.count;
    const bool pendingRepeat = _wireClient && held && buildCount == _lastHeldCount &&
        _wireClient->queue.pending() && !memcmp(buildIn, _lastHeld, buildCount * sizeof(*buildIn));
    if (_wireClient && !pendingRepeat) {
      _lastHeldCount = 0;
      // Forced mode (boot-arg present): _edgeMask verbatim on every frame,
      // regardless of touch position, matching the pre-v142 behavior.
      // Dynamic mode (default, no boot-arg): classify the first active
      // (non-held) child's touch by its down-position latch. One scalar
      // mask per frame matches serializeFrameEx's own per-frame signature
      // and the common single-finger edge-swipe case; a concurrent second
      // finger at a different edge is out of scope, same as the old
      // single boot-arg-constant-for-the-session design.
      const uint32_t edgeBits = _edgeMaskForced ? _edgeMask : dynamicEdgeBits;
      const uint32_t len = hidwire12::serializeFrameEx(frame, _senderID, true, edgeBits, _wireBuf,
                                                       sizeof _wireBuf);
      if (len && _wireClient->queue.enqueueStream(_wireBuf, len, lift, &wakeWire)) {
        if (held) {
          memcpy(_lastHeld, buildIn, buildCount * sizeof(*buildIn));
          _lastHeldCount = buildCount;
        }
        __atomic_fetch_add(&native_hid_wire12_events, 1, __ATOMIC_RELAXED);
        if (native_hid_wire12_tmark < 3) native_hid_wire12_tmark = 3;
      } else {
        __atomic_fetch_add(&native_hid_wire12_drops, 1, __ATOMIC_RELAXED);
      }
    }
#endif
  }
#if HIDSHIM_PHASEC_WIRE12
  // One attempt per poll, including an empty sample after a missed lift wake.
  if (wakeWire || _retryWireWake) wireNotifyLocked();
#endif
  IOLockUnlock(_lock);
  if (built && frame.eventMask) logDigitizerStats(frame);
  if (queued) __atomic_fetch_add(&native_hid_event_frames, 1, __ATOMIC_RELAXED);
  return kIOReturnSuccess;
}

IOMemoryDescriptor *HidShimEventService::copyRingMemory() {
  if (!_ringMem) return nullptr;
  _ringMem->retain();
  return _ringMem;
}

IOReturn HidShimEventService::setNotifyPort(mach_port_t port, UInt32 refCon) {
  if (!_lock) return kIOReturnNotReady;
  IOLockLock(_lock);
  mach_port_t old = _port;
  _port = port;
  _refCon = refCon;
  IOLockUnlock(_lock);
  if (old != MACH_PORT_NULL) IOUserClient::releaseNotificationPort(old);
  return kIOReturnSuccess;
}

#if HIDSHIM_PHASEC_WIRE12
bool HidShimEventService::prepareWireClient(HidShimWireClient &client) {
  if (!_lock) return false;
  IOLockLock(_lock);
  const bool running = !_wireStopped;
  if (running && _firstWire.memory) {
    client = _firstWire;
    _firstWire = HidShimWireClient();
  }
  IOLockUnlock(_lock);
  // Allocate outside the lock, before publishing the user client.
  return running && (client.memory || client.allocateQueue());
}

IOMemoryDescriptor *HidShimEventService::copyWireMemory(HidShimWireClient &client) {
  if (!_lock) return nullptr;
  IOLockLock(_lock);
  IOMemoryDescriptor *memory = (_wireStopped || client.closed) ? nullptr : client.memory;
  if (memory) memory->retain();
  IOLockUnlock(_lock);
  return memory;
}

IOReturn HidShimEventService::setWirePort(HidShimWireClient &client, mach_port_t port) {
  if (!_lock) return kIOReturnNotReady;
  IOLockLock(_lock);
  if (_wireStopped || client.closed) {
    IOLockUnlock(_lock);
    return kIOReturnNotReady;
  }
  mach_port_t old = client.port;
  client.port = port;
  if (_wireClient == &client) {
    _lastHeldCount = 0;
    wireNotifyLocked();
  }
  IOLockUnlock(_lock);
  if (old != MACH_PORT_NULL) IOUserClient::releaseNotificationPort(old);
  return kIOReturnSuccess;
}

void HidShimEventService::selectWireClientLocked(HidShimWireClient *client) {
  if (_wireClient == client) return;
  _wireClient = client;
#if Y35A_K7_TELEMETRY
  // Already under _lock. Never expose a borrowed client to the poll loop.
  const uint32_t prior = __atomic_load_n(&_k7WireEpoch, __ATOMIC_RELAXED);
  __atomic_store_n(&_k7WireEpoch, ((prior & ~1u) + 2u) | (client ? 1u : 0u), __ATOMIC_RELEASE);
#endif
  _lastHeldCount = 0;
  _retryWireWake = false;
  if (client && native_hid_wire12_tmark < 2) native_hid_wire12_tmark = 2;
  if (primaryUsagePage() == hidwire12::kConsumerPage) native_hid_btn_open = client ? 1u : 0u;
  if (primaryUsagePage() == hidwire12::kConsumerPage) {
    IOLog("Y35A-HID: wire client select page=0x%x open=%d\n",
          unsigned(primaryUsagePage()), int(client != nullptr));
  }
  if (client) wireNotifyLocked();  // port before open, or a pending queue on reopen
}

IOReturn HidShimEventService::setWireOpen(HidShimWireClient &client, bool open) {
  if (!_lock) return kIOReturnNotReady;
  IOLockLock(_lock);
  IOReturn status = kIOReturnSuccess;
  if (open && (_wireStopped || client.closed)) {
    status = kIOReturnNotReady;
  } else if (open || _wireClient == &client) {
    selectWireClientLocked(open ? &client : nullptr);
  }
  IOLockUnlock(_lock);
  return status;
}

// Unpublish the borrowed pointer before the client can free its queue.
// The caller drops the detached send right after unlocking.
mach_port_t HidShimEventService::closeWireClientLocked(HidShimWireClient &client) {
  if (_wireClient == &client) selectWireClientLocked(nullptr);
  client.closed = true;
  mach_port_t old = client.port;
  client.port = MACH_PORT_NULL;
  return old;
}

void HidShimEventService::closeWireClient(HidShimWireClient &client) {
  if (!_lock) return;
  IOLockLock(_lock);
  mach_port_t old = closeWireClientLocked(client);
  IOLockUnlock(_lock);
  if (old != MACH_PORT_NULL) IOUserClient::releaseNotificationPort(old);
}
#endif

IOReturn HidShimEventService::newUserClient(task_t owningTask, void *securityID, UInt32 type,
                                            OSDictionary *properties,
                                            IOUserClient **handler) {
  (void)properties;
  return newUserClient(owningTask, securityID, type, handler);
}

IOReturn HidShimEventService::newUserClient(task_t owningTask, void *securityID, UInt32 type,
                                            IOUserClient **handler) {
  IOLog("Y35A-HID: newUserClient enter type=0x%x pid=%d\n", unsigned(type), proc_selfpid());
  IOReturn ret = kIOReturnSuccess;
  HidShimUserClient *client = nullptr;
  if (!handler) {
    ret = kIOReturnBadArgument;
    goto out;
  }
  *handler = nullptr;
  client = new HidShimUserClient;
  if (!client) {
    ret = kIOReturnNoMemory;
    goto out;
  }
  if (!client->initWithTask(owningTask, securityID, type) || !client->attach(this)) {
    client->release();
    ret = kIOReturnError;
    goto out;
  }
  if (!client->start(this)) {
    client->detach(this);
    client->release();
    ret = kIOReturnError;
    goto out;
  }
  *handler = client;
  IOLog("Y35A-HID: newUserClient ok type=0x%x client=%p\n", unsigned(type), (void *)client);
  return kIOReturnSuccess;
out:
  IOLog("Y35A-HID: newUserClient fail type=0x%x ret=0x%x\n", unsigned(type), unsigned(ret));
  return ret;
}
#undef super
#pragma pop_macro("super")

OSDefineMetaClassAndStructors(HidShimUserClient, IOUserClient)

// First kUserClientLogLimit user-client calls (all clients together) are
// logged; later calls are silent so serial is not flooded.
#if HIDSHIM_PHASEC_WIRE12
static hidwire12::LogBudget g_ucLog = {0};
#define HIDSHIM_UC_LOG(...) \
  do { if (g_ucLog.allow(hidwire12::kUserClientLogLimit)) IOLog(__VA_ARGS__); } while (0)
#else
#define HIDSHIM_UC_LOG(...) do { } while (0)
#endif

bool HidShimUserClient::initWithTask(task_t owningTask, void *securityID, UInt32 type) {
  _owner = nullptr;
#if HIDSHIM_PHASEC_WIRE12
  _wire = (type == hidwire12::kUserClientType);
#else
  _wire = false;
#endif
  return IOUserClient::initWithTask(owningTask, securityID, type);
}

bool HidShimUserClient::start(IOService *provider) {
  _owner = OSDynamicCast(HidShimEventService, provider);
  if (!_owner) return false;
#if HIDSHIM_PHASEC_WIRE12
  if (_wire) {
    // Keep the lock's owner stable for calls racing close or provider stop.
    _owner->retain();
    if (!_owner->prepareWireClient(_wireState)) return false;
  }
#endif
  return IOUserClient::start(provider);
}

#if HIDSHIM_PHASEC_WIRE12
void HidShimUserClient::stop(IOService *provider) {
  if (_wire && _owner) _owner->closeWireClient(_wireState);
  IOUserClient::stop(provider);
}

void HidShimUserClient::free() {
  if (_wire && _owner) {
    _owner->closeWireClient(_wireState);
    _owner->release();
    _owner = nullptr;
  }
  if (_wireState.memory) { _wireState.memory->release(); _wireState.memory = nullptr; }
  IOUserClient::free();
}
#endif

IOReturn HidShimUserClient::clientClose() {
#if HIDSHIM_PHASEC_WIRE12
  if (_wire) {
    if (_owner) _owner->closeWireClient(_wireState);
  } else
#endif
  {
    if (_owner) _owner->setNotifyPort(MACH_PORT_NULL, 0);
    _owner = nullptr;
  }
  terminate();
  return kIOReturnSuccess;
}

IOReturn HidShimUserClient::registerNotificationPort(mach_port_t port, UInt32 type,
                                                     io_user_reference_t refCon) {
  HIDSHIM_UC_LOG("Y35A-HID: uc notifyPort type=%u wire=%d port=%s\n", unsigned(type), int(_wire),
                 port == MACH_PORT_NULL ? "null" : "set");
  if (type != kHidShimNotifyFrames || !_owner) return kIOReturnBadArgument;
#if HIDSHIM_PHASEC_WIRE12
  if (_wire) return _owner->setWirePort(_wireState, port);
#endif
  return _owner->setNotifyPort(port, UInt32(refCon));
}

#if __LP64__
IOReturn HidShimUserClient::registerNotificationPort(mach_port_t port, UInt32 type,
                                                     UInt32 refCon) {
  return registerNotificationPort(port, type, io_user_reference_t(refCon));
}
#endif

IOReturn HidShimUserClient::clientMemoryForType(UInt32 type, IOOptionBits *options,
                                                IOMemoryDescriptor **memory) {
  HIDSHIM_UC_LOG("Y35A-HID: uc clientMemory type=%u wire=%d\n", unsigned(type), int(_wire));
  if (type != kHidShimMemoryRing || !_owner || !memory) return kIOReturnBadArgument;
  IOMemoryDescriptor *md = nullptr;
#if HIDSHIM_PHASEC_WIRE12
  if (_wire) md = _owner->copyWireMemory(_wireState);
  else
#endif
    md = _owner->copyRingMemory();
  if (!md) return kIOReturnNoMemory;
  if (options) *options = 0;  // reader advances head/tail: mapping is read/write
  *memory = md;               // reference handed to IOUserClient
  return kIOReturnSuccess;
}

// 16G102 IOHIDEventServiceClass: selector 0 open (1 scalar in: options,
// 1 scalar out), selector 1 close (1 scalar in). Phase-B clients have no
// external methods.
IOReturn HidShimUserClient::externalMethod(uint32_t selector, IOExternalMethodArguments *args,
                                           IOExternalMethodDispatch *dispatch,
                                           OSObject *target, void *reference) {
  HIDSHIM_UC_LOG("Y35A-HID: uc externalMethod sel=%u wire=%d in=%u out=%u\n", unsigned(selector),
                 int(_wire), args ? unsigned(args->scalarInputCount) : 0u,
                 args ? unsigned(args->scalarOutputCount) : 0u);
#if HIDSHIM_PHASEC_WIRE12
  if (_owner && args) {
    if (_wire) {
      if (selector == hidwire12::kSelectorOpen) {
        if (args->scalarInputCount != 1 || args->scalarOutputCount > 1) return kIOReturnBadArgument;
        if (args->scalarOutputCount == 1) args->scalarOutput[0] = 0;
        return _owner->setWireOpen(_wireState, true);
      }
      if (selector == hidwire12::kSelectorClose) {
        if (args->scalarInputCount != 1) return kIOReturnBadArgument;
        args->scalarOutputCount = 0;
        return _owner->setWireOpen(_wireState, false);
      }
    }
    // y35a_ctl_inject v1 (default-off, y35a_ctl_inject=1): see
    // y35a_ctl_inject_selectors_v1.h. Each branch checks the boot-arg gate
    // first so a disabled build still rejects all 3 selectors with
    // kIOReturnUnsupported, same as an unknown selector would.
    if (selector == y35a_ctl_inject_v1::kSelectorInjectKey) {
      if (!y35a_ctl_inject_v1::CtlInjectBootArgEnabled()) return kIOReturnUnsupported;
      if (args->scalarInputCount != 2) return kIOReturnBadArgument;
      const uint32_t rawButton = uint32_t(args->scalarInput[0]);
      const bool down = args->scalarInput[1] != 0;
      if (!y35a_ctl_inject_v1::ValidButton(rawButton)) return kIOReturnBadArgument;
      HidShimButtons *btn = OSDynamicCast(HidShimButtons, _owner);
      if (!btn) btn = _owner->buttonsPeer();
      if (!btn) return kIOReturnUnsupported;  // no buttons service available
      args->scalarOutputCount = 0;
      const uint32_t usage =
          y35a_ctl_inject_v1::UsageForButton(y35a_ctl_inject_v1::InjectButton(rawButton));
      const IOReturn rc = btn->dispatchKey(usage, down, mach_absolute_time());
      IOLog("Y35A-HID: inject key usage=0x%x down=%d wire=%d rc=%d\n",
            unsigned(usage), int(down), int(btn->wireOpen()), int(rc));
      return rc;
    }
    if (selector == y35a_ctl_inject_v1::kSelectorInjectTap) {
      if (!y35a_ctl_inject_v1::CtlInjectBootArgEnabled()) return kIOReturnUnsupported;
      if (args->scalarInputCount != 3) return kIOReturnBadArgument;
      args->scalarOutputCount = 0;
      return _owner->injectTap(uint32_t(args->scalarInput[0]), uint32_t(args->scalarInput[1]),
                               uint32_t(args->scalarInput[2]));
    }
    if (selector == y35a_ctl_inject_v1::kSelectorInjectSwipe) {
      if (!y35a_ctl_inject_v1::CtlInjectBootArgEnabled()) return kIOReturnUnsupported;
      if (args->scalarInputCount != 5) return kIOReturnBadArgument;
      args->scalarOutputCount = 0;
      return _owner->injectSwipe(uint32_t(args->scalarInput[0]), uint32_t(args->scalarInput[1]),
                                 uint32_t(args->scalarInput[2]), uint32_t(args->scalarInput[3]),
                                 uint32_t(args->scalarInput[4]));
    }
    return kIOReturnUnsupported;
  }
#endif
  (void)selector; (void)args; (void)dispatch; (void)target; (void)reference;
  return kIOReturnUnsupported;
}

#if HIDSHIM_PHASEC_WIRE12
// Consumer-page button service (ios-sweet SweetHIDButtons). Uses the same
// wire path as the touch service but publishes a 0x0C/0x01 identity and
// serializes kIOHIDEventTypeKeyboard records.
OSDefineMetaClassAndStructors(HidShimButtons, HidShimEventService)

bool HidShimButtons::init(OSDictionary *dictionary) {
  if (!HidShimEventService::init(dictionary)) return false;
  _loop = nullptr;
  _timer = nullptr;
  _home.reset(0);
  return true;
}

bool HidShimButtons::start(IOService *provider) {
  if (!HidShimEventService::start(provider)) return false;
  setProperty(kHidShimButtonsKey, kHidShimButtons12);
  uint32_t raw = 0;
  const bool present = PE_parse_boot_argn(kHidShimHomeTestArg, &raw, int(sizeof(raw)));
  const uint32_t period = hidwire12::homeTestPeriodSec(present ? raw : 0);
  _home.reset(period);
  if (period) {
    _loop = IOWorkLoop::workLoop();
    _timer = _loop ? IOTimerEventSource::timerEventSource(this, &HidShimButtons::homeTestFired)
                   : nullptr;
    if (!_timer || _loop->addEventSource(_timer) != kIOReturnSuccess) {
      IOLog("Y35A-HID: homeTest timer unavailable period=%u\n", unsigned(period));
      if (_timer) { _timer->release(); _timer = nullptr; }
      if (_loop) { _loop->release(); _loop = nullptr; }
      _home.reset(0);
    } else if (_timer->setTimeoutMS(hidwire12::homeTestFirstDelayMs(period)) !=
               kIOReturnSuccess) {
      IOLog("Y35A-HID: homeTest arm failed period=%u\n", unsigned(period));
      _loop->removeEventSource(_timer);
      _timer->release();
      _timer = nullptr;
      _loop->release();
      _loop = nullptr;
      _home.reset(0);
    }
  }
  native_hid_btn_started = 1;
  IOLog("Y35A-HID: buttons service started started=%d open=%d physical=%d\n",
        int(native_hid_btn_started), int(native_hid_btn_open), int(_physicalKeys != nullptr));
  IOLog("Y35A-HID: homeTest period=%u presses=%u\n", unsigned(period),
        unsigned(hidwire12::kHomeTestMaxPresses));
  return true;
}

bool HidShimButtons::wireOpen() const {
  if (!_lock) return false;
  IOLockLock(_lock);
  const bool open = _wireClient != nullptr;
  IOLockUnlock(_lock);
  return open;
}

void HidShimButtons::stop(IOService *provider) {
  stopPhysicalKeys();  // release held keys while the wire client is live
  native_hid_btn_started = 0;
  native_hid_btn_open = 0;
  if (_timer) {
    _timer->cancelTimeout();
    _timer->disable();
    if (_loop) _loop->removeEventSource(_timer);
    _timer->release();
    _timer = nullptr;
  }
  if (_loop) { _loop->release(); _loop = nullptr; }
  _home.reset(0);
  HidShimEventService::stop(provider);
}

void HidShimButtons::free() {
  stopPhysicalKeys();
  if (_timer) {
    _timer->cancelTimeout();
    if (_loop) _loop->removeEventSource(_timer);
    _timer->release();
    _timer = nullptr;
  }
  if (_loop) { _loop->release(); _loop = nullptr; }
  HidShimEventService::free();
}

#if Y35A_K7_TELEMETRY
namespace y35a_k7 {
// v127 K7 codec. Static storage belongs to this translation unit, even
// when HidShimEventService.cpp is unity-included in IOHIDDevice4903.cpp.
enum {
    K7_CONSUMER = 1, K7_HOOK = 2, K7_PHYSICAL = 4, K7_CONTINUOUS = 8,
    K7_FAILED = 16, K7_SYNTHETIC = 32, K7_RESTARTED = 64,
    K7_CMD_MAX = 255, K7_RAW_MAX = 2400, K7_CHUNK = 60,
    K7_LINES_MAX = 42, K7_BYTES_MAX = 3749, K7_INTERVAL_MS = 100
};
static constexpr uint32_t K7_DEAD = 0xdeadbeefu;

/* One zero-initialized window per boot. Inactive until explicitly started.
 * Only the polling owner mutates it, up to the single release publication. */
typedef struct {
    uint64_t ts;
    uint16_t x, y;
    uint8_t tag, events[3];
} k7_record;

typedef struct {
    k7_record records[480];
    uint64_t t0, last, deadline, sender;
    uint32_t service_skips, drop_count;
    uint16_t count, raw_bytes, hits;
    uint8_t flags, clean_rounds, last_levels, repeats, cmd_len;
    char cmd[K7_CMD_MAX];
    bool have_sender, active;
    bool published;
} k7_window;

typedef struct {
    uint64_t ts;
    uint8_t n, events[3];
} k7_sample;

/* A separate, zero-initialized low-priority consumer. Call with monotonic
 * milliseconds. The sink gets one complete line including LF, excluding the trailing NUL. */
typedef struct {
    uint8_t raw[K7_RAW_MAX];
    uint64_t last_ms;
    uint32_t crc;
    size_t lines, bytes, offset;
    bool stopped, failed;
} k7_writer;
typedef bool (*k7_sink)(const char *line, size_t len, void *context);
static_assert(sizeof(k7_record) == 16, "K7 slot size");
static_assert(__atomic_always_lock_free(sizeof(bool), nullptr), "publication must be lock-free");
static_assert(K7_RAW_MAX / K7_CHUNK + 2 == K7_LINES_MAX, "line budget");
static_assert(54 + K7_CMD_MAX + 4 * (K7_RAW_MAX / 3) + 6 * (K7_LINES_MAX - 2)
               == K7_BYTES_MAX, "console budget");

static void increment(uint32_t *counter) {
    if (*counter < UINT32_MAX)
        ++*counter;
}

static void k7_prime(k7_window *w, uint32_t gpio, uint32_t pon, bool f11_empty) {
    if (w->active || __atomic_load_n(&w->published, __ATOMIC_RELAXED))
        return;
    if (gpio == K7_DEAD || pon == K7_DEAD || !(gpio & 1) || (pon & 3) || !f11_empty)
        w->clean_rounds = 0;
    else if (w->clean_rounds < 2)
        ++w->clean_rounds;
}

static bool k7_start(k7_window *w, uint64_t t0, uint32_t ticks_per_second, uint64_t read_at,
              const char *cmd, size_t len, uint8_t flags) {
    if (w->active) {
        w->flags |= K7_RESTARTED;
        return false;
    }
    uint64_t hz = ticks_per_second;
    if (__atomic_load_n(&w->published, __ATOMIC_RELAXED) || !cmd ||
        len > K7_CMD_MAX || (flags & 0x80) || !hz || read_at <= t0 || read_at - t0 <= 5 * hz)
        return false;
    for (size_t i = 0; i < len; ++i) {
        if (cmd[i] != '\t' && (cmd[i] < ' ' || cmd[i] > '~'))
            return false;
    }
    uint64_t available = read_at - t0 - 5 * hz;
    w->deadline = t0 + (available < 120 * hz ? available : 120 * hz);
    w->t0 = w->last = t0;
    if (cmd != w->cmd) memcpy(w->cmd, cmd, len);
    w->cmd_len = (uint8_t)len;
    w->flags = flags;
    w->drop_count = w->clean_rounds < 2;
    w->service_skips = 0;
    w->active = true;
    return true;
}

static void k7_latch(k7_window *w, uint8_t faults) {
    if (w->active)
        w->flags |= faults & (K7_FAILED | K7_SYNTHETIC | K7_RESTARTED);
}

static void k7_end(k7_window *w) {
    if (!w->active)
        return;
    w->active = false;
    __atomic_store_n(&w->published, true, __ATOMIC_RELEASE);
}

static k7_sample k7_at(uint64_t ts) {
    return k7_sample{ts, 0, {0, 0, 0}};
}

/* Invalid attempts poison the whole record. Never index beyond event 2. */
static void attempt(k7_sample *s, unsigned usage, unsigned down, unsigned skipped) {
    unsigned key;
    switch (usage) {
    case 0x40: key = 0; break;
    case 0xe9: key = 1; break;
    case 0xea: key = 2; break;
    case 0x30: key = 3; break;
    default: s->n = 4; return;
    }
    if (s->n >= 3 || down > 1) {
        s->n = 4;
        return;
    }
    s->events[s->n++] = (uint8_t)(skipped | (key << 1) | down);
}

static uint32_t le32(const uint8_t *p) {
    return (uint32_t)p[0] | (uint32_t)p[1] << 8 | (uint32_t)p[2] << 16 | (uint32_t)p[3] << 24;
}

static uint64_t le64(const uint8_t *p) {
    return le32(p) | (uint64_t)le32(p + 4) << 32;
}

static void k7_queued(k7_window *w, k7_sample *s, const uint8_t *wire, size_t len) {
    if (!w->active)
        return;
    /* Wire12: 28-byte stream header and one 32-byte Consumer keyboard event. */
    if (!wire || len != 60 || le64(wire) != s->ts ||
        (w->have_sender && le64(wire + 8) != w->sender) ||
        le32(wire + 16) != 1 || le32(wire + 20) || le32(wire + 24) != 1 ||
        le32(wire + 28) != 32 || le32(wire + 32) != 3 || le32(wire + 36) ||
        le32(wire + 40) || wire[44] != 12 || wire[45] || le32(wire + 52) ||
        le32(wire + 56) != 1) {
        s->n = 4;
        return;
    }
    w->have_sender = true;
    w->sender = le64(wire + 8);
    attempt(s, wire[46] | (unsigned)wire[47] << 8, le32(wire + 48), 0);
}

static void k7_skipped(k7_window *w, k7_sample *s, unsigned usage, unsigned down) {
    if (!w->active)
        return;
    increment(&w->service_skips);
    attempt(s, usage, down, 8);
}

static void retain(k7_window *w, const k7_sample *s, uint8_t tag, unsigned x, unsigned y) {
    unsigned size = (tag & 0x80 ? 8u : 5u) + s->n;
    if (s->n > 3 || s->ts < w->last || s->ts - w->last > UINT32_MAX ||
        w->count >= sizeof(w->records) / sizeof(w->records[0]) ||
        w->raw_bytes + size > K7_RAW_MAX) {
        increment(&w->drop_count);
        return;
    }
    k7_record *r = &w->records[w->count++];
    r->ts = s->ts;
    r->x = (uint16_t)x;
    r->y = (uint16_t)y;
    r->tag = (uint8_t)(tag | s->n << 5);
    memcpy(r->events, s->events, s->n);
    w->raw_bytes += size;
    w->last = s->ts;
}

static void k7_physical(k7_window *w, const k7_sample *s, uint32_t gpio, uint32_t pon) {
    if (!w->active)
        return;
    uint8_t levels = gpio == K7_DEAD ? 8 : gpio & 1;
    levels |= pon == K7_DEAD ? 16 : (pon & 3) << 1;
    if (levels != w->last_levels) {
        w->last_levels = levels;
        w->repeats = 0;
    }
    if (w->repeats < 2)
        ++w->repeats;
    else if (!s->n)
        return;
    retain(w, s, levels, 0, 0);
}

static void k7_home(k7_window *w, const k7_sample *s, unsigned slot, bool contact,
             unsigned raw_x, unsigned raw_y) {
    if (!w->active)
        return;
    if (slot >= 10 || (contact && (raw_x > 4095 || raw_y > 4095))) {
        increment(&w->drop_count);
        return;
    }
    bool inside = contact && raw_x >= 510 && raw_x <= 757 && raw_y >= 2247 && raw_y <= 2421;
    unsigned bit = 1u << slot;
    if (inside == ((w->hits & bit) != 0) && !s->n)
        return;
    if (inside)
        w->hits |= bit;
    else
        w->hits &= ~bit;
    retain(w, s, (uint8_t)(0x80 | (contact ? 0x10 : 0) | slot),
           contact ? raw_x : 0, contact ? raw_y : 0);
}

/* Everything below runs only on the consumer, after publication. */
static void serialize(const k7_window *w, uint8_t *raw) {
    uint64_t last = w->t0;
    for (unsigned i = 0; i < w->count; ++i) {
        const k7_record *r = &w->records[i];
        uint32_t dt = (uint32_t)(r->ts - last);
        last = r->ts;
        for (unsigned j = 0; j < 4; ++j)
            *raw++ = (uint8_t)(dt >> (8 * j));
        *raw++ = r->tag;
        if (r->tag & 0x80) {
            uint32_t xy = (uint32_t)r->x << 12 | r->y;
            for (unsigned j = 0; j < 3; ++j)
                *raw++ = (uint8_t)(xy >> (8 * j));
        }
        unsigned n = (r->tag >> 5) & 3;
        memcpy(raw, r->events, n);
        raw += n;
    }
}

static uint32_t crc32_update(uint32_t crc, const void *bytes, size_t len) {
    const uint8_t *p = static_cast<const uint8_t *>(bytes);
    crc = ~crc;
    for (size_t i = 0; i < len; ++i) {
        crc ^= p[i];
        for (unsigned bit = 0; bit < 8; ++bit)
            crc = (crc >> 1) ^ ((crc & 1) ? 0xedb88320u : 0);
    }
    return ~crc;
}

static void hex(char *p, uint64_t value, size_t width) {
    while (width) {
        p[--width] = "0123456789abcdef"[value & 15];
        value >>= 4;
    }
}

static size_t base64(char *dst, const uint8_t *src, size_t len) {
    static const char alphabet[] = "ABCDEFGHIJKLMNOPQRSTUVWXYZabcdefghijklmnopqrstuvwxyz0123456789+/";
    size_t n = 0;
    for (size_t i = 0; i < len; i += 3) {
        unsigned a = src[i];
        unsigned b = i + 1 < len ? src[i + 1] : 0;
        unsigned c = i + 2 < len ? src[i + 2] : 0;
        dst[n++] = alphabet[a >> 2];
        dst[n++] = alphabet[(a & 3) << 4 | b >> 4];
        dst[n++] = i + 1 < len ? alphabet[(b & 15) << 2 | c >> 6] : '=';
        dst[n++] = i + 2 < len ? alphabet[c & 63] : '=';
    }
    return n;
}

static bool k7_drain(const k7_window *w, k7_writer *out, uint64_t now_ms,
              k7_sink sink, void *context) {
    if (out->stopped || !__atomic_load_n(&w->published, __ATOMIC_ACQUIRE))
        return false;
    if (out->lines && (now_ms < out->last_ms || now_ms - out->last_ms < K7_INTERVAL_MS))
        return false;

    char line[21 + K7_CMD_MAX];
    size_t len;
    bool final = false;
    if (!out->lines) {
        serialize(w, out->raw);
        memcpy(line, "K7B", 3);
        hex(line + 3, w->t0, 16);
        memcpy(line + 19, w->cmd, w->cmd_len);
        len = 19 + w->cmd_len;
        line[len++] = '\n';
        out->crc = crc32_update(0, line, len);
        out->crc = crc32_update(out->crc, out->raw, w->raw_bytes);
    } else if (out->offset < w->raw_bytes) {
        size_t chunk = w->raw_bytes - out->offset;
        if (chunk > K7_CHUNK)
            chunk = K7_CHUNK;
        memcpy(line, "K7D", 3);
        hex(line + 3, out->offset / K7_CHUNK, 2);
        len = 5 + base64(line + 5, out->raw + out->offset, chunk);
        line[len++] = '\n';
        out->offset += chunk;
    } else {
        memcpy(line, "K7E", 3);
        hex(line + 3, w->flags, 2);
        hex(line + 5, w->raw_bytes, 4);
        hex(line + 9, w->service_skips, 8);
        hex(line + 17, w->drop_count, 8);
        hex(line + 25, crc32_update(out->crc, line, 25), 8);
        line[33] = '\n';
        len = 34;
        final = true;
    }
    line[len] = 0;
    if (out->lines >= K7_LINES_MAX || out->bytes + len > K7_BYTES_MAX ||
        !sink(line, len, context)) {
        out->failed = out->stopped = true;
        return false;
    }
    ++out->lines;
    out->bytes += len;
    out->last_ms = now_ms;
    out->stopped = final;
    return true;
}

static_assert(hidwire12::kKeyboardStreamBytes == 60, "K7 requires the Wire12 keyboard ABI");
static_assert(hidwire12::kConsumerPage == 12, "K7 Consumer page");
static k7_window window;
static k7_writer writer;
static k7_sample sample;
static uint32_t gpio, pon, epoch, ticksPerSecond;
static uint8_t held;
static bool claimed, pendingFrame;

static bool console(const char *line, size_t len, void *) {
    if (!len || line[len - 1] != '\n' || line[len]) return false;
    return printf("%s", line) >= 0;
}

// This thread owns the serializer, never the service or a wire client.
// No references to the device survive its stop. No polling path waits
// for console output or schedules a thread call while holding the lock.
static void drain(void *, wait_result_t) {
    thread_precedence_policy_data_t background = {-15};
    (void)thread_policy_set(current_thread(), THREAD_PRECEDENCE_POLICY,
                            &background.importance, THREAD_PRECEDENCE_POLICY_COUNT);
    while (!__atomic_load_n(&window.published, __ATOMIC_ACQUIRE))
        IOSleep(K7_INTERVAL_MS);
    while (!writer.stopped) {
        uint64_t ns = 0;
        absolutetime_to_nanoseconds(mach_absolute_time(), &ns);
        k7_drain(&window, &writer, ns / 1000000, console, nullptr);
        if (!writer.stopped) IOSleep(K7_INTERVAL_MS);
    }
    thread_terminate(current_thread());
}

static void finish(bool failed) {
    if (__atomic_load_n(&window.published, __ATOMIC_RELAXED)) return;
    if (!window.active) {
        // Stopped before two valid idle polls. Publish a failed empty
        // window so the worker can exit even if no client ever opened.
        window.active = true;
        increment(&window.drop_count);
        failed = true;
    }
    if (failed) {
        window.flags &= ~K7_CONTINUOUS;
        k7_latch(&window, K7_FAILED);
    }
    if (held || window.hits) increment(&window.drop_count);
    k7_end(&window);
}

static void attempted(uint32_t usage, bool down, const uint8_t *wire, size_t len) {
    if (!window.active) return;
    if (!wire) {
        k7_skipped(&window, &sample, usage, down);
        return;
    }
    k7_queued(&window, &sample, wire, len);
    if (sample.n > 0 && sample.n <= 3) {
        const unsigned event = sample.events[sample.n - 1];
        const unsigned bit = 1u << (event >> 1);
        if (event & 1) held |= bit;
        else held &= ~bit;
    }
}
}  // namespace y35a_k7

void HidShimButtons::k7Arm(bool hook, bool synthetic) {
    using namespace y35a_k7;
    const char *args = PE_boot_args();
    const uint32_t required = Y35A_M7_V2_PHYS_BUTTONS | Y35A_M7_V2_VKEY_HOME_V2 |
                              Y35A_M7_V2_CON_RING;
    if (!args || !hook || !physicalKeysEnabled() || !physicalButtonsRequested() ||
        (buttonDesktopFlags(args) & required) != required || primaryUsagePage() != 12 ||
        primaryUsage() != 1 || !_ringMem || !_ringMem->getLength()) return;
    size_t len = 0;
    while (len <= K7_CMD_MAX && args[len]) ++len;
    if (len > K7_CMD_MAX) return;
    uint64_t ticks = 0;
    clock_interval_to_absolutetime_interval(1, 1000000000u, &ticks);
    if (!ticks || ticks > UINT32_MAX) return;
    bool expected = false;
    if (!__atomic_compare_exchange_n(&claimed, &expected, true, false,
                                     __ATOMIC_ACQ_REL, __ATOMIC_RELAXED)) return;
    const uint64_t armed = mach_absolute_time();
    if (armed > UINT64_MAX - 125 * ticks) return;
    ticksPerSecond = uint32_t(ticks);
    window.deadline = armed + 120 * ticks;  // also bound the wait for a client
    window.cmd_len = uint8_t(len);
    memcpy(window.cmd, args, len);
    window.flags = K7_CONSUMER | K7_HOOK | K7_PHYSICAL;
    uint32_t raw = 0;
    if (synthetic || (PE_parse_boot_argn(kHidShimHomeTestArg, &raw, sizeof(raw)) && raw) ||
        (PE_parse_boot_argn(kHidShimSwipeTestArg, &raw, sizeof(raw)) && raw) ||
        (PE_parse_boot_argn("y35a_ctl_inject", &raw, sizeof(raw)) && raw))
        window.flags |= K7_SYNTHETIC;
    thread_t thread = THREAD_NULL;
    if (kernel_thread_start(y35a_k7::drain, nullptr, &thread) != KERN_SUCCESS) return;
    thread_deallocate(thread);
    _k7Owner = true;
}

void HidShimButtons::k7Begin(uint64_t ts) {
    using namespace y35a_k7;
    if (!_k7Owner || __atomic_load_n(&window.published, __ATOMIC_RELAXED)) return;
    if (!window.active) {
        if (ts >= window.deadline) finish(true);
        return;
    }
    if (__atomic_load_n(&_k7WireEpoch, __ATOMIC_ACQUIRE) != epoch) {
        window.flags &= ~K7_CONTINUOUS;
        k7_latch(&window, K7_FAILED);
    }
    if (ts >= window.deadline) {
        finish(false);
        return;
    }
    sample = k7_at(ts);
}

void HidShimButtons::k7Physical(uint32_t rawGpio, uint32_t rawPon) {
    using namespace y35a_k7;
    if (!_k7Owner || __atomic_load_n(&window.published, __ATOMIC_RELAXED)) return;
    if (window.active) {
        k7_physical(&window, &sample, rawGpio, rawPon);
        return;
    }
    if (pendingFrame) window.clean_rounds = 0;  // both F11 reads failed
    pendingFrame = true;
    gpio = rawGpio;
    pon = rawPon;
}

void HidShimButtons::k7Frame(uint64_t ts, bool empty) {
    using namespace y35a_k7;
    if (!_k7Owner || !pendingFrame || window.active ||
        __atomic_load_n(&window.published, __ATOMIC_RELAXED)) return;
    pendingFrame = false;
    const uint32_t current = __atomic_load_n(&_k7WireEpoch, __ATOMIC_ACQUIRE);
    if (current != epoch) window.clean_rounds = 0;
    epoch = current;
    k7_prime(&window, gpio, pon, empty && (epoch & 1));
    // Reserve five seconds for output after the 120-second capture.
    if (window.clean_rounds == 2 && ts <= UINT64_MAX - 125ull * ticksPerSecond)
        k7_start(&window, ts, ticksPerSecond, ts + 125ull * ticksPerSecond,
                 window.cmd, window.cmd_len, window.flags | K7_CONTINUOUS);
}

void HidShimButtons::k7Home(unsigned slot, bool on, unsigned x, unsigned y) {
    using namespace y35a_k7;
    if (_k7Owner) k7_home(&window, &sample, slot, on, x, y);
}

void HidShimButtons::k7Stop() {
    if (_k7Owner) y35a_k7::finish(true);
}
#endif  // Y35A_K7_TELEMETRY

IOReturn HidShimButtons::dispatchKey(uint32_t usage, bool down, uint64_t timestamp) {
#if Y35A_K7_TELEMETRY
  return dispatchKeyImpl(usage, down, timestamp, false);
}

IOReturn HidShimButtons::dispatchPolledKey(uint32_t usage, bool down, uint64_t timestamp) {
  return dispatchKeyImpl(usage, down, timestamp, _k7Owner);
}

IOReturn HidShimButtons::dispatchKeyImpl(uint32_t usage, bool down, uint64_t timestamp,
                                         bool sampled) {
  if (sampled && !_lock) y35a_k7::attempted(usage, down, nullptr, 0);
#endif
  if (!_lock) return kIOReturnNotReady;
  IOLockLock(_lock);
  IOReturn rc = kIOReturnSuccess;
  bool notify = false;
  if (_wireClient) {
    const uint32_t len = hidwire12::serializeKeyboard(
        timestamp, _senderID, hidwire12::kConsumerPage, uint16_t(usage), down, _wireBuf,
        sizeof _wireBuf);
    if (!len || !_wireClient->queue.enqueueStream(_wireBuf, len, false, &notify)) {
      rc = kIOReturnNoResources;
    }
#if Y35A_K7_TELEMETRY
    if (sampled) y35a_k7::attempted(usage, down, rc == kIOReturnSuccess ? _wireBuf : nullptr, len);
#endif
  }
#if Y35A_K7_TELEMETRY
  else if (sampled) {
    // No client still returns success to the original caller.
    y35a_k7::attempted(usage, down, nullptr, 0);
  }
#endif
  if (notify || _retryWireWake) wireNotifyLocked();
  IOLockUnlock(_lock);
  return rc;
}

void HidShimButtons::homeTestFired(OSObject *owner, IOTimerEventSource *) {
  HidShimButtons *self = static_cast<HidShimButtons *>(owner);
  if (self) self->homeTestTick();
}

void HidShimButtons::homeTestTick() {
  // Wait until backboardd has opened the Consumer service and SpringBoard has
  // passed LockScreen LumaThumb (swap 30), so boot time never burns the presses.
  bool open = false;
  if (_lock) {
    IOLockLock(_lock);
    open = _wireClient != nullptr;
    IOLockUnlock(_lock);
  }
  const bool ready = open && (&native_display_swaps == nullptr || native_display_swaps >= 40u);
  if (!ready) {
    __atomic_fetch_add(&native_hid_btn_waits, 1, __ATOMIC_RELAXED);
    if (_timer) _timer->setTimeoutMS(5000);
    return;
  }
  bool down = false;
  uint32_t delay = 0;
  const bool more = _home.tick(&down, &delay);
  const uint32_t press = _home.presses;
  const IOReturn rc = dispatchKey(hidwire12::kUsageHome, down, mach_absolute_time());
  native_hid_btn_presses = press;
  native_hid_btn_last_rc = uint32_t(rc);
  IOLog("Y35A-HID: homeTest press=%u %s rc=%d\n", unsigned(press), down ? "down" : "up",
        int(rc));
  if (!_timer) return;
  if (more) {
    _timer->setTimeoutMS(delay);
  } else {
    _timer->cancelTimeout();
  }
}
#endif
