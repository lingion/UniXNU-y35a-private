// SPDX-License-Identifier: BSD-2-Clause-Patent
// Phase-A kernel-only IOHIDDevice implementation for xnu-4903. See
// IOKit/hid/IOHIDDevice.h for the contract and its limits.
#include <IOKit/IOLib.h>
#include <IOKit/IOLocks.h>
#include <libkern/c++/OSData.h>
#include <libkern/c++/OSString.h>

#include "IOKit/hid/IOHIDDevice.h"

extern "C" {
volatile uint32_t native_hid_shim_started = 0;   // base start() reached registerService
volatile uint32_t native_hid_shim_reports = 0;   // handleReport input latches
}

#define super IOService
OSDefineMetaClassAndAbstractStructors(IOHIDDevice, IOService)

static const UInt32 kMaxReportBytes = 256;

bool IOHIDDevice::init(OSDictionary *dictionary) {
  if (!super::init(dictionary)) return false;
  _reportLock = nullptr;
  _lastReport = nullptr;
  _lastReportLen = 0;
  _maxInputReportSize = 0;
  _reportCount = 0;
  _handleStarted = false;
  return true;
}

bool IOHIDDevice::handleStart(IOService *provider) {
  (void)provider;
  return true;
}

void IOHIDDevice::handleStop(IOService *provider) { (void)provider; }

bool IOHIDDevice::publishProperties(IOService *provider) {
  (void)provider;
  setProperty(kIOHIDShimDialectKey, kIOHIDShimDialect4903);
  setProperty(kIOHIDMaxInputReportSizeKey, (unsigned long long)_maxInputReportSize, 32);
  return true;
}

bool IOHIDDevice::start(IOService *provider) {
  if (!super::start(provider)) return false;
  _reportLock = IOLockAlloc();
  _lastReport = static_cast<UInt8 *>(IOMalloc(kMaxReportBytes));
  if (!_reportLock || !_lastReport) goto fail;
  if (!handleStart(provider)) goto fail;
  _handleStarted = true;
  {
    IOMemoryDescriptor *desc = nullptr;
    if (newReportDescriptor(&desc) != kIOReturnSuccess || !desc) goto fail;
    IOByteCount len = desc->getLength();
    OSData *bytes = (len && len <= 4096) ? OSData::withCapacity((unsigned)len) : nullptr;
    if (bytes) {
      UInt8 tmp[4096];
      if (desc->readBytes(0, tmp, len) == len) bytes->appendBytes(tmp, (unsigned)len);
      setProperty(kIOHIDReportDescriptorKey, bytes);
      bytes->release();
    }
    desc->release();
    if (!bytes) goto fail;
  }
  _maxInputReportSize = kMaxReportBytes;
  if (!publishProperties(provider)) goto fail;
  registerService();
  native_hid_shim_started = 1;
  return true;
fail:
  if (_handleStarted) { handleStop(provider); _handleStarted = false; }
  super::stop(provider);
  return false;
}

void IOHIDDevice::stop(IOService *provider) {
  if (_handleStarted) { handleStop(provider); _handleStarted = false; }
  native_hid_shim_started = 0;
  super::stop(provider);
}

void IOHIDDevice::free() {
  if (_lastReport) { IOFree(_lastReport, kMaxReportBytes); _lastReport = nullptr; }
  if (_reportLock) { IOLockFree(_reportLock); _reportLock = nullptr; }
  super::free();
}

IOReturn IOHIDDevice::handleReport(IOMemoryDescriptor *report, IOHIDReportType reportType,
                                   IOOptionBits options) {
  (void)options;
  if (!report || !_reportLock || !_lastReport) return kIOReturnBadArgument;
  if (reportType != kIOHIDReportTypeInput) return kIOReturnUnsupported;
  IOByteCount len = report->getLength();
  if (len > kMaxReportBytes) return kIOReturnOverrun;
  UInt8 tmp[kMaxReportBytes];
  if (report->readBytes(0, tmp, len) != len) return kIOReturnIOError;
  IOLockLock(_reportLock);
  memcpy(_lastReport, tmp, len);
  _lastReportLen = (UInt32)len;
  _reportCount++;
  IOLockUnlock(_reportLock);
  __atomic_fetch_add(&native_hid_shim_reports, 1, __ATOMIC_RELAXED);
  return kIOReturnSuccess;
}

UInt32 IOHIDDevice::copyLastInputReport(void *out, UInt32 outLen) const {
  if (!out || !_reportLock) return 0;
  IOLockLock(_reportLock);
  UInt32 n = outLen < _lastReportLen ? outLen : _lastReportLen;
  memcpy(out, _lastReport, n);
  IOLockUnlock(_reportLock);
  return n;
}

OSMetaClassDefineReservedUnused(IOHIDDevice, 0);
OSMetaClassDefineReservedUnused(IOHIDDevice, 1);
OSMetaClassDefineReservedUnused(IOHIDDevice, 2);
OSMetaClassDefineReservedUnused(IOHIDDevice, 3);
OSMetaClassDefineReservedUnused(IOHIDDevice, 4);
OSMetaClassDefineReservedUnused(IOHIDDevice, 5);
OSMetaClassDefineReservedUnused(IOHIDDevice, 6);
OSMetaClassDefineReservedUnused(IOHIDDevice, 7);

// Phase-B event service + user client (single InputBundle entry TU).
#include "HidShimEventService.cpp"
