#ifndef Y35A_A306_RING_FENCE_CORE_V1_H
#define Y35A_A306_RING_FENCE_CORE_V1_H

/*
 * y35a_a306_ring_fence_core_v1.h
 *
 * Adreno 306 (MSM8916, a3xx revn 307) ring-buffer / IB1 / fence scheduling
 * core. Pure state machine over a caller-owned uint32_t ring array plus an
 * explicit caller-supplied fence memory callback pair. Zero dynamic
 * allocation, zero implicit hardware access: this header never touches a
 * register, never issues a barrier and never dereferences anything except
 * the caller's ring words and the caller's fence callbacks.
 *
 * Reuse (no duplicate symbols):
 *   - y35a_a306_pm4_v1.h supplies the Type-0 / Type-3 header encoders, the
 *     opcode payload table, y35a_a306_pm4_dma_span() and the GR0 window.
 *   - All new identifiers use the y35a_a306_rf_ / Y35A_A306_RF_ prefix.
 *
 * Evidence status: every opcode and packet form below inherits the
 * UNVERIFIED_ON_A306_SILICON marker from y35a_a306_pm4_v1.h. The IB1
 * opcode pair is exposed explicitly:
 *   - CP_INDIRECT_BUFFER_PFD (0x37): the form the a3xx driver uses.
 *   - CP_INDIRECT_BUFFER_PFE (0x3f): the form named by the task; Linux
 *     adreno_pm4.xml labels this variant "A5XX", so it is accepted by the
 *     same validator but must be treated as unproven on a306.
 * Both forms carry { address_lo, words } and share one validator.
 *
 * Ring model:
 *   - capacity is a power of two in [8, 2^30] dwords; rptr and wptr are
 *     dword indices in [0, capacity).
 *   - One slot is always kept free: used = (wptr - rptr) mod capacity and
 *     free = capacity - 1 - used, so rptr == wptr never means "full".
 *   - A packet is written contiguously. When the tail cannot hold it, CP_NOP
 *     packets fill the tail to the ring end and the packet starts at index
 *     0. A single tail slot cannot be padded (a CP_NOP packet is at least
 *     two dwords), and a packet is never left ending at capacity - 1 with
 *     rptr != 0; in both cases the write is refused as FULL until the ring
 *     drains.
 *   - While a fence is armed (pending) every command emitter and a second
 *     arm are refused as PENDING, so the ring always holds exactly one
 *     atomic fence sequence: CP_EVENT_WRITE(event), CP_WAIT_FOR_IDLE,
 *     CP_MEM_WRITE(fence_pa, token).
 *   - Fence tokens are 32-bit and compared with a signed 32-bit difference
 *     ((int32_t)(a - b) > 0), so a token comparison stays correct across the
 *     2^32 wrap. Token 0 is never issued.
 *   - A poll timeout or an impossible (ahead-of-pending) observed value
 *     latches hung; every mutating call then returns HUNG until the caller
 *     resets the ring. A published wptr is never rewritten by this header.
 */

#include <stddef.h>
#include <stdint.h>

#include "y35a_a306_pm4_v1.h"

#ifdef __cplusplus
extern "C" {
#endif

#define Y35A_A306_RF_DEFAULT_HANG_LIMIT 3u
#define Y35A_A306_RF_MAX_CAPACITY ((size_t)1 << 30)
#define Y35A_A306_RF_MAX_IB1_WORDS 0x40000000ull
#define Y35A_A306_RF_OP_CP_INDIRECT_BUFFER_PFD 0x37u
#define Y35A_A306_RF_OP_CP_INDIRECT_BUFFER_PFE 0x3fu
#define Y35A_A306_RF_UNVERIFIED_ON_A306_SILICON Y35A_A306_PM4_UNVERIFIED_ON_A306_SILICON

typedef enum {
    Y35A_A306_RF_OK = 0,
    Y35A_A306_RF_ARGUMENT,
    Y35A_A306_RF_NON_POWER_OF_TWO,
    Y35A_A306_RF_CAPACITY_RANGE,
    Y35A_A306_RF_UNALIGNED,
    Y35A_A306_RF_OVERFLOW,
    Y35A_A306_RF_RANGE,
    Y35A_A306_RF_BAD_TARGET,
    Y35A_A306_RF_RING_OVERLAP,
    Y35A_A306_RF_IB1_ZERO,
    Y35A_A306_RF_BAD_OPCODE,
    Y35A_A306_RF_BAD_COUNT,
    Y35A_A306_RF_BAD_REGISTER,
    Y35A_A306_RF_FULL,
    Y35A_A306_RF_PENDING,
    Y35A_A306_RF_HUNG,
    Y35A_A306_RF_TIMEOUT,
    Y35A_A306_RF_NOT_READY,
    Y35A_A306_RF_FENCE_AHEAD,
    Y35A_A306_RF_FENCE_EXHAUSTED,
    Y35A_A306_RF_IO
} y35a_a306_rf_status;

static inline const char *y35a_a306_rf_status_name(y35a_a306_rf_status s)
{
    switch (s) {
    case Y35A_A306_RF_OK: return "OK";
    case Y35A_A306_RF_ARGUMENT: return "ARGUMENT";
    case Y35A_A306_RF_NON_POWER_OF_TWO: return "NON_POWER_OF_TWO";
    case Y35A_A306_RF_CAPACITY_RANGE: return "CAPACITY_RANGE";
    case Y35A_A306_RF_UNALIGNED: return "UNALIGNED";
    case Y35A_A306_RF_OVERFLOW: return "OVERFLOW";
    case Y35A_A306_RF_RANGE: return "RANGE";
    case Y35A_A306_RF_BAD_TARGET: return "BAD_TARGET";
    case Y35A_A306_RF_RING_OVERLAP: return "RING_OVERLAP";
    case Y35A_A306_RF_IB1_ZERO: return "IB1_ZERO";
    case Y35A_A306_RF_BAD_OPCODE: return "BAD_OPCODE";
    case Y35A_A306_RF_BAD_COUNT: return "BAD_COUNT";
    case Y35A_A306_RF_BAD_REGISTER: return "BAD_REGISTER";
    case Y35A_A306_RF_FULL: return "FULL";
    case Y35A_A306_RF_PENDING: return "PENDING";
    case Y35A_A306_RF_HUNG: return "HUNG";
    case Y35A_A306_RF_TIMEOUT: return "TIMEOUT";
    case Y35A_A306_RF_NOT_READY: return "NOT_READY";
    case Y35A_A306_RF_FENCE_AHEAD: return "FENCE_AHEAD";
    case Y35A_A306_RF_FENCE_EXHAUSTED: return "FENCE_EXHAUSTED";
    case Y35A_A306_RF_IO: return "IO";
    }
    return "?";
}

typedef struct {
    uint32_t *words;
    size_t capacity;
    size_t rptr;
    size_t wptr;
    uint64_t base_pa;
    uint64_t iova_base;
    uint64_t iova_size;
    uint32_t next_token;
    uint32_t retired_token;
    uint32_t pending_token;
    uint32_t poll_count;
    uint32_t poll_total;
    uint32_t hang_limit;
    int pending;
    int hung;
    uint32_t packets;
    uint32_t pad_packets;
    uint32_t words_written;
    uint32_t padding_words;
    uint32_t wraps;
    y35a_a306_rf_status last_status;
} y35a_a306_rf_ring;

typedef struct {
    void *ctx;
    int (*read_word)(void *ctx, void *slot, uint32_t *out);
    int (*write_word)(void *ctx, void *slot, uint32_t value);
    void (*barrier)(void *ctx);
} y35a_a306_rf_fence_mem;

typedef struct {
    int valid;
    size_t capacity;
    size_t rptr;
    size_t wptr;
    size_t used_words;
    size_t free_words;
    uint64_t base_pa;
    uint64_t iova_base;
    uint64_t iova_size;
    uint32_t next_token;
    uint32_t retired_token;
    uint32_t pending_token;
    int pending;
    int hung;
    uint32_t poll_count;
    uint32_t poll_total;
    uint32_t hang_limit;
    uint32_t packets;
    uint32_t pad_packets;
    uint32_t words_written;
    uint32_t padding_words;
    uint32_t wraps;
    y35a_a306_rf_status last_status;
} y35a_a306_rf_snapshot;

/* ------------------------------------------------------------------ */
/* Small helpers.                                                     */
/* ------------------------------------------------------------------ */

static inline int y35a_a306_rf_is_pow2(size_t v)
{
    return v != 0 && (v & (v - 1u)) == 0;
}

/* Order-independent comparison of two 32-bit sequence numbers. Returns 1 when
 * a is newer than b, 0xffffffff when a is older than b, 0 when equal. */
static inline uint32_t y35a_a306_rf_fence_compare(uint32_t a, uint32_t b)
{
    int32_t d = (int32_t)(uint32_t)(a - b);
    if (d > 0) return 1u;
    if (d < 0) return 0xffffffffu;
    return 0u;
}

/* 1 when a is at or after b in sequence order. */
static inline int y35a_a306_rf_seq_reached(uint32_t a, uint32_t b)
{
    return y35a_a306_rf_fence_compare(a, b) != 0xffffffffu;
}

static inline y35a_a306_rf_status y35a_a306_rf_base_check(uint64_t pa, size_t capacity)
{
    if (pa == 0) return Y35A_A306_RF_BAD_TARGET;
    if ((pa & 3u) != 0) return Y35A_A306_RF_UNALIGNED;
    if (pa > UINT32_MAX) return Y35A_A306_RF_RANGE;
    if ((uint64_t)capacity - 1u > (UINT32_MAX - pa) / 4u) return Y35A_A306_RF_OVERFLOW;
    if (!y35a_a306_pm4_dma_span(pa, (uint64_t)capacity)) return Y35A_A306_RF_BAD_TARGET;
    return Y35A_A306_RF_OK;
}

static inline y35a_a306_rf_status y35a_a306_rf_window_check(uint64_t base, uint64_t size)
{
    if (size == 0) return Y35A_A306_RF_OK; /* window disabled */
    if ((base & 3u) != 0) return Y35A_A306_RF_UNALIGNED;
    if (base > UINT32_MAX) return Y35A_A306_RF_RANGE;
    if (size > (uint64_t)UINT32_MAX + 1u - base) return Y35A_A306_RF_RANGE;
    return Y35A_A306_RF_OK;
}

/* ------------------------------------------------------------------ */
/* Ring state.                                                        */
/* ------------------------------------------------------------------ */

static inline int y35a_a306_rf_ring_valid(const y35a_a306_rf_ring *ring)
{
    if (!ring || !ring->words) return 0;
    if (!y35a_a306_rf_is_pow2(ring->capacity)) return 0;
    if (ring->capacity < 8u || ring->capacity > Y35A_A306_RF_MAX_CAPACITY) return 0;
    if (ring->rptr >= ring->capacity || ring->wptr >= ring->capacity) return 0;
    if (y35a_a306_rf_base_check(ring->base_pa, ring->capacity) != Y35A_A306_RF_OK) return 0;
    if (y35a_a306_rf_window_check(ring->iova_base, ring->iova_size) != Y35A_A306_RF_OK) return 0;
    return 1;
}

static inline size_t y35a_a306_rf_used_words(const y35a_a306_rf_ring *ring)
{
    if (!y35a_a306_rf_ring_valid(ring)) return 0;
    size_t mask = ring->capacity - 1u;
    return (ring->wptr - ring->rptr + ring->capacity) & mask;
}

static inline size_t y35a_a306_rf_free_words(const y35a_a306_rf_ring *ring)
{
    if (!y35a_a306_rf_ring_valid(ring)) return 0;
    return ring->capacity - 1u - y35a_a306_rf_used_words(ring);
}

/* Validates every argument first; on failure the previous state is kept. */
static inline y35a_a306_rf_status y35a_a306_rf_ring_init(
    y35a_a306_rf_ring *ring, uint32_t *words, size_t capacity, uint64_t base_pa,
    uint64_t iova_base, uint64_t iova_size, uint32_t hang_limit)
{
    if (!ring || !words) return Y35A_A306_RF_ARGUMENT;
    if (!y35a_a306_rf_is_pow2(capacity)) return Y35A_A306_RF_NON_POWER_OF_TWO;
    if (capacity < 8u || capacity > Y35A_A306_RF_MAX_CAPACITY) return Y35A_A306_RF_CAPACITY_RANGE;
    y35a_a306_rf_status s = y35a_a306_rf_base_check(base_pa, capacity);
    if (s != Y35A_A306_RF_OK) return s;
    s = y35a_a306_rf_window_check(iova_base, iova_size);
    if (s != Y35A_A306_RF_OK) return s;

    ring->words = words;
    ring->capacity = capacity;
    ring->rptr = 0;
    ring->wptr = 0;
    ring->base_pa = base_pa;
    ring->iova_base = (iova_size == 0) ? 0 : iova_base;
    ring->iova_size = iova_size;
    ring->next_token = 0;
    ring->retired_token = 0;
    ring->pending_token = 0;
    ring->poll_count = 0;
    ring->poll_total = 0;
    ring->hang_limit = hang_limit ? hang_limit : Y35A_A306_RF_DEFAULT_HANG_LIMIT;
    ring->pending = 0;
    ring->hung = 0;
    ring->packets = 0;
    ring->pad_packets = 0;
    ring->words_written = 0;
    ring->padding_words = 0;
    ring->wraps = 0;
    ring->last_status = Y35A_A306_RF_OK;
    return Y35A_A306_RF_OK;
}

/* Clears pointers, counters and the hung latch; keeps geometry, the IOVA
 * window and the hang limit. Ring words are left untouched. */
static inline y35a_a306_rf_status y35a_a306_rf_ring_reset(y35a_a306_rf_ring *ring)
{
    if (!y35a_a306_rf_ring_valid(ring)) return Y35A_A306_RF_ARGUMENT;
    ring->rptr = 0;
    ring->wptr = 0;
    ring->next_token = 0;
    ring->retired_token = 0;
    ring->pending_token = 0;
    ring->poll_count = 0;
    ring->poll_total = 0;
    ring->pending = 0;
    ring->hung = 0;
    ring->packets = 0;
    ring->pad_packets = 0;
    ring->words_written = 0;
    ring->padding_words = 0;
    ring->wraps = 0;
    ring->last_status = Y35A_A306_RF_OK;
    return Y35A_A306_RF_OK;
}

static inline y35a_a306_rf_status y35a_a306_rf_snapshot_read(
    const y35a_a306_rf_ring *ring, y35a_a306_rf_snapshot *out)
{
    if (!ring || !out) return Y35A_A306_RF_ARGUMENT;
    out->valid = y35a_a306_rf_ring_valid(ring);
    out->capacity = ring->capacity;
    out->rptr = ring->rptr;
    out->wptr = ring->wptr;
    out->used_words = y35a_a306_rf_used_words(ring);
    out->free_words = y35a_a306_rf_free_words(ring);
    out->base_pa = ring->base_pa;
    out->iova_base = ring->iova_base;
    out->iova_size = ring->iova_size;
    out->next_token = ring->next_token;
    out->retired_token = ring->retired_token;
    out->pending_token = ring->pending_token;
    out->pending = ring->pending;
    out->hung = ring->hung;
    out->poll_count = ring->poll_count;
    out->poll_total = ring->poll_total;
    out->hang_limit = ring->hang_limit;
    out->packets = ring->packets;
    out->pad_packets = ring->pad_packets;
    out->words_written = ring->words_written;
    out->padding_words = ring->padding_words;
    out->wraps = ring->wraps;
    out->last_status = ring->last_status;
    return Y35A_A306_RF_OK;
}

/* Consumer progress: new_rptr may advance from rptr up to wptr, wrap-safe.
 * When it reaches wptr the ring is drained and both pointers normalize to 0. */
static inline y35a_a306_rf_status y35a_a306_rf_sync_rptr(
    y35a_a306_rf_ring *ring, size_t new_rptr)
{
    if (!y35a_a306_rf_ring_valid(ring)) return Y35A_A306_RF_ARGUMENT;
    if (ring->hung) {
        ring->last_status = Y35A_A306_RF_HUNG;
        return Y35A_A306_RF_HUNG;
    }
    if (new_rptr >= ring->capacity) {
        ring->last_status = Y35A_A306_RF_RANGE;
        return Y35A_A306_RF_RANGE;
    }
    size_t mask = ring->capacity - 1u;
    size_t advance = (new_rptr - ring->rptr + ring->capacity) & mask;
    if (advance > y35a_a306_rf_used_words(ring)) {
        ring->last_status = Y35A_A306_RF_RANGE;
        return Y35A_A306_RF_RANGE;
    }
    if (new_rptr == ring->wptr) {
        ring->rptr = 0;
        ring->wptr = 0;
    } else {
        ring->rptr = new_rptr;
    }
    ring->last_status = Y35A_A306_RF_OK;
    return Y35A_A306_RF_OK;
}

/* ------------------------------------------------------------------ */
/* Target validation (CP_MEM_WRITE / fence word / IB1).               */
/* ------------------------------------------------------------------ */

static inline int y35a_a306_rf_spans_overlap(uint64_t a, uint64_t aw, uint64_t b, uint64_t bw)
{
    uint64_t a0 = a, a1 = a + 4u * aw;
    uint64_t b0 = b, b1 = b + 4u * bw;
    return a0 < b1 && b0 < a1;
}

/* Generic 32-bit DMA target: non-zero, aligned, inside the 32-bit space,
 * outside GR0 and outside the ring's own span. */
static inline y35a_a306_rf_status y35a_a306_rf_target_check(
    const y35a_a306_rf_ring *ring, uint64_t pa, uint64_t words)
{
    if (!y35a_a306_rf_ring_valid(ring)) return Y35A_A306_RF_ARGUMENT;
    if (words > UINT64_MAX / 4u) return Y35A_A306_RF_OVERFLOW;
    if (words > Y35A_A306_RF_MAX_IB1_WORDS) return Y35A_A306_RF_RANGE;
    if (pa == 0 || words == 0) return Y35A_A306_RF_BAD_TARGET;
    if ((pa & 3u) != 0) return Y35A_A306_RF_UNALIGNED;
    if (pa > UINT32_MAX) return Y35A_A306_RF_RANGE;
    if (words - 1u > (UINT32_MAX - pa) / 4u) return Y35A_A306_RF_OVERFLOW;
    if (!y35a_a306_pm4_dma_span(pa, words)) return Y35A_A306_RF_BAD_TARGET;
    if (y35a_a306_rf_spans_overlap(pa, words, ring->base_pa, (uint64_t)ring->capacity)) {
        return Y35A_A306_RF_RING_OVERLAP;
    }
    return Y35A_A306_RF_OK;
}

/* IB1 reference: 4-byte aligned, non-zero size, inside the 32-bit IOVA
 * space without overflow, outside GR0, outside the ring span, and wholly
 * inside the configured IOVA window (when one is configured). */
static inline y35a_a306_rf_status y35a_a306_rf_ib1_check(
    const y35a_a306_rf_ring *ring, uint64_t pa, uint64_t words)
{
    if (!y35a_a306_rf_ring_valid(ring)) return Y35A_A306_RF_ARGUMENT;
    if (words == 0) return Y35A_A306_RF_IB1_ZERO;
    y35a_a306_rf_status s = y35a_a306_rf_target_check(ring, pa, words);
    if (s == Y35A_A306_RF_OVERFLOW) return Y35A_A306_RF_RANGE;
    if (s != Y35A_A306_RF_OK) return s;
    if (ring->iova_size == 0) return Y35A_A306_RF_RANGE;
    if (pa < ring->iova_base) return Y35A_A306_RF_RANGE;
    if (pa - ring->iova_base >= ring->iova_size) return Y35A_A306_RF_RANGE;
    if (4u * words > ring->iova_size - (pa - ring->iova_base)) return Y35A_A306_RF_RANGE;
    return Y35A_A306_RF_OK;
}

/* ------------------------------------------------------------------ */
/* Ring writer internals.                                             */
/* ------------------------------------------------------------------ */

static inline size_t y35a_a306_rf_put(y35a_a306_rf_ring *ring, size_t at, uint32_t v)
{
    ring->words[at] = v;
    return (at + 1u) & (ring->capacity - 1u);
}

/* Decide where a packet of total words goes. *pad_out is the number of CP_NOP
 * filler words written before the packet at the tail of the ring. */
static inline y35a_a306_rf_status y35a_a306_rf_reserve(
    const y35a_a306_rf_ring *ring, size_t total, size_t *pad_out)
{
    size_t cap = ring->capacity;
    size_t free = y35a_a306_rf_free_words(ring);
    if (total > free) return Y35A_A306_RF_FULL;
    size_t tail = cap - ring->wptr;
    size_t pad = 0;
    if (tail < total) {
        pad = tail;
        if (pad < 2u || total + pad > free) return Y35A_A306_RF_FULL;
    } else if (ring->rptr != 0 && tail - total == 1u) {
        /* Avoid leaving the ring ending at capacity - 1 with rptr != 0. */
        pad = tail;
        if (total + pad > free) return Y35A_A306_RF_FULL;
    }
    *pad_out = pad;
    return Y35A_A306_RF_OK;
}

/* Common gate for every emitter: ring state, hung latch, pending latch,
 * then space reservation. Nothing is written before this returns OK. */
static inline y35a_a306_rf_status y35a_a306_rf_begin(
    y35a_a306_rf_ring *ring, size_t total, size_t *pad_out)
{
    if (!y35a_a306_rf_ring_valid(ring)) return Y35A_A306_RF_ARGUMENT;
    if (ring->hung) {
        ring->last_status = Y35A_A306_RF_HUNG;
        return Y35A_A306_RF_HUNG;
    }
    if (ring->pending) {
        ring->last_status = Y35A_A306_RF_PENDING;
        return Y35A_A306_RF_PENDING;
    }
    y35a_a306_rf_status s = y35a_a306_rf_reserve(ring, total, pad_out);
    if (s != Y35A_A306_RF_OK) {
        ring->last_status = s;
        return s;
    }
    return Y35A_A306_RF_OK;
}

static inline size_t y35a_a306_rf_emit_pad(y35a_a306_rf_ring *ring, size_t at, size_t pad)
{
    while (pad > 0) {
        size_t chunk = pad;
        if (chunk > Y35A_A306_PM4_MAX_COUNT) {
            chunk = (pad - Y35A_A306_PM4_MAX_COUNT == 1u)
                        ? (size_t)(Y35A_A306_PM4_MAX_COUNT - 1u)
                        : (size_t)Y35A_A306_PM4_MAX_COUNT;
        }
        /* A CP_NOP packet of chunk words is a header with count = chunk - 1
         * payload dwords; chunk is always >= 2 here. */
        at = y35a_a306_rf_put(ring, at,
                              y35a_a306_pm4_type3_header(Y35A_A306_PM4_OP_CP_NOP, chunk - 1u));
        for (size_t i = 1; i < chunk; ++i) at = y35a_a306_rf_put(ring, at, 0u);
        ring->pad_packets += 1u;
        ring->padding_words += (uint32_t)chunk;
        ring->words_written += (uint32_t)chunk;
        pad -= chunk;
    }
    return at;
}

/* Emits the pad (if any), then returns the start index for the packet. */
static inline size_t y35a_a306_rf_open(
    y35a_a306_rf_ring *ring, size_t total, size_t pad, size_t *start_out)
{
    size_t at = ring->wptr;
    if (pad > 0) at = y35a_a306_rf_emit_pad(ring, at, pad);
    if (pad > 0 || ring->wptr + total >= ring->capacity) ring->wraps += 1u;
    *start_out = at;
    return at;
}

static inline void y35a_a306_rf_close(
    y35a_a306_rf_ring *ring, size_t at, size_t total, y35a_a306_rf_status s)
{
    ring->wptr = at;
    ring->words_written += (uint32_t)total;
    ring->packets += 1u;
    ring->last_status = s;
}

static inline int y35a_a306_rf_payload_overlaps(
    const y35a_a306_rf_ring *ring, const uint32_t *payload, size_t count)
{
    uintptr_t a0 = (uintptr_t)payload;
    uintptr_t a1 = a0 + count * sizeof(uint32_t);
    uintptr_t b0 = (uintptr_t)ring->words;
    uintptr_t b1 = b0 + ring->capacity * sizeof(uint32_t);
    return a0 < b1 && b0 < a1;
}

/* Known Type-3 opcodes for this core: the four from y35a_a306_pm4_v1.h plus
 * the two IB1 forms, which are validated separately. */
static inline int y35a_a306_rf_opcode_payload(uint32_t opcode, size_t *payload)
{
    if (y35a_a306_pm4_opcode_payload(opcode, payload)) return 1;
    if (opcode == Y35A_A306_RF_OP_CP_INDIRECT_BUFFER_PFD ||
        opcode == Y35A_A306_RF_OP_CP_INDIRECT_BUFFER_PFE) {
        *payload = 2u;
        return 1;
    }
    return 0;
}

/* ------------------------------------------------------------------ */
/* Public emitters.                                                   */
/* ------------------------------------------------------------------ */

static inline y35a_a306_rf_status y35a_a306_rf_emit_type0(
    y35a_a306_rf_ring *ring, uint32_t reg, const uint32_t *payload, size_t count)
{
    if (!ring || !payload) return Y35A_A306_RF_ARGUMENT;
    if (!y35a_a306_rf_ring_valid(ring)) {
        ring->last_status = Y35A_A306_RF_ARGUMENT;
        return Y35A_A306_RF_ARGUMENT;
    }
    if (count == 0 || count > Y35A_A306_PM4_MAX_COUNT) {
        ring->last_status = Y35A_A306_RF_BAD_COUNT;
        return Y35A_A306_RF_BAD_COUNT;
    }
    if (reg > Y35A_A306_PM4_REG_INDEX_MASK ||
        count > y35a_a306_pm4_type0_max_payload(reg)) {
        ring->last_status = Y35A_A306_RF_BAD_REGISTER;
        return Y35A_A306_RF_BAD_REGISTER;
    }
    if (((uintptr_t)payload & 3u) != 0) {
        ring->last_status = Y35A_A306_RF_UNALIGNED;
        return Y35A_A306_RF_UNALIGNED;
    }
    if (y35a_a306_rf_payload_overlaps(ring, payload, count)) {
        ring->last_status = Y35A_A306_RF_RING_OVERLAP;
        return Y35A_A306_RF_RING_OVERLAP;
    }
    size_t total = count + 1u;
    size_t pad = 0;
    y35a_a306_rf_status s = y35a_a306_rf_begin(ring, total, &pad);
    if (s != Y35A_A306_RF_OK) return s;
    size_t start = 0;
    size_t at = y35a_a306_rf_open(ring, total, pad, &start);
    at = y35a_a306_rf_put(ring, at, y35a_a306_pm4_type0_header(reg, count));
    for (size_t i = 0; i < count; ++i) at = y35a_a306_rf_put(ring, at, payload[i]);
    y35a_a306_rf_close(ring, at, total, Y35A_A306_RF_OK);
    (void)start;
    return Y35A_A306_RF_OK;
}

static inline y35a_a306_rf_status y35a_a306_rf_emit_type3(
    y35a_a306_rf_ring *ring, uint32_t opcode, const uint32_t *payload, size_t count)
{
    if (!ring || !payload) return Y35A_A306_RF_ARGUMENT;
    if (!y35a_a306_rf_ring_valid(ring)) {
        ring->last_status = Y35A_A306_RF_ARGUMENT;
        return Y35A_A306_RF_ARGUMENT;
    }
    size_t need = 0;
    if (!y35a_a306_rf_opcode_payload(opcode, &need)) {
        ring->last_status = Y35A_A306_RF_BAD_OPCODE;
        return Y35A_A306_RF_BAD_OPCODE;
    }
    if (count != need) {
        ring->last_status = Y35A_A306_RF_BAD_COUNT;
        return Y35A_A306_RF_BAD_COUNT;
    }
    if (((uintptr_t)payload & 3u) != 0) {
        ring->last_status = Y35A_A306_RF_UNALIGNED;
        return Y35A_A306_RF_UNALIGNED;
    }
    if (y35a_a306_rf_payload_overlaps(ring, payload, count)) {
        ring->last_status = Y35A_A306_RF_RING_OVERLAP;
        return Y35A_A306_RF_RING_OVERLAP;
    }
    if (opcode == Y35A_A306_PM4_OP_CP_MEM_WRITE) {
        y35a_a306_rf_status s = y35a_a306_rf_target_check(ring, payload[0], 1u);
        if (s != Y35A_A306_RF_OK) {
            ring->last_status = s;
            return s;
        }
    } else if (opcode == Y35A_A306_RF_OP_CP_INDIRECT_BUFFER_PFD ||
               opcode == Y35A_A306_RF_OP_CP_INDIRECT_BUFFER_PFE) {
        y35a_a306_rf_status s = y35a_a306_rf_ib1_check(ring, payload[0], payload[1]);
        if (s != Y35A_A306_RF_OK) {
            ring->last_status = s;
            return s;
        }
    }
    size_t total = count + 1u;
    size_t pad = 0;
    y35a_a306_rf_status s = y35a_a306_rf_begin(ring, total, &pad);
    if (s != Y35A_A306_RF_OK) return s;
    size_t start = 0;
    size_t at = y35a_a306_rf_open(ring, total, pad, &start);
    at = y35a_a306_rf_put(ring, at, y35a_a306_pm4_type3_header(opcode, count));
    for (size_t i = 0; i < count; ++i) at = y35a_a306_rf_put(ring, at, payload[i]);
    y35a_a306_rf_close(ring, at, total, Y35A_A306_RF_OK);
    (void)start;
    return Y35A_A306_RF_OK;
}

static inline y35a_a306_rf_status y35a_a306_rf_emit_nop(
    y35a_a306_rf_ring *ring, uint32_t value)
{
    const uint32_t p[1] = {value};
    return y35a_a306_rf_emit_type3(ring, Y35A_A306_PM4_OP_CP_NOP, p, 1u);
}

static inline y35a_a306_rf_status y35a_a306_rf_emit_wait_for_idle(
    y35a_a306_rf_ring *ring)
{
    const uint32_t p[1] = {0u};
    return y35a_a306_rf_emit_type3(ring, Y35A_A306_PM4_OP_CP_WAIT_FOR_IDLE, p, 1u);
}

static inline y35a_a306_rf_status y35a_a306_rf_emit_event_write(
    y35a_a306_rf_ring *ring, uint32_t event)
{
    const uint32_t p[1] = {event};
    return y35a_a306_rf_emit_type3(ring, Y35A_A306_PM4_OP_CP_EVENT_WRITE, p, 1u);
}

static inline y35a_a306_rf_status y35a_a306_rf_emit_mem_write(
    y35a_a306_rf_ring *ring, uint64_t pa, uint32_t value)
{
    if (!ring) return Y35A_A306_RF_ARGUMENT;
    if (!y35a_a306_rf_ring_valid(ring)) {
        ring->last_status = Y35A_A306_RF_ARGUMENT;
        return Y35A_A306_RF_ARGUMENT;
    }
    y35a_a306_rf_status s = y35a_a306_rf_target_check(ring, pa, 1u);
    if (s != Y35A_A306_RF_OK) {
        ring->last_status = s;
        return s;
    }
    const uint32_t p[2] = {(uint32_t)pa, value};
    return y35a_a306_rf_emit_type3(ring, Y35A_A306_PM4_OP_CP_MEM_WRITE, p, 2u);
}

static inline y35a_a306_rf_status y35a_a306_rf_emit_ib1(
    y35a_a306_rf_ring *ring, uint32_t opcode, uint64_t pa, uint32_t words)
{
    if (!ring) return Y35A_A306_RF_ARGUMENT;
    if (!y35a_a306_rf_ring_valid(ring)) {
        ring->last_status = Y35A_A306_RF_ARGUMENT;
        return Y35A_A306_RF_ARGUMENT;
    }
    if (opcode != Y35A_A306_RF_OP_CP_INDIRECT_BUFFER_PFD &&
        opcode != Y35A_A306_RF_OP_CP_INDIRECT_BUFFER_PFE) {
        ring->last_status = Y35A_A306_RF_BAD_OPCODE;
        return Y35A_A306_RF_BAD_OPCODE;
    }
    y35a_a306_rf_status s = y35a_a306_rf_ib1_check(ring, pa, words);
    if (s != Y35A_A306_RF_OK) {
        ring->last_status = s;
        return s;
    }
    const uint32_t p[2] = {(uint32_t)pa, words};
    return y35a_a306_rf_emit_type3(ring, opcode, p, 2u);
}

static inline y35a_a306_rf_status y35a_a306_rf_emit_ib1_pfd(
    y35a_a306_rf_ring *ring, uint64_t pa, uint32_t words)
{
    return y35a_a306_rf_emit_ib1(ring, Y35A_A306_RF_OP_CP_INDIRECT_BUFFER_PFD, pa, words);
}

static inline y35a_a306_rf_status y35a_a306_rf_emit_ib1_pfe(
    y35a_a306_rf_ring *ring, uint64_t pa, uint32_t words)
{
    return y35a_a306_rf_emit_ib1(ring, Y35A_A306_RF_OP_CP_INDIRECT_BUFFER_PFE, pa, words);
}

/* ------------------------------------------------------------------ */
/* Fence sequence.                                                    */
/* ------------------------------------------------------------------ */

static inline y35a_a306_rf_status y35a_a306_rf_fence_arm(
    y35a_a306_rf_ring *ring, const y35a_a306_rf_fence_mem *mem, void *slot,
    uint32_t event, uint64_t fence_pa, uint32_t *token_out)
{
    if (!ring) return Y35A_A306_RF_ARGUMENT;
    if (!y35a_a306_rf_ring_valid(ring)) {
        ring->last_status = Y35A_A306_RF_ARGUMENT;
        return Y35A_A306_RF_ARGUMENT;
    }
    if (ring->hung) {
        ring->last_status = Y35A_A306_RF_HUNG;
        return Y35A_A306_RF_HUNG;
    }
    if (ring->pending) {
        ring->last_status = Y35A_A306_RF_PENDING;
        return Y35A_A306_RF_PENDING;
    }
    if (!mem || !mem->write_word || !slot) {
        ring->last_status = Y35A_A306_RF_ARGUMENT;
        return Y35A_A306_RF_ARGUMENT;
    }
    y35a_a306_rf_status s = y35a_a306_rf_target_check(ring, fence_pa, 1u);
    if (s != Y35A_A306_RF_OK) {
        ring->last_status = s;
        return s;
    }
    size_t pad = 0;
    s = y35a_a306_rf_reserve(ring, 7u, &pad);
    if (s != Y35A_A306_RF_OK) {
        ring->last_status = s;
        return s;
    }
    uint32_t candidate = ring->next_token + 1u;
    if (candidate == 0u) candidate = 1u;
    if (ring->retired_token != 0u &&
        ring->next_token != ring->retired_token && ring->next_token != 0u &&
        y35a_a306_rf_fence_compare(ring->next_token, ring->retired_token) != 1u) {
        ring->last_status = Y35A_A306_RF_FENCE_EXHAUSTED;
        return Y35A_A306_RF_FENCE_EXHAUSTED;
    }
    if (y35a_a306_rf_fence_compare(candidate, ring->retired_token) != 1u) {
        ring->last_status = Y35A_A306_RF_FENCE_EXHAUSTED;
        return Y35A_A306_RF_FENCE_EXHAUSTED;
    }
    /* Clear the fence word to the previous token before publishing. The
     * previous token is always strictly older than the new one under the
     * signed-difference comparison, even across the 2^32 wrap; clearing to 0
     * would read as "ahead" when the new token is 0xfffffffe or 0xffffffff. */
    if (mem->write_word(mem->ctx, slot, ring->next_token) != 0) {
        ring->last_status = Y35A_A306_RF_IO;
        return Y35A_A306_RF_IO;
    }
    if (mem->barrier) mem->barrier(mem->ctx);

    size_t start = 0;
    size_t at = y35a_a306_rf_open(ring, 7u, pad, &start);
    at = y35a_a306_rf_put(ring, at, y35a_a306_pm4_type3_header(Y35A_A306_PM4_OP_CP_EVENT_WRITE, 1u));
    at = y35a_a306_rf_put(ring, at, event);
    at = y35a_a306_rf_put(ring, at, y35a_a306_pm4_type3_header(Y35A_A306_PM4_OP_CP_WAIT_FOR_IDLE, 1u));
    at = y35a_a306_rf_put(ring, at, 0u);
    at = y35a_a306_rf_put(ring, at, y35a_a306_pm4_type3_header(Y35A_A306_PM4_OP_CP_MEM_WRITE, 2u));
    at = y35a_a306_rf_put(ring, at, (uint32_t)fence_pa);
    at = y35a_a306_rf_put(ring, at, candidate);
    y35a_a306_rf_close(ring, at, 7u, Y35A_A306_RF_OK);
    ring->packets += 2u; /* CP_EVENT_WRITE, CP_WAIT_FOR_IDLE, CP_MEM_WRITE */
    (void)start;

    ring->next_token = candidate;
    ring->pending_token = candidate;
    ring->pending = 1;
    ring->poll_count = 0;
    if (token_out) *token_out = candidate;
    return Y35A_A306_RF_OK;
}

/* Host-side observation of the fence word. */
static inline y35a_a306_rf_status y35a_a306_rf_fence_observe(
    y35a_a306_rf_ring *ring, uint32_t observed)
{
    if (!ring) return Y35A_A306_RF_ARGUMENT;
    if (!y35a_a306_rf_ring_valid(ring)) {
        ring->last_status = Y35A_A306_RF_ARGUMENT;
        return Y35A_A306_RF_ARGUMENT;
    }
    if (ring->hung) {
        ring->last_status = Y35A_A306_RF_HUNG;
        return Y35A_A306_RF_HUNG;
    }
    if (!ring->pending) {
        ring->last_status = Y35A_A306_RF_OK;
        return Y35A_A306_RF_OK;
    }
    uint32_t cmp = y35a_a306_rf_fence_compare(observed, ring->pending_token);
    if (cmp == 0u) {
        ring->retired_token = ring->pending_token;
        ring->pending_token = 0;
        ring->pending = 0;
        ring->poll_count = 0;
        ring->last_status = Y35A_A306_RF_OK;
        return Y35A_A306_RF_OK;
    }
    if (cmp == 0xffffffffu) {
        ring->last_status = Y35A_A306_RF_NOT_READY;
        return Y35A_A306_RF_NOT_READY;
    }
    /* Observed value newer than the only outstanding token: impossible from
     * this single-slot protocol, fail closed. */
    ring->hung = 1;
    ring->last_status = Y35A_A306_RF_FENCE_AHEAD;
    return Y35A_A306_RF_FENCE_AHEAD;
}

static inline y35a_a306_rf_status y35a_a306_rf_fence_poll(
    y35a_a306_rf_ring *ring, const y35a_a306_rf_fence_mem *mem, void *slot,
    uint32_t max_polls)
{
    if (!ring) return Y35A_A306_RF_ARGUMENT;
    if (!y35a_a306_rf_ring_valid(ring)) {
        ring->last_status = Y35A_A306_RF_ARGUMENT;
        return Y35A_A306_RF_ARGUMENT;
    }
    if (ring->hung) {
        ring->last_status = Y35A_A306_RF_HUNG;
        return Y35A_A306_RF_HUNG;
    }
    if (!ring->pending) {
        ring->last_status = Y35A_A306_RF_OK;
        return Y35A_A306_RF_OK;
    }
    if (!mem || !mem->read_word || !slot) {
        ring->last_status = Y35A_A306_RF_ARGUMENT;
        return Y35A_A306_RF_ARGUMENT;
    }
    uint32_t limit = max_polls ? max_polls : ring->hang_limit;
    for (uint32_t i = 0; i < limit; ++i) {
        uint32_t observed = 0;
        if (mem->read_word(mem->ctx, slot, &observed) != 0) {
            ring->last_status = Y35A_A306_RF_IO;
            return Y35A_A306_RF_IO;
        }
        if (mem->barrier) mem->barrier(mem->ctx);
        ring->poll_count += 1u;
        ring->poll_total += 1u;
        y35a_a306_rf_status s = y35a_a306_rf_fence_observe(ring, observed);
        if (s != Y35A_A306_RF_NOT_READY) return s;
    }
    ring->hung = 1;
    ring->last_status = Y35A_A306_RF_TIMEOUT;
    return Y35A_A306_RF_TIMEOUT;
}

#ifdef __cplusplus
}
#endif

#endif /* Y35A_A306_RING_FENCE_CORE_V1_H */
