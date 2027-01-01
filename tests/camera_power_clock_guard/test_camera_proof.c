#include <stddef.h>
#include <stdint.h>
#include <stdio.h>
#include <string.h>
#include "y35a_camss_cci_ro_probe_v1.h"

static unsigned checks, failures;
#define CHECK(x) do { ++checks; if (!(x)) { ++failures; \
  printf("FAIL line=%u: %s\n", (unsigned)__LINE__, #x); } } while (0)
typedef struct {
    y35a_cam_ro_power_clock_proof_t proof;
    unsigned acquired, released, reads, held, protocol_errors;
    int acquire_error, read_error;
} Fixture;
static void ready(Fixture *f) {
    memset(f, 0, sizeof(*f));
    f->proof.base = Y35A_CAMSS_BASE; f->proof.length = 0x1000u;
    f->proof.epoch = 7; f->proof.current_epoch = 7;
    f->proof.lease_held = 1; f->proof.resource_verified = 1;
    f->proof.power_verified = 1; f->proof.power_on = 1;
    f->proof.cbcr_verified = 1; f->proof.clocks_on = 1;
    f->proof.rcg_verified = 1; f->proof.rcg_ready = 1;
    f->proof.read_semantics_verified = 1;
}
static int acquire(void *ctx, uint32_t pa, y35a_cam_ro_power_clock_proof_t *p) {
    Fixture *f = (Fixture *)ctx; (void)pa; ++f->acquired;
    if (f->acquire_error) return f->acquire_error;
    if (f->held) ++f->protocol_errors;
    f->held = 1; *p = f->proof; return 0;
}
static void release(void *ctx) {
    Fixture *f = (Fixture *)ctx;
    if (!f->held) ++f->protocol_errors;
    f->held = 0; ++f->released;
}
static int read_word(void *ctx, uint32_t pa, uint32_t *word) {
    Fixture *f = (Fixture *)ctx; (void)pa; ++f->reads;
    if (!f->held) ++f->protocol_errors;
    *word = 0x12345678u; return f->read_error;
}
static y35a_cam_ro_guard_ops_t ops_for(Fixture *f) {
    y35a_cam_ro_guard_ops_t ops;
    ops.cookie = f; ops.acquire = acquire; ops.release = release; return ops;
}
static void denied(Fixture *f, uint32_t pa, int expected) {
    y35a_cam_ro_guard_ops_t ops = ops_for(f);
    uint32_t out = 0xa5a5a5a5u;
    CHECK(y35a_cam_ro_guard_read32(&ops, read_word, f, pa, &out) == expected);
    CHECK(f->reads == 0 && out == 0xa5a5a5a5u);
    CHECK(f->acquired == 1 && f->released == 1 && f->held == 0);
    CHECK(f->protocol_errors == 0);
    CHECK(y35a_cam_ro_guard_reason(expected)[0] != 0);
}
static void test_proof(void) {
    static const struct { size_t offset; int code; } flags[] = {
      {offsetof(y35a_cam_ro_power_clock_proof_t, resource_verified), Y35A_CAM_RO_GUARD_RESOURCE},
      {offsetof(y35a_cam_ro_power_clock_proof_t, lease_held), Y35A_CAM_RO_GUARD_STALE},
      {offsetof(y35a_cam_ro_power_clock_proof_t, power_verified), Y35A_CAM_RO_GUARD_POWER},
      {offsetof(y35a_cam_ro_power_clock_proof_t, power_on), Y35A_CAM_RO_GUARD_POWER},
      {offsetof(y35a_cam_ro_power_clock_proof_t, cbcr_verified), Y35A_CAM_RO_GUARD_CLOCK},
      {offsetof(y35a_cam_ro_power_clock_proof_t, clocks_on), Y35A_CAM_RO_GUARD_CLOCK},
      {offsetof(y35a_cam_ro_power_clock_proof_t, rcg_verified), Y35A_CAM_RO_GUARD_RCG},
      {offsetof(y35a_cam_ro_power_clock_proof_t, rcg_ready), Y35A_CAM_RO_GUARD_RCG},
      {offsetof(y35a_cam_ro_power_clock_proof_t, read_semantics_verified), Y35A_CAM_RO_GUARD_READ_CONTRACT}
    };
    Fixture f; size_t i; unsigned v; uint32_t out; int rc;
    for (i = 0; i < sizeof(flags) / sizeof(flags[0]); ++i) {
      for (v = 0; v <= 2; v += 2) {
        ready(&f); ((uint8_t *)&f.proof)[flags[i].offset] = (uint8_t)v;
        denied(&f, Y35A_CAMSS_BASE, flags[i].code);
      }
    }
    ready(&f); f.proof.epoch = 0; denied(&f, Y35A_CAMSS_BASE, Y35A_CAM_RO_GUARD_STALE);
    ready(&f); f.proof.current_epoch++; denied(&f, Y35A_CAMSS_BASE, Y35A_CAM_RO_GUARD_STALE);
    ready(&f); denied(&f, Y35A_CAMSS_BASE + 2, Y35A_CAM_RO_GUARD_RANGE);
    ready(&f); denied(&f, Y35A_CAMSS_BASE - 4, Y35A_CAM_RO_GUARD_RANGE);
    ready(&f); denied(&f, Y35A_CAMSS_BASE + 0x1000, Y35A_CAM_RO_GUARD_RANGE);
    ready(&f); f.proof.length = 3; denied(&f, Y35A_CAMSS_BASE, Y35A_CAM_RO_GUARD_RANGE);
    ready(&f); f.proof.base = UINT32_MAX - 3u; f.proof.length = 8;
    denied(&f, UINT32_MAX - 3u, Y35A_CAM_RO_GUARD_RANGE);
    ready(&f);
    {
      y35a_cam_ro_guard_ops_t ops = ops_for(&f);
      out = 0xa5a5a5a5u;
      CHECK(y35a_cam_ro_guard_read32(NULL, read_word, &f, Y35A_CAMSS_BASE, &out) == Y35A_CAM_RO_GUARD_NO_PROVIDER);
      CHECK(f.reads == 0 && f.acquired == 0 && out == 0xa5a5a5a5u);
      ops.release = NULL;
      CHECK(y35a_cam_ro_guard_read32(&ops, read_word, &f, Y35A_CAMSS_BASE, &out) == Y35A_CAM_RO_GUARD_NO_PROVIDER);
      CHECK(f.reads == 0 && f.acquired == 0);
      ops = ops_for(&f); f.acquire_error = -2;
      CHECK(y35a_cam_ro_guard_read32(&ops, read_word, &f, Y35A_CAMSS_BASE, &out) == Y35A_CAM_RO_GUARD_ACQUIRE);
      CHECK(f.reads == 0 && f.acquired == 1 && f.released == 0);
      ready(&f); f.read_error = -9; out = 0xa5a5a5a5u;
      CHECK(y35a_cam_ro_guard_read32(&ops, read_word, &f, Y35A_CAMSS_BASE, &out) == -9);
      CHECK(f.reads == 1 && f.released == 1 && out == 0xa5a5a5a5u && f.protocol_errors == 0);
      ready(&f); out = 0;
      rc = y35a_cam_ro_guard_read32(&ops, read_word, &f, Y35A_CAMSS_BASE + 0xffc, &out);
      CHECK(rc == 0 && out == 0x12345678u && f.reads == 1);
      CHECK(f.released == 1 && f.held == 0 && f.protocol_errors == 0);
      f.proof.clocks_on = 0; out = 0xa5a5a5a5u;
      CHECK(y35a_cam_ro_guard_read32(&ops, read_word, &f, Y35A_CAMSS_BASE, &out) == Y35A_CAM_RO_GUARD_CLOCK);
      CHECK(f.reads == 1 && out == 0xa5a5a5a5u && f.released == 2);
      CHECK(y35a_cam_ro_guard_read32(&ops, NULL, &f, Y35A_CAMSS_BASE, &out) != 0);
      CHECK(y35a_cam_ro_guard_read32(&ops, read_word, &f, Y35A_CAMSS_BASE, NULL) != 0);
      CHECK(f.acquired == 2);
    }
}
int main(void) { test_proof(); return failures ? 1 : 0; }
