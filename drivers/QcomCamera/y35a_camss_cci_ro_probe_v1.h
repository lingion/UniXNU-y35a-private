/*
 * y35a_camss_cci_ro_probe_v1.h
 *
 * Strictly READ-ONLY identity probe for the MSM8916 CAMSS and CCI blocks,
 * per KIMITK-peripherals-m0-design.md section 1.3 ("摄像头"):
 *   - CAMSS base 0x01b00000: HW_VERSION (0x0000) and IRQ_STATUS (0x0030).
 *   - CCI   base 0x01b0c000: HW_VERSION (0x0000) and IRQ_STATUS0 (0x0040).
 *   - CCI I2C master offsets 0x0 and 0x400 are exposed as pure address
 *     helpers only; no I2C transaction is issued by this header.
 *
 * Address provenance (KIMITK-peripherals-m0-design.md, 2026-12-30):
 *   VERIFIED_ON_PD1502 : none of the addresses below.
 *   UNVERIFIED_ON_PD1502: CAMSS base 0x01b00000, CCI base 0x01b0c000, the
 *                         CCI I2C master offsets 0x0 and 0x400, both window
 *                         sizes, every register offset below, and every
 *                         decoded bit. They come from the MSM8916 generic
 *                         layout / upstream Linux camss and camss-cci register
 *                         maps and are recorded as read until a device sample
 *                         confirms them. Do not treat any as verified.
 *
 * This header defines no write path of any kind: the only callback type is
 * the read-only y35a_camss_cci_mmio_read32_fn. There is deliberately no write
 * callback typedef, no register-write function, no I2C transaction path and
 * no interrupt ack/clear call (IRQ_STATUS is read as a raw word, never
 * cleared). Every register word is read exactly once.
 *
 * Pure header, C11 / C++14 compatible, no STL, no dynamic allocation, no
 * globals with internal state (all state lives in caller-owned structs).
 */
#ifndef Y35A_CAMSS_CCI_RO_PROBE_V1_H
#define Y35A_CAMSS_CCI_RO_PROBE_V1_H

#include <stddef.h>
#include <stdint.h>

#ifdef __cplusplus
extern "C" {
#endif

/* ---- Addresses (all UNVERIFIED_ON_PD1502) ------------------------------ */

#define Y35A_CAMSS_BASE ((uint32_t)0x01b00000u) /* UNVERIFIED_ON_PD1502 */
#define Y35A_CCI_BASE ((uint32_t)0x01b0c000u)   /* UNVERIFIED_ON_PD1502 */

/* Block windows used for bounds checks. */
#define Y35A_CAMSS_WINDOW_SIZE ((uint32_t)0x00010000u) /* UNVERIFIED_ON_PD1502 */
/* PD1502_DT: dtb10.dts qcom,cci@1b0c000 reg = <0x1b0c000 0x1000>. */
#define Y35A_CCI_WINDOW_SIZE ((uint32_t)0x00001000u)

/* CCI two I2C master offsets from Y35A_CCI_BASE. UNVERIFIED_ON_PD1502. */
#define Y35A_CCI_I2C_M0_OFF ((uint32_t)0x000u) /* UNVERIFIED_ON_PD1502 */
#define Y35A_CCI_I2C_M1_OFF ((uint32_t)0x400u) /* UNVERIFIED_ON_PD1502 */
#define Y35A_CCI_I2C_MASTER_COUNT ((uint32_t)2u)

/* ---- Register offsets (all UNVERIFIED_ON_PD1502) ----------------------- */

/* CAMSS block (upstream Linux camss generic layout). */
#define Y35A_CAMSS_HW_VERSION_OFF ((uint32_t)0x0000u) /* UNVERIFIED_ON_PD1502 */
#define Y35A_CAMSS_IRQ_STATUS_OFF ((uint32_t)0x0030u) /* UNVERIFIED_ON_PD1502 */

/* CCI block (upstream Linux camss-cci generic layout). */
#define Y35A_CCI_HW_VERSION_OFF ((uint32_t)0x0000u) /* UNVERIFIED_ON_PD1502 */
#define Y35A_CCI_IRQ_STATUS0_OFF ((uint32_t)0x0040u) /* UNVERIFIED_ON_PD1502 */

/* ---- Error codes ------------------------------------------------------- */

/* Stored in the result `error` field on failure; a nonzero return from the
 * injected callback is stored as is. No callback is invoked once one of
 * these is set. */
#define Y35A_CAMSS_CCI_ERR_NULL ((int)-2201)
#define Y35A_CAMSS_CCI_ERR_BASE ((int)-2202)
#define Y35A_CAMSS_CCI_ERR_OFFSET ((int)-2203)

/* ---- Callback ----------------------------------------------------------- */

/*
 * Strictly read-only 32-bit MMIO read callback. Implementations MUST NOT
 * write, ack, clear or otherwise side-effect the bus. Return 0 on success
 * and store the word in *out_word; any nonzero return is a failure and the
 * output word is then never used. There is deliberately no corresponding
 * write callback in this file.
 */
typedef int (*y35a_camss_cci_mmio_read32_fn)(void *ctx, uint32_t phys_addr,
                                             uint32_t *out_word);

/* Prior evidence only: acquire MUST use an already trusted RAM snapshot and
 * hold the platform power/clock lease until release. It must not map/read the
 * suspect target or enable hardware to obtain this proof. No such PD1502
 * supplier is implemented here: zero-initialised operations always deny.
 * A boot argument, DT resource, mapped VA or plausible ID is not this proof. */
typedef struct {
    uint32_t base, length;
    uint64_t epoch, current_epoch;
    uint8_t lease_held, resource_verified, power_verified, power_on;
    uint8_t cbcr_verified, clocks_on, rcg_verified, rcg_ready;
    uint8_t read_semantics_verified;
} y35a_cam_ro_power_clock_proof_t;

typedef struct {
    void *cookie;
    /* Failure must leave no lease held; success always needs release. */
    int (*acquire)(void *, uint32_t, y35a_cam_ro_power_clock_proof_t *);
    void (*release)(void *);
} y35a_cam_ro_guard_ops_t;

enum {
    Y35A_CAM_RO_GUARD_OK = 0,
    Y35A_CAM_RO_GUARD_NO_PROVIDER = -2410,
    Y35A_CAM_RO_GUARD_RESOURCE = -2411,
    Y35A_CAM_RO_GUARD_POWER = -2412,
    Y35A_CAM_RO_GUARD_CLOCK = -2413,
    Y35A_CAM_RO_GUARD_RCG = -2414,
    Y35A_CAM_RO_GUARD_STALE = -2415,
    Y35A_CAM_RO_GUARD_ACQUIRE = -2416,
    Y35A_CAM_RO_GUARD_READ_CONTRACT = -2417,
    Y35A_CAM_RO_GUARD_RANGE = -2418
};

static inline const char *y35a_cam_ro_guard_reason(int rc)
{
    switch (rc) {
    case Y35A_CAM_RO_GUARD_OK: return "ok";
    case Y35A_CAM_RO_GUARD_NO_PROVIDER: return "no-trusted-power-clock-provider";
    case Y35A_CAM_RO_GUARD_RESOURCE: return "resource-unverified";
    case Y35A_CAM_RO_GUARD_POWER: return "power-domain-unverified-or-off";
    case Y35A_CAM_RO_GUARD_CLOCK: return "cbcr-unverified-or-clock-off";
    case Y35A_CAM_RO_GUARD_RCG: return "rcg-unverified-or-not-ready";
    case Y35A_CAM_RO_GUARD_STALE: return "power-clock-lease-missing-or-stale";
    case Y35A_CAM_RO_GUARD_ACQUIRE: return "power-clock-lease-unavailable";
    case Y35A_CAM_RO_GUARD_READ_CONTRACT: return "register-read-semantics-unverified";
    case Y35A_CAM_RO_GUARD_RANGE: return "proof-address-range-or-alignment";
    default: return "mapping-or-read-callback-failed";
    }
}

static inline int y35a_cam_ro_guard_check(
    const y35a_cam_ro_power_clock_proof_t *p, uint32_t pa)
{
    if (p == NULL) return Y35A_CAM_RO_GUARD_NO_PROVIDER;
    if (p->resource_verified != 1u) return Y35A_CAM_RO_GUARD_RESOURCE;
    if (p->lease_held != 1u || p->epoch == 0u || p->epoch != p->current_epoch)
        return Y35A_CAM_RO_GUARD_STALE;
    if (p->power_verified != 1u || p->power_on != 1u)
        return Y35A_CAM_RO_GUARD_POWER;
    if (p->cbcr_verified != 1u || p->clocks_on != 1u)
        return Y35A_CAM_RO_GUARD_CLOCK;
    if (p->rcg_verified != 1u || p->rcg_ready != 1u)
        return Y35A_CAM_RO_GUARD_RCG;
    if (p->read_semantics_verified != 1u)
        return Y35A_CAM_RO_GUARD_READ_CONTRACT;
    if ((pa & 3u) != 0u || p->length < 4u ||
        p->base > UINT32_MAX - (p->length - 1u) ||
        pa < p->base || pa - p->base > p->length - 4u)
        return Y35A_CAM_RO_GUARD_RANGE;
    return Y35A_CAM_RO_GUARD_OK;
}

/* A successful enter holds a lease across the actual load, not just mapping.
 * Every denied proof releases here; callers release once on the success path. */
static inline int y35a_cam_ro_guard_enter(
    const y35a_cam_ro_guard_ops_t *ops, uint32_t pa)
{
    y35a_cam_ro_power_clock_proof_t proof;
    size_t i;
    int rc;
    if (ops == NULL || ops->acquire == NULL || ops->release == NULL)
        return Y35A_CAM_RO_GUARD_NO_PROVIDER;
    for (i = 0u; i < sizeof(proof); ++i) ((unsigned char *)&proof)[i] = 0u;
    if (ops->acquire(ops->cookie, pa, &proof) != 0)
        return Y35A_CAM_RO_GUARD_ACQUIRE;
    rc = y35a_cam_ro_guard_check(&proof, pa);
    if (rc != 0) ops->release(ops->cookie);
    return rc;
}

static inline int y35a_cam_ro_guard_read32(
    const y35a_cam_ro_guard_ops_t *ops, y35a_camss_cci_mmio_read32_fn read_fn,
    void *cookie, uint32_t pa, uint32_t *out)
{
    uint32_t word = 0u;
    int rc;
    if (out == NULL || read_fn == NULL) return Y35A_CAMSS_CCI_ERR_NULL;
    rc = y35a_cam_ro_guard_enter(ops, pa);
    if (rc != 0) return rc;
    rc = read_fn(cookie, pa, &word);
    ops->release(ops->cookie);
    if (rc == 0) *out = word;
    return rc;
}

/* ---- Raw snapshot ------------------------------------------------------- */

typedef struct {
    uint32_t base;         /* block base actually used */
    uint32_t hw_version;   /* HW_VERSION word, raw */
    uint32_t irq_status;   /* IRQ status word, raw; never cleared */
    uint8_t reads_done;    /* successful reads, 0..2 */
    int error;             /* 0, callback return value, or ERR_* */
    uint32_t failed_addr;
    int ok;                /* 1 only when both reads succeeded */
} y35a_camss_cci_raw_t;

/* ---- Pure helpers (no MMIO) -------------------------------------------- */

/* A 32-bit register offset is acceptable when it is 4-byte aligned, fits in
 * the window, and base + offset cannot overflow 32 bits. */
static inline int y35a_camss_cci_offset_ok(uint32_t base, uint32_t window_size,
                                           uint32_t off)
{
    if (window_size < 4u || off > window_size - 4u)
        return 0;
    if ((off & 3u) != 0u)
        return 0;
    if (base > (uint32_t)(0xffffffffu - off))
        return 0;
    return 1;
}

/* CCI I2C master base address for index 0 or 1. Returns 0 for any other
 * index. Pure arithmetic, no MMIO. */
static inline uint32_t y35a_cci_i2c_master_addr(uint32_t master_index)
{
    if (master_index == 0u)
        return Y35A_CCI_BASE + Y35A_CCI_I2C_M0_OFF;
    if (master_index == 1u)
        return Y35A_CCI_BASE + Y35A_CCI_I2C_M1_OFF;
    return 0u;
}

/* An all-zero or all-ones HW_VERSION word usually means the block is not
 * clocked, not present, or the read is not meaningful. Heuristic only. */
static inline int y35a_camss_cci_hw_version_plausible(uint32_t hw_version)
{
    return hw_version != 0u && hw_version != 0xffffffffu;
}

static inline void y35a_camss_cci_clear(y35a_camss_cci_raw_t *r, uint32_t base, int error)
{
    r->base = base;
    r->hw_version = 0;
    r->irq_status = 0;
    r->reads_done = 0;
    r->error = error;
    r->failed_addr = 0;
    r->ok = 0;
}

/* ---- The only read path ------------------------------------------------ */

/* Reads one 32-bit word at base + off after the offset and base checks.
 * Stops the probe on the first failing read. */
static inline int y35a_camss_cci_read_word(
    y35a_camss_cci_mmio_read32_fn mmio_read32, void *ctx, uint32_t base,
    uint32_t window_size, uint32_t off, uint32_t *field, uint8_t *reads_done,
    int *error, uint32_t *failed_addr)
{
    uint32_t value = 0;
    int rc;
    if (!y35a_camss_cci_offset_ok(base, window_size, off)) {
        *error = Y35A_CAMSS_CCI_ERR_OFFSET;
        *failed_addr = (uint32_t)(base + off);
        return -1;
    }
    rc = mmio_read32(ctx, (uint32_t)(base + off), &value);
    if (rc != 0) {
        *error = rc;
        *failed_addr = (uint32_t)(base + off);
        return -1;
    }
    *field = value;
    ++*reads_done;
    return 0;
}

/* Reads HW_VERSION then IRQ_STATUS for one block. Returns 0 when both reads
 * succeeded (out->ok == 1), -1 on a refused argument or a read failure. */
static inline int y35a_camss_cci_ro_probe_block(
    y35a_camss_cci_mmio_read32_fn mmio_read32, void *ctx, uint32_t base,
    uint32_t window_size, uint32_t hw_off, uint32_t irq_off,
    y35a_camss_cci_raw_t *out)
{
    if (out == NULL)
        return -1;
    y35a_camss_cci_clear(out, base, 0);

    if (mmio_read32 == NULL) {
        out->error = Y35A_CAMSS_CCI_ERR_NULL;
        return -1;
    }
    if (window_size < 4u || base > (uint32_t)(0xffffffffu - (window_size - 1u))) {
        out->error = Y35A_CAMSS_CCI_ERR_BASE;
        return -1;
    }

    if (y35a_camss_cci_read_word(mmio_read32, ctx, base, window_size, hw_off,
                                 &out->hw_version, &out->reads_done, &out->error,
                                 &out->failed_addr) != 0)
        return -1;
    if (y35a_camss_cci_read_word(mmio_read32, ctx, base, window_size, irq_off,
                                 &out->irq_status, &out->reads_done, &out->error,
                                 &out->failed_addr) != 0)
        return -1;
    out->error = 0;
    out->ok = 1;
    return 0;
}

/* CAMSS identity probe: HW_VERSION + IRQ_STATUS. Never writes. */
static inline int y35a_camss_ro_probe(y35a_camss_cci_mmio_read32_fn mmio_read32,
                                      void *ctx, y35a_camss_cci_raw_t *out)
{
    return y35a_camss_cci_ro_probe_block(mmio_read32, ctx, Y35A_CAMSS_BASE,
                                         Y35A_CAMSS_WINDOW_SIZE,
                                         Y35A_CAMSS_HW_VERSION_OFF,
                                         Y35A_CAMSS_IRQ_STATUS_OFF, out);
}

/* CCI identity probe: HW_VERSION + IRQ_STATUS0. Never writes. */
static inline int y35a_cci_ro_probe(y35a_camss_cci_mmio_read32_fn mmio_read32,
                                    void *ctx, y35a_camss_cci_raw_t *out)
{
    return y35a_camss_cci_ro_probe_block(mmio_read32, ctx, Y35A_CCI_BASE,
                                         Y35A_CCI_WINDOW_SIZE,
                                         Y35A_CCI_HW_VERSION_OFF,
                                         Y35A_CCI_IRQ_STATUS0_OFF, out);
}

/* ---- One-line serialization ------------------------------------------- */

typedef struct {
    char *dst;
    size_t cap;
    size_t len;
} y35a_camss_cci_buf_t;

static inline void y35a_camss_cci_put_text(y35a_camss_cci_buf_t *b, const char *s)
{
    while (*s) {
        if (b->len + 1 < b->cap)
            b->dst[b->len] = *s;
        ++b->len;
        ++s;
    }
}

static inline void y35a_camss_cci_put_hex(y35a_camss_cci_buf_t *b, const char *label,
                                          uint32_t v)
{
    static const char hex[] = "0123456789ABCDEF";
    char out[9];
    int i;
    y35a_camss_cci_put_text(b, label);
    for (i = 0; i < 8; ++i)
        out[i] = hex[(v >> (4 * (7 - i))) & 0x0fu];
    out[8] = 0;
    y35a_camss_cci_put_text(b, out);
}

static inline void y35a_camss_cci_put_dec(y35a_camss_cci_buf_t *b, const char *label, int v)
{
    char digits[3 * sizeof(int) + 2];
    size_t i = sizeof(digits) - 1;
    unsigned n = v < 0 ? 0u - (unsigned)v : (unsigned)v;
    digits[i] = 0;
    do {
        digits[--i] = (char)('0' + n % 10u);
        n /= 10u;
    } while (n);
    y35a_camss_cci_put_text(b, label);
    if (v < 0)
        y35a_camss_cci_put_text(b, "-");
    y35a_camss_cci_put_text(b, digits + i);
}

/* Space including NUL for one line. */
enum { Y35A_CAMSS_CCI_LINE_CAP = 96 };

/* Formats one line: "<name> hw=0x........ irq=0x........". A failed read
 * appends " e=<error>@0x<addr>". Returns the required length excluding NUL
 * even when truncated. A null result formats as "<name> invalid". */
static inline size_t y35a_camss_cci_format(char *dst, size_t cap, const char *name,
                                           const y35a_camss_cci_raw_t *r)
{
    y35a_camss_cci_buf_t out = { dst, dst ? cap : 0, 0 };
    y35a_camss_cci_put_text(&out, name ? name : "camss");
    if (r == NULL) {
        y35a_camss_cci_put_text(&out, " invalid");
    } else {
        y35a_camss_cci_put_hex(&out, " hw=0x", r->hw_version);
        y35a_camss_cci_put_hex(&out, " irq=0x", r->irq_status);
        if (!r->ok) {
            y35a_camss_cci_put_text(&out, " e=");
            y35a_camss_cci_put_dec(&out, "", r->error);
            y35a_camss_cci_put_hex(&out, "@0x", r->failed_addr);
        }
    }
    if (out.cap)
        dst[out.len < out.cap ? out.len : out.cap - 1] = 0;
    return out.len;
}

#ifdef __cplusplus
} /* extern "C" */
#endif

#endif /* Y35A_CAMSS_CCI_RO_PROBE_V1_H */
