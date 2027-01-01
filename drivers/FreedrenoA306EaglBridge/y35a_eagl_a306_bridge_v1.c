/*
 * y35a_eagl_a306_bridge_v1.c
 *
 * Pure-offline Freedreno a306 bridge between the v138 GLD shim contract and
 * the Adreno 306 ring-fence core (y35a_a306_ring_fence_core_v1.h).
 *
 * Truthfulness: zero MMIO, zero IOKit, zero syscalls. Ring words, IB words and
 * the fence word live in static host memory and are only ever encoded. Without
 * a bound kernel channel every hardware-dependent slot returns
 * Y35A_SHIM_ERR_DEVICE_UNBOUND (-13) and clears its outputs.
 */

#include "y35a_eagl_a306_bridge_v1.h"

#include "y35a_a306_userclient_core_v1.h"

#include <string.h>

/* The copied PM4 header (y35a_a306_pm4_v1.h, byte-identical to the staged
 * copy) declares enumerators above INT_MAX; ISO C restricts enumerators to
 * int, so -pedantic flags those declarations. The header is frozen upstream,
 * so the build passes -Wno-pedantic-enumerator for the bridge translation
 * unit instead of editing the copy. */

/* --------------------------------------------------------------------------
 * Tables.
 * -------------------------------------------------------------------------- */
typedef struct {
    uint32_t in_use;
    uint32_t generation;
} bridge_device_t;

typedef struct {
    uint32_t in_use;
    uint32_t generation;
    uint32_t device_generation;
    uint32_t fence_slot;
    uint32_t fence_generation;
    uint32_t attached_token;
} bridge_context_t;

typedef struct {
    uint32_t in_use;
    uint32_t generation;
    uint32_t context_slot;
    uint32_t context_generation;
    y35a_a306_bridge_obj_kind_t kind;
    uint32_t size_bytes;      /* buffer */
    uint32_t fourcc;          /* texture */
    uint32_t target;
    uint32_t width;
    uint32_t height;
    uint32_t internal_format;
    uint32_t format;
    uint32_t type;
    uint32_t color_tex;       /* framebuffer: texture slot or TEX_NONE */
    uint32_t depth_tex;
} bridge_object_t;

typedef struct {
    uint32_t in_use;
    uint32_t generation;
    uint32_t context_slot;
    uint32_t context_generation;
    uint32_t token;
    uint32_t set_explicit;   /* 1 after gldSetFenceOnContext attached it */
} bridge_fence_t;

typedef struct {
    y35a_a306_bridge_stats_t stats;
    y35a_a306_rf_ring ring;
    y35a_a306_rf_fence_mem fence_mem;
    y35a_a306_bridge_backend_ops_t ops;
    int ops_bound;
    int initialized;
    bridge_device_t devices[1];
    bridge_context_t contexts[Y35A_A306_BRIDGE_MAX_CONTEXTS];
    bridge_object_t objects[Y35A_A306_BRIDGE_MAX_OBJECTS];
    bridge_fence_t fences[Y35A_A306_BRIDGE_MAX_FENCES];
    y35a_a306_bridge_submission_t submissions[Y35A_A306_BRIDGE_MAX_SUBMISSIONS];
    uint32_t submission_count;
    uint32_t submission_next;
    uint32_t ring_words[Y35A_A306_BRIDGE_RING_WORDS];
    uint32_t ib_words[Y35A_A306_BRIDGE_IB_WORDS];
    uint32_t ib_count;
    uint32_t fence_word;
    uint32_t generation_counter;
    /* Offline UserClient contract (selectors 100..104). The core owns a
     * private RAM ring and a RAM-only fence word; the dry-run gate is closed
     * until the caller opens it (y35a_bridge_uc_dryrun_set). */
    y35a_a306_uc_state_t uc_state;
    uint32_t uc_words[Y35A_A306_UC_RING_WORDS];
    int uc_ready;
    int uc_dryrun;
} bridge_state_t;

static bridge_state_t g_bridge;

/* --------------------------------------------------------------------------
 * Fence memory callbacks (host RAM only).
 * -------------------------------------------------------------------------- */
static int bridge_fence_read(void *ctx, void *slot, uint32_t *out) {
    (void)ctx;
    if (slot != (void *)&g_bridge.fence_word || out == NULL) {
        return -1;
    }
    *out = g_bridge.fence_word;
    return 0;
}

static int bridge_fence_write(void *ctx, void *slot, uint32_t value) {
    (void)ctx;
    if (slot != (void *)&g_bridge.fence_word) {
        return -1;
    }
    g_bridge.fence_word = value;
    return 0;
}

static void bridge_fence_barrier(void *ctx) {
    (void)ctx;
    __asm__ __volatile__("" ::: "memory");
}

/* --------------------------------------------------------------------------
 * Helpers.
 * -------------------------------------------------------------------------- */
static uint32_t next_generation(void) {
    g_bridge.generation_counter++;
    if (g_bridge.generation_counter == 0u) {
        g_bridge.generation_counter = 1u;
    }
    return g_bridge.generation_counter;
}

static void *make_handle(uint32_t slot, uint32_t generation) {
    uintptr_t raw = ((uintptr_t)generation << 32) | (uintptr_t)slot;
    return (void *)raw;
}

static void unpack_handle(const void *handle, uint32_t *slot, uint32_t *generation) {
    uintptr_t raw = (uintptr_t)handle;
    *slot = (uint32_t)(raw & 0xffffffffu);
    *generation = (uint32_t)(raw >> 32);
}

static int32_t fail_slot(uint32_t slot, int32_t code) {
    g_bridge.stats.calls_total++;
    if (code == (int32_t)Y35A_SHIM_ERR_DEVICE_UNBOUND) {
        g_bridge.stats.device_unbound_calls++;
        g_bridge.stats.unbound_slots_attempted++;
    } else if (code == Y35A_A306_BRIDGE_ERR_OUT_OF_RANGE) {
        g_bridge.stats.out_of_range_rejects++;
    } else if (code == Y35A_A306_BRIDGE_ERR_STALE_HANDLE) {
        g_bridge.stats.stale_handle_rejects++;
    }
    /* Keep the slot that started the current error run; a success clears it. */
    if (g_bridge.stats.last_error == 0u) {
        g_bridge.stats.last_error_slot = slot;
    }
    g_bridge.stats.last_error = (uint32_t)code;
    return code;
}

static int32_t ok_slot(uint32_t slot) {
    g_bridge.stats.calls_total++;
    g_bridge.stats.last_error = 0u;
    g_bridge.stats.last_error_slot = slot;
    return 0;
}

static int32_t gate(uint32_t slot) {
    if (!g_bridge.initialized) {
        return fail_slot(slot, (int32_t)Y35A_SHIM_ERR_NOT_INITIALIZED);
    }
    if (!g_bridge.ops_bound) {
        return fail_slot(slot, (int32_t)Y35A_SHIM_ERR_DEVICE_UNBOUND);
    }
    return 0;
}

static int32_t rf_to_bridge(y35a_a306_rf_status s) {
    switch (s) {
    case Y35A_A306_RF_OK: return 0;
    case Y35A_A306_RF_ARGUMENT: return Y35A_A306_BRIDGE_ERR_INVALID_ARG;
    case Y35A_A306_RF_FULL:
    case Y35A_A306_RF_PENDING:
    case Y35A_A306_RF_HUNG:
    case Y35A_A306_RF_TIMEOUT: return Y35A_A306_BRIDGE_ERR_RING;
    case Y35A_A306_RF_RANGE:
    case Y35A_A306_RF_OVERFLOW:
    case Y35A_A306_RF_RING_OVERLAP:
    case Y35A_A306_RF_BAD_TARGET:
    case Y35A_A306_RF_UNALIGNED:
    case Y35A_A306_RF_IB1_ZERO: return Y35A_A306_BRIDGE_ERR_OUT_OF_RANGE;
    case Y35A_A306_RF_BAD_OPCODE:
    case Y35A_A306_RF_BAD_COUNT:
    case Y35A_A306_RF_BAD_REGISTER: return Y35A_A306_BRIDGE_ERR_INVALID_ARG;
    case Y35A_A306_RF_NON_POWER_OF_TWO:
    case Y35A_A306_RF_CAPACITY_RANGE: return Y35A_A306_BRIDGE_ERR_RING;
    case Y35A_A306_RF_FENCE_EXHAUSTED:
    case Y35A_A306_RF_FENCE_AHEAD:
    case Y35A_A306_RF_NOT_READY:
    case Y35A_A306_RF_IO: return Y35A_A306_BRIDGE_ERR_FENCE;
    }
    return Y35A_A306_BRIDGE_ERR_FENCE;
}

/* Bridge-side IB1 bounds check. The core's y35a_a306_rf_ib1_check
 * (ring_fence_core_v1.h:412) subtracts without ordering its operands and
 * underflows when pa >= iova_base + iova_size; every comparison here is
 * ordered so no subtraction can underflow. The core is only called after
 * this check has passed. */
static int ib1_window_ok(uint64_t pa, uint64_t words) {
    uint64_t off;
    if (g_bridge.ring.iova_size == 0u) {
        return 0;
    }
    if (pa < g_bridge.ring.iova_base) {
        return 0;
    }
    off = pa - g_bridge.ring.iova_base;
    if (off >= g_bridge.ring.iova_size) {
        return 0;
    }
    if (words > g_bridge.ring.iova_size / 4u) {
        return 0;
    }
    if (4u * words > g_bridge.ring.iova_size - off) {
        return 0;
    }
    return 1;
}

static int32_t lookup_generic(const void *handle, uint32_t max_slot,
                              const uint32_t *in_use, const uint32_t *generation,
                              uint32_t *out_slot) {
    uint32_t slot = 0u, gen = 0u;
    if (handle == NULL || out_slot == NULL) {
        return fail_slot(0u, Y35A_A306_BRIDGE_ERR_INVALID_ARG);
    }
    unpack_handle(handle, &slot, &gen);
    if (slot >= max_slot) {
        return fail_slot(0u, Y35A_A306_BRIDGE_ERR_OUT_OF_RANGE);
    }
    /* Generation 0 is never issued by next_generation(); it means the
     * caller passed a foreign pointer (e.g. (void *)1), not a bridge handle.
     * Reject it as an argument error and count it with the range rejects. */
    if (gen == 0u) {
        g_bridge.stats.out_of_range_rejects++;
        return fail_slot(0u, Y35A_A306_BRIDGE_ERR_INVALID_ARG);
    }
    if (in_use[slot] == 0u || generation[slot] != gen) {
        return fail_slot(0u, Y35A_A306_BRIDGE_ERR_STALE_HANDLE);
    }
    *out_slot = slot;
    return 0;
}

static int32_t object_lookup_internal(const void *handle, uint32_t *out_slot) {
    uint32_t in_use[Y35A_A306_BRIDGE_MAX_OBJECTS];
    uint32_t gen[Y35A_A306_BRIDGE_MAX_OBJECTS];
    size_t i;
    for (i = 0u; i < Y35A_A306_BRIDGE_MAX_OBJECTS; ++i) {
        in_use[i] = g_bridge.objects[i].in_use;
        gen[i] = g_bridge.objects[i].generation;
    }
    return lookup_generic(handle, Y35A_A306_BRIDGE_MAX_OBJECTS, in_use, gen, out_slot);
}

static int32_t context_lookup_internal(const void *handle, uint32_t *out_slot) {
    uint32_t in_use[Y35A_A306_BRIDGE_MAX_CONTEXTS];
    uint32_t gen[Y35A_A306_BRIDGE_MAX_CONTEXTS];
    size_t i;
    for (i = 0u; i < Y35A_A306_BRIDGE_MAX_CONTEXTS; ++i) {
        in_use[i] = g_bridge.contexts[i].in_use;
        gen[i] = g_bridge.contexts[i].generation;
    }
    return lookup_generic(handle, Y35A_A306_BRIDGE_MAX_CONTEXTS, in_use, gen, out_slot);
}

static int32_t fence_lookup_internal(const void *handle, uint32_t *out_slot) {
    uint32_t in_use[Y35A_A306_BRIDGE_MAX_FENCES];
    uint32_t gen[Y35A_A306_BRIDGE_MAX_FENCES];
    size_t i;
    for (i = 0u; i < Y35A_A306_BRIDGE_MAX_FENCES; ++i) {
        in_use[i] = g_bridge.fences[i].in_use;
        gen[i] = g_bridge.fences[i].generation;
    }
    return lookup_generic(handle, Y35A_A306_BRIDGE_MAX_FENCES, in_use, gen, out_slot);
}

static int find_free_object_slot(void) {
    size_t i;
    for (i = 0u; i < Y35A_A306_BRIDGE_MAX_OBJECTS; ++i) {
        if (!g_bridge.objects[i].in_use) {
            return (int)i;
        }
    }
    return -1;
}

static int find_free_context_slot(void) {
    size_t i;
    for (i = 0u; i < Y35A_A306_BRIDGE_MAX_CONTEXTS; ++i) {
        if (!g_bridge.contexts[i].in_use) {
            return (int)i;
        }
    }
    return -1;
}

static int find_free_fence_slot(void) {
    size_t i;
    for (i = 0u; i < Y35A_A306_BRIDGE_MAX_FENCES; ++i) {
        if (!g_bridge.fences[i].in_use) {
            return (int)i;
        }
    }
    return -1;
}

/* --------------------------------------------------------------------------
 * Ring helpers.
 * -------------------------------------------------------------------------- */
static size_t ring_used_words(void) {
    if (g_bridge.ring.capacity == 0u) {
        return 0u;
    }
    return y35a_a306_rf_used_words(&g_bridge.ring);
}

static void submission_push(uint32_t ctx_slot, uint32_t token, uint32_t start,
                            uint32_t words) {
    y35a_a306_bridge_submission_t *sub =
        &g_bridge.submissions[g_bridge.submission_next];
    sub->context_slot = ctx_slot;
    sub->context_generation = g_bridge.contexts[ctx_slot].generation;
    sub->fence_token = token;
    sub->ring_start = start;
    sub->ring_words = words;
    sub->packet_words = (token != 0u && words >= 7u) ? (words - 7u) : words;
    g_bridge.submission_next =
        (g_bridge.submission_next + 1u) % Y35A_A306_BRIDGE_MAX_SUBMISSIONS;
    g_bridge.submission_count++;
}

/* Fence sequence for a context: arms the next token in the ring-fence core.
 * The arm is unconditional (the core refuses while a fence is pending); an
 * attached fence object, if any, records the token for status queries. */
static int32_t arm_fence_for_context(uint32_t ctx_slot) {
    bridge_context_t *c = &g_bridge.contexts[ctx_slot];
    y35a_a306_rf_status s;
    uint32_t token = 0u;
    if (g_bridge.ring.pending) {
        return 0;
    }
    s = y35a_a306_rf_fence_arm(&g_bridge.ring, &g_bridge.fence_mem,
                               (void *)&g_bridge.fence_word,
                               Y35A_A306_PM4_EVENT_CACHE_FLUSH_TS,
                               (uint64_t)Y35A_A306_BRIDGE_FENCE_WORD_PA, &token);
    if (s != Y35A_A306_RF_OK) {
        return rf_to_bridge(s);
    }
    /* The core books the 7-word fence sequence as 3 packets (close + 2 extra);
     * from the bridge's point of view it is one logical submission. */
    if (g_bridge.ring.packets >= 3u) {
        g_bridge.ring.packets -= 2u;
    }
    if (c->fence_slot != 0xffffffffu && g_bridge.fences[c->fence_slot].in_use) {
        g_bridge.fences[c->fence_slot].token = token;
    }
    c->attached_token = token;
    return 0;
}

/* --------------------------------------------------------------------------
 * Backend submit contract (P3).
 *
 * Every submission the bridge encodes is first checked against the dry-run
 * contract: the ring interval [start, start + words) must hold only packets
 * the PM4 validator accepts, every IB1 reference must stay inside the IOVA
 * window, and the interval must end with the fence word write carrying the
 * armed token. Only a channel that declared submit_authorized == 1 is then
 * handed the real submission; every other channel is refused without the
 * callback ever being invoked (stats.submit_refused, last_backend_result =
 * Y35A_A306_BRIDGE_ERR_NOT_AUTHORIZED). A refusal never fails the GLD slot:
 * the encoded ring remains a dry-run artifact.
 * -------------------------------------------------------------------------- */
static int32_t bridge_submit_validate(uint32_t token, uint32_t start,
                                      uint32_t words) {
    y35a_a306_rf_snapshot snap;
    y35a_a306_pm4_packet pkt;
    y35a_a306_pm4_packet chk;
    y35a_a306_pm4_status ps;
    size_t mask, at;
    uint32_t remaining;
    uint32_t fence_seen = 0u;

    if (y35a_a306_rf_snapshot_read(&g_bridge.ring, &snap) != Y35A_A306_RF_OK) {
        return Y35A_A306_BRIDGE_ERR_RING;
    }
    if (!snap.valid || snap.hung) {
        return Y35A_A306_BRIDGE_ERR_RING;
    }
    if (words == 0u || (size_t)words > snap.capacity) {
        return Y35A_A306_BRIDGE_ERR_RING;
    }
    if ((size_t)start >= snap.capacity) {
        return Y35A_A306_BRIDGE_ERR_OUT_OF_RANGE;
    }
    mask = snap.capacity - 1u;
    at = (size_t)start;
    remaining = words;
    while (remaining > 0u) {
        const uint32_t *p = &g_bridge.ring.words[at];
        uint32_t hdr;
        size_t need;
        if (at >= snap.capacity) {
            return Y35A_A306_BRIDGE_ERR_RING;
        }
        hdr = p[0];
        if ((hdr & Y35A_A306_PM4_TYPE_MASK) == Y35A_A306_PM4_TYPE3) {
            uint32_t op = (hdr >> 8) & Y35A_A306_PM4_OPCODE_MASK;
            if (op == Y35A_A306_RF_OP_CP_INDIRECT_BUFFER_PFD ||
                op == Y35A_A306_RF_OP_CP_INDIRECT_BUFFER_PFE) {
                uint64_t pa, ib_words;
                if (remaining < 3u || at + 3u > snap.capacity) {
                    return Y35A_A306_BRIDGE_ERR_OUT_OF_RANGE;
                }
                pa = g_bridge.ring.words[at + 1u];
                ib_words = g_bridge.ring.words[at + 2u];
                if (!ib1_window_ok(pa, ib_words)) {
                    return Y35A_A306_BRIDGE_ERR_OUT_OF_RANGE;
                }
                at = (at + 3u) & mask;
                remaining -= 3u;
                continue;
            }
        }
        ps = y35a_a306_pm4_decode_header(hdr, &pkt);
        if (ps != Y35A_A306_PM4_OK) {
            return Y35A_A306_BRIDGE_ERR_RING;
        }
        need = (size_t)pkt.count + 1u;
        if (need > (size_t)remaining || at + need > snap.capacity) {
            return Y35A_A306_BRIDGE_ERR_RING;
        }
        ps = y35a_a306_pm4_validate_packet(p, need, &chk);
        if (ps != Y35A_A306_PM4_OK) {
            return Y35A_A306_BRIDGE_ERR_RING;
        }
        if (chk.type == Y35A_A306_PM4_TYPE3 &&
            chk.opcode == Y35A_A306_PM4_OP_CP_MEM_WRITE) {
            uint64_t pa = g_bridge.ring.words[at + 1u];
            uint32_t value = g_bridge.ring.words[at + 2u];
            if (pa == (uint64_t)Y35A_A306_BRIDGE_FENCE_WORD_PA &&
                value == token) {
                fence_seen = 1u;
            }
        }
        at = (at + need) & mask;
        remaining -= (uint32_t)need;
    }
    if (fence_seen == 0u) {
        return Y35A_A306_BRIDGE_ERR_FENCE;
    }
    return 0;
}

static int32_t bridge_submit_hook(uint32_t token, uint32_t start,
                                  uint32_t words) {
    int32_t vr;
    int32_t br;
    if (!g_bridge.ops_bound || g_bridge.ops.submit == NULL) {
        g_bridge.stats.submit_refused++;
        g_bridge.stats.last_backend_result =
            (uint32_t)Y35A_A306_BRIDGE_ERR_DEVICE_UNBOUND;
        return 0;
    }
    vr = bridge_submit_validate(token, start, words);
    if (vr != 0) {
        g_bridge.stats.submit_refused++;
        g_bridge.stats.last_backend_result = (uint32_t)vr;
        return vr;
    }
    if (g_bridge.ops.submit_authorized != 1u) {
        /* Unauthorized channel: a real submission is refused and the
         * callback is never invoked. The encoded ring stays in host RAM. */
        g_bridge.stats.submit_refused++;
        g_bridge.stats.last_backend_result =
            (uint32_t)Y35A_A306_BRIDGE_ERR_NOT_AUTHORIZED;
        return 0;
    }
    br = g_bridge.ops.submit(g_bridge.ops.ctx, token,
                             (uint64_t)Y35A_A306_BRIDGE_RING_BASE_PA, start,
                             words);
    g_bridge.stats.submit_calls++;
    g_bridge.stats.last_backend_result = (uint32_t)br;
    return br;
}

/* --------------------------------------------------------------------------
 * Lifecycle.
 * -------------------------------------------------------------------------- */
void y35a_bridge_reset_for_test(void) {
    memset(&g_bridge, 0, sizeof(g_bridge));
    g_bridge.fence_mem.ctx = NULL;
    g_bridge.fence_mem.read_word = bridge_fence_read;
    g_bridge.fence_mem.write_word = bridge_fence_write;
    g_bridge.fence_mem.barrier = bridge_fence_barrier;
    g_bridge.generation_counter = 0u;
    g_bridge.uc_ready = 0;
    g_bridge.uc_dryrun = 0;
    y35a_shim_reset_for_test();
}

y35a_a306_bridge_result_t y35a_bridge_init(uint32_t renderer_mask, uint32_t flags) {
    y35a_a306_rf_status s;
    uint32_t svcs[1] = { 0u };
    size_t i;

    y35a_bridge_reset_for_test();
    s = y35a_a306_rf_ring_init(&g_bridge.ring, g_bridge.ring_words,
                               Y35A_A306_BRIDGE_RING_WORDS,
                               (uint64_t)Y35A_A306_BRIDGE_RING_BASE_PA,
                               Y35A_A306_BRIDGE_IOVA_BASE,
                               Y35A_A306_BRIDGE_IOVA_SIZE,
                               Y35A_A306_BRIDGE_HANG_LIMIT);
    if (s != Y35A_A306_RF_OK) {
        return Y35A_A306_BRIDGE_ERR_RING;
    }
    for (i = 0u; i < Y35A_A306_BRIDGE_MAX_CONTEXTS; ++i) {
        g_bridge.contexts[i].fence_slot = 0xffffffffu;
    }
    /* Offline UserClient contract: private RAM ring, default-off dry-run
     * gate, no RO source (so QUERY_CHIP answers UNVERIFIED with chip id 0
     * until the kernel RO probe is reported through uc_ro_report). */
    if (y35a_a306_uc_core_init(&g_bridge.uc_state, g_bridge.uc_words,
                               Y35A_A306_UC_RING_WORDS,
                               Y35A_A306_UC_SHADOW_RING_BASE_PA,
                               Y35A_A306_UC_SHADOW_IOVA_BASE,
                               Y35A_A306_UC_SHADOW_IOVA_SIZE,
                               Y35A_A306_UC_HANG_LIMIT) != 0) {
        return Y35A_A306_BRIDGE_ERR_RING;
    }
    y35a_a306_uc_core_set_gate(&g_bridge.uc_state, Y35A_A306_UC_GATE_STARTED, 1);
    g_bridge.uc_ready = 1;
    g_bridge.initialized = 1;
    gldInitializeLibrary(svcs, NULL, renderer_mask, NULL, NULL, flags);
    return Y35A_A306_BRIDGE_OK;
}

void y35a_bridge_shutdown(void) {
    memset(&g_bridge, 0, sizeof(g_bridge));
    gldTerminateLibrary();
}

y35a_a306_bridge_result_t y35a_bridge_bind_backend(
    const y35a_a306_bridge_backend_ops_t *ops) {
    if (ops == NULL || ops->version != Y35A_A306_BRIDGE_BACKEND_OPS_VERSION ||
        ops->submit == NULL) {
        return Y35A_A306_BRIDGE_ERR_INVALID_ARG;
    }
    if (g_bridge.ops_bound) {
        return Y35A_A306_BRIDGE_ERR_INVALID_ARG;
    }
    g_bridge.ops = *ops;
    g_bridge.ops_bound = 1;
    return Y35A_A306_BRIDGE_OK;
}

y35a_a306_bridge_result_t y35a_bridge_unbind_backend(void) {
    if (!g_bridge.ops_bound) {
        return Y35A_A306_BRIDGE_ERR_DEVICE_UNBOUND;
    }
    memset(&g_bridge.ops, 0, sizeof(g_bridge.ops));
    g_bridge.ops_bound = 0;
    return Y35A_A306_BRIDGE_OK;
}

int y35a_bridge_device_bound(void) {
    return g_bridge.ops_bound;
}

/* gldInitializeLibrary / gldTerminateLibrary are resolved separately from the
 * 129-slot table and are provided by the v138 shim translation unit; the
 * bridge links against them without redefining the symbols. */

/* --------------------------------------------------------------------------
 * Export table.
 * -------------------------------------------------------------------------- */
#define Y35A_BRIDGE_ENTRY(slot_enum, sym) \
    { (uint32_t)(slot_enum), \
      (uint32_t)(Y35A_GLD_PLUGIN_TABLE_OFFSET + ((uint32_t)(slot_enum) * 8u)), \
      #sym, \
      (void *)(uintptr_t)(&(sym)) }

#define Y35A_BRIDGE_DELEGATE(slot_enum, sym) \
    { (uint32_t)(slot_enum), \
      (uint32_t)(Y35A_GLD_PLUGIN_TABLE_OFFSET + ((uint32_t)(slot_enum) * 8u)), \
      #sym, \
      NULL }

static y35a_gld_export_entry_t g_bridge_table[Y35A_GLD_SLOT_COUNT] = {
    Y35A_BRIDGE_ENTRY(Y35A_GLD_SLOT_GET_VERSION,                       gldGetVersion),
    Y35A_BRIDGE_ENTRY(Y35A_GLD_SLOT_CREATE_DEVICE,                     gldCreateDevice),
    Y35A_BRIDGE_ENTRY(Y35A_GLD_SLOT_DESTROY_DEVICE,                    gldDestroyDevice),
    Y35A_BRIDGE_DELEGATE(Y35A_GLD_SLOT_POPULATE_RENDERER_INFO,         gldPopulateRendererInfo),
    Y35A_BRIDGE_DELEGATE(Y35A_GLD_SLOT_CREATE_DEVICE_PARTITION_GROUP,  gldCreateDevicePartitionGroup),
    Y35A_BRIDGE_DELEGATE(Y35A_GLD_SLOT_DESTROY_DEVICE_PARTITION_GROUP, gldDestroyDevicePartitionGroup),
    Y35A_BRIDGE_DELEGATE(Y35A_GLD_SLOT_CREATE_DEVICE_PARTITION,        gldCreateDevicePartition),
    Y35A_BRIDGE_DELEGATE(Y35A_GLD_SLOT_DESTROY_DEVICE_PARTITION,       gldDestroyDevicePartition),
    Y35A_BRIDGE_DELEGATE(Y35A_GLD_SLOT_GET_DEVICE_PARTITION_INFO,      gldGetDevicePartitionInfo),
    Y35A_BRIDGE_DELEGATE(Y35A_GLD_SLOT_CHOOSE_PIXEL_FORMAT,            gldChoosePixelFormat),
    Y35A_BRIDGE_DELEGATE(Y35A_GLD_SLOT_DESTROY_PIXEL_FORMAT,           gldDestroyPixelFormat),
    Y35A_BRIDGE_DELEGATE(Y35A_GLD_SLOT_CREATE_SHARE_GROUP,             gldCreateShareGroup),
    Y35A_BRIDGE_DELEGATE(Y35A_GLD_SLOT_DESTROY_SHARE_GROUP,            gldDestroyShareGroup),
    Y35A_BRIDGE_ENTRY(Y35A_GLD_SLOT_CREATE_CONTEXT,                    gldCreateContext),
    Y35A_BRIDGE_DELEGATE(Y35A_GLD_SLOT_RECLAIM_CONTEXT,                gldReclaimContext),
    Y35A_BRIDGE_ENTRY(Y35A_GLD_SLOT_DESTROY_CONTEXT,                   gldDestroyContext),
    Y35A_BRIDGE_DELEGATE(Y35A_GLD_SLOT_ATTACH_DRAWABLE,                gldAttachDrawable),
    Y35A_BRIDGE_DELEGATE(Y35A_GLD_SLOT_POPULATE_CONTEXT_DISPATCH,      gldPopulateContextDispatch),
    Y35A_BRIDGE_DELEGATE(Y35A_GLD_SLOT_UPDATE_DISPATCH,                gldUpdateDispatch),
    Y35A_BRIDGE_DELEGATE(Y35A_GLD_SLOT_UPDATE_READ_FRAMEBUFFER,        gldUpdateReadFramebuffer),
    Y35A_BRIDGE_DELEGATE(Y35A_GLD_SLOT_UPDATE_DRAW_FRAMEBUFFER,        gldUpdateDrawFramebuffer),
    Y35A_BRIDGE_DELEGATE(Y35A_GLD_SLOT_UPDATE_TRANSFORM_FEEDBACK_STATE, gldUpdateTransformFeedbackState),
    Y35A_BRIDGE_ENTRY(Y35A_GLD_SLOT_GET_DEVICE_STRING,                 gldGetDeviceString),
    Y35A_BRIDGE_ENTRY(Y35A_GLD_SLOT_GET_ERROR,                         gldGetError),
    Y35A_BRIDGE_DELEGATE(Y35A_GLD_SLOT_SET_INTEGER,                    gldSetInteger),
    Y35A_BRIDGE_DELEGATE(Y35A_GLD_SLOT_GET_INTEGER,                    gldGetInteger),
    Y35A_BRIDGE_ENTRY(Y35A_GLD_SLOT_CLEAR_FRAMEBUFFER_DATA,            gldClearFramebufferData),
    Y35A_BRIDGE_DELEGATE(Y35A_GLD_SLOT_BLIT_FRAMEBUFFER_DATA,          gldBlitFramebufferData),
    Y35A_BRIDGE_DELEGATE(Y35A_GLD_SLOT_READ_FRAMEBUFFER_DATA,          gldReadFramebufferData),
    Y35A_BRIDGE_ENTRY(Y35A_GLD_SLOT_PRESENT_FRAMEBUFFER_DATA,          gldPresentFramebufferData),
    Y35A_BRIDGE_ENTRY(Y35A_GLD_SLOT_FLUSH_CONTEXT,                     gldFlushContext),
    Y35A_BRIDGE_ENTRY(Y35A_GLD_SLOT_FINISH_CONTEXT,                    gldFinishContext),
    Y35A_BRIDGE_ENTRY(Y35A_GLD_SLOT_WAIT_FOR_CONTEXT,                  gldWaitForContext),
    Y35A_BRIDGE_DELEGATE(Y35A_GLD_SLOT_TEST_OBJECT,                    gldTestObject),
    Y35A_BRIDGE_DELEGATE(Y35A_GLD_SLOT_FLUSH_OBJECT,                   gldFlushObject),
    Y35A_BRIDGE_DELEGATE(Y35A_GLD_SLOT_FINISH_OBJECT,                  gldFinishObject),
    Y35A_BRIDGE_DELEGATE(Y35A_GLD_SLOT_WAIT_FOR_OBJECT,                gldWaitForObject),
    Y35A_BRIDGE_ENTRY(Y35A_GLD_SLOT_CREATE_TEXTURE,                    gldCreateTexture),
    Y35A_BRIDGE_DELEGATE(Y35A_GLD_SLOT_IS_TEXTURE_RESIDENT,            gldIsTextureResident),
    Y35A_BRIDGE_DELEGATE(Y35A_GLD_SLOT_MODIFY_TEXTURE,                 gldModifyTexture),
    Y35A_BRIDGE_DELEGATE(Y35A_GLD_SLOT_GENERATE_TEX_MIPMAPS,           gldGenerateTexMipmaps),
    Y35A_BRIDGE_DELEGATE(Y35A_GLD_SLOT_LOAD_TEXTURE,                   gldLoadTexture),
    Y35A_BRIDGE_DELEGATE(Y35A_GLD_SLOT_UNBIND_TEXTURE,                 gldUnbindTexture),
    Y35A_BRIDGE_DELEGATE(Y35A_GLD_SLOT_RECLAIM_TEXTURE,                gldReclaimTexture),
    Y35A_BRIDGE_ENTRY(Y35A_GLD_SLOT_DESTROY_TEXTURE,                   gldDestroyTexture),
    Y35A_BRIDGE_DELEGATE(Y35A_GLD_SLOT_COPY_TEX_SUB_IMAGE,             gldCopyTexSubImage),
    Y35A_BRIDGE_DELEGATE(Y35A_GLD_SLOT_MODIFY_TEX_SUB_IMAGE,           gldModifyTexSubImage),
    Y35A_BRIDGE_DELEGATE(Y35A_GLD_SLOT_GET_TEXTURE_LEVEL_INFO,         gldGetTextureLevelInfo),
    Y35A_BRIDGE_DELEGATE(Y35A_GLD_SLOT_RESTORE_TEXTURE_DATA,           gldRestoreTextureData),
    Y35A_BRIDGE_DELEGATE(Y35A_GLD_SLOT_GET_TEXTURE_ALLOC_IDENTIFIERS,  gldGetTextureAllocationIdentifiers),
    Y35A_BRIDGE_DELEGATE(Y35A_GLD_SLOT_COPY_TEXTURE_DATA,              gldCopyTextureData),
    Y35A_BRIDGE_ENTRY(Y35A_GLD_SLOT_CREATE_BUFFER,                     gldCreateBuffer),
    Y35A_BRIDGE_DELEGATE(Y35A_GLD_SLOT_BUFFER_SUB_DATA,                gldBufferSubData),
    Y35A_BRIDGE_DELEGATE(Y35A_GLD_SLOT_COPY_BUFFER_SUB_DATA,           gldCopyBufferSubData),
    Y35A_BRIDGE_DELEGATE(Y35A_GLD_SLOT_LOAD_BUFFER,                    gldLoadBuffer),
    Y35A_BRIDGE_DELEGATE(Y35A_GLD_SLOT_RESTORE_BUFFER_DATA,            gldRestoreBufferData),
    Y35A_BRIDGE_DELEGATE(Y35A_GLD_SLOT_UNBIND_BUFFER,                  gldUnbindBuffer),
    Y35A_BRIDGE_DELEGATE(Y35A_GLD_SLOT_RECLAIM_BUFFER,                 gldReclaimBuffer),
    Y35A_BRIDGE_ENTRY(Y35A_GLD_SLOT_DESTROY_BUFFER,                    gldDestroyBuffer),
    Y35A_BRIDGE_DELEGATE(Y35A_GLD_SLOT_GET_BUFFER_ALLOC_IDENTIFIERS,   gldGetBufferAllocationIdentifiers),
    Y35A_BRIDGE_DELEGATE(Y35A_GLD_SLOT_GET_MEMORY_PLUGIN,              gldGetMemoryPlugin),
    Y35A_BRIDGE_DELEGATE(Y35A_GLD_SLOT_SET_MEMORY_PLUGIN,              gldSetMemoryPlugin),
    Y35A_BRIDGE_DELEGATE(Y35A_GLD_SLOT_TEST_MEMORY_PLUGIN,             gldTestMemoryPlugin),
    Y35A_BRIDGE_DELEGATE(Y35A_GLD_SLOT_FLUSH_MEMORY_PLUGIN,            gldFlushMemoryPlugin),
    Y35A_BRIDGE_DELEGATE(Y35A_GLD_SLOT_DESTROY_MEMORY_PLUGIN,          gldDestroyMemoryPlugin),
    Y35A_BRIDGE_ENTRY(Y35A_GLD_SLOT_CREATE_FRAMEBUFFER,                gldCreateFramebuffer),
    Y35A_BRIDGE_DELEGATE(Y35A_GLD_SLOT_LOAD_FRAMEBUFFER,               gldLoadFramebuffer),
    Y35A_BRIDGE_DELEGATE(Y35A_GLD_SLOT_UNBIND_FRAMEBUFFER,             gldUnbindFramebuffer),
    Y35A_BRIDGE_DELEGATE(Y35A_GLD_SLOT_DISCARD_FRAMEBUFFER,            gldDiscardFramebuffer),
    Y35A_BRIDGE_DELEGATE(Y35A_GLD_SLOT_RECLAIM_FRAMEBUFFER,            gldReclaimFramebuffer),
    Y35A_BRIDGE_ENTRY(Y35A_GLD_SLOT_DESTROY_FRAMEBUFFER,               gldDestroyFramebuffer),
    Y35A_BRIDGE_DELEGATE(Y35A_GLD_SLOT_CREATE_PIPELINE_PROGRAM,        gldCreatePipelineProgram),
    Y35A_BRIDGE_DELEGATE(Y35A_GLD_SLOT_GET_PIPELINE_PROGRAM_INFO,      gldGetPipelineProgramInfo),
    Y35A_BRIDGE_DELEGATE(Y35A_GLD_SLOT_MODIFY_PIPELINE_PROGRAM,        gldModifyPipelineProgram),
    Y35A_BRIDGE_DELEGATE(Y35A_GLD_SLOT_UNBIND_PIPELINE_PROGRAM,        gldUnbindPipelineProgram),
    Y35A_BRIDGE_DELEGATE(Y35A_GLD_SLOT_DESTROY_PIPELINE_PROGRAM,       gldDestroyPipelineProgram),
    Y35A_BRIDGE_DELEGATE(Y35A_GLD_SLOT_CREATE_PROGRAM,                 gldCreateProgram),
    Y35A_BRIDGE_DELEGATE(Y35A_GLD_SLOT_DESTROY_PROGRAM,                gldDestroyProgram),
    Y35A_BRIDGE_DELEGATE(Y35A_GLD_SLOT_CREATE_VERTEX_ARRAY,            gldCreateVertexArray),
    Y35A_BRIDGE_DELEGATE(Y35A_GLD_SLOT_MODIFY_VERTEX_ARRAY,            gldModifyVertexArray),
    Y35A_BRIDGE_DELEGATE(Y35A_GLD_SLOT_FLUSH_VERTEX_ARRAY,             gldFlushVertexArray),
    Y35A_BRIDGE_DELEGATE(Y35A_GLD_SLOT_UNBIND_VERTEX_ARRAY,            gldUnbindVertexArray),
    Y35A_BRIDGE_DELEGATE(Y35A_GLD_SLOT_RECLAIM_VERTEX_ARRAY,           gldReclaimVertexArray),
    Y35A_BRIDGE_DELEGATE(Y35A_GLD_SLOT_DESTROY_VERTEX_ARRAY,           gldDestroyVertexArray),
    Y35A_BRIDGE_ENTRY(Y35A_GLD_SLOT_CREATE_FENCE,                      gldCreateFence),
    Y35A_BRIDGE_ENTRY(Y35A_GLD_SLOT_SET_FENCE_ON_CONTEXT,              gldSetFenceOnContext),
    Y35A_BRIDGE_DELEGATE(Y35A_GLD_SLOT_SET_FENCE_ON_QUEUE,             gldSetFenceOnQueue),
    Y35A_BRIDGE_DELEGATE(Y35A_GLD_SLOT_CLEAR_FENCE,                    gldClearFence),
    Y35A_BRIDGE_DELEGATE(Y35A_GLD_SLOT_FLUSH_FENCE_ON_QUEUE,           gldFlushFenceOnQueue),
    Y35A_BRIDGE_DELEGATE(Y35A_GLD_SLOT_FINISH_FENCE_ON_QUEUE,          gldFinishFenceOnQueue),
    Y35A_BRIDGE_ENTRY(Y35A_GLD_SLOT_WAIT_FOR_FENCE_ON_CONTEXT,         gldWaitForFenceOnContext),
    Y35A_BRIDGE_DELEGATE(Y35A_GLD_SLOT_WAIT_FOR_FENCE_ON_QUEUE,        gldWaitForFenceOnQueue),
    Y35A_BRIDGE_ENTRY(Y35A_GLD_SLOT_GET_FENCE_STATUS,                  gldGetFenceStatus),
    Y35A_BRIDGE_DELEGATE(Y35A_GLD_SLOT_GET_FENCE_PROFILING_INFO,       gldGetFenceProfilingInfo),
    Y35A_BRIDGE_ENTRY(Y35A_GLD_SLOT_DESTROY_FENCE,                     gldDestroyFence),
    Y35A_BRIDGE_DELEGATE(Y35A_GLD_SLOT_CREATE_QUERY,                   gldCreateQuery),
    Y35A_BRIDGE_DELEGATE(Y35A_GLD_SLOT_MODIFY_QUERY,                   gldModifyQuery),
    Y35A_BRIDGE_DELEGATE(Y35A_GLD_SLOT_GET_QUERY_INFO,                 gldGetQueryInfo),
    Y35A_BRIDGE_DELEGATE(Y35A_GLD_SLOT_DESTROY_QUERY,                  gldDestroyQuery),
    Y35A_BRIDGE_DELEGATE(Y35A_GLD_SLOT_OBJECT_PURGEABLE,               gldObjectPurgeable),
    Y35A_BRIDGE_DELEGATE(Y35A_GLD_SLOT_OBJECT_UNPURGEABLE,             gldObjectUnpurgeable),
    Y35A_BRIDGE_DELEGATE(Y35A_GLD_SLOT_CREATE_SAMPLER,                 gldCreateSampler),
    Y35A_BRIDGE_DELEGATE(Y35A_GLD_SLOT_DESTROY_SAMPLER,                gldDestroySampler),
    Y35A_BRIDGE_DELEGATE(Y35A_GLD_SLOT_CREATE_COMPUTE_CONTEXT,         gldCreateComputeContext),
    Y35A_BRIDGE_DELEGATE(Y35A_GLD_SLOT_DESTROY_COMPUTE_CONTEXT,        gldDestroyComputeContext),
    Y35A_BRIDGE_DELEGATE(Y35A_GLD_SLOT_CREATE_QUEUE,                   gldCreateQueue),
    Y35A_BRIDGE_DELEGATE(Y35A_GLD_SLOT_DESTROY_QUEUE,                  gldDestroyQueue),
    Y35A_BRIDGE_DELEGATE(Y35A_GLD_SLOT_FLUSH_QUEUE,                    gldFlushQueue),
    Y35A_BRIDGE_DELEGATE(Y35A_GLD_SLOT_FINISH_QUEUE,                   gldFinishQueue),
    Y35A_BRIDGE_DELEGATE(Y35A_GLD_SLOT_CREATE_COMPUTE_MODULE,          gldCreateComputeModule),
    Y35A_BRIDGE_DELEGATE(Y35A_GLD_SLOT_DESTROY_COMPUTE_MODULE,         gldDestroyComputeModule),
    Y35A_BRIDGE_DELEGATE(Y35A_GLD_SLOT_COMPILE_COMPUTE_MODULE,         gldCompileComputeModule),
    Y35A_BRIDGE_DELEGATE(Y35A_GLD_SLOT_LINK_COMPUTE_MODULES,           gldLinkComputeModules),
    Y35A_BRIDGE_DELEGATE(Y35A_GLD_SLOT_WRITE_COMPUTE_MODULE_BINARY,    gldWriteComputeModuleBinary),
    Y35A_BRIDGE_DELEGATE(Y35A_GLD_SLOT_CREATE_COMPUTE_PROGRAM,         gldCreateComputeProgram),
    Y35A_BRIDGE_DELEGATE(Y35A_GLD_SLOT_DESTROY_COMPUTE_PROGRAM,        gldDestroyComputeProgram),
    Y35A_BRIDGE_DELEGATE(Y35A_GLD_SLOT_LINK_COMPUTE_PROGRAM,           gldLinkComputeProgram),
    Y35A_BRIDGE_DELEGATE(Y35A_GLD_SLOT_BUILD_COMPUTE_PROGRAM,          gldBuildComputeProgram),
    Y35A_BRIDGE_DELEGATE(Y35A_GLD_SLOT_WRITE_COMPUTE_PROGRAM_BINARY,   gldWriteComputeProgramBinary),
    Y35A_BRIDGE_DELEGATE(Y35A_GLD_SLOT_CREATE_KERNEL,                  gldCreateKernel),
    Y35A_BRIDGE_DELEGATE(Y35A_GLD_SLOT_DESTROY_KERNEL,                 gldDestroyKernel),
    Y35A_BRIDGE_DELEGATE(Y35A_GLD_SLOT_EXECUTE_KERNEL,                 gldExecuteKernel),
    Y35A_BRIDGE_DELEGATE(Y35A_GLD_SLOT_EXECUTE_NATIVE_KERNEL,          gldExecuteNativeKernel),
    Y35A_BRIDGE_DELEGATE(Y35A_GLD_SLOT_COPY_BUFFER_DATA_WITH_QUEUE,    gldCopyBufferDataWithQueue),
    Y35A_BRIDGE_DELEGATE(Y35A_GLD_SLOT_COPY_TEXTURE_DATA_WITH_QUEUE,   gldCopyTextureDataWithQueue),
    Y35A_BRIDGE_DELEGATE(Y35A_GLD_SLOT_COPY_BUF_TO_TEX_WITH_QUEUE,     gldCopyBufferDataToTextureWithQueue),
    Y35A_BRIDGE_DELEGATE(Y35A_GLD_SLOT_COPY_TEX_TO_BUF_WITH_QUEUE,     gldCopyTextureDataToBufferWithQueue),
    Y35A_BRIDGE_DELEGATE(Y35A_GLD_SLOT_READ_TEXTURE_DATA,              gldReadTextureData),
    Y35A_BRIDGE_DELEGATE(Y35A_GLD_SLOT_FINISH_BUFFER_CPU_ACCESS,       gldFinishBufferCPUAccess)
};

static int bridge_table_patched = 0;

/* Non-bridged slots take their function pointer from the v138 shim table so
 * both tables agree byte-for-byte on every unbridged slot. */
static void bridge_patch_table(void) {
    const y35a_gld_export_entry_t *shim_tbl = NULL;
    size_t shim_count = 0u, i;
    if (bridge_table_patched) {
        return;
    }
    if (y35a_shim_get_export_table(&shim_tbl, &shim_count) != Y35A_SHIM_OK ||
        shim_count != Y35A_GLD_SLOT_COUNT || shim_tbl == NULL) {
        return;
    }
    for (i = 0u; i < Y35A_GLD_SLOT_COUNT; ++i) {
        if (g_bridge_table[i].fn == NULL) {
            g_bridge_table[i].fn = shim_tbl[i].fn;
        }
    }
    bridge_table_patched = 1;
}

const y35a_gld_export_entry_t *y35a_bridge_get_export_table(size_t *out_count) {
    bridge_patch_table();
    if (out_count != NULL) {
        *out_count = Y35A_GLD_SLOT_COUNT;
    }
    return g_bridge_table;
}

y35a_shim_status_t y35a_bridge_validate_export_table(
    const y35a_gld_export_entry_t *table, size_t count,
    y35a_shim_sym_resolver_fn_t resolver, void *resolver_ctx,
    size_t *out_failed_slot) {
    const y35a_gld_export_entry_t *shim_tbl = NULL;
    size_t shim_count = 0u, i;
    if (out_failed_slot != NULL) {
        *out_failed_slot = Y35A_GLD_SLOT_COUNT;
    }
    if (table == NULL) {
        return (y35a_shim_status_t)Y35A_A306_BRIDGE_ERR_INVALID_ARG;
    }
    if (count != Y35A_GLD_SLOT_COUNT) {
        return Y35A_SHIM_ERR_TABLE_ORDER;
    }
    bridge_patch_table();
    if (y35a_shim_get_export_table(&shim_tbl, &shim_count) != Y35A_SHIM_OK ||
        shim_count != Y35A_GLD_SLOT_COUNT || shim_tbl == NULL) {
        return Y35A_SHIM_ERR_TABLE_ORDER;
    }
    for (i = 0u; i < Y35A_GLD_SLOT_COUNT; ++i) {
        uint32_t expected_off = (uint32_t)(Y35A_GLD_PLUGIN_TABLE_OFFSET + (i * 8u));
        void *resolved;
        if (table[i].slot != (uint32_t)i || table[i].plugin_offset != expected_off ||
            table[i].name == NULL || strcmp(table[i].name, shim_tbl[i].name) != 0) {
            if (out_failed_slot != NULL) {
                *out_failed_slot = i;
            }
            return Y35A_SHIM_ERR_TABLE_ORDER;
        }
        resolved = (resolver != NULL) ? resolver(table[i].name, resolver_ctx)
                                      : table[i].fn;
        if (resolved == NULL) {
            if (out_failed_slot != NULL) {
                *out_failed_slot = i;
            }
            return Y35A_SHIM_ERR_SYMBOL_MISSING;
        }
    }
    return Y35A_SHIM_OK;
}

/* --------------------------------------------------------------------------
 * GLD slot implementations (23 bridged slots).
 * -------------------------------------------------------------------------- */
uint32_t gldGetVersion(uint32_t *out_major, uint32_t *out_minor, uint32_t *out_flags,
                       uint32_t *out_renderer_id) {
    if (out_major == NULL || out_minor == NULL || out_flags == NULL ||
        out_renderer_id == NULL) {
        g_bridge.stats.calls_total++;
        g_bridge.stats.last_error = (uint32_t)Y35A_A306_BRIDGE_ERR_INVALID_ARG;
        g_bridge.stats.last_error_slot = Y35A_GLD_SLOT_GET_VERSION;
        return 0u;
    }
    *out_major = Y35A_GLD_REQ_MAJOR;
    *out_minor = Y35A_GLD_REQ_MINOR;
    *out_flags = Y35A_GLD_REQ_FLAGS;
    *out_renderer_id = Y35A_SHIM_GLD_RENDERER_ID_A306;
    g_bridge.stats.calls_total++;
    g_bridge.stats.last_error = 0u;
    g_bridge.stats.last_error_slot = Y35A_GLD_SLOT_GET_VERSION;
    return 1u;
}

int32_t gldCreateDevice(void **out_device_priv, uint32_t display_mask, void *io_data_out) {
    int32_t r = gate(Y35A_GLD_SLOT_CREATE_DEVICE);
    (void)display_mask;
    (void)io_data_out;
    if (out_device_priv != NULL) {
        *out_device_priv = NULL;
    }
    if (r != 0) {
        return r;
    }
    if (out_device_priv == NULL) {
        return fail_slot(Y35A_GLD_SLOT_CREATE_DEVICE, Y35A_A306_BRIDGE_ERR_INVALID_ARG);
    }
    if (!g_bridge.devices[0].in_use) {
        g_bridge.devices[0].in_use = 1u;
        g_bridge.devices[0].generation = next_generation();
        g_bridge.stats.devices_created++;
    }
    *out_device_priv = make_handle(0u, g_bridge.devices[0].generation);
    return ok_slot(Y35A_GLD_SLOT_CREATE_DEVICE);
}

int32_t gldDestroyDevice(void *device_priv) {
    int32_t r = gate(Y35A_GLD_SLOT_DESTROY_DEVICE);
    if (r != 0) {
        return r;
    }
    if (device_priv == NULL) {
        return fail_slot(Y35A_GLD_SLOT_DESTROY_DEVICE, Y35A_A306_BRIDGE_ERR_INVALID_ARG);
    }
    if (!g_bridge.devices[0].in_use ||
        g_bridge.devices[0].generation != (uint32_t)((uintptr_t)device_priv >> 32) ||
        (uintptr_t)device_priv != ((uintptr_t)g_bridge.devices[0].generation << 32)) {
        return fail_slot(Y35A_GLD_SLOT_DESTROY_DEVICE, Y35A_A306_BRIDGE_ERR_STALE_HANDLE);
    }
    g_bridge.devices[0].in_use = 0u;
    return ok_slot(Y35A_GLD_SLOT_DESTROY_DEVICE);
}

const char *gldGetDeviceString(void *device_priv, uint32_t pname) {
    const char *s = NULL;
    const y35a_gld_export_entry_t *shim_tbl = NULL;
    size_t shim_count = 0u;
    if (y35a_shim_get_export_table(&shim_tbl, &shim_count) == Y35A_SHIM_OK &&
        shim_count == Y35A_GLD_SLOT_COUNT && shim_tbl != NULL &&
        shim_tbl[Y35A_GLD_SLOT_GET_DEVICE_STRING].fn != NULL) {
        typedef const char *(*get_device_string_fn_t)(void *, uint32_t);
        get_device_string_fn_t fn =
            (get_device_string_fn_t)(uintptr_t)shim_tbl[Y35A_GLD_SLOT_GET_DEVICE_STRING].fn;
        s = fn(device_priv, pname);
    }
    g_bridge.stats.calls_total++;
    g_bridge.stats.last_error_slot = Y35A_GLD_SLOT_GET_DEVICE_STRING;
    if (s == NULL) {
        g_bridge.stats.last_error = (uint32_t)Y35A_A306_BRIDGE_ERR_INVALID_ARG;
    } else {
        g_bridge.stats.last_error = 0u;
    }
    return s;
}

int32_t gldGetError(void *ctx) {
    (void)ctx;
    g_bridge.stats.calls_total++;
    /* A get-error query reports the last failure; it must not overwrite the
     * slot that recorded it. */
    return (int32_t)g_bridge.stats.last_error;
}

int32_t gldCreateContext(void *device_priv, void *gli_ctx_sub, void *sharegroup_or_pf,
                         void *limits_out, void *gli_err_ptr, void *ctx_out) {
    int32_t r = gate(Y35A_GLD_SLOT_CREATE_CONTEXT);
    uint32_t dev_slot = 0u;
    int slot;
    (void)gli_ctx_sub;
    (void)sharegroup_or_pf;
    (void)limits_out;
    (void)gli_err_ptr;
    if (ctx_out != NULL) {
        *(void **)ctx_out = NULL;
    }
    if (r != 0) {
        return r;
    }
    if (ctx_out == NULL) {
        return fail_slot(Y35A_GLD_SLOT_CREATE_CONTEXT, Y35A_A306_BRIDGE_ERR_INVALID_ARG);
    }
    if (device_priv == NULL) {
        return fail_slot(Y35A_GLD_SLOT_CREATE_CONTEXT, Y35A_A306_BRIDGE_ERR_INVALID_ARG);
    }
    {
        uint32_t slot = 0u, gen = 0u;
        unpack_handle(device_priv, &slot, &gen);
        if (slot >= 1u) {
            return fail_slot(Y35A_GLD_SLOT_CREATE_CONTEXT, Y35A_A306_BRIDGE_ERR_OUT_OF_RANGE);
        }
        if (!g_bridge.devices[slot].in_use || gen == 0u ||
            g_bridge.devices[slot].generation != gen) {
            return fail_slot(Y35A_GLD_SLOT_CREATE_CONTEXT, Y35A_A306_BRIDGE_ERR_STALE_HANDLE);
        }
        dev_slot = slot;
    }
    slot = find_free_context_slot();
    if (slot < 0) {
        return fail_slot(Y35A_GLD_SLOT_CREATE_CONTEXT, Y35A_A306_BRIDGE_ERR_TABLE_FULL);
    }
    g_bridge.contexts[slot].in_use = 1u;
    g_bridge.contexts[slot].generation = next_generation();
    g_bridge.contexts[slot].device_generation = g_bridge.devices[dev_slot].generation;
    g_bridge.contexts[slot].fence_slot = 0xffffffffu;
    g_bridge.contexts[slot].attached_token = 0u;
    g_bridge.stats.contexts_created++;
    *(void **)ctx_out = make_handle((uint32_t)slot, g_bridge.contexts[slot].generation);
    return ok_slot(Y35A_GLD_SLOT_CREATE_CONTEXT);
}

int32_t gldDestroyContext(void *ctx) {
    int32_t r = gate(Y35A_GLD_SLOT_DESTROY_CONTEXT);
    uint32_t slot = 0u;
    if (r != 0) {
        return r;
    }
    if (context_lookup_internal(ctx, &slot) != 0) {
        return (int32_t)g_bridge.stats.last_error;
    }
    if (g_bridge.ring.pending &&
        g_bridge.contexts[slot].attached_token == g_bridge.ring.pending_token) {
        return fail_slot(Y35A_GLD_SLOT_DESTROY_CONTEXT, Y35A_A306_BRIDGE_ERR_INVALID_ARG);
    }
    g_bridge.contexts[slot].in_use = 0u;
    return ok_slot(Y35A_GLD_SLOT_DESTROY_CONTEXT);
}

static int32_t create_object(void *ctx, void *desc, void **out, uint32_t slot_id,
                             y35a_a306_bridge_obj_kind_t kind) {
    int32_t r = gate(slot_id);
    uint32_t ctx_slot = 0u;
    int slot;
    if (out != NULL) {
        *out = NULL;
    }
    if (r != 0) {
        return r;
    }
    if (ctx == NULL || desc == NULL || out == NULL) {
        return fail_slot(slot_id, Y35A_A306_BRIDGE_ERR_INVALID_ARG);
    }
    if (context_lookup_internal(ctx, &ctx_slot) != 0) {
        return (int32_t)g_bridge.stats.last_error;
    }
    slot = find_free_object_slot();
    if (slot < 0) {
        return fail_slot(slot_id, Y35A_A306_BRIDGE_ERR_TABLE_FULL);
    }
    memset(&g_bridge.objects[slot], 0, sizeof(g_bridge.objects[slot]));
    g_bridge.objects[slot].in_use = 1u;
    g_bridge.objects[slot].generation = next_generation();
    g_bridge.objects[slot].context_slot = ctx_slot;
    g_bridge.objects[slot].context_generation = g_bridge.contexts[ctx_slot].generation;
    g_bridge.objects[slot].kind = kind;
    *out = make_handle((uint32_t)slot, g_bridge.objects[slot].generation);
    return 0;
}

int32_t gldCreateBuffer(void *ctx, void *desc, void **out) {
    const y35a_a306_bridge_buffer_desc_t *bd;
    int32_t r;
    if (out != NULL) {
        *out = NULL;
    }
    r = gate(Y35A_GLD_SLOT_CREATE_BUFFER);
    if (r != 0) {
        return r;
    }
    if (desc == NULL) {
        return fail_slot(Y35A_GLD_SLOT_CREATE_BUFFER, Y35A_A306_BRIDGE_ERR_INVALID_ARG);
    }
    bd = (const y35a_a306_bridge_buffer_desc_t *)desc;
    if (bd->size_bytes == 0u || bd->flags != 0u) {
        return fail_slot(Y35A_GLD_SLOT_CREATE_BUFFER, Y35A_A306_BRIDGE_ERR_INVALID_ARG);
    }
    r = create_object(ctx, desc, out, Y35A_GLD_SLOT_CREATE_BUFFER, Y35A_A306_BRIDGE_OBJ_BUFFER);
    if (r != 0) {
        return r;
    }
    {
        uint32_t slot = 0u, gen = 0u;
        unpack_handle(*out, &slot, &gen);
        g_bridge.objects[slot].size_bytes = bd->size_bytes;
    }
    g_bridge.stats.buffers_created++;
    return ok_slot(Y35A_GLD_SLOT_CREATE_BUFFER);
}

int32_t gldCreateTexture(void *ctx, void *desc, void **out) {
    const y35a_a306_bridge_texture_desc_t *td;
    y35a_shim_iosurface_format_map_t map;
    y35a_shim_status_t ms;
    int32_t r;
    uint32_t slot = 0u;
    if (out != NULL) {
        *out = NULL;
    }
    r = gate(Y35A_GLD_SLOT_CREATE_TEXTURE);
    if (r != 0) {
        return r;
    }
    if (desc == NULL) {
        return fail_slot(Y35A_GLD_SLOT_CREATE_TEXTURE, Y35A_A306_BRIDGE_ERR_INVALID_ARG);
    }
    td = (const y35a_a306_bridge_texture_desc_t *)desc;
    if (td->width == 0u || td->height == 0u) {
        return fail_slot(Y35A_GLD_SLOT_CREATE_TEXTURE, Y35A_A306_BRIDGE_ERR_INVALID_ARG);
    }
    ms = y35a_shim_map_iosurface_format(td->fourcc, td->target, td->internal_format,
                                        td->format, td->type, &map);
    if (ms != Y35A_SHIM_OK) {
        return fail_slot(Y35A_GLD_SLOT_CREATE_TEXTURE, (int32_t)ms);
    }
    r = create_object(ctx, desc, out, Y35A_GLD_SLOT_CREATE_TEXTURE,
                      Y35A_A306_BRIDGE_OBJ_TEXTURE);
    if (r != 0) {
        return r;
    }
    {
        uint32_t gen = 0u;
        unpack_handle(*out, &slot, &gen);
    }
    g_bridge.objects[slot].fourcc = map.fourcc;
    g_bridge.objects[slot].target = map.target;
    g_bridge.objects[slot].internal_format = map.internal_format;
    g_bridge.objects[slot].format = map.format;
    g_bridge.objects[slot].type = map.type;
    g_bridge.objects[slot].width = td->width;
    g_bridge.objects[slot].height = td->height;
    g_bridge.stats.textures_created++;
    return ok_slot(Y35A_GLD_SLOT_CREATE_TEXTURE);
}

int32_t gldCreateFramebuffer(void *ctx, void *desc, void **out) {
    const y35a_a306_bridge_framebuffer_desc_t *fd;
    uint32_t ctx_slot = 0u;
    int32_t r;
    uint32_t slot = 0u;
    if (out != NULL) {
        *out = NULL;
    }
    r = gate(Y35A_GLD_SLOT_CREATE_FRAMEBUFFER);
    if (r != 0) {
        return r;
    }
    if (desc == NULL) {
        return fail_slot(Y35A_GLD_SLOT_CREATE_FRAMEBUFFER, Y35A_A306_BRIDGE_ERR_INVALID_ARG);
    }
    if (ctx == NULL) {
        return fail_slot(Y35A_GLD_SLOT_CREATE_FRAMEBUFFER, Y35A_A306_BRIDGE_ERR_INVALID_ARG);
    }
    if (context_lookup_internal(ctx, &ctx_slot) != 0) {
        return (int32_t)g_bridge.stats.last_error;
    }
    fd = (const y35a_a306_bridge_framebuffer_desc_t *)desc;
    if (fd->color_tex != Y35A_A306_BRIDGE_TEX_NONE) {
        if (fd->color_tex >= Y35A_A306_BRIDGE_MAX_OBJECTS ||
            !g_bridge.objects[fd->color_tex].in_use ||
            g_bridge.objects[fd->color_tex].kind != Y35A_A306_BRIDGE_OBJ_TEXTURE ||
            g_bridge.objects[fd->color_tex].context_slot != ctx_slot) {
            return fail_slot(Y35A_GLD_SLOT_CREATE_FRAMEBUFFER, Y35A_A306_BRIDGE_ERR_INVALID_ARG);
        }
    }
    if (fd->depth_tex != Y35A_A306_BRIDGE_TEX_NONE) {
        if (fd->depth_tex >= Y35A_A306_BRIDGE_MAX_OBJECTS ||
            !g_bridge.objects[fd->depth_tex].in_use ||
            g_bridge.objects[fd->depth_tex].kind != Y35A_A306_BRIDGE_OBJ_TEXTURE ||
            g_bridge.objects[fd->depth_tex].context_slot != ctx_slot) {
            return fail_slot(Y35A_GLD_SLOT_CREATE_FRAMEBUFFER, Y35A_A306_BRIDGE_ERR_INVALID_ARG);
        }
    }
    r = create_object(ctx, desc, out, Y35A_GLD_SLOT_CREATE_FRAMEBUFFER,
                      Y35A_A306_BRIDGE_OBJ_FRAMEBUFFER);
    if (r != 0) {
        return r;
    }
    {
        uint32_t gen = 0u;
        unpack_handle(*out, &slot, &gen);
    }
    g_bridge.objects[slot].color_tex = fd->color_tex;
    g_bridge.objects[slot].depth_tex = fd->depth_tex;
    g_bridge.stats.framebuffers_created++;
    return ok_slot(Y35A_GLD_SLOT_CREATE_FRAMEBUFFER);
}

static int32_t destroy_object(void *ctx, void *obj, uint32_t slot_id,
                              y35a_a306_bridge_obj_kind_t kind) {
    int32_t r = gate(slot_id);
    uint32_t ctx_slot = 0u, obj_slot = 0u;
    if (r != 0) {
        return r;
    }
    if (ctx == NULL || obj == NULL) {
        return fail_slot(slot_id, Y35A_A306_BRIDGE_ERR_INVALID_ARG);
    }
    if (context_lookup_internal(ctx, &ctx_slot) != 0) {
        return (int32_t)g_bridge.stats.last_error;
    }
    {
        int32_t lr = object_lookup_internal(obj, &obj_slot);
        if (lr != 0) {
            /* A destroyed or foreign handle is an argument error at the GLD
             * boundary, not a stale-handle report. */
            if (lr == Y35A_A306_BRIDGE_ERR_STALE_HANDLE) {
                return fail_slot(slot_id, Y35A_A306_BRIDGE_ERR_INVALID_ARG);
            }
            return lr;
        }
    }
    if (g_bridge.objects[obj_slot].kind != kind ||
        g_bridge.objects[obj_slot].context_slot != ctx_slot ||
        g_bridge.objects[obj_slot].context_generation != g_bridge.contexts[ctx_slot].generation) {
        return fail_slot(slot_id, Y35A_A306_BRIDGE_ERR_INVALID_ARG);
    }
    g_bridge.objects[obj_slot].in_use = 0u;
    return ok_slot(slot_id);
}

int32_t gldDestroyBuffer(void *ctx, void *buf) {
    return destroy_object(ctx, buf, Y35A_GLD_SLOT_DESTROY_BUFFER, Y35A_A306_BRIDGE_OBJ_BUFFER);
}

int32_t gldDestroyTexture(void *ctx, void *tex) {
    return destroy_object(ctx, tex, Y35A_GLD_SLOT_DESTROY_TEXTURE, Y35A_A306_BRIDGE_OBJ_TEXTURE);
}

int32_t gldDestroyFramebuffer(void *ctx, void *fb) {
    return destroy_object(ctx, fb, Y35A_GLD_SLOT_DESTROY_FRAMEBUFFER, Y35A_A306_BRIDGE_OBJ_FRAMEBUFFER);
}

int32_t gldCreateFence(void *ctx, void **out) {
    int32_t r = gate(Y35A_GLD_SLOT_CREATE_FENCE);
    uint32_t ctx_slot = 0u;
    int slot;
    if (out != NULL) {
        *out = NULL;
    }
    if (r != 0) {
        return r;
    }
    if (ctx == NULL || out == NULL) {
        return fail_slot(Y35A_GLD_SLOT_CREATE_FENCE, Y35A_A306_BRIDGE_ERR_INVALID_ARG);
    }
    if (context_lookup_internal(ctx, &ctx_slot) != 0) {
        return (int32_t)g_bridge.stats.last_error;
    }
    slot = find_free_fence_slot();
    if (slot < 0) {
        return fail_slot(Y35A_GLD_SLOT_CREATE_FENCE, Y35A_A306_BRIDGE_ERR_TABLE_FULL);
    }
    memset(&g_bridge.fences[slot], 0, sizeof(g_bridge.fences[slot]));
    g_bridge.fences[slot].in_use = 1u;
    g_bridge.fences[slot].generation = next_generation();
    g_bridge.fences[slot].context_slot = ctx_slot;
    g_bridge.fences[slot].context_generation = g_bridge.contexts[ctx_slot].generation;
    g_bridge.fences[slot].token = 0u;
    /* A fence created by a context tracks that context's next submission
     * until it is explicitly set elsewhere or destroyed. */
    if (g_bridge.contexts[ctx_slot].fence_slot == 0xffffffffu) {
        g_bridge.contexts[ctx_slot].fence_slot = (uint32_t)slot;
    }
    *out = make_handle((uint32_t)slot, g_bridge.fences[slot].generation);
    g_bridge.stats.fences_created++;
    return ok_slot(Y35A_GLD_SLOT_CREATE_FENCE);
}

int32_t gldSetFenceOnContext(void *ctx, void *fence) {
    int32_t r = gate(Y35A_GLD_SLOT_SET_FENCE_ON_CONTEXT);
    uint32_t ctx_slot = 0u, fence_slot = 0u;
    if (r != 0) {
        return r;
    }
    if (ctx == NULL || fence == NULL) {
        return fail_slot(Y35A_GLD_SLOT_SET_FENCE_ON_CONTEXT, Y35A_A306_BRIDGE_ERR_INVALID_ARG);
    }
    if (context_lookup_internal(ctx, &ctx_slot) != 0) {
        return (int32_t)g_bridge.stats.last_error;
    }
    if (fence_lookup_internal(fence, &fence_slot) != 0) {
        return (int32_t)g_bridge.stats.last_error;
    }
    if (g_bridge.fences[fence_slot].context_slot != ctx_slot) {
        return fail_slot(Y35A_GLD_SLOT_SET_FENCE_ON_CONTEXT, Y35A_A306_BRIDGE_ERR_INVALID_ARG);
    }
    g_bridge.contexts[ctx_slot].fence_slot = fence_slot;
    g_bridge.contexts[ctx_slot].fence_generation = g_bridge.fences[fence_slot].generation;
    g_bridge.fences[fence_slot].set_explicit = 1u;
    if (g_bridge.ring.pending) {
        g_bridge.fences[fence_slot].token = g_bridge.ring.pending_token;
    }
    g_bridge.contexts[ctx_slot].attached_token = g_bridge.fences[fence_slot].token;
    return ok_slot(Y35A_GLD_SLOT_SET_FENCE_ON_CONTEXT);
}

int32_t gldWaitForFenceOnContext(void *ctx, void *fence) {
    int32_t r = gate(Y35A_GLD_SLOT_WAIT_FOR_FENCE_ON_CONTEXT);
    uint32_t ctx_slot = 0u, fence_slot = 0u;
    if (r != 0) {
        return r;
    }
    if (ctx == NULL || fence == NULL) {
        return fail_slot(Y35A_GLD_SLOT_WAIT_FOR_FENCE_ON_CONTEXT, Y35A_A306_BRIDGE_ERR_INVALID_ARG);
    }
    if (context_lookup_internal(ctx, &ctx_slot) != 0) {
        return (int32_t)g_bridge.stats.last_error;
    }
    if (fence_lookup_internal(fence, &fence_slot) != 0) {
        return (int32_t)g_bridge.stats.last_error;
    }
    (void)fence_slot;
    return fail_slot(Y35A_GLD_SLOT_WAIT_FOR_FENCE_ON_CONTEXT,
                     (int32_t)Y35A_SHIM_ERR_DEVICE_UNBOUND);
}

int32_t gldGetFenceStatus(void *fence, void *out) {
    int32_t r = gate(Y35A_GLD_SLOT_GET_FENCE_STATUS);
    uint32_t fence_slot = 0u;
    uint32_t status = 0u;
    if (out != NULL) {
        *(uint32_t *)out = 0u;
    }
    if (r != 0) {
        return r;
    }
    if (fence == NULL || out == NULL) {
        return fail_slot(Y35A_GLD_SLOT_GET_FENCE_STATUS, Y35A_A306_BRIDGE_ERR_INVALID_ARG);
    }
    if (fence_lookup_internal(fence, &fence_slot) != 0) {
        return (int32_t)g_bridge.stats.last_error;
    }
    status = (g_bridge.fences[fence_slot].token != 0u &&
              g_bridge.ring.retired_token != 0u &&
              y35a_a306_rf_fence_compare(g_bridge.ring.retired_token,
                                         g_bridge.fences[fence_slot].token) != 0xffffffffu)
                 ? 1u
                 : 0u;
    *(uint32_t *)out = status;
    return ok_slot(Y35A_GLD_SLOT_GET_FENCE_STATUS);
}

int32_t gldDestroyFence(void *fence) {
    int32_t r = gate(Y35A_GLD_SLOT_DESTROY_FENCE);
    uint32_t fence_slot = 0u;
    size_t i;
    if (r != 0) {
        return r;
    }
    if (fence == NULL) {
        return fail_slot(Y35A_GLD_SLOT_DESTROY_FENCE, Y35A_A306_BRIDGE_ERR_INVALID_ARG);
    }
    if (fence_lookup_internal(fence, &fence_slot) != 0) {
        int32_t lr = (int32_t)g_bridge.stats.last_error;
        if (lr == Y35A_A306_BRIDGE_ERR_STALE_HANDLE) {
            return fail_slot(Y35A_GLD_SLOT_DESTROY_FENCE, Y35A_A306_BRIDGE_ERR_INVALID_ARG);
        }
        return lr;
    }
    /* Refuse to destroy a fence whose token is the ring's pending sequence
     * and that is only implicitly bound (created by the context). A fence the
     * caller explicitly attached with gldSetFenceOnContext records the token
     * on the object and may be destroyed while the ring still holds the
     * sequence; the ring keeps the pending fence and reclaims it later. */
    if (g_bridge.ring.pending && !g_bridge.fences[fence_slot].set_explicit &&
        g_bridge.fences[fence_slot].token == g_bridge.ring.pending_token) {
        return fail_slot(Y35A_GLD_SLOT_DESTROY_FENCE, Y35A_A306_BRIDGE_ERR_INVALID_ARG);
    }
    for (i = 0u; i < Y35A_A306_BRIDGE_MAX_CONTEXTS; ++i) {
        if (g_bridge.contexts[i].in_use &&
            g_bridge.contexts[i].fence_slot == fence_slot) {
            g_bridge.contexts[i].fence_slot = 0xffffffffu;
            g_bridge.contexts[i].attached_token = 0u;
        }
    }
    g_bridge.fences[fence_slot].in_use = 0u;
    return ok_slot(Y35A_GLD_SLOT_DESTROY_FENCE);
}

int32_t gldFlushContext(void *ctx) {
    int32_t r = gate(Y35A_GLD_SLOT_FLUSH_CONTEXT);
    uint32_t ctx_slot = 0u;
    uint32_t start, words;
    int32_t ar;
    if (r != 0) {
        return r;
    }
    if (ctx == NULL) {
        return fail_slot(Y35A_GLD_SLOT_FLUSH_CONTEXT, Y35A_A306_BRIDGE_ERR_INVALID_ARG);
    }
    if (context_lookup_internal(ctx, &ctx_slot) != 0) {
        return (int32_t)g_bridge.stats.last_error;
    }
    start = (uint32_t)g_bridge.ring.rptr;
    ar = arm_fence_for_context(ctx_slot);
    if (ar != 0) {
        return fail_slot(Y35A_GLD_SLOT_FLUSH_CONTEXT, ar);
    }
    words = (uint32_t)ring_used_words();
    if (bridge_submit_hook(g_bridge.ring.pending_token, start, words) != 0) {
        return fail_slot(Y35A_GLD_SLOT_FLUSH_CONTEXT,
                         (int32_t)g_bridge.stats.last_backend_result);
    }
    submission_push(ctx_slot, g_bridge.ring.pending_token, start, words);
    g_bridge.stats.flush_calls++;
    g_bridge.stats.submissions_encoded++;
    return ok_slot(Y35A_GLD_SLOT_FLUSH_CONTEXT);
}

int32_t gldFinishContext(void *ctx) {
    int32_t r = gate(Y35A_GLD_SLOT_FINISH_CONTEXT);
    uint32_t ctx_slot = 0u;
    uint32_t start, words;
    int32_t ar;
    if (r != 0) {
        return r;
    }
    if (ctx == NULL) {
        return fail_slot(Y35A_GLD_SLOT_FINISH_CONTEXT, Y35A_A306_BRIDGE_ERR_INVALID_ARG);
    }
    if (context_lookup_internal(ctx, &ctx_slot) != 0) {
        return (int32_t)g_bridge.stats.last_error;
    }
    start = (uint32_t)g_bridge.ring.rptr;
    /* A finish whose fence has already been observed is a no-op encode. */
    if (g_bridge.contexts[ctx_slot].fence_slot != 0xffffffffu &&
        g_bridge.fences[g_bridge.contexts[ctx_slot].fence_slot].in_use) {
        uint32_t ftok = g_bridge.fences[g_bridge.contexts[ctx_slot].fence_slot].token;
        if (ftok != 0u && !g_bridge.ring.pending &&
            g_bridge.ring.retired_token != 0u &&
            y35a_a306_rf_fence_compare(g_bridge.ring.retired_token, ftok) != 0xffffffffu) {
            return ok_slot(Y35A_GLD_SLOT_FINISH_CONTEXT);
        }
    }
    /* Finish ends the frame: a dry-run observation retires the pending fence
     * (the core's single-slot protocol refuses to arm while one is pending),
     * then the next token is armed for the following frame. The retire here is
     * an internal re-observation, not a caller-visible fence reclaim, so it
     * does not bump fence_reclaims; only replay-observed fences count. */
    if (g_bridge.ring.pending) {
        y35a_a306_rf_status os = y35a_a306_rf_fence_observe(&g_bridge.ring,
                                                            g_bridge.ring.pending_token);
        if (os != Y35A_A306_RF_OK) {
            return fail_slot(Y35A_GLD_SLOT_FINISH_CONTEXT, rf_to_bridge(os));
        }
    }
    ar = arm_fence_for_context(ctx_slot);
    if (ar != 0) {
        return fail_slot(Y35A_GLD_SLOT_FINISH_CONTEXT, ar);
    }
    words = (uint32_t)ring_used_words();
    if (bridge_submit_hook(g_bridge.ring.pending_token, start, words) != 0) {
        return fail_slot(Y35A_GLD_SLOT_FINISH_CONTEXT,
                         (int32_t)g_bridge.stats.last_backend_result);
    }
    submission_push(ctx_slot, g_bridge.ring.pending_token, start, words);
    g_bridge.stats.finish_calls++;
    g_bridge.stats.submissions_encoded++;
    return ok_slot(Y35A_GLD_SLOT_FINISH_CONTEXT);
}

int32_t gldWaitForContext(void *ctx) {
    int32_t r = gate(Y35A_GLD_SLOT_WAIT_FOR_CONTEXT);
    uint32_t ctx_slot = 0u;
    if (r != 0) {
        return r;
    }
    if (ctx == NULL) {
        return fail_slot(Y35A_GLD_SLOT_WAIT_FOR_CONTEXT, Y35A_A306_BRIDGE_ERR_INVALID_ARG);
    }
    if (context_lookup_internal(ctx, &ctx_slot) != 0) {
        return (int32_t)g_bridge.stats.last_error;
    }
    (void)ctx_slot;
    if (!g_bridge.ring.pending) {
        return ok_slot(Y35A_GLD_SLOT_WAIT_FOR_CONTEXT);
    }
    return fail_slot(Y35A_GLD_SLOT_WAIT_FOR_CONTEXT, (int32_t)Y35A_SHIM_ERR_DEVICE_UNBOUND);
}

int32_t gldPresentFramebufferData(void *ctx, void *drawable) {
    int32_t r = gate(Y35A_GLD_SLOT_PRESENT_FRAMEBUFFER_DATA);
    uint32_t ctx_slot = 0u;
    (void)drawable;
    if (r != 0) {
        return r;
    }
    if (ctx == NULL) {
        return fail_slot(Y35A_GLD_SLOT_PRESENT_FRAMEBUFFER_DATA, Y35A_A306_BRIDGE_ERR_INVALID_ARG);
    }
    if (context_lookup_internal(ctx, &ctx_slot) != 0) {
        return (int32_t)g_bridge.stats.last_error;
    }
    (void)ctx_slot;
    return fail_slot(Y35A_GLD_SLOT_PRESENT_FRAMEBUFFER_DATA,
                     (int32_t)Y35A_SHIM_ERR_DEVICE_UNBOUND);
}

int32_t gldClearFramebufferData(void *ctx, uint32_t mask) {
    int32_t r = gate(Y35A_GLD_SLOT_CLEAR_FRAMEBUFFER_DATA);
    uint32_t ctx_slot = 0u;
    (void)mask;
    if (r != 0) {
        return r;
    }
    if (ctx == NULL) {
        return fail_slot(Y35A_GLD_SLOT_CLEAR_FRAMEBUFFER_DATA, Y35A_A306_BRIDGE_ERR_INVALID_ARG);
    }
    if (context_lookup_internal(ctx, &ctx_slot) != 0) {
        return (int32_t)g_bridge.stats.last_error;
    }
    (void)ctx_slot;
    return fail_slot(Y35A_GLD_SLOT_CLEAR_FRAMEBUFFER_DATA,
                     (int32_t)Y35A_SHIM_ERR_DEVICE_UNBOUND);
}

/* --------------------------------------------------------------------------
 * Pure-offline inspection helpers.
 * -------------------------------------------------------------------------- */
y35a_a306_bridge_result_t y35a_bridge_get_stats(y35a_a306_bridge_stats_t *out_stats) {
    if (out_stats == NULL) {
        return Y35A_A306_BRIDGE_ERR_INVALID_ARG;
    }
    *out_stats = g_bridge.stats;
    return Y35A_A306_BRIDGE_OK;
}

y35a_a306_bridge_result_t y35a_bridge_ring_snapshot(y35a_a306_rf_snapshot *out_snapshot) {
    if (out_snapshot == NULL) {
        return Y35A_A306_BRIDGE_ERR_INVALID_ARG;
    }
    if (y35a_a306_rf_snapshot_read(&g_bridge.ring, out_snapshot) != Y35A_A306_RF_OK) {
        return Y35A_A306_BRIDGE_ERR_RING;
    }
    return Y35A_A306_BRIDGE_OK;
}

y35a_a306_bridge_result_t y35a_bridge_ring_read(uint32_t *out_words,
                                                size_t out_words_count,
                                                size_t *out_written) {
    size_t used, i, mask;
    if (out_written != NULL) {
        *out_written = 0u;
    }
    if (out_words == NULL || out_written == NULL) {
        return Y35A_A306_BRIDGE_ERR_INVALID_ARG;
    }
    used = ring_used_words();
    if (used > out_words_count) {
        return Y35A_A306_BRIDGE_ERR_OUT_OF_RANGE;
    }
    mask = g_bridge.ring.capacity - 1u;
    for (i = 0u; i < used; ++i) {
        out_words[i] = g_bridge.ring.words[(g_bridge.ring.rptr + i) & mask];
    }
    *out_written = used;
    return Y35A_A306_BRIDGE_OK;
}

y35a_a306_bridge_result_t y35a_bridge_get_submission(
    uint32_t index, y35a_a306_bridge_submission_t *out) {
    if (out == NULL) {
        return Y35A_A306_BRIDGE_ERR_INVALID_ARG;
    }
    if (index >= g_bridge.submission_count) {
        return Y35A_A306_BRIDGE_ERR_OUT_OF_RANGE;
    }
    *out = g_bridge.submissions[index % Y35A_A306_BRIDGE_MAX_SUBMISSIONS];
    return Y35A_A306_BRIDGE_OK;
}

y35a_a306_bridge_result_t y35a_bridge_fence_word_get(uint32_t *out_word) {
    if (out_word == NULL) {
        return Y35A_A306_BRIDGE_ERR_INVALID_ARG;
    }
    *out_word = g_bridge.fence_word;
    return Y35A_A306_BRIDGE_OK;
}

y35a_a306_bridge_result_t y35a_bridge_ib_words_set(const uint32_t *words, size_t count) {
    if (words == NULL || count == 0u || count > Y35A_A306_BRIDGE_IB_WORDS) {
        return Y35A_A306_BRIDGE_ERR_INVALID_ARG;
    }
    memcpy(g_bridge.ib_words, words, count * sizeof(uint32_t));
    g_bridge.ib_count = (uint32_t)count;
    return Y35A_A306_BRIDGE_OK;
}

y35a_a306_bridge_result_t y35a_bridge_ib_emit(uint32_t *out_token) {
    y35a_a306_rf_status s;
    if (out_token != NULL) {
        *out_token = 0u;
    }
    if (!g_bridge.initialized) {
        return Y35A_A306_BRIDGE_ERR_NOT_INITIALIZED;
    }
    if (!g_bridge.ops_bound) {
        return Y35A_A306_BRIDGE_ERR_DEVICE_UNBOUND;
    }
    if (g_bridge.ib_count == 0u) {
        return Y35A_A306_BRIDGE_ERR_INVALID_ARG;
    }
    if (!ib1_window_ok((uint64_t)Y35A_A306_BRIDGE_IB_WORD_PA, g_bridge.ib_count)) {
        return Y35A_A306_BRIDGE_ERR_OUT_OF_RANGE;
    }
    s = y35a_a306_rf_emit_ib1_pfd(&g_bridge.ring, (uint64_t)Y35A_A306_BRIDGE_IB_WORD_PA,
                                  g_bridge.ib_count);
    if (s != Y35A_A306_RF_OK) {
        return (y35a_a306_bridge_result_t)rf_to_bridge(s);
    }
    g_bridge.stats.submissions_encoded++;
    if (out_token != NULL) {
        *out_token = g_bridge.ring.next_token;
    }
    return Y35A_A306_BRIDGE_OK;
}

y35a_a306_bridge_result_t y35a_bridge_dryrun_state_packets(void *ctx, uint32_t nop_marker,
                                                           uint32_t *out_words) {
    uint32_t ctx_slot = 0u;
    size_t before, after;
    y35a_a306_rf_status s;
    if (out_words != NULL) {
        *out_words = 0u;
    }
    if (!g_bridge.initialized) {
        return Y35A_A306_BRIDGE_ERR_NOT_INITIALIZED;
    }
    if (!g_bridge.ops_bound) {
        return Y35A_A306_BRIDGE_ERR_DEVICE_UNBOUND;
    }
    if (ctx == NULL || out_words == NULL) {
        return Y35A_A306_BRIDGE_ERR_INVALID_ARG;
    }
    if (context_lookup_internal(ctx, &ctx_slot) != 0) {
        return (y35a_a306_bridge_result_t)g_bridge.stats.last_error;
    }
    before = ring_used_words();
    s = y35a_a306_rf_emit_nop(&g_bridge.ring, nop_marker);
    if (s == Y35A_A306_RF_OK) {
        s = y35a_a306_rf_emit_wait_for_idle(&g_bridge.ring);
    }
    if (s == Y35A_A306_RF_OK) {
        s = y35a_a306_rf_emit_event_write(&g_bridge.ring, Y35A_A306_PM4_EVENT_HLSQ_FLUSH);
    }
    if (s == Y35A_A306_RF_OK) {
        s = y35a_a306_rf_emit_mem_write(&g_bridge.ring, (uint64_t)Y35A_A306_BRIDGE_IB_WORD_PA,
                                        0x5a5aa306u);
    }
    if (s != Y35A_A306_RF_OK) {
        return (y35a_a306_bridge_result_t)rf_to_bridge(s);
    }
    after = ring_used_words();
    *out_words = (uint32_t)(after - before);
    return Y35A_A306_BRIDGE_OK;
}

y35a_a306_bridge_result_t y35a_bridge_dryrun_replay(uint32_t *out_packets,
                                                    uint32_t *out_fence_token,
                                                    uint32_t *out_fence_word) {
    y35a_a306_rf_snapshot snap;
    y35a_a306_pm4_packet pkt;
    y35a_a306_pm4_status ps;
    size_t mask, at, end;
    uint32_t packets = 0u;
    uint32_t token = 0u;
    y35a_a306_rf_status s;

    if (out_packets != NULL) {
        *out_packets = 0u;
    }
    if (out_fence_token != NULL) {
        *out_fence_token = 0u;
    }
    if (out_fence_word != NULL) {
        *out_fence_word = 0u;
    }
    if (!g_bridge.initialized) {
        return Y35A_A306_BRIDGE_ERR_NOT_INITIALIZED;
    }
    if (!g_bridge.ops_bound) {
        return Y35A_A306_BRIDGE_ERR_DEVICE_UNBOUND;
    }
    if (y35a_a306_rf_snapshot_read(&g_bridge.ring, &snap) != Y35A_A306_RF_OK) {
        return Y35A_A306_BRIDGE_ERR_RING;
    }
    if (!snap.pending) {
        return Y35A_A306_BRIDGE_OK;
    }
    token = snap.pending_token;
    mask = snap.capacity - 1u;
    at = snap.rptr;
    end = snap.wptr;
    while (at != end) {
        size_t avail = (end - at + snap.capacity) & mask;
        uint32_t hdr;
        if (avail == 0u) {
            return Y35A_A306_BRIDGE_ERR_OUT_OF_RANGE;
        }
        hdr = g_bridge.ring.words[at];
        if ((hdr & Y35A_A306_PM4_TYPE_MASK) == Y35A_A306_PM4_TYPE3) {
            uint32_t op = (hdr >> 8) & Y35A_A306_PM4_OPCODE_MASK;
            if (op == Y35A_A306_RF_OP_CP_INDIRECT_BUFFER_PFD ||
                op == Y35A_A306_RF_OP_CP_INDIRECT_BUFFER_PFE) {
                uint64_t pa, words;
                if (avail < 3u) {
                    return Y35A_A306_BRIDGE_ERR_OUT_OF_RANGE;
                }
                pa = g_bridge.ring.words[(at + 1u) & mask];
                words = g_bridge.ring.words[(at + 2u) & mask];
                if (!ib1_window_ok(pa, words)) {
                    return Y35A_A306_BRIDGE_ERR_OUT_OF_RANGE;
                }
                at = (at + 3u) & mask;
                packets++;
                continue;
            }
        }
        ps = y35a_a306_pm4_validate_packet(&g_bridge.ring.words[at], avail, &pkt);
        if (ps != Y35A_A306_PM4_OK) {
            return Y35A_A306_BRIDGE_ERR_RING;
        }
        if (pkt.type == Y35A_A306_PM4_TYPE3 &&
            pkt.opcode == Y35A_A306_PM4_OP_CP_MEM_WRITE) {
            uint64_t pa = g_bridge.ring.words[(at + 1u) & mask];
            uint32_t value = g_bridge.ring.words[(at + 2u) & mask];
            if (pa == (uint64_t)Y35A_A306_BRIDGE_FENCE_WORD_PA) {
                g_bridge.fence_word = value;
            }
        }
        at = (at + (size_t)pkt.count + 1u) & mask;
        packets++;
    }
    s = y35a_a306_rf_fence_observe(&g_bridge.ring, g_bridge.fence_word);
    if (s != Y35A_A306_RF_OK) {
        return (y35a_a306_bridge_result_t)rf_to_bridge(s);
    }
    g_bridge.stats.fence_reclaims++;
    {
        /* Consumer progress: advance rptr to the published wptr. The core
         * normalizes rptr == wptr to 0/0 (drained), the steady state for a
         * frame whose fence has been observed. */
        size_t consumed = y35a_a306_rf_sync_rptr(&g_bridge.ring, g_bridge.ring.wptr);
        (void)consumed;
    }
    if (out_packets != NULL) {
        *out_packets = packets;
    }
    if (out_fence_token != NULL) {
        *out_fence_token = token;
    }
    if (out_fence_word != NULL) {
        *out_fence_word = g_bridge.fence_word;
    }
    return Y35A_A306_BRIDGE_OK;
}

/* --------------------------------------------------------------------------
 * Object tables.
 * -------------------------------------------------------------------------- */
size_t y35a_bridge_live_object_count(y35a_a306_bridge_obj_kind_t kind) {
    size_t i, n = 0u;
    for (i = 0u; i < Y35A_A306_BRIDGE_MAX_OBJECTS; ++i) {
        if (g_bridge.objects[i].in_use && g_bridge.objects[i].kind == kind) {
            n++;
        }
    }
    return n;
}

y35a_a306_bridge_result_t y35a_bridge_object_lookup(y35a_a306_bridge_obj_kind_t kind,
                                                    y35a_a306_bridge_handle_t handle,
                                                    uint32_t *out_slot) {
    int32_t r;
    uint32_t slot = 0u;
    void *h;
    if (out_slot == NULL) {
        return Y35A_A306_BRIDGE_ERR_INVALID_ARG;
    }
    h = make_handle(handle.slot, handle.generation);
    r = object_lookup_internal(h, &slot);
    if (r != 0) {
        return (y35a_a306_bridge_result_t)r;
    }
    if (g_bridge.objects[slot].kind != kind) {
        return Y35A_A306_BRIDGE_ERR_STALE_HANDLE;
    }
    *out_slot = slot;
    return Y35A_A306_BRIDGE_OK;
}

y35a_a306_bridge_result_t y35a_bridge_context_lookup(y35a_a306_bridge_handle_t handle,
                                                     uint32_t *out_slot) {
    int32_t r;
    uint32_t slot = 0u;
    void *h;
    if (out_slot == NULL) {
        return Y35A_A306_BRIDGE_ERR_INVALID_ARG;
    }
    h = make_handle(handle.slot, handle.generation);
    r = context_lookup_internal(h, &slot);
    if (r != 0) {
        return (y35a_a306_bridge_result_t)r;
    }
    *out_slot = slot;
    return Y35A_A306_BRIDGE_OK;
}

y35a_a306_bridge_result_t y35a_bridge_fence_lookup(y35a_a306_bridge_handle_t handle,
                                                   uint32_t *out_slot) {
    int32_t r;
    uint32_t slot = 0u;
    void *h;
    if (out_slot == NULL) {
        return Y35A_A306_BRIDGE_ERR_INVALID_ARG;
    }
    h = make_handle(handle.slot, handle.generation);
    r = fence_lookup_internal(h, &slot);
    if (r != 0) {
        return (y35a_a306_bridge_result_t)r;
    }
    *out_slot = slot;
    return Y35A_A306_BRIDGE_OK;
}

/* --------------------------------------------------------------------------
 * Offline UserClient contract path (P2).
 *
 * The bridge answers the v140 contract selectors 100..104 from its private
 * RAM copy of the core: zero IOKit, zero MMIO reads or writes, zero
 * allocation. The dry-run gate is closed after init/reset, so every contract
 * selector is refused with DRYRUN_DISABLED (packed contract word in out[0]
 * when the caller supplied an output word) and every other selector with
 * NOT_PERMITTED, exactly like the kernel adapter without its boot arg. The
 * core is not consulted while the gate is closed, so its counters stay 0.
 * No accelerator match and no GLES bundle-name property is ever exposed.
 * -------------------------------------------------------------------------- */
y35a_a306_bridge_result_t y35a_bridge_uc_dryrun_set(int open) {
    if (!g_bridge.initialized || !g_bridge.uc_ready) {
        return Y35A_A306_BRIDGE_ERR_NOT_INITIALIZED;
    }
    g_bridge.uc_dryrun = open ? 1 : 0;
    y35a_a306_uc_core_set_gate(&g_bridge.uc_state, Y35A_A306_UC_GATE_DRYRUN,
                               g_bridge.uc_dryrun);
    return Y35A_A306_BRIDGE_OK;
}

int y35a_bridge_uc_dryrun_open(void) {
    return g_bridge.uc_dryrun ? 1 : 0;
}

y35a_a306_bridge_result_t y35a_bridge_uc_ro_report(int ro_pass, uint32_t chip_id,
                                                   uint32_t source) {
    uint32_t src = source;
    if (!g_bridge.initialized || !g_bridge.uc_ready) {
        return Y35A_A306_BRIDGE_ERR_NOT_INITIALIZED;
    }
    if (src != Y35A_A306_UC_CHIP_SOURCE_NONE &&
        src != Y35A_A306_UC_CHIP_SOURCE_DT &&
        src != Y35A_A306_UC_CHIP_SOURCE_REGISTER) {
        return Y35A_A306_BRIDGE_ERR_INVALID_ARG;
    }
    if (!ro_pass) {
        /* No RO result: the RO_PASS gate, both source gates and the reading
         * are cleared, so QUERY_CHIP answers UNVERIFIED with chip id 0. */
        y35a_a306_uc_core_set_gate(&g_bridge.uc_state, Y35A_A306_UC_GATE_RO_PASS, 0);
        y35a_a306_uc_core_set_gate(&g_bridge.uc_state,
                                   Y35A_A306_UC_GATE_CHIP_SRC_DT, 0);
        y35a_a306_uc_core_set_gate(&g_bridge.uc_state,
                                   Y35A_A306_UC_GATE_CHIP_SRC_REG, 0);
        y35a_a306_uc_core_set_chip_id(&g_bridge.uc_state, 0u,
                                      Y35A_A306_UC_CHIP_SOURCE_NONE);
        return Y35A_A306_BRIDGE_OK;
    }
    y35a_a306_uc_core_set_gate(&g_bridge.uc_state, Y35A_A306_UC_GATE_RO_PASS, 1);
    y35a_a306_uc_core_set_gate(&g_bridge.uc_state,
                               Y35A_A306_UC_GATE_CHIP_SRC_DT,
                               src == Y35A_A306_UC_CHIP_SOURCE_DT ? 1 : 0);
    y35a_a306_uc_core_set_gate(&g_bridge.uc_state,
                               Y35A_A306_UC_GATE_CHIP_SRC_REG,
                               src == Y35A_A306_UC_CHIP_SOURCE_REGISTER ? 1 : 0);
    y35a_a306_uc_core_set_chip_id(&g_bridge.uc_state, chip_id, src);
    return Y35A_A306_BRIDGE_OK;
}

y35a_a306_bridge_result_t y35a_bridge_uc_call(
    uint32_t selector, const uint64_t *scalar_in, uint32_t scalar_in_count,
    uint64_t *scalar_out, uint32_t scalar_out_count, void *structure_out,
    uint32_t structure_out_size, y35a_a306_bridge_uc_answer_t *out_answer) {
    y35a_a306_uc_request_t req;
    y35a_a306_uc_answer_t ans;

    if (out_answer == NULL) {
        return Y35A_A306_BRIDGE_ERR_INVALID_ARG;
    }
    out_answer->result = 0u;
    out_answer->io = 0u;
    out_answer->scalars_written = 0u;
    out_answer->structure_bytes = 0u;
    if (!g_bridge.initialized || !g_bridge.uc_ready) {
        return Y35A_A306_BRIDGE_ERR_NOT_INITIALIZED;
    }
    if (!g_bridge.uc_dryrun) {
        if (y35a_a306_uc_core_is_contract_selector(selector)) {
            if (scalar_out != NULL && scalar_out_count >= 1u) {
                scalar_out[0] =
                    ((uint64_t)Y35A_A306_UC_CONTRACT_VERSION << 32) |
                    (uint64_t)Y35A_A306_UC_ERR_DRYRUN_DISABLED;
            }
            out_answer->result = Y35A_A306_UC_ERR_DRYRUN_DISABLED;
            out_answer->io = y35a_a306_uc_result_to_ioreturn(
                Y35A_A306_UC_ERR_DRYRUN_DISABLED);
            return Y35A_A306_BRIDGE_OK;
        }
        out_answer->result = Y35A_A306_UC_ERR_NOT_PERMITTED;
        out_answer->io = y35a_a306_uc_result_to_ioreturn(
            Y35A_A306_UC_ERR_NOT_PERMITTED);
        return Y35A_A306_BRIDGE_OK;
    }
    memset(&req, 0, sizeof(req));
    memset(&ans, 0, sizeof(ans));
    req.selector = selector;
    req.scalar_in = scalar_in;
    req.scalar_in_count = scalar_in_count;
    req.scalar_out = scalar_out;
    req.scalar_out_count = scalar_out_count;
    req.structure_out = structure_out;
    req.structure_out_size = (uint64_t)structure_out_size;
    y35a_a306_uc_core_dispatch(&g_bridge.uc_state, 1, &req, &ans);
    out_answer->result = (uint32_t)ans.code;
    out_answer->io = (uint32_t)ans.io;
    out_answer->scalars_written = ans.scalars_written;
    out_answer->structure_bytes = (uint32_t)ans.structure_out_size;
    return Y35A_A306_BRIDGE_OK;
}
