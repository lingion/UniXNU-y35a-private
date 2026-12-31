/*
 * y35a_camera_vfe_rdi_buf_core_v1.h
 *
 * Pure-memory buffer ring and SOF / EOF / OVERFLOW state machine for an
 * MSM8916 CAMSS VFE RDI write stream: frame geometry for packed RAW10
 * (5 bytes per 4 pixels) and two-plane NV12 (aligned luma stride plus
 * aligned chroma stride), 64-bit overflow-safe size arithmetic, a
 * ping-pong double buffer and multi-slot FIFO queue with the states
 * EMPTY / QUEUED / ACTIVE / DONE / DROPPED / ERROR, monotonic frame
 * timestamps and wrap-safe 32-bit frame sequence comparison.
 *
 * This header touches no memory-mapped register, allocates nothing, and
 * has no write path of any kind: every function is pure arithmetic on
 * caller-owned structs. The buffer addresses stored in a slot are
 * opaque 64-bit byte addresses; this core never dereferences them and
 * never programs a VFE or RDI register. No VFE register offset is
 * defined here.
 *
 * Every hardware limit in this file (alignment minimum, maximum width /
 * height, maximum frame size) is UNVERIFIED_ON_PD1502: it comes from the
 * MSM8916 generic layout and public documentation, not from a PD1502
 * device tree or a device sample. Do not treat any as verified.
 *
 * Geometry reuses y35a_camera_isp_config_core_v1.h (packed row bytes,
 * align-up, checked multiply, NV12 plane layout) so the stride rule has
 * one definition.
 *
 * State machine:
 *   EMPTY   --submit-->   QUEUED
 *   QUEUED  --SOF-->      ACTIVE
 *   ACTIVE  --EOF-->      DONE
 *   ACTIVE  --OVERFLOW--> ACTIVE(overflowed) --EOF--> DROPPED
 *   ACTIVE  --SOF-->      ERROR (missing EOF); the new SOF arms the
 *                         next QUEUED slot
 *   ACTIVE  --EOF-->      ERROR (timestamp regression or sequence order)
 *   DONE    --return-->   EMPTY
 *   DROPPED --return-->   EMPTY
 *   QUEUED  --cancel-->   EMPTY
 *   ERROR   --recover-->  EMPTY
 *   any     --reset-->    EMPTY (registrations kept)
 *
 * Pure header, C11 / C++17 compatible, no STL, no dynamic allocation,
 * no globals with internal state (all state lives in caller-owned
 * structs).
 */
#ifndef Y35A_CAMERA_VFE_RDI_BUF_CORE_V1_H
#define Y35A_CAMERA_VFE_RDI_BUF_CORE_V1_H

#include <stddef.h>
#include <stdint.h>

#include "y35a_camera_isp_config_core_v1.h"

#ifdef __cplusplus
extern "C" {
#endif

/* ---- RDI output formats ------------------------------------------------- */

/* 0 is invalid so that a zero-initialized struct is refused. RAW10 is the
 * packed sensor layout (5 bytes per 4 pixels); NV12 is two-plane
 * semi-planar with luma at offset 0 and interleaved chroma right after
 * it. Y35A_CAM_VFE_BUF_FMT_RAW10 maps to Y35A_ISP_FMT_RAW10 and
 * Y35A_CAM_VFE_BUF_FMT_NV12 maps to Y35A_ISP_OUT_NV12. Whether the VFE
 * RDI on PD1502 writes exactly these layouts is UNVERIFIED_ON_PD1502. */
#define Y35A_CAM_VFE_BUF_FMT_RAW10 1u /* UNVERIFIED_ON_PD1502 */
#define Y35A_CAM_VFE_BUF_FMT_NV12 2u  /* UNVERIFIED_ON_PD1502 */

/* ---- Hardware limits (all UNVERIFIED_ON_PD1502) ------------------------- */

/* Minimum buffer and row-pitch alignment in bytes; a caller may raise it
 * to any larger power of two, never lower it. UNVERIFIED_ON_PD1502. */
#define Y35A_CAM_VFE_BUF_ALIGN_MIN 128u /* UNVERIFIED_ON_PD1502 */

/* Fixed ring capacity bound: at least two slots (ping-pong), at most
 * eight. The slot array itself is caller-owned. */
#define Y35A_CAM_VFE_BUF_MAX_SLOTS 8u

/* ---- Slot states -------------------------------------------------------- */

#define Y35A_CAM_VFE_BUF_ST_EMPTY 0u
#define Y35A_CAM_VFE_BUF_ST_QUEUED 1u
#define Y35A_CAM_VFE_BUF_ST_ACTIVE 2u
#define Y35A_CAM_VFE_BUF_ST_DONE 3u
#define Y35A_CAM_VFE_BUF_ST_DROPPED 4u
#define Y35A_CAM_VFE_BUF_ST_ERROR 5u

/* "No slot" marker for the active index and the event report. */
#define Y35A_CAM_VFE_BUF_SLOT_NONE 0xffu

/* ---- Interrupt kinds ---------------------------------------------------- */

#define Y35A_CAM_VFE_BUF_IRQ_SOF 1u
#define Y35A_CAM_VFE_BUF_IRQ_EOF 2u
#define Y35A_CAM_VFE_BUF_IRQ_OVERFLOW 3u

/* ---- Error codes -------------------------------------------------------- */

#define Y35A_CAM_VFE_BUF_OK 0
#define Y35A_CAM_VFE_BUF_ERR_NULL ((int)-2351)
#define Y35A_CAM_VFE_BUF_ERR_ARG ((int)-2352)
#define Y35A_CAM_VFE_BUF_ERR_DIM ((int)-2353)
#define Y35A_CAM_VFE_BUF_ERR_FMT ((int)-2354)
#define Y35A_CAM_VFE_BUF_ERR_ALIGN ((int)-2355)
#define Y35A_CAM_VFE_BUF_ERR_OVERFLOW ((int)-2356)
#define Y35A_CAM_VFE_BUF_ERR_SIZE ((int)-2357)
#define Y35A_CAM_VFE_BUF_ERR_ADDR ((int)-2358)
#define Y35A_CAM_VFE_BUF_ERR_OVERLAP ((int)-2359)
#define Y35A_CAM_VFE_BUF_ERR_STATE ((int)-2360)
#define Y35A_CAM_VFE_BUF_ERR_IRQ_ORDER ((int)-2361)
#define Y35A_CAM_VFE_BUF_ERR_NO_BUF ((int)-2362)
#define Y35A_CAM_VFE_BUF_ERR_TS ((int)-2363)
#define Y35A_CAM_VFE_BUF_ERR_SEQ ((int)-2364)
#define Y35A_CAM_VFE_BUF_ERR_LIMITS ((int)-2365)

/* ---- Types -------------------------------------------------------------- */

/* One caller-owned buffer region. addr is an opaque byte address: a host
 * pointer value or a bus address. It must be aligned to the queue
 * alignment and nonzero; size must be nonzero and at least the frame
 * size. Regions of two registered slots must not overlap. */
typedef struct {
    uint64_t addr;
    uint64_t size;
} y35a_cam_vfe_buf_region_t;

typedef struct {
    uint32_t max_width;       /* UNVERIFIED_ON_PD1502 */
    uint32_t max_height;      /* UNVERIFIED_ON_PD1502 */
    uint64_t max_frame_bytes; /* UNVERIFIED_ON_PD1502 */
    uint32_t align;           /* power of two, >= 128 */
} y35a_cam_vfe_buf_limits_t;

/* Default bounds for a caller that has no PD1502-specific numbers yet.
 * Every value is UNVERIFIED_ON_PD1502. */
static const y35a_cam_vfe_buf_limits_t y35a_cam_vfe_buf_limits_default = {
    4096u,                      /* max_width, UNVERIFIED_ON_PD1502 */
    3072u,                      /* max_height, UNVERIFIED_ON_PD1502 */
    64ull * 1024ull * 1024ull,  /* max_frame_bytes, UNVERIFIED_ON_PD1502 */
    Y35A_CAM_VFE_BUF_ALIGN_MIN  /* align, UNVERIFIED_ON_PD1502 */
};

typedef struct {
    int error;            /* Y35A_CAM_VFE_BUF_OK or ERR_* */
    uint8_t ok;           /* 1 when every check passed */
    uint8_t fmt;          /* copy of fmt */
    uint32_t width;
    uint32_t height;
    uint32_t align;       /* buffer and pitch alignment used */
    uint64_t row_bytes;   /* RAW10 packed row; NV12 active luma row */
    uint64_t pitch;       /* aligned row pitch of plane 0 */
    uint64_t y_size;      /* bytes in plane 0 */
    uint64_t uv_off;      /* NV12: byte offset of the chroma plane */
    uint64_t uv_stride;   /* NV12: aligned chroma row stride */
    uint64_t uv_size;     /* NV12: bytes in the chroma plane */
    uint64_t total_size;  /* bytes the buffer must provide */
} y35a_cam_vfe_buf_geom_t;

typedef struct {
    uint8_t state;      /* Y35A_CAM_VFE_BUF_ST_* */
    uint8_t in_use;     /* 1 once registered */
    uint8_t overflowed; /* OVERFLOW seen while ACTIVE */
    uint32_t seq;       /* frame sequence latched at SOF */
    uint32_t order;     /* submit order, FIFO */
    uint64_t addr;      /* opaque byte address */
    uint64_t size;      /* bytes */
    uint64_t sof_ts_ns; /* timestamp of the SOF that armed the slot */
    uint64_t eof_ts_ns; /* timestamp of the EOF that closed the slot */
} y35a_cam_vfe_buf_slot_t;

typedef struct {
    y35a_cam_vfe_buf_slot_t *slots; /* caller-owned, capacity entries */
    uint8_t capacity;               /* 2..Y35A_CAM_VFE_BUF_MAX_SLOTS */
    uint8_t registered;             /* slots with in_use set */
    uint8_t queued;                 /* slots in QUEUED */
    uint8_t active;                 /* ACTIVE slot index or SLOT_NONE */
    uint8_t done;                   /* slots in DONE */
    uint8_t dropped;                /* slots in DROPPED */
    uint8_t errored;                /* slots in ERROR */
    uint8_t have_last_ts;           /* last_eof_ts_ns is valid */
    uint8_t have_last_seq;          /* last_done_seq is valid */
    uint32_t align;                 /* buffer and pitch alignment */
    uint32_t order_counter;         /* next submit order */
    uint32_t next_seq;              /* next frame sequence */
    uint32_t last_done_seq;         /* sequence of the last closed frame */
    uint64_t frame_bytes;           /* minimum size of every buffer */
    uint64_t last_eof_ts_ns;        /* timestamp of the last closed frame */
    uint32_t frames_done;           /* frames finalized DONE */
    uint32_t frames_dropped;        /* frames finalized DROPPED */
    uint32_t frames_error;          /* frames finalized ERROR */
    uint32_t frames_aborted;        /* ACTIVE frames lost to reset() */
    uint32_t missed_frames;         /* SOF without a buffer, and SOF aborts */
    uint32_t overflows;             /* OVERFLOW events accepted */
    uint32_t irq_rejected;          /* IRQ events refused, state unchanged */
    uint32_t ts_errors;             /* EOF timestamp regressions */
    uint32_t seq_errors;            /* EOF sequence order violations */
    uint32_t submits;               /* EMPTY -> QUEUED */
    uint32_t returns;               /* DONE/DROPPED -> EMPTY */
    uint32_t cancels;               /* QUEUED -> EMPTY */
    uint32_t recoveries;            /* ERROR -> EMPTY */
    uint32_t resets;                /* reset() calls that succeeded */
    int last_error;                 /* OK or the last ERR_* seen */
} y35a_cam_vfe_buf_queue_t;

/* Report filled by y35a_cam_vfe_buf_irq(). slot / from_state / to_state
 * describe the slot the event acted on. When a SOF aborts a stale ACTIVE
 * slot, aborted_slot / aborted_state describe it and dropped is 1. */
typedef struct {
    uint8_t irq;            /* Y35A_CAM_VFE_BUF_IRQ_* */
    uint8_t slot;           /* slot acted on, or SLOT_NONE */
    uint8_t from_state;     /* its state before, or SLOT_NONE */
    uint8_t to_state;       /* its state after, or SLOT_NONE */
    uint8_t aborted_slot;   /* slot aborted by this SOF, or SLOT_NONE */
    uint8_t aborted_state;  /* its state after, or SLOT_NONE */
    uint8_t dropped;        /* 1 when a frame was lost */
    uint8_t overflowed;     /* 1 when the frame had an overflow */
    uint32_t seq;           /* frame sequence of slot */
    uint64_t ts_ns;         /* event timestamp */
    int error;              /* OK or ERR_* */
} y35a_cam_vfe_buf_event_t;

/* ---- Pure helpers (no register access) ---------------------------------- */

/* 1 when align is a power of two and at least Y35A_CAM_VFE_BUF_ALIGN_MIN. */
static inline int y35a_cam_vfe_buf_align_ok(uint32_t align)
{
    if (align < Y35A_CAM_VFE_BUF_ALIGN_MIN)
        return 0;
    if ((align & (align - 1u)) != 0u)
        return 0;
    return 1;
}

/* 1 when the limits struct is internally consistent. */
static inline int y35a_cam_vfe_buf_limits_ok(
    const y35a_cam_vfe_buf_limits_t *lim)
{
    if (lim == NULL)
        return 0;
    if (lim->max_width == 0u || lim->max_height == 0u)
        return 0;
    if (lim->max_frame_bytes == 0u)
        return 0;
    if (!y35a_cam_vfe_buf_align_ok(lim->align))
        return 0;
    return 1;
}

/* 1 when a is after b under 32-bit wrap-around: (a - b) mod 2^32 lies
 * in 1 .. 2^31 - 1. A difference of exactly 2^31 is ambiguous and
 * returns 0. Written without a signed cast so it is well defined in C11. */
static inline int y35a_cam_vfe_buf_seq_after(uint32_t a, uint32_t b)
{
    uint32_t d = a - b;
    return (d != 0u && d < 0x80000000u) ? 1 : 0;
}

/* 1 when cur is not earlier than prev. Equal timestamps are accepted:
 * the rule is non-decreasing, not strictly increasing. */
static inline int y35a_cam_vfe_buf_ts_ok(uint64_t prev, uint64_t cur)
{
    return cur >= prev ? 1 : 0;
}

/* 1 when the two half-open regions [addr, addr + size) intersect. A
 * saturated end is treated as extending to the top of the address
 * space, so an overflowing region overlaps anything at or above it. */
static inline int y35a_cam_vfe_buf_regions_overlap(
    const y35a_cam_vfe_buf_region_t *a, const y35a_cam_vfe_buf_region_t *b)
{
    uint64_t ae, be;
    if (a == NULL || b == NULL)
        return 0;
    if (a->size == 0u || b->size == 0u)
        return 0;
    ae = (a->addr > UINT64_MAX - a->size) ? UINT64_MAX : a->addr + a->size;
    be = (b->addr > UINT64_MAX - b->size) ? UINT64_MAX : b->addr + b->size;
    return (a->addr < be && b->addr < ae) ? 1 : 0;
}

/* Validates one buffer region: aligned to align, nonzero address, size
 * at least min_size, and addr + size without overflow. Returns
 * Y35A_CAM_VFE_BUF_OK or the first error code. */
static inline int y35a_cam_vfe_buf_region_validate(
    const y35a_cam_vfe_buf_region_t *r, uint32_t align, uint64_t min_size)
{
    uint64_t end;
    if (r == NULL)
        return Y35A_CAM_VFE_BUF_ERR_NULL;
    if (!y35a_cam_vfe_buf_align_ok(align))
        return Y35A_CAM_VFE_BUF_ERR_ALIGN;
    if (r->addr == 0u)
        return Y35A_CAM_VFE_BUF_ERR_ADDR;
    if ((r->addr % (uint64_t)align) != 0u)
        return Y35A_CAM_VFE_BUF_ERR_ALIGN;
    if (r->size == 0u || r->size < min_size)
        return Y35A_CAM_VFE_BUF_ERR_SIZE;
    if (y35a_isp_add_u64(r->addr, r->size, &end) != 0)
        return Y35A_CAM_VFE_BUF_ERR_OVERFLOW;
    return Y35A_CAM_VFE_BUF_OK;
}

static inline void y35a_cam_vfe_buf_geom_clear(y35a_cam_vfe_buf_geom_t *g)
{
    if (g == NULL)
        return;
    g->error = Y35A_CAM_VFE_BUF_OK;
    g->ok = 0u;
    g->fmt = 0u;
    g->width = 0u;
    g->height = 0u;
    g->align = 0u;
    g->row_bytes = 0u;
    g->pitch = 0u;
    g->y_size = 0u;
    g->uv_off = 0u;
    g->uv_stride = 0u;
    g->uv_size = 0u;
    g->total_size = 0u;
}

/* ---- Frame geometry ----------------------------------------------------- */

/*
 * Computes the buffer geometry for one RDI frame. RAW10: packed row
 * ceil(width * 10 / 8), pitch align_up(row, align), total = pitch *
 * height; odd widths are allowed because the packed layout is well
 * defined for any width. NV12: width and height must be even; luma
 * stride align_up(width, align), chroma at offset luma size with the
 * same stride and height / 2 rows (the y35a_isp_out_layout_compute rule).
 * Every multiply and add is 64-bit checked; a zero width or height, an
 * odd NV12 dimension and a dimension above the limits are refused with
 * ERR_DIM, an overflow with ERR_OVERFLOW and a size above
 * max_frame_bytes with ERR_SIZE. Returns 0 with out->ok == 1, or -1 with
 * out->error set to the first failing check.
 */
static inline int y35a_cam_vfe_buf_geom_compute(
    uint32_t width, uint32_t height, uint8_t fmt,
    const y35a_cam_vfe_buf_limits_t *lim, y35a_cam_vfe_buf_geom_t *out)
{
    uint64_t row, pitch, y_size;
    y35a_isp_mode_t m;
    y35a_isp_out_layout_t lay;

    if (out == NULL)
        return -1;
    y35a_cam_vfe_buf_geom_clear(out);
    if (lim == NULL) {
        out->error = Y35A_CAM_VFE_BUF_ERR_NULL;
        return -1;
    }
    out->width = width;
    out->height = height;
    out->fmt = fmt;
    out->align = lim->align;
    if (!y35a_cam_vfe_buf_limits_ok(lim)) {
        out->error = Y35A_CAM_VFE_BUF_ERR_LIMITS;
        return -1;
    }
    if (width == 0u || height == 0u || width > lim->max_width ||
        height > lim->max_height) {
        out->error = Y35A_CAM_VFE_BUF_ERR_DIM;
        return -1;
    }

    if (fmt == Y35A_CAM_VFE_BUF_FMT_RAW10) {
        row = y35a_isp_row_bytes(width, Y35A_ISP_FMT_RAW10);
        if (row == 0u ||
            y35a_isp_align_up(row, lim->align, &pitch) != 0) {
            out->error = Y35A_CAM_VFE_BUF_ERR_OVERFLOW;
            return -1;
        }
        if (y35a_isp_mul_u64(pitch, (uint64_t)height, &y_size) != 0) {
            out->error = Y35A_CAM_VFE_BUF_ERR_OVERFLOW;
            return -1;
        }
        if (y_size > lim->max_frame_bytes) {
            out->error = Y35A_CAM_VFE_BUF_ERR_SIZE;
            return -1;
        }
        out->row_bytes = row;
        out->pitch = pitch;
        out->y_size = y_size;
        out->total_size = y_size;
        out->ok = 1u;
        return 0;
    }

    if (fmt == Y35A_CAM_VFE_BUF_FMT_NV12) {
        if ((width & 1u) != 0u || (height & 1u) != 0u) {
            out->error = Y35A_CAM_VFE_BUF_ERR_DIM;
            return -1;
        }
        /* The shared layout rule only reads width, height and out_fmt;
         * every other field is set so nothing is left uninitialized. */
        m.name = NULL;
        m.slot = 0u;
        m.purpose = 0u;
        m.width = width;
        m.height = height;
        m.fmt = Y35A_ISP_FMT_RAW10;
        m.lanes = 1u;
        m.out_fmt = Y35A_ISP_OUT_NV12;
        m.verified = 0u;
        m.mclk_hz = 0u;
        m.pclk_hz = 0u;
        if (y35a_isp_out_layout_compute(&m, lim->align, &lay) != 0) {
            out->error = Y35A_CAM_VFE_BUF_ERR_OVERFLOW;
            return -1;
        }
        if (lay.total_size > lim->max_frame_bytes) {
            out->error = Y35A_CAM_VFE_BUF_ERR_SIZE;
            return -1;
        }
        out->row_bytes = (uint64_t)width;
        out->pitch = (uint64_t)lay.y_stride;
        out->y_size = lay.uv_off; /* NV12 puts chroma right after luma */
        out->uv_off = lay.uv_off;
        out->uv_stride = (uint64_t)lay.uv_stride;
        out->uv_size = lay.uv_size;
        out->total_size = lay.total_size;
        out->ok = 1u;
        return 0;
    }

    out->error = Y35A_CAM_VFE_BUF_ERR_FMT;
    return -1;
}

/* ---- Slot and queue bookkeeping ----------------------------------------- */

static inline void y35a_cam_vfe_buf_slot_clear(
    y35a_cam_vfe_buf_slot_t *s)
{
    s->state = Y35A_CAM_VFE_BUF_ST_EMPTY;
    s->in_use = 0u;
    s->overflowed = 0u;
    s->seq = 0u;
    s->order = 0u;
    s->addr = 0u;
    s->size = 0u;
    s->sof_ts_ns = 0u;
    s->eof_ts_ns = 0u;
}

/* Zeroes every queue field. The slot array is not touched; init() clears
 * it after validating its own arguments. */
static inline void y35a_cam_vfe_buf_queue_zero(
    y35a_cam_vfe_buf_queue_t *q)
{
    q->slots = NULL;
    q->capacity = 0u;
    q->registered = 0u;
    q->queued = 0u;
    q->active = Y35A_CAM_VFE_BUF_SLOT_NONE;
    q->done = 0u;
    q->dropped = 0u;
    q->errored = 0u;
    q->have_last_ts = 0u;
    q->have_last_seq = 0u;
    q->align = 0u;
    q->order_counter = 0u;
    q->next_seq = 0u;
    q->last_done_seq = 0u;
    q->frame_bytes = 0u;
    q->last_eof_ts_ns = 0u;
    q->frames_done = 0u;
    q->frames_dropped = 0u;
    q->frames_error = 0u;
    q->frames_aborted = 0u;
    q->missed_frames = 0u;
    q->overflows = 0u;
    q->irq_rejected = 0u;
    q->ts_errors = 0u;
    q->seq_errors = 0u;
    q->submits = 0u;
    q->returns = 0u;
    q->cancels = 0u;
    q->recoveries = 0u;
    q->resets = 0u;
    q->last_error = Y35A_CAM_VFE_BUF_OK;
}

static inline void y35a_cam_vfe_buf_event_clear(
    y35a_cam_vfe_buf_event_t *e, uint8_t irq)
{
    if (e == NULL)
        return;
    e->irq = irq;
    e->slot = Y35A_CAM_VFE_BUF_SLOT_NONE;
    e->from_state = Y35A_CAM_VFE_BUF_SLOT_NONE;
    e->to_state = Y35A_CAM_VFE_BUF_SLOT_NONE;
    e->aborted_slot = Y35A_CAM_VFE_BUF_SLOT_NONE;
    e->aborted_state = Y35A_CAM_VFE_BUF_SLOT_NONE;
    e->dropped = 0u;
    e->overflowed = 0u;
    e->seq = 0u;
    e->ts_ns = 0u;
    e->error = Y35A_CAM_VFE_BUF_OK;
}

/* ---- Queue init --------------------------------------------------------- */

/*
 * Initializes a queue over count caller-owned slots. count must be 2..8
 * (two is the ping-pong double buffer), align must be a power of two of
 * at least 128 and frame_bytes must be nonzero (the geometry total_size).
 * The queue is left in a safe empty state on failure. Returns
 * Y35A_CAM_VFE_BUF_OK or the first error code.
 */
static inline int y35a_cam_vfe_buf_queue_init(
    y35a_cam_vfe_buf_queue_t *q, y35a_cam_vfe_buf_slot_t *slots,
    uint8_t count, uint32_t align, uint64_t frame_bytes)
{
    uint8_t i;

    if (q == NULL)
        return Y35A_CAM_VFE_BUF_ERR_NULL;
    y35a_cam_vfe_buf_queue_zero(q);
    if (slots == NULL) {
        q->last_error = Y35A_CAM_VFE_BUF_ERR_NULL;
        return Y35A_CAM_VFE_BUF_ERR_NULL;
    }
    if (count < 2u || count > Y35A_CAM_VFE_BUF_MAX_SLOTS) {
        q->last_error = Y35A_CAM_VFE_BUF_ERR_ARG;
        return Y35A_CAM_VFE_BUF_ERR_ARG;
    }
    if (!y35a_cam_vfe_buf_align_ok(align)) {
        q->last_error = Y35A_CAM_VFE_BUF_ERR_ALIGN;
        return Y35A_CAM_VFE_BUF_ERR_ALIGN;
    }
    if (frame_bytes == 0u) {
        q->last_error = Y35A_CAM_VFE_BUF_ERR_SIZE;
        return Y35A_CAM_VFE_BUF_ERR_SIZE;
    }
    for (i = 0u; i < count; ++i)
        y35a_cam_vfe_buf_slot_clear(&slots[i]);
    q->slots = slots;
    q->capacity = count;
    q->align = align;
    q->frame_bytes = frame_bytes;
    q->last_error = Y35A_CAM_VFE_BUF_OK;
    return Y35A_CAM_VFE_BUF_OK;
}

/* Initializes a queue from a computed geometry: the alignment and the
 * frame size come from g. Refuses a geometry whose ok flag is 0. */
static inline int y35a_cam_vfe_buf_queue_init_geom(
    y35a_cam_vfe_buf_queue_t *q, y35a_cam_vfe_buf_slot_t *slots,
    uint8_t count, const y35a_cam_vfe_buf_geom_t *g)
{
    if (q == NULL)
        return Y35A_CAM_VFE_BUF_ERR_NULL;
    if (g == NULL) {
        y35a_cam_vfe_buf_queue_zero(q);
        q->last_error = Y35A_CAM_VFE_BUF_ERR_NULL;
        return Y35A_CAM_VFE_BUF_ERR_NULL;
    }
    if (!g->ok || g->total_size == 0u) {
        y35a_cam_vfe_buf_queue_zero(q);
        q->last_error = Y35A_CAM_VFE_BUF_ERR_ARG;
        return Y35A_CAM_VFE_BUF_ERR_ARG;
    }
    return y35a_cam_vfe_buf_queue_init(q, slots, count, g->align,
                                       g->total_size);
}

/* ---- Slot registration -------------------------------------------------- */

/*
 * Registers the buffer region of slot idx: the address must be aligned
 * to the queue alignment and nonzero, the size at least frame_bytes,
 * and the region must not overlap any other registered slot. A slot can
 * be registered once; unregister() releases it again while EMPTY.
 */
static inline int y35a_cam_vfe_buf_register(
    y35a_cam_vfe_buf_queue_t *q, uint8_t idx, uint64_t addr, uint64_t size)
{
    y35a_cam_vfe_buf_slot_t *s;
    y35a_cam_vfe_buf_region_t r, o;
    uint8_t i;
    int rc;

    if (q == NULL)
        return Y35A_CAM_VFE_BUF_ERR_NULL;
    if (q->slots == NULL || idx >= q->capacity) {
        q->last_error = Y35A_CAM_VFE_BUF_ERR_ARG;
        return Y35A_CAM_VFE_BUF_ERR_ARG;
    }
    s = &q->slots[idx];
    if (s->in_use) {
        q->last_error = Y35A_CAM_VFE_BUF_ERR_STATE;
        return Y35A_CAM_VFE_BUF_ERR_STATE;
    }
    r.addr = addr;
    r.size = size;
    rc = y35a_cam_vfe_buf_region_validate(&r, q->align, q->frame_bytes);
    if (rc != Y35A_CAM_VFE_BUF_OK) {
        q->last_error = rc;
        return rc;
    }
    for (i = 0u; i < q->capacity; ++i) {
        if (i == idx || !q->slots[i].in_use)
            continue;
        o.addr = q->slots[i].addr;
        o.size = q->slots[i].size;
        if (y35a_cam_vfe_buf_regions_overlap(&r, &o)) {
            q->last_error = Y35A_CAM_VFE_BUF_ERR_OVERLAP;
            return Y35A_CAM_VFE_BUF_ERR_OVERLAP;
        }
    }
    s->addr = addr;
    s->size = size;
    s->in_use = 1u;
    s->state = Y35A_CAM_VFE_BUF_ST_EMPTY;
    q->registered++;
    q->last_error = Y35A_CAM_VFE_BUF_OK;
    return Y35A_CAM_VFE_BUF_OK;
}

/* Releases a registered slot that is EMPTY. Any other state is refused. */
static inline int y35a_cam_vfe_buf_unregister(
    y35a_cam_vfe_buf_queue_t *q, uint8_t idx)
{
    y35a_cam_vfe_buf_slot_t *s;

    if (q == NULL)
        return Y35A_CAM_VFE_BUF_ERR_NULL;
    if (q->slots == NULL || idx >= q->capacity) {
        q->last_error = Y35A_CAM_VFE_BUF_ERR_ARG;
        return Y35A_CAM_VFE_BUF_ERR_ARG;
    }
    s = &q->slots[idx];
    if (!s->in_use || s->state != Y35A_CAM_VFE_BUF_ST_EMPTY) {
        q->last_error = Y35A_CAM_VFE_BUF_ERR_STATE;
        return Y35A_CAM_VFE_BUF_ERR_STATE;
    }
    s->addr = 0u;
    s->size = 0u;
    s->in_use = 0u;
    q->registered--;
    q->last_error = Y35A_CAM_VFE_BUF_OK;
    return Y35A_CAM_VFE_BUF_OK;
}

/* ---- Queue transitions -------------------------------------------------- */

/*
 * Queues a registered EMPTY slot for capture. The next SOF arms the
 * earliest-submitted QUEUED slot (FIFO). Submitting a slot that is not
 * EMPTY (double submit) or not registered is refused with ERR_STATE.
 */
static inline int y35a_cam_vfe_buf_submit(
    y35a_cam_vfe_buf_queue_t *q, uint8_t idx)
{
    y35a_cam_vfe_buf_slot_t *s;

    if (q == NULL)
        return Y35A_CAM_VFE_BUF_ERR_NULL;
    if (q->slots == NULL || idx >= q->capacity) {
        q->last_error = Y35A_CAM_VFE_BUF_ERR_ARG;
        return Y35A_CAM_VFE_BUF_ERR_ARG;
    }
    s = &q->slots[idx];
    if (!s->in_use || s->state != Y35A_CAM_VFE_BUF_ST_EMPTY) {
        q->last_error = Y35A_CAM_VFE_BUF_ERR_STATE;
        return Y35A_CAM_VFE_BUF_ERR_STATE;
    }
    s->state = Y35A_CAM_VFE_BUF_ST_QUEUED;
    s->seq = 0u;
    s->order = q->order_counter++;
    s->overflowed = 0u;
    s->sof_ts_ns = 0u;
    s->eof_ts_ns = 0u;
    q->queued++;
    q->submits++;
    q->last_error = Y35A_CAM_VFE_BUF_OK;
    return Y35A_CAM_VFE_BUF_OK;
}

/*
 * Consumer return: DONE or DROPPED -> EMPTY. Returning an EMPTY slot
 * (duplicate return), a QUEUED or ACTIVE slot, or an ERROR slot (use
 * recover() after inspecting the fault) is refused with ERR_STATE.
 */
static inline int y35a_cam_vfe_buf_return(
    y35a_cam_vfe_buf_queue_t *q, uint8_t idx)
{
    y35a_cam_vfe_buf_slot_t *s;

    if (q == NULL)
        return Y35A_CAM_VFE_BUF_ERR_NULL;
    if (q->slots == NULL || idx >= q->capacity) {
        q->last_error = Y35A_CAM_VFE_BUF_ERR_ARG;
        return Y35A_CAM_VFE_BUF_ERR_ARG;
    }
    s = &q->slots[idx];
    if (s->state == Y35A_CAM_VFE_BUF_ST_DONE) {
        s->state = Y35A_CAM_VFE_BUF_ST_EMPTY;
        q->done--;
    } else if (s->state == Y35A_CAM_VFE_BUF_ST_DROPPED) {
        s->state = Y35A_CAM_VFE_BUF_ST_EMPTY;
        q->dropped--;
    } else {
        q->last_error = Y35A_CAM_VFE_BUF_ERR_STATE;
        return Y35A_CAM_VFE_BUF_ERR_STATE;
    }
    q->returns++;
    q->last_error = Y35A_CAM_VFE_BUF_OK;
    return Y35A_CAM_VFE_BUF_OK;
}

/* Withdraws a QUEUED slot before any SOF armed it: QUEUED -> EMPTY. */
static inline int y35a_cam_vfe_buf_cancel(
    y35a_cam_vfe_buf_queue_t *q, uint8_t idx)
{
    y35a_cam_vfe_buf_slot_t *s;

    if (q == NULL)
        return Y35A_CAM_VFE_BUF_ERR_NULL;
    if (q->slots == NULL || idx >= q->capacity) {
        q->last_error = Y35A_CAM_VFE_BUF_ERR_ARG;
        return Y35A_CAM_VFE_BUF_ERR_ARG;
    }
    s = &q->slots[idx];
    if (s->state != Y35A_CAM_VFE_BUF_ST_QUEUED) {
        q->last_error = Y35A_CAM_VFE_BUF_ERR_STATE;
        return Y35A_CAM_VFE_BUF_ERR_STATE;
    }
    s->state = Y35A_CAM_VFE_BUF_ST_EMPTY;
    q->queued--;
    q->cancels++;
    q->last_error = Y35A_CAM_VFE_BUF_OK;
    return Y35A_CAM_VFE_BUF_OK;
}

/* Acknowledges an ERROR slot after the caller inspected it: ERROR ->
 * EMPTY. Any other state is refused. */
static inline int y35a_cam_vfe_buf_recover(
    y35a_cam_vfe_buf_queue_t *q, uint8_t idx)
{
    y35a_cam_vfe_buf_slot_t *s;

    if (q == NULL)
        return Y35A_CAM_VFE_BUF_ERR_NULL;
    if (q->slots == NULL || idx >= q->capacity) {
        q->last_error = Y35A_CAM_VFE_BUF_ERR_ARG;
        return Y35A_CAM_VFE_BUF_ERR_ARG;
    }
    s = &q->slots[idx];
    if (s->state != Y35A_CAM_VFE_BUF_ST_ERROR) {
        q->last_error = Y35A_CAM_VFE_BUF_ERR_STATE;
        return Y35A_CAM_VFE_BUF_ERR_STATE;
    }
    s->state = Y35A_CAM_VFE_BUF_ST_EMPTY;
    q->errored--;
    q->recoveries++;
    q->last_error = Y35A_CAM_VFE_BUF_OK;
    return Y35A_CAM_VFE_BUF_OK;
}

/* ---- Interrupt events --------------------------------------------------- */

/* Earliest-submitted QUEUED slot, or SLOT_NONE. */
static inline uint8_t y35a_cam_vfe_buf_pick(
    const y35a_cam_vfe_buf_queue_t *q)
{
    uint8_t i, best = Y35A_CAM_VFE_BUF_SLOT_NONE;

    for (i = 0u; i < q->capacity; ++i) {
        if (q->slots[i].state != Y35A_CAM_VFE_BUF_ST_QUEUED)
            continue;
        if (best == Y35A_CAM_VFE_BUF_SLOT_NONE ||
            y35a_cam_vfe_buf_seq_after(q->slots[best].order,
                                       q->slots[i].order))
            best = i;
    }
    return best;
}

/*
 * SOF: arms the earliest-submitted QUEUED slot as ACTIVE and latches the
 * next frame sequence and the SOF timestamp. If a slot is still ACTIVE
 * its EOF was missed: that slot becomes ERROR (aborted_slot, dropped)
 * and missed_frames counts it. If no QUEUED slot is available the SOF is
 * a missed frame: missed_frames is incremented and ERR_NO_BUF is
 * returned. The return value is OK when a slot became ACTIVE and
 * ERR_NO_BUF when not; last_error records ERR_IRQ_ORDER when a stale
 * ACTIVE slot was aborted in the same call, so the fault is not lost
 * even when the new SOF was served.
 */
static inline int y35a_cam_vfe_buf_irq_sof(
    y35a_cam_vfe_buf_queue_t *q, uint64_t ts_ns,
    y35a_cam_vfe_buf_event_t *ev)
{
    uint8_t best;
    int aborted = 0;

    y35a_cam_vfe_buf_event_clear(ev, Y35A_CAM_VFE_BUF_IRQ_SOF);
    if (q == NULL)
        return Y35A_CAM_VFE_BUF_ERR_NULL;
    if (q->slots == NULL) {
        q->last_error = Y35A_CAM_VFE_BUF_ERR_ARG;
        return Y35A_CAM_VFE_BUF_ERR_ARG;
    }
    if (q->active != Y35A_CAM_VFE_BUF_SLOT_NONE) {
        y35a_cam_vfe_buf_slot_t *a = &q->slots[q->active];
        a->state = Y35A_CAM_VFE_BUF_ST_ERROR;
        a->eof_ts_ns = ts_ns;
        q->errored++;
        q->frames_error++;
        q->missed_frames++;
        if (ev != NULL) {
            ev->aborted_slot = q->active;
            ev->aborted_state = Y35A_CAM_VFE_BUF_ST_ERROR;
            ev->dropped = 1u;
        }
        q->active = Y35A_CAM_VFE_BUF_SLOT_NONE;
        aborted = 1;
    }
    best = y35a_cam_vfe_buf_pick(q);
    if (best == Y35A_CAM_VFE_BUF_SLOT_NONE) {
        q->missed_frames++;
        q->last_error = aborted ? Y35A_CAM_VFE_BUF_ERR_IRQ_ORDER
                                : Y35A_CAM_VFE_BUF_ERR_NO_BUF;
        if (ev != NULL)
            ev->error = Y35A_CAM_VFE_BUF_ERR_NO_BUF;
        return Y35A_CAM_VFE_BUF_ERR_NO_BUF;
    }
    {
        y35a_cam_vfe_buf_slot_t *s = &q->slots[best];
        s->state = Y35A_CAM_VFE_BUF_ST_ACTIVE;
        s->seq = q->next_seq++;
        s->sof_ts_ns = ts_ns;
        s->overflowed = 0u;
        s->eof_ts_ns = 0u;
        q->queued--;
        q->active = best;
        if (ev != NULL) {
            ev->slot = best;
            ev->from_state = Y35A_CAM_VFE_BUF_ST_QUEUED;
            ev->to_state = Y35A_CAM_VFE_BUF_ST_ACTIVE;
            ev->seq = s->seq;
            ev->ts_ns = ts_ns;
        }
    }
    q->last_error = aborted ? Y35A_CAM_VFE_BUF_ERR_IRQ_ORDER
                            : Y35A_CAM_VFE_BUF_OK;
    return Y35A_CAM_VFE_BUF_OK;
}

/*
 * EOF: closes the ACTIVE slot. A slot that saw OVERFLOW becomes DROPPED,
 * any other slot becomes DONE. The EOF timestamp must be non-decreasing
 * against the last closed frame (ERR_TS, slot ERROR) and the sequence
 * must be after the last closed frame under 32-bit wrap comparison
 * (ERR_SEQ, slot ERROR); an ERROR slot is not delivered. An EOF with no
 * ACTIVE slot is refused with ERR_IRQ_ORDER and leaves the state
 * unchanged (irq_rejected). Returns OK when the slot was finalized as
 * DONE or DROPPED, or the error code above.
 */
static inline int y35a_cam_vfe_buf_irq_eof(
    y35a_cam_vfe_buf_queue_t *q, uint64_t ts_ns,
    y35a_cam_vfe_buf_event_t *ev)
{
    y35a_cam_vfe_buf_slot_t *s;
    uint8_t idx;

    y35a_cam_vfe_buf_event_clear(ev, Y35A_CAM_VFE_BUF_IRQ_EOF);
    if (q == NULL)
        return Y35A_CAM_VFE_BUF_ERR_NULL;
    if (q->slots == NULL) {
        q->last_error = Y35A_CAM_VFE_BUF_ERR_ARG;
        return Y35A_CAM_VFE_BUF_ERR_ARG;
    }
    if (q->active == Y35A_CAM_VFE_BUF_SLOT_NONE) {
        q->irq_rejected++;
        q->last_error = Y35A_CAM_VFE_BUF_ERR_IRQ_ORDER;
        if (ev != NULL)
            ev->error = Y35A_CAM_VFE_BUF_ERR_IRQ_ORDER;
        return Y35A_CAM_VFE_BUF_ERR_IRQ_ORDER;
    }
    idx = q->active;
    s = &q->slots[idx];
    if (ev != NULL) {
        ev->slot = idx;
        ev->from_state = Y35A_CAM_VFE_BUF_ST_ACTIVE;
        ev->seq = s->seq;
        ev->ts_ns = ts_ns;
        ev->overflowed = s->overflowed;
    }
    if (q->have_last_ts &&
        !y35a_cam_vfe_buf_ts_ok(q->last_eof_ts_ns, ts_ns)) {
        s->state = Y35A_CAM_VFE_BUF_ST_ERROR;
        s->eof_ts_ns = ts_ns;
        q->active = Y35A_CAM_VFE_BUF_SLOT_NONE;
        q->errored++;
        q->frames_error++;
        q->ts_errors++;
        q->last_error = Y35A_CAM_VFE_BUF_ERR_TS;
        if (ev != NULL) {
            ev->to_state = Y35A_CAM_VFE_BUF_ST_ERROR;
            ev->dropped = 1u;
            ev->error = Y35A_CAM_VFE_BUF_ERR_TS;
        }
        return Y35A_CAM_VFE_BUF_ERR_TS;
    }
    if (q->have_last_seq &&
        !y35a_cam_vfe_buf_seq_after(s->seq, q->last_done_seq)) {
        s->state = Y35A_CAM_VFE_BUF_ST_ERROR;
        s->eof_ts_ns = ts_ns;
        q->active = Y35A_CAM_VFE_BUF_SLOT_NONE;
        q->errored++;
        q->frames_error++;
        q->seq_errors++;
        q->last_error = Y35A_CAM_VFE_BUF_ERR_SEQ;
        if (ev != NULL) {
            ev->to_state = Y35A_CAM_VFE_BUF_ST_ERROR;
            ev->dropped = 1u;
            ev->error = Y35A_CAM_VFE_BUF_ERR_SEQ;
        }
        return Y35A_CAM_VFE_BUF_ERR_SEQ;
    }
    q->last_eof_ts_ns = ts_ns;
    q->have_last_ts = 1u;
    q->last_done_seq = s->seq;
    q->have_last_seq = 1u;
    s->eof_ts_ns = ts_ns;
    q->active = Y35A_CAM_VFE_BUF_SLOT_NONE;
    if (s->overflowed) {
        s->state = Y35A_CAM_VFE_BUF_ST_DROPPED;
        q->dropped++;
        q->frames_dropped++;
        if (ev != NULL) {
            ev->to_state = Y35A_CAM_VFE_BUF_ST_DROPPED;
            ev->dropped = 1u;
        }
    } else {
        s->state = Y35A_CAM_VFE_BUF_ST_DONE;
        q->done++;
        q->frames_done++;
        if (ev != NULL)
            ev->to_state = Y35A_CAM_VFE_BUF_ST_DONE;
    }
    q->last_error = Y35A_CAM_VFE_BUF_OK;
    return Y35A_CAM_VFE_BUF_OK;
}

/*
 * OVERFLOW: marks the ACTIVE slot as overflowed and counts it; the slot
 * stays ACTIVE so the EOF that follows is still accepted and finalizes
 * it as DROPPED. An OVERFLOW with no ACTIVE slot is refused with
 * ERR_IRQ_ORDER and leaves the state unchanged (irq_rejected).
 */
static inline int y35a_cam_vfe_buf_irq_overflow(
    y35a_cam_vfe_buf_queue_t *q, uint64_t ts_ns,
    y35a_cam_vfe_buf_event_t *ev)
{
    y35a_cam_vfe_buf_slot_t *s;

    y35a_cam_vfe_buf_event_clear(ev, Y35A_CAM_VFE_BUF_IRQ_OVERFLOW);
    if (q == NULL)
        return Y35A_CAM_VFE_BUF_ERR_NULL;
    if (q->slots == NULL) {
        q->last_error = Y35A_CAM_VFE_BUF_ERR_ARG;
        return Y35A_CAM_VFE_BUF_ERR_ARG;
    }
    if (q->active == Y35A_CAM_VFE_BUF_SLOT_NONE) {
        q->irq_rejected++;
        q->last_error = Y35A_CAM_VFE_BUF_ERR_IRQ_ORDER;
        if (ev != NULL)
            ev->error = Y35A_CAM_VFE_BUF_ERR_IRQ_ORDER;
        return Y35A_CAM_VFE_BUF_ERR_IRQ_ORDER;
    }
    s = &q->slots[q->active];
    s->overflowed = 1u;
    q->overflows++;
    if (ev != NULL) {
        ev->slot = q->active;
        ev->from_state = Y35A_CAM_VFE_BUF_ST_ACTIVE;
        ev->to_state = Y35A_CAM_VFE_BUF_ST_ACTIVE;
        ev->overflowed = 1u;
        ev->seq = s->seq;
        ev->ts_ns = ts_ns;
    }
    q->last_error = Y35A_CAM_VFE_BUF_OK;
    return Y35A_CAM_VFE_BUF_OK;
}

/* Dispatches one interrupt event to the SOF / EOF / OVERFLOW handler.
 * ev may be NULL. An unknown kind is refused with ERR_ARG. */
static inline int y35a_cam_vfe_buf_irq(
    y35a_cam_vfe_buf_queue_t *q, uint8_t irq, uint64_t ts_ns,
    y35a_cam_vfe_buf_event_t *ev)
{
    y35a_cam_vfe_buf_event_clear(ev, irq);
    if (q == NULL)
        return Y35A_CAM_VFE_BUF_ERR_NULL;
    if (irq == Y35A_CAM_VFE_BUF_IRQ_SOF)
        return y35a_cam_vfe_buf_irq_sof(q, ts_ns, ev);
    if (irq == Y35A_CAM_VFE_BUF_IRQ_EOF)
        return y35a_cam_vfe_buf_irq_eof(q, ts_ns, ev);
    if (irq == Y35A_CAM_VFE_BUF_IRQ_OVERFLOW)
        return y35a_cam_vfe_buf_irq_overflow(q, ts_ns, ev);
    if (q->slots != NULL)
        q->irq_rejected++;
    q->last_error = Y35A_CAM_VFE_BUF_ERR_ARG;
    if (ev != NULL)
        ev->error = Y35A_CAM_VFE_BUF_ERR_ARG;
    return Y35A_CAM_VFE_BUF_ERR_ARG;
}

/* ---- Recovery ----------------------------------------------------------- */

/*
 * Reset recovery: every slot returns to EMPTY, the active index, queue
 * counts and the last timestamp / sequence markers are cleared, and
 * registrations, counters and next_seq are kept. An ACTIVE frame lost
 * this way is counted in frames_aborted. The next EOF after a reset is
 * accepted whatever its timestamp or sequence.
 */
static inline int y35a_cam_vfe_buf_reset(y35a_cam_vfe_buf_queue_t *q)
{
    uint8_t i;

    if (q == NULL)
        return Y35A_CAM_VFE_BUF_ERR_NULL;
    if (q->slots == NULL) {
        q->last_error = Y35A_CAM_VFE_BUF_ERR_ARG;
        return Y35A_CAM_VFE_BUF_ERR_ARG;
    }
    for (i = 0u; i < q->capacity; ++i) {
        y35a_cam_vfe_buf_slot_t *s = &q->slots[i];
        if (s->state == Y35A_CAM_VFE_BUF_ST_ACTIVE)
            q->frames_aborted++;
        s->state = Y35A_CAM_VFE_BUF_ST_EMPTY;
        s->overflowed = 0u;
        s->seq = 0u;
        s->order = 0u;
        s->sof_ts_ns = 0u;
        s->eof_ts_ns = 0u;
    }
    q->queued = 0u;
    q->active = Y35A_CAM_VFE_BUF_SLOT_NONE;
    q->done = 0u;
    q->dropped = 0u;
    q->errored = 0u;
    q->have_last_ts = 0u;
    q->have_last_seq = 0u;
    q->last_eof_ts_ns = 0u;
    q->last_done_seq = 0u;
    q->resets++;
    q->last_error = Y35A_CAM_VFE_BUF_OK;
    return Y35A_CAM_VFE_BUF_OK;
}

/* Re-bases the frame sequence counter. Allowed only while no frame is in
 * flight or waiting (no QUEUED, ACTIVE, DONE, DROPPED or ERROR slot).
 * Clears the last-done sequence marker so the next EOF is accepted. */
static inline int y35a_cam_vfe_buf_seq_seed(
    y35a_cam_vfe_buf_queue_t *q, uint32_t next_seq)
{
    if (q == NULL)
        return Y35A_CAM_VFE_BUF_ERR_NULL;
    if (q->slots == NULL) {
        q->last_error = Y35A_CAM_VFE_BUF_ERR_ARG;
        return Y35A_CAM_VFE_BUF_ERR_ARG;
    }
    if (q->queued != 0u || q->active != Y35A_CAM_VFE_BUF_SLOT_NONE ||
        q->done != 0u || q->dropped != 0u || q->errored != 0u) {
        q->last_error = Y35A_CAM_VFE_BUF_ERR_STATE;
        return Y35A_CAM_VFE_BUF_ERR_STATE;
    }
    q->next_seq = next_seq;
    q->have_last_seq = 0u;
    q->last_done_seq = 0u;
    q->last_error = Y35A_CAM_VFE_BUF_OK;
    return Y35A_CAM_VFE_BUF_OK;
}

/* ---- Accessors ---------------------------------------------------------- */

/* Index of the ACTIVE slot, or SLOT_NONE. */
static inline uint8_t y35a_cam_vfe_buf_active(
    const y35a_cam_vfe_buf_queue_t *q)
{
    if (q == NULL || q->slots == NULL)
        return Y35A_CAM_VFE_BUF_SLOT_NONE;
    return q->active;
}

/* Slot at idx, or NULL when idx is out of range. */
static inline const y35a_cam_vfe_buf_slot_t *y35a_cam_vfe_buf_slot(
    const y35a_cam_vfe_buf_queue_t *q, uint8_t idx)
{
    if (q == NULL || q->slots == NULL || idx >= q->capacity)
        return NULL;
    return &q->slots[idx];
}

/* ---- One-line serialization --------------------------------------------- */

typedef struct {
    char *dst;
    size_t cap;
    size_t len;
} y35a_cam_vfe_buf_text_t;

static inline void y35a_cam_vfe_buf_put_text(y35a_cam_vfe_buf_text_t *b,
                                             const char *s)
{
    while (*s) {
        if (b->len + 1u < b->cap)
            b->dst[b->len] = *s;
        b->len++;
        s++;
    }
}

static inline void y35a_cam_vfe_buf_put_u64(y35a_cam_vfe_buf_text_t *b,
                                            const char *label, uint64_t v)
{
    char digits[24];
    size_t i = sizeof(digits) - 1u;
    digits[i] = 0;
    do {
        digits[--i] = (char)('0' + (v % 10u));
        v /= 10u;
    } while (v != 0u);
    y35a_cam_vfe_buf_put_text(b, label);
    y35a_cam_vfe_buf_put_text(b, digits + i);
}

static inline void y35a_cam_vfe_buf_put_int(y35a_cam_vfe_buf_text_t *b,
                                            const char *label, int v)
{
    unsigned n = v < 0 ? 0u - (unsigned)v : (unsigned)v;
    y35a_cam_vfe_buf_put_text(b, label);
    if (v < 0)
        y35a_cam_vfe_buf_put_text(b, "-");
    y35a_cam_vfe_buf_put_u64(b, "", (uint64_t)n);
}

static inline const char *y35a_cam_vfe_buf_state_token(uint8_t st)
{
    if (st == Y35A_CAM_VFE_BUF_ST_EMPTY)
        return "empty";
    if (st == Y35A_CAM_VFE_BUF_ST_QUEUED)
        return "queued";
    if (st == Y35A_CAM_VFE_BUF_ST_ACTIVE)
        return "active";
    if (st == Y35A_CAM_VFE_BUF_ST_DONE)
        return "done";
    if (st == Y35A_CAM_VFE_BUF_ST_DROPPED)
        return "dropped";
    if (st == Y35A_CAM_VFE_BUF_ST_ERROR)
        return "error";
    return "none";
}

static inline const char *y35a_cam_vfe_buf_irq_token(uint8_t irq)
{
    if (irq == Y35A_CAM_VFE_BUF_IRQ_SOF)
        return "sof";
    if (irq == Y35A_CAM_VFE_BUF_IRQ_EOF)
        return "eof";
    if (irq == Y35A_CAM_VFE_BUF_IRQ_OVERFLOW)
        return "ovf";
    return "irq0";
}

/* Space including NUL for one line. */
enum { Y35A_CAM_VFE_BUF_LINE_CAP = 128 };

/* Formats one line:
 *   vfe c=<cap> r=<registered> q=<queued> a=<active> d=<done> x=<dropped>
 *       f=<errored> m=<missed> o=<overflows> j=<rejected> n=<frames_done>
 *       t=<ts_errors> s=<seq_errors> e=<last_error>
 * Returns the required length excluding NUL even when truncated. A null
 * queue formats as "vfe invalid". */
static inline size_t y35a_cam_vfe_buf_format(
    char *dst, size_t cap, const y35a_cam_vfe_buf_queue_t *q)
{
    y35a_cam_vfe_buf_text_t out;

    out.dst = dst;
    out.cap = dst != NULL ? cap : 0u;
    out.len = 0u;
    if (q == NULL) {
        y35a_cam_vfe_buf_put_text(&out, "vfe invalid");
    } else {
        y35a_cam_vfe_buf_put_u64(&out, "vfe c=", q->capacity);
        y35a_cam_vfe_buf_put_u64(&out, " r=", q->registered);
        y35a_cam_vfe_buf_put_u64(&out, " q=", q->queued);
        y35a_cam_vfe_buf_put_u64(&out, " a=", q->active);
        y35a_cam_vfe_buf_put_u64(&out, " d=", q->done);
        y35a_cam_vfe_buf_put_u64(&out, " x=", q->dropped);
        y35a_cam_vfe_buf_put_u64(&out, " f=", q->errored);
        y35a_cam_vfe_buf_put_u64(&out, " m=", q->missed_frames);
        y35a_cam_vfe_buf_put_u64(&out, " o=", q->overflows);
        y35a_cam_vfe_buf_put_u64(&out, " j=", q->irq_rejected);
        y35a_cam_vfe_buf_put_u64(&out, " n=", q->frames_done);
        y35a_cam_vfe_buf_put_u64(&out, " t=", q->ts_errors);
        y35a_cam_vfe_buf_put_u64(&out, " s=", q->seq_errors);
        y35a_cam_vfe_buf_put_int(&out, " e=", q->last_error);
    }
    if (out.cap != 0u)
        dst[out.len < out.cap ? out.len : out.cap - 1u] = 0;
    return out.len;
}

#ifdef __cplusplus
} /* extern "C" */
#endif

#endif /* Y35A_CAMERA_VFE_RDI_BUF_CORE_V1_H */
