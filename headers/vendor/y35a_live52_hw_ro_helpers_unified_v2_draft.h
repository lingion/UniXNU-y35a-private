/* y35a_live52_hw_ro_helpers_unified_v2_draft.h
 *
 * DRAFT. NO_GO_UNVERIFIED_ON_SILICON. hardware_verified = 0.
 * Host fake-provider verification only. Not linked into any device image.
 *
 * Integration pack for the live-52 read-only providers. It unifies the
 * whitelisted I2C, SPMI, VADC and MMIO slots with the provider bind surface
 * y35a_live52_ro_bind_ctx_t (y35a_live52_ro_bind_adapter_v144.h). The slot
 * ABI matches the bind callback types, so a bind ctx is wired by assignment:
 *     b.i2c_read = y35a_live52_hw_ro_u2_i2c_slot;  b.i2c_ctx = &i2c;
 * No write primitive, no heap, no floating point, no mutable static storage.
 *
 * Double gate. Both must be open before any raw provider is called:
 *   compile gate  Y35A_LIVE52_HW_RO_U2_ENABLE (default 0, only 0 or 1)
 *   runtime gate  y35a_live52_hw_ro_u2_gate_t.armed == 1
 * A closed gate returns Y35A_LIVE52_HW_RO_U2_ERR_GATED and calls no provider.
 *
 * Closed whitelists:
 *   I2C   bus 4 (QUP4 base 0x078b8000), addr7 0x57, reg {0x39, 0x3D, 0x3E}.
 *         reg 0x3F only when Y35A_LIVE52_HW_RO_U2_ALLOW_UNVERIFIED_3F is 1.
 *         Its meaning is UNVERIFIED_ON_PD1502, and the p4 sampler rejects it.
 *   SPMI  opcode 1 (EXT_READL) only. The slot fixes the opcode.
 *   VADC  chan {0x06 VBAT_SNS, 0x09 REF_625MV, 0x0A REF_1250MV, 0x31 BATT_ID}.
 *         0x1F is the wrong p4 constant and is refused.
 *   MMIO  four read addresses only:
 *         0x01026004 GPIO38 IN_OUT, 0x01009004 GPIO9 IN_OUT (PD1502 UNVERIFIED),
 *         0x078b8030 QUP4 hw_version, 0x078ba030 QUP6 hw_version (log-only).
 *
 * raw16 contract: a provider value is published only when the provider
 * returns 0. On any provider failure the caller gets 0 and
 * Y35A_LIVE52_HW_RO_U2_ERR_RAW_FAILED, and the provider output is never
 * published. Callers must check the return code before using the value.
 *
 * Error codes -5730..-5738. -5739 is reserved and unused.
 */
#ifndef Y35A_LIVE52_HW_RO_HELPERS_UNIFIED_V2_DRAFT_H
#define Y35A_LIVE52_HW_RO_HELPERS_UNIFIED_V2_DRAFT_H

#include <stddef.h>
#include <stdint.h>

#ifndef Y35A_LIVE52_HW_RO_U2_ENABLE
#define Y35A_LIVE52_HW_RO_U2_ENABLE 0
#endif
#if Y35A_LIVE52_HW_RO_U2_ENABLE != 0 && Y35A_LIVE52_HW_RO_U2_ENABLE != 1
#error "Y35A_LIVE52_HW_RO_U2_ENABLE must be 0 or 1"
#endif

#ifndef Y35A_LIVE52_HW_RO_U2_ALLOW_UNVERIFIED_3F
#define Y35A_LIVE52_HW_RO_U2_ALLOW_UNVERIFIED_3F 0
#endif
#if Y35A_LIVE52_HW_RO_U2_ALLOW_UNVERIFIED_3F != 0 && Y35A_LIVE52_HW_RO_U2_ALLOW_UNVERIFIED_3F != 1
#error "Y35A_LIVE52_HW_RO_U2_ALLOW_UNVERIFIED_3F must be 0 or 1"
#endif

#define Y35A_LIVE52_HW_RO_U2_OK 0
#define Y35A_LIVE52_HW_RO_U2_ERR_GATED (-5730)
#define Y35A_LIVE52_HW_RO_U2_ERR_NULL_ARG (-5731)
#define Y35A_LIVE52_HW_RO_U2_ERR_I2C_TARGET_NOT_FIXED (-5732)
#define Y35A_LIVE52_HW_RO_U2_ERR_I2C_REG_NOT_WHITELISTED (-5733)
#define Y35A_LIVE52_HW_RO_U2_ERR_SPMI_OPCODE_NOT_READ (-5734)
#define Y35A_LIVE52_HW_RO_U2_ERR_VADC_CHAN_NOT_WHITELISTED (-5735)
#define Y35A_LIVE52_HW_RO_U2_ERR_MMIO_ADDR_NOT_WHITELISTED (-5736)
#define Y35A_LIVE52_HW_RO_U2_ERR_NO_PROVIDER (-5737)
#define Y35A_LIVE52_HW_RO_U2_ERR_RAW_FAILED (-5738)

#define Y35A_LIVE52_HW_RO_U2_SMB_BUS 4u
#define Y35A_LIVE52_HW_RO_U2_SMB_ADDR7 0x57u
#define Y35A_LIVE52_HW_RO_U2_SPMI_OP_EXT_READL 1u
#define Y35A_LIVE52_HW_RO_U2_QUP4_BASE 0x078b8000u
#define Y35A_LIVE52_HW_RO_U2_QUP6_BASE 0x078ba000u
#define Y35A_LIVE52_HW_RO_U2_QUP_HW_VERSION_OFF 0x030u
#define Y35A_LIVE52_HW_RO_U2_TLMM_WINDOW 0x01000000u
#define Y35A_LIVE52_HW_RO_U2_TLMM_STRIDE 0x1000u
#define Y35A_LIVE52_HW_RO_U2_TLMM_IN_OUT_OFF 0x04u
#define Y35A_LIVE52_HW_RO_U2_GPIO_TF_CD 38u
#define Y35A_LIVE52_HW_RO_U2_GPIO_HPH_DET 9u
#define Y35A_LIVE52_HW_RO_U2_GPIO38_IN_OUT 0x01026004u
#define Y35A_LIVE52_HW_RO_U2_GPIO9_IN_OUT 0x01009004u
#define Y35A_LIVE52_HW_RO_U2_QUP4_HWVER 0x078b8030u
#define Y35A_LIVE52_HW_RO_U2_QUP6_HWVER 0x078ba030u
#define Y35A_LIVE52_HW_RO_U2_VADC_CHAN_VBAT_SNS 0x06u
#define Y35A_LIVE52_HW_RO_U2_VADC_CHAN_REF_625MV 0x09u
#define Y35A_LIVE52_HW_RO_U2_VADC_CHAN_REF_1250MV 0x0Au
#define Y35A_LIVE52_HW_RO_U2_VADC_CHAN_BATT_ID 0x31u

typedef struct y35a_live52_hw_ro_u2_gate {
    int armed;
} y35a_live52_hw_ro_u2_gate_t;

typedef int (*y35a_live52_hw_ro_u2_raw_i2c_fn)(void *ctx, uint8_t bus, uint8_t addr7, uint8_t reg, uint8_t *out_byte);
typedef int (*y35a_live52_hw_ro_u2_raw_spmi_fn)(void *ctx, uint8_t opcode, uint8_t sid, uint16_t addr, uint8_t *out_byte);
typedef int (*y35a_live52_hw_ro_u2_raw_vadc_fn)(void *ctx, uint8_t chan, uint16_t *out_code);
typedef int (*y35a_live52_hw_ro_u2_raw_mmio_fn)(void *ctx, uint32_t addr, uint32_t *out_value);

typedef struct y35a_live52_hw_ro_u2_i2c {
    const y35a_live52_hw_ro_u2_gate_t *gate;
    y35a_live52_hw_ro_u2_raw_i2c_fn raw;
    void *raw_ctx;
} y35a_live52_hw_ro_u2_i2c_t;

typedef struct y35a_live52_hw_ro_u2_spmi {
    const y35a_live52_hw_ro_u2_gate_t *gate;
    y35a_live52_hw_ro_u2_raw_spmi_fn raw;
    void *raw_ctx;
} y35a_live52_hw_ro_u2_spmi_t;

typedef struct y35a_live52_hw_ro_u2_vadc {
    const y35a_live52_hw_ro_u2_gate_t *gate;
    y35a_live52_hw_ro_u2_raw_vadc_fn raw;
    void *raw_ctx;
} y35a_live52_hw_ro_u2_vadc_t;

typedef struct y35a_live52_hw_ro_u2_mmio {
    const y35a_live52_hw_ro_u2_gate_t *gate;
    y35a_live52_hw_ro_u2_raw_mmio_fn raw;
    void *raw_ctx;
} y35a_live52_hw_ro_u2_mmio_t;

static inline int y35a_live52_hw_ro_u2_gate_open(const y35a_live52_hw_ro_u2_gate_t *gate)
{
#if Y35A_LIVE52_HW_RO_U2_ENABLE == 1
    return gate != NULL && gate->armed == 1;
#else
    (void)gate;
    return 0;
#endif
}

static inline int y35a_live52_hw_ro_u2_i2c_reg_ok(uint8_t reg)
{
    if (reg == 0x39u || reg == 0x3Du || reg == 0x3Eu) {
        return 1;
    }
#if Y35A_LIVE52_HW_RO_U2_ALLOW_UNVERIFIED_3F == 1
    if (reg == 0x3Fu) {
        return 1;
    }
#endif
    return 0;
}

static inline int y35a_live52_hw_ro_u2_vadc_chan_ok(uint8_t chan)
{
    return chan == 0x06u || chan == 0x09u || chan == 0x0Au || chan == 0x31u;
}

static inline int y35a_live52_hw_ro_u2_mmio_addr_ok(uint32_t addr)
{
    return addr == Y35A_LIVE52_HW_RO_U2_GPIO38_IN_OUT ||
           addr == Y35A_LIVE52_HW_RO_U2_GPIO9_IN_OUT ||
           addr == Y35A_LIVE52_HW_RO_U2_QUP4_HWVER ||
           addr == Y35A_LIVE52_HW_RO_U2_QUP6_HWVER;
}

static inline uint32_t y35a_live52_hw_ro_u2_qup_base(uint8_t bus_alias)
{
    if (bus_alias == 4u) {
        return Y35A_LIVE52_HW_RO_U2_QUP4_BASE;
    }
    if (bus_alias == 6u) {
        return Y35A_LIVE52_HW_RO_U2_QUP6_BASE;
    }
    return 0u;
}

static inline uint32_t y35a_live52_hw_ro_u2_qup_hw_version_addr(uint8_t bus_alias)
{
    uint32_t base = y35a_live52_hw_ro_u2_qup_base(bus_alias);
    return base == 0u ? 0u : base + Y35A_LIVE52_HW_RO_U2_QUP_HW_VERSION_OFF;
}

static inline uint32_t y35a_live52_hw_ro_u2_tlmm_in_out_addr(uint8_t gpio)
{
    if (gpio != (uint8_t)Y35A_LIVE52_HW_RO_U2_GPIO_TF_CD &&
        gpio != (uint8_t)Y35A_LIVE52_HW_RO_U2_GPIO_HPH_DET) {
        return 0u;
    }
    return Y35A_LIVE52_HW_RO_U2_TLMM_WINDOW +
           (uint32_t)gpio * Y35A_LIVE52_HW_RO_U2_TLMM_STRIDE +
           Y35A_LIVE52_HW_RO_U2_TLMM_IN_OUT_OFF;
}

static inline int y35a_live52_hw_ro_u2_i2c_slot(void *ctx, uint8_t bus_alias, uint8_t addr7, uint8_t reg, uint8_t *out_byte)
{
    const y35a_live52_hw_ro_u2_i2c_t *s = (const y35a_live52_hw_ro_u2_i2c_t *)ctx;
    uint8_t value = 0u;
    int rc;
    if (s == NULL || out_byte == NULL) {
        return Y35A_LIVE52_HW_RO_U2_ERR_NULL_ARG;
    }
    *out_byte = 0u;
    if (!y35a_live52_hw_ro_u2_gate_open(s->gate)) {
        return Y35A_LIVE52_HW_RO_U2_ERR_GATED;
    }
    if (bus_alias != (uint8_t)Y35A_LIVE52_HW_RO_U2_SMB_BUS || addr7 != (uint8_t)Y35A_LIVE52_HW_RO_U2_SMB_ADDR7) {
        return Y35A_LIVE52_HW_RO_U2_ERR_I2C_TARGET_NOT_FIXED;
    }
    if (!y35a_live52_hw_ro_u2_i2c_reg_ok(reg)) {
        return Y35A_LIVE52_HW_RO_U2_ERR_I2C_REG_NOT_WHITELISTED;
    }
    if (s->raw == NULL) {
        return Y35A_LIVE52_HW_RO_U2_ERR_NO_PROVIDER;
    }
    rc = s->raw(s->raw_ctx, bus_alias, addr7, reg, &value);
    if (rc != 0) {
        return Y35A_LIVE52_HW_RO_U2_ERR_RAW_FAILED;
    }
    *out_byte = value;
    return Y35A_LIVE52_HW_RO_U2_OK;
}

static inline int y35a_live52_hw_ro_u2_spmi_txn(const y35a_live52_hw_ro_u2_spmi_t *s, uint8_t opcode, uint8_t sid, uint16_t addr, uint8_t *out_byte)
{
    uint8_t value = 0u;
    int rc;
    if (s == NULL || out_byte == NULL) {
        return Y35A_LIVE52_HW_RO_U2_ERR_NULL_ARG;
    }
    *out_byte = 0u;
    if (!y35a_live52_hw_ro_u2_gate_open(s->gate)) {
        return Y35A_LIVE52_HW_RO_U2_ERR_GATED;
    }
    if (opcode != (uint8_t)Y35A_LIVE52_HW_RO_U2_SPMI_OP_EXT_READL) {
        return Y35A_LIVE52_HW_RO_U2_ERR_SPMI_OPCODE_NOT_READ;
    }
    if (s->raw == NULL) {
        return Y35A_LIVE52_HW_RO_U2_ERR_NO_PROVIDER;
    }
    rc = s->raw(s->raw_ctx, opcode, sid, addr, &value);
    if (rc != 0) {
        return Y35A_LIVE52_HW_RO_U2_ERR_RAW_FAILED;
    }
    *out_byte = value;
    return Y35A_LIVE52_HW_RO_U2_OK;
}

static inline int y35a_live52_hw_ro_u2_spmi_slot(void *ctx, uint8_t sid, uint16_t addr, uint8_t *out_byte)
{
    return y35a_live52_hw_ro_u2_spmi_txn((const y35a_live52_hw_ro_u2_spmi_t *)ctx,
                                         (uint8_t)Y35A_LIVE52_HW_RO_U2_SPMI_OP_EXT_READL,
                                         sid, addr, out_byte);
}

static inline int y35a_live52_hw_ro_u2_vadc_slot(void *ctx, uint8_t chan, uint16_t *out_code)
{
    const y35a_live52_hw_ro_u2_vadc_t *s = (const y35a_live52_hw_ro_u2_vadc_t *)ctx;
    uint16_t value = 0u;
    int rc;
    if (s == NULL || out_code == NULL) {
        return Y35A_LIVE52_HW_RO_U2_ERR_NULL_ARG;
    }
    *out_code = 0u;
    if (!y35a_live52_hw_ro_u2_gate_open(s->gate)) {
        return Y35A_LIVE52_HW_RO_U2_ERR_GATED;
    }
    if (!y35a_live52_hw_ro_u2_vadc_chan_ok(chan)) {
        return Y35A_LIVE52_HW_RO_U2_ERR_VADC_CHAN_NOT_WHITELISTED;
    }
    if (s->raw == NULL) {
        return Y35A_LIVE52_HW_RO_U2_ERR_NO_PROVIDER;
    }
    rc = s->raw(s->raw_ctx, chan, &value);
    if (rc != 0) {
        return Y35A_LIVE52_HW_RO_U2_ERR_RAW_FAILED;
    }
    *out_code = value;
    return Y35A_LIVE52_HW_RO_U2_OK;
}

static inline int y35a_live52_hw_ro_u2_mmio_slot(void *ctx, uint32_t addr, uint32_t *out_value)
{
    const y35a_live52_hw_ro_u2_mmio_t *s = (const y35a_live52_hw_ro_u2_mmio_t *)ctx;
    uint32_t value = 0u;
    int rc;
    if (s == NULL || out_value == NULL) {
        return Y35A_LIVE52_HW_RO_U2_ERR_NULL_ARG;
    }
    *out_value = 0u;
    if (!y35a_live52_hw_ro_u2_gate_open(s->gate)) {
        return Y35A_LIVE52_HW_RO_U2_ERR_GATED;
    }
    if (!y35a_live52_hw_ro_u2_mmio_addr_ok(addr)) {
        return Y35A_LIVE52_HW_RO_U2_ERR_MMIO_ADDR_NOT_WHITELISTED;
    }
    if (s->raw == NULL) {
        return Y35A_LIVE52_HW_RO_U2_ERR_NO_PROVIDER;
    }
    rc = s->raw(s->raw_ctx, addr, &value);
    if (rc != 0) {
        return Y35A_LIVE52_HW_RO_U2_ERR_RAW_FAILED;
    }
    *out_value = value;
    return Y35A_LIVE52_HW_RO_U2_OK;
}

#endif
