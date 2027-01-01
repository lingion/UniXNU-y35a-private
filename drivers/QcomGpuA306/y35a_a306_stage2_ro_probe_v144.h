/*
 * A306 Stage-2 minimal read-only slice. Standard C11 / C++17.
 *
 * RBBM_STATUS offset: UNVERIFIED. CHIP_ID offset: UNVERIFIED.
 * There are deliberately no default addresses, offsets, expected chip IDs,
 * provider constructors, mapping operations, or register-write operations.
 * The caller must supply an independently reviewed read-only whitelist.
 * Entries use BYTE offsets relative to the caller's already mapped aperture.
 *
 * Both compile gates must equal 1. All four evidence fields are checked
 * before any callback, and again before/after each callback. These fields
 * are caller attestations; this header cannot establish physical readiness.
 * The caller must preserve the mapping, power and evidence for the call,
 * serialize access, and provide valid, non-overlapping C objects. No data
 * races are supported. Synchronous callback revocation fails closed.
 *
 * read32 returns 0 only after storing a sample; any other result is failure.
 * The injected callback must contain bus faults and perform reads only.
 * UINT32_MAX is reserved as an invalid/unset sample, without assigning it
 * hardware semantics. Success is a raw two-word observation, not identity,
 * idleness, SMMU safety, firmware readiness, or permission to submit work.
 * Result-memory writes are ordinary caller RAM; there is no MMIO store.
 */
#ifndef Y35A_A306_STAGE2_RO_PROBE_V144_H
#define Y35A_A306_STAGE2_RO_PROBE_V144_H

#include <stddef.h>
#include <stdint.h>

#ifndef A306_S2_PLAN_ENABLE
#define A306_S2_PLAN_ENABLE 0
#endif

#ifndef Y35A_A306_STAGE2_RO_PROBE_ENABLE
#define Y35A_A306_STAGE2_RO_PROBE_ENABLE 0
#endif

#ifdef __cplusplus
extern "C" {
#endif

typedef enum y35a_a306_s2_ro_status {
    Y35A_A306_S2_RO_OK = 0,
    Y35A_A306_S2_RO_DISABLED,
    Y35A_A306_S2_RO_BAD_INPUT,
    Y35A_A306_S2_RO_BOARD_UNVERIFIED,
    Y35A_A306_S2_RO_NONSECURE_UNVERIFIED,
    Y35A_A306_S2_RO_MASK_UNVERIFIED,
    Y35A_A306_S2_RO_CLOCK_OFF,
    Y35A_A306_S2_RO_BAD_WHITELIST,
    Y35A_A306_S2_RO_BAD_OFFSET,
    Y35A_A306_S2_RO_READ_FAILED,
    Y35A_A306_S2_RO_INVALID_SAMPLE,
    Y35A_A306_S2_RO_CONFIG_CHANGED
} y35a_a306_s2_ro_status;

enum {
    Y35A_A306_S2_RO_RBBM_STATUS = 1,
    Y35A_A306_S2_RO_CHIP_ID = 2
};

typedef struct y35a_a306_s2_ro_entry {
    uint32_t register_id;
    uint32_t offset_bytes;
} y35a_a306_s2_ro_entry;

typedef struct y35a_a306_s2_ro_view {
    uint32_t board_and_streams_verified;
    uint32_t safe_nonsecure_view;
    uint32_t unverified_mask;
    uint32_t clock_gdsc_on;
    uint32_t aperture_bytes;
    /* Exactly two distinct words: RBBM_STATUS first, CHIP_ID second. */
    const y35a_a306_s2_ro_entry *readonly_whitelist;
    size_t whitelist_count;
} y35a_a306_s2_ro_view;

typedef int (*y35a_a306_s2_ro_read32_fn)(void *cookie, uint32_t offset_bytes,
                                      uint32_t *value_out);

typedef struct y35a_a306_s2_ro_ops {
    void *cookie;
    y35a_a306_s2_ro_read32_fn read32;
} y35a_a306_s2_ro_ops;

typedef struct y35a_a306_s2_ro_result {
    uint32_t valid;
    uint32_t read32_calls;
    uint32_t rbbm_status;
    uint32_t chip_id;
} y35a_a306_s2_ro_result;

static inline y35a_a306_s2_ro_status
y35a_a306_s2_ro_gate(const y35a_a306_s2_ro_view *view)
{
    if (view->board_and_streams_verified != 1u) {
        return Y35A_A306_S2_RO_BOARD_UNVERIFIED;
    }
    if (view->safe_nonsecure_view != 1u) {
        return Y35A_A306_S2_RO_NONSECURE_UNVERIFIED;
    }
    if (view->unverified_mask != 0u) {
        return Y35A_A306_S2_RO_MASK_UNVERIFIED;
    }
    if (view->clock_gdsc_on != 1u) {
        return Y35A_A306_S2_RO_CLOCK_OFF;
    }
    return Y35A_A306_S2_RO_OK;
}

static inline int
y35a_a306_s2_ro_config_unchanged(const y35a_a306_s2_ro_view *live,
                               const y35a_a306_s2_ro_view *saved,
                               const y35a_a306_s2_ro_entry entries[2],
                               const y35a_a306_s2_ro_ops *live_ops,
                               const y35a_a306_s2_ro_ops *saved_ops)
{
    size_t i;
    if (live->aperture_bytes != saved->aperture_bytes ||
        live->readonly_whitelist != saved->readonly_whitelist ||
        live->whitelist_count != saved->whitelist_count ||
        live_ops->read32 != saved_ops->read32 ||
        live_ops->cookie != saved_ops->cookie) {
        return 0;
    }
    for (i = 0u; i < 2u; ++i) {
        if (live->readonly_whitelist[i].register_id != entries[i].register_id ||
            live->readonly_whitelist[i].offset_bytes != entries[i].offset_bytes) {
            return 0;
        }
    }
    return 1;
}

/* Only this entry point can invoke read32. All validation precedes read 1.
 * An error clears validity and samples, retaining only attempted-read count. */
static inline y35a_a306_s2_ro_status
y35a_a306_stage2_ro_probe_v144(const y35a_a306_s2_ro_view *view,
                              const y35a_a306_s2_ro_ops *ops,
                              y35a_a306_s2_ro_result *result)
{
    const y35a_a306_s2_ro_result empty = {0u, 0u, 0u, 0u};
    if (result != NULL) {
        *result = empty;
    }
#if A306_S2_PLAN_ENABLE == 1 && Y35A_A306_STAGE2_RO_PROBE_ENABLE == 1
    y35a_a306_s2_ro_view saved;
    y35a_a306_s2_ro_ops saved_ops;
    y35a_a306_s2_ro_entry entries[2];
    uint32_t samples[2] = {UINT32_MAX, UINT32_MAX};
    y35a_a306_s2_ro_status status;
    size_t i;
    if (view == NULL || ops == NULL || result == NULL || ops->read32 == NULL) {
        return Y35A_A306_S2_RO_BAD_INPUT;
    }
    saved = *view;
    saved_ops = *ops;
    status = y35a_a306_s2_ro_gate(&saved);
    if (status != Y35A_A306_S2_RO_OK) {
        return status;
    }
    if (saved.readonly_whitelist == NULL || saved.whitelist_count != 2u) {
        return Y35A_A306_S2_RO_BAD_WHITELIST;
    }
    entries[0] = saved.readonly_whitelist[0];
    entries[1] = saved.readonly_whitelist[1];
    if (entries[0].register_id != Y35A_A306_S2_RO_RBBM_STATUS ||
        entries[1].register_id != Y35A_A306_S2_RO_CHIP_ID ||
        entries[0].offset_bytes == entries[1].offset_bytes) {
        return Y35A_A306_S2_RO_BAD_WHITELIST;
    }
    for (i = 0u; i < 2u; ++i) {
        /* Subtract only after the size check; never form offset + 4. */
        if (saved.aperture_bytes < 4u || (entries[i].offset_bytes & 3u) != 0u ||
            entries[i].offset_bytes > saved.aperture_bytes - 4u) {
            return Y35A_A306_S2_RO_BAD_OFFSET;
        }
    }
    for (i = 0u; i < 2u; ++i) {
        status = y35a_a306_s2_ro_gate(view);
        if (status != Y35A_A306_S2_RO_OK) {
            return status;
        }
        if (!y35a_a306_s2_ro_config_unchanged(view, &saved, entries,
                                            ops, &saved_ops)) {
            return Y35A_A306_S2_RO_CONFIG_CHANGED;
        }
        ++result->read32_calls;
        if (saved_ops.read32(saved_ops.cookie, entries[i].offset_bytes,
                             &samples[i]) != 0) {
            return Y35A_A306_S2_RO_READ_FAILED;
        }
        status = y35a_a306_s2_ro_gate(view);
        if (status != Y35A_A306_S2_RO_OK) {
            return status;
        }
        if (!y35a_a306_s2_ro_config_unchanged(view, &saved, entries,
                                            ops, &saved_ops)) {
            return Y35A_A306_S2_RO_CONFIG_CHANGED;
        }
        if (samples[i] == UINT32_MAX) {
            return Y35A_A306_S2_RO_INVALID_SAMPLE;
        }
    }
    result->rbbm_status = samples[0];
    result->chip_id = samples[1];
    result->valid = 1u;
    return Y35A_A306_S2_RO_OK;
#else
    (void)view;
    (void)ops;
    return Y35A_A306_S2_RO_DISABLED;
#endif
}

#ifdef __cplusplus
}
#endif

#endif /* Y35A_A306_STAGE2_RO_PROBE_V144_H */
