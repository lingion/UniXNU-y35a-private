// SPDX-License-Identifier: BSD-2-Clause-Patent
// Read-only staging service. No hardware reads/writes, mappings, DMA, IRQs,
// I2C, SPMI, RTC, vibrator enable, sensor sampling or key injection exists here.
#include "Pd1502RtcVibSensorsRoDevice.h"
#include <pexpert/pexpert.h>

extern "C" { Pd1502RtcVibSensorsRoStats native_pd1502_rtc_vib_sensors_ro_stats = {}; }

namespace {
static const char kBootArg[] = "y35a_rtc_vib_ro";
}

#pragma push_macro("super")
#undef super
#define super IOService
OSDefineMetaClassAndStructors(Pd1502RtcVibSensorsRoDevice, IOService)

bool Pd1502RtcVibSensorsRoDevice::init(OSDictionary *dictionary) {
  _lock = nullptr;
  _summary = pd1502_ro::Summary{};
  _rtc = pd1502_ro::RtcSummary{};
  _vib = pd1502_ro::VibSummary{};
  _sensors = pd1502_ro::SensorsSummary{};
  _vkeys = pd1502_ro::VkeysSummary{};
  _started = false;
  return super::init(dictionary);
}

bool Pd1502RtcVibSensorsRoDevice::start(IOService *provider) {
  using namespace pd1502_ro;
  uint32_t value = 0;
  const int present = PE_parse_boot_argn(kBootArg, &value, sizeof(value));
  // Invariant: gate precedes superclass, allocation, properties and logging.
  if (!gateOpen(present, value)) return false;
  if (provider == nullptr || _lock != nullptr || !super::start(provider)) return false;
  ++native_pd1502_rtc_vib_sensors_ro_stats.starts;
  _lock = IOLockAlloc();
  if (_lock == nullptr) { super::stop(provider); return false; }
  (void)evaluate(present, value, kOpRead, &_summary);
  (void)readRtc(present, value, kOpRead, &_rtc);
  (void)readVib(present, value, kOpRead, &_vib);
  (void)readSensors(present, value, kOpRead, &_sensors);
  (void)readVkeys(present, value, kOpRead, &_vkeys);
  if (!publishProperties()) {
    releaseResources();
    super::stop(provider);
    return false;
  }
  IOLockLock(_lock);
  _started = true;
  IOLockUnlock(_lock);
  registerService();
  ++native_pd1502_rtc_vib_sensors_ro_stats.registered;
  return true;
}

bool Pd1502RtcVibSensorsRoDevice::publishProperties() {
  const pd1502_ro::Summary &s = _summary;
  return setProperty("y35a-rtc-vib-mode", "ioservice-ro-shell") &&
      setProperty("y35a-rtc-vib-ro-enabled", true) &&
      setProperty("y35a-rtc-vib-hardware-verified", false) &&
      setProperty("y35a-rtc-vib-hardware-ready", false) &&
      setProperty("y35a-rtc-vib-mmio-reads", 0ULL, 32) &&
      setProperty("y35a-rtc-vib-mmio-writes", 0ULL, 32) &&
      setProperty("y35a-rtc-vib-rtc-writes", 0ULL, 32) &&
      setProperty("y35a-rtc-vib-sensor-reads", 0ULL, 32) &&
      setProperty("y35a-rtc-vib-gate-open", static_cast<unsigned long long>(s.gate_open != 0), 32) &&
      setProperty("y35a-rtc-vib-provenance", "UNVERIFIED_ON_PD1502");
}

bool Pd1502RtcVibSensorsRoDevice::running() {
  if (_lock == nullptr) return false;
  IOLockLock(_lock);
  const bool ok = _started;
  IOLockUnlock(_lock);
  return ok;
}

bool Pd1502RtcVibSensorsRoDevice::copySummary(pd1502_ro::Summary *out) {
  if (out == nullptr || _lock == nullptr) return false;
  IOLockLock(_lock);
  const bool ok = _started;
  if (ok) *out = _summary;
  IOLockUnlock(_lock);
  return ok;
}
bool Pd1502RtcVibSensorsRoDevice::copyRtc(pd1502_ro::RtcSummary *out) {
  if (out == nullptr || _lock == nullptr) return false;
  IOLockLock(_lock);
  const bool ok = _started;
  if (ok) *out = _rtc;
  IOLockUnlock(_lock);
  return ok;
}
bool Pd1502RtcVibSensorsRoDevice::copyVib(pd1502_ro::VibSummary *out) {
  if (out == nullptr || _lock == nullptr) return false;
  IOLockLock(_lock);
  const bool ok = _started;
  if (ok) *out = _vib;
  IOLockUnlock(_lock);
  return ok;
}
bool Pd1502RtcVibSensorsRoDevice::copySensors(pd1502_ro::SensorsSummary *out) {
  if (out == nullptr || _lock == nullptr) return false;
  IOLockLock(_lock);
  const bool ok = _started;
  if (ok) *out = _sensors;
  IOLockUnlock(_lock);
  return ok;
}
bool Pd1502RtcVibSensorsRoDevice::copyVkeys(pd1502_ro::VkeysSummary *out) {
  if (out == nullptr || _lock == nullptr) return false;
  IOLockLock(_lock);
  const bool ok = _started;
  if (ok) *out = _vkeys;
  IOLockUnlock(_lock);
  return ok;
}

void Pd1502RtcVibSensorsRoDevice::stop(IOService *provider) {
  // IOService/client retain ownership keeps the lock alive until free().
  if (_lock != nullptr) {
    IOLockLock(_lock);
    _started = false;
    IOLockUnlock(_lock);
  }
  ++native_pd1502_rtc_vib_sensors_ro_stats.stops;
  super::stop(provider);
}

void Pd1502RtcVibSensorsRoDevice::releaseResources() {
  if (_lock != nullptr) { IOLockFree(_lock); _lock = nullptr; }
  _started = false;
}

void Pd1502RtcVibSensorsRoDevice::free() { releaseResources(); super::free(); }

IOReturn Pd1502RtcVibSensorsRoDevice::newUserClient(task_t task, void *securityID, UInt32 type,
                                                   OSDictionary *properties, IOUserClient **handler) {
  (void)properties;
  return newUserClient(task, securityID, type, handler);
}

IOReturn Pd1502RtcVibSensorsRoDevice::newUserClient(task_t task, void *securityID, UInt32 type,
                                                   IOUserClient **handler) {
  if (handler == nullptr) return kIOReturnBadArgument;
  *handler = nullptr;
  if (type != 0) return kIOReturnUnsupported;
  if (!running()) return kIOReturnNotReady;
  Pd1502RtcVibSensorsRoUserClient *client = new Pd1502RtcVibSensorsRoUserClient;
  if (client == nullptr) return kIOReturnNoMemory;
  if (!client->initWithTask(task, securityID, type)) { client->release(); return kIOReturnError; }
  if (!client->attach(this)) { client->release(); return kIOReturnError; }
  if (!client->start(this)) {
    client->detach(this); client->release(); return kIOReturnError;
  }
  *handler = client;
  return kIOReturnSuccess;
}
#pragma pop_macro("super")

#pragma push_macro("super")
#undef super
#define super IOUserClient
OSDefineMetaClassAndStructors(Pd1502RtcVibSensorsRoUserClient, IOUserClient)

bool Pd1502RtcVibSensorsRoUserClient::initWithTask(task_t task, void *securityID, UInt32 type) {
  _owner = nullptr;
  return type == 0 && super::initWithTask(task, securityID, type);
}

bool Pd1502RtcVibSensorsRoUserClient::start(IOService *provider) {
  Pd1502RtcVibSensorsRoDevice *device = OSDynamicCast(Pd1502RtcVibSensorsRoDevice, provider);
  if (device == nullptr || !device->running() || !super::start(provider)) return false;
  device->retain();
  _owner = device;
  return true;
}

void Pd1502RtcVibSensorsRoUserClient::stop(IOService *provider) { super::stop(provider); }
void Pd1502RtcVibSensorsRoUserClient::free() {
  if (_owner != nullptr) { _owner->release(); _owner = nullptr; }
  super::free();
}
IOReturn Pd1502RtcVibSensorsRoUserClient::clientClose() { terminate(); return kIOReturnSuccess; }

IOReturn Pd1502RtcVibSensorsRoUserClient::clientMemoryForType(UInt32 type, IOOptionBits *options,
                                                            IOMemoryDescriptor **memory) {
  (void)type; (void)options;
  if (memory != nullptr) *memory = nullptr;
  return kIOReturnUnsupported;
}

IOReturn Pd1502RtcVibSensorsRoUserClient::externalMethod(uint32_t selector,
                                                       IOExternalMethodArguments *args,
                                                       IOExternalMethodDispatch *dispatch,
                                                       OSObject *target, void *reference) {
  using namespace pd1502_ro;
  (void)dispatch; (void)target; (void)reference;
  if (_owner == nullptr || !_owner->running() || isInactive()) return kIOReturnNotReady;
  if (args == nullptr || args->scalarInputCount != 0 || args->structureInputDescriptor != nullptr ||
      args->structureOutputDescriptor != nullptr || args->structureOutputSize != 0 ||
      args->asyncWakePort != MACH_PORT_NULL) return kIOReturnBadArgument;
  uint32_t count = 0;
  if (selector == kSelectorStatus) count = kStatusScalars;
  else if (selector == kSelectorRtc) count = kRtcScalars;
  else if (selector == kSelectorVib) count = kVibScalars;
  else if (selector == kSelectorSensors) count = kSensorsScalars;
  else if (selector == kSelectorVkeys) count = kVkeysScalars;
  else return kIOReturnUnsupported;
  if (args->scalarOutput == nullptr || args->scalarOutputCount < count) return kIOReturnNoSpace;
  if (args->structureInputSize != 0) return kIOReturnBadArgument;
  for (uint32_t i = 0; i < count; ++i) args->scalarOutput[i] = 0;
  args->scalarOutputCount = count;
  if (selector == kSelectorStatus) {
    Summary s = {};
    if (!_owner->copySummary(&s)) return kIOReturnNotReady;
    const uint64_t values[kStatusScalars] = {s.version, s.hardware_verified, s.hardware_ready,
      s.gate_open, s.rtc_write_attempts, s.rtc_writes, s.vib_writes, s.sensor_reads,
      s.mmio_reads, s.mmio_writes, s.out_of_range_rejects, s.selected};
    for (uint32_t i = 0; i < count; ++i) args->scalarOutput[i] = values[i];
  } else if (selector == kSelectorRtc) {
    RtcSummary s = {};
    if (!_owner->copyRtc(&s)) return kIOReturnNotReady;
    const uint64_t values[kRtcScalars] = {s.sid_rw, s.base_rw, s.span_rw, s.sid_alarm,
      s.base_alarm, s.span_alarm, s.counter_offset, s.write_declared, s.counter_verified,
      s.alarm_powerup_raw};
    for (uint32_t i = 0; i < count; ++i) args->scalarOutput[i] = values[i];
  } else if (selector == kSelectorVib) {
    VibSummary s = {};
    if (!_owner->copyVib(&s)) return kIOReturnNotReady;
    const uint64_t values[kVibScalars] = {s.sid, s.base, s.span, s.timeout_ms, s.level_mv, s.verified};
    for (uint32_t i = 0; i < count; ++i) args->scalarOutput[i] = values[i];
  } else if (selector == kSelectorSensors) {
    SensorsSummary s = {};
    if (!_owner->copySensors(&s)) return kIOReturnNotReady;
    const uint64_t values[kSensorsScalars] = {s.count, s.address7[0], s.address7[1],
      s.address7[2], s.irq_pin[0], s.irq_pin[1], s.sample_format, s.verified};
    for (uint32_t i = 0; i < count; ++i) args->scalarOutput[i] = values[i];
  } else {
    VkeysSummary s = {};
    if (!_owner->copyVkeys(&s)) return kIOReturnNotReady;
    const uint64_t values[kVkeysScalars] = {s.count, s.linux_code[0], s.linux_code[1],
      s.linux_code[2], s.linux_code[3], s.linux_code[4], s.back_dropped, s.verified};
    for (uint32_t i = 0; i < count; ++i) args->scalarOutput[i] = values[i];
  }
  return kIOReturnSuccess;
}
#pragma pop_macro("super")
