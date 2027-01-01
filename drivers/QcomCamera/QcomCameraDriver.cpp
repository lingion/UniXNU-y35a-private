// SPDX-License-Identifier: BSD-2-Clause-Patent
//
// QcomCameraDriver.cpp -- thin read-only IOKit M0/M1 shell around the four
// Y35A camera cores. Zero MMIO writes, zero I2C writes, zero power/clock
// control, zero dynamic allocation on the VFE state-machine paths, zero
// libc calls.
//
// Gate: boot-arg y35a_cam_ro must be present and equal to 1. With the gate
// closed start() returns false before any allocation, lock creation,
// super::start(), registration, property publication, or hardware probe.
//
// Every register address, offset, master base, sensor address, chip-ID
// register, ISP limit, and VFE/RDI layout limit is UNVERIFIED_ON_PD1502.

#include <IOKit/IOLib.h>
#include <IOKit/IOLocks.h>
#include <IOKit/IOService.h>
#include <libkern/c++/OSString.h>
#include <pexpert/pexpert.h>

#include "QcomCameraDriver.h"
#include "y35a_cam_ro_paddr_window_v1.h"
#include "y35a_cmdline_bitmap_v1.h"

extern "C" {
qcom_camera_driver::DriverStats native_qcom_camera_stats = {};
}

namespace qcom_camera_driver {

namespace {

const char kLogPrefix[] = "Y35A-CAM: ";
const char kBootArgName[] = "y35a_cam_ro";
const char kProvenanceTag[] = "UNVERIFIED_ON_PD1502";

const char kLogGateClosed[] =
    "start gate closed: boot-arg y35a_cam_ro absent or != 1, zero "
    "registration, allocation, or probe";
const char kLogStartFailed[] =
    "start failed: lock or property setup error, zero registration";
const char kLogStartOk[] =
    "start ok: read-only KimitkCameraRoDevice registered (zero MMIO/I2C write)";
const char kLogUnverifiedCamss[] =
    "UNVERIFIED_ON_PD1502: CAMSS 0x01b00000, CCI 0x01b0c000, masters +0x0/"
    "+0x400, and register offsets are generic MSM8916 layout only";
const char kLogUnverifiedSensors[] =
    "UNVERIFIED_ON_PD1502: dtb10.dts names s5k3m2xx@0x5a, s5k5e2@0x20 and "
    "cm9461@0x6c on CCI master 0 only; their chip-ID registers and the 8 "
    "datasheet candidates are unconfirmed on PD1502";
const char kLogWindowBindFailed[] =
    "camss/cci bind skipped: no proven power/clock/read contract or map failure";
const char kLogWindowBound[] =
    "camss/cci 0x1000 windows bound read-only via io map (offsets still "
    "UNVERIFIED_ON_PD1502)";
const char kLogUnverifiedIsp[] =
    "UNVERIFIED_ON_PD1502: ISP lanes, MCLK/PCLK bounds, 64B pitch align, "
    "and mode table entries all carry verified=0";
const char kLogUnverifiedVfe[] =
    "UNVERIFIED_ON_PD1502: VFE/RDI RAW10/NV12 layouts, 128B align, and "
    "2-slot ping-pong depth are unconfirmed; no VFE register is touched";

enum LogKind {
  kLogStart = 0,
  kLogProbe = 1,
  kLogVfe = 2,
  kLogKindCount = 3
};

struct LogBudget {
  uint32_t lines;
};

LogBudget g_budgets[kLogKindCount];
bool g_unverifiedLogged = false;

bool budgetAllow(LogKind kind) {
  if (g_budgets[kind].lines >= kLogLinesPerPhase) {
    native_qcom_camera_stats.logs_suppressed++;
    return false;
  }
  g_budgets[kind].lines++;
  native_qcom_camera_stats.logs_written++;
  return true;
}

void logOnce(const char *text) {
  if (g_unverifiedLogged) {
    native_qcom_camera_stats.logs_suppressed++;
    return;
  }
  native_qcom_camera_stats.logs_written++;
  IOLog("%s%s\n", kLogPrefix, text);
}

void zeroBytes(void *ptr, size_t n) {
  uint8_t *p = static_cast<uint8_t *>(ptr);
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

uint8_t resolveVfeFormat(const y35a_isp_mode_t *mode, uint8_t requested) {
  if (requested == Y35A_CAM_VFE_BUF_FMT_RAW10 ||
      requested == Y35A_CAM_VFE_BUF_FMT_NV12) {
    return requested;
  }
  if (mode != nullptr && mode->fmt == Y35A_ISP_FMT_RAW10) {
    return Y35A_CAM_VFE_BUF_FMT_RAW10;
  }
  return Y35A_CAM_VFE_BUF_FMT_NV12;
}

/* Both injected callbacks and the physical-window backend must deny before
 * their first load. The backend owns its own lease; never acquire it twice. */
int guardedCameraRead32(void *cookie, uint32_t pa, uint32_t *out) {
  ReadOnlyConfig *cfg = static_cast<ReadOnlyConfig *>(cookie);
  int rc;
  if (cfg->mmio_read32 == &y35a_cam_ro_window_read32) {
    rc = cfg->mmio_read32(cfg->mmio_ctx, pa, out);
  } else {
    rc = y35a_cam_ro_guard_read32(&cfg->power_clock_guard,
                                 cfg->mmio_read32, cfg->mmio_ctx, pa, out);
  }
  if (rc != 0 && budgetAllow(kLogProbe))
    IOLog("%sMMIO read skipped pa=0x%08x reason=%s rc=%d\n",
          kLogPrefix, pa, y35a_cam_ro_guard_reason(rc), rc);
  return rc;
}

int guardedCameraRead16(void *cookie, uint8_t master, uint8_t addr7,
                        uint8_t hi, uint8_t lo, uint16_t *out) {
  ReadOnlyConfig *cfg = static_cast<ReadOnlyConfig *>(cookie);
  if (cfg->cci_read16 == nullptr || out == nullptr) return Y35A_CAMSS_CCI_ERR_NULL;
  const int rc = y35a_cam_ro_guard_enter(&cfg->power_clock_guard, Y35A_CCI_BASE);
  if (rc != 0) {
    if (budgetAllow(kLogProbe))
      IOLog("%sCCI read skipped reason=%s rc=%d\n",
            kLogPrefix, y35a_cam_ro_guard_reason(rc), rc);
    return rc;
  }
  const int result = cfg->cci_read16(cfg->cci_ctx, master, addr7, hi, lo, out);
  cfg->power_clock_guard.release(cfg->power_clock_guard.cookie);
  return result;
}

}  // namespace

int gateOpenFromBootArg(BootArgParseFn parse_fn) {
  if (parse_fn == nullptr) {
    return 0;
  }
  uint32_t value = 0u;
  const int present =
      parse_fn(kBootArgName, &value, static_cast<int>(sizeof(value)));
  struct y35a_gate_state state;
  if (y35a_gate_parse(PE_boot_args(), Y35A_CMDLINE_FIELD_SIZE, &state) != 0) {
    return 0;
  }
  if (present != 0) {
    return (value == kBootArgEnableValue) ? 1 : 0;
  }
  return y35a_gate_enabled(&state, Y35A_GATE_CAM_RO) ? 1 : 0;
}

void clearReadOnlyConfig(ReadOnlyConfig *cfg) {
  if (cfg == nullptr) {
    return;
  }
  zeroBytes(cfg, sizeof(*cfg));
}

void resetLogBudgetsForTest() {
  for (uint32_t i = 0u; i < static_cast<uint32_t>(kLogKindCount); ++i) {
    g_budgets[i].lines = 0u;
  }
  g_unverifiedLogged = false;
}

Stage2MetaSummary stage2MetaSummary() {
  Stage2MetaSummary s{};
  uint32_t confirmed = 1u;
  uint32_t verified = 0u;
  for (size_t i = 0u; i < Y35A_CAM2_SENSOR_COUNT; ++i) {
    ++s.sensors;
    s.vregs += y35a_cam2_sensors[i].vreg_count;
    s.gpios += y35a_cam2_sensors[i].gpio_count;
    s.pwrseq += y35a_cam2_sensors[i].seq_count;
    s.pinctrl += y35a_cam2_sensors[i].pinctrl_count;
    verified |= y35a_cam2_sensors[i].verified;
  }
  s.regulators = static_cast<uint32_t>(Y35A_CAM2_REGULATOR_COUNT);
  s.gdscs = static_cast<uint32_t>(Y35A_CAM2_GDSC_COUNT);
  s.subnodes = static_cast<uint32_t>(Y35A_CAM2_SUBNODE_COUNT);
  s.pinctrl_groups = static_cast<uint32_t>(Y35A_CAM2_PINCTRL_GROUP_COUNT);
  s.cci_timings = static_cast<uint32_t>(Y35A_CAM2_CCI_TIMING_COUNT);
  for (size_t i = 0u; i < Y35A_CAM2_SUBNODE_COUNT; ++i) {
    if (y35a_cam2_subnodes[i].name == nullptr) {
      confirmed = 0u;
    }
  }
  s.dt_confirmed = confirmed;
  s.verified = verified ? 1u : 0u;
  return s;
}

int stage2MetaDisposition(const y35a_cam2_attest_t *attest) {
  if (attest == nullptr) {
    return Y35A_CAM2_ERR_NULL;
  }
  /* The gate only opens when the caller supplies all four attestations.
   * The shipped constants are 0, so a cleared attestation always refuses. */
  const int gate = y35a_cam2_id_read_gate(attest);
  if (gate != Y35A_CAM2_GATE_OK) {
    return gate;
  }
  return Y35A_CAM2_GATE_OK;
}

}  // namespace qcom_camera_driver

#pragma push_macro("super")
#undef super
#define super IOService
OSDefineMetaClassAndStructors(KimitkCameraRoDevice, IOService)

bool KimitkCameraRoDevice::init(OSDictionary *dictionary) {
  _lock = nullptr;
  qcom_camera_driver::clearReadOnlyConfig(&_cfg);
  qcom_camera_driver::zeroBytes(&_snap, sizeof(_snap));
  qcom_camera_driver::zeroBytes(_vfeSlots, sizeof(_vfeSlots));
  _snap.vfe_queue.active = Y35A_CAM_VFE_BUF_SLOT_NONE;
  y35a_cam_ro_window_clear(&_window);
  _started = false;
  return super::init(dictionary);
}

void KimitkCameraRoDevice::releaseResources() {
  if (_lock != nullptr) {
    IOLockFree(_lock);
    _lock = nullptr;
  }
  _started = false;
}

void KimitkCameraRoDevice::free() {
  releaseResources();
  super::free();
}

IOReturn KimitkCameraRoDevice::configureReadOnly(
    const qcom_camera_driver::ReadOnlyConfig *cfg) {
  if (_started) {
    return kIOReturnNotPermitted;
  }
  if (cfg == nullptr) {
    qcom_camera_driver::clearReadOnlyConfig(&_cfg);
    return kIOReturnSuccess;
  }
  qcom_camera_driver::copyBytes(&_cfg, cfg, sizeof(_cfg));
  return kIOReturnSuccess;
}

bool KimitkCameraRoDevice::failStart(IOService *provider) {
  using namespace qcom_camera_driver;
  native_qcom_camera_stats.start_failures++;
  releaseResources();
  super::stop(provider);
  if (budgetAllow(kLogStart)) {
    IOLog("%s%s\n", kLogPrefix, kLogStartFailed);
  }
  return false;
}

bool KimitkCameraRoDevice::start(IOService *provider) {
  using namespace qcom_camera_driver;

  native_qcom_camera_stats.start_calls++;

  /* Gate first: absent, parse failure, 0, or any value != 1 exits before
   * allocation, lock creation, super::start(), registration, or probes. */
  if (gateOpenFromBootArg(&PE_parse_boot_argn) == 0) {
    native_qcom_camera_stats.gate_closed++;
    if (budgetAllow(kLogStart)) {
      IOLog("%s%s\n", kLogPrefix, kLogGateClosed);
    }
    return false;
  }

  if (!super::start(provider)) {
    native_qcom_camera_stats.start_failures++;
    return false;
  }

  _lock = IOLockAlloc();
  if (_lock == nullptr) {
    return failStart(provider);
  }

  /* Read-only wiring: when no caller-supplied MMIO callback was configured
   * (configureReadOnly() before start()), bind the two 0x1000 PD1502_DT
   * windows (CAMSS 0x01b00000, CCI 0x01b0c000) through ml_io_map() and
   * expose only the bounded 32-bit load. Map failure leaves the callback
   * null, so the probes keep failing closed with e=-2201. */
  if (_cfg.mmio_read32 == nullptr) {
    const int bind_rc = y35a_cam_ro_window_bind_guarded(
        &_window, &_cfg.power_clock_guard);
    if (bind_rc == Y35A_CAM_RO_WINDOW_OK) {
      _cfg.mmio_read32 = &y35a_cam_ro_window_read32;
      _cfg.mmio_ctx = &_window;
      if (budgetAllow(kLogStart)) {
        IOLog("%s%s\n", kLogPrefix, kLogWindowBound);
      }
    } else if (budgetAllow(kLogStart)) {
      IOLog("%s%s reason=%s rc=%d\n", kLogPrefix, kLogWindowBindFailed,
            y35a_cam_ro_guard_reason(bind_rc), bind_rc);
    }
  }

  runReadOnlyPipeline();

  if (!publishProperties()) {
    return failStart(provider);
  }

  IOLockLock(_lock);
  _started = true;
  IOLockUnlock(_lock);

  registerService();
  native_qcom_camera_stats.registered++;

  if (budgetAllow(kLogStart)) {
    IOLog("%s%s\n", kLogPrefix, kLogStartOk);
  }
  logOnce(kLogUnverifiedCamss);
  logOnce(kLogUnverifiedSensors);
  logOnce(kLogUnverifiedIsp);
  logOnce(kLogUnverifiedVfe);
  g_unverifiedLogged = true;
  logPipelineSummaries();
  return true;
}

void KimitkCameraRoDevice::stop(IOService *provider) {
  native_qcom_camera_stats.stop_calls++;
  if (_lock != nullptr) {
    IOLockLock(_lock);
    _started = false;
    IOLockUnlock(_lock);
  } else {
    _started = false;
  }
  super::stop(provider);
}

void KimitkCameraRoDevice::runCamssAndCciProbes() {
  using namespace qcom_camera_driver;

  native_qcom_camera_stats.camss_probes_run++;
  if (y35a_camss_ro_probe(&guardedCameraRead32, &_cfg, &_snap.camss_raw) ==
          0 &&
      _snap.camss_raw.ok != 0) {
    native_qcom_camera_stats.camss_probe_ok++;
    _snap.camss_hw_plausible = static_cast<uint8_t>(
        y35a_camss_cci_hw_version_plausible(_snap.camss_raw.hw_version));
  } else {
    _snap.camss_hw_plausible = 0u;
  }

  native_qcom_camera_stats.cci_probes_run++;
  if (y35a_cci_ro_probe(&guardedCameraRead32, &_cfg, &_snap.cci_raw) == 0 &&
      _snap.cci_raw.ok != 0) {
    native_qcom_camera_stats.cci_probe_ok++;
    _snap.cci_hw_plausible = static_cast<uint8_t>(
        y35a_camss_cci_hw_version_plausible(_snap.cci_raw.hw_version));
  } else {
    _snap.cci_hw_plausible = 0u;
  }
}

void KimitkCameraRoDevice::runSensorScans() {
  using namespace qcom_camera_driver;

  /* Shipped table: the PD1502_DT candidates, every chip-ID field 0x0000
   * and verified=0. A host test may pass a synthetic override to exercise
   * the ID-match path; the driver never invents one. */
  const y35a_cam_candidate_t *cands = y35a_cam_candidates;
  size_t cand_count = Y35A_CAM_CANDIDATE_COUNT;
  if (_cfg.candidates != nullptr && _cfg.candidate_count > 0u) {
    cands = _cfg.candidates;
    cand_count = _cfg.candidate_count;
  }

  y35a_cam_ready_t ready;
  ready.cci_clk_ready = _cfg.cci_clk_ready;
  ready.sensor_power_ready = _cfg.sensor_power_ready;
  ready.camss_ready =
      (_snap.camss_hw_plausible != 0u && _snap.cci_hw_plausible != 0u) ? 1u
                                                                       : 0u;

  /* Master 0 (rear/front candidates filtered by table slot or 0xff all). */
  if (y35a_cam_scan_init(&_snap.scan_m0, cands, cand_count,
                         Y35A_CAM_MASTER_0, 0xffu, &ready) == 0) {
    native_qcom_camera_stats.scan_runs++;
    if (_snap.scan_m0.state == Y35A_CAM_ST_SKIPPED) {
      native_qcom_camera_stats.scan_skipped++;
      _snap.results_m0_count = 0;
    } else {
      _snap.results_m0_count = y35a_cam_scan_run(
          &_snap.scan_m0, &guardedCameraRead16, &_cfg, _snap.results_m0,
          kMaxScanResultsPerMaster);
      if (_snap.scan_m0.state == Y35A_CAM_ST_ERROR ||
          _snap.results_m0_count < 0) {
        native_qcom_camera_stats.scan_errors++;
      }
      native_qcom_camera_stats.scan_matches += _snap.scan_m0.matches;
    }
  } else {
    native_qcom_camera_stats.scan_errors++;
    _snap.results_m0_count = -1;
  }

  /* Master 1. */
  if (y35a_cam_scan_init(&_snap.scan_m1, cands, cand_count,
                         Y35A_CAM_MASTER_1, 0xffu, &ready) == 0) {
    native_qcom_camera_stats.scan_runs++;
    if (_snap.scan_m1.state == Y35A_CAM_ST_SKIPPED) {
      native_qcom_camera_stats.scan_skipped++;
      _snap.results_m1_count = 0;
    } else {
      _snap.results_m1_count = y35a_cam_scan_run(
          &_snap.scan_m1, &guardedCameraRead16, &_cfg, _snap.results_m1,
          kMaxScanResultsPerMaster);
      if (_snap.scan_m1.state == Y35A_CAM_ST_ERROR ||
          _snap.results_m1_count < 0) {
        native_qcom_camera_stats.scan_errors++;
      }
      native_qcom_camera_stats.scan_matches += _snap.scan_m1.matches;
    }
  } else {
    native_qcom_camera_stats.scan_errors++;
    _snap.results_m1_count = -1;
  }

  _snap.sensor_identified =
      (_snap.scan_m0.matches > 0u || _snap.scan_m1.matches > 0u) ? 1u : 0u;
}

void KimitkCameraRoDevice::runIspValidation() {
  using namespace qcom_camera_driver;

  const y35a_isp_mode_t *mode =
      (_cfg.mode != nullptr) ? _cfg.mode : y35a_isp_mode_at(0u);
  const y35a_isp_limits_t *lim =
      (_cfg.isp_limits != nullptr) ? _cfg.isp_limits : &y35a_isp_limits_default;

  y35a_isp_ready_t isp_ready;
  isp_ready.sensor_identified = _snap.sensor_identified;
  isp_ready.sensor_power_ready = _cfg.sensor_power_ready;
  isp_ready.cci_clock_ready = _cfg.cci_clk_ready;
  isp_ready.camss_identified = _snap.camss_hw_plausible;
  isp_ready.dt_verified = _cfg.dt_verified;

  native_qcom_camera_stats.isp_plans_run++;
  if (y35a_isp_plan(mode, lim, &isp_ready, &_snap.isp_plan) != 0 ||
      _snap.isp_plan.ok == 0u) {
    native_qcom_camera_stats.isp_gate_refused++;
  }

  /* Pure arithmetic geometry validation runs even when the start gate is
   * closed; it touches no hardware and authorizes no capture. */
  if (mode != nullptr &&
      y35a_isp_validate_mode(mode, lim, &_snap.isp_geom_report) == 0 &&
      y35a_isp_out_layout_compute(mode, lim->pitch_align,
                                  &_snap.isp_layout_report) == 0 &&
      y35a_isp_out_layout_validate(mode, lim->pitch_align,
                                   &_snap.isp_layout_report) == Y35A_ISP_OK) {
    _snap.isp_geom_ok = 1u;
    native_qcom_camera_stats.isp_geom_ok++;
  } else {
    _snap.isp_geom_ok = 0u;
  }
}

bool KimitkCameraRoDevice::initVfePingPong() {
  using namespace qcom_camera_driver;

  const y35a_isp_mode_t *mode =
      (_cfg.mode != nullptr) ? _cfg.mode : y35a_isp_mode_at(0u);
  const y35a_cam_vfe_buf_limits_t *vlim = (_cfg.vfe_limits != nullptr)
                                              ? _cfg.vfe_limits
                                              : &y35a_cam_vfe_buf_limits_default;
  if (mode == nullptr) {
    _snap.vfe_ready = 0u;
    return false;
  }
  const uint8_t vfmt = resolveVfeFormat(mode, _cfg.vfe_fmt);
  if (y35a_cam_vfe_buf_geom_compute(mode->width, mode->height, vfmt, vlim,
                                    &_snap.vfe_geom) != 0 ||
      _snap.vfe_geom.ok == 0u) {
    _snap.vfe_ready = 0u;
    return false;
  }
  native_qcom_camera_stats.vfe_geom_ok++;

  if (y35a_cam_vfe_buf_queue_init_geom(
          &_snap.vfe_queue, _vfeSlots, static_cast<uint8_t>(kPingPongSlots),
          &_snap.vfe_geom) != Y35A_CAM_VFE_BUF_OK) {
    _snap.vfe_ready = 0u;
    return false;
  }
  _snap.vfe_ready = 1u;
  native_qcom_camera_stats.vfe_init_ok++;
  return true;
}

void KimitkCameraRoDevice::runReadOnlyPipeline() {
  qcom_camera_driver::zeroBytes(&_snap, sizeof(_snap));
  qcom_camera_driver::zeroBytes(_vfeSlots, sizeof(_vfeSlots));
  _snap.vfe_queue.active = Y35A_CAM_VFE_BUF_SLOT_NONE;

  runCamssAndCciProbes();
  runSensorScans();
  runIspValidation();
  (void)initVfePingPong();
}

void KimitkCameraRoDevice::logPipelineSummaries() {
  using namespace qcom_camera_driver;
  char line[Y35A_CAM_LINE_CAP];

  if (budgetAllow(kLogProbe)) {
    y35a_camss_cci_format(line, sizeof(line), "camss", &_snap.camss_raw);
    IOLog("%s%s\n", kLogPrefix, line);
  }
  if (budgetAllow(kLogProbe)) {
    y35a_camss_cci_format(line, sizeof(line), "cci", &_snap.cci_raw);
    IOLog("%s%s\n", kLogPrefix, line);
  }
  if (budgetAllow(kLogProbe)) {
    y35a_isp_format(line, sizeof(line), &_snap.isp_plan);
    IOLog("%s%s\n", kLogPrefix, line);
  }
  if (budgetAllow(kLogProbe)) {
    y35a_cam_vfe_buf_format(line, sizeof(line), &_snap.vfe_queue);
    IOLog("%s%s\n", kLogPrefix, line);
  }
}

bool KimitkCameraRoDevice::publishProperties() {
  using namespace qcom_camera_driver;

  if (!setProperty("y35a-cam-ro-mode", true)) {
    return false;
  }
  OSString *prov = OSString::withCString(kProvenanceTag);
  if (prov == nullptr) {
    return false;
  }
  const bool provOk = setProperty("y35a-cam-provenance", prov);
  prov->release();
  if (!provOk) {
    return false;
  }
  if (!setProperty("y35a-cam-camss-ok", _snap.camss_raw.ok != 0)) {
    return false;
  }
  if (!setProperty("y35a-cam-cci-ok", _snap.cci_raw.ok != 0)) {
    return false;
  }
  if (!setProperty("y35a-cam-ro-window-mapped", _window.mapped != 0u)) {
    return false;
  }
  if (!setProperty("y35a-cam-ro-window-reads",
                   static_cast<unsigned long long>(_window.reads), 32u)) {
    return false;
  }
  if (!setProperty("y35a-cam-ro-window-rejects",
                   static_cast<unsigned long long>(_window.rejects), 32u)) {
    return false;
  }
  if (!setProperty("y35a-cam-camss-hw-ver",
                   static_cast<unsigned long long>(_snap.camss_raw.hw_version),
                   32u)) {
    return false;
  }
  if (!setProperty("y35a-cam-cci-hw-ver",
                   static_cast<unsigned long long>(_snap.cci_raw.hw_version),
                   32u)) {
    return false;
  }
  if (!setProperty(
          "y35a-cam-cci-m0-addr",
          static_cast<unsigned long long>(y35a_cci_i2c_master_addr(0u)), 32u)) {
    return false;
  }
  if (!setProperty(
          "y35a-cam-cci-m1-addr",
          static_cast<unsigned long long>(y35a_cci_i2c_master_addr(1u)), 32u)) {
    return false;
  }
  if (!setProperty("y35a-cam-scan-m0-state",
                   static_cast<unsigned long long>(_snap.scan_m0.state), 8u)) {
    return false;
  }
  if (!setProperty("y35a-cam-scan-m1-state",
                   static_cast<unsigned long long>(_snap.scan_m1.state), 8u)) {
    return false;
  }
  const unsigned long long totalMatches =
      static_cast<unsigned long long>(_snap.scan_m0.matches) +
      static_cast<unsigned long long>(_snap.scan_m1.matches);
  if (!setProperty("y35a-cam-sensor-matches", totalMatches, 32u)) {
    return false;
  }
  if (!setProperty("y35a-cam-isp-gate",
                   static_cast<unsigned long long>(_snap.isp_plan.gate), 8u)) {
    return false;
  }
  if (!setProperty(
          "y35a-cam-isp-error",
          static_cast<unsigned long long>(static_cast<uint32_t>(_snap.isp_plan.error)),
          32u)) {
    return false;
  }
  if (!setProperty("y35a-cam-isp-ok", _snap.isp_plan.ok != 0u)) {
    return false;
  }
  if (!setProperty("y35a-cam-isp-geom-ok", _snap.isp_geom_ok != 0u)) {
    return false;
  }
  if (!setProperty("y35a-cam-vfe-capacity",
                   static_cast<unsigned long long>(_snap.vfe_queue.capacity),
                   8u)) {
    return false;
  }
  if (!setProperty("y35a-cam-vfe-frame-bytes",
                   static_cast<unsigned long long>(_snap.vfe_queue.frame_bytes),
                   64u)) {
    return false;
  }
  if (!setProperty("y35a-cam-vfe-align",
                   static_cast<unsigned long long>(_snap.vfe_queue.align),
                   32u)) {
    return false;
  }
  if (!setProperty("y35a-cam-vfe-registered",
                   static_cast<unsigned long long>(_snap.vfe_queue.registered),
                   8u)) {
    return false;
  }
  const Stage2MetaSummary st = stage2MetaSummary();
  if (!setProperty("y35a-cam-stage2-sensor-count",
                   static_cast<unsigned long long>(st.sensors), 8u)) {
    return false;
  }
  if (!setProperty("y35a-cam-stage2-vreg-count",
                   static_cast<unsigned long long>(st.vregs), 8u)) {
    return false;
  }
  if (!setProperty("y35a-cam-stage2-gpio-count",
                   static_cast<unsigned long long>(st.gpios), 8u)) {
    return false;
  }
  if (!setProperty("y35a-cam-stage2-pwrseq-count",
                   static_cast<unsigned long long>(st.pwrseq), 8u)) {
    return false;
  }
  if (!setProperty("y35a-cam-stage2-pinctrl-count",
                   static_cast<unsigned long long>(st.pinctrl), 8u)) {
    return false;
  }
  if (!setProperty("y35a-cam-stage2-regulator-count",
                   static_cast<unsigned long long>(st.regulators), 8u)) {
    return false;
  }
  if (!setProperty("y35a-cam-stage2-gdsc-count",
                   static_cast<unsigned long long>(st.gdscs), 8u)) {
    return false;
  }
  if (!setProperty("y35a-cam-stage2-subnode-count",
                   static_cast<unsigned long long>(st.subnodes), 8u)) {
    return false;
  }
  if (!setProperty("y35a-cam-stage2-pinctrl-group-count",
                   static_cast<unsigned long long>(st.pinctrl_groups), 8u)) {
    return false;
  }
  if (!setProperty("y35a-cam-stage2-cci-timing-count",
                   static_cast<unsigned long long>(st.cci_timings), 8u)) {
    return false;
  }
  if (!setProperty("y35a-cam-stage2-verified", st.verified != 0u)) {
    return false;
  }
  y35a_cam2_attest_t attest;
  y35a_cam2_attest_clear(&attest);
  const int disp = stage2MetaDisposition(&attest);
  if (!setProperty("y35a-cam-stage2-gate-open",
                   disp == Y35A_CAM2_GATE_OK ? true : false)) {
    return false;
  }
  if (!setProperty("y35a-cam-stage2-gate-rc",
                   static_cast<unsigned long long>(
                       static_cast<uint32_t>(disp)),
                   32u)) {
    return false;
  }
  return setProperty("y35a-cam-stage2-provenance", kProvenanceTag);
}

IOReturn KimitkCameraRoDevice::copySnapshot(
    qcom_camera_driver::PipelineSnapshot *out) const {
  if (out == nullptr) {
    return kIOReturnBadArgument;
  }
  if (_lock == nullptr) {
    return kIOReturnNotReady;
  }
  IOLockLock(_lock);
  qcom_camera_driver::copyBytes(out, &_snap, sizeof(_snap));
  IOLockUnlock(_lock);
  return kIOReturnSuccess;
}

IOReturn KimitkCameraRoDevice::mapVfeResult(int rc) const {
  switch (rc) {
    case Y35A_CAM_VFE_BUF_OK:
      return kIOReturnSuccess;
    case Y35A_CAM_VFE_BUF_ERR_NULL:
    case Y35A_CAM_VFE_BUF_ERR_ARG:
    case Y35A_CAM_VFE_BUF_ERR_DIM:
    case Y35A_CAM_VFE_BUF_ERR_FMT:
    case Y35A_CAM_VFE_BUF_ERR_ALIGN:
    case Y35A_CAM_VFE_BUF_ERR_SIZE:
    case Y35A_CAM_VFE_BUF_ERR_ADDR:
    case Y35A_CAM_VFE_BUF_ERR_OVERLAP:
    case Y35A_CAM_VFE_BUF_ERR_OVERFLOW:
    case Y35A_CAM_VFE_BUF_ERR_LIMITS:
      return kIOReturnBadArgument;
    case Y35A_CAM_VFE_BUF_ERR_NO_BUF:
      return kIOReturnNoMemory;
    case Y35A_CAM_VFE_BUF_ERR_STATE:
    case Y35A_CAM_VFE_BUF_ERR_IRQ_ORDER:
    case Y35A_CAM_VFE_BUF_ERR_TS:
    case Y35A_CAM_VFE_BUF_ERR_SEQ:
      return kIOReturnNotReady;
    default:
      return kIOReturnError;
  }
}

IOReturn KimitkCameraRoDevice::registerVfeSlot(uint8_t idx, uint64_t addr,
                                               uint64_t size, int *core_rc) {
  if (_lock == nullptr) {
    return kIOReturnNotReady;
  }
  IOLockLock(_lock);
  if (!_started || _snap.vfe_ready == 0u) {
    IOLockUnlock(_lock);
    return kIOReturnNotReady;
  }
  const int rc = y35a_cam_vfe_buf_register(&_snap.vfe_queue, idx, addr, size);
  IOLockUnlock(_lock);
  if (core_rc != nullptr) {
    *core_rc = rc;
  }
  return mapVfeResult(rc);
}

IOReturn KimitkCameraRoDevice::unregisterVfeSlot(uint8_t idx, int *core_rc) {
  if (_lock == nullptr) {
    return kIOReturnNotReady;
  }
  IOLockLock(_lock);
  if (!_started || _snap.vfe_ready == 0u) {
    IOLockUnlock(_lock);
    return kIOReturnNotReady;
  }
  const int rc = y35a_cam_vfe_buf_unregister(&_snap.vfe_queue, idx);
  IOLockUnlock(_lock);
  if (core_rc != nullptr) {
    *core_rc = rc;
  }
  return mapVfeResult(rc);
}

IOReturn KimitkCameraRoDevice::submitVfeSlot(uint8_t idx, int *core_rc) {
  using namespace qcom_camera_driver;
  if (_lock == nullptr) {
    return kIOReturnNotReady;
  }
  IOLockLock(_lock);
  if (!_started || _snap.vfe_ready == 0u) {
    IOLockUnlock(_lock);
    return kIOReturnNotReady;
  }
  /* Refuse-to-start gate: never submit a buffer for hardware capture
   * unless sensor identity, readiness, dt_verified, and mode->verified
   * all passed y35a_isp_plan(). */
  if (_snap.isp_plan.ok == 0u) {
    IOLockUnlock(_lock);
    native_qcom_camera_stats.vfe_submits_refused++;
    if (core_rc != nullptr) {
      *core_rc = Y35A_ISP_ERR_GATE;
    }
    if (budgetAllow(kLogVfe)) {
      IOLog("%sVFE submit refused: ISP gate=%u err=%d\n", kLogPrefix,
            static_cast<unsigned>(_snap.isp_plan.gate), _snap.isp_plan.error);
    }
    return kIOReturnNotPermitted;
  }
  const int rc = y35a_cam_vfe_buf_submit(&_snap.vfe_queue, idx);
  IOLockUnlock(_lock);
  if (core_rc != nullptr) {
    *core_rc = rc;
  }
  return mapVfeResult(rc);
}

IOReturn KimitkCameraRoDevice::handleVfeIrq(uint8_t irq_kind, uint64_t ts_ns,
                                            y35a_cam_vfe_buf_event_t *ev,
                                            int *core_rc) {
  using namespace qcom_camera_driver;
  if (_lock == nullptr) {
    return kIOReturnNotReady;
  }
  IOLockLock(_lock);
  if (!_started || _snap.vfe_ready == 0u) {
    IOLockUnlock(_lock);
    return kIOReturnNotReady;
  }
  const int rc = y35a_cam_vfe_buf_irq(&_snap.vfe_queue, irq_kind, ts_ns, ev);
  IOLockUnlock(_lock);
  if (rc == Y35A_CAM_VFE_BUF_OK) {
    native_qcom_camera_stats.vfe_irqs_handled++;
  } else {
    native_qcom_camera_stats.vfe_irqs_rejected++;
  }
  if (core_rc != nullptr) {
    *core_rc = rc;
  }
  return mapVfeResult(rc);
}

IOReturn KimitkCameraRoDevice::returnVfeSlot(uint8_t idx, int *core_rc) {
  if (_lock == nullptr) {
    return kIOReturnNotReady;
  }
  IOLockLock(_lock);
  if (!_started || _snap.vfe_ready == 0u) {
    IOLockUnlock(_lock);
    return kIOReturnNotReady;
  }
  const int rc = y35a_cam_vfe_buf_return(&_snap.vfe_queue, idx);
  IOLockUnlock(_lock);
  if (core_rc != nullptr) {
    *core_rc = rc;
  }
  return mapVfeResult(rc);
}

IOReturn KimitkCameraRoDevice::cancelVfeSlot(uint8_t idx, int *core_rc) {
  if (_lock == nullptr) {
    return kIOReturnNotReady;
  }
  IOLockLock(_lock);
  if (!_started || _snap.vfe_ready == 0u) {
    IOLockUnlock(_lock);
    return kIOReturnNotReady;
  }
  const int rc = y35a_cam_vfe_buf_cancel(&_snap.vfe_queue, idx);
  IOLockUnlock(_lock);
  if (core_rc != nullptr) {
    *core_rc = rc;
  }
  return mapVfeResult(rc);
}

IOReturn KimitkCameraRoDevice::recoverVfeSlot(uint8_t idx, int *core_rc) {
  if (_lock == nullptr) {
    return kIOReturnNotReady;
  }
  IOLockLock(_lock);
  if (!_started || _snap.vfe_ready == 0u) {
    IOLockUnlock(_lock);
    return kIOReturnNotReady;
  }
  const int rc = y35a_cam_vfe_buf_recover(&_snap.vfe_queue, idx);
  IOLockUnlock(_lock);
  if (core_rc != nullptr) {
    *core_rc = rc;
  }
  return mapVfeResult(rc);
}

IOReturn KimitkCameraRoDevice::resetVfeQueue(int *core_rc) {
  if (_lock == nullptr) {
    return kIOReturnNotReady;
  }
  IOLockLock(_lock);
  if (!_started || _snap.vfe_ready == 0u) {
    IOLockUnlock(_lock);
    return kIOReturnNotReady;
  }
  const int rc = y35a_cam_vfe_buf_reset(&_snap.vfe_queue);
  IOLockUnlock(_lock);
  if (core_rc != nullptr) {
    *core_rc = rc;
  }
  return mapVfeResult(rc);
}

#undef super
#pragma pop_macro("super")
