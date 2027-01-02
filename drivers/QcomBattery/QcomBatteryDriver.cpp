// SPDX-License-Identifier: BSD-2-Clause-Patent
//
// QcomBatteryDriver.cpp -- IOPMPowerSource kernel shell around the offline
// battery-16g102-v2-fix cores. No MMIO access, no volatile register, no
// dynamic allocation on the publish path (only the OSNumber / OSBoolean /
// OSSymbol singletons the IORegistry needs), no libc call, no SPMI write.
//
// Class names:
//   IOPMPowerSource          XNU 4903 base class, registered by the driver as
//                            a subclass. powerd matches by class name
//                            IOPMPowerSource (contract section 1.1) and
//                            IOObjectConformsTo walks the superclass chain,
//                            so the registered class may be a subclass.
//   KimitkBatteryPowerSource the registered subclass.
//
// Gate: y35a_batt_ro must be present and non-zero. Closed gate: start()
// returns false before any allocation, log line or registration.
//
// Safety: a failed or unbound read publishes the UNVERIFIED safe state
// (BatteryInstalled=true from the override marker, 50 %, 0 V, 0 mA, 20.00 C
// default, all booleans false) and never fabricates 100 %. The v2 result
// carries Y35A_IOPM_PS_STATUS_BRINGUP_PRESENT_OVERRIDE and
// Y35A_IOPM_PS_VIOL_BRINGUP_PRESENT so the log states the truth explicitly.

#include <IOKit/IOLib.h>
#include <IOKit/IOService.h>
#include <IOKit/IOTimerEventSource.h>
#include <IOKit/IOWorkLoop.h>
#include <IOKit/pwr_mgt/IOPM.h>
#include <IOKit/pwr_mgt/IOPMPowerSource.h>
#include <libkern/c++/OSBoolean.h>
#include <libkern/c++/OSDictionary.h>
#include <libkern/c++/OSNumber.h>
#include <libkern/c++/OSSymbol.h>
#include <libkern/c++/OSString.h>
#include <pexpert/pexpert.h>

#include "QcomBatteryDriver.h"
#include "y35a_cmdline_bitmap_v1.h"

extern "C" {
qcom_battery_driver::DriverStats native_qcom_battery_stats = {};
}

namespace qcom_battery_driver {

namespace {

const char kLogPrefix[] = "Y35A-BATT: ";

const char kLogStartOk[] =
    "start ok: class KimitkBatteryPowerSource conforms to IOPMPowerSource, "
    "registered";
const char kLogUnverifiedUnbound[] =
    "UNVERIFIED read source unbound: publishing the safe unknown state, no "
    "percentage is fabricated";
const char kLogUnverifiedRead[] =
    "UNVERIFIED SPMI read failed: publishing the safe unknown state, no "
    "percentage is fabricated";
const char kLogUnverifiedSource[] =
    "UNVERIFIED PD1502 VM_BMS/SMB358 source contract: no hardware read; "
    "publishing the safe unknown state";
const char kLogUnverifiedNoSoc[] =
    "UNVERIFIED no usable SOC: publishing the safe unknown state";
const char kLogRejected[] =
    "publish refused: consistency gate rejected the result";
const char kLogGateOverride[] =
    "UNVERIFIED battery published as present from the bring-up override; "
    "the production path never sets it";
const char kLogRefreshTimerFail[] =
    "refresh timer setup failed: continuing without periodic re-notify";

/* Stepped refresh delays (ms): 5 s -> 15 s -> 30 s -> every 60 s.
 * Eliminates the powerd early-boot race where IOPMPowerSource::updateStatus()
 * sends kIOPMMessageBatteryStatusHasChanged (0xe0024100) before powerd attaches
 * its interest notification. */
const uint32_t kRefreshDelaysMs[kRefreshStepCount] = {
    5000u, 15000u, 30000u, 60000u};

/* Per-event log budget. Kept as plain counters so the shell never touches
 * a clock or an allocator. */
uint32_t g_logs_written = 0u;
uint32_t g_logs_suppressed = 0u;

bool budgetAllow() {
  if (g_logs_written >= kLogLinesPerPhase) {
    g_logs_suppressed++;
    native_qcom_battery_stats.logs_suppressed++;
    return false;
  }
  g_logs_written++;
  native_qcom_battery_stats.logs_written++;
  return true;
}

/* Gate: PE_parse_boot_argn returns 1 only when the argument is present. A
 * parse failure or a zero value keeps the gate closed. The compact y35a_g
 * bitmap (bit 4) opens the gate only when the legacy key is absent; a
 * rejected command line closes every gate. */
int gateOpenFromBootArg() {
  int value = 0;
  const int present =
      PE_parse_boot_argn(QCOM_BATTERY_BOOTARG, &value, sizeof(value));
  struct y35a_gate_state state;
  if (y35a_gate_parse(PE_boot_args(), Y35A_CMDLINE_FIELD_SIZE, &state) != 0) {
    return 0;
  }
  if (present != 0) {
    return (value != 0) ? 1 : 0;
  }
  return y35a_gate_enabled(&state, Y35A_GATE_BATT_RO) ? 1 : 0;
}

int chargerAllowedByBootArg() {
  int value = 0;
  const int present = PE_parse_boot_argn(QCOM_BATTERY_BOOTARG_SMB358, &value,
                                         sizeof(value));
  return (present != 0 && value == 0) ? 0 : 1;
}

/* Byte-wise clear without a libc call and without volatile. */
void zeroBytes(void *dst, unsigned long n) {
  unsigned char *p = static_cast<unsigned char *>(dst);
  for (unsigned long i = 0u; i < n; ++i) {
    p[i] = 0u;
  }
}

/* A null or absent property object. */
OSObject *propObject(const IOService *service, const char *key) {
  if (service == nullptr || key == nullptr) {
    return nullptr;
  }
  return service->getProperty(key);
}

bool isBool(const OSObject *o) {
  return o != nullptr && OSDynamicCast(OSBoolean, o) != nullptr;
}

bool isNumber(const OSObject *o) {
  return o != nullptr && OSDynamicCast(OSNumber, o) != nullptr;
}

/* Same 16G102 powerd read model as the v2 contract tests: every boolean is
 * compared by pointer against kOSBooleanTrue, every integer is read with
 * kCFNumberIntType (int32). */
bool publishedBool(const IOService *service, const char *key, int *out) {
  OSObject *o = propObject(service, key);
  if (!isBool(o)) {
    return false;
  }
  *out = (o == kOSBooleanTrue) ? 1 : 0;
  return true;
}

bool publishedInt(const IOService *service, const char *key, int32_t *out) {
  OSObject *o = propObject(service, key);
  OSNumber *n = isNumber(o) ? OSDynamicCast(OSNumber, o) : nullptr;
  if (n == nullptr) {
    return false;
  }
  *out = static_cast<int32_t>(n->unsigned64BitValue());
  return true;
}

}  // namespace

int gateOpenForTest() { return gateOpenFromBootArg(); }

void resetLogBudgetsForTest() {
  g_logs_written = 0u;
  g_logs_suppressed = 0u;
  native_qcom_battery_stats.logs_written = 0u;
  native_qcom_battery_stats.logs_suppressed = 0u;
}

}  // namespace qcom_battery_driver

/* Host test hook (the only symbol with C linkage from the shell). */
extern "C" int qcom_battery_driver_gate_open_for_test() {
  return qcom_battery_driver::gateOpenForTest();
}

/* ------------------------------------------------------------------ */
/* IOPMPowerSource subclass                                           */
/* ------------------------------------------------------------------ */

#pragma push_macro("super")
#undef super
#define super IOPMPowerSource
OSDefineMetaClassAndStructors(KimitkBatteryPowerSource, IOPMPowerSource)

bool KimitkBatteryPowerSource::init(OSDictionary *dictionary) {
  _read_fn = nullptr;
  _read_ctx = nullptr;
  _smb358_read_fn = nullptr;
  _smb358_ctx = nullptr;
  _vmbms_read_fn = nullptr;
  _vmbms_ctx = nullptr;
  y35a_batt_stage4_snapshot_clear(&_last_stage4);
  qcom_battery_driver::zeroBytes(&_smb358_probe_regs, sizeof(_smb358_probe_regs));
  _smb358_probe_count = 0u;
  _charger_fn = nullptr;
  _charger_ctx = nullptr;
  y35a_smb358_ro_clear(&_last_charger);
  qcom_battery_driver::zeroBytes(&_last_charger_diag, sizeof(_last_charger_diag));
  _charger_logs = 0u;
  _charger_enabled = 0u;
  _charger_published = 0u;
#if defined(MOCK_IOKIT_IOSERVICE_H) && !defined(KERNEL) && !defined(__ENVIRONMENT_IPHONE_OS_VERSION_MIN_REQUIRED__)
  _synthetic_host_source = 0u;
#endif
  _boot_notifier = nullptr;
  _refresh_loop = nullptr;
  _refresh_timer = nullptr;
  _refresh_step = 0u;
  _refresh_ticks = 0u;
  _refresh_logs = 0u;
  y35a_iopm_ps_policy_default(&_ps_policy);
  y35a_bms_chg_policy_default(&_chg_policy);
  _overrides.present = 1u;
  _overrides.forced = 0u;
  _overrides.forced_capacity = 0u;
  _overrides.cycle_count = 0u;
  _overrides.location = Y35A_IOPM_PS_LOCATION_UNSPECIFIED;
  _overrides.bringup_force_present = 0u;
  _aux.identity_matches = 0u;
  _aux.charger_online = 0u;
  _aux.amperage_ma = 0;
  _aux.amperage_valid = 0u;
  _aux.battery_health = Y35A_IOPM_PS_HEALTH_UNDEFINED;
  _aux.health_confidence = Y35A_IOPM_PS_CONFIDENCE_UNDEFINED;
  y35a_bms_chg_ctx_init(&_chg_ctx);
  qcom_battery_driver::zeroBytes(&_last, sizeof(_last));
  qcom_battery_driver::zeroBytes(&_last_eval, sizeof(_last_eval));
  _last.state = Y35A_IOPM_PS_STATE_NOT_INSTALLED;
  _last.status = Y35A_IOPM_PS_STATUS_OK;
  _last_status = Y35A_IOPM_PS_STATUS_OK;
  _last_error = 0u;
  _gate_open = 0u;
  _started = 0u;
  _unverified_logged = 0u;
  _publish_logged = 0u;
  _logged_unbound = 0u;
  _logged_read = 0u;
  _logged_no_soc = 0u;
  _logged_rejected = 0u;
  _last_unverified = 0u;
  _refresh_stopping = 0u;
  _refresh_armed = 0u;
  _deferred_armed = 0u;
  /* XNU 4903 IOPMPowerSource::init(void) takes no dictionary argument and
   * initializes IOPMPowerSource::properties via IOService::init(0). */
  (void)dictionary;
  return super::init();
}

void KimitkBatteryPowerSource::free() {
  __atomic_store_n(&_started, 0u, __ATOMIC_RELEASE);
  __atomic_store_n(&_refresh_stopping, 1u, __ATOMIC_RELEASE);
  removeBootNotifier();
  stopRefreshTimer();
  super::free();
}

void KimitkBatteryPowerSource::setReadSource(qcom_battery_driver::ReadFn read_fn,
                                             void *ctx) {
  if (_read_fn == nullptr) {
    _read_fn = read_fn;
    _read_ctx = ctx;
  }
}

void KimitkBatteryPowerSource::setChargerSource(
    qcom_battery_driver::ChargerSampleFn fn, void *ctx) {
  if (_charger_fn == nullptr) {
    _charger_fn = fn;
    _charger_ctx = ctx;
  }
}

void KimitkBatteryPowerSource::setSmb358ReadSource(
    qcom_battery_driver::I2cReadFn read_fn, void *ctx,
    qcom_battery_driver::ReadFn vmbms_read_fn, void *vmbms_ctx) {
  /* Fixed once, exactly like setReadSource: a later call with a different
   * pointer is refused rather than silently replacing an already-bound
   * source mid-boot. */
  if (_smb358_read_fn == nullptr) {
    _smb358_read_fn = read_fn;
    _smb358_ctx = ctx;
  }
  if (_vmbms_read_fn == nullptr) {
    _vmbms_read_fn = vmbms_read_fn;
    _vmbms_ctx = vmbms_ctx;
  }
}

bool KimitkBatteryPowerSource::setSmb358ProbeRegisters(const uint8_t *regs,
                                                       unsigned count) {
  if (count > 4u) {
    return false;
  }
  if (count > 0u && regs == nullptr) {
    return false;
  }
  unsigned i;
  for (i = 0; i < count; i++) {
    _smb358_probe_regs[i] = regs[i];
  }
  for (; i < 4u; i++) {
    _smb358_probe_regs[i] = 0u;
  }
  _smb358_probe_count = count;
  return true;
}

#if defined(MOCK_IOKIT_IOSERVICE_H) && !defined(KERNEL) && !defined(__ENVIRONMENT_IPHONE_OS_VERSION_MIN_REQUIRED__)
void KimitkBatteryPowerSource::setSyntheticSourceForHostTest(
    qcom_battery_driver::ReadFn read_fn, void *ctx) {
  if (_read_fn == nullptr && read_fn != nullptr) {
    setReadSource(read_fn, ctx);
    _synthetic_host_source = 1u;
  }
}
#endif

void KimitkBatteryPowerSource::setPolicy(const y35a_iopm_ps_policy_t *ps_policy,
                                         const y35a_bms_chg_policy_t *chg_policy) {
  if (ps_policy != nullptr) {
    _ps_policy = *ps_policy;
  }
  if (chg_policy != nullptr) {
    _chg_policy = *chg_policy;
  }
  /* The state machine owns the TEMP encoding and the mapping owns the
   * published conversion; the two must agree or the temperature is dropped
   * before it reaches the property set. When the caller left the charger
   * policy at its UNKNOWN default, follow the ps policy's encoding. */
  if (_chg_policy.temp_scale_enum ==
      (uint8_t)Y35A_IOPM_PS_TEMP_SCALE_UNKNOWN) {
    _chg_policy.temp_scale_enum = _ps_policy.temp_scale_enum;
  }
}

void KimitkBatteryPowerSource::setOverrides(
    const y35a_iopm_ps_overrides_t *overrides) {
  if (overrides != nullptr) {
    _overrides = *overrides;
  }
}

void KimitkBatteryPowerSource::setAux(const y35a_iopm_ps_aux_t *aux) {
  if (aux != nullptr) {
    _aux = *aux;
  }
}

void KimitkBatteryPowerSource::failStart() {
  native_qcom_battery_stats.start_failures++;
  super::stop(nullptr);
  _gate_open = 0u;
  _started = 0u;
}

/* One line per UNVERIFIED episode per object: the first fallback carries the
 * information; a repeat of the same event kind while the previous sample was
 * already an unverified fallback is counted as suppressed. The refused-publish
 * note is deduplicated per object. The per-boot budget still bounds the total
 * across objects. */
void KimitkBatteryPowerSource::logNote(const char *text) {
  using namespace qcom_battery_driver;
  bool is_unverified = false;
  if (text == kLogRejected) {
    if (_logged_rejected != 0u) {
      native_qcom_battery_stats.logs_suppressed++;
      return;
    }
    _logged_rejected = 1u;
  } else {
    /* An UNVERIFIED event: unbound, read failure, no usable SOC or the
     * gate-override publish. */
    uint8_t *seen = nullptr;
    if (text == kLogUnverifiedUnbound) {
      seen = &_logged_unbound;
    } else if (text == kLogUnverifiedRead || text == kLogUnverifiedSource) {
      seen = &_logged_read;
    } else if (text == kLogUnverifiedNoSoc) {
      seen = &_logged_no_soc;
    } else if (text == kLogGateOverride) {
      seen = &_unverified_logged;
    }
    is_unverified = (seen != nullptr);
    if (seen != nullptr) {
      if (*seen != 0u && _last_unverified != 0u) {
        native_qcom_battery_stats.logs_suppressed++;
        return;
      }
      *seen = 1u;
    }
    _last_unverified = 1u;
  }
  if (budgetAllow()) {
    IOLog("%s%s\n", kLogPrefix, text);
    if (is_unverified) {
      native_qcom_battery_stats.unverified_logs++;
    }
  }
}

bool KimitkBatteryPowerSource::budgetAllow() {
  return qcom_battery_driver::budgetAllow();
}

void KimitkBatteryPowerSource::onRefreshTimer(OSObject *owner,
                                              IOTimerEventSource *sender) {
  (void)sender;
  KimitkBatteryPowerSource *self =
      OSDynamicCast(KimitkBatteryPowerSource, owner);
  if (self != nullptr) {
    self->refreshTick();
  }
}

void KimitkBatteryPowerSource::refreshTick() {
  using namespace qcom_battery_driver;
  if (_started == 0u || _refresh_stopping != 0u) {
    return;
  }
  /* XNU 4903 IOPMPowerSource::updateStatus() returns immediately unless
   * settingsChangedSinceUpdate is true, skipping messageClients(0xe0024100).
   * Force it true here so late-attaching powerd receives the current snapshot
   * without fabricating any battery percentage or touching SPMI. */
  if (_refresh_ticks >= kChargerFirstTick) {
    (void)sampleChargerAndPublish();
  }
  settingsChangedSinceUpdate = true;
  updateStatus();

  _refresh_ticks++;
  native_qcom_battery_stats.refresh_ticks++;
  uint32_t nextIdx = _refresh_step + 1u;
  if (nextIdx >= kRefreshStepCount) {
    nextIdx = kRefreshStepCount - 1u;
  }
  _refresh_step = nextIdx;
  const uint32_t nextDelayMs = kRefreshDelaysMs[nextIdx];

  if (_refresh_logs < kMaxRefreshLogs) {
    _refresh_logs++;
    native_qcom_battery_stats.logs_written++;
    int installed = 0;
    int extConnected = 0;
    int32_t curCap = 0;
    int32_t maxCap = 0;
    (void)publishedBool(this, "BatteryInstalled", &installed);
    (void)publishedBool(this, "ExternalConnected", &extConnected);
    const bool hasCurCap = publishedInt(this, "CurrentCapacity", &curCap);
    (void)publishedInt(this, "MaxCapacity", &maxCap);
    const char *errStr = "<none>";
    OSObject *errObj = getProperty("ErrorCondition");
    if (OSSymbol *errSym = OSDynamicCast(OSSymbol, errObj)) {
      const char *s = errSym->getCStringNoCopy();
      if (s != nullptr) {
        errStr = s;
      }
    } else if (OSString *errStrObj = OSDynamicCast(OSString, errObj)) {
      const char *s = errStrObj->getCStringNoCopy();
      if (s != nullptr) {
        errStr = s;
      }
    }
    if (hasCurCap) {
      IOLog("%srefresh n=%u next_ms=%u inst=%d ext=%d cap=%d/%d err=%s\n",
            kLogPrefix, static_cast<unsigned>(_refresh_ticks),
            static_cast<unsigned>(nextDelayMs), installed, extConnected,
            static_cast<int>(curCap), static_cast<int>(maxCap), errStr);
    } else {
      IOLog("%srefresh n=%u next_ms=%u inst=%d ext=%d cap=- err=%s\n",
            kLogPrefix, static_cast<unsigned>(_refresh_ticks),
            static_cast<unsigned>(nextDelayMs), installed, extConnected,
            errStr);
    }
  } else {
    native_qcom_battery_stats.logs_suppressed++;
  }

  if (_refresh_timer != nullptr && _refresh_stopping == 0u) {
    (void)_refresh_timer->setTimeoutMS(nextDelayMs);
  }
}

bool KimitkBatteryPowerSource::onBootReadyMatch(void *target, void *refCon,
                                                IOService *newService,
                                                IONotifier *notifier) {
  (void)refCon;
  (void)newService;
  KimitkBatteryPowerSource *self =
      static_cast<KimitkBatteryPowerSource *>(target);
  if (self == nullptr) {
    return false;
  }
  if (notifier != nullptr) {
    notifier->disable();
  }
  self->handleBootReadyMatch();
  return true;
}

void KimitkBatteryPowerSource::handleBootReadyMatch() {
  if (__atomic_load_n(&_started, __ATOMIC_ACQUIRE) == 0u ||
      __atomic_load_n(&_refresh_stopping, __ATOMIC_ACQUIRE) != 0u) {
    return;
  }
  if (__atomic_exchange_n(&_deferred_armed, 1u, __ATOMIC_ACQ_REL) != 0u) {
    return;
  }
  startRefreshTimer();
}

void KimitkBatteryPowerSource::registerBootNotifier() {
  using namespace qcom_battery_driver;
  __atomic_store_n(&_deferred_armed, 0u, __ATOMIC_RELEASE);
  /* Defer IOWorkLoop/IOTimerEventSource creation and setTimeoutMS() until
   * IOBlockStorageDriver matches (after ml_processor_register, cpu_start 1..3,
   * and NativeSdcc ready, and right before launchd/powerd start).
   * Uses OSSymbol("IOServiceMatched") — XNU's interned gIOMatchedNotification
   * value — so no extra _gIO* undefined symbol enters the bundle allowlist. */
  const OSSymbol *type = OSSymbol::withCString("IOServiceMatched");
  OSDictionary *matching = IOService::serviceMatching("IOBlockStorageDriver");
  if (type == nullptr || matching == nullptr) {
    if (type != nullptr) {
      type->release();
    }
    if (matching != nullptr) {
      matching->release();
    }
    native_qcom_battery_stats.refresh_failures++;
    if (budgetAllow()) {
      IOLog("%s%s\n", kLogPrefix, kLogRefreshTimerFail);
    }
    return;
  }
  IONotifier *n = IOService::addMatchingNotification(
      type, matching, &KimitkBatteryPowerSource::onBootReadyMatch, this,
      nullptr, 0);
  type->release();
  matching->release();
  if (n == nullptr) {
    native_qcom_battery_stats.refresh_failures++;
    if (budgetAllow()) {
      IOLog("%s%s\n", kLogPrefix, kLogRefreshTimerFail);
    }
    return;
  }
  if (__atomic_load_n(&_refresh_stopping, __ATOMIC_ACQUIRE) != 0u) {
    n->remove();
    return;
  }
  _boot_notifier = n;
}

void KimitkBatteryPowerSource::removeBootNotifier() {
  IONotifier *n = _boot_notifier;
  _boot_notifier = nullptr;
  if (n != nullptr) {
    n->remove();
  }
}

void KimitkBatteryPowerSource::startRefreshTimer() {
  using namespace qcom_battery_driver;
  _refresh_stopping = 0u;
  _refresh_step = 0u;
  _refresh_ticks = 0u;
  _refresh_logs = 0u;
  _refresh_loop = IOWorkLoop::workLoop();
  if (_refresh_loop == nullptr) {
    native_qcom_battery_stats.refresh_failures++;
    if (budgetAllow()) {
      IOLog("%s%s\n", kLogPrefix, kLogRefreshTimerFail);
    }
    return;
  }
  _refresh_timer = IOTimerEventSource::timerEventSource(
      this, &KimitkBatteryPowerSource::onRefreshTimer);
  if (_refresh_timer == nullptr ||
      _refresh_loop->addEventSource(_refresh_timer) != kIOReturnSuccess) {
    stopRefreshTimer();
    native_qcom_battery_stats.refresh_failures++;
    if (budgetAllow()) {
      IOLog("%s%s\n", kLogPrefix, kLogRefreshTimerFail);
    }
    return;
  }
  if (_refresh_timer->setTimeoutMS(kRefreshDelaysMs[0]) != kIOReturnSuccess) {
    stopRefreshTimer();
    native_qcom_battery_stats.refresh_failures++;
    if (budgetAllow()) {
      IOLog("%s%s\n", kLogPrefix, kLogRefreshTimerFail);
    }
    return;
  }
  _refresh_armed = 1u;
  native_qcom_battery_stats.refresh_started++;
}

void KimitkBatteryPowerSource::stopRefreshTimer() {
  _refresh_stopping = 1u;
  if (_refresh_timer != nullptr) {
    _refresh_timer->cancelTimeout();
    _refresh_timer->disable();
    if (_refresh_loop != nullptr) {
      _refresh_loop->removeEventSource(_refresh_timer);
    }
    _refresh_timer->release();
    _refresh_timer = nullptr;
  }
  if (_refresh_loop != nullptr) {
    _refresh_loop->release();
    _refresh_loop = nullptr;
  }
  if (_refresh_armed != 0u) {
    _refresh_armed = 0u;
    native_qcom_battery_stats.refresh_stopped++;
  }
}

bool KimitkBatteryPowerSource::start(IOService *provider) {
  using namespace qcom_battery_driver;
  native_qcom_battery_stats.start_calls++;

  /* Gate first: a closed gate leaves no allocation, no registration, no
   * super::start() and no log line. */
  if (gateOpenFromBootArg() == 0) {
    native_qcom_battery_stats.gate_closed++;
    return false;
  }
  _gate_open = 1u;

  if (!super::start(provider)) {
    failStart();
    return false;
  }

  /* The first publish is always the safe unknown state until a real sample
   * succeeds. Nothing is fabricated. */
  if (publishUnverified() == 0) {
    failStart();
    return false;
  }

  _charger_enabled = chargerAllowedByBootArg() != 0 ? 1u : 0u;
#if defined(Y35A_SMB358_LIVE_KERNEL_ADAPTER)
  setChargerSource(&y35a_smb358_live_kernel_sample, nullptr);
#endif

  __atomic_store_n(&_refresh_stopping, 0u, __ATOMIC_RELEASE);
  __atomic_store_n(&_started, 1u, __ATOMIC_RELEASE);
  registerService();
  native_qcom_battery_stats.registered++;
  /* Do NOT create IOWorkLoop or call setTimeoutMS() during early boot
   * (before ml_processor_register / IOCPUInterruptController). Wait for
   * IOBlockStorageDriver to match so SMP and timers are online first. */
  registerBootNotifier();

  if (budgetAllow()) {
    IOLog("%s%s\n", kLogPrefix, kLogStartOk);
  }
  return true;
}

void KimitkBatteryPowerSource::stop(IOService *provider) {
  native_qcom_battery_stats.stop_calls++;
  __atomic_store_n(&_started, 0u, __ATOMIC_RELEASE);
  __atomic_store_n(&_refresh_stopping, 1u, __ATOMIC_RELEASE);
  removeBootNotifier();
  stopRefreshTimer();
  super::stop(provider);
}

/* Publish one result. The v2 consistency gate is applied first; a result
 * that fails the gate is refused and the safe unknown state is published
 * instead. Returns 1 when something was published. */
bool KimitkBatteryPowerSource::publishResult(const y35a_iopm_ps_result_t *r) {
  using namespace qcom_battery_driver;
  if (r == nullptr) {
    return false;
  }
  if (y35a_iopm_ps_validate_result(r) != 0u) {
    native_qcom_battery_stats.samples_rejected++;
    logNote(kLogRejected);
    return false;
  }
  return publishResultUnchecked(r);
}

/* v2 clear path for the unknown state. IOPMPowerSource::setCurrentCapacity() only writes,
 * so a CurrentCapacity published earlier would survive a later unknown sample. The
 * dictionary entry is removed, the IORegistry entry is removed, and settingsChangedSinceUpdate
 * is raised. The caller's updateStatus() publishes the change: updateStatus() returns early
 * unless that flag is set, and running it here would notify powerd with a torn snapshot.
 * IORegistryEntry::removeProperty() sends no notification by itself. Nothing is touched when
 * the key is in neither the dictionary nor the IORegistry.
 * UNVERIFIED (live-52): whether iOS 12 powerd treats an absent CurrentCapacity as unknown. */
void KimitkBatteryPowerSource::clearStaleCurrentCapacity() {
  if (properties == nullptr) {
    return;
  }
  if (properties->getObject(kIOPMPSCurrentCapacityKey) == nullptr &&
      getProperty(kIOPMPSCurrentCapacityKey) == nullptr) {
    return;
  }
  properties->removeObject(kIOPMPSCurrentCapacityKey);
  removeProperty(kIOPMPSCurrentCapacityKey);
  settingsChangedSinceUpdate = true;
}

bool KimitkBatteryPowerSource::publishResultUnchecked(
    const y35a_iopm_ps_result_t *r) {
  using namespace qcom_battery_driver;
  if (r == nullptr) {
    return false;
  }
  y35a_iopm_ps_published_key_t pub[20];
  zeroBytes(pub, sizeof(pub));
  unsigned int count = 0u;
  if (!bindPublished(r, pub, &count)) {
    return false;
  }
  y35a_iopm_ps_capacity_plan_t capacity_plan;
  if (y35a_iopm_ps_v4_capacity_plan(r, &capacity_plan) != 0u) {
    native_qcom_battery_stats.samples_rejected++;
    logNote(kLogRejected);
    return false;
  }
  if (y35a_iopm_ps_validate_published_v4(pub, count, r->soc_valid) != 0u) {
    native_qcom_battery_stats.samples_rejected++;
    logNote(kLogRejected);
    return false;
  }

  const y35a_iopm_ps_snapshot_t *p = &r->props;
  /* BatteryInstalled is the hard gate of the 16G102 powerd contract: it is
   * always the OSBoolean true singleton, regardless of the snapshot. */
  setBatteryInstalled(true);
  setExternalConnected(p->external_connected != 0u);
  setExternalChargeCapable(p->external_charge_capable != 0u);
  setIsCharging(p->is_charging != 0u);
  setAtWarnLevel(p->at_warn_level != 0u);
  setAtCriticalLevel(p->at_critical_level != 0u);
  if (capacity_plan.publish_current_capacity == 1u) {
    setCurrentCapacity(capacity_plan.current_capacity);
  } else if (capacity_plan.clear_stale_capacity == 1u) {
    clearStaleCurrentCapacity();
  }
  setMaxCapacity(p->max_capacity);
  setVoltage(p->voltage_mv);
  setAmperage(p->amperage_ma);
  setCycleCount(p->cycle_count);
  setLocation(p->location);

  /* Keys that have no dedicated setter in IOPMPowerSource: the 16G102
   * powerd contract adds them through setPSProperty with the OSSymbol key
   * and the exact OS type (OSBoolean / OSNumber, never an integer for a
   * boolean). Every temporary handed over is released afterwards: the
   * dictionary retains the value, the caller's reference is dropped, the
   * same pattern the v136 shell uses for setProperty / setObject. */
  {
    const OSSymbol *key = OSSymbol::withCString(kIOPMFullyChargedKey);
    if (key != nullptr) {
      setPSProperty(key, p->fully_charged ? kOSBooleanTrue : kOSBooleanFalse);
      key->release();
    }
  }
  {
    const OSSymbol *key = OSSymbol::withCString("AppleRawExternalConnected");
    if (key != nullptr) {
      setPSProperty(key,
                    p->apple_raw_external_connected ? kOSBooleanTrue
                                                    : kOSBooleanFalse);
      key->release();
    }
  }
  {
    OSNumber *n = OSNumber::withNumber(
        static_cast<unsigned long long>(
            static_cast<long long>(p->instant_amperage_ma)),
        32u);
    if (n != nullptr) {
      const OSSymbol *key = OSSymbol::withCString("InstantAmperage");
      if (key != nullptr) {
        setPSProperty(key, n);
        key->release();
      }
      n->release();
    }
  }
  {
    OSNumber *n = OSNumber::withNumber(
        static_cast<unsigned long long>(
            static_cast<long long>(p->temperature_centi_c)),
        32u);
    if (n != nullptr) {
      const OSSymbol *key = OSSymbol::withCString(kIOPMPSBatteryTemperatureKey);
      if (key != nullptr) {
        setPSProperty(key, n);
        key->release();
      }
      n->release();
    }
  }

  const char *err = y35a_iopm_ps_error_condition_name(r->status);
  if (err != nullptr) {
    const OSSymbol *sym = OSSymbol::withCString(err);
    if (sym != nullptr) {
      setErrorCondition(const_cast<OSSymbol *>(sym));
      sym->release();
    }
  } else if (properties != nullptr) {
    if (properties->getObject(kIOPMPSErrorConditionKey) != nullptr) {
      properties->removeObject(kIOPMPSErrorConditionKey);
      settingsChangedSinceUpdate = true;
    }
    if (getProperty(kIOPMPSErrorConditionKey) != nullptr) {
      removeProperty(kIOPMPSErrorConditionKey);
      settingsChangedSinceUpdate = true;
    }
  }
  return true;
}

bool KimitkBatteryPowerSource::bindPublished(
    const y35a_iopm_ps_result_t *r, y35a_iopm_ps_published_key_t *pub,
    unsigned int *count) {
  using namespace qcom_battery_driver;
  const y35a_iopm_ps_snapshot_t *p = &r->props;
  unsigned int n = 0u;
  if (pub == nullptr || count == nullptr) {
    return false;
  }
  /* The key table order: the required keys first, then the recommended
   * keys. Every name below is a literal of y35a_iopm_ps_required_keys(). */
  pub[n].name = "BatteryInstalled";
  pub[n].kind = Y35A_IOPM_PS_KEY_KIND_BOOL;
  pub[n].present = 1;
  pub[n].bool_value = p->present ? 1 : 0;
  pub[n].int_value = 0;
  n++;
  if (r->soc_valid == 1) {
    pub[n].name = "CurrentCapacity";
    pub[n].kind = Y35A_IOPM_PS_KEY_KIND_INT;
    pub[n].present = 1;
    pub[n].bool_value = 0;
    pub[n].int_value = static_cast<int32_t>(p->current_capacity);
    n++;
  }
  pub[n].name = "MaxCapacity";
  pub[n].kind = Y35A_IOPM_PS_KEY_KIND_INT;
  pub[n].present = 1;
  pub[n].bool_value = 0;
  pub[n].int_value = static_cast<int32_t>(p->max_capacity);
  n++;
  pub[n].name = "ExternalConnected";
  pub[n].kind = Y35A_IOPM_PS_KEY_KIND_BOOL;
  pub[n].present = 1;
  pub[n].bool_value = p->external_connected ? 1 : 0;
  pub[n].int_value = 0;
  n++;
  pub[n].name = "IsCharging";
  pub[n].kind = Y35A_IOPM_PS_KEY_KIND_BOOL;
  pub[n].present = 1;
  pub[n].bool_value = p->is_charging ? 1 : 0;
  pub[n].int_value = 0;
  n++;
  pub[n].name = "AppleRawExternalConnected";
  pub[n].kind = Y35A_IOPM_PS_KEY_KIND_BOOL;
  pub[n].present = 1;
  pub[n].bool_value = p->apple_raw_external_connected ? 1 : 0;
  pub[n].int_value = 0;
  n++;
  pub[n].name = "ExternalChargeCapable";
  pub[n].kind = Y35A_IOPM_PS_KEY_KIND_BOOL;
  pub[n].present = 1;
  pub[n].bool_value = p->external_charge_capable ? 1 : 0;
  pub[n].int_value = 0;
  n++;
  pub[n].name = "FullyCharged";
  pub[n].kind = Y35A_IOPM_PS_KEY_KIND_BOOL;
  pub[n].present = 1;
  pub[n].bool_value = p->fully_charged ? 1 : 0;
  pub[n].int_value = 0;
  n++;
  pub[n].name = "Temperature";
  pub[n].kind = Y35A_IOPM_PS_KEY_KIND_INT;
  pub[n].present = 1;
  pub[n].bool_value = 0;
  pub[n].int_value = p->temperature_centi_c;
  n++;
  pub[n].name = "Voltage";
  pub[n].kind = Y35A_IOPM_PS_KEY_KIND_INT;
  pub[n].present = 1;
  pub[n].bool_value = 0;
  pub[n].int_value = static_cast<int32_t>(p->voltage_mv);
  n++;
  pub[n].name = "Amperage";
  pub[n].kind = Y35A_IOPM_PS_KEY_KIND_INT;
  pub[n].present = 1;
  pub[n].bool_value = 0;
  pub[n].int_value = p->amperage_ma;
  n++;
  pub[n].name = "InstantAmperage";
  pub[n].kind = Y35A_IOPM_PS_KEY_KIND_INT;
  pub[n].present = 1;
  pub[n].bool_value = 0;
  pub[n].int_value = p->instant_amperage_ma;
  n++;
  pub[n].name = "CycleCount";
  pub[n].kind = Y35A_IOPM_PS_KEY_KIND_INT;
  pub[n].present = 1;
  pub[n].bool_value = 0;
  pub[n].int_value = static_cast<int32_t>(p->cycle_count);
  n++;
  pub[n].name = "AtCriticalLevel";
  pub[n].kind = Y35A_IOPM_PS_KEY_KIND_BOOL;
  pub[n].present = 1;
  pub[n].bool_value = p->at_critical_level ? 1 : 0;
  pub[n].int_value = 0;
  n++;
  *count = n;
  return true;
}

int KimitkBatteryPowerSource::sampleAndPublish() {
  using namespace qcom_battery_driver;
  native_qcom_battery_stats.samples++;
  if (!_started) {
    return 0;
  }
  /* Stage-4 diagnostics: best-effort, independent of every branch below.
   * A missing callback or a failed transaction here never changes what
   * this function publishes -- y35a_batt_stage4_capture leaves its output
   * at the cleared, not-reached state for exactly that case, and this
   * result is read back only through lastStage4(), never fed into _aux,
   * _ps_policy or any published key. */
  (void)y35a_batt_stage4_capture(_smb358_read_fn, _smb358_ctx,
                                 _smb358_probe_regs, _smb358_probe_count,
                                 _vmbms_read_fn, _vmbms_ctx, &_last_stage4);
  if (_read_fn == nullptr) {
    logNote(kLogUnverifiedUnbound);
    (void)publishUnverified();
    return 0;
  }

  bool source_verified = y35a_pd1502_battery_sampling_ready() != 0;
#if defined(MOCK_IOKIT_IOSERVICE_H) && !defined(KERNEL) && !defined(__ENVIRONMENT_IPHONE_OS_VERSION_MIN_REQUIRED__)
  source_verified = source_verified || _synthetic_host_source != 0u;
#endif
  if (!source_verified) {
    zeroBytes(&_last_bms, sizeof(_last_bms));
    zeroBytes(&_last_lbc, sizeof(_last_lbc));
    y35a_pm8916_battery_identity_clear(
        &_last_bms.identity, Y35A_PM8916_BATTERY_ERR_UNVERIFIED);
    y35a_pm8916_battery_identity_clear(
        &_last_lbc.identity, Y35A_PM8916_BATTERY_ERR_UNVERIFIED);
    _last_error = static_cast<uint32_t>(-Y35A_PM8916_BATTERY_ERR_UNVERIFIED);
    native_qcom_battery_stats.samples_failed++;
    logNote(kLogUnverifiedSource);
    (void)publishUnverified();
    return 0;
  }

  /* Zero-initialised first: the read helpers fill every field, and a
   * struct left partially written on an early return never reaches the
   * cores with an indeterminate byte. */
  y35a_pm8916_bms_raw_t bms;
  y35a_pm8916_lbc_raw_t lbc;
  zeroBytes(&bms, sizeof(bms));
  zeroBytes(&lbc, sizeof(lbc));
  y35a_pm8916_battery_identity_clear(&bms.identity, 0);
  y35a_pm8916_battery_identity_clear(&lbc.identity, 0);
  zeroBytes(&_last_bms, sizeof(_last_bms));
  zeroBytes(&_last_lbc, sizeof(_last_lbc));

  int err = y35a_pm8916_battery_read_bms(_read_fn, _read_ctx, &bms);
  if (err != 0) {
    /* The failed read's identity (error code, failed address, reads done)
     * is the only diagnostic of where the SPMI read stopped: record it
     * before falling back. */
    _last_bms = bms;
    _last_error = static_cast<uint32_t>(-static_cast<int32_t>(err));
    native_qcom_battery_stats.samples_failed++;
    logNote(kLogUnverifiedRead);
    (void)publishUnverified();
    return 0;
  }
  _last_bms = bms;
  err = y35a_pm8916_battery_read_lbc(_read_fn, _read_ctx, &lbc);
  if (err != 0) {
    lbc.ok = 0;
    native_qcom_battery_stats.samples_failed++;
  }
  _last_lbc = lbc;

  /* Charger state machine first, then the IOPMPowerSource mapping. Both take
   * the same ps_policy so the conversions agree. */
  y35a_bms_chg_result_t chg;
  zeroBytes(&chg, sizeof(chg));
  int chg_err = y35a_bms_chg_step(&_chg_ctx, &bms, &lbc,
                                  Y35A_BMS_CHG_PMIC_STATUS_OFF, &_chg_policy,
                                  &_ps_policy, &chg);
  y35a_iopm_ps_result_t res;
  zeroBytes(&res, sizeof(res));
  int map_err;
  if (chg_err == 0) {
    map_err = y35a_bms_chg_to_iopm(&chg, &bms, &lbc, &_ps_policy, &_overrides,
                                   &_aux, &res);
  } else {
    map_err = chg_err;
  }
  if (map_err != 0) {
    _last_error = static_cast<uint32_t>(-static_cast<int32_t>(map_err));
    native_qcom_battery_stats.samples_failed++;
    logNote(kLogUnverifiedRead);
    (void)publishUnverified();
    return 0;
  }

  _last_eval = res;
  if (!publishResult(&res)) {
    logNote(kLogUnverifiedNoSoc);
    (void)publishUnverified();
    return 0;
  }
  _last = res;
  _last_status = res.status;
  _last_unverified = 0u;
  updateStatus();
  if (res.state == Y35A_IOPM_PS_STATE_VALID) {
    native_qcom_battery_stats.samples_ok++;
    return 1;
  }
  native_qcom_battery_stats.samples_unknown++;
  return 0;
}

void KimitkBatteryPowerSource::buildUnverified(y35a_iopm_ps_result_t *out) {
  using namespace qcom_battery_driver;
  /* The explicit UNVERIFIED safe state. It is the core's own read-failure
   * result with the bench bring-up switch set: bms->ok == 0, presence from
   * the override, every measured value unknown (50 %, not a percentage;
   * 0 mV, 0 mA, 20.00 C; all booleans false). The status carries
   * Y35A_IOPM_PS_STATUS_BMS_READ_FAILED and
   * Y35A_IOPM_PS_STATUS_BRINGUP_PRESENT_OVERRIDE, so the result is marked
   * UNVERIFIED by construction and the validator reports
   * Y35A_IOPM_PS_VIOL_BRINGUP_PRESENT: it never passes the production
   * gate and is never derived from a fabricated percentage. The bring-up
   * switch is set here only; the normal sample path leaves it 0. */
  y35a_pm8916_bms_raw_t bms;
  y35a_pm8916_lbc_raw_t lbc;
  zeroBytes(&bms, sizeof(bms));
  zeroBytes(&lbc, sizeof(lbc));
  y35a_pm8916_battery_identity_clear(&bms.identity, 0);
  y35a_pm8916_battery_identity_clear(&lbc.identity, 0);
  bms.ok = 0u;
  lbc.ok = 0u;
  y35a_iopm_ps_overrides_t ov = _overrides;
  ov.bringup_force_present = 1u;
  /* A diagnostic override or caller-supplied charger flag is not a
   * measurement. The fallback must remain unknown even after such input. */
  ov.forced = 0u;
  ov.forced_capacity = 0u;
  y35a_iopm_ps_aux_t aux;
  zeroBytes(&aux, sizeof(aux));

  /* Route the fallback through the same state machine and mapping as a
   * measured sample, so the safe unknown state can never disagree with the
   * sample path: the two functions are the only source of the published
   * snapshot. */
  y35a_bms_chg_result_t chg;
  zeroBytes(&chg, sizeof(chg));
  (void)y35a_bms_chg_step(&_chg_ctx, &bms, &lbc,
                         Y35A_BMS_CHG_PMIC_STATUS_OFF, &_chg_policy,
                         &_ps_policy, &chg);
  y35a_iopm_ps_result_t res;
  zeroBytes(&res, sizeof(res));
  (void)y35a_bms_chg_to_iopm(&chg, &bms, &lbc, &_ps_policy, &ov, &aux, &res);

  /* The UNVERIFIED marker is applied after the mapping: the mapping's
   * unknown branch clears the critical/warn levels and never raises a
   * charging flag, but it does not know about the bring-up override. */
  res.status |= (uint16_t)(Y35A_IOPM_PS_STATUS_BMS_READ_FAILED |
                           Y35A_IOPM_PS_STATUS_BRINGUP_PRESENT_OVERRIDE);
  /* The state is UNKNOWN by definition: presence is an explicit override
   * and capacity is the safe unknown value, never a measured percentage. */
  res.state = Y35A_IOPM_PS_STATE_UNKNOWN;
  (void)y35a_iopm_ps_enforce_invariants(&res.props, &res.status);
  *out = res;
}

int KimitkBatteryPowerSource::publishUnverified() {
  using namespace qcom_battery_driver;
  y35a_iopm_ps_result_t res;
  zeroBytes(&res, sizeof(res));
  buildUnverified(&res);
  _charger_published = 0u;
  _last_eval = res;
  _last = res;
  _last_status = res.status;
  _last_unverified = 1u;
  if (!publishResultUnchecked(&res)) {
    /* The key-table check refused the override result: publish nothing
     * new, but still record the status and say so in the log. */
    logNote(kLogRejected);
    return 0;
  }
  updateStatus();
  native_qcom_battery_stats.samples_unknown++;
  logNote(kLogGateOverride);
  return 1;
}

int KimitkBatteryPowerSource::sampleChargerAndPublish() {
  using namespace qcom_battery_driver;
  if (_started == 0u || _charger_enabled == 0u || _charger_fn == nullptr) {
    return 0;
  }
  native_qcom_battery_stats.charger_samples++;
  y35a_smb358_ro_clear(&_last_charger);
  zeroBytes(&_last_charger_diag, sizeof(_last_charger_diag));
  _charger_fn(_charger_ctx, &_last_charger, &_last_charger_diag);
  const y35a_smb358_ro_state_t &s = _last_charger;
  const y35a_smb358_live_diag_t &d = _last_charger_diag;

  if (_charger_logs < kMaxChargerLogs) {
    _charger_logs++;
    native_qcom_battery_stats.logs_written++;
    IOLog("%ssmb358 n=%u rc=%d st=%d reads=%u ext=%d chg=%d full=%d ph=%d "
          "flt=%03x port=%d\n",
          kLogPrefix,
          static_cast<unsigned>(native_qcom_battery_stats.charger_samples),
          d.rc, static_cast<int>(s.status), static_cast<unsigned>(s.reads_done),
          s.external_known ? static_cast<int>(s.external_connected) : -1,
          s.charging_known ? static_cast<int>(s.is_charging) : -1,
          s.full_known ? static_cast<int>(s.fully_charged) : -1,
          static_cast<int>(s.phase), static_cast<unsigned>(s.faults),
          static_cast<int>(s.port));
    /* raw is in read order: 39 30 35 36 37 38 3d 3e 00 01 39 */
    IOLog("%ssmb358 raw=%02x%02x%02x%02x%02x%02x%02x%02x%02x%02x%02x "
          "v=%08x a=%08x q=%08x p=%03x/%03x\n",
          kLogPrefix, s.raw[0], s.raw[1], s.raw[2], s.raw[3], s.raw[4],
          s.raw[5], s.raw[6], s.raw[7], s.raw[8], s.raw[9], s.raw[10], d.vote,
          d.ahb, d.apps, d.pin14, d.pin15);
  } else {
    native_qcom_battery_stats.logs_suppressed++;
  }

  if (s.external_known != 1u) {
    if (_charger_published != 0u) {
      (void)publishUnverified();
    }
    return 0;
  }

  y35a_iopm_ps_result_t res;
  zeroBytes(&res, sizeof(res));
  buildUnverified(&res);
  res.props.external_connected = s.external_connected != 0u ? 1 : 0;
  res.props.external_charge_capable =
      (s.external_connected != 0u &&
       (s.faults & Y35A_SMB358_RO_FAULT_BLOCKING) == 0u)
          ? 1
          : 0;
  res.props.is_charging = (s.charging_known != 0u && s.is_charging != 0u) ? 1 : 0;
  res.props.fully_charged = (s.full_known != 0u && s.fully_charged != 0u) ? 1 : 0;
  /* Capacity stays unknown because there is no fuel gauge read, which is not
   * the same thing as a failed PMIC read. */
  res.status &= static_cast<uint16_t>(
      ~(Y35A_IOPM_PS_STATUS_BMS_READ_FAILED |
        Y35A_IOPM_PS_STATUS_LBC_READ_FAILED |
        Y35A_IOPM_PS_STATUS_LBC_ONLINE_UNVERIFIED));
  res.status |= Y35A_IOPM_PS_STATUS_NO_USABLE_SOC;
  (void)y35a_iopm_ps_enforce_invariants(&res.props, &res.status);
  _last_eval = res;
  if (!publishResultUnchecked(&res)) {
    logNote(kLogRejected);
    return 0;
  }
  _last = res;
  _last_status = res.status;
  _last_unverified = 1u;
  _charger_published = 1u;
  native_qcom_battery_stats.charger_ok++;
  updateStatus();
  return 1;
}

void KimitkBatteryPowerSource::commit() {
  updateStatus();
}

unsigned int KimitkBatteryPowerSource::readPublished(
    qcom_battery_driver::PublishedKey *out, unsigned int max) const {
  using namespace qcom_battery_driver;
  static const char *const kKeys[] = {
      "BatteryInstalled", "CurrentCapacity", "MaxCapacity",
      "ExternalConnected", "IsCharging", "AppleRawExternalConnected",
      "ExternalChargeCapable", "FullyCharged", "Temperature", "Voltage",
      "Amperage", "InstantAmperage", "CycleCount", "AtCriticalLevel"};
  static const y35a_iopm_ps_key_kind_t kKinds[] = {
      Y35A_IOPM_PS_KEY_KIND_BOOL, Y35A_IOPM_PS_KEY_KIND_INT,
      Y35A_IOPM_PS_KEY_KIND_INT,  Y35A_IOPM_PS_KEY_KIND_BOOL,
      Y35A_IOPM_PS_KEY_KIND_BOOL, Y35A_IOPM_PS_KEY_KIND_BOOL,
      Y35A_IOPM_PS_KEY_KIND_BOOL, Y35A_IOPM_PS_KEY_KIND_BOOL,
      Y35A_IOPM_PS_KEY_KIND_INT,  Y35A_IOPM_PS_KEY_KIND_INT,
      Y35A_IOPM_PS_KEY_KIND_INT,  Y35A_IOPM_PS_KEY_KIND_INT,
      Y35A_IOPM_PS_KEY_KIND_INT,  Y35A_IOPM_PS_KEY_KIND_BOOL};
  unsigned int n = 0u;
  if (out == nullptr) {
    return 0u;
  }
  const unsigned int total = sizeof(kKeys) / sizeof(kKeys[0]);
  for (unsigned int i = 0u; i < total && n < max; ++i) {
    out[n].name = kKeys[i];
    out[n].kind = kKinds[i];
    out[n].present = 0;
    out[n].bool_value = 0;
    out[n].int_value = 0;
    if (kKinds[i] == Y35A_IOPM_PS_KEY_KIND_BOOL) {
      int v = 0;
      if (publishedBool(this, kKeys[i], &v)) {
        out[n].present = 1;
        out[n].bool_value = v;
      }
    } else {
      int32_t v = 0;
      if (publishedInt(this, kKeys[i], &v)) {
        out[n].present = 1;
        out[n].int_value = v;
      }
    }
    n++;
  }
  return n;
}

#undef super
#pragma pop_macro("super")
