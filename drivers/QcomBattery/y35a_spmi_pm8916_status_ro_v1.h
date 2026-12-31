/*
 * y35a_spmi_pm8916_status_ro_v1.h
 *
 * Strictly READ-ONLY status probe for PM8916 LDO rails l4-l7 on the SPMI
 * bus (SID=1), per AWS-goal4-pm8916-l4-l7-spmi-regs.md and
 * AWS-goal4-vdd-bringup-order.md.
 *
 * Scope: identity (TYPE/SUBTYPE), ENABLE_CTL bit7, and raw INT_RT_STS.
 * The INT_RT_STS byte is returned RAW and UNINTERPRETED: the exact
 * VREG_OK bit position is UNVERIFIED in source docs, so no bit mask or
 * accessor for it is defined here. Do not add one until verified.
 *
 * This header defines no write path of any kind: only a read callback
 * type exists (y35a_spmi_read_fn). There is intentionally no write
 * callback typedef and no function in this file issues a write.
 *
 * Pure header, C11 / C++14 compatible, no STL, no dynamic allocation,
 * no globals with internal state (all state lives in caller-owned
 * structs passed by pointer).
 */
#ifndef Y35A_SPMI_PM8916_STATUS_RO_V1_H
#define Y35A_SPMI_PM8916_STATUS_RO_V1_H

#include <stddef.h>
#include <stdint.h>

#ifdef __cplusplus
extern "C" {
#endif

/* SPMI slave id for pm8916@1 (qcom,pm8916@1 reg=(1)); same SID for l4-l7. */
#define Y35A_PM8916_SID ((uint8_t)1)

/* Per-rail SPMI peripheral base offsets (regulator@NNNN), verified via
 * direct FDT parse of w56-dt-blob.bin. */
#define Y35A_PM8916_L4_BASE ((uint16_t)0x4300)
#define Y35A_PM8916_L5_BASE ((uint16_t)0x4400)
#define Y35A_PM8916_L6_BASE ((uint16_t)0x4500)
#define Y35A_PM8916_L7_BASE ((uint16_t)0x4600)

/* Common PM8916 LDO register map offsets from base (qcom_spmi-regulator.c,
 * confirmed via kernel source). All reads only; ENABLE_CTL is read here
 * purely to check the EN bit, never written. */
#define Y35A_PM8916_REG_TYPE_OFF ((uint16_t)0x04)        /* identity: TYPE */
#define Y35A_PM8916_REG_SUBTYPE_OFF ((uint16_t)0x05)     /* identity: SUBTYPE */
#define Y35A_PM8916_REG_ENABLE_CTL_OFF ((uint16_t)0x46)  /* bit7 = EN, read-only check */
#define Y35A_PM8916_ENABLE_CTL_EN_BIT ((uint8_t)0x80)    /* bit7 */
#define Y35A_PM8916_REG_INT_RT_STS_OFF ((uint16_t)0x10)  /* raw only; VREG_OK bit UNVERIFIED */

/*
 * Strictly read-only single-byte SPMI register read callback.
 * Implementations MUST NOT perform any write or other side-effecting
 * SPMI transaction. Return 0 on success, any nonzero value on failure.
 * There is deliberately no corresponding write callback type in this file.
 */
typedef int (*y35a_spmi_read_fn)(void *ctx, uint8_t sid, uint16_t addr, uint8_t *out_byte);

/* Raw per-rail status snapshot. All fields are raw register bytes except
 * `ok`. No bit of int_rt_sts is decoded: callers must not assume meaning
 * for it beyond what is documented as verified (none, currently). */
typedef struct {
    uint16_t base;
    uint8_t type;        /* base+0x04, raw */
    uint8_t subtype;     /* base+0x05, raw */
    uint8_t enable_ctl;  /* base+0x46, raw; see Y35A_PM8916_ENABLE_CTL_EN_BIT for bit7 */
    uint8_t int_rt_sts;  /* base+0x10, raw; bit layout incl. VREG_OK is UNVERIFIED */
    int ok;              /* 1 if all 4 reads below succeeded, 0 otherwise */
} y35a_pm8916_rail_status_t;

/* Reads TYPE, SUBTYPE, ENABLE_CTL, INT_RT_STS for one rail base, via
 * read_fn only. Performs no writes. Returns 0 on success (out->ok set to
 * 1), or -1 on bad arguments / first failing read (out->ok left at 0). */
static inline int y35a_pm8916_read_rail_status(
    y35a_spmi_read_fn read_fn,
    void *ctx,
    uint16_t base,
    y35a_pm8916_rail_status_t *out)
{
    if (read_fn == NULL || out == NULL) {
        return -1;
    }

    out->base = base;
    out->type = 0;
    out->subtype = 0;
    out->enable_ctl = 0;
    out->int_rt_sts = 0;
    out->ok = 0;

    if (read_fn(ctx, Y35A_PM8916_SID, (uint16_t)(base + Y35A_PM8916_REG_TYPE_OFF), &out->type) != 0) {
        return -1;
    }
    if (read_fn(ctx, Y35A_PM8916_SID, (uint16_t)(base + Y35A_PM8916_REG_SUBTYPE_OFF), &out->subtype) != 0) {
        return -1;
    }
    if (read_fn(ctx, Y35A_PM8916_SID, (uint16_t)(base + Y35A_PM8916_REG_ENABLE_CTL_OFF), &out->enable_ctl) != 0) {
        return -1;
    }
    if (read_fn(ctx, Y35A_PM8916_SID, (uint16_t)(base + Y35A_PM8916_REG_INT_RT_STS_OFF), &out->int_rt_sts) != 0) {
        return -1;
    }

    out->ok = 1;
    return 0;
}

/* bit7 of ENABLE_CTL, the only bit documented as verified in this map. */
static inline int y35a_pm8916_enable_ctl_en(uint8_t enable_ctl_raw)
{
    return (enable_ctl_raw & Y35A_PM8916_ENABLE_CTL_EN_BIT) != 0;
}

static inline int y35a_pm8916_read_l4(y35a_spmi_read_fn read_fn, void *ctx, y35a_pm8916_rail_status_t *out)
{
    return y35a_pm8916_read_rail_status(read_fn, ctx, Y35A_PM8916_L4_BASE, out);
}

static inline int y35a_pm8916_read_l5(y35a_spmi_read_fn read_fn, void *ctx, y35a_pm8916_rail_status_t *out)
{
    return y35a_pm8916_read_rail_status(read_fn, ctx, Y35A_PM8916_L5_BASE, out);
}

static inline int y35a_pm8916_read_l6(y35a_spmi_read_fn read_fn, void *ctx, y35a_pm8916_rail_status_t *out)
{
    return y35a_pm8916_read_rail_status(read_fn, ctx, Y35A_PM8916_L6_BASE, out);
}

static inline int y35a_pm8916_read_l7(y35a_spmi_read_fn read_fn, void *ctx, y35a_pm8916_rail_status_t *out)
{
    return y35a_pm8916_read_rail_status(read_fn, ctx, Y35A_PM8916_L7_BASE, out);
}

#ifdef __cplusplus
} /* extern "C" */
#endif

#endif /* Y35A_SPMI_PM8916_STATUS_RO_V1_H */
