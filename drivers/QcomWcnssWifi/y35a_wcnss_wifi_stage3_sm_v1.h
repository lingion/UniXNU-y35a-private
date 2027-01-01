/*
 * y35a_wcnss_wifi_stage3_sm_v1.h
 *
 * Freestanding C11/C++17 default-closed (fail-closed) gate state machine
 * for the WCN3620 Wi-Fi Stage-3 "lighting-up" sequence: PIL Pronto image
 * load -> MDT/PT_LOAD placement check -> DXE descriptor-ring sizing/arm
 * -> SMD channel open -> WIFI_READY. Pure orchestration metadata only:
 * every accepted step function returns Y35A_WCNSS_W3_HARDWARE_HOLD, never
 * a success value, and performs ZERO MMIO access, ZERO firmware load,
 * ZERO SMD doorbell write and ZERO RF enable. No volatile, no register
 * address, no IOKit call, no dynamic allocation, no file-scope mutable
 * object.
 *
 * Evidence basis (all verified=0, dt_confirmed=1 on the underlying DTB10
 * facts; this header performs no new hardware read):
 *   - PIL Pronto pas-id/smem-id/ssctl-instance-id/proxy-timeout constants:
 *     ../v141-km-wcnss-stage2-meta-prep/KIMITK-AC-wcnss-stage2-meta-report.md
 *     S2, cross-confirmed by
 *     ../v141-km-bt-smd-wcn3620-audit/KIMITK-AZ-bt-smd-wcn3620-report.md
 *     S3.3 (same qcom,pronto@a21b000 node, DTB10 line 8005-8028).
 *   - MDT modem_adsp_region [0x8b600000, 0x8bc00000): sibling header
 *     ../y35a_wcnss_mdt_parse_v1.h, mirroring drivers/soc/qcom/mdt_loader.c.
 *   - DXE ring minimum depths (TX_LOW 128, TX_HIGH 10->16, RX_LOW 512,
 *     RX_HIGH 40->64, rounded to the next power of two as required by a
 *     power-of-two ring core): ../y35a_wcnss_dxe_ring_core_v2.h and
 *     ../y35a_wcnss_smd_dxe_core_v1.h.
 *   - SMD edge=6 and the CLOSED/OPENING/OPENED/CLOSING/RESET channel state
 *     set: KIMITK-AC-wcnss-stage2-meta-report.md S2 and the existing
 *     ../y35a_wcnss_smd_dxe_core_v1.h SMD channel state machine.
 *   - QcomWcnssWifi source, read-only worktree
 *     /Users/lingion_k/unixnu-ci-package-worktree, commit 42d4b725
 *     (`git show 42d4b725:drivers/QcomWcnssWifi/QcomWcnssRoCore.h`):
 *     Summary.hardware_ready / Summary.smd_state / Summary.mmio_reads /
 *     Summary.mmio_writes stay zero even when firmware/NV inputs validate,
 *     and the kDtb10* three-value disposition (GATE_CLOSED/BAD_REQUEST/
 *     HARDWARE_HOLD, no success value) is the precedent this header
 *     extends from metadata lookups to the Stage-3 lighting sequence.
 *
 * This header is self-contained (only <stdint.h>, never includes any
 * other project header) so it carries no compile-time dependency; the
 * constants above are independently re-declared with a Y35A_WCNSS_W3_
 * prefix and are NOT guaranteed identical storage to the sibling headers
 * -- a caller wiring this to the real headers must compare values, not
 * assume a shared symbol.
 *
 * Fail-closed rules (matching wcnss_pil_sm_v1.h's FAULT-latch convention,
 * stricter than the earlier dtb10/bt-smd HOLD-only headers which did not
 * latch):
 *   1. Every step requires an explicit `gate_open` boolean, computed by
 *      the caller from the existing y35a_wifi_ro boot-arg gate (see
 *      QcomWcnssRoCore.h gateOpen()/gateResolve()); gate_open==0 returns
 *      GATE_CLOSED immediately, before any state or argument is checked,
 *      and does not latch FAULT (no real request was ever attempted).
 *   2. Every step's precondition arguments are checked against the
 *      verified constants above; a mismatch returns BAD_REQUEST and
 *      latches FAULT -- a caller presenting a value that contradicts a
 *      DTB10-confirmed constant is a caller bug, not a hardware fault,
 *      but the machine cannot safely continue either way.
 *   3. A step called from the wrong current state returns ERR_STATE and
 *      latches FAULT.
 *   4. Once latched, every subsequent step call (including on a
 *      previously-valid path) is refused with ERR_FAULT_LATCHED without
 *      even inspecting gate_open, arguments or state -- FAULT is checked
 *      first, ahead of the gate.
 *   5. Every step that passes checks 1-3 returns HARDWARE_HOLD, never a
 *      success value; no code path in this header can become a real PIL
 *      vote, PAS auth/reset call, DXE descriptor write, SMD doorbell
 *      write or RF enable.
 *
 * C11, freestanding: only <stdint.h> and <stddef.h> (the latter only for
 * NULL; no size_t is used). No dynamic allocation, no I/O, no MMIO.
 */
#ifndef Y35A_WCNSS_WIFI_STAGE3_SM_V1_H
#define Y35A_WCNSS_WIFI_STAGE3_SM_V1_H

#include <stdint.h>
#include <stddef.h>

#ifdef __cplusplus
extern "C" {
#endif

#if defined(__cplusplus)
#define Y35A_WCNSS_W3_STATIC_ASSERT(cond, msg) static_assert(cond, msg)
#else
#define Y35A_WCNSS_W3_STATIC_ASSERT(cond, msg) _Static_assert(cond, msg)
#endif

/* ---- Re-declared evidence constants (see doc comment above) ---- */

#define Y35A_WCNSS_W3_MDT_REGION_START ((uint32_t)0x8b600000u)
#define Y35A_WCNSS_W3_MDT_REGION_END   ((uint32_t)0x8bc00000u)   /* exclusive */

#define Y35A_WCNSS_W3_PIL_PAS_ID            ((uint32_t)6u)
#define Y35A_WCNSS_W3_PIL_SMEM_ID           ((uint32_t)0x1a6u)
#define Y35A_WCNSS_W3_PIL_SSCTL_INSTANCE_ID ((uint32_t)0x13u)
#define Y35A_WCNSS_W3_PIL_PROXY_TIMEOUT_MS  ((uint32_t)10000u)

#define Y35A_WCNSS_W3_DXE_TX_LOW_MIN  ((uint32_t)128u)
#define Y35A_WCNSS_W3_DXE_TX_HIGH_MIN ((uint32_t)16u)   /* rounded up from 10 */
#define Y35A_WCNSS_W3_DXE_RX_LOW_MIN  ((uint32_t)512u)
#define Y35A_WCNSS_W3_DXE_RX_HIGH_MIN ((uint32_t)64u)   /* rounded up from 40 */

#define Y35A_WCNSS_W3_SMD_EDGE ((uint32_t)6u)

Y35A_WCNSS_W3_STATIC_ASSERT(Y35A_WCNSS_W3_MDT_REGION_START < Y35A_WCNSS_W3_MDT_REGION_END,
               "modem_adsp_region must be non-empty");
Y35A_WCNSS_W3_STATIC_ASSERT((Y35A_WCNSS_W3_DXE_TX_LOW_MIN & (Y35A_WCNSS_W3_DXE_TX_LOW_MIN - 1u)) == 0u,
               "TX_LOW minimum ring depth must be a power of two");
Y35A_WCNSS_W3_STATIC_ASSERT((Y35A_WCNSS_W3_DXE_TX_HIGH_MIN & (Y35A_WCNSS_W3_DXE_TX_HIGH_MIN - 1u)) == 0u,
               "TX_HIGH minimum ring depth must be a power of two");
Y35A_WCNSS_W3_STATIC_ASSERT((Y35A_WCNSS_W3_DXE_RX_LOW_MIN & (Y35A_WCNSS_W3_DXE_RX_LOW_MIN - 1u)) == 0u,
               "RX_LOW minimum ring depth must be a power of two");
Y35A_WCNSS_W3_STATIC_ASSERT((Y35A_WCNSS_W3_DXE_RX_HIGH_MIN & (Y35A_WCNSS_W3_DXE_RX_HIGH_MIN - 1u)) == 0u,
               "RX_HIGH minimum ring depth must be a power of two");

/* ---- States (fixed order, non-skippable) ---- */
typedef enum y35a_wcnss_w3_state {
    Y35A_WCNSS_W3_STATE_INIT = 0,
    Y35A_WCNSS_W3_STATE_MDT_VALIDATED,
    Y35A_WCNSS_W3_STATE_PIL_VOTE,
    Y35A_WCNSS_W3_STATE_PIL_PAS_AUTH_RESET,
    Y35A_WCNSS_W3_STATE_PIL_SSR_READY,
    Y35A_WCNSS_W3_STATE_DXE_RING_SIZED,
    Y35A_WCNSS_W3_STATE_DXE_RING_ARMED,
    Y35A_WCNSS_W3_STATE_SMD_OPENING,
    Y35A_WCNSS_W3_STATE_SMD_OPENED,
    Y35A_WCNSS_W3_STATE_WIFI_READY,
    Y35A_WCNSS_W3_STATE_FAULT
} y35a_wcnss_w3_state_t;

/* ---- Return codes. No success value exists anywhere in this header. ---- */
typedef enum y35a_wcnss_w3_status {
    Y35A_WCNSS_W3_GATE_CLOSED       = -1,
    Y35A_WCNSS_W3_BAD_REQUEST       = -2,
    Y35A_WCNSS_W3_HARDWARE_HOLD     = -3,
    Y35A_WCNSS_W3_ERR_STATE         = -4,
    Y35A_WCNSS_W3_ERR_ARG           = -5,
    Y35A_WCNSS_W3_ERR_FAULT_LATCHED = -6
} y35a_wcnss_w3_status_t;

typedef struct y35a_wcnss_w3_sm {
    y35a_wcnss_w3_state_t state;
    uint32_t holds; /* count of accepted (HOLD) steps; diagnostics only */
} y35a_wcnss_w3_sm_t;

static inline void y35a_wcnss_w3_init(y35a_wcnss_w3_sm_t *sm)
{
    if (sm == NULL) return;
    sm->state = Y35A_WCNSS_W3_STATE_INIT;
    sm->holds = 0u;
}

static inline y35a_wcnss_w3_state_t y35a_wcnss_w3_get_state(const y35a_wcnss_w3_sm_t *sm)
{
    return (sm == NULL) ? Y35A_WCNSS_W3_STATE_FAULT : sm->state;
}

static inline int y35a_wcnss_w3_is_fault(const y35a_wcnss_w3_sm_t *sm)
{
    return sm == NULL || sm->state == Y35A_WCNSS_W3_STATE_FAULT;
}

static inline int y35a_wcnss_w3_is_ready(const y35a_wcnss_w3_sm_t *sm)
{
    return sm != NULL && sm->state == Y35A_WCNSS_W3_STATE_WIFI_READY;
}

static inline int y35a_wcnss_w3_is_pow2(uint32_t v)
{
    return v != 0u && (v & (v - 1u)) == 0u;
}

/* Internal: latch FAULT and return `err`. Never call with sm == NULL. */
static inline y35a_wcnss_w3_status_t y35a_wcnss_w3_priv_fault(y35a_wcnss_w3_sm_t *sm,
                                                                y35a_wcnss_w3_status_t err)
{
    sm->state = Y35A_WCNSS_W3_STATE_FAULT;
    return err;
}

/* Shared prologue for every step below. Returns non-zero (and sets
 * *out_result) when the caller must return *out_result immediately. */
static inline int y35a_wcnss_w3_priv_prologue(y35a_wcnss_w3_sm_t *sm, int gate_open,
                                               y35a_wcnss_w3_state_t required,
                                               y35a_wcnss_w3_status_t *out_result)
{
    if (sm == NULL) { *out_result = Y35A_WCNSS_W3_ERR_ARG; return 1; }
    if (sm->state == Y35A_WCNSS_W3_STATE_FAULT) {
        *out_result = Y35A_WCNSS_W3_ERR_FAULT_LATCHED;
        return 1;
    }
    if (!gate_open) { *out_result = Y35A_WCNSS_W3_GATE_CLOSED; return 1; }
    if (sm->state != required) {
        *out_result = y35a_wcnss_w3_priv_fault(sm, Y35A_WCNSS_W3_ERR_STATE);
        return 1;
    }
    return 0;
}

static inline y35a_wcnss_w3_status_t y35a_wcnss_w3_step_mdt_validated(
    y35a_wcnss_w3_sm_t *sm, int gate_open, uint32_t n_load,
    uint32_t min_addr, uint32_t max_addr)
{
    y35a_wcnss_w3_status_t result;
    if (y35a_wcnss_w3_priv_prologue(sm, gate_open, Y35A_WCNSS_W3_STATE_INIT, &result))
        return result;
    if (n_load == 0u || min_addr >= max_addr ||
        min_addr < Y35A_WCNSS_W3_MDT_REGION_START ||
        max_addr > Y35A_WCNSS_W3_MDT_REGION_END) {
        return y35a_wcnss_w3_priv_fault(sm, Y35A_WCNSS_W3_BAD_REQUEST);
    }
    sm->state = Y35A_WCNSS_W3_STATE_MDT_VALIDATED;
    sm->holds++;
    return Y35A_WCNSS_W3_HARDWARE_HOLD;
}

static inline y35a_wcnss_w3_status_t y35a_wcnss_w3_step_pil_vote(
    y35a_wcnss_w3_sm_t *sm, int gate_open)
{
    y35a_wcnss_w3_status_t result;
    if (y35a_wcnss_w3_priv_prologue(sm, gate_open, Y35A_WCNSS_W3_STATE_MDT_VALIDATED, &result))
        return result;
    sm->state = Y35A_WCNSS_W3_STATE_PIL_VOTE;
    sm->holds++;
    return Y35A_WCNSS_W3_HARDWARE_HOLD;
}

static inline y35a_wcnss_w3_status_t y35a_wcnss_w3_step_pil_pas_auth_reset(
    y35a_wcnss_w3_sm_t *sm, int gate_open, uint32_t pas_id, uint32_t smem_id)
{
    y35a_wcnss_w3_status_t result;
    if (y35a_wcnss_w3_priv_prologue(sm, gate_open, Y35A_WCNSS_W3_STATE_PIL_VOTE, &result))
        return result;
    if (pas_id != Y35A_WCNSS_W3_PIL_PAS_ID || smem_id != Y35A_WCNSS_W3_PIL_SMEM_ID) {
        return y35a_wcnss_w3_priv_fault(sm, Y35A_WCNSS_W3_BAD_REQUEST);
    }
    sm->state = Y35A_WCNSS_W3_STATE_PIL_PAS_AUTH_RESET;
    sm->holds++;
    return Y35A_WCNSS_W3_HARDWARE_HOLD;
}

static inline y35a_wcnss_w3_status_t y35a_wcnss_w3_step_pil_ssr_ready(
    y35a_wcnss_w3_sm_t *sm, int gate_open, uint32_t ssctl_instance_id)
{
    y35a_wcnss_w3_status_t result;
    if (y35a_wcnss_w3_priv_prologue(sm, gate_open, Y35A_WCNSS_W3_STATE_PIL_PAS_AUTH_RESET, &result))
        return result;
    if (ssctl_instance_id != Y35A_WCNSS_W3_PIL_SSCTL_INSTANCE_ID) {
        return y35a_wcnss_w3_priv_fault(sm, Y35A_WCNSS_W3_BAD_REQUEST);
    }
    sm->state = Y35A_WCNSS_W3_STATE_PIL_SSR_READY;
    sm->holds++;
    return Y35A_WCNSS_W3_HARDWARE_HOLD;
}

static inline y35a_wcnss_w3_status_t y35a_wcnss_w3_step_dxe_ring_sized(
    y35a_wcnss_w3_sm_t *sm, int gate_open,
    uint32_t tx_low_cap, uint32_t tx_high_cap,
    uint32_t rx_low_cap, uint32_t rx_high_cap)
{
    y35a_wcnss_w3_status_t result;
    if (y35a_wcnss_w3_priv_prologue(sm, gate_open, Y35A_WCNSS_W3_STATE_PIL_SSR_READY, &result))
        return result;
    if (!y35a_wcnss_w3_is_pow2(tx_low_cap) || tx_low_cap < Y35A_WCNSS_W3_DXE_TX_LOW_MIN ||
        !y35a_wcnss_w3_is_pow2(tx_high_cap) || tx_high_cap < Y35A_WCNSS_W3_DXE_TX_HIGH_MIN ||
        !y35a_wcnss_w3_is_pow2(rx_low_cap) || rx_low_cap < Y35A_WCNSS_W3_DXE_RX_LOW_MIN ||
        !y35a_wcnss_w3_is_pow2(rx_high_cap) || rx_high_cap < Y35A_WCNSS_W3_DXE_RX_HIGH_MIN) {
        return y35a_wcnss_w3_priv_fault(sm, Y35A_WCNSS_W3_BAD_REQUEST);
    }
    sm->state = Y35A_WCNSS_W3_STATE_DXE_RING_SIZED;
    sm->holds++;
    return Y35A_WCNSS_W3_HARDWARE_HOLD;
}

static inline y35a_wcnss_w3_status_t y35a_wcnss_w3_step_dxe_ring_armed(
    y35a_wcnss_w3_sm_t *sm, int gate_open, int descriptors_zeroed)
{
    y35a_wcnss_w3_status_t result;
    if (y35a_wcnss_w3_priv_prologue(sm, gate_open, Y35A_WCNSS_W3_STATE_DXE_RING_SIZED, &result))
        return result;
    if (!descriptors_zeroed) {
        return y35a_wcnss_w3_priv_fault(sm, Y35A_WCNSS_W3_BAD_REQUEST);
    }
    sm->state = Y35A_WCNSS_W3_STATE_DXE_RING_ARMED;
    sm->holds++;
    return Y35A_WCNSS_W3_HARDWARE_HOLD;
}

static inline y35a_wcnss_w3_status_t y35a_wcnss_w3_step_smd_opening(
    y35a_wcnss_w3_sm_t *sm, int gate_open, uint32_t edge)
{
    y35a_wcnss_w3_status_t result;
    if (y35a_wcnss_w3_priv_prologue(sm, gate_open, Y35A_WCNSS_W3_STATE_DXE_RING_ARMED, &result))
        return result;
    if (edge != Y35A_WCNSS_W3_SMD_EDGE) {
        return y35a_wcnss_w3_priv_fault(sm, Y35A_WCNSS_W3_BAD_REQUEST);
    }
    sm->state = Y35A_WCNSS_W3_STATE_SMD_OPENING;
    sm->holds++;
    return Y35A_WCNSS_W3_HARDWARE_HOLD;
}

static inline y35a_wcnss_w3_status_t y35a_wcnss_w3_step_smd_opened(
    y35a_wcnss_w3_sm_t *sm, int gate_open)
{
    y35a_wcnss_w3_status_t result;
    if (y35a_wcnss_w3_priv_prologue(sm, gate_open, Y35A_WCNSS_W3_STATE_SMD_OPENING, &result))
        return result;
    sm->state = Y35A_WCNSS_W3_STATE_SMD_OPENED;
    sm->holds++;
    return Y35A_WCNSS_W3_HARDWARE_HOLD;
}

static inline y35a_wcnss_w3_status_t y35a_wcnss_w3_step_wifi_ready(
    y35a_wcnss_w3_sm_t *sm, int gate_open)
{
    y35a_wcnss_w3_status_t result;
    if (y35a_wcnss_w3_priv_prologue(sm, gate_open, Y35A_WCNSS_W3_STATE_SMD_OPENED, &result))
        return result;
    sm->state = Y35A_WCNSS_W3_STATE_WIFI_READY;
    sm->holds++;
    return Y35A_WCNSS_W3_HARDWARE_HOLD;
}

#ifdef __cplusplus
}
#endif

#endif /* Y35A_WCNSS_WIFI_STAGE3_SM_V1_H */
