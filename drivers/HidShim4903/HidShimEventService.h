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
                                  uint64_t timestamp);
  IOMemoryDescriptor *copyRingMemory();  // retained, caller releases
  IOReturn setNotifyPort(mach_port_t port, UInt32 refCon);
#if HIDSHIM_PHASEC_WIRE12
  IOMemoryDescriptor *copyWireMemory();  // retained, caller releases
  IOReturn setWirePort(mach_port_t port);
  IOReturn setWireOpen(bool open);
#endif

 private:
  void sendNotificationLocked();
#if HIDSHIM_PHASEC_WIRE12
  void publishPlugInTypes();  // IOCFPlugInTypes + HIDServiceSupport for IOHIDLib
#endif

  IOLock *_lock;
  IOBufferMemoryDescriptor *_ringMem;
  mach_port_t _port;
  UInt32 _refCon;
  hidphaseb::ContactTracker _tracker;
  hidphaseb::HidEventRing _ring;
#if HIDSHIM_PHASEC_WIRE12
  void wireNotifyLocked();
  IOBufferMemoryDescriptor *_wireMem;
  mach_port_t _wirePort;
  bool _wireOpen;
  uint64_t _senderID;
  hidwire12::DataQueueProducer _wire;
  uint8_t _wireBuf[hidwire12::kMaxStreamBytes];
#endif
};

class HidShimUserClient : public IOUserClient {
  OSDeclareDefaultStructors(HidShimUserClient)

 public:
  bool initWithTask(task_t owningTask, void *securityID, UInt32 type) override;
  bool start(IOService *provider) override;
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
};

#endif  // UNIXNU_HIDSHIM4903_HIDSHIMEVENTSERVICE_H
