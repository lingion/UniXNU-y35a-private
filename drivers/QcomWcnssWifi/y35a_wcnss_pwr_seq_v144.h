/*
 * y35a_wcnss_pwr_seq_v144.h
 *
 * WCNSS (pronto + iris) power-up and power-down sequencer, Y35A v144.
 *
 * Gate: Y35A_WCNSS_PWR_SEQ_ENABLE defaults to 0. While it is 0, run and
 * teardown return Y35A_WCNSS_PWR_ERR_DISABLED and invoke no callback.
 *
 * Zero direct MMIO: this header never dereferences a register address. Every
 * register, rail, clock, power-domain and PAS action is a callback supplied by
 * the caller through y35a_wcnss_pwr_ops_t.
 *
 * No floating point, no heap, no mutable file-scope state. The caller owns the
 * y35a_wcnss_pwr_seq_t object.
 *
 * Fail-closed rail gate: voltage rails reject min_uv == 0 or max_uv < min_uv.
 * Y35A_WCNSS_RAIL_VDDCX (8916_s1_corner) carries an ordinal corner level
 * [1, 7] in min_uv/max_uv (NOT microvolts; AGY-H46 B9 fix) and rejects 0,
 * values above 7, or inverted ranges.
 * PM8916 L13 (3.075 V) is NOT a WCNSS/BT rail (USB_HSUSB_3P3 + WCD_MICBIAS
 * only); never bind or pass L13 into this sequencer.
 *
 * Failure path: any failing step, and a fatal SMP2P state during the ready wait,
 * triggers y35a_wcnss_pwr_seq_teardown in reverse bring-up order. A step counts
 * as on before its callback runs, so a failed step is still torn down.
 *
 * Register constants follow drivers/remoteproc/qcom_wcnss.c for the pronto-v2
 * data set (pmu_offset 0x1004, spare_offset 0x1088). Applying them to the v144
 * device is UNVERIFIED until a device-side register dump confirms it.
 */

#ifndef Y35A_WCNSS_PWR_SEQ_V144_H
#define Y35A_WCNSS_PWR_SEQ_V144_H

#include <stddef.h>
#include <stdint.h>

#ifndef Y35A_WCNSS_PWR_SEQ_ENABLE
#define Y35A_WCNSS_PWR_SEQ_ENABLE 0
#endif

#define Y35A_WCNSS_PWR_ERR_DISABLED (-5280)
#define Y35A_WCNSS_PWR_ERR_NULL_OPS (-5281)
#define Y35A_WCNSS_PWR_ERR_ORDER (-5282)
#define Y35A_WCNSS_PWR_ERR_RAIL_UNRESOLVED (-5283)
#define Y35A_WCNSS_PWR_ERR_POWER_ENABLE (-5284)
#define Y35A_WCNSS_PWR_ERR_XO_PMU (-5285)
#define Y35A_WCNSS_PWR_ERR_PAS_AUTH (-5286)
#define Y35A_WCNSS_PWR_ERR_READY_TIMEOUT (-5287)
#define Y35A_WCNSS_PWR_ERR_FATAL (-5288)
#define Y35A_WCNSS_PWR_ERR_TEARDOWN (-5289)

#define Y35A_WCNSS_PD_CX 0u
#define Y35A_WCNSS_PD_MX 1u
#define Y35A_WCNSS_PD_COUNT 2u

/* DTB10 rail mapping (PM8916):
 *   VDDCX=8916_s1_corner (ordinal 1..7, NOT uV), VDDMX=8916_l3,
 *   VDDPX/IRIS_VDDXO=8916_l7, IRIS_VDDRFA=8916_s3, IRIS_VDDPA=8916_l9,
 *   IRIS_VDDDIG=8916_l5. 8916_l13 is NOT a WCNSS/BT rail (USB/WCD only). */
#define Y35A_WCNSS_RAIL_VDDCX 1u
#define Y35A_WCNSS_RAIL_VDDMX 2u
#define Y35A_WCNSS_RAIL_VDDPX 3u
#define Y35A_WCNSS_RAIL_IRIS_VDDXO 4u
#define Y35A_WCNSS_RAIL_IRIS_VDDRFA 5u
#define Y35A_WCNSS_RAIL_IRIS_VDDPA 6u
#define Y35A_WCNSS_RAIL_IRIS_VDDDIG 7u

#define Y35A_WCNSS_S1_CORNER_MIN 1u
#define Y35A_WCNSS_S1_CORNER_MAX 7u

#define Y35A_WCNSS_PMU_PHYS_BASE 0x0A21B000u
#define Y35A_WCNSS_PMU_CFG_OFF 0x1004u
#define Y35A_WCNSS_PMU_SPARE_OFF 0x1088u
#define Y35A_WCNSS_PRONTO_CCU_PHYS_BASE 0x0A204000u
#define Y35A_WCNSS_PRONTO_CCU_IRQ_SEL_OFF 0x10DCu
#define Y35A_WCNSS_PRONTO_CCU_IRQ_SEL_ADDR 0x0A2050DCu
#define Y35A_WCNSS_PRONTO_CCU_DXE_INT_SEL_PRONTO 0x00000000u /* UNVERIFIED_ON_PD1502: confirm via RO dump */
#define Y35A_WCNSS_PMU_IRIS_XO_CFG (1u << 3)
#define Y35A_WCNSS_PMU_IRIS_XO_EN (1u << 4)
#define Y35A_WCNSS_PMU_GC_BUS_MUX_SEL_TOP (1u << 5)
#define Y35A_WCNSS_PMU_IRIS_XO_CFG_STS (1u << 6)
#define Y35A_WCNSS_PMU_IRIS_RESET (1u << 7)
#define Y35A_WCNSS_PMU_IRIS_RESET_STS (1u << 8)
#define Y35A_WCNSS_PMU_XO_MODE_MASK (3u << 1)
#define Y35A_WCNSS_PMU_XO_MODE_19P2 (0u << 1)
#define Y35A_WCNSS_PMU_XO_MODE_48 (3u << 1)
#define Y35A_WCNSS_PMU_CFG_MOD_MASK \
    (Y35A_WCNSS_PMU_XO_MODE_MASK | Y35A_WCNSS_PMU_IRIS_XO_CFG | \
     Y35A_WCNSS_PMU_IRIS_XO_EN | Y35A_WCNSS_PMU_GC_BUS_MUX_SEL_TOP | \
     Y35A_WCNSS_PMU_IRIS_RESET)

#ifdef __cplusplus
#define Y35A_WCNSS_PWR_ASSERT(c, m) static_assert((c), m)
#else
#define Y35A_WCNSS_PWR_ASSERT(c, m) _Static_assert((c), m)
#endif
Y35A_WCNSS_PWR_ASSERT(Y35A_WCNSS_PRONTO_CCU_PHYS_BASE + Y35A_WCNSS_PRONTO_CCU_IRQ_SEL_OFF == Y35A_WCNSS_PRONTO_CCU_IRQ_SEL_ADDR,
                      "pronto_ccu_irq_sel_addr_mismatch");
#define Y35A_WCNSS_SPARE_NVBIN_DLND (1u << 25)
#define Y35A_WCNSS_PAS_ID 6u
#define Y35A_WCNSS_PMU_POLL_MAX 5000u
#define Y35A_WCNSS_XO_SETTLE_MS 20u
#define Y35A_WCNSS_READY_MAX_POLLS 5000u
#define Y35A_WCNSS_READY_POLL_US 1000u
#define Y35A_WCNSS_SMP2P_PENDING 0
#define Y35A_WCNSS_SMP2P_READY 1
#define Y35A_WCNSS_SMP2P_FATAL 2

typedef struct y35a_wcnss_rail {
    uint32_t id;
    uint32_t min_uv;
    uint32_t max_uv;
    uint32_t load_ua;
} y35a_wcnss_rail_t;

typedef struct y35a_wcnss_pwr_ops {
    int (*pd_enter)(void *ctx, uint32_t pd);
    int (*pd_exit)(void *ctx, uint32_t pd);
    int (*rail_enable)(void *ctx, uint32_t rail_id, uint32_t min_uv, uint32_t max_uv, uint32_t load_ua);
    int (*rail_disable)(void *ctx, uint32_t rail_id);
    /* AGY-H3-05: return 0 to allow rail_disable, nonzero to refuse. NULL refuses (fail-closed). */
    int (*rail_off_allowed)(void *ctx, uint32_t rail_id);
    int (*xo_enable)(void *ctx);
    int (*xo_disable)(void *ctx);
    /* AGY-H3-05: mandatory read callback so PMU_CFG preserves reserved/TZ bits via RMW. */
    int (*pmu_read)(void *ctx, uint32_t offset, uint32_t *value);
    int (*pmu_write)(void *ctx, uint32_t offset, uint32_t value);
    int (*pmu_wait_clear)(void *ctx, uint32_t offset, uint32_t mask, uint32_t max_polls);
    /* AGY-H3-05: programs PRONTO_CCU_IRQ_SEL (0x0a2050dc) when pronto_v2_mode == 1. */
    int (*ccu_write)(void *ctx, uint32_t phys_addr, uint32_t value);
    int (*spare_set)(void *ctx, uint32_t offset, uint32_t bits);
    int (*delay_ms)(void *ctx, uint32_t ms);
    int (*delay_us)(void *ctx, uint32_t us);
    int (*pas_auth_reset)(void *ctx, uint32_t pas_id);
    int (*pas_shutdown)(void *ctx, uint32_t pas_id);
    int (*smp2p_state)(void *ctx);
} y35a_wcnss_pwr_ops_t;

typedef struct y35a_wcnss_pwr_seq {
    const y35a_wcnss_pwr_ops_t *ops;
    void *ctx;
    const y35a_wcnss_rail_t *rails;
    size_t rail_count;
    uint32_t xo_mode_48;
    /* AGY-H3-05: stock DTB10 uses qcom,pil-tz-generic; keep pronto-v2 PMU/CCU gated at 0. */
    uint32_t pronto_v2_mode;
    size_t pds_on;
    size_t rails_on;
    uint32_t rails_disable_refused;
    uint8_t xo_on;
    uint8_t pas_on;
    uint8_t running;
} y35a_wcnss_pwr_seq_t;

static inline int y35a_wcnss_pwr_ops_complete(const y35a_wcnss_pwr_ops_t *ops)
{
    if (ops == NULL) {
        return 0;
    }
    return ops->pd_enter != NULL && ops->pd_exit != NULL &&
           ops->rail_enable != NULL && ops->rail_disable != NULL &&
           ops->rail_off_allowed != NULL &&
           ops->xo_enable != NULL && ops->xo_disable != NULL &&
           ops->pmu_read != NULL && ops->pmu_write != NULL &&
           ops->pmu_wait_clear != NULL && ops->ccu_write != NULL &&
           ops->spare_set != NULL && ops->delay_ms != NULL &&
           ops->delay_us != NULL && ops->pas_auth_reset != NULL &&
           ops->pas_shutdown != NULL && ops->smp2p_state != NULL;
}

/* Shared rails (CX, MX, L7, L5) are NEVER_DISABLE in shared_rail_guard v3.3. */
static inline int y35a_wcnss_pwr_rail_is_shared_always_on(uint32_t rail_id)
{
    return rail_id == Y35A_WCNSS_RAIL_VDDCX ||
           rail_id == Y35A_WCNSS_RAIL_VDDMX ||
           rail_id == Y35A_WCNSS_RAIL_VDDPX ||
           rail_id == Y35A_WCNSS_RAIL_IRIS_VDDXO ||
           rail_id == Y35A_WCNSS_RAIL_IRIS_VDDDIG;
}

/* 8916_s1_corner (VDDCX) uses ordinal corner levels 1..7, not microvolts. */
static inline int y35a_wcnss_pwr_rail_is_corner(uint32_t rail_id)
{
    return rail_id == Y35A_WCNSS_RAIL_VDDCX;
}

static inline int y35a_wcnss_pwr_rails_check(const y35a_wcnss_rail_t *rails, size_t rail_count)
{
    size_t idx;
    uint32_t seen_mask = 0u;

    if (rails == NULL || rail_count == 0u) {
        return Y35A_WCNSS_PWR_ERR_NULL_OPS;
    }
    for (idx = 0u; idx < rail_count; idx++) {
        uint32_t id = rails[idx].id;
        uint32_t bit;
        if (id < Y35A_WCNSS_RAIL_VDDCX || id > Y35A_WCNSS_RAIL_IRIS_VDDDIG) {
            return Y35A_WCNSS_PWR_ERR_RAIL_UNRESOLVED;
        }
        bit = 1u << id;
        if ((seen_mask & bit) != 0u) {
            return Y35A_WCNSS_PWR_ERR_ORDER;
        }
        seen_mask |= bit;
        if (y35a_wcnss_pwr_rail_is_corner(id)) {
            if (rails[idx].min_uv < Y35A_WCNSS_S1_CORNER_MIN ||
                rails[idx].max_uv > Y35A_WCNSS_S1_CORNER_MAX ||
                rails[idx].max_uv < rails[idx].min_uv) {
                return Y35A_WCNSS_PWR_ERR_RAIL_UNRESOLVED;
            }
        } else {
            if (rails[idx].min_uv == 0u || rails[idx].max_uv < rails[idx].min_uv) {
                return Y35A_WCNSS_PWR_ERR_RAIL_UNRESOLVED;
            }
        }
    }
    return 0;
}

static inline int y35a_wcnss_pwr_seq_teardown(y35a_wcnss_pwr_seq_t *seq)
{
    int failed = 0;

    if (!Y35A_WCNSS_PWR_SEQ_ENABLE) {
        return Y35A_WCNSS_PWR_ERR_DISABLED;
    }
    if (seq == NULL || !y35a_wcnss_pwr_ops_complete(seq->ops)) {
        return Y35A_WCNSS_PWR_ERR_NULL_OPS;
    }
    if (seq->pas_on != 0u) {
        seq->pas_on = 0u;
        if (seq->ops->pas_shutdown(seq->ctx, Y35A_WCNSS_PAS_ID) != 0) {
            failed = 1;
        }
    }
    if (seq->xo_on != 0u) {
        seq->xo_on = 0u;
        if (seq->ops->xo_disable(seq->ctx) != 0) {
            failed = 1;
        }
    }
    while (seq->rails_on > 0u) {
        uint32_t rail_id;
        seq->rails_on--;
        if (seq->rails == NULL || seq->rails_on >= seq->rail_count) {
            failed = 1;
            continue;
        }
        rail_id = seq->rails[seq->rails_on].id;
        if (y35a_wcnss_pwr_rail_is_shared_always_on(rail_id) ||
            seq->ops->rail_off_allowed == NULL ||
            seq->ops->rail_off_allowed(seq->ctx, rail_id) != 0) {
            seq->rails_disable_refused++;
            continue;
        }
        if (seq->ops->rail_disable(seq->ctx, rail_id) != 0) {
            failed = 1;
        }
    }
    while (seq->pds_on > 0u) {
        seq->pds_on--;
        if (seq->ops->pd_exit(seq->ctx, (uint32_t)seq->pds_on) != 0) {
            failed = 1;
        }
    }
    seq->running = 0u;
    return (failed != 0) ? Y35A_WCNSS_PWR_ERR_TEARDOWN : 0;
}

static inline int y35a_wcnss_pwr_seq_fail(y35a_wcnss_pwr_seq_t *seq, int code)
{
    (void)y35a_wcnss_pwr_seq_teardown(seq);
    return code;
}

static inline int y35a_wcnss_pwr_seq_pmu_config(const y35a_wcnss_pwr_seq_t *seq)
{
    const y35a_wcnss_pwr_ops_t *ops = seq->ops;
    void *ctx = seq->ctx;
    uint32_t cur = 0u;
    uint32_t base;
    uint32_t val;

    /* AGY-H3-05 / AGY-H46 B9: refuse pronto-v2 PMU/spare/CCU writes unless
     * explicitly enabled for a pronto-v2 target. */
    if (seq->pronto_v2_mode != 1u) {
        return Y35A_WCNSS_PWR_ERR_XO_PMU;
    }
    if (ops->spare_set(ctx, Y35A_WCNSS_PMU_SPARE_OFF, Y35A_WCNSS_SPARE_NVBIN_DLND) != 0) {
        return Y35A_WCNSS_PWR_ERR_XO_PMU;
    }
    /* Read-modify-write: never blindly write 0u to PMU_CFG (0x0a21c004). */
    if (ops->pmu_read(ctx, Y35A_WCNSS_PMU_CFG_OFF, &cur) != 0) {
        return Y35A_WCNSS_PWR_ERR_XO_PMU;
    }
    base = cur & ~Y35A_WCNSS_PMU_CFG_MOD_MASK;
    val = base | Y35A_WCNSS_PMU_GC_BUS_MUX_SEL_TOP | Y35A_WCNSS_PMU_IRIS_XO_EN;
    if (ops->pmu_write(ctx, Y35A_WCNSS_PMU_CFG_OFF, val) != 0) {
        return Y35A_WCNSS_PWR_ERR_XO_PMU;
    }
    val &= ~Y35A_WCNSS_PMU_XO_MODE_MASK;
    val |= (seq->xo_mode_48 != 0u) ? Y35A_WCNSS_PMU_XO_MODE_48 : Y35A_WCNSS_PMU_XO_MODE_19P2;
    if (ops->pmu_write(ctx, Y35A_WCNSS_PMU_CFG_OFF, val) != 0) {
        return Y35A_WCNSS_PWR_ERR_XO_PMU;
    }
    val |= Y35A_WCNSS_PMU_IRIS_RESET;
    if (ops->pmu_write(ctx, Y35A_WCNSS_PMU_CFG_OFF, val) != 0) {
        return Y35A_WCNSS_PWR_ERR_XO_PMU;
    }
    if (ops->pmu_wait_clear(ctx, Y35A_WCNSS_PMU_CFG_OFF, Y35A_WCNSS_PMU_IRIS_RESET_STS, Y35A_WCNSS_PMU_POLL_MAX) != 0) {
        return Y35A_WCNSS_PWR_ERR_XO_PMU;
    }
    val &= ~Y35A_WCNSS_PMU_IRIS_RESET;
    if (ops->pmu_write(ctx, Y35A_WCNSS_PMU_CFG_OFF, val) != 0) {
        return Y35A_WCNSS_PWR_ERR_XO_PMU;
    }
    val |= Y35A_WCNSS_PMU_IRIS_XO_CFG;
    if (ops->pmu_write(ctx, Y35A_WCNSS_PMU_CFG_OFF, val) != 0) {
        return Y35A_WCNSS_PWR_ERR_XO_PMU;
    }
    if (ops->pmu_wait_clear(ctx, Y35A_WCNSS_PMU_CFG_OFF, Y35A_WCNSS_PMU_IRIS_XO_CFG_STS, Y35A_WCNSS_PMU_POLL_MAX) != 0) {
        return Y35A_WCNSS_PWR_ERR_XO_PMU;
    }
    val &= ~(Y35A_WCNSS_PMU_GC_BUS_MUX_SEL_TOP | Y35A_WCNSS_PMU_IRIS_XO_CFG);
    if (ops->pmu_write(ctx, Y35A_WCNSS_PMU_CFG_OFF, val) != 0) {
        return Y35A_WCNSS_PWR_ERR_XO_PMU;
    }
    if (ops->ccu_write(ctx, Y35A_WCNSS_PRONTO_CCU_IRQ_SEL_ADDR,
                       Y35A_WCNSS_PRONTO_CCU_DXE_INT_SEL_PRONTO) != 0) {
        return Y35A_WCNSS_PWR_ERR_XO_PMU;
    }
    if (ops->delay_ms(ctx, Y35A_WCNSS_XO_SETTLE_MS) != 0) {
        return Y35A_WCNSS_PWR_ERR_XO_PMU;
    }
    return 0;
}

static inline int y35a_wcnss_pwr_seq_wait_ready(const y35a_wcnss_pwr_seq_t *seq)
{
    uint32_t poll;
    int state;

    for (poll = 0u; poll < Y35A_WCNSS_READY_MAX_POLLS; poll++) {
        state = seq->ops->smp2p_state(seq->ctx);
        if (state == Y35A_WCNSS_SMP2P_FATAL) {
            return Y35A_WCNSS_PWR_ERR_FATAL;
        }
        if (state == Y35A_WCNSS_SMP2P_READY) {
            return 0;
        }
        if (seq->ops->delay_us(seq->ctx, Y35A_WCNSS_READY_POLL_US) != 0) {
            return Y35A_WCNSS_PWR_ERR_READY_TIMEOUT;
        }
    }
    return Y35A_WCNSS_PWR_ERR_READY_TIMEOUT;
}

static inline int y35a_wcnss_pwr_seq_run(y35a_wcnss_pwr_seq_t *seq)
{
    size_t idx;
    uint32_t pd;
    int ret;

    if (!Y35A_WCNSS_PWR_SEQ_ENABLE) {
        return Y35A_WCNSS_PWR_ERR_DISABLED;
    }
    if (seq == NULL || !y35a_wcnss_pwr_ops_complete(seq->ops)) {
        return Y35A_WCNSS_PWR_ERR_NULL_OPS;
    }
    if (seq->running != 0u) {
        return Y35A_WCNSS_PWR_ERR_ORDER;
    }
    ret = y35a_wcnss_pwr_rails_check(seq->rails, seq->rail_count);
    if (ret != 0) {
        return ret;
    }
    seq->running = 1u;

    for (pd = 0u; pd < Y35A_WCNSS_PD_COUNT; pd++) {
        seq->pds_on++;
        if (seq->ops->pd_enter(seq->ctx, pd) != 0) {
            return y35a_wcnss_pwr_seq_fail(seq, Y35A_WCNSS_PWR_ERR_POWER_ENABLE);
        }
    }

    for (idx = 0u; idx < seq->rail_count; idx++) {
        seq->rails_on++;
        if (seq->ops->rail_enable(seq->ctx, seq->rails[idx].id, seq->rails[idx].min_uv,
                                  seq->rails[idx].max_uv, seq->rails[idx].load_ua) != 0) {
            return y35a_wcnss_pwr_seq_fail(seq, Y35A_WCNSS_PWR_ERR_POWER_ENABLE);
        }
    }

    seq->xo_on = 1u;
    if (seq->ops->xo_enable(seq->ctx) != 0) {
        return y35a_wcnss_pwr_seq_fail(seq, Y35A_WCNSS_PWR_ERR_XO_PMU);
    }
    ret = y35a_wcnss_pwr_seq_pmu_config(seq);
    if (ret != 0) {
        return y35a_wcnss_pwr_seq_fail(seq, ret);
    }

    seq->pas_on = 1u;
    if (seq->ops->pas_auth_reset(seq->ctx, Y35A_WCNSS_PAS_ID) != 0) {
        return y35a_wcnss_pwr_seq_fail(seq, Y35A_WCNSS_PWR_ERR_PAS_AUTH);
    }
    ret = y35a_wcnss_pwr_seq_wait_ready(seq);
    if (ret != 0) {
        return y35a_wcnss_pwr_seq_fail(seq, ret);
    }
    return 0;
}

#endif
