/*
 * y35a_a306_gpu_gcc_ro_v1.h
 *
 * Adreno 306 (MSM8916) read-only GPU/GCC probe header. STRICTLY READ-ONLY.
 *
 * This header contains no write primitive of any kind: no write32 callback,
 * no volatile store, no register write helper, no reset or cache action.
 * The only external interaction is the caller-supplied mmio read callback
 * (y35a_a306_gpu_ro_mmio_read32_fn), which must be side-effect free. Every
 * bus access is a read of one 32-bit word, and every word is read twice;
 * a first read or second read returning 0xffffffff, a read error, or a
 * two-read mismatch stops the whole probe at once with no further read.
 *
 * Probe order (derived from AWS-goal3-a306-post-v125-plan.md section 1,
 * safe v7 order, with identity inserted before the SMMU reads):
 *   1. GDSCR: PWR_ON[31]=1 AND SW_COLLAPSE[0]=0 AND HW_CONTROL[1]=0
 *   2. six CBCR clock slots: CLK_OFF[31]=0 AND CLK_EN[0]=1 (strict,
 *      no NoC-FSM exemption). Slots 0..4 are the five verified upstream
 *      OXILI/BIMC CBCRs; slot 5 is the PD1502 DTB10 gtcu_iface_clk, whose
 *      register binding is NOT verified and defaults to the UNBOUND
 *      sentinel 0, so the probe fails closed before any bus read.
 *   3. RBBM_STATUS idle: (status & idle_mask) == idle_value
 *   4. CHIPID expected 0x030006xx (family mask 0xffffff00), from a
 *      caller-attested DT value or an explicitly enabled register address
 *   5. y35a_a306_cb_ro_verify_v1.h (CB1/CB2 SCTLR/FSR, control words,
 *      optional S2CR0/1 and CBNDX-derived CBAR1/2, dual-read anti-mirror)
 *
 * Address provenance. Every address or mask taken only from upstream
 * Linux v6.12 and not yet verified in the PD1502 device tree or on real
 * hardware is marked UNVERIFIED_ON_PD1502. PD1502_DT means the value is
 * present in the PD1502 vendor device tree facts recorded in
 * JIM-pd1502-vendor-peripherals-and-pshold-spec.md Goal #3.
 *
 *   GCC base            0x01800000                       PD1502_DT
 *   OXILI GDSC          0x0185901c (gcc + 0x5901c)      PD1502_DT
 *   GDSC bit masks      0x80000000/0x1/0x2              UNVERIFIED_ON_PD1502
 *   five CBCRs          0x01859020/28/24, 0x01831024/40 UNVERIFIED_ON_PD1502
 *   sixth clock slot    no verified CBCR; caller must attest
 *   CBCR bit masks      CLK_OFF bit31, CLK_EN bit0      UNVERIFIED_ON_PD1502
 *   GPU reg window      0x01c00000 size 0x10000         PD1502_DT
 *   RBBM_STATUS         0x01c000c0 (gpu + 0x00c0)       UNVERIFIED_ON_PD1502
 *   RBBM idle mask/val  0x80000006 / 0x00000000         UNVERIFIED_ON_PD1502 (GPU-H2: fail-closed superset of 0x80000002 matching stage3_cp_init_v6)
 *   RBBM_CHIP_ID        0 (no verified register)        UNVERIFIED_ON_PD1502
 *   CHIPID expected     0x03000600, family 0x030006xx   EXPECTED_ONLY
 *   SMMU/CB addresses   see y35a_a306_cb_ro_verify_v1.h UNVERIFIED_OFFSET
 *
 * CHIPID note: the PD1502 DTB10 audit records qcom,chipid = 0x03000600
 * on the legacy KGSL node. This static expected value does not establish
 * the runtime DT binding or a hardware readback. chip_id_pa defaults to 0
 * (no register read); only an explicitly supplied dt_chip_id is DT input.
 * With neither source, the result stays NONE / CHIP_UNVERIFIED. A non-zero
 * chip_id_pa remains an explicit caller opt-in and takes precedence.
 */

#ifndef Y35A_A306_GPU_GCC_RO_V1_H
#define Y35A_A306_GPU_GCC_RO_V1_H

#include <stddef.h>
#include <stdint.h>

#include "y35a_a306_cb_ro_verify_v1.h"

/* SPDX-License-Identifier: BSD-2-Clause-Patent
 * Offline observation model only. No bus callback, mapping, hardware action,
 * firmware loader, IRQ registration or accelerator interface is declared.
 * A completed model means caller samples passed this contract, not live proof.
 * See STAGE2-SPEC.md for source levels and outstanding PD1502 evidence.
 */
#ifndef A306_STAGE2_PLAN_H
#define A306_STAGE2_PLAN_H
#include <stddef.h>
#include <stdint.h>

#ifndef A306_S2_PLAN_ENABLE
#define A306_S2_PLAN_ENABLE 0
#endif

#ifdef __cplusplus
extern "C" {
#endif

enum {
    A306_S2_CLOCK_COUNT = 6,
    A306_S2_REQUIRED_EVIDENCE = 0x7f,
    A306_S2_BOARD_BINDING = 1,
    A306_S2_GCC_READ_SEMANTICS = 2,
    A306_S2_GDSC_SEMANTICS = 4,
    A306_S2_FULL_CLOCK_GRAPH = 8,
    A306_S2_SEQUENCE_REVIEW = 16,
    A306_S2_ROLLBACK_OWNERSHIP = 32,
    A306_S2_EXCLUSIVE_LEASE = 64,
    A306_S2_PARENT_LIMIT_US = 1500,
    A306_S2_GDSC_LIMIT_US = 1500,
    A306_S2_CLOCK_LIMIT_US = 1000,
    A306_S2_RBBM_LIMIT_US = 200,
    A306_S2_CHIP_LIMIT_US = 200,
    A306_S2_ROLLBACK_PHASE_LIMIT_US = 250,
    A306_S2_SESSION_LIMIT_US = 10000,
    A306_S2_SAMPLE_MAX_AGE_US = 100,
    A306_S2_CALL_LIMIT = 128,
    A306_S2_WINDOW_SIZE = 0x10000,
    A306_S2_STATUS_OFFSET = 0xc0,
    A306_S2_EXPECTED_CHIP = 0x03000600
};
#define A306_S2_NO_CHIP_OFFSET UINT32_MAX

/* Store public state/tag values as uint32_t, so malformed inputs are defined
 * even in C++ with enum sanitization. There are no externally owned pointers. */
enum {
    A306_S2_OFF = 0, A306_S2_WAIT_PARENTS, A306_S2_WAIT_GDSC,
    A306_S2_WAIT_CLOCKS, A306_S2_CHECK_STATUS, A306_S2_CHECK_CHIP,
    A306_S2_MODEL_COMPLETE, A306_S2_RB_REVOKE_READS,
    A306_S2_RB_RELEASE_OWNED_BRANCHES, A306_S2_RB_RELEASE_OWNED_DOMAIN,
    A306_S2_RB_RELEASE_OWNED_PARENTS, A306_S2_FAILED, A306_S2_QUARANTINED
};
enum {
    A306_S2_OK = 0, A306_S2_GATE_CLOSED, A306_S2_UNVERIFIED,
    A306_S2_BAD_INPUT, A306_S2_IO_ERROR, A306_S2_POISON,
    A306_S2_UNSTABLE, A306_S2_TIMEOUT, A306_S2_TIME_REVERSED,
    A306_S2_CALL_BUDGET, A306_S2_STALE, A306_S2_DEPENDENCY_LOST,
    A306_S2_BUSY, A306_S2_CHIP_MISMATCH
};
enum { A306_S2_SOURCE_NONE = 0, A306_S2_SOURCE_DT = 1,
       A306_S2_SOURCE_EXPECTED_ONLY = 2, A306_S2_SOURCE_REGISTER_MAP = 3,
       A306_S2_SOURCE_REGISTER_SAMPLE = 4 };

typedef struct {
    uint32_t runtime_gate;
    uint32_t evidence;
    uint32_t status_read_verified;
    uint32_t chip_map_verified;
    uint32_t chip_read_verified;
    uint32_t chip_decode_verified;
    uint32_t chip_provenance;
    uint32_t chip_offset;
    uint32_t dt_present;
    uint32_t dt_value;
} a306_s2_policy;

/* supplied=0 means no observation; supplied=1 requires ok=1 and two samples.
 * offset is a byte offset, used only by the status/identity observations. */
typedef struct { uint32_t supplied, ok, first, second, offset; } a306_s2_pair;
typedef struct {
    uint64_t epoch, at_us; /* at_us is the oldest sample time in this frame */
    uint32_t parents_confirmed, sixth_clock_confirmed;
    a306_s2_pair gdsc, cbcr[A306_S2_CLOCK_COUNT], status, chip;
    uint32_t rollback_verified, rollback_state;
} a306_s2_frame;
typedef struct {
    a306_s2_policy policy;
    uint32_t state, reason, rollback_reason, calls;
    uint64_t epoch, started_at, phase_at, last_at, status_at;
    uint32_t status_checked;
    uint32_t expected_chip, dt_present, dt_chip, observed_chip;
    uint32_t chip_source, family_match;
} a306_s2_context;

static inline a306_s2_policy a306_s2_default_policy(void)
{
    a306_s2_policy p;
    p.runtime_gate = 0u; p.evidence = 0u; p.status_read_verified = 0u;
    p.chip_map_verified = 0u; p.chip_read_verified = 0u;
    p.chip_decode_verified = 0u; p.chip_provenance = A306_S2_SOURCE_NONE;
    p.chip_offset = A306_S2_NO_CHIP_OFFSET; p.dt_present = 0u; p.dt_value = 0u;
    return p;
}
static inline void a306_s2_init(a306_s2_context *s)
{
    if (s == NULL) return;
    s->policy = a306_s2_default_policy();
    s->state = A306_S2_OFF; s->reason = A306_S2_GATE_CLOSED;
    s->rollback_reason = A306_S2_OK; s->calls = 0u; s->epoch = 0u;
    s->started_at = 0u; s->phase_at = 0u; s->last_at = 0u; s->status_at = 0u;
    s->status_checked = 0u; s->expected_chip = A306_S2_EXPECTED_CHIP;
    s->dt_present = 0u; s->dt_chip = 0u; s->observed_chip = 0u;
    s->chip_source = A306_S2_SOURCE_NONE; s->family_match = 0u;
}
static inline unsigned a306_s2_poison(uint32_t value)
{
    return value == UINT32_MAX || value == 0xdeadbeefu;
}
/* Zero=valid pair, UNVERIFIED=not supplied. Poison precedes bit decoding. */
static inline uint32_t a306_s2_pair_check(const a306_s2_pair *p)
{
    if (p == NULL) return A306_S2_BAD_INPUT;
    if (p->supplied == 0u) return A306_S2_UNVERIFIED;
    if (p->supplied != 1u) return A306_S2_BAD_INPUT;
    if (p->ok != 1u) return A306_S2_IO_ERROR;
    if (a306_s2_poison(p->first) || a306_s2_poison(p->second))
        return A306_S2_POISON;
    return p->first == p->second ? A306_S2_OK : A306_S2_UNSTABLE;
}
static inline unsigned a306_s2_gdsc_on(uint32_t value)
{
    return !a306_s2_poison(value) &&
           (value & 0x80000003u) == 0x80000000u;
}
/* Deliberately stricter than Linux's NoC FSM OR condition. No exemption. */
static inline unsigned a306_s2_cbcr_on(uint32_t value)
{
    return !a306_s2_poison(value) && (value & 0x80000001u) == 1u;
}
static inline unsigned a306_s2_is_rollback(uint32_t state)
{
    return state >= A306_S2_RB_REVOKE_READS &&
           state <= A306_S2_RB_RELEASE_OWNED_PARENTS;
}
static inline uint64_t a306_s2_phase_limit(uint32_t state)
{
    switch (state) {
    case A306_S2_WAIT_PARENTS: return A306_S2_PARENT_LIMIT_US;
    case A306_S2_WAIT_GDSC: return A306_S2_GDSC_LIMIT_US;
    case A306_S2_WAIT_CLOCKS: return A306_S2_CLOCK_LIMIT_US;
    case A306_S2_CHECK_STATUS: return A306_S2_RBBM_LIMIT_US;
    case A306_S2_CHECK_CHIP: return A306_S2_CHIP_LIMIT_US;
    default: return a306_s2_is_rollback(state) ?
                    A306_S2_ROLLBACK_PHASE_LIMIT_US : 0u;
    }
}
static inline unsigned a306_s2_fresh(const a306_s2_context *s,
                                    const a306_s2_frame *f, uint64_t now)
{
    return f != NULL && s->epoch != 0u && f->epoch == s->epoch &&
           f->at_us >= s->started_at && f->at_us >= s->phase_at && f->at_us <= now &&
           now - f->at_us <= A306_S2_SAMPLE_MAX_AGE_US;
}
static inline unsigned a306_s2_power_clocks_ready(const a306_s2_context *s,
                                                  const a306_s2_frame *f,
                                                  uint64_t now)
{
    unsigned i;
    if (!a306_s2_fresh(s, f, now) || f->parents_confirmed != 1u ||
        f->sixth_clock_confirmed != 1u ||
        a306_s2_pair_check(&f->gdsc) != A306_S2_OK ||
        !a306_s2_gdsc_on(f->gdsc.first)) return 0u;
    for (i = 0u; i < A306_S2_CLOCK_COUNT; ++i) { /* MUTATION: all five */
        if (a306_s2_pair_check(&f->cbcr[i]) != A306_S2_OK ||
            !a306_s2_cbcr_on(f->cbcr[i].first)) return 0u;
    }
    return 1u;
}
static inline unsigned a306_s2_chip_descriptor_verified(const a306_s2_policy *p)
{
    return p->chip_provenance == A306_S2_SOURCE_REGISTER_MAP &&
           p->chip_map_verified == 1u && p->chip_read_verified == 1u &&
           p->chip_decode_verified == 1u && p->chip_offset >= 12u &&
           p->chip_offset != A306_S2_STATUS_OFFSET &&
           (p->chip_offset & 3u) == 0u &&
           p->chip_offset <= A306_S2_WINDOW_SIZE - 4u;
}
/* Pure query for a hypothetical observer. It neither reads nor returns a bus
 * address. Never cache this answer. Re-evaluate for each paired observation. */
static inline unsigned a306_s2_may_observe_rbbm(const a306_s2_context *s,
                                               const a306_s2_frame *f,
                                               uint32_t offset, uint64_t now)
{
    if (s == NULL || A306_S2_PLAN_ENABLE != 1 || s->policy.runtime_gate != 1u ||
        s->policy.evidence != A306_S2_REQUIRED_EVIDENCE || s->reason != A306_S2_OK ||
        now < s->last_at || now < s->started_at || now < s->phase_at ||
        now - s->started_at >= A306_S2_SESSION_LIMIT_US ||
        now - s->phase_at >= a306_s2_phase_limit(s->state) ||
        s->calls >= A306_S2_CALL_LIMIT ||
        !a306_s2_power_clocks_ready(s, f, now)) return 0u;
    if (s->state == A306_S2_CHECK_STATUS)
        return s->policy.status_read_verified == 1u &&
               offset == A306_S2_STATUS_OFFSET;
    if (s->state == A306_S2_CHECK_CHIP)
        return s->status_checked == 1u && s->status_at <= now &&
               now - s->status_at <= A306_S2_SAMPLE_MAX_AGE_US &&
               a306_s2_chip_descriptor_verified(&s->policy) &&
               offset == s->policy.chip_offset;
    return 0u;
}
static inline void a306_s2_enter(a306_s2_context *s, uint32_t state, uint64_t now)
{
    s->state = state; s->phase_at = now;
}
static inline uint32_t a306_s2_fail(a306_s2_context *s, uint32_t reason, uint64_t now)
{
    s->reason = reason; s->status_checked = 0u; s->family_match = 0u;
    a306_s2_enter(s, A306_S2_RB_REVOKE_READS, now);
    return reason;
}
static inline uint32_t a306_s2_begin(a306_s2_context *s, const a306_s2_policy *p,
                                    uint64_t epoch, uint64_t now)
{
    if (s == NULL) return A306_S2_BAD_INPUT;
    /* Beginning again must not erase a pending rollback or an active lease. */
    if (s->state != A306_S2_OFF && s->state != A306_S2_FAILED)
        return A306_S2_BAD_INPUT;
    if (s->state == A306_S2_FAILED && s->epoch != 0u && epoch == s->epoch)
        return A306_S2_BAD_INPUT;
    a306_s2_init(s);
    if (p == NULL) { s->reason = A306_S2_BAD_INPUT; return s->reason; }
    s->policy = *p;
    if (A306_S2_PLAN_ENABLE != 1 || p->runtime_gate != 1u) return s->reason;
    if (p->evidence != A306_S2_REQUIRED_EVIDENCE || epoch == 0u ||
        p->dt_present > 1u || (p->dt_present == 1u &&
        (p->dt_value == 0u || a306_s2_poison(p->dt_value)))) {
        s->state = A306_S2_FAILED; s->reason = A306_S2_UNVERIFIED;
        return s->reason;
    }
    s->epoch = epoch; s->started_at = now; s->phase_at = now; s->last_at = now;
    s->dt_present = p->dt_present; s->dt_chip = p->dt_present ? p->dt_value : 0u;
    s->reason = A306_S2_OK; s->state = A306_S2_WAIT_PARENTS;
    return A306_S2_OK;
}
/* All transitions are observations. Rollback states describe an owned-resource
 * checklist, not permission to change hardware. Missing cleanup acknowledgments
 * lead to QUARANTINED; they never imply that physical power has been removed. */
static inline uint32_t a306_s2_step(a306_s2_context *s, const a306_s2_frame *f,
                                   uint64_t now)
{
    uint32_t rc; unsigned i;
    if (s == NULL) return A306_S2_BAD_INPUT;
    if (s->state == A306_S2_OFF || s->state == A306_S2_FAILED ||
        s->state == A306_S2_QUARANTINED || s->state == A306_S2_MODEL_COMPLETE)
        return s->reason;
    if (s->state > A306_S2_QUARANTINED)
        return a306_s2_fail(s, A306_S2_BAD_INPUT, now);
    if (now < s->last_at || now < s->started_at || now < s->phase_at) {
        if (a306_s2_is_rollback(s->state)) {
            s->state = A306_S2_QUARANTINED; s->rollback_reason = A306_S2_TIME_REVERSED;
            return s->reason;
        }
        return a306_s2_fail(s, A306_S2_TIME_REVERSED, now);
    }
    s->last_at = now;
    if (s->calls >= A306_S2_CALL_LIMIT) {
        if (a306_s2_is_rollback(s->state)) {
            s->state = A306_S2_QUARANTINED; s->rollback_reason = A306_S2_CALL_BUDGET;
            return s->reason;
        }
        return a306_s2_fail(s, A306_S2_CALL_BUDGET, now);
    }
    ++s->calls;
    if (now - s->started_at >= A306_S2_SESSION_LIMIT_US ||
        now - s->phase_at >= a306_s2_phase_limit(s->state)) { /* MUTATION: deadline */
        if (a306_s2_is_rollback(s->state)) {
            s->state = A306_S2_QUARANTINED; s->rollback_reason = A306_S2_TIMEOUT;
            return s->reason;
        }
        return a306_s2_fail(s, A306_S2_TIMEOUT, now);
    }
    if (a306_s2_is_rollback(s->state)) {
        if (a306_s2_fresh(s, f, now) && f->rollback_verified == 1u &&
            f->rollback_state == s->state) {
            switch (s->state) {
            case A306_S2_RB_REVOKE_READS:
                a306_s2_enter(s, A306_S2_RB_RELEASE_OWNED_BRANCHES, now); break;
            case A306_S2_RB_RELEASE_OWNED_BRANCHES:
                a306_s2_enter(s, A306_S2_RB_RELEASE_OWNED_DOMAIN, now); break;
            case A306_S2_RB_RELEASE_OWNED_DOMAIN:
                a306_s2_enter(s, A306_S2_RB_RELEASE_OWNED_PARENTS, now); break;
            default: a306_s2_enter(s, A306_S2_FAILED, now); break;
            }
        }
        return s->reason;
    }
    if (A306_S2_PLAN_ENABLE != 1 || s->policy.runtime_gate != 1u)
        return a306_s2_fail(s, A306_S2_GATE_CLOSED, now);
    if (s->policy.evidence != A306_S2_REQUIRED_EVIDENCE)
        return a306_s2_fail(s, A306_S2_UNVERIFIED, now);
    if (f == NULL) return A306_S2_OK;
    if (!a306_s2_fresh(s, f, now)) return a306_s2_fail(s, A306_S2_STALE, now);
    if (s->state == A306_S2_WAIT_PARENTS) {
        if (f->parents_confirmed == 1u) a306_s2_enter(s, A306_S2_WAIT_GDSC, now);
        return A306_S2_OK;
    }
    if (f->parents_confirmed != 1u)
        return a306_s2_fail(s, A306_S2_DEPENDENCY_LOST, now);
    if (s->state == A306_S2_WAIT_GDSC) {
        rc = a306_s2_pair_check(&f->gdsc);
        if (rc == A306_S2_UNVERIFIED) return A306_S2_OK;
        if (rc != A306_S2_OK) return a306_s2_fail(s, rc, now);
        if (a306_s2_gdsc_on(f->gdsc.first))
            a306_s2_enter(s, A306_S2_WAIT_CLOCKS, now);
        return A306_S2_OK;
    }
    if (s->state == A306_S2_WAIT_CLOCKS) {
        if (a306_s2_pair_check(&f->gdsc) != A306_S2_OK ||
            !a306_s2_gdsc_on(f->gdsc.first))
            return a306_s2_fail(s, A306_S2_DEPENDENCY_LOST, now);
        for (i = 0u; i < A306_S2_CLOCK_COUNT; ++i) {
            rc = a306_s2_pair_check(&f->cbcr[i]);
            if (rc == A306_S2_UNVERIFIED) return A306_S2_OK;
            if (rc != A306_S2_OK) return a306_s2_fail(s, rc, now);
            if (!a306_s2_cbcr_on(f->cbcr[i].first)) return A306_S2_OK;
        }
        if (f->sixth_clock_confirmed == 1u)
            a306_s2_enter(s, A306_S2_CHECK_STATUS, now);
        return A306_S2_OK;
    }
    if (s->state == A306_S2_CHECK_STATUS) {
        if (!a306_s2_may_observe_rbbm(s, f, A306_S2_STATUS_OFFSET, now))
            return a306_s2_fail(s, A306_S2_UNVERIFIED, now);
        rc = a306_s2_pair_check(&f->status);
        if (rc == A306_S2_UNVERIFIED) return A306_S2_OK;
        if (rc != A306_S2_OK) return a306_s2_fail(s, rc, now);
        if (f->status.offset != A306_S2_STATUS_OFFSET)
            return a306_s2_fail(s, A306_S2_BAD_INPUT, now);
        if ((f->status.first & 0x80000006u) != 0u) /* GPU-H2: match stage3_cp_init_v6; UNVERIFIED_ON_PD1502 */
            return a306_s2_fail(s, A306_S2_BUSY, now);
        s->status_checked = 1u; s->status_at = f->at_us;
        a306_s2_enter(s, A306_S2_CHECK_CHIP, now);
        return A306_S2_OK;
    }
    if (s->state == A306_S2_CHECK_CHIP) {
        if (!a306_s2_may_observe_rbbm(s, f, s->policy.chip_offset, now))
            return a306_s2_fail(s, A306_S2_UNVERIFIED, now);
        rc = a306_s2_pair_check(&f->chip);
        if (rc == A306_S2_UNVERIFIED) return A306_S2_OK;
        if (rc != A306_S2_OK) return a306_s2_fail(s, rc, now);
        if (f->chip.offset != s->policy.chip_offset)
            return a306_s2_fail(s, A306_S2_BAD_INPUT, now);
        s->observed_chip = f->chip.first;
        s->chip_source = A306_S2_SOURCE_REGISTER_SAMPLE;
        if (s->observed_chip == 0u ||
            (s->observed_chip & 0xffffff00u) != A306_S2_EXPECTED_CHIP ||
            (s->dt_present == 1u && (s->dt_chip & 0xffffff00u) !=
             (s->observed_chip & 0xffffff00u)))
            return a306_s2_fail(s, A306_S2_CHIP_MISMATCH, now);
        s->family_match = 1u;
        a306_s2_enter(s, A306_S2_MODEL_COMPLETE, now);
        return A306_S2_OK;
    }
    return a306_s2_fail(s, A306_S2_BAD_INPUT, now);
}
#ifdef __cplusplus
}
#endif
#endif

#ifdef __cplusplus
extern "C" {
#endif

/* PD1502_DT: GCC base, OXILI GDSC and GPU register window. */
#define Y35A_A306_GPU_RO_GCC_BASE_PA     0x01800000u /* PD1502_DT */
#define Y35A_A306_GPU_RO_GDSC_OXILI_PA   0x0185901cu /* PD1502_DT: gcc + 0x5901c */
#define Y35A_A306_GPU_RO_GPU_BASE_PA     0x01c00000u /* PD1502_DT: kgsl_3d0_reg_memory */
#define Y35A_A306_GPU_RO_GPU_WINDOW_SIZE 0x10000u    /* PD1502_DT: first reg segment */

/* UNVERIFIED_ON_PD1502: GDSCR bit masks from Linux v6.12 gdsc.c. */
#define Y35A_A306_GPU_RO_GDSC_PWR_ON_MASK      0x80000000u /* UNVERIFIED_ON_PD1502: BIT(31) */
#define Y35A_A306_GPU_RO_GDSC_SW_COLLAPSE_MASK 0x00000001u /* UNVERIFIED_ON_PD1502: BIT(0) */
#define Y35A_A306_GPU_RO_GDSC_HW_CONTROL_MASK  0x00000002u /* UNVERIFIED_ON_PD1502: BIT(1) */

/* UNVERIFIED_ON_PD1502: five CBCR addresses from Linux v6.12
 * gcc-msm8916.c (the PD1502 DT names the clocks but not these offsets).
 * Order: core_clk, iface_clk, mem_clk, mem_iface_clk, alt_mem_iface_clk.
 *
 * Sixth slot: PD1502 DTB10 kgsl-3d0 declares six clocks
 * (core_clk, iface_clk, mem_clk, mem_iface_clk, alt_mem_iface_clk,
 * gtcu_iface_clk) but only the first five map to the CBCRs above.
 * gtcu_iface_clk has NO verified register binding:
 *   - Linux v6.12 names 0x59000 gfx3d_clk_src, a clk_rcg2 (CMD_RCGR),
 *     not a branch CBCR, so the earlier "0x59000" note was wrong;
 *   - gcc_gtcu_ahb_clk (halt 0x12044, enable 0x4500c bit 13) and
 *     gcc_gfx_tcu_clk (halt 0x12020, enable 0x4500c bit 2) share a name
 *     prefix but not a verified identity, and the vendor clock IDs are
 *     opaque.
 * No address is invented: the sentinel 0 means UNBOUND, the probe refuses
 * to touch the bus (status CLOCK_UNBOUND), and only a caller-attested
 * 4-byte-aligned branch register may fill slot 5. */
#define Y35A_A306_GPU_RO_CBCR_OXILI_CORE_PA          0x01859020u /* UNVERIFIED_ON_PD1502 */
#define Y35A_A306_GPU_RO_CBCR_OXILI_IFACE_PA         0x01859028u /* UNVERIFIED_ON_PD1502 */
#define Y35A_A306_GPU_RO_CBCR_OXILI_MEM_PA           0x01859024u /* UNVERIFIED_ON_PD1502 */
#define Y35A_A306_GPU_RO_CBCR_BIMC_MEM_IFACE_PA      0x01831024u /* UNVERIFIED_ON_PD1502 */
#define Y35A_A306_GPU_RO_CBCR_BIMC_ALT_MEM_IFACE_PA  0x01831040u /* UNVERIFIED_ON_PD1502 */
#define Y35A_A306_GPU_RO_CBCR_GTCU_IFACE_PA          0u /* UNBOUND: no verified CBCR */
#define Y35A_A306_GPU_RO_CLOCK_COUNT 6u

/* UNVERIFIED_ON_PD1502: CBCR bit masks from Linux v6.12 clk-branch.h. */
#define Y35A_A306_GPU_RO_CBCR_CLK_OFF_MASK 0x80000000u /* UNVERIFIED_ON_PD1502: BIT(31) */
#define Y35A_A306_GPU_RO_CBCR_CLK_EN_MASK  0x00000001u /* UNVERIFIED_ON_PD1502: BIT(0) */

/* UNVERIFIED_ON_PD1502: RBBM_STATUS offset from upstream a3xx.xml.
 * GPU-H2: aligned to 0x80000006u (fail-closed superset of 0x80000002u) to
 * match stage3_cp_init_v6_v144.h (bits 31, 2, 1). Exact bit 1/2 meanings are
 * NOT verified on PD1502 silicon; do not guess semantics before readback.
 * The idle mask and value are caller overridable because the PD1502 DT
 * carries neither. */
#define Y35A_A306_GPU_RO_RBBM_STATUS_PA            0x01c000c0u /* UNVERIFIED_ON_PD1502 */
#define Y35A_A306_GPU_RO_RBBM_IDLE_MASK_UNVERIFIED 0x80000006u /* UNVERIFIED_ON_PD1502 */
#define Y35A_A306_GPU_RO_RBBM_IDLE_VALUE_UNVERIFIED 0x00000000u /* UNVERIFIED_ON_PD1502 */

/* UNVERIFIED_ON_PD1502: no RBBM_CHIP_ID register exists in Linux v6.12
 * A3xx code or XML. 0 is a sentinel meaning "no register read"; a non-zero
 * value is a caller opt-in for a verified register address. */
#define Y35A_A306_GPU_RO_RBBM_CHIP_ID_PA 0u /* UNVERIFIED_ON_PD1502 */

/* EXPECTED_ONLY: 0x030006xx (core 0x03, major 0x00, minor 0x06, any patch
 * byte). A comparison constant, never a substitute for DT or readback. */
#define Y35A_A306_GPU_RO_CHIP_ID_EXPECTED    0x03000600u
#define Y35A_A306_GPU_RO_CHIP_ID_FAMILY_MASK 0xffffff00u

/* Single-line compact log capacity, including the trailing NUL byte. */
#define Y35A_A306_GPU_RO_LINE_CAP 160u

/* Address provenance, usable by callers and the log/report. */
typedef enum {
    Y35A_A306_GPU_RO_PROV_GDSC_PA = 0,
    Y35A_A306_GPU_RO_PROV_GDSC_BITS,
    Y35A_A306_GPU_RO_PROV_CBCR_PA,
    Y35A_A306_GPU_RO_PROV_CBCR_BITS,
    Y35A_A306_GPU_RO_PROV_RBBM_STATUS_PA,
    Y35A_A306_GPU_RO_PROV_RBBM_IDLE_MASK,
    Y35A_A306_GPU_RO_PROV_CHIP_ID_PA,
    Y35A_A306_GPU_RO_PROV_CHIP_EXPECTED,
    Y35A_A306_GPU_RO_PROV_CB_ADDR,
    Y35A_A306_GPU_RO_PROV_COUNT
} y35a_a306_gpu_ro_prov;

static inline const char *y35a_a306_gpu_ro_prov_tag(y35a_a306_gpu_ro_prov p)
{
    switch (p) {
    case Y35A_A306_GPU_RO_PROV_GDSC_PA: return "PD1502_DT";
    case Y35A_A306_GPU_RO_PROV_GDSC_BITS: return "UNVERIFIED_ON_PD1502";
    case Y35A_A306_GPU_RO_PROV_CBCR_PA: return "UNVERIFIED_ON_PD1502";
    case Y35A_A306_GPU_RO_PROV_CBCR_BITS: return "UNVERIFIED_ON_PD1502";
    case Y35A_A306_GPU_RO_PROV_RBBM_STATUS_PA: return "UNVERIFIED_ON_PD1502";
    case Y35A_A306_GPU_RO_PROV_RBBM_IDLE_MASK: return "UNVERIFIED_ON_PD1502";
    case Y35A_A306_GPU_RO_PROV_CHIP_ID_PA: return "UNVERIFIED_ON_PD1502";
    case Y35A_A306_GPU_RO_PROV_CHIP_EXPECTED: return "EXPECTED_ONLY";
    case Y35A_A306_GPU_RO_PROV_CB_ADDR: return "UNVERIFIED_ON_PD1502";
    case Y35A_A306_GPU_RO_PROV_COUNT:
    default: return NULL;
    }
}

typedef enum {
    Y35A_A306_GPU_RO_OK = 0,
    Y35A_A306_GPU_RO_STOP_BAD_ARGUMENT = 1,
    Y35A_A306_GPU_RO_STOP_READ_ERROR = 2,
    Y35A_A306_GPU_RO_STOP_BUS_ABORT = 3,     /* any word read 0xffffffff */
    Y35A_A306_GPU_RO_STOP_READ_MISMATCH = 4, /* two reads of one word differ */
    Y35A_A306_GPU_RO_POWER_OFF = 5,          /* GDSCR not ready */
    Y35A_A306_GPU_RO_CLOCK_OFF = 6,          /* a CBCR is halted */
    Y35A_A306_GPU_RO_RBBM_BUSY = 7,          /* RBBM_STATUS not idle */
    Y35A_A306_GPU_RO_CHIP_MISMATCH = 8,      /* chip id not 0x030006xx */
    Y35A_A306_GPU_RO_CHIP_UNVERIFIED = 9,    /* no chip id source supplied */
    Y35A_A306_GPU_RO_CB_STOP = 10,           /* integrated CB verify stopped */
    Y35A_A306_GPU_RO_CLOCK_UNBOUND = 11,     /* sixth clock slot has no bound CBCR */
    Y35A_A306_GPU_RO_STOP_CALLBACK_UNBOUND = 12, /* no read callback bound: zero bus reads */
    Y35A_A306_GPU_RO_STAGE2_CLOSED = 13,
    Y35A_A306_GPU_RO_STAGE2_HOLD = 14,
    Y35A_A306_GPU_RO_STAGE2_TIMEOUT = 15,
    Y35A_A306_GPU_RO_STAGE2_OBSERVED = 16    /* samples only, NOT legacy OK */
} y35a_a306_gpu_ro_status;

/* Stage-2 name for the same zero-read "no callback bound" state. One status
 * value, one status name ("unbound"); kept as an alias for source compatibility. */
#define Y35A_A306_GPU_RO_READ_UNBOUND Y35A_A306_GPU_RO_STOP_CALLBACK_UNBOUND

typedef enum {
    Y35A_A306_GPU_RO_STAGE_NONE = 0,
    Y35A_A306_GPU_RO_STAGE_GDSC = 1,
    Y35A_A306_GPU_RO_STAGE_CLOCK = 2,
    Y35A_A306_GPU_RO_STAGE_RBBM = 3,
    Y35A_A306_GPU_RO_STAGE_CHIP = 4,
    Y35A_A306_GPU_RO_STAGE_CB = 5,
    Y35A_A306_GPU_RO_STAGE_DONE = 6,
    Y35A_A306_GPU_RO_STAGE2_DONE = 7
} y35a_a306_gpu_ro_stage;

typedef enum {
    Y35A_A306_GPU_RO_CHIP_SOURCE_NONE = 0,
    Y35A_A306_GPU_RO_CHIP_SOURCE_DT = 1,
    Y35A_A306_GPU_RO_CHIP_SOURCE_REGISTER = 2
} y35a_a306_gpu_ro_chip_source;

/* Injectible mmio read callback (mmioRead32). Side-effect free; returns 0
 * on success and non-zero on any access failure. There is no write
 * counterpart anywhere in this header. */
typedef int (*y35a_a306_gpu_ro_mmio_read32_fn)(void *cookie, uint32_t pa, uint32_t *word);

typedef struct {
    void *cookie;
    y35a_a306_gpu_ro_mmio_read32_fn mmio_read32;
    uint32_t gdsc_pa;                /* default GDSC_OXILI_PA */
    uint32_t rbbm_status_pa;         /* default RBBM_STATUS_PA */
    uint32_t rbbm_idle_mask;         /* must be non-zero */
    uint32_t rbbm_idle_value;
    uint32_t chip_id_pa;             /* 0 = no register read (default) */
    uint32_t dt_chip_id;             /* 0 = absent; e.g. 0x03000600 */
    uint32_t expected_chip_id;       /* default 0x03000600 */
    unsigned probe_s2cr;             /* passed to y35a_a306_cb_ro_ctx */
    uint32_t gtcu_iface_pa;          /* sixth clock CBCR; 0 = UNBOUND (default) */
} y35a_a306_gpu_ro_ctx;

typedef struct {
    uint32_t gdsc;
    unsigned gdsc_checked;
    uint32_t cbcr[Y35A_A306_GPU_RO_CLOCK_COUNT];
    unsigned clocks_checked;
    unsigned clocks_running;
    unsigned clocks_bound;           /* slots with a non-zero, 4-aligned PA */
    uint32_t rbbm_status;
    unsigned rbbm_checked;
    unsigned rbbm_idle;
    uint32_t chip_id;
    y35a_a306_gpu_ro_chip_source chip_id_source;
    unsigned chip_id_checked;
    unsigned chip_id_match;
    y35a_a306_cb_ro_result cb;
    unsigned cb_called;
    unsigned reads;                  /* total bus reads, including cb */
    y35a_a306_gpu_ro_stage stage;
    y35a_a306_gpu_ro_status status;
} y35a_a306_gpu_ro_result;

/* Default context. The caller fills cookie, mmio_read32 and either
 * dt_chip_id or chip_id_pa. Everything else is fail-closed. */
static inline y35a_a306_gpu_ro_ctx y35a_a306_gpu_ro_preset_v1(void)
{
    const y35a_a306_gpu_ro_ctx c = {
        NULL,                                                  /* cookie */
        NULL,                                                  /* mmio_read32 */
        Y35A_A306_GPU_RO_GDSC_OXILI_PA,                        /* gdsc_pa */
        Y35A_A306_GPU_RO_RBBM_STATUS_PA,                       /* rbbm_status_pa */
        Y35A_A306_GPU_RO_RBBM_IDLE_MASK_UNVERIFIED,            /* rbbm_idle_mask */
        Y35A_A306_GPU_RO_RBBM_IDLE_VALUE_UNVERIFIED,           /* rbbm_idle_value */
        Y35A_A306_GPU_RO_RBBM_CHIP_ID_PA,                      /* chip_id_pa */
        0u,                                                    /* dt_chip_id */
        Y35A_A306_GPU_RO_CHIP_ID_EXPECTED,                     /* expected_chip_id */
        1u,                                                    /* probe_s2cr */
        Y35A_A306_GPU_RO_CBCR_GTCU_IFACE_PA                    /* gtcu_iface_pa: UNBOUND */
    };
    return c;
}

/* Fill the six CBCR addresses in probe order. Slot 5 is the UNBOUND
 * sentinel unless the caller supplies a verified gtcu_iface_pa. */
static inline void y35a_a306_gpu_ro_clock_pa(uint32_t out[Y35A_A306_GPU_RO_CLOCK_COUNT])
{
    out[0] = Y35A_A306_GPU_RO_CBCR_OXILI_CORE_PA;
    out[1] = Y35A_A306_GPU_RO_CBCR_OXILI_IFACE_PA;
    out[2] = Y35A_A306_GPU_RO_CBCR_OXILI_MEM_PA;
    out[3] = Y35A_A306_GPU_RO_CBCR_BIMC_MEM_IFACE_PA;
    out[4] = Y35A_A306_GPU_RO_CBCR_BIMC_ALT_MEM_IFACE_PA;
    out[5] = Y35A_A306_GPU_RO_CBCR_GTCU_IFACE_PA;
}

/* GDSCR ready: PWR_ON[31]=1 AND SW_COLLAPSE[0]=0 AND HW_CONTROL[1]=0. */
static inline unsigned y35a_a306_gpu_ro_gdsc_ready(uint32_t gdsc)
{
    return ((gdsc & Y35A_A306_GPU_RO_GDSC_PWR_ON_MASK) != 0u &&
            (gdsc & Y35A_A306_GPU_RO_GDSC_SW_COLLAPSE_MASK) == 0u &&
            (gdsc & Y35A_A306_GPU_RO_GDSC_HW_CONTROL_MASK) == 0u) ? 1u : 0u;
}

/* Strict CBCR check: CLK_OFF[31]=0 AND CLK_EN[0]=1, no NoC-FSM exemption. */
static inline unsigned y35a_a306_gpu_ro_clock_running(uint32_t cbcr)
{
    return ((cbcr & Y35A_A306_GPU_RO_CBCR_CLK_OFF_MASK) == 0u &&
            (cbcr & Y35A_A306_GPU_RO_CBCR_CLK_EN_MASK) != 0u) ? 1u : 0u;
}

/* RBBM_STATUS idle: every busy bit in mask is clear. */
static inline unsigned y35a_a306_gpu_ro_rbbm_idle(uint32_t status, uint32_t mask, uint32_t value)
{
    return ((status & mask) == value) ? 1u : 0u;
}

/* 0x030006xx family check against expected (high 24 bits). */
static inline unsigned y35a_a306_gpu_ro_chip_id_match(uint32_t chip_id, uint32_t expected)
{
    if (chip_id == 0u || chip_id == 0xffffffffu) {
        return 0u;
    }
    return ((chip_id & Y35A_A306_GPU_RO_CHIP_ID_FAMILY_MASK) ==
            (expected & Y35A_A306_GPU_RO_CHIP_ID_FAMILY_MASK)) ? 1u : 0u;
}

static inline const char *y35a_a306_gpu_ro_status_name(y35a_a306_gpu_ro_status status)
{
    switch (status) {
    case Y35A_A306_GPU_RO_OK: return "ok";
    case Y35A_A306_GPU_RO_STOP_BAD_ARGUMENT: return "argument";
    case Y35A_A306_GPU_RO_STOP_READ_ERROR: return "read_io";
    case Y35A_A306_GPU_RO_STOP_BUS_ABORT: return "abort";
    case Y35A_A306_GPU_RO_STOP_READ_MISMATCH: return "mismatch";
    case Y35A_A306_GPU_RO_POWER_OFF: return "power_off";
    case Y35A_A306_GPU_RO_CLOCK_OFF: return "clock_off";
    case Y35A_A306_GPU_RO_RBBM_BUSY: return "busy";
    case Y35A_A306_GPU_RO_CHIP_MISMATCH: return "chip_bad";
    case Y35A_A306_GPU_RO_CHIP_UNVERIFIED: return "chip_unverified";
    case Y35A_A306_GPU_RO_CB_STOP: return "cb_stop";
    case Y35A_A306_GPU_RO_CLOCK_UNBOUND: return "clk_unbound";
    case Y35A_A306_GPU_RO_STOP_CALLBACK_UNBOUND: return "unbound";
    case Y35A_A306_GPU_RO_STAGE2_CLOSED: return "stage2_closed";
    case Y35A_A306_GPU_RO_STAGE2_HOLD: return "stage2_hold";
    case Y35A_A306_GPU_RO_STAGE2_TIMEOUT: return "stage2_timeout";
    case Y35A_A306_GPU_RO_STAGE2_OBSERVED: return "stage2_observed";
    default: return NULL;
    }
}

static inline const char *y35a_a306_gpu_ro_cb_status_name(y35a_a306_cb_ro_status status)
{
    switch (status) {
    case Y35A_A306_CB_RO_OK: return "ok";
    case Y35A_A306_CB_RO_STOP_BAD_ARGUMENT: return "arg";
    case Y35A_A306_CB_RO_STOP_READ_ERROR: return "io";
    case Y35A_A306_CB_RO_STOP_BUS_ABORT: return "abort";
    case Y35A_A306_CB_RO_STOP_READ_MISMATCH: return "mismatch";
    case Y35A_A306_CB_RO_STOP_CRITERIA: return "criteria";
    default: return NULL;
    }
}

static inline void y35a_a306_gpu_ro_zero(y35a_a306_gpu_ro_result *r)
{
    unsigned i;
    r->gdsc = 0u;
    r->gdsc_checked = 0u;
    for (i = 0u; i < Y35A_A306_GPU_RO_CLOCK_COUNT; ++i) {
        r->cbcr[i] = 0u;
    }
    r->clocks_checked = 0u;
    r->clocks_running = 0u;
    r->clocks_bound = 0u;
    r->rbbm_status = 0u;
    r->rbbm_checked = 0u;
    r->rbbm_idle = 0u;
    r->chip_id = 0u;
    r->chip_id_source = Y35A_A306_GPU_RO_CHIP_SOURCE_NONE;
    r->chip_id_checked = 0u;
    r->chip_id_match = 0u;
    y35a_a306_cb_ro_zero(&r->cb);
    r->cb_called = 0u;
    r->reads = 0u;
    r->stage = Y35A_A306_GPU_RO_STAGE_NONE;
    r->status = Y35A_A306_GPU_RO_STOP_BAD_ARGUMENT;
}

/*
 * Read one word twice. 0xffffffff on the first read stops at once (the
 * second read is not issued). Any read error, second-read 0xffffffff, or
 * two-read mismatch stops immediately. Counts every bus access in r->reads.
 */
static inline y35a_a306_gpu_ro_status
y35a_a306_gpu_ro_read_twice(const y35a_a306_gpu_ro_ctx *c, uint32_t pa,
                            uint32_t *out, y35a_a306_gpu_ro_result *r)
{
    uint32_t a = 0xffffffffu;
    uint32_t b = 0xffffffffu;

    /* Unbound callback: zero bus reads, never report a value or a zero. */
    if (c->mmio_read32 == NULL) {
        return Y35A_A306_GPU_RO_STOP_CALLBACK_UNBOUND;
    }
    r->reads++;
    if (c->mmio_read32(c->cookie, pa, &a) != 0) {
        return Y35A_A306_GPU_RO_STOP_READ_ERROR;
    }
    if (a == 0xffffffffu) {
        return Y35A_A306_GPU_RO_STOP_BUS_ABORT;
    }
    r->reads++;
    if (c->mmio_read32(c->cookie, pa, &b) != 0) {
        return Y35A_A306_GPU_RO_STOP_READ_ERROR;
    }
    if (b == 0xffffffffu) {
        return Y35A_A306_GPU_RO_STOP_BUS_ABORT;
    }
    if (a != b) {
        return Y35A_A306_GPU_RO_STOP_READ_MISMATCH;
    }
    *out = a;
    return Y35A_A306_GPU_RO_OK;
}

/*
 * Run the complete read-only probe in safe order: six CBCR slots, GDSC,
 * RBBM_STATUS, CHIPID, then the integrated CB1/CB2 verification. Stops at
 * the first failed check with no further bus access.
 *
 * Fail-closed preconditions (all evaluated before the first bus read, so a
 * probe that cannot verify the complete clock set never touches the bus):
 *   - ctx == NULL or mmio_read32 == NULL  -> STOP_CALLBACK_UNBOUND (0 reads)
 *   - any of the six CBCR slots unbound  -> CLOCK_UNBOUND (0 reads)
 * An unbound slot is the sentinel 0 or a non-4-byte-aligned address; it is
 * never read and never reported as a running or halted clock.
 */
static inline y35a_a306_gpu_ro_status
y35a_a306_gpu_ro_verify(const y35a_a306_gpu_ro_ctx *ctx, y35a_a306_gpu_ro_result *out)
{
    uint32_t clock_pa[Y35A_A306_GPU_RO_CLOCK_COUNT];
    unsigned i;
    y35a_a306_gpu_ro_status rc;

    if (out == NULL) {
        return Y35A_A306_GPU_RO_STOP_BAD_ARGUMENT;
    }
    y35a_a306_gpu_ro_zero(out);
    if (ctx == NULL) {
        out->status = Y35A_A306_GPU_RO_STOP_BAD_ARGUMENT;
        return out->status;
    }
    if (ctx->mmio_read32 == NULL) {
        out->status = Y35A_A306_GPU_RO_STOP_CALLBACK_UNBOUND;
        return out->status;
    }
    if (ctx->rbbm_idle_mask == 0u ||
        ctx->gdsc_pa == 0u || (ctx->gdsc_pa & 3u) != 0u ||
        ctx->rbbm_status_pa == 0u || (ctx->rbbm_status_pa & 3u) != 0u ||
        (ctx->chip_id_pa & 3u) != 0u ||
        (ctx->expected_chip_id & Y35A_A306_GPU_RO_CHIP_ID_FAMILY_MASK) == 0u) {
        out->status = Y35A_A306_GPU_RO_STOP_BAD_ARGUMENT;
        return out->status;
    }

    /* 0. Six CBCR slots must all be bound before any bus access. */
    y35a_a306_gpu_ro_clock_pa(clock_pa);
    clock_pa[5] = ctx->gtcu_iface_pa;
    for (i = 0u; i < Y35A_A306_GPU_RO_CLOCK_COUNT; ++i) {
        if (clock_pa[i] == 0u || (clock_pa[i] & 3u) != 0u) {
            out->status = Y35A_A306_GPU_RO_CLOCK_UNBOUND;
            return out->status;
        }
        out->clocks_bound = i + 1u;
    }

    /* 1. OXILI GDSC power domain. */
    out->stage = Y35A_A306_GPU_RO_STAGE_GDSC;
    rc = y35a_a306_gpu_ro_read_twice(ctx, ctx->gdsc_pa, &out->gdsc, out);
    if (rc != Y35A_A306_GPU_RO_OK) {
        out->status = rc;
        return rc;
    }
    out->gdsc_checked = 1u;
    if (y35a_a306_gpu_ro_gdsc_ready(out->gdsc) == 0u) {
        out->status = Y35A_A306_GPU_RO_POWER_OFF;
        return out->status;
    }

    /* 2. Six CBCR clock slots (five OXILI/BIMC plus gtcu_iface). */
    out->stage = Y35A_A306_GPU_RO_STAGE_CLOCK;
    for (i = 0u; i < Y35A_A306_GPU_RO_CLOCK_COUNT; ++i) {
        rc = y35a_a306_gpu_ro_read_twice(ctx, clock_pa[i], &out->cbcr[i], out);
        if (rc != Y35A_A306_GPU_RO_OK) {
            out->status = rc;
            return rc;
        }
        out->clocks_checked = i + 1u;
        if (y35a_a306_gpu_ro_clock_running(out->cbcr[i]) == 0u) {
            out->status = Y35A_A306_GPU_RO_CLOCK_OFF;
            return out->status;
        }
        out->clocks_running = i + 1u;
    }

    /* 3. RBBM_STATUS idle. */
    out->stage = Y35A_A306_GPU_RO_STAGE_RBBM;
    rc = y35a_a306_gpu_ro_read_twice(ctx, ctx->rbbm_status_pa, &out->rbbm_status, out);
    if (rc != Y35A_A306_GPU_RO_OK) {
        out->status = rc;
        return rc;
    }
    out->rbbm_checked = 1u;
    out->rbbm_idle = y35a_a306_gpu_ro_rbbm_idle(out->rbbm_status, ctx->rbbm_idle_mask,
                                                ctx->rbbm_idle_value);
    if (out->rbbm_idle == 0u) {
        out->status = Y35A_A306_GPU_RO_RBBM_BUSY;
        return out->status;
    }

    /* 4. CHIPID expected 0x030006xx. Register only when caller opted in. */
    out->stage = Y35A_A306_GPU_RO_STAGE_CHIP;
    if (ctx->chip_id_pa != 0u) {
        rc = y35a_a306_gpu_ro_read_twice(ctx, ctx->chip_id_pa, &out->chip_id, out);
        if (rc != Y35A_A306_GPU_RO_OK) {
            out->status = rc;
            return rc;
        }
        out->chip_id_source = Y35A_A306_GPU_RO_CHIP_SOURCE_REGISTER;
    } else if (ctx->dt_chip_id != 0u) {
        out->chip_id = ctx->dt_chip_id;
        out->chip_id_source = Y35A_A306_GPU_RO_CHIP_SOURCE_DT;
    } else {
        out->status = Y35A_A306_GPU_RO_CHIP_UNVERIFIED;
        return out->status;
    }
    out->chip_id_checked = 1u;
    out->chip_id_match = y35a_a306_gpu_ro_chip_id_match(out->chip_id, ctx->expected_chip_id);
    if (out->chip_id_match == 0u) {
        out->status = Y35A_A306_GPU_RO_CHIP_MISMATCH;
        return out->status;
    }

    /* 5. Integrated CB1/CB2 verification (dual-read anti-mirror). */
    out->stage = Y35A_A306_GPU_RO_STAGE_CB;
    {
        y35a_a306_cb_ro_ctx cbctx;
        y35a_a306_cb_ro_status cbs;
        cbctx.cookie = ctx->cookie;
        cbctx.read32 = ctx->mmio_read32;
        cbctx.probe_s2cr = ctx->probe_s2cr;
        out->cb_called = 1u;
        cbs = y35a_a306_cb_ro_verify(&cbctx, &out->cb);
        out->reads += out->cb.reads;
        switch (cbs) {
        case Y35A_A306_CB_RO_OK:
            out->status = Y35A_A306_GPU_RO_OK;
            break;
        case Y35A_A306_CB_RO_STOP_BAD_ARGUMENT:
            out->status = Y35A_A306_GPU_RO_STOP_BAD_ARGUMENT;
            break;
        case Y35A_A306_CB_RO_STOP_READ_ERROR:
            out->status = Y35A_A306_GPU_RO_STOP_READ_ERROR;
            break;
        case Y35A_A306_CB_RO_STOP_BUS_ABORT:
            out->status = Y35A_A306_GPU_RO_STOP_BUS_ABORT;
            break;
        case Y35A_A306_CB_RO_STOP_READ_MISMATCH:
            out->status = Y35A_A306_GPU_RO_STOP_READ_MISMATCH;
            break;
        case Y35A_A306_CB_RO_STOP_CRITERIA:
        default:
            out->status = Y35A_A306_GPU_RO_CB_STOP;
            break;
        }
    }
    if (out->status == Y35A_A306_GPU_RO_OK) {
        out->stage = Y35A_A306_GPU_RO_STAGE_DONE;
    }
    return out->status;
}

/* Stage-2 bridge: caller-attested evidence plus paired, bounded observations.
 * No power/clock ownership is acquired, so rollback only revokes read permission.
 * The original legacy verifier remains for source compatibility; the driver uses
 * this entry exclusively. OBSERVED is distinct from legacy OK / SMMU readiness. */
typedef struct {
    a306_s2_policy policy;
    uint64_t epoch;
    uint32_t parents_confirmed, sixth_clock_confirmed;
    void *clock_cookie;
    uint64_t (*now_us)(void *cookie);
} y35a_a306_gpu_ro_s2_request;

static inline y35a_a306_gpu_ro_status
y35a_a306_gpu_ro_s2_status(uint32_t reason)
{
    switch (reason) {
    case A306_S2_GATE_CLOSED: return Y35A_A306_GPU_RO_STAGE2_CLOSED;
    case A306_S2_IO_ERROR: return Y35A_A306_GPU_RO_STOP_READ_ERROR;
    case A306_S2_POISON: return Y35A_A306_GPU_RO_STOP_BUS_ABORT;
    case A306_S2_UNSTABLE: return Y35A_A306_GPU_RO_STOP_READ_MISMATCH;
    case A306_S2_TIMEOUT: return Y35A_A306_GPU_RO_STAGE2_TIMEOUT;
    case A306_S2_BUSY: return Y35A_A306_GPU_RO_RBBM_BUSY;
    case A306_S2_CHIP_MISMATCH: return Y35A_A306_GPU_RO_CHIP_MISMATCH;
    case A306_S2_BAD_INPUT: return Y35A_A306_GPU_RO_STOP_BAD_ARGUMENT;
    default: return Y35A_A306_GPU_RO_STAGE2_HOLD;
    }
}

/* Check the actual clock before and after each callback. A callback that never
 * returns cannot be interrupted here; access semantics remain a prerequisite. */
static inline uint32_t y35a_a306_gpu_ro_s2_tick(
    const y35a_a306_gpu_ro_s2_request *q, a306_s2_context *s, uint64_t *now)
{
    *now = q->now_us(q->clock_cookie);
    if (q->policy.runtime_gate != 1u || q->policy.evidence != A306_S2_REQUIRED_EVIDENCE ||
        q->epoch != s->epoch || q->parents_confirmed != 1u ||
        q->sixth_clock_confirmed != 1u)
        return a306_s2_fail(s, A306_S2_UNVERIFIED, *now);
    return a306_s2_step(s, NULL, *now);
}

static inline uint32_t y35a_a306_gpu_ro_s2_pair(
    const y35a_a306_gpu_ro_ctx *c, const y35a_a306_gpu_ro_s2_request *q,
    a306_s2_context *s, y35a_a306_gpu_ro_result *r, uint32_t pa,
    a306_s2_pair *pair)
{
    uint32_t sample[2], rc;
    uint64_t now;
    unsigned i;
    pair->supplied = 0u; pair->ok = 0u;
    pair->first = 0u; pair->second = 0u; pair->offset = 0u;
    for (i = 0u; i < 2u; ++i) {
        rc = y35a_a306_gpu_ro_s2_tick(q, s, &now);
        if (rc != A306_S2_OK) return rc;
        sample[i] = UINT32_MAX;
        ++r->reads;
        if (c->mmio_read32(c->cookie, pa, &sample[i]) != 0)
            return a306_s2_fail(s, A306_S2_IO_ERROR, q->now_us(q->clock_cookie));
        rc = y35a_a306_gpu_ro_s2_tick(q, s, &now);
        if (rc != A306_S2_OK) return rc;
        if (a306_s2_poison(sample[i])) return a306_s2_fail(s, A306_S2_POISON, now);
    }
    if (sample[0] != sample[1]) return a306_s2_fail(s, A306_S2_UNSTABLE, now);
    pair->supplied = 1u; pair->ok = 1u;
    pair->first = sample[0]; pair->second = sample[1];
    return A306_S2_OK;
}

/* Capture all dependencies again for each GPU observation. at_us is the oldest
 * sample time; neither the frame nor a positive permission query is cached. */
static inline uint32_t y35a_a306_gpu_ro_s2_dependencies(
    const y35a_a306_gpu_ro_ctx *c, const y35a_a306_gpu_ro_s2_request *q,
    a306_s2_context *s, y35a_a306_gpu_ro_result *r, a306_s2_frame *f, unsigned clocks)
{
    uint32_t addresses[Y35A_A306_GPU_RO_CLOCK_COUNT], rc;
    unsigned i;
    f->epoch = q->epoch; f->at_us = q->now_us(q->clock_cookie);
    f->parents_confirmed = q->parents_confirmed;
    f->sixth_clock_confirmed = q->sixth_clock_confirmed;
    rc = y35a_a306_gpu_ro_s2_pair(c, q, s, r, c->gdsc_pa, &f->gdsc);
    if (rc != A306_S2_OK) return rc;
    r->gdsc = f->gdsc.first; r->gdsc_checked = 1u;
    if (!a306_s2_gdsc_on(r->gdsc))
        return a306_s2_fail(s, A306_S2_DEPENDENCY_LOST, q->now_us(q->clock_cookie));
    if (!clocks) return A306_S2_OK;
    y35a_a306_gpu_ro_clock_pa(addresses);
    addresses[5] = c->gtcu_iface_pa;
    r->clocks_checked = 0u; r->clocks_running = 0u;
    for (i = 0u; i < Y35A_A306_GPU_RO_CLOCK_COUNT; ++i) {
        rc = y35a_a306_gpu_ro_s2_pair(c, q, s, r, addresses[i], &f->cbcr[i]);
        if (rc != A306_S2_OK) return rc;
        r->cbcr[i] = f->cbcr[i].first; r->clocks_checked = i + 1u;
        if (!a306_s2_cbcr_on(r->cbcr[i]))
            return a306_s2_fail(s, A306_S2_DEPENDENCY_LOST, q->now_us(q->clock_cookie));
        r->clocks_running = i + 1u;
    }
    return A306_S2_OK;
}

static inline y35a_a306_gpu_ro_status y35a_a306_gpu_ro_verify_stage2(
    const y35a_a306_gpu_ro_ctx *c, const y35a_a306_gpu_ro_s2_request *q,
    a306_s2_context *s, y35a_a306_gpu_ro_result *r)
{
    a306_s2_policy policy;
#ifdef __cplusplus
    a306_s2_frame frame = {};
#else
    a306_s2_frame frame = {0};
#endif
    uint64_t now;
    uint32_t rc;
    unsigned phase;
    if (r == NULL) return Y35A_A306_GPU_RO_STOP_BAD_ARGUMENT;
    y35a_a306_gpu_ro_zero(r);
    if (c == NULL || q == NULL || s == NULL) return r->status;
    /* An absent callback has no register sample, including no zero sample. */
    if (c->mmio_read32 == NULL) {
        r->status = Y35A_A306_GPU_RO_STOP_CALLBACK_UNBOUND;
        return r->status;
    }
    if (A306_S2_PLAN_ENABLE != 1 || q->policy.runtime_gate != 1u) {
        r->status = Y35A_A306_GPU_RO_STAGE2_CLOSED;
        return r->status;
    }
    if (q->now_us == NULL || q->policy.evidence != A306_S2_REQUIRED_EVIDENCE ||
        q->parents_confirmed != 1u || q->sixth_clock_confirmed != 1u || q->epoch == 0u) {
        r->status = Y35A_A306_GPU_RO_STAGE2_HOLD;
        return r->status;
    }
    if (c->gdsc_pa != Y35A_A306_GPU_RO_GDSC_OXILI_PA ||
        c->rbbm_status_pa != Y35A_A306_GPU_RO_RBBM_STATUS_PA ||
        c->rbbm_idle_mask != Y35A_A306_GPU_RO_RBBM_IDLE_MASK_UNVERIFIED ||
        c->rbbm_idle_value != 0u || c->expected_chip_id != A306_S2_EXPECTED_CHIP) {
        return r->status;
    }
    /* 0. All six CBCR slots must be bound before any bus access. The first
     * five come from the upstream candidate set; slot 5 is the caller-attested
     * gtcu_iface slot and defaults to the UNBOUND sentinel 0. */
    {
        uint32_t pre[Y35A_A306_GPU_RO_CLOCK_COUNT];
        unsigned k;
        y35a_a306_gpu_ro_clock_pa(pre);
        pre[5] = c->gtcu_iface_pa;
        for (k = 0u; k < Y35A_A306_GPU_RO_CLOCK_COUNT; ++k) {
            if (pre[k] == 0u || (pre[k] & 3u) != 0u) {
                r->status = Y35A_A306_GPU_RO_CLOCK_UNBOUND;
                return r->status;
            }
            r->clocks_bound = k + 1u;
        }
    }
    policy = q->policy;
    /* DT input and EXPECTED are retained separately from observed_chip. */
    policy.dt_present = c->dt_chip_id != 0u ? 1u : 0u;
    policy.dt_value = c->dt_chip_id;
    now = q->now_us(q->clock_cookie);
    rc = a306_s2_begin(s, &policy, q->epoch, now);
    if (rc != A306_S2_OK) {
        r->status = y35a_a306_gpu_ro_s2_status(rc);
        return r->status;
    }
    frame.epoch = q->epoch; frame.at_us = now;
    frame.parents_confirmed = q->parents_confirmed;
    rc = a306_s2_step(s, &frame, now);
    if (rc != A306_S2_OK) goto stopped;
    for (phase = 0u; phase < 4u; ++phase) {
        r->stage = phase == 0u ? Y35A_A306_GPU_RO_STAGE_GDSC :
                   phase == 1u ? Y35A_A306_GPU_RO_STAGE_CLOCK :
                   phase == 2u ? Y35A_A306_GPU_RO_STAGE_RBBM : Y35A_A306_GPU_RO_STAGE_CHIP;
        rc = y35a_a306_gpu_ro_s2_dependencies(c, q, s, r, &frame, phase != 0u);
        if (rc != A306_S2_OK) goto stopped;
        now = q->now_us(q->clock_cookie);
        if (phase >= 2u) {
            uint32_t offset = phase == 2u ? A306_S2_STATUS_OFFSET : policy.chip_offset;
            a306_s2_pair *pair = phase == 2u ? &frame.status : &frame.chip;
            if (phase == 3u && (!a306_s2_chip_descriptor_verified(&policy) ||
                c->chip_id_pa == 0u || c->chip_id_pa != Y35A_A306_GPU_RO_GPU_BASE_PA + offset)) {
                rc = a306_s2_fail(s, A306_S2_UNVERIFIED, now);
                r->status = Y35A_A306_GPU_RO_CHIP_UNVERIFIED;
                return r->status;
            }
            if (!a306_s2_may_observe_rbbm(s, &frame, offset, now)) {
                rc = a306_s2_step(s, NULL, now);
                if (rc == A306_S2_OK) rc = a306_s2_fail(s, A306_S2_UNVERIFIED, now);
                goto stopped;
            }
            rc = y35a_a306_gpu_ro_s2_pair(c, q, s, r, Y35A_A306_GPU_RO_GPU_BASE_PA + offset, pair);
            if (rc != A306_S2_OK) goto stopped;
            pair->offset = offset;
            if (phase == 2u) {
                r->rbbm_status = pair->first; r->rbbm_checked = 1u;
                r->rbbm_idle = (pair->first & 0x80000006u) == 0u; /* GPU-H2: match stage3_cp_init_v6; UNVERIFIED_ON_PD1502 */
            } else {
                r->chip_id = pair->first; r->chip_id_checked = 1u;
                r->chip_id_source = Y35A_A306_GPU_RO_CHIP_SOURCE_REGISTER;
            }
        }
        now = q->now_us(q->clock_cookie);
        rc = a306_s2_step(s, &frame, now);
        if (rc != A306_S2_OK) goto stopped;
    }
    r->chip_id_match = s->family_match;
    r->stage = Y35A_A306_GPU_RO_STAGE2_DONE;
    r->status = Y35A_A306_GPU_RO_STAGE2_OBSERVED;
    return r->status; /* No CB/SMMU probe, firmware load or submission follows. */
stopped:
    r->status = y35a_a306_gpu_ro_s2_status(rc);
    if (rc == A306_S2_DEPENDENCY_LOST)
        r->status = !a306_s2_gdsc_on(r->gdsc) ? Y35A_A306_GPU_RO_POWER_OFF : Y35A_A306_GPU_RO_CLOCK_OFF;
    return r->status;
}

/* Bounded single-line log helpers (no libc, no static data). */
static inline int y35a_a306_gpu_ro_log_str(char *buf, size_t cap, size_t *pos, const char *s)
{
    while (*s != '\0') {
        if (*pos + 1u >= cap) {
            return 0;
        }
        buf[*pos] = *s;
        *pos = *pos + 1u;
        s++;
    }
    return 1;
}

static inline int y35a_a306_gpu_ro_log_hex8(char *buf, size_t cap, size_t *pos, uint32_t v)
{
    int shift;
    for (shift = 28; shift >= 0; shift -= 4) {
        if (*pos + 1u >= cap) {
            return 0;
        }
        buf[*pos] = "0123456789abcdef"[(v >> shift) & 15u];
        *pos = *pos + 1u;
    }
    return 1;
}

static inline int y35a_a306_gpu_ro_log_hex2(char *buf, size_t cap, size_t *pos, uint32_t v)
{
    int shift;
    for (shift = 4; shift >= 0; shift -= 4) {
        if (*pos + 1u >= cap) {
            return 0;
        }
        buf[*pos] = "0123456789abcdef"[(v >> shift) & 15u];
        *pos = *pos + 1u;
    }
    return 1;
}

static inline int y35a_a306_gpu_ro_log_u32(char *buf, size_t cap, size_t *pos, uint32_t v)
{
    char digits[10];
    size_t count = 0u;
    do {
        digits[count] = (char)('0' + (v % 10u));
        count++;
        v /= 10u;
    } while (v != 0u && count < sizeof(digits));
    while (count > 0u) {
        count--;
        if (*pos + 1u >= cap) {
            return 0;
        }
        buf[*pos] = digits[count];
        *pos = *pos + 1u;
    }
    return 1;
}

/*
 * Format one compact line into caller storage:
 *   "A306GPU st=<name> gdsc=<hex8> clk=<n>/6 rbbm=<hex8> chip=<hex8> cb=<name> bits=<hex2> rd=<n>\n"
 * Always <= Y35A_A306_GPU_RO_LINE_CAP - 1 bytes including the LF and NUL.
 * Returns bytes written including LF, excluding NUL; 0 on any failure
 * (NULL line, zero or too small capacity, bad status, unknown result).
 * No partial line is left on failure.
 */
static inline size_t y35a_a306_gpu_ro_line(const y35a_a306_gpu_ro_result *r,
                                           char *line, size_t capacity)
{
    char tmp[Y35A_A306_GPU_RO_LINE_CAP];
    const size_t cap = sizeof(tmp);
    size_t pos = 0u;
    size_t i;
    const char *name;
    const char *cbname;

    if (line == NULL || capacity == 0u) {
        return 0u;
    }
    line[0] = '\0';
    if (r == NULL) {
        return 0u;
    }
    name = y35a_a306_gpu_ro_status_name(r->status);
    cbname = y35a_a306_gpu_ro_cb_status_name(r->cb.status);
    if (name == NULL || cbname == NULL) {
        return 0u;
    }
    if (!y35a_a306_gpu_ro_log_str(tmp, cap, &pos, "A306GPU st=") ||
        !y35a_a306_gpu_ro_log_str(tmp, cap, &pos, name) ||
        !y35a_a306_gpu_ro_log_str(tmp, cap, &pos, " gdsc=") ||
        !y35a_a306_gpu_ro_log_hex8(tmp, cap, &pos, r->gdsc) ||
        !y35a_a306_gpu_ro_log_str(tmp, cap, &pos, " clk=") ||
        !y35a_a306_gpu_ro_log_u32(tmp, cap, &pos, (uint32_t)r->clocks_running) ||
        !y35a_a306_gpu_ro_log_str(tmp, cap, &pos, "/6 rbbm=") ||
        !y35a_a306_gpu_ro_log_hex8(tmp, cap, &pos, r->rbbm_status) ||
        !y35a_a306_gpu_ro_log_str(tmp, cap, &pos, " chip=") ||
        !y35a_a306_gpu_ro_log_hex8(tmp, cap, &pos, r->chip_id) ||
        !y35a_a306_gpu_ro_log_str(tmp, cap, &pos, " cb=") ||
        !y35a_a306_gpu_ro_log_str(tmp, cap, &pos, cbname) ||
        !y35a_a306_gpu_ro_log_str(tmp, cap, &pos, " bits=") ||
        !y35a_a306_gpu_ro_log_hex2(tmp, cap, &pos, r->cb.bits) ||
        !y35a_a306_gpu_ro_log_str(tmp, cap, &pos, " rd=") ||
        !y35a_a306_gpu_ro_log_u32(tmp, cap, &pos, (uint32_t)r->reads)) {
        return 0u;
    }
    if (pos + 2u > cap) {
        return 0u;
    }
    tmp[pos] = '\n';
    pos++;
    tmp[pos] = '\0';
    if (capacity < pos + 1u) {
        return 0u;
    }
    for (i = 0u; i <= pos; ++i) {
        line[i] = tmp[i];
    }
    return pos;
}

#ifdef __cplusplus
}
#endif
#endif /* Y35A_A306_GPU_GCC_RO_V1_H */
