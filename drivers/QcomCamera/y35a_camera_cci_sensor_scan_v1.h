/*
 * y35a_camera_cci_sensor_scan_v1.h
 *
 * Strictly READ-ONLY chip-ID probe table and state machine for camera
 * sensors on the MSM8916 CCI I2C masters, per KIMITK-peripherals-m0-design.md
 * section 1.3 ("camera"). The CCI block itself (base, two masters, register
 * offsets) lives in y35a_camss_cci_ro_probe_v1.h and is not redefined here.
 *
 * Every sensor address and chip-ID register below is UNVERIFIED_ON_PD1502:
 * they come from public vendor datasheets and upstream Linux drivers, not
 * from a PD1502 device tree or a device sample. This header defines no write
 * path: the only callback is a 16-bit read of a sensor register through the
 * CCI transport, and there is no register-write function, no power-up, no
 * clock enable and no reset.
 *
 * Power and clock gating: if the caller reports the sensor power rail or
 * the CCI clock as not ready, the state machine transitions to SKIPPED and
 * invokes no callback at all. It never attempts to enable anything itself.
 *
 * Pure header, C11 / C++14 compatible, no STL, no dynamic allocation, no
 * globals with internal state (all state lives in caller-owned structs).
 */
#ifndef Y35A_CAMERA_CCI_SENSOR_SCAN_V1_H
#define Y35A_CAMERA_CCI_SENSOR_SCAN_V1_H

#include <stddef.h>
#include <stdint.h>

#include "y35a_camss_cci_ro_probe_v1.h"

#ifdef __cplusplus
extern "C" {
#endif

/* ---- Sensor table (all UNVERIFIED_ON_PD1502) --------------------------- */

/* Position: 0 = rear, 1 = front. */
#define Y35A_CAM_SLOT_REAR 0u
#define Y35A_CAM_SLOT_FRONT 1u

/* Chip-ID width in bytes on CCI. 16-bit reads are the default; a few parts
 * expose an 8-bit ID only, which is read as a single byte into the low half.
 * UNVERIFIED_ON_PD1502. */
#define Y35A_CAM_ID_WIDTH_8 1u
#define Y35A_CAM_ID_WIDTH_16 2u

typedef struct {
    const char *part;    /* sensor part number, for logs */
    uint8_t slot;        /* Y35A_CAM_SLOT_*; UNVERIFIED_ON_PD1502 */
    uint8_t addr7;       /* 7-bit CCI address; UNVERIFIED_ON_PD1502 */
    uint8_t id_reg_hi;   /* chip-ID register, high byte; UNVERIFIED */
    uint8_t id_reg_lo;   /* chip-ID register, low byte; UNVERIFIED */
    uint16_t id_expect;  /* expected ID, 0 means "not pinned"; UNVERIFIED */
    uint16_t id_mask;    /* 0xffff exact, 0xfff0 ignore low nibble */
    uint8_t id_width;    /* Y35A_CAM_ID_WIDTH_* */
} y35a_cam_candidate_t;

/* Common MSM8916-era camera sensors. Addresses and IDs are the usual values
 * from public datasheets; none is confirmed on a PD1502 device. */
static const y35a_cam_candidate_t y35a_cam_candidates[] = {
    /* Rear */
    {"ov13850",  Y35A_CAM_SLOT_REAR,  (uint8_t)0x10, (uint8_t)0x30,
     (uint8_t)0x0A, (uint16_t)0x1385, (uint16_t)0xffff, Y35A_CAM_ID_WIDTH_16},
    {"imx214",   Y35A_CAM_SLOT_REAR,  (uint8_t)0x1A, (uint8_t)0x00,
     (uint8_t)0x16, (uint16_t)0x0214, (uint16_t)0xffff, Y35A_CAM_ID_WIDTH_16},
    {"ov5648",   Y35A_CAM_SLOT_REAR,  (uint8_t)0x36, (uint8_t)0x30,
     (uint8_t)0x0A, (uint16_t)0x5648, (uint16_t)0xffff, Y35A_CAM_ID_WIDTH_16},
    {"s5k3l6",   Y35A_CAM_SLOT_REAR,  (uint8_t)0x20, (uint8_t)0x00,
     (uint8_t)0x00, (uint16_t)0x30C6, (uint16_t)0xffff, Y35A_CAM_ID_WIDTH_16},
    /* Front */
    {"ov5670",   Y35A_CAM_SLOT_FRONT, (uint8_t)0x6C, (uint8_t)0x30,
     (uint8_t)0x0A, (uint16_t)0x5670, (uint16_t)0xffff, Y35A_CAM_ID_WIDTH_16},
    {"ov5645",   Y35A_CAM_SLOT_FRONT, (uint8_t)0x3C, (uint8_t)0x30,
     (uint8_t)0x0A, (uint16_t)0x5645, (uint16_t)0xffff, Y35A_CAM_ID_WIDTH_16},
    {"gc2355",   Y35A_CAM_SLOT_FRONT, (uint8_t)0x42, (uint8_t)0xF0,
     (uint8_t)0xF1, (uint16_t)0x0000, (uint16_t)0x0000, Y35A_CAM_ID_WIDTH_8},
    {"s5k5e2",   Y35A_CAM_SLOT_FRONT, (uint8_t)0x10, (uint8_t)0x00,
     (uint8_t)0x00, (uint16_t)0x0000, (uint16_t)0x0000, Y35A_CAM_ID_WIDTH_16},
};

#define Y35A_CAM_CANDIDATE_COUNT \
    (sizeof(y35a_cam_candidates) / sizeof(y35a_cam_candidates[0]))

/* ---- Error and status codes --------------------------------------------- */

#define Y35A_CAM_ERR_NULL ((int)-2151)
#define Y35A_CAM_ERR_ARG ((int)-2152)
#define Y35A_CAM_ERR_STATE ((int)-2153)

#define Y35A_CAM_ST_IDLE 0u
#define Y35A_CAM_ST_SKIPPED 1u   /* power or clock not ready: no I2C touched */
#define Y35A_CAM_ST_RUNNING 2u   /* scanning candidates */
#define Y35A_CAM_ST_DONE 3u      /* every candidate in range was probed */
#define Y35A_CAM_ST_ERROR 4u     /* refused argument or callback failure */

/* Per-candidate outcome. */
#define Y35A_CAM_RES_ACK 0u
#define Y35A_CAM_RES_ID_MATCH 1u
#define Y35A_CAM_RES_ID_MISMATCH 2u
#define Y35A_CAM_RES_NACK 3u
#define Y35A_CAM_RES_ERROR 4u

/* ---- Callback ----------------------------------------------------------- */

/*
 * Strictly read-only chip-ID read through the CCI transport. `master` is 0
 * or 1 (the two CCI I2C masters), `addr7` is the 7-bit sensor address, and
 * `reg_hi`/`reg_lo` are the two register-address bytes. On success the
 * implementation stores the ID in *out_id (for an 8-bit ID, in the low byte)
 * and returns 0; any nonzero return is a failure. Implementations MUST NOT
 * write to the sensor, enable its clocks, or touch CAMSS/CCI registers.
 */
typedef int (*y35a_cam_cci_read16_fn)(void *ctx, uint8_t master, uint8_t addr7,
                                      uint8_t reg_hi, uint8_t reg_lo,
                                      uint16_t *out_id);

/* ---- Power / clock readiness gate --------------------------------------- */

/* Caller-supplied gate. All three must be nonzero for the scan to run. When
 * any is zero the scan is skipped and no callback is invoked; this header
 * never turns power or clocks on. UNVERIFIED_ON_PD1502. */
typedef struct {
    uint8_t cci_clk_ready;
    uint8_t sensor_power_ready;
    uint8_t camss_ready;
} y35a_cam_ready_t;

/* ---- Scan state machine ------------------------------------------------- */

typedef struct {
    const y35a_cam_candidate_t *cands; /* table in use, not owned */
    size_t count;                      /* entries in the table */
    size_t index;                      /* next candidate to probe */
    uint8_t state;                     /* Y35A_CAM_ST_* */
    uint8_t master;                    /* CCI master, 0 or 1 */
    uint8_t slot_filter;               /* 0xff all, else Y35A_CAM_SLOT_* */
    uint8_t probes_done;               /* callbacks that returned */
    uint8_t matches;                   /* candidates whose ID matched */
    int error;                         /* 0, callback return, or ERR_* */
    uint8_t stopped;                   /* 1 when a callback failed */
} y35a_cam_scan_t;

/* ---- Per-candidate result ----------------------------------------------- */

typedef struct {
    uint8_t slot;
    uint8_t addr7;
    uint8_t reg_hi;
    uint8_t reg_lo;
    uint16_t id_raw;
    uint16_t id_expect;
    uint16_t id_mask;
    uint8_t id_width;
    uint8_t result;   /* Y35A_CAM_RES_* */
    int error;        /* 0 or callback return value */
    const char *part; /* candidate part, may be NULL */
} y35a_cam_scan_result_t;

/* ---- Pure helpers (no CCI) ---------------------------------------------- */

static inline int y35a_cam_ready_ok(const y35a_cam_ready_t *r)
{
    if (r == NULL)
        return 0;
    return r->cci_clk_ready != 0u && r->sensor_power_ready != 0u &&
           r->camss_ready != 0u;
}

static inline int y35a_cam_addr_valid(uint8_t addr7)
{
    return addr7 >= 0x08u && addr7 <= 0x77u;
}

/* A candidate with id_expect == 0 has no pinned ID: an ACK alone is reported
 * as RES_ACK, never as an ID match. Matching always compares raw & mask with
 * expect & mask; a zero mask matches nothing (callers that want "any value"
 * leave id_expect at 0 and accept RES_ACK). */
static inline int y35a_cam_id_match(uint16_t raw, uint16_t expect,
                                    uint16_t mask, uint8_t width)
{
    if (expect == 0u || mask == 0u)
        return 0;
    if (width == Y35A_CAM_ID_WIDTH_8)
        return (uint8_t)(raw & mask) == (uint8_t)(expect & mask);
    return (uint16_t)(raw & mask) == (uint16_t)(expect & mask);
}

/* ---- Init and step ------------------------------------------------------ */

/*
 * Initializes a scan. Returns 0 when ready to scan (state RUNNING or
 * SKIPPED), -1 on a refused argument (state ERROR). `slot_filter` 0xff
 * scans every candidate; `master` must be 0 or 1.
 */
static inline int y35a_cam_scan_init(y35a_cam_scan_t *s,
                                     const y35a_cam_candidate_t *cands,
                                     size_t count, uint8_t master,
                                     uint8_t slot_filter,
                                     const y35a_cam_ready_t *ready)
{
    if (s == NULL)
        return -1;
    s->cands = cands;
    s->count = count;
    s->index = 0;
    s->state = Y35A_CAM_ST_IDLE;
    s->master = master;
    s->slot_filter = slot_filter;
    s->probes_done = 0;
    s->matches = 0;
    s->error = 0;
    s->stopped = 0;

    if (cands == NULL || count == 0u || master > 1u) {
        s->state = Y35A_CAM_ST_ERROR;
        s->error = Y35A_CAM_ERR_ARG;
        return -1;
    }
    if (!y35a_cam_ready_ok(ready)) {
        s->state = Y35A_CAM_ST_SKIPPED;
        s->error = 0;
        return 0;
    }
    s->state = Y35A_CAM_ST_RUNNING;
    return 0;
}

/*
 * Advances the state machine by one candidate. When the scan is RUNNING it
 * probes the next candidate whose slot passes the filter (or finishes the
 * scan). When it is SKIPPED, DONE, ERROR or STOPPED it does nothing.
 * Returns:
 *   0  a candidate was probed and a result was produced (if out != NULL);
 *   1  no candidate was probed this call: the scan moved to DONE (or was
 *      already in a non-RUNNING state), so run() must not count a result;
 *  -1  refused argument, NULL callback, or a callback failure (state ERROR).
 */
static inline int y35a_cam_scan_step(y35a_cam_scan_t *s,
                                     y35a_cam_cci_read16_fn read16,
                                     void *ctx,
                                     y35a_cam_scan_result_t *out)
{
    if (s == NULL)
        return -1;
    if (s->state != Y35A_CAM_ST_RUNNING)
        return (s->state == Y35A_CAM_ST_ERROR) ? -1 : 0;

    while (s->index < s->count) {
        const y35a_cam_candidate_t *c = &s->cands[s->index];
        uint16_t raw = 0;
        int rc;

        ++s->index;
        if (s->slot_filter != 0xffu && c->slot != s->slot_filter)
            continue;
        /* An 8-bit ID is read with the same 16-bit callback; the
         * implementation returns the byte in the low half. */
        if (read16 == NULL) {
            s->state = Y35A_CAM_ST_ERROR;
            s->error = Y35A_CAM_ERR_NULL;
            s->stopped = 1u;
            if (out != NULL) {
                out->slot = c->slot;
                out->addr7 = c->addr7;
                out->reg_hi = c->id_reg_hi;
                out->reg_lo = c->id_reg_lo;
                out->id_raw = 0;
                out->id_expect = c->id_expect;
                out->id_mask = c->id_mask;
                out->id_width = c->id_width;
                out->result = Y35A_CAM_RES_ERROR;
                out->error = Y35A_CAM_ERR_NULL;
                out->part = c->part;
            }
            return -1;
        }

        rc = read16(ctx, s->master, c->addr7, c->id_reg_hi, c->id_reg_lo, &raw);
        if (rc != 0) {
            s->state = Y35A_CAM_ST_ERROR;
            s->error = rc;
            s->stopped = 1u;
            if (out != NULL) {
                out->slot = c->slot;
                out->addr7 = c->addr7;
                out->reg_hi = c->id_reg_hi;
                out->reg_lo = c->id_reg_lo;
                out->id_raw = 0;
                out->id_expect = c->id_expect;
                out->id_mask = c->id_mask;
                out->id_width = c->id_width;
                out->result = Y35A_CAM_RES_NACK;
                out->error = rc;
                out->part = c->part;
            }
            return -1;
        }

        ++s->probes_done;
        if (out != NULL) {
            out->slot = c->slot;
            out->addr7 = c->addr7;
            out->reg_hi = c->id_reg_hi;
            out->reg_lo = c->id_reg_lo;
            out->id_raw = raw;
            out->id_expect = c->id_expect;
            out->id_mask = c->id_mask;
            out->id_width = c->id_width;
            /* No pinned expectation: an ACK is all the probe can claim. */
            if (c->id_expect == 0u)
                out->result = Y35A_CAM_RES_ACK;
            else if (y35a_cam_id_match(raw, c->id_expect, c->id_mask,
                                       c->id_width))
                out->result = Y35A_CAM_RES_ID_MATCH;
            else
                out->result = Y35A_CAM_RES_ID_MISMATCH;
            out->error = 0;
            out->part = c->part;
        }
        if (y35a_cam_id_match(raw, c->id_expect, c->id_mask, c->id_width))
            ++s->matches;
        return 0;
    }

    /* No candidate left: move to DONE. Return 1 to tell run() that no
     * result was produced by this step, so it is not counted. */
    s->state = Y35A_CAM_ST_DONE;
    return 1;
}

/* Runs the state machine to a terminal state, collecting results into
 * `out`. `out` may be NULL to run without collecting; when it is non-NULL,
 * `max_results` caps how many entries are written and further results are
 * dropped. Returns the number of entries written to `out` (>= 0), or -1 on a
 * refused argument (NULL scan, or non-NULL out with max_results == 0). A
 * skipped scan returns 0 results and invokes no callback. A probe that
 * fails (callback error or NULL callback) stops the scan in ERROR and is
 * NOT appended to `out`; the scan state records the failure. */
static inline int y35a_cam_scan_run(y35a_cam_scan_t *s,
                                    y35a_cam_cci_read16_fn read16, void *ctx,
                                    y35a_cam_scan_result_t *out,
                                    size_t max_results)
{
    size_t n = 0;

    if (s == NULL)
        return -1;
    if (out != NULL && max_results == 0u)
        return -1;
    while (s->state == Y35A_CAM_ST_RUNNING) {
        y35a_cam_scan_result_t r;
        int rc = y35a_cam_scan_step(s, read16, ctx, &r);
        if (rc == 1)
            continue; /* terminal transition, no result */
        if (rc != 0)
            break;    /* error: stop */
        if (out != NULL && n < max_results) {
            out[n] = r;
            ++n;
        }
    }
    return (int)n;
}

/* ---- One-line serialization ------------------------------------------- */

typedef struct {
    char *dst;
    size_t cap;
    size_t len;
} y35a_cam_buf_t;

static inline void y35a_cam_put_text(y35a_cam_buf_t *b, const char *s)
{
    while (*s) {
        if (b->len + 1 < b->cap)
            b->dst[b->len] = *s;
        ++b->len;
        ++s;
    }
}

static inline void y35a_cam_put_hex16(y35a_cam_buf_t *b, const char *label,
                                      uint16_t v)
{
    static const char hex[] = "0123456789ABCDEF";
    char out[5];
    int i;
    for (i = 0; i < 4; ++i)
        out[i] = hex[(v >> (4 * (3 - i))) & 0x0fu];
    out[4] = 0;
    y35a_cam_put_text(b, label);
    y35a_cam_put_text(b, out);
}

static inline void y35a_cam_put_hex8(y35a_cam_buf_t *b, const char *label,
                                     uint8_t v)
{
    static const char hex[] = "0123456789ABCDEF";
    char out[3];
    out[0] = hex[(v >> 4) & 0x0fu];
    out[1] = hex[v & 0x0fu];
    out[2] = 0;
    y35a_cam_put_text(b, label);
    y35a_cam_put_text(b, out);
}

static inline void y35a_cam_put_dec(y35a_cam_buf_t *b, const char *label, int v)
{
    char digits[3 * sizeof(int) + 2];
    size_t i = sizeof(digits) - 1;
    unsigned n = v < 0 ? 0u - (unsigned)v : (unsigned)v;
    digits[i] = 0;
    do {
        digits[--i] = (char)('0' + n % 10u);
        n /= 10u;
    } while (n);
    y35a_cam_put_text(b, label);
    if (v < 0)
        y35a_cam_put_text(b, "-");
    y35a_cam_put_text(b, digits + i);
}

/* Space including NUL for one line. */
enum { Y35A_CAM_LINE_CAP = 128 };

/* Formats one line: "cci<master> <part> a=0x.. id=0x.... res=<n>". A failed
 * probe appends " e=<error>". A null result formats as "cci invalid". */
static inline size_t y35a_cam_format(char *dst, size_t cap, uint8_t master,
                                     const y35a_cam_scan_result_t *r)
{
    y35a_cam_buf_t out = { dst, dst ? cap : 0, 0 };

    if (r == NULL) {
        y35a_cam_put_text(&out, "cci invalid");
    } else {
        y35a_cam_put_text(&out, "cci");
        y35a_cam_put_dec(&out, "", (int)master);
        y35a_cam_put_text(&out, " ");
        y35a_cam_put_text(&out, r->part ? r->part : "cam");
        y35a_cam_put_hex8(&out, " a=0x", r->addr7);
        y35a_cam_put_hex16(&out, " id=0x", r->id_raw);
        y35a_cam_put_dec(&out, " res=", (int)r->result);
        if (r->result == Y35A_CAM_RES_ERROR || r->result == Y35A_CAM_RES_NACK)
            y35a_cam_put_dec(&out, " e=", r->error);
    }
    if (out.cap)
        dst[out.len < out.cap ? out.len : out.cap - 1] = 0;
    return out.len;
}

#ifdef __cplusplus
} /* extern "C" */
#endif

#endif /* Y35A_CAMERA_CCI_SENSOR_SCAN_V1_H */
