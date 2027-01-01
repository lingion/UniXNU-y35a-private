/*
 * y35a_a306_userclient_core_v1.c
 *
 * Pure implementation of the v140 QcomGpuA306 UserClient contract. See the
 * header for the invariants. Compiled as C11 with -Wall -Wextra -Werror
 * -pedantic and with ASan/UBSan on the host, and as C++17 inside the kernel
 * adapter translation unit (extern "C" linkage, no C-only constructs).
 */

#include "y35a_a306_userclient_core_v1.h"

/* Output word 0: result code in bits 0..31, contract version in 32..63.
 * On success the low word additionally carries the output flags (bits 0..3),
 * which are all zero when the code is OK, so the code is never masked. */
static uint64_t result_word(y35a_a306_uc_result_t code) {
    return (uint64_t)code |
           ((uint64_t)Y35A_A306_UC_CONTRACT_VERSION << 32);
}

static uint64_t ok_word(void) {
    return result_word(Y35A_A306_UC_OK) | Y35A_A306_UC_OUT_SEL_MATCH |
           Y35A_A306_UC_OUT_DRYRUN;
}

static void put_le32(uint8_t *dst, uint32_t v) {
    dst[0] = (uint8_t)(v & 0xffu);
    dst[1] = (uint8_t)((v >> 8) & 0xffu);
    dst[2] = (uint8_t)((v >> 16) & 0xffu);
    dst[3] = (uint8_t)((v >> 24) & 0xffu);
}

static void zero_bytes(void *dst, size_t n) {
    uint8_t *p = (uint8_t *)dst;
    size_t i;
    for (i = 0u; i < n; ++i) {
        p[i] = 0u;
    }
}

static void copy_bytes(void *dst, const void *src, size_t n) {
    uint8_t *d = (uint8_t *)dst;
    const uint8_t *s = (const uint8_t *)src;
    size_t i;
    for (i = 0u; i < n; ++i) {
        d[i] = s[i];
    }
}

static int gate(const y35a_a306_uc_state_t *st, uint32_t g) {
    return st->gates[g] != 0u ? 1 : 0;
}

static uint32_t counter_index_for(y35a_a306_uc_result_t code) {
    switch (code) {
    case Y35A_A306_UC_ERR_UNSUPPORTED: return Y35A_A306_UC_CNT_REFUSED_UNSUPPORTED;
    case Y35A_A306_UC_ERR_BAD_ARGUMENT:
    case Y35A_A306_UC_ERR_RANGE:
    case Y35A_A306_UC_ERR_INTERNAL: return Y35A_A306_UC_CNT_REFUSED_BAD_ARGUMENT;
    case Y35A_A306_UC_ERR_NOT_READY: return Y35A_A306_UC_CNT_REFUSED_NOT_READY;
    case Y35A_A306_UC_ERR_NOT_ATTACHED: return Y35A_A306_UC_CNT_REFUSED_NOT_ATTACHED;
    case Y35A_A306_UC_ERR_NOT_PERMITTED: return Y35A_A306_UC_CNT_REFUSED_NOT_PERMITTED;
    case Y35A_A306_UC_ERR_DRYRUN_DISABLED: return Y35A_A306_UC_CNT_REFUSED_DRYRUN_DISABLED;
    case Y35A_A306_UC_ERR_RING_FULL:
    case Y35A_A306_UC_ERR_RING_HUNG: return Y35A_A306_UC_CNT_REFUSED_RING;
    case Y35A_A306_UC_ERR_FENCE: return Y35A_A306_UC_CNT_REFUSED_FENCE;
    case Y35A_A306_UC_ERR_NO_OUTPUT: return Y35A_A306_UC_CNT_REFUSED_NO_OUTPUT;
    case Y35A_A306_UC_ERR_RO_NOT_READY: return Y35A_A306_UC_CNT_REFUSED_RO_NOT_READY;
    default: return Y35A_A306_UC_CNT_REFUSED_BAD_ARGUMENT;
    }
}

static void account(y35a_a306_uc_state_t *st, y35a_a306_uc_result_t code) {
    st->counters[Y35A_A306_UC_CNT_CALLS] += 1u;
    if (code == Y35A_A306_UC_OK) {
        st->counters[Y35A_A306_UC_CNT_OK] += 1u;
    } else {
        st->counters[counter_index_for(code)] += 1u;
    }
}

static void finish(y35a_a306_uc_answer_t *res, y35a_a306_uc_result_t code,
                   uint32_t scalars) {
    res->code = code;
    res->io = y35a_a306_uc_result_to_ioreturn(code);
    res->scalars_written = scalars;
}

/* Failure path: every refusal that reaches a client with at least one
 * scalar output writes the packed error word into out[0] and nothing else.
 * Device state (ring, fence, tokens, RO) is never touched. */
static void write_err(y35a_a306_uc_request_t *req, y35a_a306_uc_result_t code) {
    if (req != NULL && req->scalar_out != NULL && req->scalar_out_count >= 1u) {
        req->scalar_out[0] = ((uint64_t)Y35A_A306_UC_CONTRACT_VERSION << 32) |
                             (uint64_t)code;
    }
}

static y35a_a306_uc_result_t map_rf_status(y35a_a306_rf_status s) {
    switch (s) {
    case Y35A_A306_RF_OK: return Y35A_A306_UC_OK;
    case Y35A_A306_RF_ARGUMENT:
    case Y35A_A306_RF_UNALIGNED:
    case Y35A_A306_RF_OVERFLOW:
    case Y35A_A306_RF_RANGE:
    case Y35A_A306_RF_BAD_TARGET:
    case Y35A_A306_RF_RING_OVERLAP:
    case Y35A_A306_RF_IB1_ZERO:
    case Y35A_A306_RF_BAD_OPCODE:
    case Y35A_A306_RF_BAD_COUNT:
    case Y35A_A306_RF_BAD_REGISTER: return Y35A_A306_UC_ERR_RANGE;
    case Y35A_A306_RF_FULL: return Y35A_A306_UC_ERR_RING_FULL;
    case Y35A_A306_RF_HUNG: return Y35A_A306_UC_ERR_RING_HUNG;
    case Y35A_A306_RF_PENDING:
    case Y35A_A306_RF_NOT_READY:
    case Y35A_A306_RF_TIMEOUT:
    case Y35A_A306_RF_FENCE_AHEAD:
    case Y35A_A306_RF_FENCE_EXHAUSTED:
    case Y35A_A306_RF_IO: return Y35A_A306_UC_ERR_FENCE;
    default: return Y35A_A306_UC_ERR_INTERNAL;
    }
}

/* RAM-only fence slot callbacks for the ring-fence core. */
static int fence_read(void *ctx, void *slot, uint32_t *out) {
    const uint32_t *w = (const uint32_t *)ctx;
    if (w == NULL || slot == NULL || out == NULL) {
        return -1;
    }
    (void)slot;
    *out = *w;
    return 0;
}

static int fence_write(void *ctx, void *slot, uint32_t value) {
    uint32_t *w = (uint32_t *)ctx;
    if (w == NULL || slot == NULL) {
        return -1;
    }
    (void)slot;
    *w = value;
    return 0;
}

static void fence_barrier(void *ctx) {
    (void)ctx;
    /* Host RAM only: there is no device DMA to order against. */
}

static y35a_a306_rf_fence_mem fence_mem_for(y35a_a306_uc_state_t *st) {
    y35a_a306_rf_fence_mem m;
    m.ctx = &st->fence_word;
    m.read_word = &fence_read;
    m.write_word = &fence_write;
    m.barrier = &fence_barrier;
    return m;
}

/* Ordered IB1 window check (no subtraction can underflow). */
static int ib1_window_ok(const y35a_a306_rf_ring *ring, uint64_t pa,
                         uint32_t words) {
    uint64_t off;
    if (words == 0u || ring->iova_size == 0u) {
        return 0;
    }
    if (pa < ring->iova_base) {
        return 0;
    }
    off = pa - ring->iova_base;
    if (off >= ring->iova_size) {
        return 0;
    }
    if ((uint64_t)words > ring->iova_size / 4u) {
        return 0;
    }
    if (4u * (uint64_t)words > ring->iova_size - off) {
        return 0;
    }
    return 1;
}

int y35a_a306_uc_core_init(y35a_a306_uc_state_t *st, uint32_t *words,
                           size_t capacity, uint64_t ring_base_pa,
                           uint64_t iova_base, uint64_t iova_size,
                           uint32_t hang_limit) {
    if (st == NULL || words == NULL) {
        return -1;
    }
    zero_bytes(st, sizeof(*st));
    (void)y35a_a306_rf_ring_init(&st->ring, words, capacity, ring_base_pa,
                                 iova_base, iova_size, hang_limit);
    st->expected_chip_id = Y35A_A306_UC_A306_CHIP_ID;
    st->revn = Y35A_A306_UC_A306_REVN;
    return 0;
}

void y35a_a306_uc_core_reset_counters(y35a_a306_uc_state_t *st) {
    uint32_t i;
    if (st == NULL) {
        return;
    }
    for (i = 0u; i < Y35A_A306_UC_GATE_COUNT; ++i) {
        st->gates[i] = 0u;
    }
    for (i = 0u; i < Y35A_A306_UC_COUNTER_COUNT; ++i) {
        st->counters[i] = 0u;
    }
    st->fence_word = 0u;
    st->retired_word = 0u;
    if (y35a_a306_rf_ring_valid(&st->ring)) {
        (void)y35a_a306_rf_ring_reset(&st->ring);
    }
}

void y35a_a306_uc_core_set_gate(y35a_a306_uc_state_t *st, uint32_t g, int open) {
    if (st == NULL || g >= Y35A_A306_UC_GATE_COUNT) {
        return;
    }
    st->gates[g] = open ? 1u : 0u;
}

int y35a_a306_uc_core_gate(const y35a_a306_uc_state_t *st, uint32_t g) {
    if (st == NULL || g >= Y35A_A306_UC_GATE_COUNT) {
        return 0;
    }
    return gate(st, g);
}

void y35a_a306_uc_core_set_chip_id(y35a_a306_uc_state_t *st, uint32_t chip_id,
                                   uint32_t source) {
    if (st == NULL) {
        return;
    }
    if (source == Y35A_A306_UC_CHIP_SOURCE_DT ||
        source == Y35A_A306_UC_CHIP_SOURCE_REGISTER) {
        st->chip_id = chip_id;
        st->chip_id_source = source;
    } else {
        st->chip_id = 0u;
        st->chip_id_source = Y35A_A306_UC_CHIP_SOURCE_NONE;
    }
}

int y35a_a306_uc_core_is_contract_selector(uint32_t selector) {
    return selector >= Y35A_A306_UC_SEL_FIRST &&
           selector <= Y35A_A306_UC_SEL_LAST;
}

int y35a_a306_uc_core_is_refused_selector(uint32_t selector) {
    return selector == 10u || (selector >= 11u && selector <= 15u);
}

uint32_t y35a_a306_uc_core_counter(const y35a_a306_uc_state_t *st, uint32_t i) {
    if (st == NULL || i >= Y35A_A306_UC_COUNTER_COUNT) {
        return 0u;
    }
    return st->counters[i];
}

const char *y35a_a306_uc_result_name(y35a_a306_uc_result_t code) {
    switch (code) {
    case Y35A_A306_UC_OK: return "OK";
    case Y35A_A306_UC_ERR_UNSUPPORTED: return "UNSUPPORTED";
    case Y35A_A306_UC_ERR_BAD_ARGUMENT: return "BAD_ARGUMENT";
    case Y35A_A306_UC_ERR_NOT_READY: return "NOT_READY";
    case Y35A_A306_UC_ERR_NOT_ATTACHED: return "NOT_ATTACHED";
    case Y35A_A306_UC_ERR_NOT_PERMITTED: return "NOT_PERMITTED";
    case Y35A_A306_UC_ERR_DRYRUN_DISABLED: return "DRYRUN_DISABLED";
    case Y35A_A306_UC_ERR_RING_FULL: return "RING_FULL";
    case Y35A_A306_UC_ERR_RING_HUNG: return "RING_HUNG";
    case Y35A_A306_UC_ERR_FENCE: return "FENCE";
    case Y35A_A306_UC_ERR_RO_NOT_READY: return "RO_NOT_READY";
    case Y35A_A306_UC_ERR_RANGE: return "RANGE";
    case Y35A_A306_UC_ERR_NO_OUTPUT: return "NO_OUTPUT";
    case Y35A_A306_UC_ERR_INTERNAL: return "INTERNAL";
    }
    return "UNKNOWN";
}

/* ------------------------------------------------------------------ */
/* Selector handlers. Each returns a result code and writes at most   */
/* res->scalars_written output words and res->structure_out_size     */
/* structure bytes; nothing is written on a refusal.                  */
/* ------------------------------------------------------------------ */

static y35a_a306_uc_result_t handle_query_chip(const y35a_a306_uc_state_t *st,
                                               const y35a_a306_uc_request_t *req,
                                               y35a_a306_uc_answer_t *res) {
    uint32_t flags = 0u;
    int verified = 0;
    if (req->scalar_in_count != 0u || req->structure_out_size != 0u) {
        return Y35A_A306_UC_ERR_BAD_ARGUMENT;
    }
    if (!gate(st, Y35A_A306_UC_GATE_RO_PASS)) {
        return Y35A_A306_UC_ERR_RO_NOT_READY;
    }
    flags |= Y35A_A306_UC_CHIP_FLAG_RO_PROBE_OK;
    /* The reported source is the owner's synced tri-state, and the chip id is
     * only answered when that source agrees with its open gate. A gate opened
     * without a synced reading, a reading whose gate is closed, or no reading
     * at all answers UNVERIFIED with chip id 0 and no source bit: the expected
     * constant is never promoted to an observation. */
    verified = (st->chip_id_source == Y35A_A306_UC_CHIP_SOURCE_DT &&
                gate(st, Y35A_A306_UC_GATE_CHIP_SRC_DT)) ||
               (st->chip_id_source == Y35A_A306_UC_CHIP_SOURCE_REGISTER &&
                gate(st, Y35A_A306_UC_GATE_CHIP_SRC_REG));
    if (verified) {
        if (st->chip_id_source == Y35A_A306_UC_CHIP_SOURCE_DT) {
            flags |= Y35A_A306_UC_CHIP_FLAG_CHIP_ID_SOURCE_DT;
        } else {
            flags |= Y35A_A306_UC_CHIP_FLAG_CHIP_ID_SOURCE_REGISTER;
        }
    } else {
        flags |= Y35A_A306_UC_CHIP_FLAG_CHIP_ID_UNVERIFIED;
    }
    if (gate(st, Y35A_A306_UC_GATE_DRYRUN)) flags |= Y35A_A306_UC_CHIP_FLAG_DRYRUN_ALLOWED;
    req->scalar_out[0] = ok_word() |
                         (req->scalar_out_count >= 2u ? Y35A_A306_UC_OUT_MULTIPLE_OUT : 0u);
    if (req->scalar_out_count >= 2u) {
        req->scalar_out[1] = (uint64_t)(verified ? st->chip_id : 0u);
    }
    if (req->scalar_out_count >= 3u) {
        req->scalar_out[2] = (uint64_t)st->revn;
    }
    if (req->scalar_out_count >= 4u) {
        req->scalar_out[3] = (uint64_t)flags;
    }
    res->scalars_written = req->scalar_out_count >= 4u
                               ? 4u
                               : (req->scalar_out_count >= 3u ? 3u : (req->scalar_out_count >= 2u ? 2u : 1u));
    return Y35A_A306_UC_OK;
}

static y35a_a306_uc_result_t handle_query_info(const y35a_a306_uc_state_t *st,
                                               const y35a_a306_uc_request_t *req,
                                               y35a_a306_uc_answer_t *res) {
    uint8_t buf[Y35A_A306_UC_INFO_BYTES];
    if (req->scalar_in_count != 0u) {
        return Y35A_A306_UC_ERR_BAD_ARGUMENT;
    }
    if (req->structure_out_size != 0u) {
        if (req->structure_out_size != Y35A_A306_UC_INFO_BYTES) {
            return Y35A_A306_UC_ERR_BAD_ARGUMENT;
        }
        zero_bytes(buf, sizeof(buf));
        put_le32(buf + 0u, Y35A_A306_UC_INFO_MAGIC);
        put_le32(buf + 4u, Y35A_A306_UC_CONTRACT_VERSION);
        put_le32(buf + 8u, Y35A_A306_UC_INFO_BYTES);
        put_le32(buf + 12u, st->expected_chip_id);
        put_le32(buf + 16u, st->revn);
        put_le32(buf + 20u, Y35A_A306_UC_A306_FAMILY_MASK);
        put_le32(buf + 24u, Y35A_A306_UC_A306_GMEM_BYTES);
        put_le32(buf + 28u, Y35A_A306_UC_A306_NUM_SP_CORES);
        put_le32(buf + 32u, Y35A_A306_UC_RING_WORDS);
        put_le32(buf + 36u, Y35A_A306_UC_HANG_LIMIT);
        put_le32(buf + 40u, Y35A_A306_UC_DRYRUN_IB_WINDOW_WORDS);
        put_le32(buf + 44u, gate(st, Y35A_A306_UC_GATE_DRYRUN) ? 1u : 0u);
        put_le32(buf + 48u, 0u); /* hw_submit_allowed: never */
        put_le32(buf + 52u, 0u); /* write_ops_allowed: never */
        put_le32(buf + 56u, Y35A_A306_UC_SEL_FIRST);
        put_le32(buf + 60u, Y35A_A306_UC_SEL_LAST);
        copy_bytes(req->structure_out, buf, sizeof(buf));
    }
    req->scalar_out[0] = ok_word() |
                         (req->scalar_out_count >= 2u ? Y35A_A306_UC_OUT_MULTIPLE_OUT : 0u) |
                         (req->structure_out_size != 0u ? Y35A_A306_UC_OUT_STRUCT_WRITTEN : 0u);
    if (req->scalar_out_count >= 2u) {
        req->scalar_out[1] = (uint64_t)Y35A_A306_UC_RING_BYTES;
    }
    if (req->scalar_out_count >= 3u) {
        req->scalar_out[2] = req->structure_out_size != 0u
                                 ? (uint64_t)Y35A_A306_UC_INFO_BYTES
                                 : UINT64_C(0);
    }
    if (req->scalar_out_count >= 4u) {
        req->scalar_out[3] = (uint64_t)(Y35A_A306_UC_SEL_LAST - Y35A_A306_UC_SEL_FIRST + 1u);
    }
    res->structure_out_size = req->structure_out_size;
    res->scalars_written = req->scalar_out_count >= 4u
                               ? 4u
                               : (req->scalar_out_count >= 3u ? 3u : (req->scalar_out_count >= 2u ? 2u : 1u));
    return Y35A_A306_UC_OK;
}

static y35a_a306_uc_result_t handle_ring_status(const y35a_a306_uc_state_t *st,
                                                const y35a_a306_uc_request_t *req,
                                                y35a_a306_uc_answer_t *res) {
    uint8_t buf[Y35A_A306_UC_RING_BYTES];
    y35a_a306_rf_snapshot s;
    if (req->scalar_in_count != 0u) {
        return Y35A_A306_UC_ERR_BAD_ARGUMENT;
    }
    if (req->structure_out_size != 0u &&
        req->structure_out_size != Y35A_A306_UC_RING_BYTES) {
        return Y35A_A306_UC_ERR_BAD_ARGUMENT;
    }
    if (y35a_a306_rf_snapshot_read(&st->ring, &s) != Y35A_A306_RF_OK) {
        return Y35A_A306_UC_ERR_INTERNAL;
    }
    if (req->structure_out_size != 0u) {
        zero_bytes(buf, sizeof(buf));
        put_le32(buf + 0u, (uint32_t)s.valid);
        put_le32(buf + 4u, (uint32_t)s.capacity);
        put_le32(buf + 8u, (uint32_t)s.rptr);
        put_le32(buf + 12u, (uint32_t)s.wptr);
        put_le32(buf + 16u, (uint32_t)s.used_words);
        put_le32(buf + 20u, (uint32_t)s.free_words);
        put_le32(buf + 24u, (uint32_t)s.pending);
        put_le32(buf + 28u, (uint32_t)s.hung);
        put_le32(buf + 32u, s.next_token);
        put_le32(buf + 36u, s.retired_token);
        put_le32(buf + 40u, s.pending_token);
        put_le32(buf + 44u, s.packets);
        put_le32(buf + 48u, s.pad_packets);
        put_le32(buf + 52u, s.wraps);
        put_le32(buf + 56u, (uint32_t)s.last_status);
        put_le32(buf + 60u, 0u); /* hw_submit_enabled: never */
        copy_bytes(req->structure_out, buf, sizeof(buf));
    }
    req->scalar_out[0] = ok_word() |
                         (req->scalar_out_count >= 2u ? Y35A_A306_UC_OUT_MULTIPLE_OUT : 0u) |
                         (req->structure_out_size != 0u ? Y35A_A306_UC_OUT_STRUCT_WRITTEN : 0u);
    if (req->scalar_out_count >= 2u) {
        req->scalar_out[1] = ((uint64_t)s.rptr << 32) | (uint64_t)s.wptr;
    }
    if (req->scalar_out_count >= 3u) {
        req->scalar_out[2] = ((uint64_t)s.pending_token << 32) | (uint64_t)s.retired_token;
    }
    if (req->scalar_out_count >= 4u) {
        req->scalar_out[3] = ((uint64_t)(s.hung ? 1u : 0u) << 1) |
                             (uint64_t)(s.pending ? 1u : 0u);
    }
    res->structure_out_size = req->structure_out_size;
    res->scalars_written = req->scalar_out_count >= 4u
                               ? 4u
                               : (req->scalar_out_count >= 3u ? 3u : (req->scalar_out_count >= 2u ? 2u : 1u));
    return Y35A_A306_UC_OK;
}

static y35a_a306_uc_result_t handle_fence_status(const y35a_a306_uc_state_t *st,
                                                 const y35a_a306_uc_request_t *req,
                                                 y35a_a306_uc_answer_t *res) {
    uint32_t token;
    uint32_t reached;
    if (req->scalar_in_count != 1u || req->scalar_in[0] > UINT32_MAX ||
        req->structure_out_size != 0u) {
        return Y35A_A306_UC_ERR_BAD_ARGUMENT;
    }
    token = (uint32_t)req->scalar_in[0];
    /* reached: the retired fence is at or past the requested token. */
    if (token == 0u) {
        reached = st->ring.retired_token != 0u ? 1u : 0u;
    } else {
        reached = (st->ring.retired_token != 0u &&
                   y35a_a306_rf_seq_reached(st->ring.retired_token, token) != 0)
                      ? 1u
                      : 0u;
    }
    req->scalar_out[0] = ok_word() |
                         (req->scalar_out_count >= 2u ? Y35A_A306_UC_OUT_MULTIPLE_OUT : 0u);
    if (req->scalar_out_count >= 2u) {
        req->scalar_out[1] = (uint64_t)st->fence_word;
    }
    if (req->scalar_out_count >= 3u) {
        req->scalar_out[2] = (uint64_t)st->ring.retired_token;
    }
    if (req->scalar_out_count >= 4u) {
        req->scalar_out[3] = ((uint64_t)(st->ring.retired_token != 0u ? 1u : 0u) << 32) |
                             ((uint64_t)reached << 8) |
                             (uint64_t)(st->ring.pending ? Y35A_A306_UC_FENCE_PENDING : 0u);
    }
    res->scalars_written = req->scalar_out_count >= 4u
                               ? 4u
                               : (req->scalar_out_count >= 3u ? 3u : (req->scalar_out_count >= 2u ? 2u : 1u));
    return Y35A_A306_UC_OK;
}

/* Host replay of the live ring interval [rptr, wptr): validates every
 * packet, applies CP_MEM_WRITE to the shadow fence word, observes the fence
 * and advances rptr to wptr (the core normalises the drained ring to 0/0).
 * Never touches hardware. On any failure the ring is latched hung so the
 * refused content is never replayed a second time. */
static y35a_a306_uc_result_t dryrun_replay(y35a_a306_uc_state_t *st,
                                           uint32_t *out_packets,
                                           uint32_t *out_token) {
    y35a_a306_rf_snapshot snap;
    y35a_a306_pm4_packet pkt;
    y35a_a306_pm4_status ps;
    size_t mask;
    size_t at;
    size_t end;
    uint32_t packets = 0u;
    uint32_t fence_seen = 0u;
    uint32_t pending_token;
    y35a_a306_rf_status s;
    y35a_a306_uc_result_t code = Y35A_A306_UC_OK;

    *out_packets = 0u;
    *out_token = 0u;
    if (y35a_a306_rf_snapshot_read(&st->ring, &snap) != Y35A_A306_RF_OK) {
        return Y35A_A306_UC_ERR_INTERNAL;
    }
    if (!snap.valid) {
        return Y35A_A306_UC_ERR_RING_FULL;
    }
    if (snap.hung) {
        return Y35A_A306_UC_ERR_RING_HUNG;
    }
    if (!snap.pending) {
        return Y35A_A306_UC_OK;
    }
    pending_token = snap.pending_token;
    *out_token = pending_token;
    mask = snap.capacity - 1u;
    at = snap.rptr;
    end = snap.wptr;
    while (at != end) {
        size_t avail = (end - at + snap.capacity) & mask;
        const uint32_t *p = &st->ring.words[at];
        uint32_t hdr;
        if (avail == 0u) {
            code = Y35A_A306_UC_ERR_RANGE;
            break;
        }
        hdr = p[0];
        if ((hdr & Y35A_A306_PM4_TYPE_MASK) == Y35A_A306_PM4_TYPE3 &&
            ((hdr >> 8) & Y35A_A306_PM4_OPCODE_MASK) == Y35A_A306_RF_OP_CP_INDIRECT_BUFFER_PFD) {
            uint64_t pa;
            uint32_t words;
            if (avail < 3u) {
                code = Y35A_A306_UC_ERR_RANGE;
                break;
            }
            pa = st->ring.words[(at + 1u) & mask];
            words = st->ring.words[(at + 2u) & mask];
            if (!ib1_window_ok(&st->ring, pa, words) ||
                y35a_a306_rf_target_check(&st->ring, pa, words) != Y35A_A306_RF_OK) {
                code = Y35A_A306_UC_ERR_RANGE;
                break;
            }
            at = (at + 3u) & mask;
            packets += 1u;
            continue;
        }
        ps = y35a_a306_pm4_validate_packet(p, avail, &pkt);
        if (ps != Y35A_A306_PM4_OK) {
            code = Y35A_A306_UC_ERR_FENCE;
            break;
        }
        if (pkt.type == Y35A_A306_PM4_TYPE3 &&
            pkt.opcode == Y35A_A306_PM4_OP_CP_MEM_WRITE) {
            uint64_t pa = st->ring.words[(at + 1u) & mask];
            uint32_t value = st->ring.words[(at + 2u) & mask];
            if (pa == Y35A_A306_UC_DRYRUN_FENCE_PA) {
                st->fence_word = value;
                fence_seen = 1u;
            }
        }
        at = (at + (size_t)pkt.count + 1u) & mask;
        packets += 1u;
    }
    if (code == Y35A_A306_UC_OK && fence_seen == 0u) {
        /* The armed fence sequence is the last packet of the interval; a
         * ring without its fence write was altered after encoding. */
        code = Y35A_A306_UC_ERR_FENCE;
    }
    if (code == Y35A_A306_UC_OK) {
        s = y35a_a306_rf_fence_observe(&st->ring, st->fence_word);
        if (s != Y35A_A306_RF_OK) {
            code = map_rf_status(s);
        } else {
            st->retired_word = st->fence_word;
            if (st->ring.retired_token != pending_token) {
                code = Y35A_A306_UC_ERR_FENCE;
            }
        }
    }
    if (code != Y35A_A306_UC_OK) {
        if (code != Y35A_A306_UC_ERR_RING_HUNG) {
            (void)y35a_a306_rf_ring_reset(&st->ring);
            st->ring.hung = 1u;
        }
        return code;
    }
    (void)y35a_a306_rf_sync_rptr(&st->ring, st->ring.wptr);
    *out_packets = packets;
    return Y35A_A306_UC_OK;
}

static y35a_a306_uc_result_t handle_submit_dryrun(y35a_a306_uc_state_t *st,
                                                  const y35a_a306_uc_request_t *req,
                                                  y35a_a306_uc_answer_t *res) {
    uint32_t marker;
    uint32_t packets = 0u;
    uint32_t token = 0u;
    y35a_a306_rf_snapshot snap;
    uint32_t written_before;
    uint32_t words_encoded;
    y35a_a306_uc_result_t code;

    if (req->scalar_in_count != 1u || req->scalar_in[0] > UINT32_MAX ||
        req->structure_out_size != 0u) {
        return Y35A_A306_UC_ERR_BAD_ARGUMENT;
    }
    if (!gate(st, Y35A_A306_UC_GATE_DRYRUN)) {
        return Y35A_A306_UC_ERR_DRYRUN_DISABLED;
    }
    if (!y35a_a306_rf_ring_valid(&st->ring)) {
        return Y35A_A306_UC_ERR_RING_FULL;
    }
    if (st->ring.hung) {
        return Y35A_A306_UC_ERR_RING_HUNG;
    }
    if (st->ring.pending) {
        return Y35A_A306_UC_ERR_FENCE;
    }
    /* Emit phase: a failure here must leave the ring exactly as it was, so a
     * frame that does not fit is a pure refusal (no partial packets). */
    {
        y35a_a306_rf_ring saved = st->ring;
        y35a_a306_rf_status es = Y35A_A306_RF_OK;
        marker = (uint32_t)req->scalar_in[0];
        written_before = st->ring.words_written;
        es = y35a_a306_rf_emit_nop(&st->ring, marker);
        if (es == Y35A_A306_RF_OK) es = y35a_a306_rf_emit_wait_for_idle(&st->ring);
        if (es == Y35A_A306_RF_OK) {
            es = y35a_a306_rf_emit_event_write(&st->ring, Y35A_A306_PM4_EVENT_HLSQ_FLUSH);
        }
        if (es == Y35A_A306_RF_OK) {
            es = y35a_a306_rf_emit_ib1_pfd(&st->ring, Y35A_A306_UC_DRYRUN_IB_BASE_PA,
                                           Y35A_A306_UC_DRYRUN_IB_WINDOW_WORDS);
        }
        if (es == Y35A_A306_RF_OK) {
            es = y35a_a306_rf_emit_mem_write(&st->ring, Y35A_A306_UC_DRYRUN_IB_WORD_PA,
                                             Y35A_A306_UC_DRYRUN_IB_WORD_VALUE);
        }
        if (es == Y35A_A306_RF_OK) {
            y35a_a306_rf_fence_mem emem = fence_mem_for(st);
            es = y35a_a306_rf_fence_arm(&st->ring, &emem, &st->fence_word,
                                        Y35A_A306_PM4_EVENT_CACHE_FLUSH_TS,
                                        Y35A_A306_UC_DRYRUN_FENCE_PA, &token);
        }
        if (es != Y35A_A306_RF_OK) {
            st->ring = saved;
            return map_rf_status(es);
        }
    }
    /* fence_arm's 7-word sequence is CP_EVENT_WRITE, CP_WAIT_FOR_IDLE and
     * CP_MEM_WRITE, but the core counts 2 packets; correct it to 3. */
    if (st->ring.packets >= 1u) {
        st->ring.packets -= 1u;
    }
    code = dryrun_replay(st, &packets, &token);
    if (code != Y35A_A306_UC_OK) {
        return code;
    }
    if (y35a_a306_rf_snapshot_read(&st->ring, &snap) != Y35A_A306_RF_OK) {
        return Y35A_A306_UC_ERR_INTERNAL;
    }
    words_encoded = (uint32_t)(snap.words_written - written_before);
    if (req->scalar_out_count >= 1u) {
        req->scalar_out[0] = ok_word() |
                             (req->scalar_out_count >= 2u ? Y35A_A306_UC_OUT_MULTIPLE_OUT : 0u);
    }
    if (req->scalar_out_count >= 2u) {
        req->scalar_out[1] = (uint64_t)token;
    }
    if (req->scalar_out_count >= 3u) {
        req->scalar_out[2] = ((uint64_t)st->retired_word << 32) |
                             ((uint64_t)(packets & 0xffffu) << 16) |
                             (uint64_t)(words_encoded & 0xffffu);
    }
    if (req->scalar_out_count >= 4u) {
        req->scalar_out[3] = ((uint64_t)snap.wptr << 16) | (uint64_t)snap.rptr;
    }
    res->scalars_written = req->scalar_out_count >= 4u
                               ? 4u
                               : (req->scalar_out_count >= 3u ? 3u : (req->scalar_out_count >= 2u ? 2u : 1u));
    return Y35A_A306_UC_OK;
}

/* ------------------------------------------------------------------ */
/* Dispatch.                                                          */
/* ------------------------------------------------------------------ */

static void refuse(y35a_a306_uc_request_t *req, y35a_a306_uc_answer_t *r,
                   y35a_a306_uc_result_t code, y35a_a306_uc_state_t *st) {
    write_err(req, code);
    r->structure_out_size = 0u;
    finish(r, code, 0u);
    if (st != NULL) {
        account(st, code);
    }
}

void y35a_a306_uc_core_dispatch(y35a_a306_uc_state_t *st, int attached,
                                const y35a_a306_uc_request_t *req,
                                y35a_a306_uc_answer_t *res) {
    y35a_a306_uc_result_t code = Y35A_A306_UC_OK;
    y35a_a306_uc_answer_t *r = res;
    y35a_a306_uc_answer_t local;
    y35a_a306_uc_request_t *rq = (y35a_a306_uc_request_t *)req;

    if (r == NULL) {
        r = &local;
    }
    r->structure_out_size = 0u;
    r->scalars_written = 0u;

    if (!attached) {
        /* A client without owner never reaches the device, so nothing is
         * accounted here. */
        refuse(rq, r, Y35A_A306_UC_ERR_NOT_ATTACHED, NULL);
        return;
    }
    if (st == NULL || req == NULL) {
        finish(r, Y35A_A306_UC_ERR_BAD_ARGUMENT, 0u);
        return;
    }
    if (!gate(st, Y35A_A306_UC_GATE_STARTED)) {
        refuse(rq, r, Y35A_A306_UC_ERR_NOT_READY, st);
        return;
    }
    if (y35a_a306_uc_core_is_refused_selector(req->selector)) {
        refuse(rq, r, Y35A_A306_UC_ERR_NOT_PERMITTED, st);
        return;
    }
    if (!y35a_a306_uc_core_is_contract_selector(req->selector)) {
        refuse(rq, r, Y35A_A306_UC_ERR_UNSUPPORTED, st);
        return;
    }

    /* Argument shape checks shared by every contract selector. */
    if (req->structure_in_descriptor != NULL ||
        req->structure_out_descriptor != NULL ||
        req->structure_in != NULL || req->structure_in_size != 0u ||
        req->structure_out_descriptor_size != 0u ||
        req->scalar_in_count > Y35A_A306_UC_MAX_INPUTS ||
        req->scalar_out_count > Y35A_A306_UC_MAX_OUTPUTS ||
        (req->scalar_in_count > 0u && req->scalar_in == NULL) ||
        (req->structure_out_size > 0u && req->structure_out == NULL)) {
        refuse(rq, r, Y35A_A306_UC_ERR_BAD_ARGUMENT, st);
        return;
    }
    if (req->scalar_out_count < 1u || req->scalar_out == NULL) {
        refuse(rq, r, Y35A_A306_UC_ERR_NO_OUTPUT, st);
        return;
    }

    /* Dry-run gate is checked before any per-method argument shape, so a
     * closed gate can never be probed for ring or fence state. */
    if (req->selector == Y35A_A306_UC_SEL_SUBMIT_DRYRUN &&
        !gate(st, Y35A_A306_UC_GATE_DRYRUN)) {
        refuse(rq, r, Y35A_A306_UC_ERR_DRYRUN_DISABLED, st);
        return;
    }

    switch (req->selector) {
    case Y35A_A306_UC_SEL_QUERY_CHIP:
        code = handle_query_chip(st, rq, r);
        if (code == Y35A_A306_UC_OK) st->counters[Y35A_A306_UC_CNT_OK_CHIP] += 1u;
        break;
    case Y35A_A306_UC_SEL_QUERY_INFO:
        code = handle_query_info(st, rq, r);
        if (code == Y35A_A306_UC_OK) st->counters[Y35A_A306_UC_CNT_OK_INFO] += 1u;
        break;
    case Y35A_A306_UC_SEL_GET_RING_STATUS:
        code = handle_ring_status(st, rq, r);
        if (code == Y35A_A306_UC_OK) st->counters[Y35A_A306_UC_CNT_OK_RING_STATUS] += 1u;
        break;
    case Y35A_A306_UC_SEL_GET_FENCE_STATUS:
        code = handle_fence_status(st, rq, r);
        if (code == Y35A_A306_UC_OK) st->counters[Y35A_A306_UC_CNT_OK_FENCE_STATUS] += 1u;
        break;
    case Y35A_A306_UC_SEL_SUBMIT_DRYRUN:
        code = handle_submit_dryrun(st, rq, r);
        if (code == Y35A_A306_UC_OK) st->counters[Y35A_A306_UC_CNT_OK_SUBMIT_DRYRUN] += 1u;
        break;
    default:
        code = Y35A_A306_UC_ERR_UNSUPPORTED;
        break;
    }
    if (code == Y35A_A306_UC_OK) {
        finish(r, code, r->scalars_written);
        if (r->structure_out_size != 0u) {
            st->counters[Y35A_A306_UC_CNT_STRUCTURE_WRITES] += 1u;
        }
        account(st, code);
    } else {
        refuse(rq, r, code, st);
    }
}
