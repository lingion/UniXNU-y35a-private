/*
 * y35a_a306_gpu_gcc_ro_v1.h
 *
 * Adreno 306 (MSM8916) read-only GPU/GCC probe header. STRICTLY READ-ONLY.
 *
 * This header contains no write primitive of any kind: no write32 callback,
 * no volatile store, no register write helper, no reset or cache action.
 * The only external interaction is the caller-supplied mmio read callback
 * (y35a_a306_gpu_ro_mmio_read32_fn), which must be side-effect free. Every
 * bus access is a read of one 32-bit word, and every word is read twice;
 * a first read or second read returning 0xffffffff, a read error, or a
 * two-read mismatch stops the whole probe at once with no further read.
 *
 * Probe order (derived from AWS-goal3-a306-post-v125-plan.md section 1,
 * safe v7 order, with identity inserted before the SMMU reads):
 *   1. GDSCR: PWR_ON[31]=1 AND SW_COLLAPSE[0]=0 AND HW_CONTROL[1]=0
 *   2. five OXILI/BIMC CBCRs: CLK_OFF[31]=0 AND CLK_EN[0]=1 (strict,
 *      no NoC-FSM exemption)
 *   3. RBBM_STATUS idle: (status & idle_mask) == idle_value
 *   4. CHIPID expected 0x030006xx (family mask 0xffffff00), from a
 *      caller-attested DT value or an explicitly enabled register address
 *   5. y35a_a306_cb_ro_verify_v1.h (CB1/CB2 SCTLR/FSR, control words,
 *      optional S2CR0/1 and CBNDX-derived CBAR1/2, dual-read anti-mirror)
 *
 * Address provenance. Every address or mask taken only from upstream
 * Linux v6.12 and not yet verified in the PD1502 device tree or on real
 * hardware is marked UNVERIFIED_ON_PD1502. PD1502_DT means the value is
 * present in the PD1502 vendor device tree facts recorded in
 * JIM-pd1502-vendor-peripherals-and-pshold-spec.md Goal #3.
 *
 *   GCC base            0x01800000                       PD1502_DT
 *   OXILI GDSC          0x0185901c (gcc + 0x5901c)      PD1502_DT
 *   GDSC bit masks      0x80000000/0x1/0x2              UNVERIFIED_ON_PD1502
 *   five CBCRs          0x01859020/28/24, 0x01831024/40 UNVERIFIED_ON_PD1502
 *   CBCR bit masks      CLK_OFF bit31, CLK_EN bit0      UNVERIFIED_ON_PD1502
 *   GPU reg window      0x01c00000 size 0x10000         PD1502_DT
 *   RBBM_STATUS         0x01c000c0 (gpu + 0x00c0)       UNVERIFIED_ON_PD1502
 *   RBBM idle mask/val  0x80000002 / 0x00000000         UNVERIFIED_ON_PD1502
 *   RBBM_CHIP_ID        0 (no verified register)        UNVERIFIED_ON_PD1502
 *   CHIPID expected     0x03000600, family 0x030006xx   EXPECTED_ONLY
 *   SMMU/CB addresses   see y35a_a306_cb_ro_verify_v1.h UNVERIFIED_OFFSET
 *
 * CHIPID note: the PD1502 DTB10 audit records qcom,chipid = 0x03000600
 * on the legacy KGSL node. This static expected value does not establish
 * the runtime DT binding or a hardware readback. chip_id_pa defaults to 0
 * (no register read); only an explicitly supplied dt_chip_id is DT input.
 * With neither source, the result stays NONE / CHIP_UNVERIFIED. A non-zero
 * chip_id_pa remains an explicit caller opt-in and takes precedence.
 */

#ifndef Y35A_A306_GPU_GCC_RO_V1_H
#define Y35A_A306_GPU_GCC_RO_V1_H

#include <stddef.h>
#include <stdint.h>

#include "y35a_a306_cb_ro_verify_v1.h"

#ifdef __cplusplus
extern "C" {
#endif

/* PD1502_DT: GCC base, OXILI GDSC and GPU register window. */
#define Y35A_A306_GPU_RO_GCC_BASE_PA     0x01800000u /* PD1502_DT */
#define Y35A_A306_GPU_RO_GDSC_OXILI_PA   0x0185901cu /* PD1502_DT: gcc + 0x5901c */
#define Y35A_A306_GPU_RO_GPU_BASE_PA     0x01c00000u /* PD1502_DT: kgsl_3d0_reg_memory */
#define Y35A_A306_GPU_RO_GPU_WINDOW_SIZE 0x10000u    /* PD1502_DT: first reg segment */

/* UNVERIFIED_ON_PD1502: GDSCR bit masks from Linux v6.12 gdsc.c. */
#define Y35A_A306_GPU_RO_GDSC_PWR_ON_MASK      0x80000000u /* UNVERIFIED_ON_PD1502: BIT(31) */
#define Y35A_A306_GPU_RO_GDSC_SW_COLLAPSE_MASK 0x00000001u /* UNVERIFIED_ON_PD1502: BIT(0) */
#define Y35A_A306_GPU_RO_GDSC_HW_CONTROL_MASK  0x00000002u /* UNVERIFIED_ON_PD1502: BIT(1) */

/* UNVERIFIED_ON_PD1502: five CBCR addresses from Linux v6.12
 * gcc-msm8916.c (the PD1502 DT names the clocks but not these offsets).
 * Order: core_clk, iface_clk, mem_clk, mem_iface_clk, alt_mem_iface_clk.
 * The sixth clock gtcu_iface_clk is a clk_rcg2 at 0x59000 with no CBCR. */
#define Y35A_A306_GPU_RO_CBCR_OXILI_CORE_PA          0x01859020u /* UNVERIFIED_ON_PD1502 */
#define Y35A_A306_GPU_RO_CBCR_OXILI_IFACE_PA         0x01859028u /* UNVERIFIED_ON_PD1502 */
#define Y35A_A306_GPU_RO_CBCR_OXILI_MEM_PA           0x01859024u /* UNVERIFIED_ON_PD1502 */
#define Y35A_A306_GPU_RO_CBCR_BIMC_MEM_IFACE_PA      0x01831024u /* UNVERIFIED_ON_PD1502 */
#define Y35A_A306_GPU_RO_CBCR_BIMC_ALT_MEM_IFACE_PA  0x01831040u /* UNVERIFIED_ON_PD1502 */
#define Y35A_A306_GPU_RO_CLOCK_COUNT 5u

/* UNVERIFIED_ON_PD1502: CBCR bit masks from Linux v6.12 clk-branch.h. */
#define Y35A_A306_GPU_RO_CBCR_CLK_OFF_MASK 0x80000000u /* UNVERIFIED_ON_PD1502: BIT(31) */
#define Y35A_A306_GPU_RO_CBCR_CLK_EN_MASK  0x00000001u /* UNVERIFIED_ON_PD1502: BIT(0) */

/* UNVERIFIED_ON_PD1502: RBBM_STATUS offset from upstream a3xx.xml, bit31
 * GPU_BUSY and bit1 CP_ME_BUSY. The idle mask and value are caller
 * overridable because the PD1502 DT carries neither. */
#define Y35A_A306_GPU_RO_RBBM_STATUS_PA            0x01c000c0u /* UNVERIFIED_ON_PD1502 */
#define Y35A_A306_GPU_RO_RBBM_IDLE_MASK_UNVERIFIED 0x80000002u /* UNVERIFIED_ON_PD1502 */
#define Y35A_A306_GPU_RO_RBBM_IDLE_VALUE_UNVERIFIED 0x00000000u /* UNVERIFIED_ON_PD1502 */

/* UNVERIFIED_ON_PD1502: no RBBM_CHIP_ID register exists in Linux v6.12
 * A3xx code or XML. 0 is a sentinel meaning "no register read"; a non-zero
 * value is a caller opt-in for a verified register address. */
#define Y35A_A306_GPU_RO_RBBM_CHIP_ID_PA 0u /* UNVERIFIED_ON_PD1502 */

/* EXPECTED_ONLY: 0x030006xx (core 0x03, major 0x00, minor 0x06, any patch
 * byte). A comparison constant, never a substitute for DT or readback. */
#define Y35A_A306_GPU_RO_CHIP_ID_EXPECTED    0x03000600u
#define Y35A_A306_GPU_RO_CHIP_ID_FAMILY_MASK 0xffffff00u

/* Single-line compact log capacity, including the trailing NUL byte. */
#define Y35A_A306_GPU_RO_LINE_CAP 160u

/* Address provenance, usable by callers and the log/report. */
typedef enum {
    Y35A_A306_GPU_RO_PROV_GDSC_PA = 0,
    Y35A_A306_GPU_RO_PROV_GDSC_BITS,
    Y35A_A306_GPU_RO_PROV_CBCR_PA,
    Y35A_A306_GPU_RO_PROV_CBCR_BITS,
    Y35A_A306_GPU_RO_PROV_RBBM_STATUS_PA,
    Y35A_A306_GPU_RO_PROV_RBBM_IDLE_MASK,
    Y35A_A306_GPU_RO_PROV_CHIP_ID_PA,
    Y35A_A306_GPU_RO_PROV_CHIP_EXPECTED,
    Y35A_A306_GPU_RO_PROV_CB_ADDR,
    Y35A_A306_GPU_RO_PROV_COUNT
} y35a_a306_gpu_ro_prov;

static inline const char *y35a_a306_gpu_ro_prov_tag(y35a_a306_gpu_ro_prov p)
{
    switch (p) {
    case Y35A_A306_GPU_RO_PROV_GDSC_PA: return "PD1502_DT";
    case Y35A_A306_GPU_RO_PROV_GDSC_BITS: return "UNVERIFIED_ON_PD1502";
    case Y35A_A306_GPU_RO_PROV_CBCR_PA: return "UNVERIFIED_ON_PD1502";
    case Y35A_A306_GPU_RO_PROV_CBCR_BITS: return "UNVERIFIED_ON_PD1502";
    case Y35A_A306_GPU_RO_PROV_RBBM_STATUS_PA: return "UNVERIFIED_ON_PD1502";
    case Y35A_A306_GPU_RO_PROV_RBBM_IDLE_MASK: return "UNVERIFIED_ON_PD1502";
    case Y35A_A306_GPU_RO_PROV_CHIP_ID_PA: return "UNVERIFIED_ON_PD1502";
    case Y35A_A306_GPU_RO_PROV_CHIP_EXPECTED: return "EXPECTED_ONLY";
    case Y35A_A306_GPU_RO_PROV_CB_ADDR: return "UNVERIFIED_ON_PD1502";
    case Y35A_A306_GPU_RO_PROV_COUNT:
    default: return NULL;
    }
}

typedef enum {
    Y35A_A306_GPU_RO_OK = 0,
    Y35A_A306_GPU_RO_STOP_BAD_ARGUMENT = 1,
    Y35A_A306_GPU_RO_STOP_READ_ERROR = 2,
    Y35A_A306_GPU_RO_STOP_BUS_ABORT = 3,     /* any word read 0xffffffff */
    Y35A_A306_GPU_RO_STOP_READ_MISMATCH = 4, /* two reads of one word differ */
    Y35A_A306_GPU_RO_POWER_OFF = 5,          /* GDSCR not ready */
    Y35A_A306_GPU_RO_CLOCK_OFF = 6,          /* a CBCR is halted */
    Y35A_A306_GPU_RO_RBBM_BUSY = 7,          /* RBBM_STATUS not idle */
    Y35A_A306_GPU_RO_CHIP_MISMATCH = 8,      /* chip id not 0x030006xx */
    Y35A_A306_GPU_RO_CHIP_UNVERIFIED = 9,    /* no chip id source supplied */
    Y35A_A306_GPU_RO_CB_STOP = 10            /* integrated CB verify stopped */
} y35a_a306_gpu_ro_status;

typedef enum {
    Y35A_A306_GPU_RO_STAGE_NONE = 0,
    Y35A_A306_GPU_RO_STAGE_GDSC = 1,
    Y35A_A306_GPU_RO_STAGE_CLOCK = 2,
    Y35A_A306_GPU_RO_STAGE_RBBM = 3,
    Y35A_A306_GPU_RO_STAGE_CHIP = 4,
    Y35A_A306_GPU_RO_STAGE_CB = 5,
    Y35A_A306_GPU_RO_STAGE_DONE = 6
} y35a_a306_gpu_ro_stage;

typedef enum {
    Y35A_A306_GPU_RO_CHIP_SOURCE_NONE = 0,
    Y35A_A306_GPU_RO_CHIP_SOURCE_DT = 1,
    Y35A_A306_GPU_RO_CHIP_SOURCE_REGISTER = 2
} y35a_a306_gpu_ro_chip_source;

/* Injectible mmio read callback (mmioRead32). Side-effect free; returns 0
 * on success and non-zero on any access failure. There is no write
 * counterpart anywhere in this header. */
typedef int (*y35a_a306_gpu_ro_mmio_read32_fn)(void *cookie, uint32_t pa, uint32_t *word);

typedef struct {
    void *cookie;
    y35a_a306_gpu_ro_mmio_read32_fn mmio_read32;
    uint32_t gdsc_pa;                /* default GDSC_OXILI_PA */
    uint32_t rbbm_status_pa;         /* default RBBM_STATUS_PA */
    uint32_t rbbm_idle_mask;         /* must be non-zero */
    uint32_t rbbm_idle_value;
    uint32_t chip_id_pa;             /* 0 = no register read (default) */
    uint32_t dt_chip_id;             /* 0 = absent; e.g. 0x03000600 */
    uint32_t expected_chip_id;       /* default 0x03000600 */
    unsigned probe_s2cr;             /* passed to y35a_a306_cb_ro_ctx */
} y35a_a306_gpu_ro_ctx;

typedef struct {
    uint32_t gdsc;
    unsigned gdsc_checked;
    uint32_t cbcr[Y35A_A306_GPU_RO_CLOCK_COUNT];
    unsigned clocks_checked;
    unsigned clocks_running;
    uint32_t rbbm_status;
    unsigned rbbm_checked;
    unsigned rbbm_idle;
    uint32_t chip_id;
    y35a_a306_gpu_ro_chip_source chip_id_source;
    unsigned chip_id_checked;
    unsigned chip_id_match;
    y35a_a306_cb_ro_result cb;
    unsigned cb_called;
    unsigned reads;                  /* total bus reads, including cb */
    y35a_a306_gpu_ro_stage stage;
    y35a_a306_gpu_ro_status status;
} y35a_a306_gpu_ro_result;

/* Default context. The caller fills cookie, mmio_read32 and either
 * dt_chip_id or chip_id_pa. Everything else is fail-closed. */
static inline y35a_a306_gpu_ro_ctx y35a_a306_gpu_ro_preset_v1(void)
{
    const y35a_a306_gpu_ro_ctx c = {
        NULL,                                                  /* cookie */
        NULL,                                                  /* mmio_read32 */
        Y35A_A306_GPU_RO_GDSC_OXILI_PA,                        /* gdsc_pa */
        Y35A_A306_GPU_RO_RBBM_STATUS_PA,                       /* rbbm_status_pa */
        Y35A_A306_GPU_RO_RBBM_IDLE_MASK_UNVERIFIED,            /* rbbm_idle_mask */
        Y35A_A306_GPU_RO_RBBM_IDLE_VALUE_UNVERIFIED,           /* rbbm_idle_value */
        Y35A_A306_GPU_RO_RBBM_CHIP_ID_PA,                      /* chip_id_pa */
        0u,                                                    /* dt_chip_id */
        Y35A_A306_GPU_RO_CHIP_ID_EXPECTED,                     /* expected_chip_id */
        1u                                                     /* probe_s2cr */
    };
    return c;
}

/* Fill the five CBCR addresses in probe order. No static data needed. */
static inline void y35a_a306_gpu_ro_clock_pa(uint32_t out[Y35A_A306_GPU_RO_CLOCK_COUNT])
{
    out[0] = Y35A_A306_GPU_RO_CBCR_OXILI_CORE_PA;
    out[1] = Y35A_A306_GPU_RO_CBCR_OXILI_IFACE_PA;
    out[2] = Y35A_A306_GPU_RO_CBCR_OXILI_MEM_PA;
    out[3] = Y35A_A306_GPU_RO_CBCR_BIMC_MEM_IFACE_PA;
    out[4] = Y35A_A306_GPU_RO_CBCR_BIMC_ALT_MEM_IFACE_PA;
}

/* GDSCR ready: PWR_ON[31]=1 AND SW_COLLAPSE[0]=0 AND HW_CONTROL[1]=0. */
static inline unsigned y35a_a306_gpu_ro_gdsc_ready(uint32_t gdsc)
{
    return ((gdsc & Y35A_A306_GPU_RO_GDSC_PWR_ON_MASK) != 0u &&
            (gdsc & Y35A_A306_GPU_RO_GDSC_SW_COLLAPSE_MASK) == 0u &&
            (gdsc & Y35A_A306_GPU_RO_GDSC_HW_CONTROL_MASK) == 0u) ? 1u : 0u;
}

/* Strict CBCR check: CLK_OFF[31]=0 AND CLK_EN[0]=1, no NoC-FSM exemption. */
static inline unsigned y35a_a306_gpu_ro_clock_running(uint32_t cbcr)
{
    return ((cbcr & Y35A_A306_GPU_RO_CBCR_CLK_OFF_MASK) == 0u &&
            (cbcr & Y35A_A306_GPU_RO_CBCR_CLK_EN_MASK) != 0u) ? 1u : 0u;
}

/* RBBM_STATUS idle: every busy bit in mask is clear. */
static inline unsigned y35a_a306_gpu_ro_rbbm_idle(uint32_t status, uint32_t mask, uint32_t value)
{
    return ((status & mask) == value) ? 1u : 0u;
}

/* 0x030006xx family check against expected (high 24 bits). */
static inline unsigned y35a_a306_gpu_ro_chip_id_match(uint32_t chip_id, uint32_t expected)
{
    if (chip_id == 0u || chip_id == 0xffffffffu) {
        return 0u;
    }
    return ((chip_id & Y35A_A306_GPU_RO_CHIP_ID_FAMILY_MASK) ==
            (expected & Y35A_A306_GPU_RO_CHIP_ID_FAMILY_MASK)) ? 1u : 0u;
}

static inline const char *y35a_a306_gpu_ro_status_name(y35a_a306_gpu_ro_status status)
{
    switch (status) {
    case Y35A_A306_GPU_RO_OK: return "ok";
    case Y35A_A306_GPU_RO_STOP_BAD_ARGUMENT: return "argument";
    case Y35A_A306_GPU_RO_STOP_READ_ERROR: return "read_io";
    case Y35A_A306_GPU_RO_STOP_BUS_ABORT: return "abort";
    case Y35A_A306_GPU_RO_STOP_READ_MISMATCH: return "mismatch";
    case Y35A_A306_GPU_RO_POWER_OFF: return "power_off";
    case Y35A_A306_GPU_RO_CLOCK_OFF: return "clock_off";
    case Y35A_A306_GPU_RO_RBBM_BUSY: return "busy";
    case Y35A_A306_GPU_RO_CHIP_MISMATCH: return "chip_bad";
    case Y35A_A306_GPU_RO_CHIP_UNVERIFIED: return "chip_unverified";
    case Y35A_A306_GPU_RO_CB_STOP: return "cb_stop";
    default: return NULL;
    }
}

static inline const char *y35a_a306_gpu_ro_cb_status_name(y35a_a306_cb_ro_status status)
{
    switch (status) {
    case Y35A_A306_CB_RO_OK: return "ok";
    case Y35A_A306_CB_RO_STOP_BAD_ARGUMENT: return "arg";
    case Y35A_A306_CB_RO_STOP_READ_ERROR: return "io";
    case Y35A_A306_CB_RO_STOP_BUS_ABORT: return "abort";
    case Y35A_A306_CB_RO_STOP_READ_MISMATCH: return "mismatch";
    case Y35A_A306_CB_RO_STOP_CRITERIA: return "criteria";
    default: return NULL;
    }
}

static inline void y35a_a306_gpu_ro_zero(y35a_a306_gpu_ro_result *r)
{
    unsigned i;
    r->gdsc = 0u;
    r->gdsc_checked = 0u;
    for (i = 0u; i < Y35A_A306_GPU_RO_CLOCK_COUNT; ++i) {
        r->cbcr[i] = 0u;
    }
    r->clocks_checked = 0u;
    r->clocks_running = 0u;
    r->rbbm_status = 0u;
    r->rbbm_checked = 0u;
    r->rbbm_idle = 0u;
    r->chip_id = 0u;
    r->chip_id_source = Y35A_A306_GPU_RO_CHIP_SOURCE_NONE;
    r->chip_id_checked = 0u;
    r->chip_id_match = 0u;
    y35a_a306_cb_ro_zero(&r->cb);
    r->cb_called = 0u;
    r->reads = 0u;
    r->stage = Y35A_A306_GPU_RO_STAGE_NONE;
    r->status = Y35A_A306_GPU_RO_STOP_BAD_ARGUMENT;
}

/*
 * Read one word twice. 0xffffffff on the first read stops at once (the
 * second read is not issued). Any read error, second-read 0xffffffff, or
 * two-read mismatch stops immediately. Counts every bus access in r->reads.
 */
static inline y35a_a306_gpu_ro_status
y35a_a306_gpu_ro_read_twice(const y35a_a306_gpu_ro_ctx *c, uint32_t pa,
                            uint32_t *out, y35a_a306_gpu_ro_result *r)
{
    uint32_t a = 0xffffffffu;
    uint32_t b = 0xffffffffu;

    r->reads++;
    if (c->mmio_read32(c->cookie, pa, &a) != 0) {
        return Y35A_A306_GPU_RO_STOP_READ_ERROR;
    }
    if (a == 0xffffffffu) {
        return Y35A_A306_GPU_RO_STOP_BUS_ABORT;
    }
    r->reads++;
    if (c->mmio_read32(c->cookie, pa, &b) != 0) {
        return Y35A_A306_GPU_RO_STOP_READ_ERROR;
    }
    if (b == 0xffffffffu) {
        return Y35A_A306_GPU_RO_STOP_BUS_ABORT;
    }
    if (a != b) {
        return Y35A_A306_GPU_RO_STOP_READ_MISMATCH;
    }
    *out = a;
    return Y35A_A306_GPU_RO_OK;
}

/*
 * Run the complete read-only probe in safe order: GDSC, five CBCRs,
 * RBBM_STATUS, CHIPID, then the integrated CB1/CB2 verification. Stops at
 * the first failed check with no further bus access.
 */
static inline y35a_a306_gpu_ro_status
y35a_a306_gpu_ro_verify(const y35a_a306_gpu_ro_ctx *ctx, y35a_a306_gpu_ro_result *out)
{
    uint32_t clock_pa[Y35A_A306_GPU_RO_CLOCK_COUNT];
    unsigned i;
    y35a_a306_gpu_ro_status rc;

    if (out == NULL) {
        return Y35A_A306_GPU_RO_STOP_BAD_ARGUMENT;
    }
    y35a_a306_gpu_ro_zero(out);
    if (ctx == NULL || ctx->mmio_read32 == NULL) {
        out->status = Y35A_A306_GPU_RO_STOP_BAD_ARGUMENT;
        return out->status;
    }
    if (ctx->rbbm_idle_mask == 0u ||
        ctx->gdsc_pa == 0u || (ctx->gdsc_pa & 3u) != 0u ||
        ctx->rbbm_status_pa == 0u || (ctx->rbbm_status_pa & 3u) != 0u ||
        (ctx->chip_id_pa & 3u) != 0u ||
        (ctx->expected_chip_id & Y35A_A306_GPU_RO_CHIP_ID_FAMILY_MASK) == 0u) {
        out->status = Y35A_A306_GPU_RO_STOP_BAD_ARGUMENT;
        return out->status;
    }

    /* 1. OXILI GDSC power domain. */
    out->stage = Y35A_A306_GPU_RO_STAGE_GDSC;
    rc = y35a_a306_gpu_ro_read_twice(ctx, ctx->gdsc_pa, &out->gdsc, out);
    if (rc != Y35A_A306_GPU_RO_OK) {
        out->status = rc;
        return rc;
    }
    out->gdsc_checked = 1u;
    if (y35a_a306_gpu_ro_gdsc_ready(out->gdsc) == 0u) {
        out->status = Y35A_A306_GPU_RO_POWER_OFF;
        return out->status;
    }

    /* 2. Five OXILI/BIMC CBCR clocks. */
    out->stage = Y35A_A306_GPU_RO_STAGE_CLOCK;
    y35a_a306_gpu_ro_clock_pa(clock_pa);
    for (i = 0u; i < Y35A_A306_GPU_RO_CLOCK_COUNT; ++i) {
        rc = y35a_a306_gpu_ro_read_twice(ctx, clock_pa[i], &out->cbcr[i], out);
        if (rc != Y35A_A306_GPU_RO_OK) {
            out->status = rc;
            return rc;
        }
        out->clocks_checked = i + 1u;
        if (y35a_a306_gpu_ro_clock_running(out->cbcr[i]) == 0u) {
            out->status = Y35A_A306_GPU_RO_CLOCK_OFF;
            return out->status;
        }
        out->clocks_running = i + 1u;
    }

    /* 3. RBBM_STATUS idle. */
    out->stage = Y35A_A306_GPU_RO_STAGE_RBBM;
    rc = y35a_a306_gpu_ro_read_twice(ctx, ctx->rbbm_status_pa, &out->rbbm_status, out);
    if (rc != Y35A_A306_GPU_RO_OK) {
        out->status = rc;
        return rc;
    }
    out->rbbm_checked = 1u;
    out->rbbm_idle = y35a_a306_gpu_ro_rbbm_idle(out->rbbm_status, ctx->rbbm_idle_mask,
                                                ctx->rbbm_idle_value);
    if (out->rbbm_idle == 0u) {
        out->status = Y35A_A306_GPU_RO_RBBM_BUSY;
        return out->status;
    }

    /* 4. CHIPID expected 0x030006xx. Register only when caller opted in. */
    out->stage = Y35A_A306_GPU_RO_STAGE_CHIP;
    if (ctx->chip_id_pa != 0u) {
        rc = y35a_a306_gpu_ro_read_twice(ctx, ctx->chip_id_pa, &out->chip_id, out);
        if (rc != Y35A_A306_GPU_RO_OK) {
            out->status = rc;
            return rc;
        }
        out->chip_id_source = Y35A_A306_GPU_RO_CHIP_SOURCE_REGISTER;
    } else if (ctx->dt_chip_id != 0u) {
        out->chip_id = ctx->dt_chip_id;
        out->chip_id_source = Y35A_A306_GPU_RO_CHIP_SOURCE_DT;
    } else {
        out->status = Y35A_A306_GPU_RO_CHIP_UNVERIFIED;
        return out->status;
    }
    out->chip_id_checked = 1u;
    out->chip_id_match = y35a_a306_gpu_ro_chip_id_match(out->chip_id, ctx->expected_chip_id);
    if (out->chip_id_match == 0u) {
        out->status = Y35A_A306_GPU_RO_CHIP_MISMATCH;
        return out->status;
    }

    /* 5. Integrated CB1/CB2 verification (dual-read anti-mirror). */
    out->stage = Y35A_A306_GPU_RO_STAGE_CB;
    {
        y35a_a306_cb_ro_ctx cbctx;
        y35a_a306_cb_ro_status cbs;
        cbctx.cookie = ctx->cookie;
        cbctx.read32 = ctx->mmio_read32;
        cbctx.probe_s2cr = ctx->probe_s2cr;
        out->cb_called = 1u;
        cbs = y35a_a306_cb_ro_verify(&cbctx, &out->cb);
        out->reads += out->cb.reads;
        switch (cbs) {
        case Y35A_A306_CB_RO_OK:
            out->status = Y35A_A306_GPU_RO_OK;
            break;
        case Y35A_A306_CB_RO_STOP_BAD_ARGUMENT:
            out->status = Y35A_A306_GPU_RO_STOP_BAD_ARGUMENT;
            break;
        case Y35A_A306_CB_RO_STOP_READ_ERROR:
            out->status = Y35A_A306_GPU_RO_STOP_READ_ERROR;
            break;
        case Y35A_A306_CB_RO_STOP_BUS_ABORT:
            out->status = Y35A_A306_GPU_RO_STOP_BUS_ABORT;
            break;
        case Y35A_A306_CB_RO_STOP_READ_MISMATCH:
            out->status = Y35A_A306_GPU_RO_STOP_READ_MISMATCH;
            break;
        case Y35A_A306_CB_RO_STOP_CRITERIA:
        default:
            out->status = Y35A_A306_GPU_RO_CB_STOP;
            break;
        }
    }
    if (out->status == Y35A_A306_GPU_RO_OK) {
        out->stage = Y35A_A306_GPU_RO_STAGE_DONE;
    }
    return out->status;
}

/* Bounded single-line log helpers (no libc, no static data). */
static inline int y35a_a306_gpu_ro_log_str(char *buf, size_t cap, size_t *pos, const char *s)
{
    while (*s != '\0') {
        if (*pos + 1u >= cap) {
            return 0;
        }
        buf[*pos] = *s;
        *pos = *pos + 1u;
        s++;
    }
    return 1;
}

static inline int y35a_a306_gpu_ro_log_hex8(char *buf, size_t cap, size_t *pos, uint32_t v)
{
    int shift;
    for (shift = 28; shift >= 0; shift -= 4) {
        if (*pos + 1u >= cap) {
            return 0;
        }
        buf[*pos] = "0123456789abcdef"[(v >> shift) & 15u];
        *pos = *pos + 1u;
    }
    return 1;
}

static inline int y35a_a306_gpu_ro_log_hex2(char *buf, size_t cap, size_t *pos, uint32_t v)
{
    int shift;
    for (shift = 4; shift >= 0; shift -= 4) {
        if (*pos + 1u >= cap) {
            return 0;
        }
        buf[*pos] = "0123456789abcdef"[(v >> shift) & 15u];
        *pos = *pos + 1u;
    }
    return 1;
}

static inline int y35a_a306_gpu_ro_log_u32(char *buf, size_t cap, size_t *pos, uint32_t v)
{
    char digits[10];
    size_t count = 0u;
    do {
        digits[count] = (char)('0' + (v % 10u));
        count++;
        v /= 10u;
    } while (v != 0u && count < sizeof(digits));
    while (count > 0u) {
        count--;
        if (*pos + 1u >= cap) {
            return 0;
        }
        buf[*pos] = digits[count];
        *pos = *pos + 1u;
    }
    return 1;
}

/*
 * Format one compact line into caller storage:
 *   "A306GPU st=<name> gdsc=<hex8> clk=<n>/5 rbbm=<hex8> chip=<hex8> cb=<name> bits=<hex2> rd=<n>\n"
 * Always <= Y35A_A306_GPU_RO_LINE_CAP - 1 bytes including the LF and NUL.
 * Returns bytes written including LF, excluding NUL; 0 on any failure
 * (NULL line, zero or too small capacity, bad status, unknown result).
 * No partial line is left on failure.
 */
static inline size_t y35a_a306_gpu_ro_line(const y35a_a306_gpu_ro_result *r,
                                           char *line, size_t capacity)
{
    char tmp[Y35A_A306_GPU_RO_LINE_CAP];
    const size_t cap = sizeof(tmp);
    size_t pos = 0u;
    size_t i;
    const char *name;
    const char *cbname;

    if (line == NULL || capacity == 0u) {
        return 0u;
    }
    line[0] = '\0';
    if (r == NULL) {
        return 0u;
    }
    name = y35a_a306_gpu_ro_status_name(r->status);
    cbname = y35a_a306_gpu_ro_cb_status_name(r->cb.status);
    if (name == NULL || cbname == NULL) {
        return 0u;
    }
    if (!y35a_a306_gpu_ro_log_str(tmp, cap, &pos, "A306GPU st=") ||
        !y35a_a306_gpu_ro_log_str(tmp, cap, &pos, name) ||
        !y35a_a306_gpu_ro_log_str(tmp, cap, &pos, " gdsc=") ||
        !y35a_a306_gpu_ro_log_hex8(tmp, cap, &pos, r->gdsc) ||
        !y35a_a306_gpu_ro_log_str(tmp, cap, &pos, " clk=") ||
        !y35a_a306_gpu_ro_log_u32(tmp, cap, &pos, (uint32_t)r->clocks_running) ||
        !y35a_a306_gpu_ro_log_str(tmp, cap, &pos, "/5 rbbm=") ||
        !y35a_a306_gpu_ro_log_hex8(tmp, cap, &pos, r->rbbm_status) ||
        !y35a_a306_gpu_ro_log_str(tmp, cap, &pos, " chip=") ||
        !y35a_a306_gpu_ro_log_hex8(tmp, cap, &pos, r->chip_id) ||
        !y35a_a306_gpu_ro_log_str(tmp, cap, &pos, " cb=") ||
        !y35a_a306_gpu_ro_log_str(tmp, cap, &pos, cbname) ||
        !y35a_a306_gpu_ro_log_str(tmp, cap, &pos, " bits=") ||
        !y35a_a306_gpu_ro_log_hex2(tmp, cap, &pos, r->cb.bits) ||
        !y35a_a306_gpu_ro_log_str(tmp, cap, &pos, " rd=") ||
        !y35a_a306_gpu_ro_log_u32(tmp, cap, &pos, (uint32_t)r->reads)) {
        return 0u;
    }
    if (pos + 2u > cap) {
        return 0u;
    }
    tmp[pos] = '\n';
    pos++;
    tmp[pos] = '\0';
    if (capacity < pos + 1u) {
        return 0u;
    }
    for (i = 0u; i <= pos; ++i) {
        line[i] = tmp[i];
    }
    return pos;
}

#ifdef __cplusplus
}
#endif
#endif /* Y35A_A306_GPU_GCC_RO_V1_H */
