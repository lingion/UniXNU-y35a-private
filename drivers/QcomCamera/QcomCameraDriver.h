// SPDX-License-Identifier: BSD-2-Clause-Patent
//
// QcomCameraDriver -- thin read-only IOKit M0/M1 shell around the four
// Y35A pure camera cores:
//   - y35a_camss_cci_ro_probe_v1.h    (CAMSS/CCI identity probe, read-only)
//   - y35a_camera_cci_sensor_scan_v1.h (CCI sensor chip-ID scan, read-only)
//   - y35a_camera_isp_config_core_v1.h (ISP mode, gate & geometry checks)
//   - y35a_camera_vfe_rdi_buf_core_v1.h (VFE/RDI ping-pong buffer ring FSM)
//
// Default off. Only boot-arg y35a_cam_ro=1 opens the gate (absent, parse
// failure, 0, or any value other than 1 keeps the gate closed). When the
// gate is closed start() returns false before any allocation, lock setup,
// super::start(), registration, or hardware callback.
//
// Provenance: every CAMSS/CCI base address, register offset, master offset,
// sensor 7-bit I2C address, chip-ID register, ISP lane/clock/alignment
// limit, and VFE/RDI format/alignment limit referenced by the underlying
// headers is UNVERIFIED_ON_PD1502.
//
// Zero-write contract: this shell exposes no MMIO write path, no I2C write
// path, no power/clock enable, no reset, and no interrupt ack/clear.

#ifndef QCOM_CAMERA_DRIVER_H
#define QCOM_CAMERA_DRIVER_H

#include <IOKit/IOLocks.h>
#include <IOKit/IOService.h>

#include "y35a_camera_cci_sensor_scan_v1.h"
#include "y35a_camera_isp_config_core_v1.h"
#include "y35a_camera_stage2_sensor_id_spec_v1.h"
#include "y35a_camera_vfe_rdi_buf_core_v1.h"
#include "y35a_camss_cci_ro_probe_v1.h"
#include "y35a_cam_ro_paddr_window_v1.h"

namespace qcom_camera_driver {

enum : uint32_t {
  /* Per-event-kind IOLog budget per boot. */
  kLogLinesPerPhase = 8u,
  /* Default VFE/RDI ping-pong ring depth (2..Y35A_CAM_VFE_BUF_MAX_SLOTS). */
  kPingPongSlots = 2u,
  /* Maximum candidate results stored per CCI master (matches table size). */
  kMaxScanResultsPerMaster = 8u,
  /* Exact boot-arg value that enables the read-only probe shell. */
  kBootArgEnableValue = 1u
};

/* Boot-arg parser hook (matches PE_parse_boot_argn signature). */
typedef int (*BootArgParseFn)(const char *arg_string, void *arg_ptr,
                              int max_len);

/* Caller-supplied read-only hooks and external attestations. By default
 * all function pointers are nullptr and all readiness/verification flags
 * are 0 so the shell touches no hardware and refuses capture start. */
struct ReadOnlyConfig {
  y35a_camss_cci_mmio_read32_fn mmio_read32;
  void *mmio_ctx;
  /* No production supplier exists yet. Zero means no hardware access. */
  y35a_cam_ro_guard_ops_t power_clock_guard;
  y35a_cam_cci_read16_fn cci_read16;
  void *cci_ctx;
  /* Caller attestations (never asserted by this shell). */
  uint8_t cci_clk_ready;
  uint8_t sensor_power_ready;
  uint8_t dt_verified;
  /* Optional ISP mode descriptor override; nullptr picks index 0. */
  const y35a_isp_mode_t *mode;
  /* Optional ISP limits override; nullptr picks y35a_isp_limits_default. */
  const y35a_isp_limits_t *isp_limits;
  /* Optional VFE limits override; nullptr picks default limits. */
  const y35a_cam_vfe_buf_limits_t *vfe_limits;
  /* VFE output format (Y35A_CAM_VFE_BUF_FMT_RAW10 or NV12; 0 = auto). */
  uint8_t vfe_fmt;
  /* Optional candidate-table override (host test only). nullptr or a zero
   * count picks the shipped PD1502_DT table (y35a_cam_candidates), whose
   * chip-ID fields are all 0x0000 and verified=0. A synthetic override may
   * pin a chip-ID to exercise the ID-match and ISP-gate paths. */
  const y35a_cam_candidate_t *candidates;
  size_t candidate_count;
};

struct DriverStats {
  uint32_t start_calls;
  uint32_t gate_closed;
  uint32_t start_failures;
  uint32_t registered;
  uint32_t stop_calls;
  uint32_t camss_probes_run;
  uint32_t camss_probe_ok;
  uint32_t cci_probes_run;
  uint32_t cci_probe_ok;
  uint32_t scan_runs;
  uint32_t scan_skipped;
  uint32_t scan_errors;
  uint32_t scan_matches;
  uint32_t isp_plans_run;
  uint32_t isp_gate_refused;
  uint32_t isp_geom_ok;
  uint32_t vfe_geom_ok;
  uint32_t vfe_init_ok;
  uint32_t vfe_submits_refused;
  uint32_t vfe_irqs_handled;
  uint32_t vfe_irqs_rejected;
  uint32_t logs_written;
  uint32_t logs_suppressed;
};

struct PipelineSnapshot {
  y35a_camss_cci_raw_t camss_raw;
  y35a_camss_cci_raw_t cci_raw;
  uint8_t camss_hw_plausible;
  uint8_t cci_hw_plausible;
  y35a_cam_scan_t scan_m0;
  y35a_cam_scan_t scan_m1;
  y35a_cam_scan_result_t results_m0[kMaxScanResultsPerMaster];
  y35a_cam_scan_result_t results_m1[kMaxScanResultsPerMaster];
  int results_m0_count;
  int results_m1_count;
  uint8_t sensor_identified;
  y35a_isp_plan_t isp_plan;
  y35a_isp_mode_report_t isp_geom_report;
  y35a_isp_out_layout_t isp_layout_report;
  uint8_t isp_geom_ok;
  y35a_cam_vfe_buf_geom_t vfe_geom;
  y35a_cam_vfe_buf_queue_t vfe_queue;
  uint8_t vfe_ready;
};

/* Returns 1 only when boot-arg y35a_cam_ro is present and equals 1. */
int gateOpenFromBootArg(BootArgParseFn parse_fn);

/* Clears a ReadOnlyConfig to all-safe defaults (null callbacks, flags 0). */
void clearReadOnlyConfig(ReadOnlyConfig *cfg);

/* Host test only: resets per-boot log budgets and one-shot flags. */
void resetLogBudgetsForTest();

/* Stage-2 metadata-only summary (PD1502_DT). Counts are read back from the
 * y35a_camera_stage2_sensor_id_spec_v1.h tables, so no constant can lie about
 * a mutated row. Every verified field is the OR of every row's verified flag
 * and therefore stays 0 until a PD1502 sample says otherwise. */
struct Stage2MetaSummary {
  uint32_t sensors;
  uint32_t vregs;
  uint32_t gpios;
  uint32_t pwrseq;
  uint32_t pinctrl;
  uint32_t regulators;
  uint32_t gdscs;
  uint32_t subnodes;
  uint32_t pinctrl_groups;
  uint32_t cci_timings;
  uint32_t dt_confirmed;
  uint32_t verified;
};

Stage2MetaSummary stage2MetaSummary();

/* Metadata-only disposition for a Stage-2 ID read. No input can ever return
 * Y35A_CAM2_GATE_OK: the only success value requires a caller-supplied
 * attestation that the shipped tables cannot produce. */
int stage2MetaDisposition(const y35a_cam2_attest_t *attest);

}  // namespace qcom_camera_driver

class KimitkCameraRoDevice : public IOService {
  OSDeclareDefaultStructors(KimitkCameraRoDevice)

 public:
  bool init(OSDictionary *dictionary = 0) override;
  void free() override;
  bool start(IOService *provider) override;
  void stop(IOService *provider) override;

  /* Attaches read-only callbacks and external attestations BEFORE start().
   * Passing nullptr resets to safe defaults (no callbacks, all flags 0).
   * Returns kIOReturnNotPermitted once started. */
  IOReturn configureReadOnly(const qcom_camera_driver::ReadOnlyConfig *cfg);

  /* Read-only snapshot copy (serialized by _lock once started). */
  IOReturn copySnapshot(qcom_camera_driver::PipelineSnapshot *out) const;

  /* VFE/RDI ping-pong buffer ring operations (serialized by _lock).
   * submitVfeSlot() refuses with kIOReturnNotPermitted unless the ISP
   * refuse-to-start gate passed (isp_plan.ok == 1). */
  IOReturn registerVfeSlot(uint8_t idx, uint64_t addr, uint64_t size,
                           int *core_rc = 0);
  IOReturn unregisterVfeSlot(uint8_t idx, int *core_rc = 0);
  IOReturn submitVfeSlot(uint8_t idx, int *core_rc = 0);
  IOReturn handleVfeIrq(uint8_t irq_kind, uint64_t ts_ns,
                        y35a_cam_vfe_buf_event_t *ev = 0, int *core_rc = 0);
  IOReturn returnVfeSlot(uint8_t idx, int *core_rc = 0);
  IOReturn cancelVfeSlot(uint8_t idx, int *core_rc = 0);
  IOReturn recoverVfeSlot(uint8_t idx, int *core_rc = 0);
  IOReturn resetVfeQueue(int *core_rc = 0);

  /* Publishes read-only IORegistry properties mirroring _snap. */
  bool publishProperties();

  bool isStarted() const { return _started; }

 private:
  bool failStart(IOService *provider);
  void releaseResources();
  void runReadOnlyPipeline();
  void runCamssAndCciProbes();
  void runSensorScans();
  void runIspValidation();
  bool initVfePingPong();
  void logPipelineSummaries();
  IOReturn mapVfeResult(int rc) const;

  mutable IOLock *_lock;
  qcom_camera_driver::ReadOnlyConfig _cfg;
  qcom_camera_driver::PipelineSnapshot _snap;
  y35a_cam_vfe_buf_slot_t _vfeSlots[qcom_camera_driver::kPingPongSlots];
  y35a_cam_ro_window_ctx_t _window;
  bool _started;
};

extern "C" {
extern qcom_camera_driver::DriverStats native_qcom_camera_stats;
}

#endif  // QCOM_CAMERA_DRIVER_H
