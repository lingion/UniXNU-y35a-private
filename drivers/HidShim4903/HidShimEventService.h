// SPDX-License-Identifier: BSD-2-Clause-Patent
// Phase-B kernel event service + user client (IOHID-PHASEB-DESIGN.md 2/4),
// with the Phase-C 16G102 wire bridge (IOHID-PHASEC-BRIDGE.md).
//
// HidShimEventService stands in for IOHIDEventService (design option 1:
// static objects in libQcomInput.a; class names are UniXNU-prefixed so a
// later IOHIDFamily kext cannot clash). It turns RMI contact sets into
// digitizer frames (HidEventCore.h ContactTracker) and publishes each frame
// on two independent paths, selected per user client by its open type:
//   any type except 'HIDD'  Phase-B HidEventRing (UniXNU tools, unchanged)
//   type 'HIDD' 0x48494444  Phase-C IODataQueueMemory carrying serialized
//                           IOHIDEvent streams, the format 16G102
//                           IOHIDLib IOHIDEventServiceClass (backboardd)
//                           maps with IOConnectMapMemory(type 0) and drains
//                           with IODataQueuePeek/IOHIDEventCreateWithBytes.
// HIDSHIM_PHASEC_WIRE12=0 compiles the Phase-C path out (Phase-B only).
// C++11 floor (matches RmiCore.h): no if-init, no aggregate init of
// classes with member initializers.
#ifndef UNIXNU_HIDSHIM4903_HIDSHIMEVENTSERVICE_H
#define UNIXNU_HIDSHIM4903_HIDSHIMEVENTSERVICE_H

#include <IOKit/IOBufferMemoryDescriptor.h>
#include <IOKit/IOLocks.h>
#include <IOKit/IOService.h>
#include <IOKit/IOUserClient.h>

#include "HidEventCore.h"

// Enable only on the four-key diagnostic InputBundle, for all its units.
#ifndef Y35A_K7_TELEMETRY
#define Y35A_K7_TELEMETRY 0
#endif
#ifndef HIDSHIM_PHASEC_WIRE12
#define HIDSHIM_PHASEC_WIRE12 1
#endif
#if HIDSHIM_PHASEC_WIRE12
#include "HidEventWire12.h"
#endif

#define kHidShimEventDialectKey "UniXNUHIDEventDialect"
#define kHidShimEventDialect4903 "xnu-4903-phase-b-ring-v1"
#define kHidShimEventWireKey "UniXNUHIDEventWire"
#define kHidShimEventWire12 "ios12-16G102-iodataqueue-v1"
#define kHidShimButtonsKey "UniXNUHIDButtons"
#define kHidShimButtons12 "consumer-keyboard-v1"
#define kHidShimHomeTestArg "y35a_hid_home_test"
#define kHidShimSwipeTestArg "y35a_hid_swipe_test"
// Coordinate-aware digitizer edge-mask annotation, default ON (v142).
// y35a_hid_edgemask absent (the common case): HidShimEventService
// classifies each touch from its down-position (top band -> notification
// center edgeType, bottom band -> control center edgeType, middle ->
// unannotated) via hidwire12::EdgeLatch, and keeps that classification for
// the touch's life. y35a_hid_edgemask=0 forces the feature off (byte-
// identical to the unannotated stream, matching the pre-v142 default).
// Any other whitelisted raw value (bits 11/12/13/18 edgeType, bits 24..27
// edgeAim; see hidwire12::edgeMaskFromRaw) forces that exact mask on every
// frame, overriding the coordinate classifier.
#define kHidShimEdgeMaskArg "y35a_hid_edgemask"
// y35a_ctl_inject v3 (default-off): per-call injectSwipe debug knobs, each
// read fresh from the boot-arg table inside injectSwipe. Absent, a parse
// failure, or an out-of-range value keeps the v2-edge behavior, so a device
// without these arguments emits the same frames, timestamps and log line as
// v2-edge. Flip one at a time on device to test one hypothesis per run.
#define kHidShimSwipeSlotArg "y35a_swipe_slot"              // 0..9, default 9
#define kHidShimSwipePressureArg "y35a_swipe_pressure"      // 0..255, default 128
#define kHidShimSwipeDwellArg "y35a_swipe_dwell_ms"         // 0..500, default 0
#define kHidShimSwipeRealtimeArg "y35a_swipe_realtime"      // nonzero: per-frame mach_absolute_time()

class IOWorkLoop;
class IOTimerEventSource;
class HidShimButtons;
struct Y35aPhysicalKeys;

#if HIDSHIM_PHASEC_WIRE12
// One queue and one send right per HIDD connection, even before selector 0.
// The service lock protects port, closed and the current connection.
struct HidShimWireClient {
  bool allocateQueue();
  IOBufferMemoryDescriptor *memory = nullptr;
  hidwire12::DataQueueProducer queue;
  mach_port_t port = MACH_PORT_NULL;
  bool closed = false;
};
#endif

enum {
  kHidShimNotifyFrames = 0,  // registerNotificationPort type
  kHidShimMemoryRing = 0,    // clientMemoryForType type
};

// Minimal IOHIDEventService stand-in so the shim's class chain (and its
// IOObjectConformsTo matching) carries the IOHIDFamily name backboardd keys on.
class IOHIDEventService : public IOService {
  OSDeclareDefaultStructors(IOHIDEventService)
};

class HidShimEventService : public IOHIDEventService {
  OSDeclareDefaultStructors(HidShimEventService)

 public:
  static const uint32_t kRingCapacity = 32;  // 32 frames x 360 B < 16 KB
  static const uint32_t kLiftReserve = 4;    // slots only lift frames may use
  // 16 KB mapping: 12-byte IODataQueueMemory header + 16372-byte queue
  // (13 full ten-finger streams of 1176 bytes each).
  static const uint32_t kWireQueueSize = 16384 - 12;

  bool init(OSDictionary *dictionary = 0) override;
  bool start(IOService *provider) override;
  void stop(IOService *provider) override;
  void free() override;

  IOReturn newUserClient(task_t owningTask, void *securityID, UInt32 type,
                         OSDictionary *properties, IOUserClient **handler) override;
  IOReturn newUserClient(task_t owningTask, void *securityID, UInt32 type,
                         IOUserClient **handler) override;

  void setExtent(uint32_t width, uint32_t height);
  // One controller frame; timestamp = mach_absolute_time() at I2C completion.
  IOReturn dispatchDigitizerEvent(const hidphaseb::RawContact *contacts, uint32_t count,
                                  uint64_t timestamp, bool syntheticStep = false);
  IOMemoryDescriptor *copyRingMemory();  // retained, caller releases
  IOReturn setNotifyPort(mach_port_t port, UInt32 refCon);
#if HIDSHIM_PHASEC_WIRE12
  // Connections may register a port or map their own queue before opening.
  bool prepareWireClient(HidShimWireClient &client);
  virtual IOMemoryDescriptor *copyWireMemory(HidShimWireClient &client);  // retained
  virtual IOReturn setWirePort(HidShimWireClient &client, mach_port_t port);
  virtual IOReturn setWireOpen(HidShimWireClient &client, bool open);
  void closeWireClient(HidShimWireClient &client);
  // The pre-clamp hit tester and its Consumer Control sink share this gate.
  static bool vkeyHomeEnabled();
  // Borrowed until stop(). The digitizer drains its poll loop before stop().
  HidShimButtons *buttonsPeer() const { return _buttons; }
  // y35a_ctl_inject v1 (default-off, y35a_ctl_inject=1; see
  // y35a_ctl_inject_selectors_v1.h + v120-hidshim-ctl-inject-selectors-
  // v2-draft.patch): synchronous point-tap / two-point-swipe built from
  // swipeTestTick's own contact-stepping primitives (RawContact on
  // kSwipeSyntheticSlot, dispatchDigitizerEvent). Bounds are validated
  // against the live (_extentW, _extentH) by y35a_ctl_inject_v1::
  // ValidTap/ValidSwipe before either touches _tracker/_ring. Returns
  // kIOReturnBusy if swipeTestTick or another injectTap/Swipe call
  // already holds kSwipeSyntheticSlot. Declared after buttonsPeer() (PR3,
  // AWS-buttons-v120-integration-patch-plan-v2.md), not after
  // closeWireClient() as v1 of this draft had it, to avoid re-colliding
  // with that insertion point.
  IOReturn injectTap(uint32_t x, uint32_t y, uint32_t durationMs);
  IOReturn injectSwipe(uint32_t x0, uint32_t y0, uint32_t x1, uint32_t y1,
                       uint32_t durationMs);
#endif

 protected:
  void sendNotificationLocked();
  // Identity published by start(); HidShimButtons overrides the pair so the
  // same start() publishes a Consumer Control service instead of a digitizer.
  virtual uint64_t primaryUsagePage() const { return 0x0D; }
  virtual uint64_t primaryUsage() const { return 0x04; }
  virtual bool displayIntegrated() const { return true; }
  virtual const char *productName() const { return "Y35A Touch"; }
#if HIDSHIM_PHASEC_WIRE12
  void publishPlugInTypes();  // IOCFPlugInTypes + HIDServiceSupport for IOHIDLib
  void selectWireClientLocked(HidShimWireClient *client);
  mach_port_t closeWireClientLocked(HidShimWireClient &client);
  void wireNotifyLocked();
  static void swipeTestFired(OSObject *owner, IOTimerEventSource *sender);
  void swipeTestTick();
#endif

  IOLock *_lock;
  IOBufferMemoryDescriptor *_ringMem;
  mach_port_t _port;
  UInt32 _refCon;
  hidphaseb::ContactTracker _tracker;
  hidphaseb::HidEventRing _ring;
#if HIDSHIM_PHASEC_WIRE12
  // Owned peer for virtual Home, physical keys or the explicit Home test.
  HidShimButtons *_buttons;
#endif
#if HIDSHIM_PHASEC_WIRE12
  HidShimWireClient _firstWire;  // preallocated at start, handed to the first HIDD client
  HidShimWireClient *_wireClient;  // borrowed under _lock, null while closed
#if Y35A_K7_TELEMETRY
  uint32_t _k7WireEpoch = 0;  // odd while open, changes on every client switch
#endif
  bool _wireStopped;
  bool _retryWireWake;
  uint64_t _senderID;
  uint32_t _edgeMask;            // forced mask value; meaningful only when _edgeMaskForced
  bool _edgeMaskForced;          // true: boot-arg present, apply _edgeMask verbatim every frame
  hidwire12::EdgeLatch _edgeLatch;  // false (default): per-touch down-position classification
  uint8_t _wireBuf[hidwire12::kMaxStreamBytes];
  hidphaseb::RawContact _lastHeld[hidphaseb::kMaxContacts];
  uint32_t _lastHeldCount = 0;
  IOWorkLoop *_swipeLoop;
  IOTimerEventSource *_swipeTimer;
  hidwire12::SwipeTestState _swipe;
  bool _swipeHeld;
  // y35a_ctl_inject v3: while set, dispatchDigitizerEvent publishes the
  // eventMask-0 held samples (a still finger) instead of dropping them.
  // Only injectSwipe's dwell phase sets it; default false keeps v2-edge.
  bool _swipeKeepHeld;
  hidphaseb::RawContact _swipeContact;
  uint32_t _extentW;
  uint32_t _extentH;
#endif
};

#if HIDSHIM_PHASEC_WIRE12
// Consumer-page button injection service, matching ios-sweet SweetHIDButtons
// (0058-sweet-hid-event-services.patch): a second IOHIDEventService with
// PrimaryUsagePage 0x0C / PrimaryUsage 0x01 (Consumer Control), publishing
// kIOHIDEventTypeKeyboard events for Home, Volume Up/Down and Power.
// backboardd binds the button handling to this usage pair, so it must be a
// service of its own, not a digitizer child. Inherits HidShimEventService so
// the 'HIDD' user client and queue layout are reused with a private queue.
// Only y35a_hid_home_test arms the synthetic timer. Physical keys run on
// the digitizer's poll loop and have their own default-off gate.
class HidShimButtons : public HidShimEventService {
  OSDeclareDefaultStructors(HidShimButtons)

 public:
  bool init(OSDictionary *dictionary = 0) override;
  bool start(IOService *provider) override;
  void stop(IOService *provider) override;
  void free() override;

  IOReturn dispatchKey(uint32_t usage, bool down, uint64_t timestamp);
#if Y35A_K7_TELEMETRY
  void k7Arm(bool hook, bool synthetic);
  void k7Begin(uint64_t ts);
  void k7Physical(uint32_t gpio, uint32_t pon);
  void k7Frame(uint64_t ts, bool empty);
  void k7Home(unsigned slot, bool on, unsigned x, unsigned y);
  void k7Stop();
  IOReturn dispatchPolledKey(uint32_t usage, bool down, uint64_t timestamp);
#endif
  bool physicalKeysEnabled() const { return _physicalKeys != nullptr; }
  // True while a wire client is attached to this consumer-page service.
  // Reads _wireClient under _lock; diagnostic only, never mutates state.
  bool wireOpen() const;
  void pollPhysicalKeys(uint64_t timestamp);
  void stopPhysicalKeys();
  // Home presses issued so far (locked by the source contract test).
  uint32_t homePresses() const { return _home.presses; }

 private:
  friend class HidShimEventService;
#if Y35A_K7_TELEMETRY
  bool _k7Owner = false;
  IOReturn dispatchKeyImpl(uint32_t usage, bool down, uint64_t timestamp, bool sampled);
#endif
  void startPhysicalKeys();
  Y35aPhysicalKeys *_physicalKeys = nullptr;
  static void homeTestFired(OSObject *owner, IOTimerEventSource *sender);
  void homeTestTick();
  // Consumer Control identity (ios-sweet SweetHIDButtons getPrimaryUsage*).
  uint64_t primaryUsagePage() const override { return hidwire12::kConsumerPage; }
  uint64_t primaryUsage() const override { return 0x01; }
  bool displayIntegrated() const override { return false; }
  const char *productName() const override { return "Y35A Buttons"; }

  IOWorkLoop *_loop;
  IOTimerEventSource *_timer;
  hidwire12::HomeTestState _home;
};
#endif

class HidShimUserClient : public IOUserClient {
  OSDeclareDefaultStructors(HidShimUserClient)

 public:
  bool initWithTask(task_t owningTask, void *securityID, UInt32 type) override;
  bool start(IOService *provider) override;
#if HIDSHIM_PHASEC_WIRE12
  void stop(IOService *provider) override;
  void free() override;
#endif
  IOReturn clientClose() override;
  IOReturn registerNotificationPort(mach_port_t port, UInt32 type,
                                    io_user_reference_t refCon) override;
#if __LP64__
  IOReturn registerNotificationPort(mach_port_t port, UInt32 type, UInt32 refCon) override;
#endif
  IOReturn clientMemoryForType(UInt32 type, IOOptionBits *options,
                               IOMemoryDescriptor **memory) override;
  IOReturn externalMethod(uint32_t selector, IOExternalMethodArguments *args,
                          IOExternalMethodDispatch *dispatch, OSObject *target,
                          void *reference) override;

 private:
  HidShimEventService *_owner;
  bool _wire;  // opened with 'HIDD' (16G102 IOHIDEventServiceClass)
#if HIDSHIM_PHASEC_WIRE12
  HidShimWireClient _wireState;
#endif
};

#endif  // UNIXNU_HIDSHIM4903_HIDSHIMEVENTSERVICE_H
