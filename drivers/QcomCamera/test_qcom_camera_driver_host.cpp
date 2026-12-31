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
  mock_log_clear();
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
  bool respond_ov13850_m0 = false;
  bool respond_ov5670_m1 = false;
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
  if (c->respond_ov13850_m0 && master == 0u && addr7 == 0x10u &&
      reg_hi == 0x30u && reg_lo == 0x0Au) {
    *out_id = 0x1385u;
    return 0;
  }
  if (c->respond_ov5670_m1 && master == 1u && addr7 == 0x6Cu &&
      reg_hi == 0x30u && reg_lo == 0x0Au) {
    *out_id = 0x5670u;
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
  check(snap.scan_m1.state == Y35A_CAM_ST_SKIPPED,
        "defaults: scan m1 SKIPPED");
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
  OSNumber *m1 = OSDynamicCast(OSNumber, dev->getProperty("y35a-cam-cci-m1-addr"));
  check(m0 != nullptr && m0->unsignedLongLongValue() == 0x01b0c000ull &&
            m1 != nullptr && m1->unsignedLongLongValue() == 0x01b0c400ull,
        "defaults: CCI master helper addresses published");
  check(mock_log_contains("UNVERIFIED_ON_PD1502") >= 4u,
        "defaults: UNVERIFIED_ON_PD1502 logged");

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

void testReadOnlyPipelineWithMockCallbacks() {
  resetAll();
  const uint32_t liveBase = mock_new_live();
  mock_set_boot_arg("y35a_cam_ro", 1ull, 1);

  FakeMmioCtx mmio;
  FakeCciCtx cci;
  cci.respond_ov13850_m0 = true;
  cci.respond_ov5670_m1 = true;

  qcom_camera_driver::ReadOnlyConfig cfg;
  qcom_camera_driver::clearReadOnlyConfig(&cfg);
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
  check(cci.reads == Y35A_CAM_CANDIDATE_COUNT * 2u,
        "pipeline: scanned both CCI masters");

  qcom_camera_driver::PipelineSnapshot snap;
  check(dev->copySnapshot(&snap) == kIOReturnSuccess, "pipeline: snapshot");
  check(snap.camss_raw.ok == 1 && snap.cci_raw.ok == 1,
        "pipeline: CAMSS/CCI ok");
  check(snap.camss_hw_plausible == 1u && snap.cci_hw_plausible == 1u,
        "pipeline: HW versions plausible");
  check(snap.scan_m0.matches == 1u && snap.scan_m1.matches == 1u &&
            snap.sensor_identified == 1u,
        "pipeline: matched ov13850 on M0 and ov5670 on M1");
  /* Even with identified sensors, dt_verified=0 and shipped mode verified=0
   * keep the ISP start gate closed. */
  check(snap.isp_plan.ok == 0u &&
            snap.isp_plan.gate == Y35A_ISP_GATE_DT_UNVERIFIED,
        "pipeline: ISP gate refuses DT_UNVERIFIED");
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
  cci.respond_ov13850_m0 = true;

  /* Host-test-only synthetic mode with verified=1 to exercise the VFE
   * ping-pong state machine behind the closed-by-default ISP gate. */
  const y35a_isp_mode_t testMode = {
      "host_test_raw10", Y35A_ISP_SLOT_REAR, Y35A_ISP_PURPOSE_PREVIEW,
      640u,              480u,               Y35A_ISP_FMT_RAW10,
      2u,                Y35A_ISP_OUT_NV12,  1u,
      24000000u,         37125000u};

  qcom_camera_driver::ReadOnlyConfig cfg;
  qcom_camera_driver::clearReadOnlyConfig(&cfg);
  cfg.mmio_read32 = &fakeMmioRead32;
  cfg.mmio_ctx = &mmio;
  cfg.cci_read16 = &fakeCciRead16;
  cfg.cci_ctx = &cci;
  cfg.cci_clk_ready = 1u;
  cfg.sensor_power_ready = 1u;
  cfg.dt_verified = 1u;
  cfg.mode = &testMode;
  cfg.vfe_fmt = Y35A_CAM_VFE_BUF_FMT_RAW10;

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

}  // namespace

int main(int argc, char **argv) {
  testGateClosed();
  testGateOpenDefaults();
  testReadOnlyPipelineWithMockCallbacks();
  testCallbackErrors();
  testVfePingPongWithSyntheticVerifiedMode();
  if (argc >= 3) {
    testZeroWriteSourceScan(argv[1]);
    testZeroWriteSourceScan(argv[2]);
  }
  std::printf("camera IOKit shell host tests: %d checks, %d failures\n",
              g_checks, g_failures);
  return (g_failures == 0) ? 0 : 1;
}
