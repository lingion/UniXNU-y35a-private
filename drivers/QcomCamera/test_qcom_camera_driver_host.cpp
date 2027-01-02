// SPDX-License-Identifier: BSD-2-Clause-Patent
//
// Host C++17 unit test for QcomCameraDriver (M0/M1 read-only shell).
// Runs against v138-camera-and-untethered-pack/camera-shell/mock_iokit/.

#include <cstdint>
#include <cstdio>
#include <cstring>
#include <fstream>
#include <iterator>
#include <string>

#include <libkern/c++/OSBoolean.h>
#include <libkern/c++/OSNumber.h>
#include <libkern/c++/OSString.h>

#include "QcomCameraDriver.h"
#include "mock_iokit_host.h"
#include <pexpert/pexpert.h>

/* CAM-C3: single CCI master (M0 only). y35a_cci0_ro_probe_v144.h is not
 * present on this baseline, so lock the v1 master count directly. */
static_assert(Y35A_CCI_I2C_MASTER_COUNT == 1u, "one CCI master");

namespace {

int g_checks = 0;
int g_failures = 0;

void check(bool cond, const char *label) {
  ++g_checks;
  if (!cond) {
    ++g_failures;
    std::fprintf(stderr, "FAIL: %s\n", label);
  }
}

void resetAll() {
  native_qcom_camera_stats = {};
  qcom_camera_driver::resetLogBudgetsForTest();
  mock_reset_lifecycle_counters();
  mock_reset_alloc_counters();
  mock_reset_lock_counters();
  mock_reset_buf_counters();
  mock_reset_boot_arg();
  mock_reset_io_map();
  mock_log_clear();
}

/* Host buffers are the only resource this synthetic supplier authorizes.
 * Production leaves the provider absent and therefore cannot map or load. */
int fakePowerClockAcquire(void *, uint32_t pa,
                          y35a_cam_ro_power_clock_proof_t *proof) {
  std::memset(proof, 0, sizeof(*proof));
  proof->base = pa & ~0xfffu;
  proof->length = 0x1000u;
  proof->epoch = proof->current_epoch = 1u;
  proof->lease_held = proof->resource_verified = 1u;
  proof->power_verified = proof->power_on = 1u;
  proof->cbcr_verified = proof->clocks_on = 1u;
  proof->rcg_verified = proof->rcg_ready = 1u;
  proof->read_semantics_verified = 1u;
  return 0;
}

void fakePowerClockRelease(void *) {}

y35a_cam_ro_guard_ops_t fakePowerClockGuard() {
  y35a_cam_ro_guard_ops_t guard = {nullptr, fakePowerClockAcquire,
                                  fakePowerClockRelease};
  return guard;
}

struct FakeMmioCtx {
  uint32_t camss_hw = 0x00010001u;
  uint32_t camss_irq = 0x00000000u;
  uint32_t cci_hw = 0x00010002u;
  uint32_t cci_irq = 0x00000004u;
  uint32_t reads = 0u;
  uint32_t addrs[8] = {};
  int fail_at = -1;
  int fail_rc = -5;
};

int fakeMmioRead32(void *ctx, uint32_t phys_addr, uint32_t *out_word) {
  FakeMmioCtx *c = static_cast<FakeMmioCtx *>(ctx);
  if (c == nullptr || out_word == nullptr) {
    return -1;
  }
  if (c->fail_at == static_cast<int>(c->reads)) {
    return c->fail_rc;
  }
  if (c->reads < 8u) {
    c->addrs[c->reads] = phys_addr;
  }
  ++c->reads;
  if (phys_addr == Y35A_CAMSS_BASE + Y35A_CAMSS_HW_VERSION_OFF) {
    *out_word = c->camss_hw;
    return 0;
  }
  if (phys_addr == Y35A_CAMSS_BASE + Y35A_CAMSS_IRQ_STATUS_OFF) {
    *out_word = c->camss_irq;
    return 0;
  }
  if (phys_addr == Y35A_CCI_BASE + Y35A_CCI_HW_VERSION_OFF) {
    *out_word = c->cci_hw;
    return 0;
  }
  if (phys_addr == Y35A_CCI_BASE + Y35A_CCI_IRQ_STATUS0_OFF) {
    *out_word = c->cci_irq;
    return 0;
  }
  return -9;
}

struct FakeCciCtx {
  uint32_t reads = 0u;
  int fail_at = -1;
  int fail_rc = -11;
  bool respond_s5k3m2xx_m0 = false;
  bool respond_s5k5e2_m0 = false;
};

int fakeCciRead16(void *ctx, uint8_t master, uint8_t addr7, uint8_t reg_hi,
                  uint8_t reg_lo, uint16_t *out_id) {
  FakeCciCtx *c = static_cast<FakeCciCtx *>(ctx);
  if (c == nullptr || out_id == nullptr) {
    return -1;
  }
  if (c->fail_at == static_cast<int>(c->reads)) {
    return c->fail_rc;
  }
  ++c->reads;
  /* PD1502_DT addresses: samsung_s5k3m2xx 0x5a, truly_s5k5e2 0x20, both on
   * CCI master 0. The chip-ID register is not pinned (0x0000), so a read
   * returns the raw word and never an ID match. */
  if (c->respond_s5k3m2xx_m0 && master == 0u && addr7 == 0x5au &&
      reg_hi == 0x00u && reg_lo == 0x00u) {
    *out_id = 0x3c2bu;
    return 0;
  }
  if (c->respond_s5k5e2_m0 && master == 0u && addr7 == 0x20u &&
      reg_hi == 0x00u && reg_lo == 0x00u) {
    *out_id = 0x5e20u;
    return 0;
  }
  *out_id = 0x0000u;
  return 0;
}

void testGateClosed() {
  resetAll();
  const uint32_t liveBase = mock_new_live();
  KimitkCameraRoDevice *dev = new KimitkCameraRoDevice;
  check(dev->init(nullptr), "gate_closed: init");
  FakeMmioCtx mmio;
  FakeCciCtx cci;
  qcom_camera_driver::ReadOnlyConfig cfg;
  qcom_camera_driver::clearReadOnlyConfig(&cfg);
  cfg.power_clock_guard = fakePowerClockGuard();
  cfg.mmio_read32 = &fakeMmioRead32;
  cfg.mmio_ctx = &mmio;
  cfg.cci_read16 = &fakeCciRead16;
  cfg.cci_ctx = &cci;
  cfg.cci_clk_ready = 1u;
  cfg.sensor_power_ready = 1u;
  check(dev->configureReadOnly(&cfg) == kIOReturnSuccess,
        "gate_closed: configure");

  /* Absent, 0, 2, 0xffffffff must all stay closed. */
  const unsigned long long badVals[] = {0ull, 2ull, 0xffffffffull};
  for (int i = 0; i < 12; ++i) {
    if (i == 0) {
      mock_set_boot_arg("y35a_cam_ro", 0ull, 0);
    } else {
      mock_set_boot_arg("y35a_cam_ro", badVals[(i - 1) % 3], 1);
    }
    check(!dev->start(nullptr), "gate_closed: start returns false");
  }

  check(native_qcom_camera_stats.start_calls == 12u, "gate_closed: 12 calls");
  check(native_qcom_camera_stats.gate_closed == 12u, "gate_closed: 12 closed");
  check(native_qcom_camera_stats.registered == 0u, "gate_closed: 0 reg");
  check(native_qcom_camera_stats.logs_written ==
            qcom_camera_driver::kLogLinesPerPhase,
        "gate_closed: log budget capped at 8");
  check(native_qcom_camera_stats.logs_suppressed == 4u,
        "gate_closed: 4 logs suppressed");
  check(mock_super_start_calls() == 0u, "gate_closed: 0 super::start");
  check(mock_register_calls() == 0u, "gate_closed: 0 registerService");
  check(mock_iomalloc_total() == 0u, "gate_closed: 0 IOMalloc");
  check(mock_iolock_total() == 0u, "gate_closed: 0 IOLockAlloc");
  check(mock_io_map_calls() == 0u, "gate_closed: 0 ml_io_map calls");
  check(mmio.reads == 0u, "gate_closed: 0 MMIO reads");
  check(cci.reads == 0u, "gate_closed: 0 CCI reads");
  check(dev->getProperty("y35a-cam-ro-mode") == nullptr,
        "gate_closed: no property published");

  dev->release();
  check(mock_new_live() == liveBase, "gate_closed: zero object leak");
}

void testGateOpenDefaults() {
  resetAll();
  const uint32_t liveBase = mock_new_live();
  mock_set_boot_arg("y35a_cam_ro", 1ull, 1);

  KimitkCameraRoDevice *dev = new KimitkCameraRoDevice;
  check(dev->init(nullptr), "defaults: init");
  check(dev->start(nullptr), "defaults: start ok with y35a_cam_ro=1");
  check(dev->isStarted(), "defaults: started true");
  check(mock_register_calls() == 1u, "defaults: registered once");
  check(std::strcmp(mock_last_registered_class(), "KimitkCameraRoDevice") == 0,
        "defaults: registered class name");
  check(mock_iomalloc_total() == 0u, "defaults: zero IOMalloc");
  check(mock_buf_total() == 0u, "defaults: zero buffer alloc");
  check(mock_iolock_live() == 1u, "defaults: 1 lock live");

  qcom_camera_driver::PipelineSnapshot snap;
  check(dev->copySnapshot(&snap) == kIOReturnSuccess, "defaults: snapshot");
  check(snap.camss_raw.ok == 0 && snap.camss_raw.error == Y35A_CAMSS_CCI_ERR_NULL,
        "defaults: camss ERR_NULL without callback");
  check(snap.cci_raw.ok == 0 && snap.cci_raw.error == Y35A_CAMSS_CCI_ERR_NULL,
        "defaults: cci ERR_NULL without callback");
  check(snap.scan_m0.state == Y35A_CAM_ST_SKIPPED,
        "defaults: scan m0 SKIPPED");
  check(native_qcom_camera_stats.scan_runs == 1u &&
            native_qcom_camera_stats.scan_skipped == 1u,
        "defaults: exactly one CCI scan (M0), skipped");
  check(snap.isp_plan.ok == 0u && snap.isp_plan.error == Y35A_ISP_ERR_GATE &&
            snap.isp_plan.gate == Y35A_ISP_GATE_NO_SENSOR,
        "defaults: ISP refused NO_SENSOR");
  check(snap.isp_geom_ok == 1u, "defaults: ISP geometry validated");
  check(snap.isp_geom_report.pitch == 2432u,
        "defaults: 1080p RAW10 pitch 2432");
  check(snap.isp_geom_report.frame_bytes == 2626560u,
        "defaults: 1080p RAW10 frame bytes 2626560");
  check(snap.vfe_ready == 1u && snap.vfe_queue.capacity == 2u &&
            snap.vfe_queue.registered == 0u && snap.vfe_queue.align == 128u,
        "defaults: VFE 2-slot ping-pong initialized empty");

  /* configureReadOnly refused after start(). */
  check(dev->configureReadOnly(nullptr) == kIOReturnNotPermitted,
        "defaults: configure refused after start");

  /* Submit refused when ISP gate is closed. */
  int coreRc = 0;
  check(dev->submitVfeSlot(0u, &coreRc) == kIOReturnNotPermitted &&
            coreRc == Y35A_ISP_ERR_GATE,
        "defaults: VFE submit refused by closed ISP gate");
  check(native_qcom_camera_stats.vfe_submits_refused == 1u,
        "defaults: refused submit counted");

  /* Properties include provenance marker. */
  OSString *prov = OSDynamicCast(OSString, dev->getProperty("y35a-cam-provenance"));
  check(prov != nullptr && prov->isEqualTo("UNVERIFIED_ON_PD1502"),
        "defaults: provenance property UNVERIFIED_ON_PD1502");
  OSBoolean *ro = OSDynamicCast(OSBoolean, dev->getProperty("y35a-cam-ro-mode"));
  check(ro != nullptr && ro->isTrue(), "defaults: ro-mode property true");
  OSNumber *m0 = OSDynamicCast(OSNumber, dev->getProperty("y35a-cam-cci-m0-addr"));
  check(m0 != nullptr && m0->unsignedLongLongValue() == 0x01b0c000ull &&
            y35a_cci_i2c_master_addr(1u) == 0u &&
            dev->getProperty("y35a-cam-cci-m1-addr") == nullptr,
        "defaults: only the CCI M0 address is published");
  check(mock_log_contains("UNVERIFIED_ON_PD1502") >= 4u,
        "defaults: UNVERIFIED_ON_PD1502 logged");
  /* A request bit without prior power/clock proof must not even map the
   * first window. No production proof supplier is installed by default. */
  check(mock_io_map_calls() == 0u,
        "defaults: no window bind without prior power/clock proof");
  check(mock_log_contains("no-trusted-power-clock-provider") > 0,
        "defaults: missing proof explains the skipped mapping");
  OSBoolean *wm = OSDynamicCast(OSBoolean, dev->getProperty("y35a-cam-ro-window-mapped"));
  check(wm != nullptr && !wm->isTrue(),
        "defaults: window-mapped property false when bind fails");

  dev->stop(nullptr);
  check(!dev->isStarted(), "defaults: stopped");
  check(dev->registerVfeSlot(0u, 0x10000000ull, 0x400000ull) ==
            kIOReturnNotReady,
        "defaults: VFE op refused after stop");
  dev->release();
  check(mock_iolock_live() == 0u, "defaults: lock freed");
  check(mock_iomalloc_live() == 0u, "defaults: zero iomalloc leak");
  check(mock_new_live() == liveBase, "defaults: zero object leak");
}

/* End-to-end wiring: gate open, no caller-supplied MMIO callback, the two
 * 0x1000 windows served by the ml_io_map stand-in. The probes read the
 * four UNVERIFIED offsets, but scan stays SKIPPED (cci_clk_ready=0,
 * sensor_power_ready=0) and the ISP gate stays closed. */
void testRoWindowWiringEndToEnd() {
  resetAll();
  const uint32_t liveBase = mock_new_live();
  mock_set_boot_arg("y35a_cam_ro", 1ull, 1);

  uint8_t camssBuf[0x1000];
  uint8_t cciBuf[0x1000];
  std::memset(camssBuf, 0, sizeof(camssBuf));
  std::memset(cciBuf, 0, sizeof(cciBuf));
  const uint32_t camssHw = 0x00010001u;
  const uint32_t camssIrq = 0x00000020u;
  const uint32_t cciHw = 0x00010002u;
  const uint32_t cciIrq = 0x00000008u;
  for (int i = 0; i < 4; ++i) {
    camssBuf[0x00 + i] = static_cast<uint8_t>((camssHw >> (8 * i)) & 0xffu);
    camssBuf[0x30 + i] = static_cast<uint8_t>((camssIrq >> (8 * i)) & 0xffu);
    cciBuf[0x00 + i] = static_cast<uint8_t>((cciHw >> (8 * i)) & 0xffu);
    cciBuf[0x40 + i] = static_cast<uint8_t>((cciIrq >> (8 * i)) & 0xffu);
  }
  mock_set_io_map(camssBuf, cciBuf, -1);

  uint8_t camssBefore[0x1000];
  uint8_t cciBefore[0x1000];
  std::memcpy(camssBefore, camssBuf, sizeof(camssBefore));
  std::memcpy(cciBefore, cciBuf, sizeof(cciBefore));

  KimitkCameraRoDevice *dev = new KimitkCameraRoDevice;
  check(dev->init(nullptr), "wire: init");
  qcom_camera_driver::ReadOnlyConfig cfg;
  qcom_camera_driver::clearReadOnlyConfig(&cfg);
  cfg.power_clock_guard = fakePowerClockGuard();
  check(dev->configureReadOnly(&cfg) == kIOReturnSuccess, "wire: trusted host proof");
  /* With explicit host proof, the default mapper may bind host buffers. */
  check(dev->start(nullptr), "wire: start");
  check(mock_io_map_calls() == 2u, "wire: two ml_io_map calls");
  check(mock_iomalloc_total() == 0u, "wire: zero IOMalloc");
  check(mock_buf_total() == 0u, "wire: zero buffer alloc");

  qcom_camera_driver::PipelineSnapshot snap;
  check(dev->copySnapshot(&snap) == kIOReturnSuccess, "wire: snapshot");
  check(snap.camss_raw.ok == 1 && snap.camss_raw.hw_version == camssHw &&
            snap.camss_raw.irq_status == camssIrq,
        "wire: CAMSS HW_VERSION and IRQ_STATUS read");
  check(snap.cci_raw.ok == 1 && snap.cci_raw.hw_version == cciHw &&
            snap.cci_raw.irq_status == cciIrq,
        "wire: CCI HW_VERSION and IRQ_STATUS0 read");
  check(snap.camss_hw_plausible == 1u && snap.cci_hw_plausible == 1u,
        "wire: plausible HW versions");
  /* Scan gate still refuses: cci_clk_ready=0 and sensor_power_ready=0. */
  check(snap.scan_m0.state == Y35A_CAM_ST_SKIPPED &&
            native_qcom_camera_stats.scan_runs == 1u &&
            native_qcom_camera_stats.scan_skipped == 1u,
        "wire: scan stays SKIPPED with power/clock attestations 0");
  check(snap.sensor_identified == 0u, "wire: no sensor identified");
  check(snap.isp_plan.ok == 0u &&
            snap.isp_plan.gate == Y35A_ISP_GATE_NO_SENSOR,
        "wire: ISP gate still refuses NO_SENSOR");
  check(dev->submitVfeSlot(0u) == kIOReturnNotPermitted,
        "wire: VFE submit still refused");
  OSNumber *reads = OSDynamicCast(OSNumber, dev->getProperty("y35a-cam-ro-window-reads"));
  OSNumber *rejects = OSDynamicCast(OSNumber, dev->getProperty("y35a-cam-ro-window-rejects"));
  OSBoolean *mapped = OSDynamicCast(OSBoolean, dev->getProperty("y35a-cam-ro-window-mapped"));
  check(reads != nullptr && reads->unsignedLongLongValue() == 4u &&
            rejects != nullptr && rejects->unsignedLongLongValue() == 0u &&
            mapped != nullptr && mapped->isTrue(),
        "wire: window properties 4 reads, 0 rejects, mapped");
  /* The driver performed loads only: both mapped buffers are byte-identical
   * before and after start(). */
  check(std::memcmp(camssBefore, camssBuf, sizeof(camssBuf)) == 0 &&
            std::memcmp(cciBefore, cciBuf, sizeof(cciBuf)) == 0,
        "wire: window buffers untouched by writes");
  dev->stop(nullptr);
  dev->release();
  check(mock_iolock_live() == 0u, "wire: lock freed");
  check(mock_new_live() == liveBase, "wire: zero object leak");
}

void testReadOnlyPipelineWithMockCallbacks() {
  resetAll();
  const uint32_t liveBase = mock_new_live();
  mock_set_boot_arg("y35a_cam_ro", 1ull, 1);

  FakeMmioCtx mmio;
  FakeCciCtx cci;
  cci.respond_s5k3m2xx_m0 = true;
  cci.respond_s5k5e2_m0 = true;

  qcom_camera_driver::ReadOnlyConfig cfg;
  qcom_camera_driver::clearReadOnlyConfig(&cfg);
  cfg.power_clock_guard = fakePowerClockGuard();
  cfg.mmio_read32 = &fakeMmioRead32;
  cfg.mmio_ctx = &mmio;
  cfg.cci_read16 = &fakeCciRead16;
  cfg.cci_ctx = &cci;
  cfg.cci_clk_ready = 1u;
  cfg.sensor_power_ready = 1u;

  KimitkCameraRoDevice *dev = new KimitkCameraRoDevice;
  check(dev->init(nullptr), "pipeline: init");
  check(dev->configureReadOnly(&cfg) == kIOReturnSuccess, "pipeline: cfg");
  check(dev->start(nullptr), "pipeline: start");

  check(mmio.reads == 4u, "pipeline: exactly 4 RO MMIO reads");
  check(mmio.addrs[0] == 0x01b00000u && mmio.addrs[1] == 0x01b00030u &&
            mmio.addrs[2] == 0x01b0c000u && mmio.addrs[3] == 0x01b0c040u,
        "pipeline: exact CAMSS/CCI probe addresses");
  /* Every PD1502_DT candidate sits on CCI master 0, the only master: one scan
   * probes all three (dtb10.dts has no master-1 node). */
  check(cci.reads == Y35A_CAM_CANDIDATE_COUNT,
        "pipeline: scanned all PD1502 candidates on master 0 only");

  qcom_camera_driver::PipelineSnapshot snap;
  check(dev->copySnapshot(&snap) == kIOReturnSuccess, "pipeline: snapshot");
  check(snap.camss_raw.ok == 1 && snap.cci_raw.ok == 1,
        "pipeline: CAMSS/CCI ok");
  check(snap.camss_hw_plausible == 1u && snap.cci_hw_plausible == 1u,
        "pipeline: HW versions plausible");
  check(snap.scan_m0.matches == 0u && snap.sensor_identified == 0u,
        "pipeline: no chip-ID is pinned, so no ID match is counted");
  check(snap.scan_m0.state == Y35A_CAM_ST_DONE && snap.scan_m0.probes_done == 3u &&
            snap.results_m0_count == 3,
        "pipeline: master 0 probed all three candidates");
  check(native_qcom_camera_stats.scan_runs == 1u &&
            dev->getProperty("y35a-cam-scan-m1-state") == nullptr,
        "pipeline: no master 1 scan exists");
  /* Direct scan init must refuse phantom master 1 even with ready=1. */
  y35a_cam_scan_t badScan;
  y35a_cam_ready_t allReady = {1u, 1u, 1u};
  check(y35a_cam_scan_init(&badScan, y35a_cam_candidates,
                           Y35A_CAM_CANDIDATE_COUNT, 1u, 0xffu,
                           &allReady) == -1 &&
            badScan.state == Y35A_CAM_ST_ERROR &&
            badScan.error == Y35A_CAM_ERR_ARG,
        "pipeline: scan_init refuses phantom master 1");
  /* Even with identified sensors, dt_verified=0 and shipped mode verified=0
   * keep the ISP start gate closed. */
  check(snap.isp_plan.ok == 0u &&
            snap.isp_plan.gate == Y35A_ISP_GATE_NO_SENSOR,
        "pipeline: ISP gate refuses NO_SENSOR without a pinned chip-ID");
  check(dev->submitVfeSlot(0u) == kIOReturnNotPermitted,
        "pipeline: VFE submit still refused while DT unverified");

  dev->stop(nullptr);
  dev->release();
  check(mock_new_live() == liveBase, "pipeline: zero object leak");
}

void testCallbackErrors() {
  resetAll();
  const uint32_t liveBase = mock_new_live();
  mock_set_boot_arg("y35a_cam_ro", 1ull, 1);

  /* MMIO read failure stops CCI sensor scan (SKIPPED). */
  FakeMmioCtx mmio;
  mmio.fail_at = 0;
  mmio.fail_rc = -5;
  FakeCciCtx cci;
  qcom_camera_driver::ReadOnlyConfig cfg;
  qcom_camera_driver::clearReadOnlyConfig(&cfg);
  cfg.power_clock_guard = fakePowerClockGuard();
  cfg.mmio_read32 = &fakeMmioRead32;
  cfg.mmio_ctx = &mmio;
  cfg.cci_read16 = &fakeCciRead16;
  cfg.cci_ctx = &cci;
  cfg.cci_clk_ready = 1u;
  cfg.sensor_power_ready = 1u;

  KimitkCameraRoDevice *dev = new KimitkCameraRoDevice;
  dev->init(nullptr);
  dev->configureReadOnly(&cfg);
  check(dev->start(nullptr), "err: start survives MMIO failure");
  qcom_camera_driver::PipelineSnapshot snap;
  dev->copySnapshot(&snap);
  check(snap.camss_raw.ok == 0 && snap.camss_raw.error == -5,
        "err: camss stores callback rc -5");
  check(snap.scan_m0.state == Y35A_CAM_ST_SKIPPED && cci.reads == 0u,
        "err: sensor scan skipped after CAMSS failure");
  dev->stop(nullptr);
  dev->release();

  /* CCI read failure records ERROR and stops scan. */
  resetAll();
  mock_set_boot_arg("y35a_cam_ro", 1ull, 1);
  FakeMmioCtx mmio2;
  FakeCciCtx cci2;
  cci2.fail_at = 1;
  cci2.fail_rc = -11;
  cfg.mmio_ctx = &mmio2;
  cfg.cci_ctx = &cci2;

  KimitkCameraRoDevice *dev2 = new KimitkCameraRoDevice;
  dev2->init(nullptr);
  dev2->configureReadOnly(&cfg);
  check(dev2->start(nullptr), "err2: start survives CCI error");
  dev2->copySnapshot(&snap);
  check(snap.scan_m0.state == Y35A_CAM_ST_ERROR && snap.scan_m0.error == -11,
        "err2: scan m0 records callback error -11");
  check(native_qcom_camera_stats.scan_errors >= 1u,
        "err2: scan_errors incremented");
  dev2->stop(nullptr);
  dev2->release();
  check(mock_new_live() == liveBase, "err: zero object leak");
}

void testVfePingPongWithSyntheticVerifiedMode() {
  resetAll();
  const uint32_t liveBase = mock_new_live();
  mock_set_boot_arg("y35a_cam_ro", 1ull, 1);

  FakeMmioCtx mmio;
  FakeCciCtx cci;
  cci.respond_s5k3m2xx_m0 = true;

  /* Host-test-only synthetic mode with verified=1 to exercise the VFE
   * ping-pong state machine behind the closed-by-default ISP gate. */
  const y35a_isp_mode_t testMode = {
      "host_test_raw10", Y35A_ISP_SLOT_REAR, Y35A_ISP_PURPOSE_PREVIEW,
      640u,              480u,               Y35A_ISP_FMT_RAW10,
      2u,                Y35A_ISP_OUT_NV12,  1u,
      24000000u,         37125000u};

  /* Host-test-only synthetic candidate with a pinned chip-ID so the scan
   * reaches ID_MATCH and the ISP gate sees sensor_identified=1. The shipped
   * PD1502_DT table pins no chip-ID (all 0x0000) and never matches. */
  const y35a_cam_candidate_t testCand = {
      "host_test_s5k3m2xx", Y35A_CAM_SLOT_REAR, Y35A_CAM_MASTER_0,
      (uint8_t)0x5a,        (uint8_t)0x00,      (uint8_t)0x00,
      (uint16_t)0x3c2b,     (uint16_t)0xffff,   Y35A_CAM_ID_WIDTH_16,
      Y35A_CAM_CAND_VERIFIED_0};

  qcom_camera_driver::ReadOnlyConfig cfg;
  qcom_camera_driver::clearReadOnlyConfig(&cfg);
  cfg.power_clock_guard = fakePowerClockGuard();
  cfg.mmio_read32 = &fakeMmioRead32;
  cfg.mmio_ctx = &mmio;
  cfg.cci_read16 = &fakeCciRead16;
  cfg.cci_ctx = &cci;
  cfg.cci_clk_ready = 1u;
  cfg.sensor_power_ready = 1u;
  cfg.dt_verified = 1u;
  cfg.mode = &testMode;
  cfg.vfe_fmt = Y35A_CAM_VFE_BUF_FMT_RAW10;
  cfg.candidates = &testCand;
  cfg.candidate_count = 1u;

  KimitkCameraRoDevice *dev = new KimitkCameraRoDevice;
  dev->init(nullptr);
  dev->configureReadOnly(&cfg);
  check(dev->start(nullptr), "vfe: start with synthetic verified mode");

  qcom_camera_driver::PipelineSnapshot snap;
  dev->copySnapshot(&snap);
  check(snap.isp_plan.ok == 1u, "vfe: ISP plan passed");
  const uint64_t fsz = snap.vfe_queue.frame_bytes;
  check(fsz == 896ull * 480ull, "vfe: 640px RAW10 row 800 -> align128 896");

  /* Unaligned and overlapping registrations rejected. */
  int rc = 0;
  check(dev->registerVfeSlot(0u, 0x10000001ull, fsz, &rc) ==
                kIOReturnBadArgument &&
            rc == Y35A_CAM_VFE_BUF_ERR_ALIGN,
        "vfe: unaligned addr rejected");
  check(dev->registerVfeSlot(0u, 0x10000000ull, fsz, &rc) == kIOReturnSuccess,
        "vfe: register slot 0");
  check(dev->registerVfeSlot(1u, 0x10000080ull, fsz, &rc) ==
                kIOReturnBadArgument &&
            rc == Y35A_CAM_VFE_BUF_ERR_OVERLAP,
        "vfe: overlapping slot 1 rejected");
  check(dev->registerVfeSlot(1u, 0x10100000ull, fsz, &rc) == kIOReturnSuccess,
        "vfe: register slot 1");

  /* Normal ping-pong frame on slot 0. */
  check(dev->submitVfeSlot(0u, &rc) == kIOReturnSuccess, "vfe: submit 0");
  check(dev->submitVfeSlot(1u, &rc) == kIOReturnSuccess, "vfe: submit 1");
  y35a_cam_vfe_buf_event_t ev;
  check(dev->handleVfeIrq(Y35A_CAM_VFE_BUF_IRQ_SOF, 1000ull, &ev, &rc) ==
                kIOReturnSuccess &&
            ev.slot == 0u && ev.to_state == Y35A_CAM_VFE_BUF_ST_ACTIVE,
        "vfe: SOF arms slot 0");
  check(dev->handleVfeIrq(Y35A_CAM_VFE_BUF_IRQ_EOF, 2000ull, &ev, &rc) ==
                kIOReturnSuccess &&
            ev.slot == 0u && ev.to_state == Y35A_CAM_VFE_BUF_ST_DONE,
        "vfe: EOF closes slot 0 DONE");
  check(dev->returnVfeSlot(0u, &rc) == kIOReturnSuccess, "vfe: return 0");

  /* Overflow frame on slot 1 -> DROPPED. */
  check(dev->handleVfeIrq(Y35A_CAM_VFE_BUF_IRQ_SOF, 3000ull, &ev, &rc) ==
                kIOReturnSuccess &&
            ev.slot == 1u,
        "vfe: SOF arms slot 1");
  check(dev->handleVfeIrq(Y35A_CAM_VFE_BUF_IRQ_OVERFLOW, 3500ull, &ev, &rc) ==
                kIOReturnSuccess &&
            ev.overflowed == 1u,
        "vfe: OVERFLOW marks slot 1");
  check(dev->handleVfeIrq(Y35A_CAM_VFE_BUF_IRQ_EOF, 4000ull, &ev, &rc) ==
                kIOReturnSuccess &&
            ev.to_state == Y35A_CAM_VFE_BUF_ST_DROPPED,
        "vfe: EOF after OVERFLOW drops slot 1");
  check(dev->returnVfeSlot(1u, &rc) == kIOReturnSuccess, "vfe: return 1");

  /* Timestamp regression -> ERROR -> recover. */
  check(dev->submitVfeSlot(0u, &rc) == kIOReturnSuccess, "vfe: resubmit 0");
  check(dev->handleVfeIrq(Y35A_CAM_VFE_BUF_IRQ_SOF, 5000ull, &ev, &rc) ==
            kIOReturnSuccess,
        "vfe: SOF 0 again");
  check(dev->handleVfeIrq(Y35A_CAM_VFE_BUF_IRQ_EOF, 3000ull, &ev, &rc) ==
                kIOReturnNotReady &&
            rc == Y35A_CAM_VFE_BUF_ERR_TS,
        "vfe: TS regression -> ERR_TS");
  check(dev->recoverVfeSlot(0u, &rc) == kIOReturnSuccess, "vfe: recover 0");

  /* Missing EOF aborts active slot and arms next queued slot. */
  check(dev->submitVfeSlot(0u, &rc) == kIOReturnSuccess, "vfe: submit 0b");
  check(dev->submitVfeSlot(1u, &rc) == kIOReturnSuccess, "vfe: submit 1b");
  check(dev->handleVfeIrq(Y35A_CAM_VFE_BUF_IRQ_SOF, 6000ull, &ev, &rc) ==
            kIOReturnSuccess,
        "vfe: SOF arms 0b");
  check(dev->handleVfeIrq(Y35A_CAM_VFE_BUF_IRQ_SOF, 7000ull, &ev, &rc) ==
                kIOReturnSuccess &&
            ev.aborted_slot == 0u && ev.aborted_state == Y35A_CAM_VFE_BUF_ST_ERROR &&
            ev.slot == 1u,
        "vfe: second SOF aborts 0b and arms 1b");

  /* Reset and unregister. */
  check(dev->resetVfeQueue(&rc) == kIOReturnSuccess, "vfe: reset");
  check(dev->unregisterVfeSlot(0u, &rc) == kIOReturnSuccess &&
            dev->unregisterVfeSlot(1u, &rc) == kIOReturnSuccess,
        "vfe: unregister both");
  dev->copySnapshot(&snap);
  check(snap.vfe_queue.frames_done == 1u &&
            snap.vfe_queue.frames_dropped == 1u &&
            snap.vfe_queue.frames_error == 2u &&
            snap.vfe_queue.frames_aborted == 1u &&
            snap.vfe_queue.ts_errors == 1u && snap.vfe_queue.resets == 1u,
        "vfe: counters match full sequence");

  dev->stop(nullptr);
  dev->release();
  check(mock_iolock_live() == 0u, "vfe: lock freed");
  check(mock_new_live() == liveBase, "vfe: zero object leak");
}

/* Window binder: two 0x1000 windows, one bounded 32-bit load each, refused
 * out-of-window/misaligned/null addresses, and a closed gate that never
 * calls ml_io_map. */
void testRoWindowBind() {
  const y35a_cam_ro_guard_ops_t guard = fakePowerClockGuard();
  uint8_t camssBuf[0x1000];
  uint8_t cciBuf[0x1000];
  std::memset(camssBuf, 0, sizeof(camssBuf));
  std::memset(cciBuf, 0, sizeof(cciBuf));
  /* Distinct words at the two HW_VERSION and two IRQ_STATUS offsets. */
  const uint32_t camssHw = 0x00010001u;
  const uint32_t camssIrq = 0x00000010u;
  const uint32_t cciHw = 0x00010002u;
  const uint32_t cciIrq = 0x00000004u;
  for (int i = 0; i < 4; ++i) {
    camssBuf[0x00 + i] = static_cast<uint8_t>((camssHw >> (8 * i)) & 0xffu);
    camssBuf[0x30 + i] = static_cast<uint8_t>((camssIrq >> (8 * i)) & 0xffu);
    cciBuf[0x00 + i] = static_cast<uint8_t>((cciHw >> (8 * i)) & 0xffu);
    cciBuf[0x40 + i] = static_cast<uint8_t>((cciIrq >> (8 * i)) & 0xffu);
  }

  y35a_cam_ro_window_ctx_t ctx;
  y35a_cam_ro_window_clear(&ctx);
  check(ctx.mapped == 0u, "window: cleared ctx is not mapped");

  mock_reset_io_map();
  mock_set_io_map(camssBuf, cciBuf, -1);
  check(y35a_cam_ro_window_bind_guarded(&ctx, &guard) == Y35A_CAM_RO_WINDOW_OK,
        "window: bind OK");
  check(mock_io_map_calls() == 2u, "window: exactly two ml_io_map calls");
  check(ctx.mapped == 1u && ctx.camss.va != 0 && ctx.cci.va != 0,
        "window: both windows mapped");

  uint32_t w = 0u;
  check(y35a_cam_ro_window_read32(&ctx, 0x01b00000u, &w) == 0 &&
            w == camssHw,
        "window: CAMSS HW_VERSION word");
  check(y35a_cam_ro_window_read32(&ctx, 0x01b00030u, &w) == 0 &&
            w == camssIrq,
        "window: CAMSS IRQ_STATUS word");
  check(y35a_cam_ro_window_read32(&ctx, 0x01b0c000u, &w) == 0 &&
            w == cciHw,
        "window: CCI HW_VERSION word");
  check(y35a_cam_ro_window_read32(&ctx, 0x01b0c040u, &w) == 0 &&
            w == cciIrq,
        "window: CCI IRQ_STATUS0 word");
  check(y35a_cam_ro_window_read32(&ctx, 0x01b00ffcu, &w) == 0 &&
            ctx.reads == 5u,
        "window: last word of CAMSS window is readable");
  check(y35a_cam_ro_window_read32(&ctx, 0x01b01000u, &w) ==
                Y35A_CAM_RO_WINDOW_ERR_RANGE &&
            ctx.rejects == 1u,
        "window: first word past CAMSS window refused");
  check(y35a_cam_ro_window_read32(&ctx, 0x01b0cffcu, &w) == 0 &&
            ctx.reads == 6u,
        "window: last word of CCI window is readable");
  check(y35a_cam_ro_window_read32(&ctx, 0x01b0d000u, &w) ==
                Y35A_CAM_RO_WINDOW_ERR_RANGE &&
            ctx.rejects == 2u,
        "window: first word past CCI window refused");
  check(y35a_cam_ro_window_read32(&ctx, 0x01b00002u, &w) ==
                Y35A_CAM_RO_WINDOW_ERR_RANGE &&
            ctx.rejects == 3u,
        "window: misaligned address refused");
  check(y35a_cam_ro_window_read32(&ctx, 0x01b0bffcu, &w) ==
                Y35A_CAM_RO_WINDOW_ERR_RANGE &&
            ctx.rejects == 4u,
        "window: gap before CCI window refused");
  check(y35a_cam_ro_window_read32(&ctx, 0x00000000u, &w) ==
                Y35A_CAM_RO_WINDOW_ERR_RANGE &&
            ctx.rejects == 5u,
        "window: address 0 refused");
  check(y35a_cam_ro_window_read32(&ctx, 0x01b00000u, nullptr) ==
                Y35A_CAM_RO_WINDOW_ERR_NULL &&
            ctx.rejects == 6u,
        "window: null output refused");
  check(y35a_cam_ro_window_read32(nullptr, 0x01b00000u, &w) ==
                Y35A_CAM_RO_WINDOW_ERR_NULL,
        "window: null ctx refused");
  check(ctx.reads == 6u, "window: refused reads do not count");

  /* Second map failure: neither window stays mapped and the callback is
   * refused. */
  mock_reset_io_map();
  mock_set_io_map(camssBuf, cciBuf, 1);
  check(y35a_cam_ro_window_bind_guarded(&ctx, &guard) == Y35A_CAM_RO_WINDOW_ERR_MAP,
        "window: CCI map failure reported");
  check(ctx.mapped == 0u && ctx.camss.va == 0 && ctx.cci.va == 0,
        "window: failed bind leaves no mapping");
  check(y35a_cam_ro_window_read32(&ctx, 0x01b00000u, &w) ==
                Y35A_CAM_RO_WINDOW_ERR_MAP,
        "window: unmapped ctx refuses reads");

  /* First map failure. */
  mock_reset_io_map();
  mock_set_io_map(camssBuf, cciBuf, 0);
  check(y35a_cam_ro_window_bind_guarded(&ctx, &guard) == Y35A_CAM_RO_WINDOW_ERR_MAP,
        "window: CAMSS map failure reported");
  check(ctx.mapped == 0u && ctx.cci.va == 0, "window: no CCI map attempted");
  check(mock_io_map_calls() == 1u, "window: one ml_io_map call on failure");
}

/* Stage-2 metadata-only contract (PD1502_DT): counts read from the spec
 * tables, every verified field 0, and a disposition that never opens the
 * ID-read gate. Expectations below are independent literals from the
 * KIMITK-AQ report, never read back from the header macros under test. */
void testStage2MetaContract() {
  const qcom_camera_driver::Stage2MetaSummary st =
      qcom_camera_driver::stage2MetaSummary();
  check(st.sensors == 3u, "stage2: three sensor candidates");
  check(st.vregs == 8u, "stage2: eight vreg rows");
  check(st.gpios == 18u, "stage2: eighteen gpio rows");
  check(st.pwrseq == 17u, "stage2: seventeen power-seq rows");
  check(st.pinctrl == 12u, "stage2: twelve pinctrl rows");
  check(st.regulators == 3u, "stage2: three regulators");
  check(st.gdscs == 2u, "stage2: two gdsc rows");
  check(st.subnodes == 9u, "stage2: nine camera subnodes");
  check(st.pinctrl_groups == 14u, "stage2: fourteen pinctrl groups");
  check(st.cci_timings == 3u, "stage2: three cci timing modes");
  check(st.dt_confirmed == 1u, "stage2: tables confirmed");
  check(st.verified == 0u, "stage2: nothing verified");

  /* Every sensor row is verified=0 and every table row's verified flag is 0. */
  for (size_t i = 0; i < Y35A_CAM2_SENSOR_COUNT; ++i) {
    check(y35a_cam2_sensors[i].verified == 0u, "stage2: sensor verified=0");
    check(y35a_cam2_sensors[i].cci_master == 0u, "stage2: cci master 0");
  }
  /* The three candidates, in table order, match the KIMITK-AQ report. */
  check(std::strcmp(y35a_cam2_sensors[0].name, "samsung_s5k3m2xx") == 0 &&
            y35a_cam2_sensors[0].slave_addr7 == 0x5au,
        "stage2: s5k3m2xx at 0x5a");
  check(std::strcmp(y35a_cam2_sensors[1].name, "truly_cm9461") == 0 &&
            y35a_cam2_sensors[1].slave_addr7 == 0x6cu &&
            y35a_cam2_sensors[1].isolated == 1u,
        "stage2: cm9461 isolated at 0x6c");
  check(std::strcmp(y35a_cam2_sensors[2].name, "truly_s5k5e2") == 0 &&
            y35a_cam2_sensors[2].slave_addr7 == 0x20u,
        "stage2: s5k5e2 at 0x20");

  /* Every candidate requests the same DTB10 master clock (23.88 MHz). */
  for (size_t i = 0; i < Y35A_CAM2_SENSOR_COUNT; ++i) {
    check(y35a_cam2_sensors[i].mclk_hz == 0x16c6140u,
          "stage2: sensor mclk_hz 23.88 MHz");
  }

  /* The MCLK and CCI constants themselves carry the DTB10 values. */
  check(Y35A_CAM2_MCLK_HZ == 0x16c6140u, "stage2: MCLK_HZ 23.88 MHz");
  check(Y35A_CAM2_CCI_PA == 0x01b0c000u, "stage2: CCI_PA 0x01b0c000");

  /* All four attestation constants are 0. */
  check(Y35A_CAM2_SENSOR_VERIFIED == 0u && Y35A_CAM2_CCI_CLK_READY == 0u &&
            Y35A_CAM2_SENSOR_POWER_READY == 0u &&
            Y35A_CAM2_DT_VERIFIED == 0u,
        "stage2: all attestations 0");

  /* The default disposition refuses with -2501 and a null attestation with
   * -2502; only a fully attested input may return GATE_OK. */
  y35a_cam2_attest_t a;
  y35a_cam2_attest_clear(&a);
  check(qcom_camera_driver::stage2MetaDisposition(&a) ==
            Y35A_CAM2_GATE_REFUSED,
        "stage2: cleared attestation refuses");
  check(qcom_camera_driver::stage2MetaDisposition(nullptr) ==
            Y35A_CAM2_ERR_NULL,
        "stage2: null attestation refused");
  a.sensor_verified = 1u;
  a.cci_clk_ready = 1u;
  a.sensor_power_ready = 1u;
  a.dt_verified = 1u;
  check(qcom_camera_driver::stage2MetaDisposition(&a) == Y35A_CAM2_GATE_OK,
        "stage2: only fully attested input opens gate");

  /* The gate-open published property is false and the gate rc is -2501. */
  resetAll();
  const uint32_t liveBase = mock_new_live();
  mock_set_boot_arg("y35a_cam_ro", 1ull, 1);
  KimitkCameraRoDevice *dev = new KimitkCameraRoDevice;
  check(dev->init(nullptr), "stage2: init");
  check(dev->start(nullptr), "stage2: start");
  OSBoolean *open = OSDynamicCast(OSBoolean,
                                  dev->getProperty("y35a-cam-stage2-gate-open"));
  check(open != nullptr && !open->isTrue(),
        "stage2: gate-open property false");
  OSNumber *rc = OSDynamicCast(OSNumber,
                               dev->getProperty("y35a-cam-stage2-gate-rc"));
  check(rc != nullptr && rc->unsignedLongLongValue() ==
                             static_cast<unsigned long long>(static_cast<uint32_t>(
                                 Y35A_CAM2_GATE_REFUSED)),
        "stage2: gate-rc property -2501");
  OSNumber *cnt = OSDynamicCast(OSNumber,
                                dev->getProperty("y35a-cam-stage2-sensor-count"));
  check(cnt != nullptr && cnt->unsignedLongLongValue() == 3ull,
        "stage2: sensor-count property 3");
  OSBoolean *ver = OSDynamicCast(OSBoolean,
                                 dev->getProperty("y35a-cam-stage2-verified"));
  check(ver != nullptr && !ver->isTrue(), "stage2: verified property false");
  dev->stop(nullptr);
  dev->release();
  check(mock_new_live() == liveBase, "stage2: zero object leak");
}

/* PD1502_DT candidate table: three dtb10.dts parts on master 0, no pinned
 * chip-ID, verified=0, and no collision with the datasheet-only table. */
void testPd1502CandidateTable() {
  check(Y35A_CAM_CANDIDATE_COUNT == 3u, "cand: three dtb10.dts candidates");
  check(Y35A_CAM_UNVERIFIED_DATASHEET_COUNT == 8u,
        "cand: eight datasheet-only candidates kept apart");
  for (size_t i = 0; i < Y35A_CAM_CANDIDATE_COUNT; ++i) {
    const y35a_cam_candidate_t &c = y35a_cam_candidates[i];
    check(c.cci_master == Y35A_CAM_MASTER_0, "cand: all on CCI master 0");
    check(c.verified == Y35A_CAM_CAND_VERIFIED_0,
          "cand: verified=0 explicit");
    check(c.id_expect == 0u && c.id_mask == 0u,
          "cand: no chip-ID pinned");
    check(c.id_reg_hi == 0u && c.id_reg_lo == 0u,
          "cand: chip-ID register 0x0000 (unverified)");
    check(y35a_cam_addr_valid(c.addr7), "cand: 7-bit address in range");
  }
  check(std::strcmp(y35a_cam_candidates[0].part, "samsung_s5k3m2xx") == 0 &&
            y35a_cam_candidates[0].addr7 == 0x5au &&
            y35a_cam_candidates[0].slot == Y35A_CAM_SLOT_REAR,
        "cand: rear samsung_s5k3m2xx at 0x5a");
  check(std::strcmp(y35a_cam_candidates[1].part, "truly_s5k5e2") == 0 &&
            y35a_cam_candidates[1].addr7 == 0x20u &&
            y35a_cam_candidates[1].slot == Y35A_CAM_SLOT_FRONT,
        "cand: front truly_s5k5e2 at 0x20");
  check(std::strcmp(y35a_cam_candidates[2].part, "truly_cm9461") == 0 &&
            y35a_cam_candidates[2].addr7 == 0x6cu,
        "cand: truly_cm9461 at 0x6c");
  for (size_t i = 0; i < Y35A_CAM_UNVERIFIED_DATASHEET_COUNT; ++i) {
    const y35a_cam_candidate_t &d = y35a_cam_candidates_unverified_datasheet[i];
    check(d.verified == Y35A_CAM_CAND_VERIFIED_0_UNVERIFIED_ALL,
          "cand: datasheet entry marked fully unverified");
  }
  /* The three known dtb10.dts collisions live only in the unverified
   * datasheet table: s5k3l6@0x20 (dtb10 0x20 is truly_s5k5e2), ov5670@0x6c
   * (dtb10 0x6c is truly_cm9461), s5k5e2@0x10 (dtb10 0x20 is the real one).
   * None of them appears in the shipped scan table. */
  int s5k3l6 = 0, ov5670 = 0, s5k5e2 = 0;
  for (size_t i = 0; i < Y35A_CAM_UNVERIFIED_DATASHEET_COUNT; ++i) {
    const y35a_cam_candidate_t &d = y35a_cam_candidates_unverified_datasheet[i];
    if (std::strcmp(d.part, "s5k3l6") == 0 && d.addr7 == 0x20u) ++s5k3l6;
    if (std::strcmp(d.part, "ov5670") == 0 && d.addr7 == 0x6cu) ++ov5670;
    if (std::strcmp(d.part, "s5k5e2") == 0 && d.addr7 == 0x10u) ++s5k5e2;
  }
  check(s5k3l6 == 1 && ov5670 == 1 && s5k5e2 == 1,
        "cand: known dtb10 collisions confined to datasheet table");
  check(Y35A_CAM_CANDIDATE_COUNT == 3u, "cand: shipped scan table stays 3");
}

void testZeroWriteSourceScan(const char *path) {
  std::ifstream in(path);
  check(in.good(), "scan: source file readable");
  if (!in.good()) {
    return;
  }
  const std::string src((std::istreambuf_iterator<char>(in)),
                        std::istreambuf_iterator<char>());
  const char *forbidden[] = {"volatile", "writel(", "iowrite", "mmio_write",
                             "i2c_write", "asm(", "__asm", "malloc(",
                             "calloc(", "realloc("};
  for (const char *tok : forbidden) {
    if (src.find(tok) != std::string::npos) {
      std::fprintf(stderr, "FORBIDDEN token '%s' in %s\n", tok, path);
      check(false, "scan: forbidden token absent");
      return;
    }
  }
  check(true, "scan: zero-write / no-alloc tokens clean");
}

void testBitmapGate() {
  mock_reset_boot_arg();
  check(qcom_camera_driver::gateOpenFromBootArg(&PE_parse_boot_argn) == 0, "bitmap: default off");
  mock_set_boot_line("y35a_g=80");
  check(qcom_camera_driver::gateOpenFromBootArg(&PE_parse_boot_argn) == 1, "bitmap: bit 7 opens");
  mock_set_boot_line("y35a_g=40");
  check(qcom_camera_driver::gateOpenFromBootArg(&PE_parse_boot_argn) == 0, "bitmap: other bit stays closed");
  mock_set_boot_line("y35a_g=80 y35a_cam_ro=0");
  check(qcom_camera_driver::gateOpenFromBootArg(&PE_parse_boot_argn) == 0, "bitmap: legacy 0 overrides");
  mock_set_boot_line("y35a_g=0 y35a_cam_ro=1");
  check(qcom_camera_driver::gateOpenFromBootArg(&PE_parse_boot_argn) == 1, "bitmap: legacy 1 overrides");
  mock_set_boot_line("y35a_g=80 y35a_g=40");
  check(qcom_camera_driver::gateOpenFromBootArg(&PE_parse_boot_argn) == 0, "bitmap: duplicate fails closed");
  mock_set_boot_line("y35a_g=80 y35a_cam_ro=1 y35a_cam_ro=0");
  check(qcom_camera_driver::gateOpenFromBootArg(&PE_parse_boot_argn) == 0, "bitmap: legacy conflict fails closed");
  mock_set_boot_line("y35a_g=");
  check(qcom_camera_driver::gateOpenFromBootArg(&PE_parse_boot_argn) == 0, "bitmap: empty fails closed");
  mock_set_boot_line("");
  mock_reset_boot_arg();
}

}  // namespace

int main(int argc, char **argv) {
  testGateClosed();
  testGateOpenDefaults();
  testReadOnlyPipelineWithMockCallbacks();
  testCallbackErrors();
  testVfePingPongWithSyntheticVerifiedMode();
  testRoWindowBind();
  testRoWindowWiringEndToEnd();
  testStage2MetaContract();
  testPd1502CandidateTable();
  testBitmapGate();
  if (argc >= 3) {
    testZeroWriteSourceScan(argv[1]);
    testZeroWriteSourceScan(argv[2]);
  }
  std::printf("camera IOKit shell host tests: %d checks, %d failures\n",
              g_checks, g_failures);
  return (g_failures == 0) ? 0 : 1;
}
