// SPDX-License-Identifier: BSD-2-Clause-Patent
// Read-only staging service. No hardware reads/writes, mappings, DMA, IRQs,
// SCM/PAS, network interface, firmware execution or transport emulation.
#include "QcomWcnssRoDevice.h"
#include <pexpert/pexpert.h>

extern "C" { QcomWcnssRoStats native_qcom_wcnss_ro_stats = {}; }

#pragma push_macro("super")
#undef super
#define super IOService
OSDefineMetaClassAndStructors(QcomWcnssRoDevice, IOService)

bool QcomWcnssRoDevice::init(OSDictionary *dictionary) {
  _lock = nullptr;
  _inputs = qcom_wcnss_ro::Inputs{};
  _summary = qcom_wcnss_ro::Summary{};
  _stage3Request = qcom_wcnss_ro::Stage3Request{};
  qcom_wcnss_ro::stage3Init(&_stage3);
  _started = false;
  return super::init(dictionary);
}

IOReturn QcomWcnssRoDevice::configureReadOnly(const qcom_wcnss_ro::Inputs *inputs) {
  if (_started || _lock != nullptr) return kIOReturnNotPermitted;
  _inputs = inputs == nullptr ? qcom_wcnss_ro::Inputs{} : *inputs;
  return kIOReturnSuccess;
}

IOReturn QcomWcnssRoDevice::configureStage3(const qcom_wcnss_ro::Stage3Request *request) {
  if (_started || _lock != nullptr) return kIOReturnNotPermitted;
  _stage3Request = request == nullptr ? qcom_wcnss_ro::Stage3Request{} : *request;
  return kIOReturnSuccess;
}

bool QcomWcnssRoDevice::start(IOService *provider) {
  using namespace qcom_wcnss_ro;
  uint32_t value = 0;
  int present = PE_parse_boot_argn(kBootArg, &value, sizeof(value));
  gateResolve(&present, &value, PE_boot_args());
  // Invariant: gate precedes superclass, allocation, properties and logging.
  if (!gateOpen(present, value)) return false;
  uint32_t stage3_value = 0;
  int stage3_present = 0;
#if Y35A_WCNSS_STAGE3_ENABLE
  stage3_present = PE_parse_boot_argn(kStage3BootArg, &stage3_value, sizeof(stage3_value));
#endif
  if (provider == nullptr || _lock != nullptr || !super::start(provider)) return false;
  ++native_qcom_wcnss_ro_stats.starts;
  _lock = IOLockAlloc();
  if (_lock == nullptr) { super::stop(provider); return false; }
  (void)evaluate(present, value, &_inputs, &_summary);
  (void)stage3Prepare(present, value, stage3_present, stage3_value, &_summary,
      _inputs.firmware[0], &_stage3Request, &_stage3);
  _inputs = Inputs{}; // Keep no borrowed firmware/NV pointers after validation.
  _stage3Request = Stage3Request{};
  if (!publishProperties()) {
    if (_stage3.sm.holds != 0) (void)stage3Rollback(&_stage3, Y35A_WCNSS_W3_BAD_REQUEST);
    releaseResources();
    super::stop(provider);
    return false;
  }
  IOLockLock(_lock);
  _started = true;
  IOLockUnlock(_lock);
  registerService();
  ++native_qcom_wcnss_ro_stats.registered;
  return true;
}

bool QcomWcnssRoDevice::publishProperties() {
  const qcom_wcnss_ro::Summary &s = _summary;
  const qcom_wcnss_ro::Dtb10Summary d = qcom_wcnss_ro::dtb10Summary();
  return setProperty("y35a-wifi-mode", "ioservice-ro-shell") &&
      setProperty("y35a-wifi-ro-enabled", true) &&
      setProperty("y35a-wifi-inputs-verified", s.inputs_verified != 0) &&
      setProperty("y35a-wifi-hardware-ready", false) &&
      setProperty("y35a-wifi-fw-files-seen", static_cast<unsigned long long>(s.fw_files_seen), 32) &&
      setProperty("y35a-wifi-fw-files-ok", static_cast<unsigned long long>(s.fw_files_ok), 32) &&
      setProperty("y35a-wifi-fw-error", static_cast<unsigned long long>(static_cast<uint32_t>(s.fw_error)), 32) &&
      setProperty("y35a-wifi-nv-error", static_cast<unsigned long long>(static_cast<uint32_t>(s.nv_error)), 32) &&
      setProperty("y35a-wifi-mmio-reads", 0ULL, 32) &&
      setProperty("y35a-wifi-mmio-writes", 0ULL, 32) &&
      setProperty("y35a-wifi-smd-state", "CLOSED") &&
      setProperty("y35a-wifi-stage3-plan-state", static_cast<unsigned long long>(_stage3.sm.state), 32) &&
      setProperty("y35a-wifi-stage3-plan-steps", static_cast<unsigned long long>(_stage3.sm.holds), 32) &&
      setProperty("y35a-wifi-stage3-status", static_cast<unsigned long long>(static_cast<uint32_t>(_stage3.status)), 32) &&
      setProperty("y35a-wifi-stage3-rollbacks", static_cast<unsigned long long>(_stage3.rollbacks), 32) &&
      setProperty("y35a-wifi-stage3-verified", false) &&
      setProperty("y35a-wifi-stage3-firmware-loaded", false) &&
      setProperty("y35a-wifi-stage3-smd-offsets-verified", false) &&
      setProperty("y35a-wifi-dtb10-window-count", static_cast<unsigned long long>(d.windows), 32) &&
      setProperty("y35a-wifi-dtb10-irq-count", static_cast<unsigned long long>(d.irqs), 32) &&
      setProperty("y35a-wifi-dtb10-clock-count", static_cast<unsigned long long>(d.clocks), 32) &&
      setProperty("y35a-wifi-dtb10-supply-count", static_cast<unsigned long long>(d.supplies), 32) &&
      setProperty("y35a-wifi-dtb10-pinctrl-count", static_cast<unsigned long long>(d.pin_states), 32) &&
      setProperty("y35a-wifi-dtb10-verified", false) &&
      setProperty("y35a-wifi-provenance", "UNVERIFIED_ON_PD1502");
}

bool QcomWcnssRoDevice::running() {
  if (_lock == nullptr) return false;
  IOLockLock(_lock);
  const bool ok = _started;
  IOLockUnlock(_lock);
  return ok;
}

bool QcomWcnssRoDevice::copySummary(qcom_wcnss_ro::Summary *out) {
  if (out == nullptr || _lock == nullptr) return false;
  IOLockLock(_lock);
  const bool ok = _started;
  if (ok) *out = _summary;
  IOLockUnlock(_lock);
  return ok;
}

void QcomWcnssRoDevice::stop(IOService *provider) {
  // IOService/client retain ownership keeps the lock alive until free().
  if (_lock != nullptr) {
    IOLockLock(_lock);
    _started = false;
    qcom_wcnss_ro::stage3Init(&_stage3);
    IOLockUnlock(_lock);
  }
  removeProperty("y35a-wifi-ro-enabled");
  ++native_qcom_wcnss_ro_stats.stops;
  super::stop(provider);
}

void QcomWcnssRoDevice::releaseResources() {
  if (_lock != nullptr) { IOLockFree(_lock); _lock = nullptr; }
  _started = false;
  _inputs = qcom_wcnss_ro::Inputs{};
  _stage3Request = qcom_wcnss_ro::Stage3Request{};
  qcom_wcnss_ro::stage3Init(&_stage3);
}

void QcomWcnssRoDevice::free() { releaseResources(); super::free(); }

IOReturn QcomWcnssRoDevice::newUserClient(task_t task, void *securityID, UInt32 type,
                                        OSDictionary *properties, IOUserClient **handler) {
  (void)properties;
  return newUserClient(task, securityID, type, handler);
}

IOReturn QcomWcnssRoDevice::newUserClient(task_t task, void *securityID, UInt32 type,
                                        IOUserClient **handler) {
  if (handler == nullptr) return kIOReturnBadArgument;
  *handler = nullptr;
  if (type != 0) return kIOReturnUnsupported;
  if (!running()) return kIOReturnNotReady;
  QcomWcnssRoUserClient *client = new QcomWcnssRoUserClient;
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
OSDefineMetaClassAndStructors(QcomWcnssRoUserClient, IOUserClient)

bool QcomWcnssRoUserClient::initWithTask(task_t task, void *securityID, UInt32 type) {
  _owner = nullptr;
  return type == 0 && super::initWithTask(task, securityID, type);
}

bool QcomWcnssRoUserClient::start(IOService *provider) {
  QcomWcnssRoDevice *device = OSDynamicCast(QcomWcnssRoDevice, provider);
  if (device == nullptr || !device->running() || !super::start(provider)) return false;
  device->retain();
  _owner = device;
  return true;
}

void QcomWcnssRoUserClient::stop(IOService *provider) { super::stop(provider); }
void QcomWcnssRoUserClient::free() {
  if (_owner != nullptr) { _owner->release(); _owner = nullptr; }
  super::free();
}
IOReturn QcomWcnssRoUserClient::clientClose() { terminate(); return kIOReturnSuccess; }

IOReturn QcomWcnssRoUserClient::clientMemoryForType(UInt32 type, IOOptionBits *options,
                                                 IOMemoryDescriptor **memory) {
  (void)type; (void)options;
  if (memory != nullptr) *memory = nullptr;
  return kIOReturnUnsupported;
}

IOReturn QcomWcnssRoUserClient::externalMethod(uint32_t selector, IOExternalMethodArguments *args,
                                             IOExternalMethodDispatch *dispatch, OSObject *target,
                                             void *reference) {
  using namespace qcom_wcnss_ro;
  (void)dispatch; (void)target; (void)reference;
  if (_owner == nullptr || !_owner->running() || isInactive()) return kIOReturnNotReady;
  if (args == nullptr || args->scalarInputCount != 0 || args->structureInputDescriptor != nullptr ||
      args->structureOutputDescriptor != nullptr || args->structureOutputSize != 0 ||
      args->asyncWakePort != MACH_PORT_NULL) return kIOReturnBadArgument;
  uint32_t count = 0;
  if (selector == kSelectorStatus) count = kStatusScalars;
  else if (selector == kSelectorTransport) count = kTransportScalars;
  else if (selector == kSelectorFrame) count = kFrameScalars;
  else return kIOReturnUnsupported;
  if (args->scalarOutput == nullptr || args->scalarOutputCount < count) return kIOReturnNoSpace;
  if (selector == kSelectorStatus && args->structureInputSize != 0) return kIOReturnBadArgument;
  if (selector != kSelectorStatus && (args->structureInput == nullptr ||
      args->structureInputSize == 0 || args->structureInputSize > 4096)) return kIOReturnBadArgument;
  // Clear only the actual output length, irrespective of the caller capacity.
  for (uint32_t i = 0; i < count; ++i) args->scalarOutput[i] = 0;
  args->scalarOutputCount = count;
  if (selector == kSelectorStatus) {
    Summary s = {};
    if (!_owner->copySummary(&s)) return kIOReturnNotReady;
    const uint64_t values[] = {s.version, 1, s.fw_files_seen, s.fw_files_ok,
      static_cast<uint32_t>(s.fw_error), static_cast<uint32_t>(s.nv_error), s.nv_bytes,
      s.nv_body_bytes, s.nv_trailing_zero, s.inputs_verified, s.hardware_ready,
      s.smd_state, s.mmio_reads, s.mmio_writes};
    static_assert(sizeof(values) / sizeof(values[0]) == kStatusScalars,
                  "QcomWcnssRoDevice status scalar count mismatch");
    for (uint32_t i = 0; i < count; ++i) args->scalarOutput[i] = values[i];
  } else if (selector == kSelectorTransport) {
    TransportSummary s = {};
    if (inspectTransport(static_cast<const uint8_t *>(args->structureInput),
                         args->structureInputSize, &s) != 0) return kIOReturnBadArgument;
    args->scalarOutput[0] = s.smd_payload_bytes; args->scalarOutput[1] = s.smd_type;
    args->scalarOutput[2] = s.wdi_type; args->scalarOutput[3] = s.wdi_version;
    args->scalarOutput[4] = s.wdi_bytes;
  } else {
    FrameSummary s = {};
    if (inspectFrame(static_cast<const uint8_t *>(args->structureInput),
                     args->structureInputSize, &s) != 0) return kIOReturnBadArgument;
    args->scalarOutput[0] = s.type; args->scalarOutput[1] = s.subtype;
    args->scalarOutput[2] = s.header_bytes; args->scalarOutput[3] = s.body_bytes;
  }
  return kIOReturnSuccess;
}
#pragma pop_macro("super")
