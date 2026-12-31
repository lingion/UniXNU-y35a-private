/*
 * y35a_camera_isp_config_core_v1.h
 *
 * Pure-memory camera configuration core for the MSM8916 CAMSS path:
 * front / rear preview / photo mode descriptors, RAW8 / RAW10 / YUV422
 * format checks, CSI-2 lane count 1..4, MCLK / PCLK bound checks,
 * aligned pitch and overflow-safe frame-buffer arithmetic, NV12 / 420f
 * two-plane offset validation, and the refuse-to-start gate for a
 * capture whose real sensor has not been identified.
 *
 * This header touches no memory-mapped register, allocates nothing, and
 * has no write path of any kind: every function is pure arithmetic on
 * caller-owned structs. No register address and no register value is
 * defined here; sensor register programming is out of scope.
 *
 * Every hardware limit in this file (lane count, MCLK / PCLK bounds,
 * per-lane bit rate, alignment, frame cap) is UNVERIFIED_ON_PD1502: it
 * comes from the MSM8916 generic layout and public sensor datasheets,
 * not from a PD1502 device tree or a device sample. Do not treat any as
 * verified.
 *
 * Pure header, C11 / C++14 compatible, no STL, no dynamic allocation,
 * no globals with internal state (all state lives in caller-owned
 * structs).
 */
#ifndef Y35A_CAMERA_ISP_CONFIG_CORE_V1_H
#define Y35A_CAMERA_ISP_CONFIG_CORE_V1_H

#include <stddef.h>
#include <stdint.h>

#ifdef __cplusplus
extern "C" {
#endif

/* ---- Slot and purpose --------------------------------------------------- */

/* Same values as Y35A_CAM_SLOT_REAR / Y35A_CAM_SLOT_FRONT in
 * y35a_camera_cci_sensor_scan_v1.h; kept local so this core does not
 * depend on the CCI scan header. */
#define Y35A_ISP_SLOT_REAR 0u
#define Y35A_ISP_SLOT_FRONT 1u

#define Y35A_ISP_PURPOSE_PREVIEW 0u
#define Y35A_ISP_PURPOSE_PHOTO 1u

/* ---- Pixel formats ------------------------------------------------------ */

/* Sensor-side formats on the CSI-2 link. 0 is invalid so that a
 * zero-initialized descriptor is refused. */
#define Y35A_ISP_FMT_RAW8 1u
#define Y35A_ISP_FMT_RAW10 2u
#define Y35A_ISP_FMT_YUV422 3u

/* ISP output formats. Both are two-plane semi-planar: plane 0 is luma at
 * offset 0, plane 1 is interleaved chroma. NV12 has a fixed layout;
 * 420f is the flexible variant that allows padding between the planes
 * and larger strides. Three-plane planar layouts are not modelled. */
#define Y35A_ISP_OUT_NV12 1u
#define Y35A_ISP_OUT_420F 2u

/* ---- Hardware limits (all UNVERIFIED_ON_PD1502) ------------------------- */

#define Y35A_ISP_LANE_MIN 1u /* UNVERIFIED_ON_PD1502 */
#define Y35A_ISP_LANE_MAX 4u /* UNVERIFIED_ON_PD1502 */

/* Default row pitch alignment in bytes; must be a power of two. */
#define Y35A_ISP_PITCH_ALIGN_DEFAULT 64u /* UNVERIFIED_ON_PD1502 */

/* ---- Error codes -------------------------------------------------------- */

#define Y35A_ISP_OK 0
#define Y35A_ISP_ERR_NULL ((int)-2301)
#define Y35A_ISP_ERR_DIM ((int)-2302)
#define Y35A_ISP_ERR_FMT ((int)-2303)
#define Y35A_ISP_ERR_LANE ((int)-2304)
#define Y35A_ISP_ERR_MCLK ((int)-2305)
#define Y35A_ISP_ERR_PCLK ((int)-2306)
#define Y35A_ISP_ERR_RATE ((int)-2307)
#define Y35A_ISP_ERR_LIMITS ((int)-2308)
#define Y35A_ISP_ERR_OVERFLOW ((int)-2309)
#define Y35A_ISP_ERR_SIZE ((int)-2310)
#define Y35A_ISP_ERR_LAYOUT ((int)-2311)
#define Y35A_ISP_ERR_GATE ((int)-2312)

/* ---- Refuse-to-start gate codes ----------------------------------------- */

#define Y35A_ISP_GATE_OK 0u
#define Y35A_ISP_GATE_NULL 1u
#define Y35A_ISP_GATE_NO_SENSOR 2u
#define Y35A_ISP_GATE_NO_POWER 3u
#define Y35A_ISP_GATE_NO_CCI_CLK 4u
#define Y35A_ISP_GATE_NO_CAMSS 5u
#define Y35A_ISP_GATE_DT_UNVERIFIED 6u
#define Y35A_ISP_GATE_MODE_UNVERIFIED 7u

/* ---- Mode descriptor ---------------------------------------------------- */

typedef struct {
    const char *name;    /* log label, not owned */
    uint8_t slot;        /* Y35A_ISP_SLOT_* */
    uint8_t purpose;     /* Y35A_ISP_PURPOSE_* */
    uint32_t width;      /* active pixels */
    uint32_t height;     /* active lines */
    uint8_t fmt;         /* Y35A_ISP_FMT_* */
    uint8_t lanes;       /* CSI-2 data lanes, 1..4 */
    uint8_t out_fmt;     /* Y35A_ISP_OUT_* */
    uint8_t verified;    /* 1 only after a PD1502 device check */
    uint32_t mclk_hz;    /* sensor master clock requested */
    uint32_t pclk_hz;    /* pixel clock requested, pixels per second */
} y35a_isp_mode_t;

/* ---- Hardware limits ---------------------------------------------------- */

typedef struct {
    uint32_t max_width;         /* UNVERIFIED_ON_PD1502 */
    uint32_t max_height;        /* UNVERIFIED_ON_PD1502 */
    uint32_t mclk_min_hz;       /* UNVERIFIED_ON_PD1502 */
    uint32_t mclk_max_hz;       /* UNVERIFIED_ON_PD1502 */
    uint32_t pclk_min_hz;       /* UNVERIFIED_ON_PD1502 */
    uint32_t pclk_max_hz;       /* UNVERIFIED_ON_PD1502 */
    uint32_t pitch_align;       /* bytes, power of two */
    uint64_t max_lane_rate_bps; /* bits/s per lane, 0 = unchecked */
    uint64_t max_frame_bytes;   /* cap on pitch * height */
} y35a_isp_limits_t;

/* Default bounds used by the host tests and by a caller that has no
 * PD1502-specific numbers yet. Every value is UNVERIFIED_ON_PD1502. */
static const y35a_isp_limits_t y35a_isp_limits_default = {
    4096u,      /* max_width, UNVERIFIED_ON_PD1502 */
    3072u,      /* max_height, UNVERIFIED_ON_PD1502 */
    6000000u,   /* mclk_min_hz, UNVERIFIED_ON_PD1502 */
    27000000u,  /* mclk_max_hz, UNVERIFIED_ON_PD1502 */
    1000000u,   /* pclk_min_hz, UNVERIFIED_ON_PD1502 */
    400000000u, /* pclk_max_hz, UNVERIFIED_ON_PD1502 */
    Y35A_ISP_PITCH_ALIGN_DEFAULT,
    1500000000ull,            /* max_lane_rate_bps, UNVERIFIED_ON_PD1502 */
    64ull * 1024ull * 1024ull /* max_frame_bytes, UNVERIFIED_ON_PD1502 */
};

/* ---- Refuse-to-start gate ----------------------------------------------- */

/*
 * Caller-supplied evidence that a real sensor is attached. Every flag
 * must be nonzero for a capture to start. The core never enables power,
 * clocks or the sensor itself, and an all-zero gate refuses everything.
 *
 * dt_verified is the caller's attestation that the selected mode's lane,
 * clock and alignment values were confirmed on PD1502. mode->verified is
 * the descriptor's own provenance marker. Both must be nonzero: the core
 * refuses to start any descriptor still marked unverified.
 */
typedef struct {
    uint8_t sensor_identified;  /* RO chip-ID scan matched a known part */
    uint8_t sensor_power_ready; /* caller reports the sensor rail is up */
    uint8_t cci_clock_ready;    /* caller reports the CCI clock is running */
    uint8_t camss_identified;   /* CAMSS HW_VERSION read plausibly */
    uint8_t dt_verified;        /* mode values confirmed on PD1502 */
} y35a_isp_ready_t;

/* ---- Reports and layouts ------------------------------------------------ */

typedef struct {
    int error;              /* Y35A_ISP_OK or Y35A_ISP_ERR_* */
    uint8_t ok;             /* 1 when every check passed */
    uint8_t verified;       /* copy of mode->verified */
    uint8_t fmt;            /* copy of mode->fmt */
    uint8_t lanes;          /* copy of mode->lanes */
    uint8_t out_fmt;        /* copy of mode->out_fmt */
    uint32_t width;
    uint32_t height;
    uint32_t mclk_hz;
    uint32_t pclk_hz;
    uint64_t row_bytes;     /* packed row bytes, before alignment */
    uint64_t pitch;         /* aligned row pitch */
    uint64_t frame_bytes;   /* pitch * height */
    uint64_t lane_rate_bps; /* pclk * bpp / lanes, rounded up */
} y35a_isp_mode_report_t;

typedef struct {
    uint8_t out_fmt;      /* Y35A_ISP_OUT_* */
    uint32_t y_stride;    /* bytes per luma row, plane 0 at offset 0 */
    uint32_t uv_stride;   /* bytes per chroma row */
    uint64_t uv_off;      /* byte offset of the chroma plane */
    uint64_t uv_size;     /* bytes in the chroma plane */
    uint64_t total_size;  /* bytes the buffer must provide */
} y35a_isp_out_layout_t;

typedef struct {
    int error;                  /* Y35A_ISP_OK or Y35A_ISP_ERR_* */
    uint8_t gate;               /* Y35A_ISP_GATE_* */
    uint8_t ok;                 /* 1 only when the gate and all checks passed */
    const char *name;           /* mode name, not owned */
    y35a_isp_mode_report_t mode;
    y35a_isp_out_layout_t layout;
} y35a_isp_plan_t;

/* ---- Pure arithmetic helpers (no hardware) ------------------------------ */

/* Bits per pixel for a sensor-side format; 0 for an invalid format. */
static inline uint8_t y35a_isp_fmt_bpp(uint8_t fmt)
{
    if (fmt == Y35A_ISP_FMT_RAW8)
        return 8u;
    if (fmt == Y35A_ISP_FMT_RAW10)
        return 10u;
    if (fmt == Y35A_ISP_FMT_YUV422)
        return 16u;
    return 0u;
}

/* Packed bytes in one source row, before alignment. RAW10 packs four
 * pixels into five bytes: ceil(width * 10 / 8). Returns 0 for an invalid
 * format or a zero width. */
static inline uint64_t y35a_isp_row_bytes(uint32_t width, uint8_t fmt)
{
    if (width == 0u)
        return 0u;
    if (fmt == Y35A_ISP_FMT_RAW8)
        return (uint64_t)width;
    if (fmt == Y35A_ISP_FMT_RAW10)
        return ((uint64_t)width * 10u + 7u) / 8u;
    if (fmt == Y35A_ISP_FMT_YUV422)
        return (uint64_t)width * 2u;
    return 0u;
}

/* Rounds v up to the next multiple of align. align must be a power of
 * two. Returns 0 and stores the result, or -1 on a NULL out, an invalid
 * align, or an overflow. */
static inline int y35a_isp_align_up(uint64_t v, uint32_t align,
                                    uint64_t *out)
{
    uint64_t mask;
    if (out == NULL || align == 0u || (align & (align - 1u)) != 0u)
        return -1;
    mask = (uint64_t)align - 1u;
    if (v > UINT64_MAX - mask)
        return -1;
    *out = (v + mask) & ~mask;
    return 0;
}

/* Overflow-safe multiply: returns -1 when a * b does not fit in 64 bits. */
static inline int y35a_isp_mul_u64(uint64_t a, uint64_t b, uint64_t *out)
{
    if (out == NULL)
        return -1;
    if (a != 0u && b > UINT64_MAX / a)
        return -1;
    *out = a * b;
    return 0;
}

/* Overflow-safe add: returns -1 when a + b does not fit in 64 bits. */
static inline int y35a_isp_add_u64(uint64_t a, uint64_t b, uint64_t *out)
{
    if (out == NULL)
        return -1;
    if (b > UINT64_MAX - a)
        return -1;
    *out = a + b;
    return 0;
}

/* 1 when the limits struct is internally consistent. */
static inline int y35a_isp_limits_ok(const y35a_isp_limits_t *lim)
{
    if (lim == NULL)
        return 0;
    if (lim->pitch_align == 0u ||
        (lim->pitch_align & (lim->pitch_align - 1u)) != 0u)
        return 0;
    if (lim->max_width == 0u || lim->max_height == 0u)
        return 0;
    if (lim->mclk_min_hz == 0u || lim->mclk_min_hz > lim->mclk_max_hz)
        return 0;
    if (lim->pclk_min_hz == 0u || lim->pclk_min_hz > lim->pclk_max_hz)
        return 0;
    if (lim->max_frame_bytes == 0u)
        return 0;
    return 1;
}

static inline void y35a_isp_mode_report_clear(y35a_isp_mode_report_t *r)
{
    r->error = Y35A_ISP_OK;
    r->ok = 0u;
    r->verified = 0u;
    r->fmt = 0u;
    r->lanes = 0u;
    r->out_fmt = 0u;
    r->width = 0u;
    r->height = 0u;
    r->mclk_hz = 0u;
    r->pclk_hz = 0u;
    r->row_bytes = 0u;
    r->pitch = 0u;
    r->frame_bytes = 0u;
    r->lane_rate_bps = 0u;
}

static inline void y35a_isp_out_layout_clear(y35a_isp_out_layout_t *l)
{
    l->out_fmt = 0u;
    l->y_stride = 0u;
    l->uv_stride = 0u;
    l->uv_off = 0u;
    l->uv_size = 0u;
    l->total_size = 0u;
}

/* ---- Mode validation ---------------------------------------------------- */

/*
 * Validates one descriptor against the limits. Checks, in order: limits
 * sanity, even nonzero dimensions within bounds, format, lane count
 * 1..4, MCLK bounds, PCLK bounds, packed row bytes, aligned pitch,
 * overflow-safe frame bytes within the cap, and the per-lane bit rate
 * (skipped when max_lane_rate_bps is 0). Returns 0 with out->ok == 1, or
 * -1 with out->error set to the first failing check.
 */
static inline int y35a_isp_validate_mode(const y35a_isp_mode_t *m,
                                         const y35a_isp_limits_t *lim,
                                         y35a_isp_mode_report_t *out)
{
    uint64_t row, pitch, frame, bits, rate;

    if (out == NULL)
        return -1;
    y35a_isp_mode_report_clear(out);
    if (m == NULL || lim == NULL) {
        out->error = Y35A_ISP_ERR_NULL;
        return -1;
    }
    out->verified = m->verified;
    out->fmt = m->fmt;
    out->lanes = m->lanes;
    out->out_fmt = m->out_fmt;
    out->width = m->width;
    out->height = m->height;
    out->mclk_hz = m->mclk_hz;
    out->pclk_hz = m->pclk_hz;

    if (!y35a_isp_limits_ok(lim)) {
        out->error = Y35A_ISP_ERR_LIMITS;
        return -1;
    }
    if (m->width == 0u || m->height == 0u ||
        (m->width & 1u) != 0u || (m->height & 1u) != 0u ||
        m->width > lim->max_width || m->height > lim->max_height) {
        out->error = Y35A_ISP_ERR_DIM;
        return -1;
    }
    if (y35a_isp_fmt_bpp(m->fmt) == 0u ||
        (m->out_fmt != Y35A_ISP_OUT_NV12 &&
         m->out_fmt != Y35A_ISP_OUT_420F)) {
        out->error = Y35A_ISP_ERR_FMT;
        return -1;
    }
    if (m->lanes < Y35A_ISP_LANE_MIN || m->lanes > Y35A_ISP_LANE_MAX) {
        out->error = Y35A_ISP_ERR_LANE;
        return -1;
    }
    if (m->mclk_hz < lim->mclk_min_hz || m->mclk_hz > lim->mclk_max_hz) {
        out->error = Y35A_ISP_ERR_MCLK;
        return -1;
    }
    if (m->pclk_hz < lim->pclk_min_hz || m->pclk_hz > lim->pclk_max_hz) {
        out->error = Y35A_ISP_ERR_PCLK;
        return -1;
    }

    row = y35a_isp_row_bytes(m->width, m->fmt);
    if (row == 0u || y35a_isp_align_up(row, lim->pitch_align, &pitch) != 0) {
        out->error = Y35A_ISP_ERR_OVERFLOW;
        return -1;
    }
    if (y35a_isp_mul_u64(pitch, (uint64_t)m->height, &frame) != 0) {
        out->error = Y35A_ISP_ERR_OVERFLOW;
        return -1;
    }
    if (frame > lim->max_frame_bytes) {
        out->error = Y35A_ISP_ERR_SIZE;
        return -1;
    }

    bits = (uint64_t)m->pclk_hz * (uint64_t)y35a_isp_fmt_bpp(m->fmt);
    rate = (bits + (uint64_t)m->lanes - 1u) / (uint64_t)m->lanes;
    if (lim->max_lane_rate_bps != 0u && rate > lim->max_lane_rate_bps) {
        out->error = Y35A_ISP_ERR_RATE;
        return -1;
    }

    out->row_bytes = row;
    out->pitch = pitch;
    out->frame_bytes = frame;
    out->lane_rate_bps = rate;
    out->ok = 1u;
    return 0;
}

/* ---- Output plane layout ------------------------------------------------ */

/*
 * Builds the minimal two-plane layout for the mode's output format:
 * luma at offset 0 with stride align_up(width, align), chroma right after
 * it with the same stride and height / 2 rows. Both NV12 and 420f get the
 * same minimal layout; 420f additionally accepts padded layouts in
 * y35a_isp_out_layout_validate(). Returns 0, or -1 on a NULL argument,
 * an invalid format, odd or zero dimensions, or an overflow.
 */
static inline int y35a_isp_out_layout_compute(const y35a_isp_mode_t *m,
                                              uint32_t align,
                                              y35a_isp_out_layout_t *out)
{
    uint64_t ys, y_size, uv_size, total;

    if (out == NULL)
        return -1;
    y35a_isp_out_layout_clear(out);
    if (m == NULL)
        return -1;
    if (m->out_fmt != Y35A_ISP_OUT_NV12 && m->out_fmt != Y35A_ISP_OUT_420F)
        return -1;
    if (m->width == 0u || m->height == 0u ||
        (m->width & 1u) != 0u || (m->height & 1u) != 0u)
        return -1;
    if (y35a_isp_align_up((uint64_t)m->width, align, &ys) != 0)
        return -1;
    if (ys > 0xffffffffu)
        return -1;
    if (y35a_isp_mul_u64(ys, (uint64_t)m->height, &y_size) != 0)
        return -1;
    if (y35a_isp_mul_u64(ys, (uint64_t)(m->height / 2u), &uv_size) != 0)
        return -1;
    if (y35a_isp_add_u64(y_size, uv_size, &total) != 0)
        return -1;

    out->out_fmt = m->out_fmt;
    out->y_stride = (uint32_t)ys;
    out->uv_stride = (uint32_t)ys;
    out->uv_off = y_size;
    out->uv_size = uv_size;
    out->total_size = total;
    return 0;
}

/*
 * Validates a caller-supplied two-plane layout against the mode. Both
 * formats require: y_stride >= align_up(width, align) and aligned; the
 * chroma plane starts at or after the end of the luma plane and is
 * aligned; uv_stride >= y_stride and aligned; uv_size covers
 * uv_stride * height / 2; total_size covers uv_off + uv_size. NV12 is
 * stricter: uv_off == luma size, uv_stride == y_stride and uv_size ==
 * uv_stride * height / 2. Returns Y35A_ISP_OK or the first error code.
 */
static inline int y35a_isp_out_layout_validate(
    const y35a_isp_mode_t *m, uint32_t align,
    const y35a_isp_out_layout_t *lay)
{
    uint64_t min_y, y_size, uv_need, end;

    if (m == NULL || lay == NULL)
        return Y35A_ISP_ERR_NULL;
    if (lay->out_fmt != m->out_fmt)
        return Y35A_ISP_ERR_FMT;
    if (m->width == 0u || m->height == 0u ||
        (m->width & 1u) != 0u || (m->height & 1u) != 0u)
        return Y35A_ISP_ERR_DIM;
    if (align == 0u || (align & (align - 1u)) != 0u)
        return Y35A_ISP_ERR_LAYOUT;
    if (y35a_isp_align_up((uint64_t)m->width, align, &min_y) != 0)
        return Y35A_ISP_ERR_OVERFLOW;
    if (lay->y_stride == 0u || (uint64_t)lay->y_stride < min_y ||
        (lay->y_stride % align) != 0u)
        return Y35A_ISP_ERR_LAYOUT;
    if (y35a_isp_mul_u64((uint64_t)lay->y_stride, (uint64_t)m->height,
                         &y_size) != 0)
        return Y35A_ISP_ERR_OVERFLOW;
    if (lay->uv_off < y_size || (lay->uv_off % align) != 0u)
        return Y35A_ISP_ERR_LAYOUT;
    if (lay->uv_stride == 0u || lay->uv_stride < lay->y_stride ||
        (lay->uv_stride % align) != 0u)
        return Y35A_ISP_ERR_LAYOUT;
    if (y35a_isp_mul_u64((uint64_t)lay->uv_stride,
                         (uint64_t)(m->height / 2u), &uv_need) != 0)
        return Y35A_ISP_ERR_OVERFLOW;
    if (lay->uv_size < uv_need)
        return Y35A_ISP_ERR_LAYOUT;
    if (y35a_isp_add_u64(lay->uv_off, lay->uv_size, &end) != 0)
        return Y35A_ISP_ERR_OVERFLOW;
    if (lay->total_size < end)
        return Y35A_ISP_ERR_LAYOUT;
    if (lay->out_fmt == Y35A_ISP_OUT_NV12) {
        if (lay->uv_off != y_size || lay->uv_stride != lay->y_stride ||
            lay->uv_size != uv_need)
            return Y35A_ISP_ERR_LAYOUT;
    }
    return Y35A_ISP_OK;
}

/* ---- Start gate and full plan ------------------------------------------- */

/* Returns Y35A_ISP_GATE_OK only when a real sensor has been identified,
 * its rail and the CCI clock are up, CAMSS answered, the caller attests
 * PD1502 verification, and the descriptor itself is marked verified. */
static inline int y35a_isp_start_gate(const y35a_isp_ready_t *ready,
                                      const y35a_isp_mode_t *mode)
{
    if (ready == NULL || mode == NULL)
        return Y35A_ISP_GATE_NULL;
    if (!ready->sensor_identified)
        return Y35A_ISP_GATE_NO_SENSOR;
    if (!ready->sensor_power_ready)
        return Y35A_ISP_GATE_NO_POWER;
    if (!ready->cci_clock_ready)
        return Y35A_ISP_GATE_NO_CCI_CLK;
    if (!ready->camss_identified)
        return Y35A_ISP_GATE_NO_CAMSS;
    if (!ready->dt_verified)
        return Y35A_ISP_GATE_DT_UNVERIFIED;
    if (mode->verified == 0u)
        return Y35A_ISP_GATE_MODE_UNVERIFIED;
    return Y35A_ISP_GATE_OK;
}

/*
 * Full plan: gate first, then mode validation, then the minimal output
 * layout. Returns 0 with out->ok == 1 only when every stage passed. On
 * failure returns -1 and stores the stage result in out->gate and the
 * first error code in out->error.
 */
static inline int y35a_isp_plan(const y35a_isp_mode_t *m,
                                const y35a_isp_limits_t *lim,
                                const y35a_isp_ready_t *ready,
                                y35a_isp_plan_t *out)
{
    if (out == NULL)
        return -1;
    out->error = Y35A_ISP_OK;
    out->gate = Y35A_ISP_GATE_NULL;
    out->ok = 0u;
    out->name = NULL;
    y35a_isp_mode_report_clear(&out->mode);
    y35a_isp_out_layout_clear(&out->layout);

    if (m == NULL || lim == NULL || ready == NULL) {
        out->error = Y35A_ISP_ERR_NULL;
        return -1;
    }
    out->name = m->name;
    out->gate = (uint8_t)y35a_isp_start_gate(ready, m);
    if (out->gate != Y35A_ISP_GATE_OK) {
        /* Keep the descriptor fields visible for logs even though the
         * plan was refused. */
        out->mode.verified = m->verified;
        out->mode.fmt = m->fmt;
        out->mode.lanes = m->lanes;
        out->mode.out_fmt = m->out_fmt;
        out->mode.width = m->width;
        out->mode.height = m->height;
        out->mode.mclk_hz = m->mclk_hz;
        out->mode.pclk_hz = m->pclk_hz;
        out->error = Y35A_ISP_ERR_GATE;
        return -1;
    }
    if (y35a_isp_validate_mode(m, lim, &out->mode) != 0) {
        out->error = out->mode.error;
        return -1;
    }
    if (y35a_isp_out_layout_compute(m, lim->pitch_align,
                                    &out->layout) != 0) {
        out->error = Y35A_ISP_ERR_LAYOUT;
        return -1;
    }
    out->ok = 1u;
    return 0;
}

/* ---- Mode table (all UNVERIFIED_ON_PD1502) ------------------------------ */

/* Front / rear preview / photo descriptors. Every lane count, clock and
 * limit below is UNVERIFIED_ON_PD1502 and verified is 0 for every entry:
 * the values are the usual public-datasheet figures for MSM8916-era
 * sensors, not readings from a PD1502 device tree or a device sample. */
static const y35a_isp_mode_t y35a_isp_modes[] = {
    /* name, slot, purpose, width, height, fmt, lanes, out, verified,
     * mclk_hz, pclk_hz */
    {"rear_preview_1080p", Y35A_ISP_SLOT_REAR, Y35A_ISP_PURPOSE_PREVIEW,
     1920u, 1080u, Y35A_ISP_FMT_RAW10, 4u, Y35A_ISP_OUT_NV12, 0u,
     24000000u, 74250000u},
    {"rear_photo_4x3", Y35A_ISP_SLOT_REAR, Y35A_ISP_PURPOSE_PHOTO,
     4000u, 3000u, Y35A_ISP_FMT_RAW10, 4u, Y35A_ISP_OUT_NV12, 0u,
     24000000u, 240000000u},
    {"rear_preview_yuv422", Y35A_ISP_SLOT_REAR, Y35A_ISP_PURPOSE_PREVIEW,
     640u, 480u, Y35A_ISP_FMT_YUV422, 1u, Y35A_ISP_OUT_420F, 0u,
     24000000u, 12600000u},
    {"rear_preview_raw8", Y35A_ISP_SLOT_REAR, Y35A_ISP_PURPOSE_PREVIEW,
     320u, 240u, Y35A_ISP_FMT_RAW8, 1u, Y35A_ISP_OUT_420F, 0u,
     24000000u, 6000000u},
    {"front_preview_720p", Y35A_ISP_SLOT_FRONT, Y35A_ISP_PURPOSE_PREVIEW,
     1280u, 720u, Y35A_ISP_FMT_RAW10, 2u, Y35A_ISP_OUT_NV12, 0u,
     24000000u, 37125000u},
    {"front_photo_4x3", Y35A_ISP_SLOT_FRONT, Y35A_ISP_PURPOSE_PHOTO,
     2592u, 1944u, Y35A_ISP_FMT_RAW10, 2u, Y35A_ISP_OUT_NV12, 0u,
     24000000u, 100000000u},
};

#define Y35A_ISP_MODE_COUNT \
    (sizeof(y35a_isp_modes) / sizeof(y35a_isp_modes[0]))

static inline size_t y35a_isp_mode_count(void)
{
    return Y35A_ISP_MODE_COUNT;
}

/* Descriptor at index i, or NULL when i is out of range. */
static inline const y35a_isp_mode_t *y35a_isp_mode_at(size_t i)
{
    if (i >= Y35A_ISP_MODE_COUNT)
        return NULL;
    return &y35a_isp_modes[i];
}

/* ---- One-line serialization -------------------------------------------- */

typedef struct {
    char *dst;
    size_t cap;
    size_t len;
} y35a_isp_buf_t;

static inline void y35a_isp_put_text(y35a_isp_buf_t *b, const char *s)
{
    while (*s) {
        if (b->len + 1 < b->cap)
            b->dst[b->len] = *s;
        ++b->len;
        ++s;
    }
}

static inline void y35a_isp_put_u64(y35a_isp_buf_t *b, const char *label,
                                    uint64_t v)
{
    char digits[24];
    size_t i = sizeof(digits) - 1;
    digits[i] = 0;
    do {
        digits[--i] = (char)('0' + (v % 10u));
        v /= 10u;
    } while (v);
    y35a_isp_put_text(b, label);
    y35a_isp_put_text(b, digits + i);
}

static inline void y35a_isp_put_int(y35a_isp_buf_t *b, const char *label,
                                    int v)
{
    unsigned n = v < 0 ? 0u - (unsigned)v : (unsigned)v;
    y35a_isp_put_text(b, label);
    if (v < 0)
        y35a_isp_put_text(b, "-");
    y35a_isp_put_u64(b, "", (uint64_t)n);
}

static inline const char *y35a_isp_fmt_token(uint8_t fmt)
{
    if (fmt == Y35A_ISP_FMT_RAW8)
        return "raw8";
    if (fmt == Y35A_ISP_FMT_RAW10)
        return "raw10";
    if (fmt == Y35A_ISP_FMT_YUV422)
        return "yuv422";
    return "fmt0";
}

static inline const char *y35a_isp_out_token(uint8_t out_fmt)
{
    if (out_fmt == Y35A_ISP_OUT_NV12)
        return "nv12";
    if (out_fmt == Y35A_ISP_OUT_420F)
        return "420f";
    return "out0";
}

/* Space including NUL for one line. */
enum { Y35A_ISP_LINE_CAP = 128 };

/* Formats one line:
 *   isp <name> w=<n> h=<n> <fmt> L<lanes> mck<kHz> pck<kHz> row=<n>
 *       pitch=<n> <out> uv=<n> tot=<n> ok=<n> v=<n> e=<err>
 * Returns the required length excluding NUL even when truncated. A null
 * plan formats as "isp invalid". */
static inline size_t y35a_isp_format(char *dst, size_t cap,
                                     const y35a_isp_plan_t *p)
{
    y35a_isp_buf_t out = { dst, dst ? cap : 0u, 0u };

    if (p == NULL) {
        y35a_isp_put_text(&out, "isp invalid");
    } else {
        y35a_isp_put_text(&out, "isp ");
        y35a_isp_put_text(&out, p->name ? p->name : "unnamed");
        y35a_isp_put_u64(&out, " w=", p->mode.width);
        y35a_isp_put_u64(&out, " h=", p->mode.height);
        y35a_isp_put_text(&out, " ");
        y35a_isp_put_text(&out, y35a_isp_fmt_token(p->mode.fmt));
        y35a_isp_put_u64(&out, " L", p->mode.lanes);
        y35a_isp_put_u64(&out, " mck", (uint64_t)p->mode.mclk_hz / 1000u);
        y35a_isp_put_u64(&out, " pck", (uint64_t)p->mode.pclk_hz / 1000u);
        y35a_isp_put_u64(&out, " row=", p->mode.row_bytes);
        y35a_isp_put_u64(&out, " pitch=", p->mode.pitch);
        y35a_isp_put_text(&out, " ");
        y35a_isp_put_text(&out, y35a_isp_out_token(p->layout.out_fmt));
        y35a_isp_put_u64(&out, " uv=", p->layout.uv_off);
        y35a_isp_put_u64(&out, " tot=", p->layout.total_size);
        y35a_isp_put_u64(&out, " ok=", p->ok);
        y35a_isp_put_u64(&out, " v=", p->mode.verified);
        y35a_isp_put_int(&out, " e=", p->error);
    }
    if (out.cap)
        dst[out.len < out.cap ? out.len : out.cap - 1] = 0;
    return out.len;
}

#ifdef __cplusplus
} /* extern "C" */
#endif

#endif /* Y35A_CAMERA_ISP_CONFIG_CORE_V1_H */
