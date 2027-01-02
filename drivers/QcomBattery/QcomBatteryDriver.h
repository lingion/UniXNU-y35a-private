// SPDX-License-Identifier: BSD-2-Clause-Patent
//
// QcomBatteryDriver -- IOPMPowerSource kernel shell around the offline
// battery-16g102-v2-fix cores (y35a_iopm_powersource_core_v2.h and
// y35a_pm8916_charger_bms_core_v2.h).
//
// Default off. Only a present, non-zero boot-arg y35a_batt_ro opens the gate
// (absent, parse failure or 0 keep it closed). With the gate closed start()
// returns false before any allocation, registration, property or log line.
//
// Class names (16G102 evidence: KIMITK-16g102-batt-recents-mic-hud-contracts.md
// section 1.1 -- powerd matches IOPMPowerSource by class name and never by a
// subclass name):
//   IOPMPowerSource            XNU 4903 base class (IOKit/pwr_mgt/
//                              IOPMPowerSource.h). The shell registers a
//                              subclass; IOObjectConformsTo(service,
//                              "IOPMPowerSource") walks the superclass chain.
//   KimitkBatteryPowerSource   the registered subclass.
//
// The implementation includes only XNU 4903 IOKit headers and the v2 cores.
// The host test compiles the same translation unit against mock_iokit/.

#ifndef QCOM_BATTERY_DRIVER_H
#define QCOM_BATTERY_DRIVER_H

#include <IOKit/pwr_mgt/IOPMPowerSource.h>

#include "y35a_iopm_powersource_core_v4_v144.h"
#include "y35a_pm8916_charger_bms_core_v2.h"
#include "y35a_batt_stage4_smb358_vmbms_real_ro_v1.h"
/* Real kernel builds get the MMIO adapter; the mock IOKit host build does not
 * and injects its own charger source. */
#if !defined(MOCK_IOKIT_IOSERVICE_H)
#define Y35A_SMB358_LIVE_KERNEL_ADAPTER 1
#endif
#include "y35a_batt_smb358_live_v144.h"

namespace qcom_battery_driver {

/* Boot-arg key that opens the gate. Present and non-zero only. */
#define QCOM_BATTERY_BOOTARG "y35a_batt_ro"
/* With the gate open, SMB358 sampling is on; "y35a_batt_smb=0" turns it off. */
#define QCOM_BATTERY_BOOTARG_SMB358 "y35a_batt_smb"

/* One SMB358 sample (external power / charging / full; never a capacity). */
typedef void (*ChargerSampleFn)(void *ctx, y35a_smb358_ro_state_t *out,
                                y35a_smb358_live_diag_t *diag);

/* One read-only SPMI callback: y35a_spmi_read_fn signature. The shell never
 * owns a write path; this is the only hardware access point in the driver. */
typedef int (*ReadFn)(void *ctx, uint8_t sid, uint16_t addr, uint8_t *out_byte);

/* Stage-4 read-only I2C callback: y35a_i2c_read_fn signature. Diagnostics
 * only (see setSmb358ReadSource); never consulted by the publish path. */
typedef y35a_i2c_read_fn I2cReadFn;

enum : uint32_t {
  /* Log lines per event kind per boot (start attempts, gate decisions,
   * publish failures, read failures, property notes). */
  kLogLinesPerPhase = 8u,
  /* Maximum Y35A-BATT: refresh diagnostic lines per boot. */
  kMaxRefreshLogs = 8u,
  /* Number of steps in the stepped refresh schedule before repeating 60 s. */
  kRefreshStepCount = 4u,
  /* Completed refresh ticks before the first SMB358 sample. Tick 1 (+5 s) is
   * skipped so the sample cannot overlap the boot-time QUP4 probe. */
  kChargerFirstTick = 1u,
  /* SMB358 log pairs per boot. */
  kMaxChargerLogs = 8u
};

struct DriverStats {
  uint32_t start_calls;        /* start() entries */
  uint32_t gate_closed;        /* gate closed: start() returned false */
  uint32_t start_failures;     /* gate open, start() failed */
  uint32_t registered;         /* gate open, registerService() called */
  uint32_t stop_calls;
  uint32_t samples;            /* sampleAndPublish() entries */
  uint32_t samples_ok;         /* read_ok and a VALID result published */
  uint32_t samples_unknown;    /* published the safe unknown state */
  uint32_t samples_failed;     /* SPMI read failed or core refused */
  uint32_t samples_rejected;   /* result refused by the consistency gate */
  uint32_t refresh_started;    /* stepped refresh timer armed */
  uint32_t refresh_failures;   /* timer work loop or source setup failed */
  uint32_t refresh_ticks;      /* timer-triggered updateStatus() re-publishes */
  uint32_t refresh_stopped;    /* refresh timer cancelled and released */
  uint32_t unverified_logs;    /* UNVERIFIED lines written */
  uint32_t logs_written;       /* IOLog lines written by this shell */
  uint32_t logs_suppressed;    /* lines past the per-event budget */
  uint32_t charger_samples;    /* SMB358 samples attempted */
  uint32_t charger_ok;         /* samples that yielded external power state */
};

/* Host test only: clears the per-boot log budgets so independent test cases
 * start from a fresh boot state. The kernel build never calls it. */
void resetLogBudgetsForTest();

/* A complete, already-published property set, read back from the object.
 * `kind` follows the y35a_iopm_ps_key_kind_t enum (0 OSBoolean, 1 OSNumber).
 * `present` is 0 when the key is absent. */
struct PublishedKey {
  const char *name;
  y35a_iopm_ps_key_kind_t kind;
  int present;
  int bool_value;
  int32_t int_value;
};

}  // namespace qcom_battery_driver

class IOWorkLoop;
class IOTimerEventSource;
class IONotifier;

class KimitkBatteryPowerSource : public IOPMPowerSource {
  OSDeclareDefaultStructors(KimitkBatteryPowerSource)

 public:
  using IOPMPowerSource::init;
  bool init(OSDictionary *dictionary) override;
  void free() override;
  bool start(IOService *provider) override;
  void stop(IOService *provider) override;

  /* Open the gate and bind the read-only SPMI callback. Both are fixed once
   * in start(); a later call with a different pointer is refused. */
  void setReadSource(qcom_battery_driver::ReadFn read_fn, void *ctx);
  /* Stage-4 diagnostics only: bind the read-only SMB358 I2C callback and
   * the VM_BMS identity SPMI callback used solely to capture
   * y35a_batt_stage4_snapshot_t for lastStage4() / logging. Both are fixed
   * once in start(), exactly like setReadSource. Binding either or both
   * never changes what sampleAndPublish() publishes: the SMB358 register
   * and VM_BMS field semantics stay UNVERIFIED (see
   * y35a_batt_stage4_smb358_vmbms_real_ro_v1.h), so the publish path is
   * unchanged by this call. */
  void setSmb358ReadSource(qcom_battery_driver::I2cReadFn read_fn, void *ctx,
                           qcom_battery_driver::ReadFn vmbms_read_fn,
                           void *vmbms_ctx);
  /* Registers to probe for stage4 diagnostics only, 0..4 of them. This
   * driver asserts no SMB358 register address itself (see the header
   * banner): the caller supplies addresses from its own reviewed,
   * authorized register map, or supplies none. A call with count > 4 is
   * refused (returns false) and leaves any prior list untouched. */
  bool setSmb358ProbeRegisters(const uint8_t *regs, unsigned count);
#if defined(MOCK_IOKIT_IOSERVICE_H) && !defined(KERNEL) && !defined(__ENVIRONMENT_IPHONE_OS_VERSION_MIN_REQUIRED__)
  /* Memory fixtures only. This API and its state are absent on iOS/kernel
   * targets and with actual IOKit headers. Ordinary setReadSource never
   * grants evidence or bypasses the production source contract. */
  void setSyntheticSourceForHostTest(qcom_battery_driver::ReadFn read_fn,
                                     void *ctx);
#endif
  void setPolicy(const y35a_iopm_ps_policy_t *ps_policy,
                 const y35a_bms_chg_policy_t *chg_policy);
  void setOverrides(const y35a_iopm_ps_overrides_t *overrides);
  void setAux(const y35a_iopm_ps_aux_t *aux);

  /* First require the PD1502 source contract; otherwise publish UNVERIFIED
   * without invoking a callback, even with y35a_batt_ro=1. Fixture pipeline:
   * SPMI read (BMS, LBC) -> v2 charger state machine ->
   * v2 IOPMPowerSource mapping -> invariant gate -> IORegistry publish.
   * Returns 1 when a VALID result was published, 0 when the safe unknown
   * state was published or the sample was refused. */
  int sampleAndPublish();
  /* No SPMI: publish the safe unknown state (UNVERIFIED). Never fabricates a
   * percentage. Returns 1 when published. */
  int publishUnverified();
  /* Refresh updateStatus() after a publish. */
  void commit();

  /* Bind the SMB358 sample source, once. */
  void setChargerSource(qcom_battery_driver::ChargerSampleFn fn, void *ctx);
  /* Publish ExternalConnected / IsCharging / FullyCharged from one SMB358
   * sample over the unknown-capacity state. A failed sample after a good one
   * falls back to the unknown state so no stale flag survives. Returns 1 when
   * SMB358 values were published. */
  int sampleChargerAndPublish();
  const y35a_smb358_ro_state_t *lastCharger() const { return &_last_charger; }

  /* Read back every published key (for y35a_iopm_ps_validate_published). */
  unsigned int readPublished(qcom_battery_driver::PublishedKey *out,
                             unsigned int max) const;

  /* Accessors read the state as a byte: the object is only guaranteed to
   * be initialised after init(), and a bool load of an uninitialised object
   * is undefined behaviour. */
  bool gateOpen() const { return _gate_open != 0u; }
  bool started() const { return _started != 0u; }
  bool deferredWaiting() const { return _boot_notifier != nullptr; }
  bool refreshArmed() const { return _refresh_timer != nullptr; }
  uint32_t refreshTicks() const { return _refresh_ticks; }
  const y35a_iopm_ps_result_t *lastResult() const { return &_last; }
  uint16_t lastStatus() const { return _last_status; }
  uint32_t lastError() const { return _last_error; }
  /* The raw bytes the last SPMI read returned, for diagnostics and tests. */
  const y35a_pm8916_bms_raw_t *lastBms() const { return &_last_bms; }
  const y35a_pm8916_lbc_raw_t *lastLbc() const { return &_last_lbc; }
  /* The v2 evaluate result of the most recent publish attempt (the one
   * that was refused, when publishResult() returned false). */
  const y35a_iopm_ps_result_t *lastEval() const { return &_last_eval; }
  /* The most recent stage4 diagnostic snapshot (SMB358 raw register
   * probes and the VM_BMS identity real-read), independent of what was
   * published. See y35a_batt_stage4_smb358_vmbms_real_ro_v1.h for the
   * honesty contract. */
  const y35a_batt_stage4_snapshot_t *lastStage4() const { return &_last_stage4; }

 private:
  void failStart();
  /* The unknown-capacity result both fallback and SMB358 publishing start
   * from; nothing is published here. */
  void buildUnverified(y35a_iopm_ps_result_t *res);
  bool publishResult(const y35a_iopm_ps_result_t *r);
  /* The UNVERIFIED fallback path: skips the measured-sample gate (the
   * result is marked by its BRINGUP_PRESENT violation on purpose) but still
   * runs the published key-table check and writes every key. */
  bool publishResultUnchecked(const y35a_iopm_ps_result_t *r);
  void logNote(const char *text);
  bool budgetAllow();
  bool bindPublished(const y35a_iopm_ps_result_t *r,
                     y35a_iopm_ps_published_key_t *pub, unsigned int *count);
  /* v2 clear path: removes a CurrentCapacity published earlier. The value lives in the
   * protected IOPMPowerSource properties dictionary and is mirrored to the IORegistry
   * only by updateStatus(), so both stores are cleared here. Whether powerd treats an
   * absent CurrentCapacity as unknown is UNVERIFIED until live-52 real-device bytes. */
  void clearStaleCurrentCapacity();
  void registerBootNotifier();
  void removeBootNotifier();
  static bool onBootReadyMatch(void *target, void *refCon,
                               IOService *newService, IONotifier *notifier);
  void handleBootReadyMatch();
  void startRefreshTimer();
  void stopRefreshTimer();
  static void onRefreshTimer(OSObject *owner, IOTimerEventSource *sender);
  void refreshTick();

  qcom_battery_driver::ReadFn _read_fn;
  void *_read_ctx;
  qcom_battery_driver::I2cReadFn _smb358_read_fn;
  void *_smb358_ctx;
  qcom_battery_driver::ReadFn _vmbms_read_fn;
  void *_vmbms_ctx;
  qcom_battery_driver::ChargerSampleFn _charger_fn;
  void *_charger_ctx;
  y35a_smb358_ro_state_t _last_charger;
  y35a_smb358_live_diag_t _last_charger_diag;
  uint32_t _charger_logs;
  uint8_t _charger_enabled;
  uint8_t _charger_published;
  y35a_batt_stage4_snapshot_t _last_stage4;
  uint8_t _smb358_probe_regs[4];
  unsigned _smb358_probe_count;
#if defined(MOCK_IOKIT_IOSERVICE_H) && !defined(KERNEL) && !defined(__ENVIRONMENT_IPHONE_OS_VERSION_MIN_REQUIRED__)
  uint8_t _synthetic_host_source;
#endif
  IONotifier *_boot_notifier;
  IOWorkLoop *_refresh_loop;
  IOTimerEventSource *_refresh_timer;
  uint32_t _refresh_step;
  uint32_t _refresh_ticks;
  uint32_t _refresh_logs;
  y35a_iopm_ps_policy_t _ps_policy;
  y35a_bms_chg_policy_t _chg_policy;
  y35a_iopm_ps_overrides_t _overrides;
  y35a_iopm_ps_aux_t _aux;
  y35a_bms_chg_ctx_t _chg_ctx;
  y35a_pm8916_bms_raw_t _last_bms;
  y35a_pm8916_lbc_raw_t _last_lbc;
  y35a_iopm_ps_result_t _last;
  y35a_iopm_ps_result_t _last_eval;
  uint16_t _last_status;
  uint32_t _last_error;
  uint8_t _gate_open;
  uint8_t _started;
  uint8_t _unverified_logged;
  uint8_t _publish_logged;
  uint8_t _logged_unbound;
  uint8_t _logged_read;
  uint8_t _logged_no_soc;
  uint8_t _last_unverified; /* 1: the previous published sample was an UNVERIFIED fallback */
  uint8_t _logged_rejected;
  uint8_t _refresh_stopping;
  uint8_t _refresh_armed;
  uint8_t _deferred_armed;
};

/* Filled in by the driver at link time (C linkage: one instance per kernel
 * link, like the other y35a drivers' native_* counters). */
extern "C" {
extern qcom_battery_driver::DriverStats native_qcom_battery_stats;
}

#endif  // QCOM_BATTERY_DRIVER_H
