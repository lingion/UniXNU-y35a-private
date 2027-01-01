// SPDX-License-Identifier: BSD-2-Clause-Patent
//
// QcomGpuA306Driver.cpp -- Adreno 306 M1/M2a strictly read-only IOKit shell
// with in-memory PM4 ring/IB1/fence state machine and UserClient skeleton.
//
// Zero MMIO writes, zero raw MMIO dereferences, zero libc calls, zero dynamic
// allocation on the externalMethod path. All bus reads go solely through an
// explicitly injected Read32Ops callback; when unbound, the probe fails closed
// with zero bus reads.

#include <IOKit/IOBufferMemoryDescriptor.h>
#include <IOKit/IOLib.h>
#include <IOKit/IOLocks.h>
#include <IOKit/IOMemoryDescriptor.h>
#include <IOKit/IOService.h>
#include <IOKit/IOUserClient.h>
#include <libkern/c++/OSArray.h>
#include <libkern/c++/OSBoolean.h>
#include <libkern/c++/OSDictionary.h>
#include <libkern/c++/OSNumber.h>
#include <libkern/c++/OSString.h>
#include <mach/vm_param.h>
#include <pexpert/pexpert.h>

#include "QcomGpuA306Driver.h"
#include "y35a_a306_uc_adapter_v1.inc"

extern "C" {
qcom_gpu_a306_driver::DriverStats native_qcom_gpu_a306_stats = {};
}

namespace qcom_gpu_a306_driver {

namespace {

const char kLogPrefix[] = "Y35A-A306: ";

enum LogKind {
  kLogStart = 0,
  kLogProbe = 1,
  kLogClient = 2,
  kLogMemory = 3,
  kLogSelector = 4,
  kLogKindCount = 5
};

uint32_t g_logLines[kLogKindCount];

bool budgetAllow(LogKind kind) {
  if (g_logLines[kind] >= kLogLinesPerPhase) {
    native_qcom_gpu_a306_stats.logs_suppressed++;
    return false;
  }
  g_logLines[kind]++;
  native_qcom_gpu_a306_stats.logs_written++;
  return true;
}

void zeroBytes(void *dst, size_t n) {
  uint8_t *p = static_cast<uint8_t *>(dst);
  for (size_t i = 0u; i < n; ++i) {
    p[i] = 0u;
  }
}

void copyBytes(void *dst, const void *src, size_t n) {
  uint8_t *d = static_cast<uint8_t *>(dst);
  const uint8_t *s = static_cast<const uint8_t *>(src);
  for (size_t i = 0u; i < n; ++i) {
    d[i] = s[i];
  }
}

void storeLe32(uint8_t *dst, uint32_t v) {
  dst[0] = static_cast<uint8_t>(v & 0xffu);
  dst[1] = static_cast<uint8_t>((v >> 8) & 0xffu);
  dst[2] = static_cast<uint8_t>((v >> 16) & 0xffu);
  dst[3] = static_cast<uint8_t>((v >> 24) & 0xffu);
}

/* RAM-only shadow fence memory callbacks for y35a_a306_rf_fence_arm/poll.
 * Strictly operate on caller-owned host/kernel RAM; zero MMIO access. */
int shadowFenceRead(void *ctx, void *slot, uint32_t *out) {
  (void)ctx;
  if (slot == nullptr || out == nullptr) {
    return -1;
  }
  *out = static_cast<const ShadowFenceSlot *>(slot)->word;
  return 0;
}

int shadowFenceStore(void *ctx, void *slot, uint32_t value) {
  (void)ctx;
  if (slot == nullptr) {
    return -1;
  }
  static_cast<ShadowFenceSlot *>(slot)->word = value;
  return 0;
}

void shadowFenceFence(void *ctx) {
  /* Pure RAM shadow mode: no device DMA or hardware barrier required. */
  (void)ctx;
}

y35a_a306_rf_fence_mem makeShadowFenceMem() {
  y35a_a306_rf_fence_mem m;
  m.ctx = nullptr;
  m.read_word = &shadowFenceRead;
  m.write_word = &shadowFenceStore;
  m.barrier = &shadowFenceFence;
  return m;
}

IOReturn rfStatusToIOReturn(y35a_a306_rf_status s) {
  switch (s) {
    case Y35A_A306_RF_OK:
      return kIOReturnSuccess;
    case Y35A_A306_RF_ARGUMENT:
    case Y35A_A306_RF_NON_POWER_OF_TWO:
    case Y35A_A306_RF_CAPACITY_RANGE:
    case Y35A_A306_RF_UNALIGNED:
    case Y35A_A306_RF_OVERFLOW:
    case Y35A_A306_RF_RANGE:
    case Y35A_A306_RF_BAD_TARGET:
    case Y35A_A306_RF_RING_OVERLAP:
    case Y35A_A306_RF_IB1_ZERO:
    case Y35A_A306_RF_BAD_COUNT:
    case Y35A_A306_RF_BAD_REGISTER:
      return kIOReturnBadArgument;
    case Y35A_A306_RF_BAD_OPCODE:
      return kIOReturnUnsupported;
    case Y35A_A306_RF_FULL:
    case Y35A_A306_RF_PENDING:
    case Y35A_A306_RF_NOT_READY:
      return kIOReturnNotReady;
    case Y35A_A306_RF_HUNG:
    case Y35A_A306_RF_TIMEOUT:
    case Y35A_A306_RF_FENCE_AHEAD:
    case Y35A_A306_RF_FENCE_EXHAUSTED:
    case Y35A_A306_RF_IO:
    default:
      return kIOReturnError;
  }
}

bool setDictU32(OSDictionary *dict, const char *key, uint32_t value) {
  OSNumber *n = OSNumber::withNumber(static_cast<unsigned int>(value), 32u);
  if (n == nullptr) {
    return false;
  }
  const bool ok = dict->setObject(key, n);
  n->release();
  return ok;
}

bool setDictStr(OSDictionary *dict, const char *key, const char *value) {
  if (value == nullptr) {
    value = "unknown";
  }
  OSString *s = OSString::withCString(value);
  if (s == nullptr) {
    return false;
  }
  const bool ok = dict->setObject(key, s);
  s->release();
  return ok;
}

bool setDictBool(OSDictionary *dict, const char *key, bool value) {
  return dict->setObject(key, value ? kOSBooleanTrue : kOSBooleanFalse);
}

const char *chipSourceName(y35a_a306_gpu_ro_chip_source src) {
  switch (src) {
    case Y35A_A306_GPU_RO_CHIP_SOURCE_NONE:
      return "none";
    case Y35A_A306_GPU_RO_CHIP_SOURCE_DT:
      return "dt";
    case Y35A_A306_GPU_RO_CHIP_SOURCE_REGISTER:
      return "register";
    default:
      return "unknown";
  }
}

const char *gradeName(unsigned grade) {
  return grade == static_cast<unsigned>(Y35A_A306_CB_RO_GRADE_VERIFIED_CANDIDATE)
             ? "VERIFIED_CANDIDATE"
             : "READBACK_ONLY";
}

}  // namespace

/* Resolves a compact y35a_g bitmap gate. The legacy key stays explicit and
 * wins when present; a rejected command line closes every gate. */
static int gateBitmapOrLegacy(const BootArgOps *ops, const char *key,
                              uint32_t bit) {
  uint32_t value = 0u;
  const int present = ops->parse(key, &value, static_cast<int>(sizeof(value)));
  if (ops->boot_args == nullptr) {
    return (present != 0 && value == 1u) ? 1 : 0;
  }
  struct y35a_gate_state state;
  if (y35a_gate_parse(ops->boot_args(), Y35A_CMDLINE_FIELD_SIZE, &state) != 0) {
    return 0;
  }
  if (present != 0) {
    return (present != 0 && value == 1u) ? 1 : 0;
  }
  return y35a_gate_enabled(&state, bit) ? 1 : 0;
}

int gateOpenFromBootArg(const BootArgOps *ops) {
  if (ops == nullptr || ops->parse == nullptr) {
    return 0;
  }
  return gateBitmapOrLegacy(ops, kBootArgGateKey, Y35A_GATE_GPU_A306_RO);
}

int ucDryRunOpenFromBootArg(const BootArgOps *ops) {
  if (ops == nullptr || ops->parse == nullptr) {
    return 0;
  }
  return gateBitmapOrLegacy(ops, kBootArgUcDryRunKey, Y35A_GATE_GPU_A306_UC_DRYRUN);
}

void resetLogBudgetsForTest() {
  for (uint32_t i = 0u; i < kLogKindCount; ++i) {
    g_logLines[i] = 0u;
  }
}

}  // namespace qcom_gpu_a306_driver

/* ================================================================== */
/* QcomGpuA306Device                                                  */
/* ================================================================== */

#pragma push_macro("super")
#undef super
#define super IOService
OSDefineMetaClassAndStructors(QcomGpuA306Device, IOService)

bool QcomGpuA306Device::init(OSDictionary *dictionary) {
  using namespace qcom_gpu_a306_driver;
  if (!super::init(dictionary)) {
    return false;
  }
  _lock = nullptr;
  zeroBytes(&_readOps, sizeof(_readOps));
  _roBound = false;
  _roProbeAttempted = false;
  y35a_a306_gpu_ro_zero(&_roResult);
  /* No callback is bound yet: "unbound", not a hardware read failure. */
  _roResult.status = Y35A_A306_GPU_RO_STOP_CALLBACK_UNBOUND;
  a306_s2_init(&_stage2Result);
  zeroBytes(_roLine, sizeof(_roLine));
  _roLineLen = 0u;

  _ringCfg.base_pa = kShadowRingBasePa;
  _ringCfg.iova_base = kShadowIovaBase;
  _ringCfg.iova_size = kShadowIovaSize;
  _ringCfg.hang_limit = Y35A_A306_RF_DEFAULT_HANG_LIMIT;

  _ringMem = nullptr;
  _ringWords = nullptr;
  zeroBytes(&_ring, sizeof(_ring));
  _shadowFence.word = 0u;
  _statusMem = nullptr;
  _statusBytes = nullptr;
  _ucRingMem = nullptr;
  _ucRingWords = nullptr;
  zeroBytes(&_ucState, sizeof(_ucState));
  _ucStatePresent = false;
  _ucDryRunOpen = 0u;
  _started = false;
  _clients = 0u;
  return true;
}

void QcomGpuA306Device::releaseResources() {
  if (_ucRingMem != nullptr) {
    _ucRingMem->release();
    _ucRingMem = nullptr;
  }
  _ucRingWords = nullptr;
  qcom_gpu_a306_driver::zeroBytes(&_ucState, sizeof(_ucState));
  _ucStatePresent = false;
  _ucDryRunOpen = 0u;
  if (_statusMem != nullptr) {
    _statusMem->release();
    _statusMem = nullptr;
  }
  _statusBytes = nullptr;
  if (_ringMem != nullptr) {
    _ringMem->release();
    _ringMem = nullptr;
  }
  _ringWords = nullptr;
  qcom_gpu_a306_driver::zeroBytes(&_ring, sizeof(_ring));
  _shadowFence.word = 0u;
  if (_lock != nullptr) {
    IOLockFree(_lock);
    _lock = nullptr;
  }
}

void QcomGpuA306Device::free() {
  releaseResources();
  super::free();
}

IOReturn QcomGpuA306Device::setRead32Ops(const qcom_gpu_a306_driver::Read32Ops *ops) {
  if (ops != nullptr && ops->read32 == nullptr) {
    return kIOReturnBadArgument;
  }
  if (_lock != nullptr) {
    IOLockLock(_lock);
  }
  if (ops == nullptr) {
    qcom_gpu_a306_driver::zeroBytes(&_readOps, sizeof(_readOps));
    _roBound = false;
  } else {
    _readOps = *ops;
    _roBound = true;
  }
  refreshUcGatesLocked();
  if (_lock != nullptr) {
    IOLockUnlock(_lock);
  }
  return kIOReturnSuccess;
}

IOReturn QcomGpuA306Device::setShadowRingConfig(
    const qcom_gpu_a306_driver::ShadowRingConfig *cfg) {
  if (cfg == nullptr) {
    return kIOReturnBadArgument;
  }
  if (_started) {
    return kIOReturnNotPermitted;
  }
  if (y35a_a306_rf_base_check(cfg->base_pa, qcom_gpu_a306_driver::kRingWords) != Y35A_A306_RF_OK) {
    return kIOReturnBadArgument;
  }
  if (y35a_a306_rf_window_check(cfg->iova_base, cfg->iova_size) != Y35A_A306_RF_OK) {
    return kIOReturnBadArgument;
  }
  _ringCfg = *cfg;
  return kIOReturnSuccess;
}

bool QcomGpuA306Device::failStart(IOService *provider) {
  using namespace qcom_gpu_a306_driver;
  _started = false;
  releaseResources();
  native_qcom_gpu_a306_stats.start_failures++;
  super::stop(provider);
  if (budgetAllow(kLogStart)) {
    IOLog("%sstart failed: resource or property setup error, not registered\n", kLogPrefix);
  }
  return false;
}

bool QcomGpuA306Device::start(IOService *provider) {
  using namespace qcom_gpu_a306_driver;

  native_qcom_gpu_a306_stats.start_calls++;

  /* Gate check MUST come first: closed gate => immediate false return with
   * zero registration, zero allocation, zero property, zero log, zero MMIO. */
  BootArgOps bootOps;
  bootOps.parse = &PE_parse_boot_argn;
  bootOps.boot_args = &PE_boot_args;
  if (gateOpenFromBootArg(&bootOps) == 0) {
    native_qcom_gpu_a306_stats.gate_closed++;
    return false;
  }

  if (!super::start(provider)) {
    native_qcom_gpu_a306_stats.start_failures++;
    return false;
  }

  _lock = IOLockAlloc();
  if (_lock == nullptr) {
    return failStart(provider);
  }

  _ringMem = IOBufferMemoryDescriptor::withOptions(
      kIODirectionInOut, kRingBytes, page_size);
  if (_ringMem == nullptr) {
    return failStart(provider);
  }
  _ringWords = static_cast<uint32_t *>(_ringMem->getBytesNoCopy());
  if (_ringWords == nullptr || _ringMem->getLength() < kRingBytes) {
    return failStart(provider);
  }
  zeroBytes(_ringWords, kRingBytes);

  if (y35a_a306_rf_ring_init(&_ring, _ringWords, kRingWords,
                             _ringCfg.base_pa, _ringCfg.iova_base,
                             _ringCfg.iova_size, _ringCfg.hang_limit) != Y35A_A306_RF_OK) {
    return failStart(provider);
  }

  _statusMem = IOBufferMemoryDescriptor::withOptions(
      kIODirectionOut | kIOMemoryKernelUserShared, kStatusSnapshotBytes, page_size);
  if (_statusMem == nullptr) {
    return failStart(provider);
  }
  _statusBytes = static_cast<uint8_t *>(_statusMem->getBytesNoCopy());
  if (_statusBytes == nullptr || _statusMem->getLength() < kStatusSnapshotBytes) {
    return failStart(provider);
  }
  zeroBytes(_statusBytes, kStatusSnapshotBytes);

  /* v140 UserClient contract state: allocated only when the dry-run boot
   * arg is on. Default-off keeps the RO shell's allocation surface intact.
   * The contract ring is a private RAM copy; it never shares _ringWords. */
  _ucDryRunOpen = static_cast<uint32_t>(ucDryRunOpenFromBootArg(&bootOps));
  if (_ucDryRunOpen != 0u) {
    _ucRingMem = IOBufferMemoryDescriptor::withOptions(
        kIODirectionInOut, kRingBytes, page_size);
    if (_ucRingMem == nullptr) {
      return failStart(provider);
    }
    _ucRingWords = static_cast<uint32_t *>(_ucRingMem->getBytesNoCopy());
    if (_ucRingWords == nullptr || _ucRingMem->getLength() < kRingBytes) {
      return failStart(provider);
    }
    zeroBytes(_ucRingWords, kRingBytes);
    if (y35a_a306_uc_core_init(&_ucState, _ucRingWords, kRingWords,
                               _ringCfg.base_pa, _ringCfg.iova_base,
                               _ringCfg.iova_size, _ringCfg.hang_limit) != 0) {
      return failStart(provider);
    }
    _ucStatePresent = true;
  }

  /* Execute M1/M2a strictly read-only probe (fails closed with 0 reads if unbound). */
  lockState();
  runRoProbeLocked();
  refreshStatusPageLocked();
  unlockState();

  if (!publishProperties()) {
    return failStart(provider);
  }

  _started = true;
  if (_ucStatePresent) {
    lockState();
    refreshUcGatesLocked();
    unlockState();
  }
  registerService();
  native_qcom_gpu_a306_stats.registered++;

  if (budgetAllow(kLogStart)) {
    IOLog("%sstarted M1/M2a RO shell (IOService, NOT IOAccelerator, zero MMIO writes)\n",
          kLogPrefix);
  }
  if (_roLineLen > 0u && budgetAllow(kLogProbe)) {
    IOLog("%s%s", kLogPrefix, _roLine);
  }
  return true;
}

void QcomGpuA306Device::stop(IOService *provider) {
  native_qcom_gpu_a306_stats.stop_calls++;
  if (_lock != nullptr) {
    IOLockLock(_lock);
    _started = false;
    refreshUcGatesLocked();
    IOLockUnlock(_lock);
  } else {
    _started = false;
  }
  super::stop(provider);
}

void QcomGpuA306Device::refreshUcGatesLocked() {
  if (!_ucStatePresent) {
    return;
  }
  y35a_a306_uc_core_set_gate(&_ucState, Y35A_A306_UC_GATE_STARTED,
                             _started ? 1 : 0);
  y35a_a306_uc_core_set_gate(&_ucState, Y35A_A306_UC_GATE_RO_PASS,
                             _roResult.status == Y35A_A306_GPU_RO_OK ? 1 : 0);
  y35a_a306_uc_core_set_gate(&_ucState, Y35A_A306_UC_GATE_RO_BOUND,
                             _roBound ? 1 : 0);
  y35a_a306_uc_core_set_gate(&_ucState, Y35A_A306_UC_GATE_DRYRUN,
                             _ucDryRunOpen != 0u ? 1 : 0);
  y35a_a306_uc_core_set_gate(
      &_ucState, Y35A_A306_UC_GATE_CHIP_SRC_DT,
      _roResult.chip_id_source == Y35A_A306_GPU_RO_CHIP_SOURCE_DT ? 1 : 0);
  y35a_a306_uc_core_set_gate(
      &_ucState, Y35A_A306_UC_GATE_CHIP_SRC_REG,
      _roResult.chip_id_source == Y35A_A306_GPU_RO_CHIP_SOURCE_REGISTER ? 1 : 0);
  /* The chip id reported to the client is the RO probe's observed value,
   * never the expected constant: the source tri-state travels with it and
   * NONE keeps the core's chip_id at 0 with CHIP_ID_UNVERIFIED. */
  {
    uint32_t src = Y35A_A306_UC_CHIP_SOURCE_NONE;
    if (_roResult.chip_id_source == Y35A_A306_GPU_RO_CHIP_SOURCE_DT) {
      src = Y35A_A306_UC_CHIP_SOURCE_DT;
    } else if (_roResult.chip_id_source == Y35A_A306_GPU_RO_CHIP_SOURCE_REGISTER) {
      src = Y35A_A306_UC_CHIP_SOURCE_REGISTER;
    }
    y35a_a306_uc_core_set_chip_id(&_ucState, _roResult.chip_id, src);
  }
}

void QcomGpuA306Device::lockState() {
  if (_lock != nullptr) {
    IOLockLock(_lock);
  }
}

void QcomGpuA306Device::unlockState() {
  if (_lock != nullptr) {
    IOLockUnlock(_lock);
  }
}

bool QcomGpuA306Device::startedLocked() const {
  return _started;
}

void QcomGpuA306Device::runRoProbeLocked() {
  using namespace qcom_gpu_a306_driver;
  _roProbeAttempted = true;
  native_qcom_gpu_a306_stats.ro_probes++;
  y35a_a306_gpu_ro_zero(&_roResult);

  if (!_roBound || _readOps.read32 == nullptr) {
    /* Distinguish "callback never bound" from a hardware zero: no bus read
     * was attempted, so no value is reported (reads stays 0). */
    _roResult.status = Y35A_A306_GPU_RO_STOP_CALLBACK_UNBOUND;
    _roResult.stage = Y35A_A306_GPU_RO_STAGE_NONE;
    native_qcom_gpu_a306_stats.ro_unbound++;
    native_qcom_gpu_a306_stats.ro_fail++;
    _roLineLen = y35a_a306_gpu_ro_line(&_roResult, _roLine, sizeof(_roLine));
    return;
  }

  y35a_a306_gpu_ro_ctx ctx = y35a_a306_gpu_ro_preset_v1();
  ctx.cookie = _readOps.cookie;
  ctx.mmio_read32 = _readOps.read32;
  if (_readOps.gdsc_pa != 0u) {
    ctx.gdsc_pa = _readOps.gdsc_pa;
  }
  if (_readOps.rbbm_status_pa != 0u) {
    ctx.rbbm_status_pa = _readOps.rbbm_status_pa;
  }
  if (_readOps.rbbm_idle_mask != 0u) {
    ctx.rbbm_idle_mask = _readOps.rbbm_idle_mask;
    ctx.rbbm_idle_value = _readOps.rbbm_idle_value;
  }
  ctx.chip_id_pa = _readOps.chip_id_pa;
  /* An expected constant is not evidence of a caller-supplied DT value. */
  ctx.dt_chip_id = _readOps.dt_chip_id;
  if (_readOps.expected_chip_id != 0u) {
    ctx.expected_chip_id = _readOps.expected_chip_id;
  }
  ctx.probe_s2cr = _readOps.probe_s2cr;
  /* Sixth clock slot: default 0 means UNBOUND, so the probe fails closed
   * with CLOCK_UNBOUND and zero bus reads until the caller attests a
   * verified gtcu_iface CBCR address. */
  ctx.gtcu_iface_pa = _readOps.gtcu_iface_pa;

  /* Compile-time dispatch. Default (A306_S2_PLAN_ENABLE != 1) keeps the
   * legacy six-clock fail-closed verifier. Only an explicit
   * -DA306_S2_PLAN_ENABLE=1 build routes through the Stage-2 observation
   * bridge (caller-attested evidence, paired bounded samples, GDSC and
   * RBBM_CHIP_ID gates). An observation match does not authorize SMMU,
   * firmware or hardware submit. */
#if A306_S2_PLAN_ENABLE == 1
  const y35a_a306_gpu_ro_status rc = y35a_a306_gpu_ro_verify_stage2(
      &ctx, &_readOps.stage2, &_stage2Result, &_roResult);
#else
  const y35a_a306_gpu_ro_status rc = y35a_a306_gpu_ro_verify(&ctx, &_roResult);
#endif
  if (rc == Y35A_A306_GPU_RO_OK) {
    native_qcom_gpu_a306_stats.ro_pass++;
  } else {
    native_qcom_gpu_a306_stats.ro_fail++;
    if (rc == Y35A_A306_GPU_RO_CLOCK_UNBOUND) {
      native_qcom_gpu_a306_stats.ro_clk_unbound++;
    }
  }
  _roLineLen = y35a_a306_gpu_ro_line(&_roResult, _roLine, sizeof(_roLine));
}

void QcomGpuA306Device::encodeStatusSnapshotLocked(
    uint8_t out[qcom_gpu_a306_driver::kStatusSnapshotBytes]) const {
  using namespace qcom_gpu_a306_driver;
  zeroBytes(out, kStatusSnapshotBytes);

  uint32_t flags = 0u;
  if (_roBound) {
    flags |= kFlagRoCallbackBound;
  }
  if (_roResult.cb_called != 0u) {
    flags |= kFlagCbCalled;
  }
  if (_roResult.cb.criteria_pass != 0u) {
    flags |= kFlagCbCriteriaPass;
  }
  if (_roResult.status == Y35A_A306_GPU_RO_OK) {
    flags |= kFlagRoProbePassed;
  }
  if (_roResult.clocks_bound == Y35A_A306_GPU_RO_CLOCK_COUNT) {
    flags |= kFlagClocksBound;
  }

  storeLe32(out + 0u, kSnapshotVersion);
  storeLe32(out + 4u, static_cast<uint32_t>(_roResult.status));
  storeLe32(out + 8u, static_cast<uint32_t>(_roResult.stage));
  storeLe32(out + 12u, static_cast<uint32_t>(_roResult.reads));
  storeLe32(out + 16u, _roResult.gdsc);
  storeLe32(out + 20u, static_cast<uint32_t>(_roResult.clocks_running));
  storeLe32(out + 24u, _roResult.rbbm_status);
  storeLe32(out + 28u, _roResult.chip_id);
  storeLe32(out + 32u, static_cast<uint32_t>(_roResult.chip_id_source));
  storeLe32(out + 36u, static_cast<uint32_t>(_roResult.cb.status));
  storeLe32(out + 40u, static_cast<uint32_t>(_roResult.cb.bits));
  storeLe32(out + 44u, static_cast<uint32_t>(_roResult.cb.grade));
  storeLe32(out + 48u, static_cast<uint32_t>(_roResult.cb.nz));
  storeLe32(out + 52u, static_cast<uint32_t>(_roResult.cb.distinct));
  storeLe32(out + 56u, static_cast<uint32_t>(_roResult.cb.distinct_all));
  storeLe32(out + 60u, static_cast<uint32_t>(_roResult.cb.low3_distinct));
  storeLe32(out + 64u, static_cast<uint32_t>(_roResult.cb.s2cr_probed));
  storeLe32(out + 68u, static_cast<uint32_t>(_roResult.cb.cbar_probed_mask));
  storeLe32(out + 72u, _roResult.cb.cbar_pa[0]);
  storeLe32(out + 76u, _roResult.cb.cbar_pa[1]);
  storeLe32(out + 80u, _roResult.cb.cbar_cbndx[0]);
  storeLe32(out + 84u, _roResult.cb.cbar_cbndx[1]);
  storeLe32(out + 88u, _roResult.cb.cbar[0]);
  storeLe32(out + 92u, _roResult.cb.cbar[1]);
  storeLe32(out + 96u, 0u);  /* mmio_writes_allowed = 0 */
  storeLe32(out + 100u, 0u); /* hw_submit_enabled = 0 */
  storeLe32(out + 104u, static_cast<uint32_t>(y35a_a306_rf_ring_valid(&_ring)));
  storeLe32(out + 108u, _ring.pending ? 1u : 0u);
  storeLe32(out + 112u, _ring.hung ? 1u : 0u);
  storeLe32(out + 116u, _ring.retired_token);
  storeLe32(out + 120u, flags);
  storeLe32(out + 124u, 0u); /* reserved; layout kept byte-stable */
}

void QcomGpuA306Device::encodeRingSnapshotLocked(
    uint8_t out[qcom_gpu_a306_driver::kRingSnapshotBytes]) const {
  using namespace qcom_gpu_a306_driver;
  zeroBytes(out, kRingSnapshotBytes);
  y35a_a306_rf_snapshot snap;
  zeroBytes(&snap, sizeof(snap));
  (void)y35a_a306_rf_snapshot_read(&_ring, &snap);

  storeLe32(out + 0u, snap.valid ? 1u : 0u);
  storeLe32(out + 4u, static_cast<uint32_t>(snap.capacity));
  storeLe32(out + 8u, static_cast<uint32_t>(snap.rptr));
  storeLe32(out + 12u, static_cast<uint32_t>(snap.wptr));
  storeLe32(out + 16u, static_cast<uint32_t>(snap.used_words));
  storeLe32(out + 20u, static_cast<uint32_t>(snap.free_words));
  storeLe32(out + 24u, snap.pending ? 1u : 0u);
  storeLe32(out + 28u, snap.hung ? 1u : 0u);
  storeLe32(out + 32u, snap.next_token);
  storeLe32(out + 36u, snap.retired_token);
  storeLe32(out + 40u, snap.pending_token);
  storeLe32(out + 44u, snap.packets);
  storeLe32(out + 48u, snap.pad_packets);
  storeLe32(out + 52u, snap.wraps);
  storeLe32(out + 56u, static_cast<uint32_t>(snap.last_status));
  storeLe32(out + 60u, 0u); /* hw_submit_enabled = 0 */
}

void QcomGpuA306Device::refreshStatusPageLocked() {
  if (_statusBytes != nullptr) {
    encodeStatusSnapshotLocked(_statusBytes);
  }
}

size_t QcomGpuA306Device::formatProbeLineLocked(
    char out[Y35A_A306_GPU_RO_LINE_CAP]) const {
  if (out == nullptr) {
    return 0u;
  }
  if (_roLineLen == 0u || _roLineLen >= Y35A_A306_GPU_RO_LINE_CAP) {
    out[0] = '\0';
    return 0u;
  }
  qcom_gpu_a306_driver::copyBytes(out, _roLine, _roLineLen + 1u);
  return _roLineLen;
}

bool QcomGpuA306Device::publishStaticPropertiesLocked() {
  using namespace qcom_gpu_a306_driver;
  OSDictionary *meta = OSDictionary::withCapacity(16u);
  if (meta == nullptr) {
    return false;
  }
  OSArray *fw = OSArray::withCapacity(2u);
  if (fw == nullptr) {
    meta->release();
    return false;
  }
  OSString *pfp = OSString::withCString("a300_pfp.fw");
  OSString *pm4 = OSString::withCString("a300_pm4.fw");
  if (pfp == nullptr || pm4 == nullptr) {
    if (pfp != nullptr) pfp->release();
    if (pm4 != nullptr) pm4->release();
    fw->release();
    meta->release();
    return false;
  }
  fw->setObject(pfp);
  fw->setObject(pm4);
  pfp->release();
  pm4->release();

  bool ok = true;
  ok = ok && setDictStr(meta, "Mode", "M1/M2a-RO");
  ok = ok && setDictStr(meta, "BootArgGate", "y35a_gpu_a306_ro=1");
  ok = ok && setDictBool(meta, "MmioWritesAllowed", false);
  ok = ok && setDictBool(meta, "HardwareSubmitEnabled", false);
  ok = ok && setDictBool(meta, "ConformsToIOAccelerator", false);
  ok = ok && setDictU32(meta, "ChipIdExpected", Y35A_A306_GPU_RO_CHIP_ID_EXPECTED);
  ok = ok && setDictU32(meta, "ChipIdFamilyMask", Y35A_A306_GPU_RO_CHIP_ID_FAMILY_MASK);
  ok = ok && setDictU32(meta, "Revn", kA306Revn);
  ok = ok && setDictU32(meta, "GmemBytes", kA306GmemBytes);
  ok = ok && setDictU32(meta, "NumSpCores", kA306NumSpCores);
  ok = ok && setDictU32(meta, "GdscOxiliPA", Y35A_A306_GPU_RO_GDSC_OXILI_PA);
  ok = ok && setDictU32(meta, "GpuBasePA", Y35A_A306_GPU_RO_GPU_BASE_PA);
  ok = ok && setDictU32(meta, "GpuWindowSize", Y35A_A306_GPU_RO_GPU_WINDOW_SIZE);
  ok = ok && setDictU32(meta, "SmmuBasePA", Y35A_A306_CB_RO_SMMU_BASE_PA);
  ok = ok && setDictU32(meta, "Cb1SctlrPA", Y35A_A306_CB_RO_CB1_SCTLR_PA);
  ok = ok && setDictU32(meta, "Cb2SctlrPA", Y35A_A306_CB_RO_CB2_SCTLR_PA);
  ok = ok && setDictU32(meta, "Cbar1PA", Y35A_A306_CB_RO_CBAR1_PA);
  ok = ok && setDictU32(meta, "Cbar2PA", Y35A_A306_CB_RO_CBAR2_PA);
  ok = ok && setDictStr(meta, "FirmwareProvenance", "UNVERIFIED_ON_PD1502");
  ok = ok && setDictStr(meta, "SmmuOffsetProvenance", "UNVERIFIED_OFFSET");
  ok = ok && setDictStr(meta, "Pm4OpcodeProvenance", y35a_a306_pm4_prov_tag());
  ok = ok && meta->setObject("FirmwareExpected", fw);
  fw->release();

  if (ok) {
    ok = setProperty("A306StaticInfo", meta);
  }
  meta->release();
  return ok;
}

bool QcomGpuA306Device::publishRoSnapshotPropertiesLocked() {
  using namespace qcom_gpu_a306_driver;
  OSDictionary *ro = OSDictionary::withCapacity(24u);
  if (ro == nullptr) {
    return false;
  }
  const char *stName = y35a_a306_gpu_ro_status_name(_roResult.status);
  const char *cbName = y35a_a306_gpu_ro_cb_status_name(_roResult.cb.status);

  bool ok = true;
  ok = ok && setDictBool(ro, "RoCallbackBound", _roBound);
  ok = ok && setDictBool(ro, "RoProbeAttempted", _roProbeAttempted);
  ok = ok && setDictBool(ro, "RoProbePassed", _roResult.status == Y35A_A306_GPU_RO_OK);
  ok = ok && setDictU32(ro, "RoStatus", static_cast<uint32_t>(_roResult.status));
  ok = ok && setDictStr(ro, "RoStatusName", stName != nullptr ? stName : "unknown");
  ok = ok && setDictU32(ro, "RoStage", static_cast<uint32_t>(_roResult.stage));
  ok = ok && setDictU32(ro, "RoReads", static_cast<uint32_t>(_roResult.reads));
  ok = ok && setDictU32(ro, "GdscValue", _roResult.gdsc);
  ok = ok && setDictBool(ro, "GdscObserved", _roResult.gdsc_checked == 1u);
  ok = ok && setDictBool(ro, "RbbmObserved", _roResult.rbbm_checked == 1u);
  ok = ok && setDictBool(ro, "ChipRegisterObserved", _roResult.chip_id_checked == 1u);
  ok = ok && setDictU32(ro, "Stage2State", _stage2Result.state);
  ok = ok && setDictU32(ro, "Stage2Reason", _stage2Result.reason);
  ok = ok && setDictU32(ro, "ChipIdExpected", _stage2Result.expected_chip);
  ok = ok && setDictU32(ro, "ChipIdDtInput", _stage2Result.dt_chip);
  ok = ok && setDictU32(ro, "ClocksRunning", static_cast<uint32_t>(_roResult.clocks_running));
  ok = ok && setDictU32(ro, "ClocksBound", static_cast<uint32_t>(_roResult.clocks_bound));
  ok = ok && setDictU32(ro, "ClocksChecked", static_cast<uint32_t>(_roResult.clocks_checked));
  ok = ok && setDictU32(ro, "RbbmStatus", _roResult.rbbm_status);
  ok = ok && setDictU32(ro, "ChipIdObserved", _roResult.chip_id);
  ok = ok && setDictStr(ro, "ChipIdSource", chipSourceName(_roResult.chip_id_source));
  ok = ok && setDictU32(ro, "CbStatus", static_cast<uint32_t>(_roResult.cb.status));
  ok = ok && setDictStr(ro, "CbStatusName", cbName != nullptr ? cbName : "unknown");
  ok = ok && setDictU32(ro, "CbBits", static_cast<uint32_t>(_roResult.cb.bits));
  ok = ok && setDictStr(ro, "CbGrade", gradeName(_roResult.cb.grade));
  ok = ok && setDictU32(ro, "CbNz", static_cast<uint32_t>(_roResult.cb.nz));
  ok = ok && setDictU32(ro, "CbDistinct", static_cast<uint32_t>(_roResult.cb.distinct));
  ok = ok && setDictU32(ro, "CbDistinctAll", static_cast<uint32_t>(_roResult.cb.distinct_all));
  ok = ok && setDictU32(ro, "CbLow3Distinct", static_cast<uint32_t>(_roResult.cb.low3_distinct));
  ok = ok && setDictU32(ro, "S2crProbed", static_cast<uint32_t>(_roResult.cb.s2cr_probed));
  ok = ok && setDictU32(ro, "CbarProbedMask", static_cast<uint32_t>(_roResult.cb.cbar_probed_mask));
  ok = ok && setDictU32(ro, "Cbar1PaObserved", _roResult.cb.cbar_pa[0]);
  ok = ok && setDictU32(ro, "Cbar2PaObserved", _roResult.cb.cbar_pa[1]);
  ok = ok && setDictU32(ro, "Cbar1Cbndx", _roResult.cb.cbar_cbndx[0]);
  ok = ok && setDictU32(ro, "Cbar2Cbndx", _roResult.cb.cbar_cbndx[1]);
  ok = ok && setDictStr(ro, "RoCompactLine", _roLineLen > 0u ? _roLine : "");

  if (ok) {
    ok = setProperty("A306RoSnapshot", ro);
  }
  ro->release();
  return ok;
}

bool QcomGpuA306Device::publishRingPropertiesLocked() {
  using namespace qcom_gpu_a306_driver;
  y35a_a306_rf_snapshot snap;
  zeroBytes(&snap, sizeof(snap));
  (void)y35a_a306_rf_snapshot_read(&_ring, &snap);

  OSDictionary *ring = OSDictionary::withCapacity(16u);
  if (ring == nullptr) {
    return false;
  }
  bool ok = true;
  ok = ok && setDictBool(ring, "ShadowOnly", true);
  ok = ok && setDictBool(ring, "Valid", snap.valid != 0);
  ok = ok && setDictU32(ring, "CapacityWords", static_cast<uint32_t>(snap.capacity));
  ok = ok && setDictU32(ring, "Rptr", static_cast<uint32_t>(snap.rptr));
  ok = ok && setDictU32(ring, "Wptr", static_cast<uint32_t>(snap.wptr));
  ok = ok && setDictU32(ring, "UsedWords", static_cast<uint32_t>(snap.used_words));
  ok = ok && setDictU32(ring, "FreeWords", static_cast<uint32_t>(snap.free_words));
  ok = ok && setDictBool(ring, "Pending", snap.pending != 0);
  ok = ok && setDictBool(ring, "Hung", snap.hung != 0);
  ok = ok && setDictU32(ring, "NextToken", snap.next_token);
  ok = ok && setDictU32(ring, "RetiredToken", snap.retired_token);
  ok = ok && setDictU32(ring, "PendingToken", snap.pending_token);
  ok = ok && setDictU32(ring, "Packets", snap.packets);
  ok = ok && setDictU32(ring, "Wraps", snap.wraps);
  ok = ok && setDictStr(ring, "LastStatus", y35a_a306_rf_status_name(snap.last_status));

  if (ok) {
    ok = setProperty("A306ShadowRing", ring);
  }
  ring->release();
  return ok;
}

bool QcomGpuA306Device::publishProperties() {
  lockState();
  const bool ok = publishStaticPropertiesLocked() &&
                  publishRoSnapshotPropertiesLocked() &&
                  publishRingPropertiesLocked();
  unlockState();
  return ok;
}

bool QcomGpuA306Device::clientAllowed() {
  lockState();
  const bool ok = startedLocked();
  unlockState();
  return ok;
}

void QcomGpuA306Device::noteClientOpen() {
  lockState();
  _clients++;
  unlockState();
}

void QcomGpuA306Device::noteClientClosed() {
  lockState();
  if (_clients > 0u) {
    _clients--;
  }
  unlockState();
}

IOReturn QcomGpuA306Device::newUserClient(task_t owningTask, void *securityID,
                                          UInt32 type, OSDictionary *properties,
                                          IOUserClient **handler) {
  using namespace qcom_gpu_a306_driver;
  (void)properties;
  if (handler == nullptr) {
    return kIOReturnBadArgument;
  }
  *handler = nullptr;
  if (type != kUserClientType || !clientAllowed()) {
    native_qcom_gpu_a306_stats.client_open_refused++;
    if (budgetAllow(kLogClient)) {
      IOLog("%snewUserClient refused: not started or wrong type=%u\n",
            kLogPrefix, static_cast<unsigned>(type));
    }
    return kIOReturnUnsupported;
  }

  QcomGpuA306UserClient *uc = new QcomGpuA306UserClient;
  if (uc == nullptr) {
    return kIOReturnNoMemory;
  }
  if (!uc->initWithTask(owningTask, securityID, type)) {
    uc->release();
    return kIOReturnError;
  }
  if (!uc->attach(this)) {
    uc->release();
    return kIOReturnError;
  }
  if (!uc->start(this)) {
    uc->detach(this);
    uc->release();
    return kIOReturnError;
  }
  *handler = uc;
  noteClientOpen();
  native_qcom_gpu_a306_stats.client_open++;
  if (budgetAllow(kLogClient)) {
    IOLog("%snewUserClient ok type=0 (RO staging client)\n", kLogPrefix);
  }
  return kIOReturnSuccess;
}

IOReturn QcomGpuA306Device::newUserClient(task_t owningTask, void *securityID,
                                          UInt32 type, IOUserClient **handler) {
  return newUserClient(owningTask, securityID, type, nullptr, handler);
}

IOReturn QcomGpuA306Device::mapClientMemory(UInt32 type, IOOptionBits *options,
                                            IOMemoryDescriptor **memory) {
  using namespace qcom_gpu_a306_driver;
  if (memory == nullptr || options == nullptr) {
    return kIOReturnBadArgument;
  }
  *memory = nullptr;

  lockState();
  if (!startedLocked() || type != 0u || _statusMem == nullptr) {
    unlockState();
    native_qcom_gpu_a306_stats.memory_refused++;
    if (budgetAllow(kLogMemory)) {
      IOLog("%sclientMemoryForType refused type=%u\n",
            kLogPrefix, static_cast<unsigned>(type));
    }
    return kIOReturnUnsupported;
  }
  refreshStatusPageLocked();
  _statusMem->retain();
  *memory = _statusMem;
  *options = kIOMapReadOnly;
  unlockState();

  native_qcom_gpu_a306_stats.memory_maps++;
  return kIOReturnSuccess;
}

#undef super
#pragma pop_macro("super")

/* ================================================================== */
/* QcomGpuA306UserClient                                              */
/* ================================================================== */

#pragma push_macro("super")
#undef super
#define super IOUserClient
OSDefineMetaClassAndStructors(QcomGpuA306UserClient, IOUserClient)

bool QcomGpuA306UserClient::initWithTask(task_t owningTask, void *securityID,
                                         UInt32 type) {
  _owner = nullptr;
  _closed = false;
  return super::initWithTask(owningTask, securityID, type);
}

bool QcomGpuA306UserClient::start(IOService *provider) {
  _owner = OSDynamicCast(QcomGpuA306Device, provider);
  if (_owner == nullptr) {
    return false;
  }
  _owner->retain();
  if (!super::start(provider)) {
    _owner->release();
    _owner = nullptr;
    return false;
  }
  return true;
}

void QcomGpuA306UserClient::releaseOwner() {
  if (_owner != nullptr) {
    _owner->release();
    _owner = nullptr;
  }
}

void QcomGpuA306UserClient::stop(IOService *provider) {
  super::stop(provider);
}

void QcomGpuA306UserClient::free() {
  releaseOwner();
  super::free();
}

IOReturn QcomGpuA306UserClient::clientClose() {
  if (_owner != nullptr && !_closed) {
    _closed = true;
    _owner->noteClientClosed();
    native_qcom_gpu_a306_stats.client_close++;
  }
  releaseOwner();
  terminate();
  return kIOReturnSuccess;
}

IOReturn QcomGpuA306UserClient::registerNotificationPort(
    mach_port_t port, UInt32 type, io_user_reference_t refCon) {
  using namespace qcom_gpu_a306_driver;
  (void)port;
  (void)type;
  (void)refCon;
  native_qcom_gpu_a306_stats.notify_ports++;
  return kIOReturnSuccess;
}

#if __LP64__
IOReturn QcomGpuA306UserClient::registerNotificationPort(
    mach_port_t port, UInt32 type, UInt32 refCon) {
  return registerNotificationPort(port, type, io_user_reference_t(refCon));
}
#endif

IOReturn QcomGpuA306UserClient::clientMemoryForType(
    UInt32 type, IOOptionBits *options, IOMemoryDescriptor **memory) {
  if (_owner == nullptr) {
    return kIOReturnNotAttached;
  }
  return _owner->mapClientMemory(type, options, memory);
}

IOReturn QcomGpuA306UserClient::externalMethod(
    uint32_t selector, IOExternalMethodArguments *args,
    IOExternalMethodDispatch *dispatch, OSObject *target, void *reference) {
  using namespace qcom_gpu_a306_driver;
  (void)dispatch;
  (void)target;
  (void)reference;

  if (_owner == nullptr) {
    return kIOReturnNotAttached;
  }
  if (args == nullptr) {
    return kIOReturnBadArgument;
  }
  native_qcom_gpu_a306_stats.external_calls++;

  /* v140 UserClient contract: selectors 100..104 are answered by the
   * adapter/core only, before the RO shell's argument pre-checks so the core
   * owns every validation rule (including the packed error word in
   * scalarOutput[0]). The adapter re-reads the dry-run boot arg on every
   * call, so with y35a_gpu_a306_uc_dryrun off (the default) the core is
   * never consulted: contract selectors get DRYRUN_DISABLED with the packed
   * error word in scalarOutput[0] when the client supplied an output word.
   * The contract state stays zeroed (all gates closed) when start() saw the
   * arg off, so a call that slips past the adapter's check still fails
   * closed with NOT_READY and zero allocation in the default configuration. */
  if (y35a_a306_uc_adapter::uc_is_contract_selector(selector)) {
    y35a_a306_uc_adapter::uc_boot_ops boot;
    boot.parse = &PE_parse_boot_argn;
    boot.boot_args = &PE_boot_args;
    _owner->lockState();
    const IOReturn ucRc = y35a_a306_uc_adapter::uc_answer(
        _owner->ucStateLocked(), 1, selector, args, &boot);
    _owner->unlockState();
    if (ucRc == kIOReturnSuccess) {
      native_qcom_gpu_a306_stats.selector_ok++;
    } else {
      native_qcom_gpu_a306_stats.selector_failed++;
    }
    return ucRc;
  }

  if (args->structureInputDescriptor != nullptr ||
      args->structureOutputDescriptor != nullptr ||
      args->structureInputSize != 0u) {
    native_qcom_gpu_a306_stats.selector_failed++;
    return kIOReturnUnsupported;
  }
  if (args->scalarInputCount > kScalarMax ||
      args->scalarOutputCount > kScalarMax) {
    native_qcom_gpu_a306_stats.selector_failed++;
    return kIOReturnBadArgument;
  }
  if ((args->scalarInputCount > 0u && args->scalarInput == nullptr) ||
      (args->scalarOutputCount > 0u && args->scalarOutput == nullptr) ||
      (args->structureOutputSize > 0u && args->structureOutput == nullptr)) {
    native_qcom_gpu_a306_stats.selector_failed++;
    return kIOReturnBadArgument;
  }

  /* Hard M1/M2a invariant: hardware command submission is unconditionally refused. */
  if (selector == kSelSubmitHardware) {
    native_qcom_gpu_a306_stats.hw_submit_refused++;
    native_qcom_gpu_a306_stats.selector_failed++;
    if (budgetAllow(kLogSelector)) {
      IOLog("%ssel=%u refused: hardware submission disabled in M1/M2a RO mode\n",
            kLogPrefix, static_cast<unsigned>(selector));
    }
    return kIOReturnNotPermitted;
  }

  IOReturn rc = kIOReturnUnsupported;
  _owner->lockState();
  if (!_owner->startedLocked()) {
    _owner->unlockState();
    native_qcom_gpu_a306_stats.selector_failed++;
    return kIOReturnNotReady;
  }

  y35a_a306_rf_ring *ring = _owner->shadowRingLocked();
  ShadowFenceSlot *slot = _owner->shadowFenceSlotLocked();

  switch (selector) {
    case kSelGetStatus: {
      if (args->scalarInputCount != 0u ||
          (args->structureOutputSize != 0u &&
           args->structureOutputSize < kStatusSnapshotBytes)) {
        rc = kIOReturnBadArgument;
        break;
      }
      if (args->structureOutputSize >= kStatusSnapshotBytes) {
        _owner->encodeStatusSnapshotLocked(
            static_cast<uint8_t *>(args->structureOutput));
        args->structureOutputSize = kStatusSnapshotBytes;
      }
      const y35a_a306_gpu_ro_result *r = _owner->roResultLocked();
      if (args->scalarOutputCount >= 1u) {
        args->scalarOutput[0] = static_cast<uint64_t>(r->status);
      }
      if (args->scalarOutputCount >= 2u) {
        args->scalarOutput[1] = static_cast<uint64_t>(r->cb.bits);
      }
      if (args->scalarOutputCount >= 3u) {
        args->scalarOutput[2] = static_cast<uint64_t>(r->cb.grade);
      }
      if (args->scalarOutputCount >= 4u) {
        args->scalarOutput[3] = static_cast<uint64_t>(r->reads);
      }
      rc = kIOReturnSuccess;
      break;
    }

    case kSelGetProbeLine: {
      if (args->scalarInputCount != 0u ||
          args->structureOutputSize < Y35A_A306_GPU_RO_LINE_CAP) {
        rc = kIOReturnBadArgument;
        break;
      }
      char line[Y35A_A306_GPU_RO_LINE_CAP];
      const size_t n = _owner->formatProbeLineLocked(line);
      copyBytes(args->structureOutput, line, n + 1u);
      args->structureOutputSize = n;
      if (args->scalarOutputCount >= 1u) {
        args->scalarOutput[0] = static_cast<uint64_t>(n);
      }
      rc = kIOReturnSuccess;
      break;
    }

    case kSelGetRingSnapshot: {
      if (args->scalarInputCount != 0u ||
          (args->structureOutputSize != 0u &&
           args->structureOutputSize < kRingSnapshotBytes)) {
        rc = kIOReturnBadArgument;
        break;
      }
      if (args->structureOutputSize >= kRingSnapshotBytes) {
        _owner->encodeRingSnapshotLocked(
            static_cast<uint8_t *>(args->structureOutput));
        args->structureOutputSize = kRingSnapshotBytes;
      }
      if (args->scalarOutputCount >= 1u) {
        args->scalarOutput[0] = static_cast<uint64_t>(ring->rptr);
      }
      if (args->scalarOutputCount >= 2u) {
        args->scalarOutput[1] = static_cast<uint64_t>(ring->wptr);
      }
      if (args->scalarOutputCount >= 3u) {
        args->scalarOutput[2] = static_cast<uint64_t>(ring->retired_token);
      }
      if (args->scalarOutputCount >= 4u) {
        args->scalarOutput[3] = static_cast<uint64_t>(ring->hung ? 1u : 0u);
      }
      rc = kIOReturnSuccess;
      break;
    }

    case kSelShadowReset: {
      if (args->scalarInputCount != 0u || args->structureOutputSize != 0u) {
        rc = kIOReturnBadArgument;
        break;
      }
      const y35a_a306_rf_status st = y35a_a306_rf_ring_reset(ring);
      if (st == Y35A_A306_RF_OK) {
        slot->word = 0u;
      }
      if (args->scalarOutputCount >= 1u) {
        args->scalarOutput[0] = static_cast<uint64_t>(st);
      }
      native_qcom_gpu_a306_stats.shadow_ops++;
      _owner->refreshStatusPageLocked();
      rc = rfStatusToIOReturn(st);
      break;
    }

    case kSelShadowEmitNop: {
      if (args->scalarInputCount != 1u || args->structureOutputSize != 0u ||
          args->scalarInput[0] > 0xffffffffull) {
        rc = kIOReturnBadArgument;
        break;
      }
      const uint32_t marker = static_cast<uint32_t>(args->scalarInput[0]);
      const y35a_a306_rf_status st = y35a_a306_rf_emit_nop(ring, marker);
      if (args->scalarOutputCount >= 1u) {
        args->scalarOutput[0] = static_cast<uint64_t>(st);
      }
      if (args->scalarOutputCount >= 2u) {
        args->scalarOutput[1] = static_cast<uint64_t>(ring->wptr);
      }
      native_qcom_gpu_a306_stats.shadow_ops++;
      _owner->refreshStatusPageLocked();
      rc = rfStatusToIOReturn(st);
      break;
    }

    case kSelShadowEmitIb1: {
      if (args->scalarInputCount != 3u || args->structureOutputSize != 0u ||
          args->scalarInput[0] > 0xffffffffull ||
          args->scalarInput[2] > 0xffffffffull) {
        rc = kIOReturnBadArgument;
        break;
      }
      const uint32_t opcode = static_cast<uint32_t>(args->scalarInput[0]);
      const uint64_t ibPa = args->scalarInput[1];
      const uint32_t ibWords = static_cast<uint32_t>(args->scalarInput[2]);
      /* Defense-in-depth guard against uint64_t underflow in
       * y35a_a306_ring_fence_core_v1.h:412 when pa >= iova_base + iova_size. */
      y35a_a306_rf_status st = Y35A_A306_RF_OK;
      const bool validIbOp =
          (opcode == Y35A_A306_RF_OP_CP_INDIRECT_BUFFER_PFD ||
           opcode == Y35A_A306_RF_OP_CP_INDIRECT_BUFFER_PFE);
      if (validIbOp && ibWords != 0u &&
          y35a_a306_rf_target_check(ring, ibPa, ibWords) == Y35A_A306_RF_OK &&
          (ring->iova_size == 0u || ibPa < ring->iova_base ||
           ibPa - ring->iova_base >= ring->iova_size ||
           4ull * static_cast<uint64_t>(ibWords) >
               ring->iova_size - (ibPa - ring->iova_base))) {
        st = Y35A_A306_RF_RANGE;
        ring->last_status = st;
      } else {
        st = y35a_a306_rf_emit_ib1(ring, opcode, ibPa, ibWords);
      }
      if (args->scalarOutputCount >= 1u) {
        args->scalarOutput[0] = static_cast<uint64_t>(st);
      }
      if (args->scalarOutputCount >= 2u) {
        args->scalarOutput[1] = static_cast<uint64_t>(ring->wptr);
      }
      native_qcom_gpu_a306_stats.shadow_ops++;
      _owner->refreshStatusPageLocked();
      rc = rfStatusToIOReturn(st);
      break;
    }

    case kSelShadowFenceArm: {
      if (args->scalarInputCount != 2u || args->structureOutputSize != 0u ||
          args->scalarInput[0] > 0xffffffffull) {
        rc = kIOReturnBadArgument;
        break;
      }
      const uint32_t event = static_cast<uint32_t>(args->scalarInput[0]);
      const uint64_t fencePa = args->scalarInput[1];
      uint32_t token = 0u;
      const y35a_a306_rf_fence_mem mem = makeShadowFenceMem();
      const y35a_a306_rf_status st =
          y35a_a306_rf_fence_arm(ring, &mem, slot, event, fencePa, &token);
      if (args->scalarOutputCount >= 1u) {
        args->scalarOutput[0] = static_cast<uint64_t>(st);
      }
      if (args->scalarOutputCount >= 2u) {
        args->scalarOutput[1] = static_cast<uint64_t>(token);
      }
      native_qcom_gpu_a306_stats.shadow_ops++;
      _owner->refreshStatusPageLocked();
      rc = rfStatusToIOReturn(st);
      break;
    }

    case kSelShadowFenceObserve: {
      if (args->scalarInputCount != 1u || args->structureOutputSize != 0u ||
          args->scalarInput[0] > 0xffffffffull) {
        rc = kIOReturnBadArgument;
        break;
      }
      const uint32_t observed = static_cast<uint32_t>(args->scalarInput[0]);
      const y35a_a306_rf_status st = y35a_a306_rf_fence_observe(ring, observed);
      if (args->scalarOutputCount >= 1u) {
        args->scalarOutput[0] = static_cast<uint64_t>(st);
      }
      if (args->scalarOutputCount >= 2u) {
        args->scalarOutput[1] = static_cast<uint64_t>(ring->retired_token);
      }
      native_qcom_gpu_a306_stats.shadow_ops++;
      _owner->refreshStatusPageLocked();
      rc = rfStatusToIOReturn(st);
      break;
    }

    case kSelShadowFencePoll: {
      if (args->scalarInputCount != 1u || args->structureOutputSize != 0u ||
          args->scalarInput[0] > 0xffffffffull) {
        rc = kIOReturnBadArgument;
        break;
      }
      const uint32_t maxPolls = static_cast<uint32_t>(args->scalarInput[0]);
      const y35a_a306_rf_fence_mem mem = makeShadowFenceMem();
      const y35a_a306_rf_status st =
          y35a_a306_rf_fence_poll(ring, &mem, slot, maxPolls);
      if (args->scalarOutputCount >= 1u) {
        args->scalarOutput[0] = static_cast<uint64_t>(st);
      }
      if (args->scalarOutputCount >= 2u) {
        args->scalarOutput[1] = static_cast<uint64_t>(ring->retired_token);
      }
      native_qcom_gpu_a306_stats.shadow_ops++;
      _owner->refreshStatusPageLocked();
      rc = rfStatusToIOReturn(st);
      break;
    }

    case kSelShadowSyncRptr: {
      if (args->scalarInputCount != 1u || args->structureOutputSize != 0u ||
          args->scalarInput[0] > 0xffffffffull) {
        rc = kIOReturnBadArgument;
        break;
      }
      const size_t newRptr = static_cast<size_t>(args->scalarInput[0]);
      const y35a_a306_rf_status st = y35a_a306_rf_sync_rptr(ring, newRptr);
      if (args->scalarOutputCount >= 1u) {
        args->scalarOutput[0] = static_cast<uint64_t>(st);
      }
      if (args->scalarOutputCount >= 2u) {
        args->scalarOutput[1] = static_cast<uint64_t>(ring->rptr);
      }
      native_qcom_gpu_a306_stats.shadow_ops++;
      _owner->refreshStatusPageLocked();
      rc = rfStatusToIOReturn(st);
      break;
    }

    case kSelRunRoProbe: {
      if (args->scalarInputCount != 0u || args->structureOutputSize != 0u) {
        rc = kIOReturnBadArgument;
        break;
      }
      _owner->runRoProbeLocked();
      _owner->refreshStatusPageLocked();
      _owner->refreshUcGatesLocked();
      const y35a_a306_gpu_ro_result *r = _owner->roResultLocked();
      if (args->scalarOutputCount >= 1u) {
        args->scalarOutput[0] = static_cast<uint64_t>(r->status);
      }
      if (args->scalarOutputCount >= 2u) {
        args->scalarOutput[1] = static_cast<uint64_t>(r->cb.bits);
      }
      if (args->scalarOutputCount >= 3u) {
        args->scalarOutput[2] = static_cast<uint64_t>(r->cb.grade);
      }
      if (args->scalarOutputCount >= 4u) {
        args->scalarOutput[3] = static_cast<uint64_t>(r->reads);
      }
      rc = (r->status == Y35A_A306_GPU_RO_OK) ? kIOReturnSuccess : kIOReturnNotReady;
      break;
    }

    default:
      rc = kIOReturnUnsupported;
      break;
  }

  _owner->unlockState();
  if (rc == kIOReturnSuccess) {
    native_qcom_gpu_a306_stats.selector_ok++;
  } else {
    native_qcom_gpu_a306_stats.selector_failed++;
  }
  return rc;
}

#undef super
#pragma pop_macro("super")
