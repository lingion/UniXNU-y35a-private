// SPDX-License-Identifier: BSD-2-Clause-Patent
// Minimal 4903 (xnu-4903 / iOS 12.4, tree 494ffe1c) IOHIDDevice surface.
//
// Phase-A kernel-only stub. The pinned XNU tree has no IOHIDFamily, so this
// header declares only the base-class surface NativeHidDigitizer uses:
//   start / stop / free / init (IOService overrides)
//   handleStart / handleStop  (subclass bring-up hooks)
//   newReportDescriptor       (pure virtual, required from subclass)
//   handleReport              (input report intake / publication)
//   publishProperties         (registry properties before registerService)
// It is NOT ABI-compatible with Apple's IOHIDFamily IOHIDDevice: the class
// is linked into the kernel itself (IOHIDDevice4903.cpp), so no external
// kext vtable has to match. A future userspace HID client (IOHIDEvent,
// IOHIDLibUserClient) needs a real IOHIDFamily; reserved slots keep room
// for that without moving the subclass vtable layout used by this tree.
#ifndef UNIXNU_HIDSHIM4903_IOHIDDEVICE_H
#define UNIXNU_HIDSHIM4903_IOHIDDEVICE_H

#include <IOKit/IOService.h>
#include <IOKit/IOMemoryDescriptor.h>

enum IOHIDReportType {
  kIOHIDReportTypeInput = 0,
  kIOHIDReportTypeOutput,
  kIOHIDReportTypeFeature,
  kIOHIDReportTypeCount
};

#define kIOHIDReportDescriptorKey "ReportDescriptor"
#define kIOHIDMaxInputReportSizeKey "MaxInputReportSize"
#define kIOHIDInputReportCountKey "UniXNUInputReportCount"
#define kIOHIDShimDialectKey "UniXNUHIDShimDialect"
#define kIOHIDShimDialect4903 "xnu-4903-phase-a-kernel-only-v1"

class IOHIDDevice : public IOService {
  OSDeclareAbstractStructors(IOHIDDevice)

 public:
  bool init(OSDictionary *dictionary = 0) override;
  bool start(IOService *provider) override;
  void stop(IOService *provider) override;
  void free() override;

  // Subclass must return a retained descriptor in *descriptor.
  virtual IOReturn newReportDescriptor(IOMemoryDescriptor **descriptor) const = 0;

  // Latch one report; Phase-A publishes it only as a kernel snapshot and a
  // counter (no userspace event queue exists in this kernel).
  virtual IOReturn handleReport(IOMemoryDescriptor *report,
                                IOHIDReportType reportType = kIOHIDReportTypeInput,
                                IOOptionBits options = 0);

  // Copy the last latched input report; returns copied byte count.
  UInt32 copyLastInputReport(void *out, UInt32 outLen) const;

 protected:
  virtual bool handleStart(IOService *provider);
  virtual void handleStop(IOService *provider);
  virtual bool publishProperties(IOService *provider);

 private:
  IOLock *_reportLock;
  UInt8 *_lastReport;
  UInt32 _lastReportLen;
  UInt32 _maxInputReportSize;
  UInt32 _reportCount;
  bool _handleStarted;

  OSMetaClassDeclareReservedUnused(IOHIDDevice, 0);
  OSMetaClassDeclareReservedUnused(IOHIDDevice, 1);
  OSMetaClassDeclareReservedUnused(IOHIDDevice, 2);
  OSMetaClassDeclareReservedUnused(IOHIDDevice, 3);
  OSMetaClassDeclareReservedUnused(IOHIDDevice, 4);
  OSMetaClassDeclareReservedUnused(IOHIDDevice, 5);
  OSMetaClassDeclareReservedUnused(IOHIDDevice, 6);
  OSMetaClassDeclareReservedUnused(IOHIDDevice, 7);
};

#endif  // UNIXNU_HIDSHIM4903_IOHIDDEVICE_H
