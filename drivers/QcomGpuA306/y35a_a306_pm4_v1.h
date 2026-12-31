#ifndef Y35A_A306_PM4_V1_H
#define Y35A_A306_PM4_V1_H

/*
 * y35a_a306_pm4_v1.h
 *
 * Adreno 306 (MSM8916, a3xx revn 307) PM4 command-packet encoder, decoder and
 * in-memory ring writer. Pure memory, zero MMIO, zero dynamic allocation.
 * The header never dereferences anything except a caller-owned uint32_t ring
 * buffer (or caller-owned packet staging words). Every hardware effect is
 * left to the caller's own submitter (see KIMITK-a306-pm4-and-freedreno-plan.md).
 *
 * Evidence status: every opcode, packet-header bit layout and register offset
 * below was taken from Linux v6.12 adreno_pm4.xml / adreno_gpu.h and the
 * local verification notes, but NONE of it has been executed on PD1502
 * silicon yet. Each such constant carries the marker UNVERIFIED_ON_A306_SILICON
 * and can be queried at run time through y35a_a306_pm4_unverified_count() /
 * y35a_a306_pm4_unverified_name().
 *
 * Conventions shared with y35a_a306_m2_pm4_core_v2.h (same numbers, so both
 * headers produce byte-identical packets):
 *   - Ring is fixed at 8192 dwords (32768 bytes), rptr/wptr are dword indices.
 *   - One dword is kept free so rptr == wptr never means "full".
 *   - A packet is header + count payload dwords, count in 1..0x4000.
 *   - Type-0 header: 0x00000000 | ((count-1) << 16) | (reg & 0x7fff)
 *   - Type-3 header: 0xc0000000 | ((count-1) << 16) | ((opcode & 0xff) << 8)
 */

#include <stddef.h>
#include <stdint.h>

#ifdef __cplusplus
extern "C" {
#endif

#define Y35A_A306_PM4_UNVERIFIED_ON_A306_SILICON 1

enum {
    /* Ring geometry (dwords). */
    Y35A_A306_PM4_RING_WORDS = 8192,
    Y35A_A306_PM4_RING_BYTES = 32768,
    /* GPU register window base (byte offset origin for DMA exclusion). */
    Y35A_A306_PM4_GPU_BASE = 0x01c00000u,
    /* GR0 block base and full SMMU DT window; DMA must not land inside. */
    Y35A_A306_PM4_GR0_BASE = 0x01f00000u,
    Y35A_A306_PM4_GR0_SIZE = 0x00010000u,
    /* Packet header fields. */
    Y35A_A306_PM4_TYPE0 = 0x00000000u,
    Y35A_A306_PM4_TYPE3 = 0xc0000000u,
    Y35A_A306_PM4_TYPE_MASK = 0xc0000000u,
    Y35A_A306_PM4_MAX_COUNT = 0x4000u,
    Y35A_A306_PM4_REG_INDEX_MASK = 0x7fffu,
    Y35A_A306_PM4_OPCODE_MASK = 0xffu,
    /* Register offsets from GPU_BASE (bytes); all UNVERIFIED_ON_A306_SILICON. */
    Y35A_A306_PM4_CP_RB_RPTR_ADDR = 0x070cu,
    Y35A_A306_PM4_CP_RB_RPTR = 0x0710u,
    Y35A_A306_PM4_CP_RB_WPTR = 0x0714u,
    Y35A_A306_PM4_RBBM_STATUS = 0x00c0u
};

/* Type-3 opcodes, all UNVERIFIED_ON_A306_SILICON (Linux v6.12 adreno_pm4.xml). */
enum {
    Y35A_A306_PM4_OP_CP_NOP = 0x10u,
    Y35A_A306_PM4_OP_CP_WAIT_FOR_IDLE = 0x26u,
    Y35A_A306_PM4_OP_CP_MEM_WRITE = 0x3du,
    Y35A_A306_PM4_OP_CP_EVENT_WRITE = 0x46u
};

/* vgt_event_type values used with CP_EVENT_WRITE, UNVERIFIED_ON_A306_SILICON. */
enum {
    Y35A_A306_PM4_EVENT_HLSQ_FLUSH = 0x07u,
    Y35A_A306_PM4_EVENT_CACHE_FLUSH_TS = 0x04u,
    Y35A_A306_PM4_EVENT_WRITE_IRQ = 0x80000000u
};

typedef enum {
    Y35A_A306_PM4_OK = 0,
    Y35A_A306_PM4_ARGUMENT,
    Y35A_A306_PM4_FULL,
    Y35A_A306_PM4_PENDING,
    Y35A_A306_PM4_BAD_TYPE,
    Y35A_A306_PM4_BAD_OPCODE,
    Y35A_A306_PM4_BAD_COUNT,
    Y35A_A306_PM4_TRUNCATED,
    Y35A_A306_PM4_BAD_REGISTER,
    Y35A_A306_PM4_BAD_TARGET
} y35a_a306_pm4_status;

static inline const char *y35a_a306_pm4_status_name(y35a_a306_pm4_status s)
{
    switch (s) {
    case Y35A_A306_PM4_OK: return "OK";
    case Y35A_A306_PM4_ARGUMENT: return "ARGUMENT";
    case Y35A_A306_PM4_FULL: return "FULL";
    case Y35A_A306_PM4_PENDING: return "PENDING";
    case Y35A_A306_PM4_BAD_TYPE: return "BAD_TYPE";
    case Y35A_A306_PM4_BAD_OPCODE: return "BAD_OPCODE";
    case Y35A_A306_PM4_BAD_COUNT: return "BAD_COUNT";
    case Y35A_A306_PM4_TRUNCATED: return "TRUNCATED";
    case Y35A_A306_PM4_BAD_REGISTER: return "BAD_REGISTER";
    case Y35A_A306_PM4_BAD_TARGET: return "BAD_TARGET";
    }
    return "?";
}

/* Name of the n-th constant that is not verified on A306 silicon. */
static inline const char *y35a_a306_pm4_unverified_name(size_t n)
{
    static const char *const names[] = {
        "CP_NOP opcode 0x10",
        "CP_WAIT_FOR_IDLE opcode 0x26",
        "CP_MEM_WRITE opcode 0x3d",
        "CP_EVENT_WRITE opcode 0x46",
        "CP_EVENT_WRITE 3-dword CACHE_FLUSH_TS variant",
        "CP_RB_RPTR_ADDR offset 0x070c",
        "CP_RB_RPTR offset 0x0710",
        "CP_RB_WPTR offset 0x0714",
        "RBBM_STATUS offset 0x00c0",
        "one_reg header flag bit"
    };
    if (n >= sizeof(names) / sizeof(names[0])) return "";
    return names[n];
}

static inline size_t y35a_a306_pm4_unverified_count(void)
{
    return 10u;
}

static inline const char *y35a_a306_pm4_prov_tag(void)
{
    return "UNVERIFIED_ON_A306_SILICON";
}

/* ------------------------------------------------------------------ */
/* Encoders: header words and full packets into caller-owned words.   */
/* ------------------------------------------------------------------ */

static inline uint32_t y35a_a306_pm4_type0_header(uint32_t reg, size_t count)
{
    /* Caller must check count; this helper only packs the bit fields. */
    return Y35A_A306_PM4_TYPE0 | (((uint32_t)count - 1u) << 16) |
           (reg & Y35A_A306_PM4_REG_INDEX_MASK);
}

static inline uint32_t y35a_a306_pm4_type3_header(uint32_t opcode, size_t count)
{
    return Y35A_A306_PM4_TYPE3 | (((uint32_t)count - 1u) << 16) |
           ((opcode & Y35A_A306_PM4_OPCODE_MASK) << 8);
}

/* Largest payload a single Type-0 packet may carry for this register. */
static inline size_t y35a_a306_pm4_type0_max_payload(uint32_t reg)
{
    if (reg > Y35A_A306_PM4_REG_INDEX_MASK) return 0;
    return (size_t)(0x8000u - reg);
}

/* Encode header + payload into out (need count+1 words). Writes nothing on error. */
static inline y35a_a306_pm4_status y35a_a306_pm4_encode_type0(
    uint32_t reg, const uint32_t *payload, size_t count, uint32_t *out, size_t out_words)
{
    if (!out || !payload || count == 0 || count > Y35A_A306_PM4_MAX_COUNT) {
        if (!out) return Y35A_A306_PM4_ARGUMENT;
        if (!payload) return Y35A_A306_PM4_ARGUMENT;
        return Y35A_A306_PM4_BAD_COUNT;
    }
    if (reg > Y35A_A306_PM4_REG_INDEX_MASK) return Y35A_A306_PM4_BAD_REGISTER;
    if (count > y35a_a306_pm4_type0_max_payload(reg)) return Y35A_A306_PM4_BAD_REGISTER;
    if (out_words < count + 1u) return Y35A_A306_PM4_ARGUMENT;
    out[0] = y35a_a306_pm4_type0_header(reg, count);
    for (size_t i = 0; i < count; ++i) out[1 + i] = payload[i];
    return Y35A_A306_PM4_OK;
}

/* Known Type-3 opcodes and their exact payload size for the encoded forms. */
static inline int y35a_a306_pm4_opcode_payload(uint32_t opcode, size_t *payload)
{
    switch (opcode) {
    case Y35A_A306_PM4_OP_CP_NOP: *payload = 1; return 1;
    case Y35A_A306_PM4_OP_CP_WAIT_FOR_IDLE: *payload = 1; return 1;
    case Y35A_A306_PM4_OP_CP_MEM_WRITE: *payload = 2; return 1;
    case Y35A_A306_PM4_OP_CP_EVENT_WRITE: *payload = 1; return 1;
    }
    return 0;
}

static inline y35a_a306_pm4_status y35a_a306_pm4_encode_type3(
    uint32_t opcode, const uint32_t *payload, size_t count, uint32_t *out, size_t out_words)
{
    if (!out || !payload || count == 0) return Y35A_A306_PM4_ARGUMENT;
    size_t need = 0;
    if (!y35a_a306_pm4_opcode_payload(opcode, &need)) return Y35A_A306_PM4_BAD_OPCODE;
    if (count != need) return Y35A_A306_PM4_BAD_COUNT;
    if (out_words < count + 1u) return Y35A_A306_PM4_ARGUMENT;
    out[0] = y35a_a306_pm4_type3_header(opcode, count);
    for (size_t i = 0; i < count; ++i) out[1 + i] = payload[i];
    return Y35A_A306_PM4_OK;
}

/* ------------------------------------------------------------------ */
/* DMA target validation (32-bit address space, GR0 window excluded).  */
/* ------------------------------------------------------------------ */

static inline int y35a_a306_pm4_dma_span(uint64_t pa, uint64_t words)
{
    if (!words || (pa & 3u) || pa > UINT32_MAX) return 0;
    if (words - 1u > (UINT32_MAX - pa) / 4u) return 0;
    uint64_t end = pa + 4u * words;
    if (end <= Y35A_A306_PM4_GR0_BASE) return 1;
    if (pa >= Y35A_A306_PM4_GR0_BASE + Y35A_A306_PM4_GR0_SIZE) return 1;
    return 0;
}

/* ------------------------------------------------------------------ */
/* Header decoder and packet validator (read-only, no ring state).    */
/* ------------------------------------------------------------------ */

typedef struct {
    uint32_t type;       /* Y35A_A306_PM4_TYPE0 or TYPE3 */
    uint32_t count;      /* Payload dwords, 1..0x4000 */
    uint32_t reg;        /* Type-0 register index, else 0 */
    uint32_t opcode;     /* Type-3 opcode, else 0 */
    uint32_t header;
} y35a_a306_pm4_packet;

/* Decode a header word only. Validates count and, for Type-3, the opcode set
 * and the exact payload size of the encoded form. */
static inline y35a_a306_pm4_status y35a_a306_pm4_decode_header(
    uint32_t header, y35a_a306_pm4_packet *out)
{
    if (!out) return Y35A_A306_PM4_ARGUMENT;
    uint32_t type = header & Y35A_A306_PM4_TYPE_MASK;
    if (type != Y35A_A306_PM4_TYPE0 && type != Y35A_A306_PM4_TYPE3)
        return Y35A_A306_PM4_BAD_TYPE;
    uint32_t count = ((header >> 16) & 0x3fffu) + 1u;
    if (count > Y35A_A306_PM4_MAX_COUNT) return Y35A_A306_PM4_BAD_COUNT;
    out->type = type;
    out->count = count;
    out->reg = 0;
    out->opcode = 0;
    out->header = header;
    if (type == Y35A_A306_PM4_TYPE0) {
        uint32_t reg = header & Y35A_A306_PM4_REG_INDEX_MASK;
        if (header & 0x00008000u) return Y35A_A306_PM4_BAD_REGISTER;
        if (count > y35a_a306_pm4_type0_max_payload(reg)) return Y35A_A306_PM4_BAD_REGISTER;
        out->reg = reg;
    } else {
        if (header & 0x000000ffu) return Y35A_A306_PM4_BAD_OPCODE;
        uint32_t op = (header >> 8) & Y35A_A306_PM4_OPCODE_MASK;
        size_t need = 0;
        if (!y35a_a306_pm4_opcode_payload(op, &need)) return Y35A_A306_PM4_BAD_OPCODE;
        if (count != need) return Y35A_A306_PM4_BAD_COUNT;
        out->opcode = op;
    }
    return Y35A_A306_PM4_OK;
}

/* Validate one complete packet (header + payload) in memory. */
static inline y35a_a306_pm4_status y35a_a306_pm4_validate_packet(
    const uint32_t *words, size_t available, y35a_a306_pm4_packet *out)
{
    if (!words || !out) return Y35A_A306_PM4_ARGUMENT;
    y35a_a306_pm4_packet p;
    y35a_a306_pm4_status s = y35a_a306_pm4_decode_header(words[0], &p);
    if (s != Y35A_A306_PM4_OK) return s;
    if (available < (size_t)p.count + 1u) return Y35A_A306_PM4_TRUNCATED;
    if (p.type == Y35A_A306_PM4_TYPE3) {
        if (p.opcode == Y35A_A306_PM4_OP_CP_MEM_WRITE) {
            uint64_t pa = words[1];
            if (!y35a_a306_pm4_dma_span(pa, 1)) return Y35A_A306_PM4_BAD_TARGET;
        }
    }
    *out = p;
    return Y35A_A306_PM4_OK;
}

/* Walk a dword stream of consecutive packets. On return *used is the number of
 * dwords consumed up to the first malformed packet (0 on success, or on the
 * first packet). Stops at end of stream with OK only if *used == available. */
static inline y35a_a306_pm4_status y35a_a306_pm4_validate_stream(
    const uint32_t *words, size_t available, size_t *used, uint32_t *packets_out)
{
    if (!words || !used) return Y35A_A306_PM4_ARGUMENT;
    size_t off = 0;
    uint32_t n = 0;
    while (off < available) {
        y35a_a306_pm4_packet p;
        y35a_a306_pm4_status s = y35a_a306_pm4_validate_packet(
            words + off, available - off, &p);
        if (s != Y35A_A306_PM4_OK) {
            *used = off;
            if (packets_out) *packets_out = n;
            return s;
        }
        off += (size_t)p.count + 1u;
        n += 1u;
    }
    *used = off;
    if (packets_out) *packets_out = n;
    return Y35A_A306_PM4_OK;
}

/* ------------------------------------------------------------------ */
/* Ring writer.                                                        */
/* ------------------------------------------------------------------ */

typedef struct {
    uint32_t *words;        /* Caller-owned, capacity words. */
    size_t capacity;        /* Must equal Y35A_A306_PM4_RING_WORDS. */
    size_t rptr, wptr;      /* Dword indices, both < capacity. */
    uint64_t pa;            /* Ring base physical address, 4-byte aligned. */
    int pending;            /* Non-zero while a submission is unpublished. */
    uint32_t packets;       /* Packets accepted into the ring (wraps at 2^32). */
    uint32_t words_written; /* Payload+header words written (wraps at 2^32). */
    uint32_t wraparounds;   /* Times a packet crossed the ring end. */
    y35a_a306_pm4_status last_status;
} y35a_a306_pm4_ring;

static inline void y35a_a306_pm4_ring_zero(y35a_a306_pm4_ring *ring)
{
    if (!ring) return;
    ring->words = 0;
    ring->capacity = 0;
    ring->rptr = 0;
    ring->wptr = 0;
    ring->pa = 0;
    ring->pending = 0;
    ring->packets = 0;
    ring->words_written = 0;
    ring->wraparounds = 0;
    ring->last_status = Y35A_A306_PM4_OK;
}

static inline int y35a_a306_pm4_ring_valid(const y35a_a306_pm4_ring *ring)
{
    if (!ring || !ring->words) return 0;
    if (ring->capacity != Y35A_A306_PM4_RING_WORDS) return 0;
    if (ring->rptr >= ring->capacity || ring->wptr >= ring->capacity) return 0;
    return y35a_a306_pm4_dma_span(ring->pa, Y35A_A306_PM4_RING_WORDS);
}

/* Payload must not alias the ring words (overlap test on byte spans). */
static inline int y35a_a306_pm4_separate(const y35a_a306_pm4_ring *ring,
                                         const void *src, size_t bytes)
{
    if (!ring || !ring->words || !src || !bytes) return 0;
    uintptr_t rb = (uintptr_t)ring->words;
    uintptr_t p = (uintptr_t)src;
    if ((rb & 3u) || (p & 3u)) return 0;
    if (rb > UINTPTR_MAX - (Y35A_A306_PM4_RING_BYTES - 1u)) return 0;
    if (p > UINTPTR_MAX - (bytes - 1u)) return 0;
    return p >= rb ? p - rb >= Y35A_A306_PM4_RING_BYTES : rb - p >= bytes;
}

static inline size_t y35a_a306_pm4_space(const y35a_a306_pm4_ring *ring)
{
    const size_t n = Y35A_A306_PM4_RING_WORDS;
    return (ring->rptr + n - ring->wptr - 1u) % n;
}

/* Internal: validate and reserve a packet of total_words (header + payload)
 * without touching ring words. Returns OK and leaves the ring untouched. */
static inline y35a_a306_pm4_status y35a_a306_pm4_ring_check(
    y35a_a306_pm4_ring *ring, size_t total_words)
{
    if (!y35a_a306_pm4_ring_valid(ring) || total_words < 2u ||
        total_words - 1u > Y35A_A306_PM4_MAX_COUNT) {
        if (ring) ring->last_status = Y35A_A306_PM4_ARGUMENT;
        return Y35A_A306_PM4_ARGUMENT;
    }
    if (ring->pending) {
        ring->last_status = Y35A_A306_PM4_PENDING;
        return Y35A_A306_PM4_PENDING;
    }
    if (total_words > y35a_a306_pm4_space(ring)) {
        ring->last_status = Y35A_A306_PM4_FULL;
        return Y35A_A306_PM4_FULL;
    }
    return Y35A_A306_PM4_OK;
}

/* Internal: write header and payload at wptr with wraparound. The caller has
 * already passed ring_check for header + count words. */
static inline void y35a_a306_pm4_ring_write(
    y35a_a306_pm4_ring *ring, uint32_t header, const uint32_t *payload, size_t count)
{
    const size_t n = Y35A_A306_PM4_RING_WORDS;
    const size_t start = ring->wptr;
    const size_t total = count + 1u;
    size_t pos = start;
    ring->words[pos] = header;
    pos = (pos + 1u) % n;
    for (size_t i = 0; i < count; ++i) {
        ring->words[pos] = payload[i];
        pos = (pos + 1u) % n;
    }
    ring->wptr = pos;
    ring->packets += 1u;
    ring->words_written += (uint32_t)total;
    if (start + total > n) ring->wraparounds += 1u;
    ring->last_status = Y35A_A306_PM4_OK;
}

/* Append a prebuilt header+payload stream. All-or-nothing: on any error
 * neither words nor wptr change. */
static inline y35a_a306_pm4_status y35a_a306_pm4_append_raw(
    y35a_a306_pm4_ring *ring, const uint32_t *packet, size_t packet_words)
{
    if (!ring || !packet || packet_words < 2u) {
        if (ring) ring->last_status = Y35A_A306_PM4_ARGUMENT;
        return Y35A_A306_PM4_ARGUMENT;
    }
    if (!y35a_a306_pm4_separate(ring, packet, packet_words * sizeof(uint32_t))) {
        ring->last_status = Y35A_A306_PM4_ARGUMENT;
        return Y35A_A306_PM4_ARGUMENT;
    }
    y35a_a306_pm4_packet decoded;
    y35a_a306_pm4_status s = y35a_a306_pm4_validate_packet(packet, packet_words, &decoded);
    if (s != Y35A_A306_PM4_OK) {
        ring->last_status = s;
        return s;
    }
    if ((size_t)decoded.count + 1u != packet_words) {
        ring->last_status = Y35A_A306_PM4_BAD_COUNT;
        return Y35A_A306_PM4_BAD_COUNT;
    }
    s = y35a_a306_pm4_ring_check(ring, packet_words);
    if (s != Y35A_A306_PM4_OK) return s;
    y35a_a306_pm4_ring_write(ring, packet[0], packet + 1u, decoded.count);
    return Y35A_A306_PM4_OK;
}

/* Type-0 register packet into the ring. */
static inline y35a_a306_pm4_status y35a_a306_pm4_ring_type0(
    y35a_a306_pm4_ring *ring, uint32_t reg, const uint32_t *payload, size_t count)
{
    if (!ring) return Y35A_A306_PM4_ARGUMENT;
    if (!payload || count == 0 || count > Y35A_A306_PM4_MAX_COUNT) {
        ring->last_status = Y35A_A306_PM4_ARGUMENT;
        return Y35A_A306_PM4_ARGUMENT;
    }
    if (reg > Y35A_A306_PM4_REG_INDEX_MASK ||
        count > y35a_a306_pm4_type0_max_payload(reg)) {
        ring->last_status = Y35A_A306_PM4_BAD_REGISTER;
        return Y35A_A306_PM4_BAD_REGISTER;
    }
    if (!y35a_a306_pm4_separate(ring, payload, count * sizeof(uint32_t))) {
        ring->last_status = Y35A_A306_PM4_ARGUMENT;
        return Y35A_A306_PM4_ARGUMENT;
    }
    y35a_a306_pm4_status s = y35a_a306_pm4_ring_check(ring, count + 1u);
    if (s != Y35A_A306_PM4_OK) return s;
    y35a_a306_pm4_ring_write(ring, y35a_a306_pm4_type0_header(reg, count), payload, count);
    return Y35A_A306_PM4_OK;
}

/* Type-3 packet into the ring with an explicit payload stream. */
static inline y35a_a306_pm4_status y35a_a306_pm4_ring_type3(
    y35a_a306_pm4_ring *ring, uint32_t opcode, const uint32_t *payload, size_t count)
{
    if (!ring) return Y35A_A306_PM4_ARGUMENT;
    size_t need = 0;
    if (!y35a_a306_pm4_opcode_payload(opcode, &need)) {
        ring->last_status = Y35A_A306_PM4_BAD_OPCODE;
        return Y35A_A306_PM4_BAD_OPCODE;
    }
    if (!payload || count != need) {
        ring->last_status = Y35A_A306_PM4_ARGUMENT;
        return Y35A_A306_PM4_ARGUMENT;
    }
    if (!y35a_a306_pm4_separate(ring, payload, count * sizeof(uint32_t))) {
        ring->last_status = Y35A_A306_PM4_ARGUMENT;
        return Y35A_A306_PM4_ARGUMENT;
    }
    y35a_a306_pm4_status s = y35a_a306_pm4_ring_check(ring, count + 1u);
    if (s != Y35A_A306_PM4_OK) return s;
    y35a_a306_pm4_ring_write(ring, y35a_a306_pm4_type3_header(opcode, count), payload, count);
    return Y35A_A306_PM4_OK;
}

static inline y35a_a306_pm4_status y35a_a306_pm4_ring_cp_nop(
    y35a_a306_pm4_ring *ring, uint32_t marker)
{
    return y35a_a306_pm4_ring_type3(ring, Y35A_A306_PM4_OP_CP_NOP, &marker, 1);
}

static inline y35a_a306_pm4_status y35a_a306_pm4_ring_cp_wait_for_idle(
    y35a_a306_pm4_ring *ring)
{
    const uint32_t dummy = 0;
    return y35a_a306_pm4_ring_type3(ring, Y35A_A306_PM4_OP_CP_WAIT_FOR_IDLE, &dummy, 1);
}

static inline int y35a_a306_pm4_write_target(const y35a_a306_pm4_ring *ring, uint64_t pa)
{
    if (!ring || !y35a_a306_pm4_dma_span(pa, 1)) return 0;
    return pa < ring->pa || pa - ring->pa >= Y35A_A306_PM4_RING_BYTES;
}

/* CP_MEM_WRITE, A3xx single-address-dword form: payload {addr_lo, value}. */
static inline y35a_a306_pm4_status y35a_a306_pm4_ring_cp_mem_write(
    y35a_a306_pm4_ring *ring, uint64_t pa, uint32_t value)
{
    if (!y35a_a306_pm4_write_target(ring, pa)) {
        if (ring) ring->last_status = Y35A_A306_PM4_BAD_TARGET;
        return Y35A_A306_PM4_BAD_TARGET;
    }
    const uint32_t payload[2] = {(uint32_t)pa, value};
    return y35a_a306_pm4_ring_type3(ring, Y35A_A306_PM4_OP_CP_MEM_WRITE, payload, 2);
}

/* CP_EVENT_WRITE, single-dword event-id form only (3-dword variant unverified). */
static inline y35a_a306_pm4_status y35a_a306_pm4_ring_cp_event_write(
    y35a_a306_pm4_ring *ring, uint32_t event_id)
{
    return y35a_a306_pm4_ring_type3(ring, Y35A_A306_PM4_OP_CP_EVENT_WRITE, &event_id, 1);
}

/* Walk the live ring interval [rptr, wptr) with wraparound. */
static inline y35a_a306_pm4_status y35a_a306_pm4_validate_ring(
    const y35a_a306_pm4_ring *ring, size_t *consumed, uint32_t *packets_out)
{
    if (!y35a_a306_pm4_ring_valid(ring) || !consumed) return Y35A_A306_PM4_ARGUMENT;
    if (ring->pending) return Y35A_A306_PM4_PENDING;
    const size_t n = Y35A_A306_PM4_RING_WORDS;
    size_t live = (ring->wptr + n - ring->rptr) % n;
    size_t off = 0;
    uint32_t count = 0;
    y35a_a306_pm4_status result = Y35A_A306_PM4_OK;
    while (off < live) {
        uint32_t header = ring->words[(ring->rptr + off) % n];
        y35a_a306_pm4_packet p;
        y35a_a306_pm4_status s = y35a_a306_pm4_decode_header(header, &p);
        if (s != Y35A_A306_PM4_OK) {
            result = s;
            break;
        }
        if (live - off < (size_t)p.count + 1u) {
            result = Y35A_A306_PM4_TRUNCATED;
            break;
        }
        if (p.type == Y35A_A306_PM4_TYPE3 && p.opcode == Y35A_A306_PM4_OP_CP_MEM_WRITE) {
            uint32_t pa = ring->words[(ring->rptr + off + 1u) % n];
            if (!y35a_a306_pm4_dma_span(pa, 1)) {
                result = Y35A_A306_PM4_BAD_TARGET;
                break;
            }
        }
        off += (size_t)p.count + 1u;
        count += 1u;
    }
    *consumed = off;
    if (packets_out) *packets_out = count;
    return result;
}

/* ------------------------------------------------------------------ */
/* Read-only status snapshot.                                          */
/* ------------------------------------------------------------------ */

typedef struct {
    size_t rptr, wptr;      /* Dword indices at snapshot time. */
    size_t live_words;      /* (wptr - rptr) mod capacity. */
    size_t free_words;      /* Capacity - 1 - live_words. */
    int pending;
    int valid;
    uint32_t packets;
    uint32_t words_written;
    uint32_t wraparounds;
    y35a_a306_pm4_status last_status;
} y35a_a306_pm4_snapshot;

static inline y35a_a306_pm4_status y35a_a306_pm4_snapshot_read(
    const y35a_a306_pm4_ring *ring, y35a_a306_pm4_snapshot *out)
{
    if (!ring || !out) return Y35A_A306_PM4_ARGUMENT;
    y35a_a306_pm4_snapshot s;
    s.rptr = ring->rptr;
    s.wptr = ring->wptr;
    s.pending = ring->pending ? 1 : 0;
    s.valid = y35a_a306_pm4_ring_valid(ring) ? 1 : 0;
    s.packets = ring->packets;
    s.words_written = ring->words_written;
    s.wraparounds = ring->wraparounds;
    s.last_status = ring->last_status;
    const size_t n = Y35A_A306_PM4_RING_WORDS;
    if (s.valid && ring->capacity == n) {
        s.live_words = (ring->wptr + n - ring->rptr) % n;
        s.free_words = n - 1u - s.live_words;
    } else {
        s.live_words = 0;
        s.free_words = 0;
    }
    *out = s;
    return Y35A_A306_PM4_OK;
}

#ifdef __cplusplus
}
#endif

#endif
