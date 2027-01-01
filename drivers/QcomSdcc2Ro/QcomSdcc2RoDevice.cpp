// SPDX-License-Identifier: BSD-2-Clause-Patent
// Read-only staging service for SDCC2. No hardware writes, mappings, DMA,
// IRQs, clocks, regulators, GPIO, card commands or data writes.
#include "QcomSdcc2RoDevice.h"
#include <pexpert/pexpert.h>

extern "C" { QcomSdcc2RoStats native_qcom_sdcc2_ro_stats = {}; }

#pragma push_macro("super")
#undef super
#define super IOService
OSDefineMetaClassAndStructors(QcomSdcc2RoDevice, IOService)

bool QcomSdcc2RoDevice::init(OSDictionary *dictionary) {
  _lock = nullptr;
  _bootargs_capacity = 0u;
  _dtb_identity_attested = 0u;
  _hc_access_attested = 0u;
  _read = nullptr;
  _ctx = nullptr;
  _started = false;
  qcom_sdcc2_ro::zeroBytes(_bootargs, sizeof(_bootargs));
  qcom_sdcc2_ro::clearSummary(&_summary);
  qcom_sdcc2_ro::clearStage3Plan(&_stage3);
  return super::init(dictionary);
}

IOReturn QcomSdcc2RoDevice::configureStage3Plan(const sdcc2_s3_config *config) {
  if (_started || _lock != nullptr) return kIOReturnNotPermitted;
  const int rc = qcom_sdcc2_ro::configureStage3Plan(
      _bootargs, _bootargs_capacity, config, &_stage3);
  if (rc == qcom_sdcc2_ro::kGateClosed || rc == qcom_sdcc2_ro::kNotReady)
    return kIOReturnNotPermitted;
  return rc == qcom_sdcc2_ro::kSuccess ? kIOReturnSuccess : kIOReturnBadArgument;
}

int QcomSdcc2RoDevice::stepStage3Plan(uint32_t delta_ms, unsigned raw,
                                    unsigned sample_valid, int request,
                                    sdcc2_s3_result *out) {
  if (out != nullptr)
    sdcc2_s3_safe_result(out, SDCC2_S3_REJECTED_BAD_STATE);
  if (_lock == nullptr) return qcom_sdcc2_ro::kNotReady;
  IOLockLock(_lock);
  const int rc = _started ? qcom_sdcc2_ro::advanceStage3Plan(
      &_stage3, delta_ms, raw, sample_valid, request, out)
      : qcom_sdcc2_ro::kNotReady;
  IOLockUnlock(_lock);
  return rc;
}

IOReturn QcomSdcc2RoDevice::configureReadOnly(const char *bootargs,
                                             size_t capacity,
                                             unsigned dtb_identity_attested,
                                             unsigned hc_access_attested,
                                             y35a_sdcc2_read_fn read, void *ctx) {
  if (_started || _lock != nullptr) return kIOReturnNotPermitted;
  if (bootargs == nullptr || capacity == 0u ||
      capacity > Y35A_SDCC2_BOOTARGS_MAX)
    return kIOReturnBadArgument;
  qcom_sdcc2_ro::zeroBytes(_bootargs, sizeof(_bootargs));
  qcom_sdcc2_ro::copyBytes(_bootargs, bootargs, capacity);
  _bootargs_capacity = capacity;
  _dtb_identity_attested = dtb_identity_attested;
  _hc_access_attested = hc_access_attested;
  _read = read;
  _ctx = ctx;
  return kIOReturnSuccess;
}

bool QcomSdcc2RoDevice::start(IOService *provider) {
  using namespace qcom_sdcc2_ro;
  // Invariant: the gate is decided before superclass, allocation, callback
  // and property publication. A closed gate performs zero reads.
  if (!gateOpen(_bootargs, _bootargs_capacity)) return false;
  if (_stage3.configured && !stage3GateOpen(_bootargs, _bootargs_capacity))
    return false;
  if (provider == nullptr || _lock != nullptr || !super::start(provider))
    return false;
  ++native_qcom_sdcc2_ro_stats.starts;
  _lock = IOLockAlloc();
  if (_lock == nullptr) { super::stop(provider); return false; }
  y35a_sdcc2_ro_config cfg;
  (void)makeConfig(_bootargs, _bootargs_capacity, _dtb_identity_attested,
                   _hc_access_attested, _read, _ctx, &cfg);
  (void)readSnapshot(&cfg, &_summary);
  _read = nullptr;
  _ctx = nullptr;
  qcom_sdcc2_ro::zeroBytes(_bootargs, sizeof(_bootargs));
  _bootargs_capacity = 0u;
  if (!publishProperties()) {
    releaseResources();
    super::stop(provider);
    return false;
  }
  IOLockLock(_lock);
  _started = true;
  IOLockUnlock(_lock);
  registerService();
  ++native_qcom_sdcc2_ro_stats.registered;
  return true;
}

bool QcomSdcc2RoDevice::publishProperties() {
  const qcom_sdcc2_ro::Summary &s = _summary;
  return setProperty("y35a-sdcc2-mode", "ioservice-ro-shell") &&
      setProperty("y35a-sdcc2-ro-enabled", true) &&
      setProperty("y35a-sdcc2-node", qcom_sdcc2_ro::kDtbNode) &&
      setProperty("y35a-sdcc2-verified", false) &&
      setProperty("y35a-sdcc2-status", static_cast<unsigned long long>(static_cast<uint32_t>(s.status)), 32) &&
      setProperty("y35a-sdcc2-valid-mask", static_cast<unsigned long long>(s.valid_mask), 32) &&
      setProperty("y35a-sdcc2-reads-attempted", static_cast<unsigned long long>(s.reads_attempted), 32) &&
      setProperty("y35a-sdcc2-reads-ok", static_cast<unsigned long long>(s.reads_ok), 32) &&
      setProperty("y35a-sdcc2-failed-index", static_cast<unsigned long long>(s.failed_index), 32) &&
      setProperty("y35a-sdcc2-mmio-writes", 0ULL, 32) &&
      setProperty("y35a-sdcc2-card-writes", 0ULL, 32) &&
      setProperty("y35a-sdcc2-power-switches", 0ULL, 32) &&
      setProperty("y35a-sdcc2-provenance", qcom_sdcc2_ro::kProvenance);
}

bool QcomSdcc2RoDevice::running() {
  if (_lock == nullptr) return false;
  IOLockLock(_lock);
  const bool ok = _started;
  IOLockUnlock(_lock);
  return ok;
}

bool QcomSdcc2RoDevice::copySummary(qcom_sdcc2_ro::Summary *out) {
  if (out == nullptr || _lock == nullptr) return false;
  IOLockLock(_lock);
  const bool ok = _started;
  if (ok) *out = _summary;
  IOLockUnlock(_lock);
  return ok;
}

void QcomSdcc2RoDevice::stop(IOService *provider) {
  if (_lock != nullptr) {
    IOLockLock(_lock);
    _started = false;
    qcom_sdcc2_ro::stopStage3Plan(&_stage3);
    IOLockUnlock(_lock);
  }
  removeProperty("y35a-sdcc2-ro-enabled");
  ++native_qcom_sdcc2_ro_stats.stops;
  super::stop(provider);
}

void QcomSdcc2RoDevice::releaseResources() {
  qcom_sdcc2_ro::stopStage3Plan(&_stage3);
  if (_lock != nullptr) { IOLockFree(_lock); _lock = nullptr; }
  _started = false;
  _read = nullptr;
  _ctx = nullptr;
  _bootargs_capacity = 0u;
  qcom_sdcc2_ro::zeroBytes(_bootargs, sizeof(_bootargs));
}

void QcomSdcc2RoDevice::free() { releaseResources(); super::free(); }
#pragma pop_macro("super")
