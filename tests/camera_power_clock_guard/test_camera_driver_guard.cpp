#include <cstdio>
#include <cstring>
#include "QcomCameraDriver.h"
#include "mock_iokit_host.h"

static unsigned checks, failures;
#define CHECK(x) do { ++checks; if (!(x)) { ++failures; \
 std::printf("FAIL line=%u: %s\n", (unsigned)__LINE__, #x); } } while (0)
struct Fixture {
  unsigned reads = 0, sensor_reads = 0, acquired = 0, released = 0, held = 0;
  bool power = true, clock = true, revoke_after_probes = false;
};
static int acquire(void *ctx, uint32_t pa, y35a_cam_ro_power_clock_proof_t *p) {
  Fixture *f = static_cast<Fixture *>(ctx); CHECK(f->held == 0);
  ++f->acquired; f->held = 1; std::memset(p, 0, sizeof(*p));
  p->base = pa & ~0xfffu; p->length = 4096; p->epoch = p->current_epoch = 1;
  p->lease_held = p->resource_verified = p->power_verified = 1;
  p->power_on = f->power ? 1 : 0; p->cbcr_verified = 1;
  p->clocks_on = f->clock ? 1 : 0;
  p->rcg_verified = p->rcg_ready = p->read_semantics_verified = 1; return 0;
}
static void release(void *ctx) {
  Fixture *f = static_cast<Fixture *>(ctx); CHECK(f->held == 1);
  ++f->released; f->held = 0;
}
static int read32(void *ctx, uint32_t, uint32_t *word) {
  Fixture *f = static_cast<Fixture *>(ctx); CHECK(f->held == 1);
  ++f->reads; *word = 0x00010001u;
  if (f->revoke_after_probes && f->reads == 4) f->clock = false;
  return 0;
}
static int read16(void *ctx, uint8_t, uint8_t, uint8_t, uint8_t, uint16_t *word) {
  Fixture *f = static_cast<Fixture *>(ctx); CHECK(f->held == 1);
  ++f->sensor_reads; *word = 0x1234; return 0;
}
static void run_case(int mode) {
  mock_reset_boot_arg(); mock_reset_io_map(); mock_log_clear();
  qcom_camera_driver::resetLogBudgetsForTest();
  mock_set_boot_line(mode == 0 ? "y35a_g=0" : "y35a_g=80");
  Fixture f;
  qcom_camera_driver::ReadOnlyConfig cfg;
  qcom_camera_driver::clearReadOnlyConfig(&cfg);
  y35a_cam_candidate_t candidate = y35a_cam_candidates[0];
  candidate.verified = 1; candidate.id_expect = 0x1234; candidate.id_mask = 0xffff;
  cfg.candidates = &candidate; cfg.candidate_count = 1;
  cfg.cci_clk_ready = cfg.sensor_power_ready = cfg.dt_verified = 1;
  cfg.cci_read16 = read16; cfg.cci_ctx = &f;
  if (mode >= 2) { cfg.mmio_read32 = read32; cfg.mmio_ctx = &f; }
  if (mode >= 3) {
    cfg.power_clock_guard.cookie = &f; cfg.power_clock_guard.acquire = acquire;
    cfg.power_clock_guard.release = release;
  }
  if (mode == 3) f.power = false;
  if (mode == 4) f.revoke_after_probes = true;
  KimitkCameraRoDevice *device = new KimitkCameraRoDevice;
  CHECK(device->init(nullptr)); CHECK(device->configureReadOnly(&cfg) == kIOReturnSuccess);
  CHECK(device->start(nullptr) == (mode != 0));
  CHECK(mock_io_map_calls() == 0);
  if (mode <= 3) CHECK(f.reads == 0 && f.sensor_reads == 0);
  if (mode == 1) CHECK(mock_log_contains("no-trusted-power-clock-provider") > 0);
  if (mode == 2) CHECK(mock_log_contains("no-trusted-power-clock-provider") > 0);
  if (mode == 3) CHECK(mock_log_contains("power-domain-unverified-or-off") > 0);
  if (mode == 4) {
    CHECK(f.reads == 4 && f.sensor_reads == 0);
    CHECK(mock_log_contains("CCI read skipped") > 0);
  }
  if (mode == 5) CHECK(f.reads == 4 && f.sensor_reads == 1);
  CHECK(f.acquired == f.released && f.held == 0);
  if (mode == 1 || mode == 3 || mode == 4) {
    for (unsigned i = 0; i < mock_log_count(); ++i)
      if (std::strstr(mock_log_line(i), "skipped") != nullptr) std::printf("%s", mock_log_line(i));
  }
  if (mode != 0) device->stop(nullptr); device->release();
}
int main() {
  for (int mode = 0; mode != 6; ++mode) run_case(mode);
  CHECK(mock_iolock_live() == 0);
  std::printf("camera driver checks=%u failures=%u; default/injected/off/revoked/positive checked\n", checks, failures);
  return failures ? 1 : 0;
}
