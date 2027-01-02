/* SPDX-License-Identifier: BSD-2-Clause-Patent
 * Offline orchestration contract, NOT a PD1502 hardware implementation.
 * Sources: dtb10-3a9aa2f.dts:5591-5641,6488-6504,8005-8028,8555-8587;
 * KIMITK-EF-wcnss-dt-report.md and KIMITK-DV-wcnss-smd-snap-report.md.
 *
 * Invariants:
 *   VALIDATE -> POWER -> LOAD -> PAS6 -> PIL_READY -> SMEM -> SMSM
 *   -> [WIFI_CTRL -> VERSION -> NV -> CBC]
 *   -> [BT_ACL -> BT_CMD -> (optional BT_EVT if bt_evt_verified==1) -> RESET -> RESET_COMPLETE] -> READY.
 * WiFi and BT are independent clients of the shared PIL/SMEM lifetime.
 * All hardware effects are supplied by callbacks. No register access,
 * physical-pointer conversion, wire-format invention, allocation or I/O.
 * CTRL and EVT names are requested identities, not DT-proven endpoints.
 * AGY-H46 B3 fix: APPS_RIVA_BT_EVT does not exist in DTB10 or Linux
 * btqcomsmd.c (events arrive on APPS_RIVA_BT_CMD RX); BT_EVT_OPEN is
 * optional and skipped unless bt_evt_verified == 1u.
 *
 * One caller serializes each instance; separate instances share no state.
 * Callbacks must be bounded, nonblocking and non-reentrant. WAIT means
 * poll again; first=1 starts an operation, first=0 only polls it. apply()
 * must not redo effects on a poll. undo() must compensate even a failed or
 * partially acquired operation and must return DONE or an error, not WAIT.
 * A resource is recorded BEFORE its first apply, so partial failures unwind.
 * A failed undo retains that resource and its parents for an explicit stop
 * retry. There is no automatic infinite retry or premature parent shutdown.
 *
 * now_ms is caller-provided monotonic time. Deadlines use subtraction;
 * a poll cap also terminates a stalled clock. No C routine can preempt a
 * callback that violates the bounded/nonblocking contract.
 * init() is for fresh storage only; never use it to discard live resources.
 * READY means callbacks completed, not that RF/network/HCI worked on silicon.
 */
#ifndef Y35A_WCNSS_SMD_BRINGUP_V144_H
#define Y35A_WCNSS_SMD_BRINGUP_V144_H

#include <stddef.h>
#include <stdint.h>

#include "../QcomPower/y35a_pd1502_mem_guard_v144.h"
#include "y35a_wcnss_pas6_ctrl_v144.h"

#ifndef Y35A_WCNSS_BRINGUP_ENABLE
#define Y35A_WCNSS_BRINGUP_ENABLE 0
#endif
#ifndef Y35A_WCNSS_BRINGUP_WIFI_ENABLE
#define Y35A_WCNSS_BRINGUP_WIFI_ENABLE 0
#endif
#ifndef Y35A_WCNSS_BRINGUP_BT_ENABLE
#define Y35A_WCNSS_BRINGUP_BT_ENABLE 0
#endif
#if (Y35A_WCNSS_BRINGUP_ENABLE != 0 && Y35A_WCNSS_BRINGUP_ENABLE != 1) || \
    (Y35A_WCNSS_BRINGUP_WIFI_ENABLE != 0 && Y35A_WCNSS_BRINGUP_WIFI_ENABLE != 1) || \
    (Y35A_WCNSS_BRINGUP_BT_ENABLE != 0 && Y35A_WCNSS_BRINGUP_BT_ENABLE != 1)
#error "WCNSS bringup gates must be 0 or 1"
#endif

#ifdef __cplusplus
extern "C" {
#endif

#define Y35A_WCNSS_BRINGUP_OK 0
#define Y35A_WCNSS_BRINGUP_WAIT 1
#define Y35A_WCNSS_BRINGUP_ERR_DISABLED (-5100)
#define Y35A_WCNSS_BRINGUP_ERR_ARG (-5101)
#define Y35A_WCNSS_BRINGUP_ERR_STATE (-5102)
#define Y35A_WCNSS_BRINGUP_ERR_MEMORY (-5103)
#define Y35A_WCNSS_BRINGUP_ERR_FIRMWARE (-5104)
#define Y35A_WCNSS_BRINGUP_ERR_PIL (-5105)
#define Y35A_WCNSS_BRINGUP_ERR_SMEM (-5106)
#define Y35A_WCNSS_BRINGUP_ERR_CHANNEL (-5107)
#define Y35A_WCNSS_BRINGUP_ERR_TIMEOUT (-5108)
#define Y35A_WCNSS_BRINGUP_ERR_ROLLBACK (-5109)

/* DT metadata, never dereferenced. DT is not a safe-register allowlist. */
#define Y35A_WCNSS_BRINGUP_SMEM_BASE 0x86300000ULL
#define Y35A_WCNSS_BRINGUP_SMEM_SIZE 0x00100000ULL
#define Y35A_WCNSS_BRINGUP_PIL_BASE 0x8bd00000ULL
#define Y35A_WCNSS_BRINGUP_PIL_SIZE 0x00600000ULL
/* AGY-H3-08: cap segment placement at PAS6 MEM_SETUP size (0x5e0000),
 * excluding the 0x20000 reserved tail [0x8c2e0000, 0x8c300000).
 * UNVERIFIED_ON_PD1502 whether TZ/firmware touches the excluded tail. */
#define Y35A_WCNSS_BRINGUP_PIL_SETUP_SIZE Y35A_WCNSS_PAS6_SETUP_SIZE

Y35A_PD1502_MEM_STATIC_ASSERT(Y35A_WCNSS_BRINGUP_SMEM_BASE == Y35A_PD1502_MEM_SMEM_START, "SMEM base mismatch");
Y35A_PD1502_MEM_STATIC_ASSERT(Y35A_WCNSS_BRINGUP_SMEM_SIZE == Y35A_PD1502_MEM_SMEM_BYTES, "SMEM size mismatch");
Y35A_PD1502_MEM_STATIC_ASSERT(Y35A_WCNSS_BRINGUP_PIL_BASE == Y35A_PD1502_MEM_WCNSS_START, "PIL base mismatch");
Y35A_PD1502_MEM_STATIC_ASSERT(Y35A_WCNSS_BRINGUP_PIL_SIZE == Y35A_PD1502_MEM_WCNSS_BYTES, "PIL carveout mismatch");
Y35A_PD1502_MEM_STATIC_ASSERT(Y35A_WCNSS_BRINGUP_PIL_BASE == Y35A_WCNSS_PAS6_BASE, "PAS6 base mismatch");
Y35A_PD1502_MEM_STATIC_ASSERT(Y35A_WCNSS_BRINGUP_PIL_SIZE == Y35A_WCNSS_PAS6_CARVEOUT_SIZE, "PAS6 carveout mismatch");
Y35A_PD1502_MEM_STATIC_ASSERT(Y35A_WCNSS_BRINGUP_PIL_SETUP_SIZE <= Y35A_WCNSS_BRINGUP_PIL_SIZE, "PAS6 setup exceeds carveout");
#define Y35A_WCNSS_BRINGUP_PRONTO_BASE 0x0a21b000ULL
#define Y35A_WCNSS_BRINGUP_PRONTO_SIZE 0x00003000ULL
#define Y35A_WCNSS_BRINGUP_PAS_ID 6u
#define Y35A_WCNSS_BRINGUP_SMD_EDGE 6u
#define Y35A_WCNSS_BRINGUP_PIL_SMEM_ID 0x1a6u
#define Y35A_WCNSS_BRINGUP_WIFI_MASK 1u
#define Y35A_WCNSS_BRINGUP_BT_MASK 2u
#define Y35A_WCNSS_BRINGUP_MAX_SEGMENTS 16u
#define Y35A_WCNSS_BRINGUP_MAX_GUARDS 8u
#define Y35A_WCNSS_BRINGUP_MAX_RESOURCES 8u
#define Y35A_WCNSS_BRINGUP_WIFI_PORT "APPS_RIVA_CTRL"
#define Y35A_WCNSS_BRINGUP_BT_ACL_PORT "APPS_RIVA_BT_ACL"
#define Y35A_WCNSS_BRINGUP_BT_CMD_PORT "APPS_RIVA_BT_CMD"
#define Y35A_WCNSS_BRINGUP_BT_EVT_PORT "APPS_RIVA_BT_EVT"

typedef struct {
    uint64_t base;
    uint64_t size;
} y35a_wcnss_bringup_range_t;

typedef enum {
    Y35A_WCNSS_BRINGUP_OFF = 0,
    Y35A_WCNSS_BRINGUP_RUNNING,
    Y35A_WCNSS_BRINGUP_READY,
    Y35A_WCNSS_BRINGUP_FAULT
} y35a_wcnss_bringup_state_t;

typedef enum {
    Y35A_WCNSS_BRINGUP_VALIDATE = 0,
    Y35A_WCNSS_BRINGUP_POWER,
    Y35A_WCNSS_BRINGUP_PIL_LOAD,
    Y35A_WCNSS_BRINGUP_PIL_AUTH_RESET,
    Y35A_WCNSS_BRINGUP_PIL_READY,
    Y35A_WCNSS_BRINGUP_SMEM_ATTACH,
    Y35A_WCNSS_BRINGUP_SMSM_READY,
    Y35A_WCNSS_BRINGUP_WIFI_OPEN,
    Y35A_WCNSS_BRINGUP_WIFI_VERSION,
    Y35A_WCNSS_BRINGUP_WIFI_NV,
    Y35A_WCNSS_BRINGUP_WIFI_CBC,
    Y35A_WCNSS_BRINGUP_BT_ACL_OPEN,
    Y35A_WCNSS_BRINGUP_BT_CMD_OPEN,
    Y35A_WCNSS_BRINGUP_BT_EVT_OPEN,
    Y35A_WCNSS_BRINGUP_BT_RESET,
    Y35A_WCNSS_BRINGUP_BT_RESET_COMPLETE,
    Y35A_WCNSS_BRINGUP_OP_COUNT
} y35a_wcnss_bringup_op_t;

typedef struct {
    unsigned runtime_enable;
    unsigned wifi_enable;
    unsigned bt_enable;
    unsigned layout_verified;
    unsigned firmware_verified;
    unsigned bt_evt_verified;
    uint64_t stage_timeout_ms;
    uint64_t total_timeout_ms;
    unsigned max_polls;
    y35a_wcnss_bringup_range_t smem;
    y35a_wcnss_bringup_range_t pil;
    /* Relocated, verified PT_LOAD memory ranges, including zero-fill.
     * No guessed rebase: validate callback must check MDT/PAS relocation,
 * source lengths, entrypoint, hashes and required split files itself.
 * For WiFi it also validates the board-specific NV/config inputs; no
 * success is implied by finding the generic firmware filename alone.
     * AGY-H3-08: only the exact pinned relocated PH7/PH8 pure-BSS alias
     * (0x8c1ed680, sizes 0x37cf8/0x21c44, y35a_wcnss_pas6_is_ph78_bss_alias)
     * may overlap; validate callback MUST still verify filesz == 0 for both
     * PH7 and PH8. Segments are capped at PAS6_SETUP_SIZE (0x5e0000),
     * excluding the 0x20000 tail. All other overlaps are rejected. */
    unsigned segment_count;
    y35a_wcnss_bringup_range_t segments[Y35A_WCNSS_BRINGUP_MAX_SEGMENTS];
    /* Extra runtime reservations, including dynamically placed regions.
     * All 14 y35a_pd1502_mem_guard_v144.h regions (13 non-WCNSS) are
     * checked independently. */
    unsigned guard_count;
    y35a_wcnss_bringup_range_t guards[Y35A_WCNSS_BRINGUP_MAX_GUARDS];
} y35a_wcnss_bringup_config_t;

typedef struct {
    void *ctx;
    int (*apply)(void *ctx, y35a_wcnss_bringup_op_t op, unsigned first,
                 const y35a_wcnss_bringup_config_t *config);
    int (*undo)(void *ctx, y35a_wcnss_bringup_op_t acquired_op,
                const y35a_wcnss_bringup_config_t *config);
} y35a_wcnss_bringup_ops_t;

typedef struct {
    y35a_wcnss_bringup_state_t state;
    y35a_wcnss_bringup_config_t config;
    y35a_wcnss_bringup_ops_t ops;
    y35a_wcnss_bringup_op_t resources[Y35A_WCNSS_BRINGUP_MAX_RESOURCES];
    unsigned resource_count;
    unsigned cursor;
    unsigned entered;
    unsigned polls;
    unsigned busy;
    unsigned ready_mask;
    uint64_t begin_ms;
    uint64_t stage_ms;
    uint64_t last_ms;
    int cause;
    int rollback_error;
} y35a_wcnss_bringup_t;

static inline void y35a_wcnss_bringup_config_init(y35a_wcnss_bringup_config_t *c)
{
#ifdef __cplusplus
    y35a_wcnss_bringup_config_t zero = {};
#else
    y35a_wcnss_bringup_config_t zero = {0};
#endif
    if (c == NULL) return;
    *c = zero;
    c->smem.base = Y35A_WCNSS_BRINGUP_SMEM_BASE;
    c->smem.size = Y35A_WCNSS_BRINGUP_SMEM_SIZE;
    c->pil.base = Y35A_WCNSS_BRINGUP_PIL_BASE;
    c->pil.size = Y35A_WCNSS_BRINGUP_PIL_SIZE;
    c->stage_timeout_ms = 10000u; /* DT proxy-timeout; policy for all stages */
    c->total_timeout_ms = 60000u;
    c->max_polls = 1024u;
}

static inline void y35a_wcnss_bringup_init(y35a_wcnss_bringup_t *s)
{
    /* C++ cannot initialize an enum member from an integer aggregate. */
    if (s == NULL) return;
    s->state = Y35A_WCNSS_BRINGUP_OFF;
    y35a_wcnss_bringup_config_init(&s->config);
    s->ops.ctx = NULL;
    s->ops.apply = NULL;
    s->ops.undo = NULL;
    s->resource_count = 0u;
    s->cursor = 0u;
    s->entered = 0u;
    s->polls = 0u;
    s->busy = 0u;
    s->ready_mask = 0u;
    s->begin_ms = 0u;
    s->stage_ms = 0u;
    s->last_ms = 0u;
    s->cause = 0;
    s->rollback_error = 0;
}

static inline int y35a_wcnss_bringup_range_valid(y35a_wcnss_bringup_range_t a)
{
    /* PD1502 physical memory is below 4 GiB; reject zero/wrap/truncation. */
    return a.base != 0u && a.size != 0u && a.base < 0x100000000ULL &&
           a.size <= 0x100000000ULL - a.base;
}

static inline int y35a_wcnss_bringup_overlap(y35a_wcnss_bringup_range_t a,
                                            y35a_wcnss_bringup_range_t b)
{
    /* Called only after range_valid; half-open adjacent ranges are legal. */
    return a.base < b.base + b.size && b.base < a.base + a.size;
}

static inline int y35a_wcnss_bringup_check_memory(const y35a_wcnss_bringup_config_t *c)
{
    const struct y35a_pd1502_mem_region *regions;
    unsigned i, j;
    if (c == NULL) return Y35A_WCNSS_BRINGUP_ERR_ARG;
    if (y35a_pd1502_mem_table_selfcheck() != Y35A_PD1502_MEM_OK)
        return Y35A_WCNSS_BRINGUP_ERR_MEMORY;
    regions = y35a_pd1502_mem_regions();
    if (!y35a_wcnss_bringup_range_valid(c->smem) ||
        !y35a_wcnss_bringup_range_valid(c->pil) ||
        y35a_wcnss_bringup_overlap(c->smem, c->pil) ||
        c->smem.base != Y35A_WCNSS_BRINGUP_SMEM_BASE ||
        c->smem.size != Y35A_WCNSS_BRINGUP_SMEM_SIZE ||
        c->pil.base != Y35A_WCNSS_BRINGUP_PIL_BASE ||
        c->pil.size != Y35A_WCNSS_BRINGUP_PIL_SIZE ||
        c->segment_count == 0u || c->segment_count > Y35A_WCNSS_BRINGUP_MAX_SEGMENTS ||
        c->guard_count > Y35A_WCNSS_BRINGUP_MAX_GUARDS)
        return Y35A_WCNSS_BRINGUP_ERR_MEMORY;
    /* AGY-H3-08: check against all 14 mem_guard regions (13 non-WCNSS). */
    for (i = 0u; i < (unsigned)Y35A_PD1502_MEM_REGION_COUNT; ++i) {
        y35a_wcnss_bringup_range_t r = {regions[i].start, regions[i].bytes};
        if (!regions[i].wcnss_self && y35a_wcnss_bringup_overlap(r, c->pil))
            return Y35A_WCNSS_BRINGUP_ERR_MEMORY;
        if (!(regions[i].start == Y35A_PD1502_MEM_SMEM_START &&
              regions[i].end_exclusive == Y35A_PD1502_MEM_SMEM_END) &&
            y35a_wcnss_bringup_overlap(r, c->smem))
            return Y35A_WCNSS_BRINGUP_ERR_MEMORY;
    }
    for (i = 0u; i < c->guard_count; ++i) {
        y35a_wcnss_bringup_range_t g = c->guards[i];
        if (!y35a_wcnss_bringup_range_valid(g) ||
            y35a_wcnss_bringup_overlap(g, c->smem) ||
            y35a_wcnss_bringup_overlap(g, c->pil))
            return Y35A_WCNSS_BRINGUP_ERR_MEMORY;
        for (j = 0u; j < (unsigned)Y35A_PD1502_MEM_REGION_COUNT; ++j) {
            y35a_wcnss_bringup_range_t r = {regions[j].start, regions[j].bytes};
            if (y35a_wcnss_bringup_overlap(g, r))
                return Y35A_WCNSS_BRINGUP_ERR_MEMORY;
        }
    }
    for (i = 0u; i < c->segment_count; ++i) {
        y35a_wcnss_bringup_range_t a = c->segments[i];
        if (!y35a_wcnss_bringup_range_valid(a) ||
            y35a_pd1502_mem_check_dma_range(a.base, a.size, 1u,
                                            Y35A_PD1502_DMA_OWNER_WCNSS) != Y35A_PD1502_MEM_OK ||
            a.base < c->pil.base ||
            a.base + a.size > c->pil.base + Y35A_WCNSS_BRINGUP_PIL_SETUP_SIZE)
            return Y35A_WCNSS_BRINGUP_ERR_MEMORY;
        for (j = 0u; j < i; ++j) {
            y35a_wcnss_bringup_range_t b = c->segments[j];
            if (y35a_wcnss_bringup_overlap(a, b) &&
                !y35a_wcnss_pas6_is_ph78_bss_alias(a.base, a.size, b.base, b.size))
                return Y35A_WCNSS_BRINGUP_ERR_MEMORY;
        }
    }
    return Y35A_WCNSS_BRINGUP_OK;
}

static inline int y35a_wcnss_bringup_is_resource(y35a_wcnss_bringup_op_t op)
{
    return op == Y35A_WCNSS_BRINGUP_POWER || op == Y35A_WCNSS_BRINGUP_PIL_LOAD ||
           op == Y35A_WCNSS_BRINGUP_PIL_AUTH_RESET || op == Y35A_WCNSS_BRINGUP_SMEM_ATTACH ||
           op == Y35A_WCNSS_BRINGUP_WIFI_OPEN || op == Y35A_WCNSS_BRINGUP_BT_ACL_OPEN ||
           op == Y35A_WCNSS_BRINGUP_BT_CMD_OPEN || op == Y35A_WCNSS_BRINGUP_BT_EVT_OPEN;
}

static inline const char *y35a_wcnss_bringup_port(y35a_wcnss_bringup_op_t op)
{
    switch (op) {
    case Y35A_WCNSS_BRINGUP_WIFI_OPEN: return Y35A_WCNSS_BRINGUP_WIFI_PORT;
    case Y35A_WCNSS_BRINGUP_BT_ACL_OPEN: return Y35A_WCNSS_BRINGUP_BT_ACL_PORT;
    case Y35A_WCNSS_BRINGUP_BT_CMD_OPEN: return Y35A_WCNSS_BRINGUP_BT_CMD_PORT;
    case Y35A_WCNSS_BRINGUP_BT_EVT_OPEN: return Y35A_WCNSS_BRINGUP_BT_EVT_PORT;
    default: return NULL;
    }
}

static inline int y35a_wcnss_bringup_op_error(y35a_wcnss_bringup_op_t op)
{
    if (op == Y35A_WCNSS_BRINGUP_VALIDATE) return Y35A_WCNSS_BRINGUP_ERR_FIRMWARE;
    if (op <= Y35A_WCNSS_BRINGUP_PIL_READY) return Y35A_WCNSS_BRINGUP_ERR_PIL;
    if (op <= Y35A_WCNSS_BRINGUP_SMSM_READY) return Y35A_WCNSS_BRINGUP_ERR_SMEM;
    return Y35A_WCNSS_BRINGUP_ERR_CHANNEL;
}

#if Y35A_WCNSS_BRINGUP_ENABLE
static inline int y35a_wcnss_bringup_priv_unwind(y35a_wcnss_bringup_t *s)
{
    while (s->resource_count != 0u) {
        y35a_wcnss_bringup_op_t op = s->resources[s->resource_count - 1u];
        int rc = s->ops.undo(s->ops.ctx, op, &s->config);
        if (rc != Y35A_WCNSS_BRINGUP_OK) {
            s->rollback_error = rc;
            return Y35A_WCNSS_BRINGUP_ERR_ROLLBACK;
        }
        --s->resource_count;
    }
    s->rollback_error = 0;
    return Y35A_WCNSS_BRINGUP_OK;
}

static inline int y35a_wcnss_bringup_priv_fail(y35a_wcnss_bringup_t *s, int cause)
{
    int rc;
    s->state = Y35A_WCNSS_BRINGUP_FAULT;
    s->ready_mask = 0u;
    s->cause = cause;
    s->busy = 1u;
    rc = y35a_wcnss_bringup_priv_unwind(s);
    s->busy = 0u;
    return rc == Y35A_WCNSS_BRINGUP_OK ? cause : rc;
}
#endif

static inline int y35a_wcnss_bringup_begin(y35a_wcnss_bringup_t *s,
    const y35a_wcnss_bringup_config_t *c, const y35a_wcnss_bringup_ops_t *ops,
    uint64_t now_ms)
{
#if !Y35A_WCNSS_BRINGUP_ENABLE
    (void)s; (void)c; (void)ops; (void)now_ms;
    return Y35A_WCNSS_BRINGUP_ERR_DISABLED;
#else
    int rc;
    if (s == NULL || c == NULL) return Y35A_WCNSS_BRINGUP_ERR_ARG;
    if (s->busy || s->state != Y35A_WCNSS_BRINGUP_OFF || s->resource_count != 0u)
        return Y35A_WCNSS_BRINGUP_ERR_STATE;
    if (c->runtime_enable == 0u || (c->wifi_enable == 0u && c->bt_enable == 0u))
        return Y35A_WCNSS_BRINGUP_ERR_DISABLED;
    if (c->runtime_enable != 1u || c->wifi_enable > 1u || c->bt_enable > 1u)
        return Y35A_WCNSS_BRINGUP_ERR_ARG;
    if ((c->wifi_enable && !Y35A_WCNSS_BRINGUP_WIFI_ENABLE) ||
        (c->bt_enable && !Y35A_WCNSS_BRINGUP_BT_ENABLE))
        return Y35A_WCNSS_BRINGUP_ERR_DISABLED;
    if (ops == NULL || ops->apply == NULL || ops->undo == NULL ||
        c->stage_timeout_ms == 0u || c->stage_timeout_ms > 10000u ||
        c->total_timeout_ms < c->stage_timeout_ms || c->total_timeout_ms > 120000u ||
        c->max_polls == 0u || c->max_polls > 100000u)
        return Y35A_WCNSS_BRINGUP_ERR_ARG;
    rc = y35a_wcnss_bringup_check_memory(c);
    if (rc != Y35A_WCNSS_BRINGUP_OK) return rc;
    if (c->layout_verified != 1u || c->firmware_verified != 1u)
        return Y35A_WCNSS_BRINGUP_ERR_FIRMWARE;
    if (c->bt_evt_verified > 1u)
        return Y35A_WCNSS_BRINGUP_ERR_ARG;
    s->config = *c;
    s->ops = *ops;
    s->begin_ms = now_ms;
    s->stage_ms = now_ms;
    s->last_ms = now_ms;
    s->cursor = 0u;
    s->entered = 0u;
    s->polls = 0u;
    s->ready_mask = 0u;
    s->cause = 0;
    s->rollback_error = 0;
    s->state = Y35A_WCNSS_BRINGUP_RUNNING;
    return Y35A_WCNSS_BRINGUP_WAIT;
#endif
}

static inline int y35a_wcnss_bringup_step(y35a_wcnss_bringup_t *s, uint64_t now_ms)
{
#if !Y35A_WCNSS_BRINGUP_ENABLE
    (void)s; (void)now_ms;
    return Y35A_WCNSS_BRINGUP_ERR_DISABLED;
#else
    y35a_wcnss_bringup_op_t op;
    unsigned first;
    int rc;
    if (s == NULL) return Y35A_WCNSS_BRINGUP_ERR_ARG;
    if (s->busy) return Y35A_WCNSS_BRINGUP_ERR_STATE;
    if (s->state == Y35A_WCNSS_BRINGUP_READY) return Y35A_WCNSS_BRINGUP_OK;
    if (s->state != Y35A_WCNSS_BRINGUP_RUNNING) return Y35A_WCNSS_BRINGUP_ERR_STATE;
    if (now_ms < s->last_ms) return y35a_wcnss_bringup_priv_fail(s, Y35A_WCNSS_BRINGUP_ERR_ARG);
    s->last_ms = now_ms;
    if (now_ms - s->begin_ms >= s->config.total_timeout_ms)
        return y35a_wcnss_bringup_priv_fail(s, Y35A_WCNSS_BRINGUP_ERR_TIMEOUT);
    /* Bounded skip: no disabled client's operation (or unverified optional
     * APPS_RIVA_BT_EVT port, absent in DTB10 and btqcomsmd.c) reaches apply(). */
    while (s->cursor < (unsigned)Y35A_WCNSS_BRINGUP_OP_COUNT) {
        if ((!s->config.wifi_enable && s->cursor >= (unsigned)Y35A_WCNSS_BRINGUP_WIFI_OPEN &&
             s->cursor <= (unsigned)Y35A_WCNSS_BRINGUP_WIFI_CBC) ||
            (!s->config.bt_enable && s->cursor >= (unsigned)Y35A_WCNSS_BRINGUP_BT_ACL_OPEN) ||
            (s->cursor == (unsigned)Y35A_WCNSS_BRINGUP_BT_EVT_OPEN &&
             s->config.bt_evt_verified != 1u)) {
            ++s->cursor;
            continue;
        }
        break;
    }
    if (s->cursor == (unsigned)Y35A_WCNSS_BRINGUP_OP_COUNT) {
        s->state = Y35A_WCNSS_BRINGUP_READY;
        return Y35A_WCNSS_BRINGUP_OK;
    }
    if (now_ms - s->stage_ms >= s->config.stage_timeout_ms || s->polls >= s->config.max_polls)
        return y35a_wcnss_bringup_priv_fail(s, Y35A_WCNSS_BRINGUP_ERR_TIMEOUT);
    op = (y35a_wcnss_bringup_op_t)s->cursor;
    first = s->entered == 0u ? 1u : 0u;
    if (first && y35a_wcnss_bringup_is_resource(op)) {
        if (s->resource_count >= Y35A_WCNSS_BRINGUP_MAX_RESOURCES)
            return y35a_wcnss_bringup_priv_fail(s, Y35A_WCNSS_BRINGUP_ERR_STATE);
        s->resources[s->resource_count++] = op;
    }
    s->entered = 1u;
    ++s->polls;
    s->busy = 1u;
    rc = s->ops.apply(s->ops.ctx, op, first, &s->config);
    s->busy = 0u;
    if (rc == Y35A_WCNSS_BRINGUP_WAIT) return rc;
    if (rc != Y35A_WCNSS_BRINGUP_OK)
        return y35a_wcnss_bringup_priv_fail(s, y35a_wcnss_bringup_op_error(op));
    if (op == Y35A_WCNSS_BRINGUP_WIFI_CBC) s->ready_mask |= Y35A_WCNSS_BRINGUP_WIFI_MASK;
    if (op == Y35A_WCNSS_BRINGUP_BT_RESET_COMPLETE) s->ready_mask |= Y35A_WCNSS_BRINGUP_BT_MASK;
    ++s->cursor;
    s->entered = 0u;
    s->polls = 0u;
    s->stage_ms = now_ms;
    /* Publish READY only on the next step, after the shared total deadline. */
    return Y35A_WCNSS_BRINGUP_WAIT;
#endif
}

static inline int y35a_wcnss_bringup_stop(y35a_wcnss_bringup_t *s)
{
#if !Y35A_WCNSS_BRINGUP_ENABLE
    (void)s;
    return Y35A_WCNSS_BRINGUP_ERR_DISABLED;
#else
    int rc;
    if (s == NULL) return Y35A_WCNSS_BRINGUP_ERR_ARG;
    if (s->busy) return Y35A_WCNSS_BRINGUP_ERR_STATE;
    s->busy = 1u;
    s->ready_mask = 0u;
    rc = y35a_wcnss_bringup_priv_unwind(s);
    s->state = rc == Y35A_WCNSS_BRINGUP_OK ? Y35A_WCNSS_BRINGUP_OFF : Y35A_WCNSS_BRINGUP_FAULT;
    s->busy = 0u;
    return rc;
#endif
}

#ifdef __cplusplus
}
#endif
#endif /* Y35A_WCNSS_SMD_BRINGUP_V144_H */
