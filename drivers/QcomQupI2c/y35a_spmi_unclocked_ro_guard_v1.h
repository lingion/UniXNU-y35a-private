/* Prior-evidence SPMI metadata guard, derived from XINGCHI-AP's draft.
 * Self-contained C11/C++17: no dependency on an unapplied Camera patch.
 * acquire consumes trusted RAM and holds a real power/clock lease until
 * release; it must not probe this bus or enable hardware to obtain proof.
 * No PD1502 supplier is implemented: zero-initialized operations deny.
 * There is NO write/CMD callback. Observer CMD stores that initiate PMIC
 * reads are hardware writes and are outside this metadata-only interface.
 * Existing APID owner/offset filters remain mandatory in raw_read32. */
#ifndef Y35A_SPMI_UNCLOCKED_RO_GUARD_V1_H
#define Y35A_SPMI_UNCLOCKED_RO_GUARD_V1_H
#include <stddef.h>
#include <stdint.h>

typedef struct {
    uint32_t base, length;
    uint64_t epoch, current_epoch;
    uint8_t lease_held, resource_verified, power_verified, power_on;
    uint8_t cbcr_verified, clocks_on, rcg_verified, rcg_ready;
    uint8_t read_semantics_verified;
} y35a_spmi_ro_power_clock_proof_t;

typedef struct {
    void *cookie;
    /* Failure leaves no lease held; success always requires release. */
    int (*acquire)(void *, uint32_t, y35a_spmi_ro_power_clock_proof_t *);
    void (*release)(void *);
} y35a_spmi_ro_guard_ops_t;

enum {
    Y35A_SPMI_RO_GUARD_OK = 0,
    Y35A_SPMI_RO_GUARD_NO_PROVIDER = -2410,
    Y35A_SPMI_RO_GUARD_RESOURCE = -2411,
    Y35A_SPMI_RO_GUARD_POWER = -2412,
    Y35A_SPMI_RO_GUARD_CLOCK = -2413,
    Y35A_SPMI_RO_GUARD_RCG = -2414,
    Y35A_SPMI_RO_GUARD_STALE = -2415,
    Y35A_SPMI_RO_GUARD_ACQUIRE = -2416,
    Y35A_SPMI_RO_GUARD_READ_CONTRACT = -2417,
    Y35A_SPMI_RO_GUARD_RANGE = -2418
};

static inline const char *y35a_spmi_ro_guard_reason(int rc)
{
    switch (rc) {
    case Y35A_SPMI_RO_GUARD_OK: return "ok";
    case Y35A_SPMI_RO_GUARD_NO_PROVIDER: return "no-trusted-power-clock-provider";
    case Y35A_SPMI_RO_GUARD_RESOURCE: return "resource-unverified";
    case Y35A_SPMI_RO_GUARD_POWER: return "power-domain-unverified-or-off";
    case Y35A_SPMI_RO_GUARD_CLOCK: return "cbcr-unverified-or-clock-off";
    case Y35A_SPMI_RO_GUARD_RCG: return "rcg-unverified-or-not-ready";
    case Y35A_SPMI_RO_GUARD_STALE: return "power-clock-lease-missing-or-stale";
    case Y35A_SPMI_RO_GUARD_ACQUIRE: return "power-clock-lease-unavailable";
    case Y35A_SPMI_RO_GUARD_READ_CONTRACT: return "register-read-semantics-unverified";
    case Y35A_SPMI_RO_GUARD_RANGE: return "proof-address-range-or-alignment";
    default: return "mapping-or-read-callback-failed";
    }
}

static inline int y35a_spmi_ro_guard_check(
    const y35a_spmi_ro_power_clock_proof_t *p, uint32_t pa, uint32_t length)
{
    if (p == NULL) return Y35A_SPMI_RO_GUARD_NO_PROVIDER;
    if (p->resource_verified != 1u) return Y35A_SPMI_RO_GUARD_RESOURCE;
    if (p->lease_held != 1u || p->epoch == 0u || p->epoch != p->current_epoch)
        return Y35A_SPMI_RO_GUARD_STALE;
    if (p->power_verified != 1u || p->power_on != 1u)
        return Y35A_SPMI_RO_GUARD_POWER;
    if (p->cbcr_verified != 1u || p->clocks_on != 1u)
        return Y35A_SPMI_RO_GUARD_CLOCK;
    if (p->rcg_verified != 1u || p->rcg_ready != 1u)
        return Y35A_SPMI_RO_GUARD_RCG;
    if (p->read_semantics_verified != 1u)
        return Y35A_SPMI_RO_GUARD_READ_CONTRACT;
    if ((pa & 3u) != 0u || length < 4u || (length & 3u) != 0u ||
        p->length < length || p->base > UINT32_MAX - (p->length - 1u) ||
        pa < p->base || pa - p->base > p->length - length)
        return Y35A_SPMI_RO_GUARD_RANGE;
    return Y35A_SPMI_RO_GUARD_OK;
}

static inline int y35a_spmi_ro_guard_enter(
    const y35a_spmi_ro_guard_ops_t *ops, uint32_t pa, uint32_t length)
{
    y35a_spmi_ro_power_clock_proof_t proof;
    size_t i;
    int rc;
    if (ops == NULL || ops->acquire == NULL || ops->release == NULL)
        return Y35A_SPMI_RO_GUARD_NO_PROVIDER;
    for (i = 0u; i < sizeof(proof); ++i) ((unsigned char *)&proof)[i] = 0u;
    if (ops->acquire(ops->cookie, pa, &proof) != 0)
        return Y35A_SPMI_RO_GUARD_ACQUIRE;
    rc = y35a_spmi_ro_guard_check(&proof, pa, length);
    if (rc != 0) ops->release(ops->cookie);
    return rc;
}

typedef struct {
    y35a_spmi_ro_guard_ops_t prior_evidence;
    void *cookie;
    int (*raw_read32)(void *, unsigned, uint32_t, uint32_t *);
    int (*raw_map_ro)(void *, uint32_t, uint32_t, uintptr_t *);
    /* IOLog adapter consumes RAM only; no target access on rejection. */
    void (*log_skip)(void *, uint32_t, const char *, int);
} y35a_spmi_unclocked_ro_guard_t;

static inline uint32_t y35a_spmi_guard_base(unsigned window)
{
    return window == 0u ? 0x0200f000u : window == 1u ? 0x0200a000u :
           window == 2u ? 0x02c00000u : 0u;
}
static inline uint32_t y35a_spmi_guard_length(unsigned window)
{
    return window < 2u ? 0x1000u : window == 2u ? 0x400000u : 0u;
}
static inline int y35a_spmi_guard_note(
    const y35a_spmi_unclocked_ro_guard_t *g, uint32_t pa, int rc)
{
    if (rc != 0 && g != NULL && g->log_skip != NULL)
        g->log_skip(g->cookie, pa, y35a_spmi_ro_guard_reason(rc), rc);
    return rc;
}

/* Reacquire for every word; hold the lease through the volatile load.
 * Never publish callback output on failure. raw_read32 retains its whitelist. */
static inline int y35a_spmi_guard_read32(
    const y35a_spmi_unclocked_ro_guard_t *g, unsigned window,
    uint32_t offset, uint32_t *out)
{
    uint32_t pa, word = 0u;
    int rc;
    if (g == NULL || out == NULL || g->raw_read32 == NULL)
        return y35a_spmi_guard_note(g, 0u, Y35A_SPMI_RO_GUARD_NO_PROVIDER);
    if (window >= 3u || (offset & 3u) != 0u ||
        offset > y35a_spmi_guard_length(window) - 4u)
        return y35a_spmi_guard_note(g, 0u, Y35A_SPMI_RO_GUARD_RANGE);
    pa = y35a_spmi_guard_base(window) + offset;
    rc = y35a_spmi_ro_guard_enter(&g->prior_evidence, pa, 4u);
    if (rc != 0) return y35a_spmi_guard_note(g, pa, rc);
    rc = g->raw_read32(g->cookie, window, offset, &word);
    g->prior_evidence.release(g->prior_evidence.cookie);
    if (rc == 0) *out = word;
    return y35a_spmi_guard_note(g, pa, rc);
}

/* Require proof for the entire mapping, not merely its first word.
 * The per-word guard rechecks proof after mapping. No write authorization. */
static inline int y35a_spmi_guard_map_ro(
    const y35a_spmi_unclocked_ro_guard_t *g, unsigned window, uintptr_t *out)
{
    uintptr_t va = 0u;
    uint32_t pa, length;
    int rc;
    if (g == NULL || out == NULL || g->raw_map_ro == NULL)
        return y35a_spmi_guard_note(g, 0u, Y35A_SPMI_RO_GUARD_NO_PROVIDER);
    if (window >= 3u)
        return y35a_spmi_guard_note(g, 0u, Y35A_SPMI_RO_GUARD_RANGE);
    pa = y35a_spmi_guard_base(window);
    length = y35a_spmi_guard_length(window);
    rc = y35a_spmi_ro_guard_enter(&g->prior_evidence, pa, length);
    if (rc != 0) return y35a_spmi_guard_note(g, pa, rc);
    rc = g->raw_map_ro(g->cookie, pa, length, &va);
    g->prior_evidence.release(g->prior_evidence.cookie);
    if (rc == 0 && (va == 0u || (va & 3u) != 0u ||
                    va > UINTPTR_MAX - (length - 1u)))
        rc = Y35A_SPMI_RO_GUARD_RESOURCE;
    if (rc == 0) *out = va;
    return y35a_spmi_guard_note(g, pa, rc);
}
#endif
