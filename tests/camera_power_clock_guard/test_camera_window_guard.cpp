#include <cstdio>
#include <cstdint>
#include <cstring>
#include "y35a_cam_ro_paddr_window_v1.h"
unsigned test_mmio_load_count;
static unsigned maps, acquired, released, failures, checks, held;
static bool clock_on = true, domain_on = true, stale, fail_cci;
alignas(8) static uint8_t pages[2][4096];
#define CHECK(x) do { ++checks; if (!(x)) { ++failures; \
 std::printf("FAIL line=%u: %s\n", (unsigned)__LINE__, #x); } } while (0)
extern "C" vm_offset_t ml_io_map(vm_offset_t pa, vm_size_t size) {
    ++maps; if (size != 4096 || (fail_cci && pa == Y35A_CCI_BASE)) return 0;
    return reinterpret_cast<vm_offset_t>(pages[pa == Y35A_CCI_BASE ? 1 : 0]);
}
static int acquire(void *, uint32_t pa, y35a_cam_ro_power_clock_proof_t *p) {
    ++acquired; CHECK(held == 0); held = 1;
    std::memset(p, 0, sizeof(*p));
    p->base = pa & ~0xfffu; p->length = 0x1000;
    p->epoch = 1; p->current_epoch = stale ? 2 : 1;
    p->lease_held = p->resource_verified = p->power_verified = 1;
    p->power_on = domain_on ? 1 : 0;
    p->cbcr_verified = p->rcg_verified = p->rcg_ready = p->read_semantics_verified = 1;
    p->clocks_on = clock_on ? 1 : 0; return 0;
}
static void release(void *) { ++released; CHECK(held == 1); held = 0; }
int main() {
    y35a_cam_ro_window_ctx_t ctx;
    y35a_cam_ro_guard_ops_t ops = {nullptr, acquire, release};
    uint32_t out = 0xa5a5a5a5u;
    CHECK(y35a_cam_ro_window_bind(&ctx) == Y35A_CAM_RO_GUARD_NO_PROVIDER);
    CHECK(maps == 0 && test_mmio_load_count == 0);
    clock_on = false;
    CHECK(y35a_cam_ro_window_bind_guarded(&ctx, &ops) == Y35A_CAM_RO_GUARD_CLOCK);
    CHECK(maps == 0 && acquired == released && test_mmio_load_count == 0);
    clock_on = true; domain_on = false;
    CHECK(y35a_cam_ro_window_bind_guarded(&ctx, &ops) == Y35A_CAM_RO_GUARD_POWER);
    CHECK(maps == 0 && test_mmio_load_count == 0);
    domain_on = true; pages[0][0] = 0x78; pages[0][1] = 0x56;
    pages[0][2] = 0x34; pages[0][3] = 0x12;
    CHECK(y35a_cam_ro_window_bind_guarded(&ctx, &ops) == 0);
    CHECK(maps == 2 && test_mmio_load_count == 0);
    CHECK(y35a_cam_ro_window_read32(&ctx, Y35A_CAMSS_BASE, &out) == 0);
    CHECK(out == 0x12345678u && test_mmio_load_count == 1 && ctx.reads == 1);
    clock_on = false; out = 0xa5a5a5a5u;
    CHECK(y35a_cam_ro_window_read32(&ctx, Y35A_CAMSS_BASE, &out) == Y35A_CAM_RO_GUARD_CLOCK);
    CHECK(test_mmio_load_count == 1 && ctx.reads == 1 && out == 0xa5a5a5a5u);
    clock_on = true; stale = true;
    CHECK(y35a_cam_ro_window_read32(&ctx, Y35A_CCI_BASE, &out) == Y35A_CAM_RO_GUARD_STALE);
    CHECK(test_mmio_load_count == 1 && acquired == released && held == 0);
    stale = false;
    CHECK(y35a_cam_ro_window_read32(&ctx, Y35A_CAMSS_BASE + 2, &out) == Y35A_CAM_RO_WINDOW_ERR_RANGE);
    CHECK(y35a_cam_ro_window_read32(&ctx, Y35A_CAMSS_BASE + 0x1000, &out) == Y35A_CAM_RO_WINDOW_ERR_RANGE);
    CHECK(y35a_cam_ro_window_read32(&ctx, Y35A_CCI_BASE + 0xffc, &out) == 0);
    CHECK(test_mmio_load_count == 2);
    fail_cci = true;
    CHECK(y35a_cam_ro_window_bind_guarded(&ctx, &ops) == Y35A_CAM_RO_WINDOW_ERR_MAP);
    CHECK(ctx.mapped == 0);
    CHECK(y35a_cam_ro_window_read32(&ctx, Y35A_CAMSS_BASE, &out) == Y35A_CAM_RO_WINDOW_ERR_MAP);
    CHECK(test_mmio_load_count == 2 && acquired == released);
    std::printf("camera window checks=%u failures=%u; loads=%u; acquired=%u released=%u\n",
                checks, failures, test_mmio_load_count, acquired, released);
    return failures ? 1 : 0;
}
