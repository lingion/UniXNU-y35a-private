/*
 * y35a_pm8916_battery_ro_v1.h
 *
 * PM8916 battery resource contract and callback-only raw fixture helpers.
 * Stock PD1502 DTB10 declares VM_BMS on SID0 at 0x4000, four separate LBC
 * pages on SID0, PON on SID0, and an external SMB358 on I2C address 0x57.
 *
 * Scope: identity (TYPE/SUBTYPE), raw fuel-gauge bytes (SOC estimate, voltage,
 * current, temperature), and LBC online/enable raw bits. Every decoded value
 * is a RAW register byte; no conversion formula or unit is applied. The
 * conversions are deliberately not encoded here: KIMITK-peripherals-m0-design.md
 * requires them to be fixed only after real device samples are collected.
 *
 * Address provenance: dtb10-stock.dts, SHA-256
 * 4b2a7fda53ab9b4a69aa3bf9c1247feb7f767b577612914b353f076b391a8714.
 * SID0 parent: 7036-7038; PON: 7049-7051; LBC pages: 7420-7439;
 * VM_BMS: 7478-7480; SMB358: 6918-6977; external-charger flags: 7416-7418.
 * These are verified file declarations, not runtime mapping/permission proof.
 * LDO/CODEC SID1 evidence does not apply to battery blocks. Every legacy
 * byte offset, identity expectation, conversion and status bit below is
 * still UNVERIFIED_ON_PD1502. Relocating a block does not verify its layout.
 * Raw helpers are retained for memory fixtures; production sampling must
 * satisfy the independent source contract below before invoking callbacks.
 *
 * This header defines no write path of any kind: the only callback type is
 * the read-only y35a_spmi_read_fn reused from y35a_spmi_pm8916_status_ro_v1.h.
 * There is deliberately no write callback typedef, no register-write function,
 * and no MMIO accessor in this file.
 *
 * Pure header, C11 / C++14 compatible, no STL, no dynamic allocation, no
 * globals with internal state (all state lives in caller-owned structs).
 */
#ifndef Y35A_PM8916_BATTERY_RO_V1_H
#define Y35A_PM8916_BATTERY_RO_V1_H

#include <stddef.h>
#include <stdint.h>

#include "y35a_spmi_pm8916_status_ro_v1.h"

#ifdef __cplusplus
extern "C" {
#endif

/* DTB10 resource declarations only. PPID = (SID << 8) | (base >> 8).
 * PPID is neither an APID nor a CPU physical address. No byte-read grant
 * follows from this table; in particular it does not authorize page scans. */
#define Y35A_PM8916_BATTERY_VM_BMS_SID ((uint8_t)0)
#define Y35A_PM8916_BATTERY_LBC_SID ((uint8_t)0)
#define Y35A_PM8916_BATTERY_PON_SID ((uint8_t)0)
#define Y35A_PM8916_BATTERY_SID Y35A_PM8916_BATTERY_VM_BMS_SID
#define Y35A_PM8916_BATTERY_VM_BMS_BASE ((uint16_t)0x4000)
#define Y35A_PM8916_BATTERY_LBC_CHGR_BASE ((uint16_t)0x1000)
#define Y35A_PM8916_BATTERY_LBC_BAT_IF_BASE ((uint16_t)0x1200)
#define Y35A_PM8916_BATTERY_LBC_USB_CHGPTH_BASE ((uint16_t)0x1300)
#define Y35A_PM8916_BATTERY_LBC_MISC_BASE ((uint16_t)0x1600)
#define Y35A_PM8916_BATTERY_PON_BASE ((uint16_t)0x0800)
/* Compatibility name means CHGR only, never the other three LBC pages. */
#define Y35A_PM8916_BATTERY_LBC_BASE Y35A_PM8916_BATTERY_LBC_CHGR_BASE
#define Y35A_PM8916_BATTERY_VM_BMS_PPID ((uint16_t)0x040)
#define Y35A_PM8916_BATTERY_LBC_CHGR_PPID ((uint16_t)0x010)
#define Y35A_PM8916_BATTERY_LBC_BAT_IF_PPID ((uint16_t)0x012)
#define Y35A_PM8916_BATTERY_LBC_USB_CHGPTH_PPID ((uint16_t)0x013)
#define Y35A_PM8916_BATTERY_LBC_MISC_PPID ((uint16_t)0x016)
#define Y35A_PM8916_BATTERY_PON_PPID ((uint16_t)0x008)

typedef struct {
    uint8_t sid;
    uint16_t base;
    uint16_t ppid;
} y35a_pm8916_battery_resource_t;

enum { Y35A_PM8916_BATTERY_RESOURCE_COUNT = 6 };

/* Metadata order: PON, VM_BMS, CHGR, BAT_IF, USB_CHGPTH, MISC. */
static inline int y35a_pm8916_battery_resource_at(
    size_t index, y35a_pm8916_battery_resource_t *out)
{
    static const y35a_pm8916_battery_resource_t resources[] = {
        {Y35A_PM8916_BATTERY_PON_SID, Y35A_PM8916_BATTERY_PON_BASE, Y35A_PM8916_BATTERY_PON_PPID},
        {Y35A_PM8916_BATTERY_VM_BMS_SID, Y35A_PM8916_BATTERY_VM_BMS_BASE, Y35A_PM8916_BATTERY_VM_BMS_PPID},
        {Y35A_PM8916_BATTERY_LBC_SID, Y35A_PM8916_BATTERY_LBC_CHGR_BASE, Y35A_PM8916_BATTERY_LBC_CHGR_PPID},
        {Y35A_PM8916_BATTERY_LBC_SID, Y35A_PM8916_BATTERY_LBC_BAT_IF_BASE, Y35A_PM8916_BATTERY_LBC_BAT_IF_PPID},
        {Y35A_PM8916_BATTERY_LBC_SID, Y35A_PM8916_BATTERY_LBC_USB_CHGPTH_BASE, Y35A_PM8916_BATTERY_LBC_USB_CHGPTH_PPID},
        {Y35A_PM8916_BATTERY_LBC_SID, Y35A_PM8916_BATTERY_LBC_MISC_BASE, Y35A_PM8916_BATTERY_LBC_MISC_PPID}
    };
    if (out == NULL || index >= Y35A_PM8916_BATTERY_RESOURCE_COUNT)
        return -1;
    *out = resources[index];
    return 0;
}

/* External charger identity is an I2C node, never a SPMI PPID. No SMB358
 * register addresses or masks are defined without matching driver evidence.
 * qcom,bms-psy-name="bms" is a declared dependency, not a verified reading.
 * ExternalConnected/AppleRawExternalConnected/ExternalChargeCapable require
 * verified external-input presence; IsCharging requires measured SMB358
 * charge activity; FullyCharged requires verified EOC and BMS semantics.
 * Battery presence, SOC, voltage, current and thermal protection each need
 * matched VM_BMS/VADC/SMB358 field definitions and read-side-effect checks.
 * LBC enable/online bits and policy overrides cannot establish these facts. */
#define Y35A_PD1502_SMB358_NODE "/soc/i2c@78b8000/smb358-chg-fg@57"
#define Y35A_PD1502_SMB358_COMPATIBLE "qcom,smb358-charger"
#define Y35A_PD1502_SMB358_I2C_ADDR7 ((uint8_t)0x57)
/* DTB10 declarations only: aliases:i2c4 (8550), SMB358 (6940-6957).
 * IRQ is TLMM GPIO62 with raw flags=8, not a GIC interrupt number.
 * Voltage/current values are separate configuration fields, not samples.
 * All hardware conditions remain verified=0; hardware reads stay HOLD.
 * This metadata adds no I2C transaction, register address, mask or write API. */
#define Y35A_PD1502_SMB358_I2C_BUS_ALIAS ((uint8_t)4)
#define Y35A_PD1502_SMB358_IRQ_CONTROLLER_COMPATIBLE "qcom,msm-tlmm-gp"
#define Y35A_PD1502_SMB358_IRQ_GPIO ((uint32_t)62)
#define Y35A_PD1502_SMB358_IRQ_FLAGS_RAW ((uint32_t)8)
#define Y35A_PD1502_SMB358_FLOAT_VOLTAGE_MV ((uint32_t)4360)
#define Y35A_PD1502_SMB358_FASTCHG_CURRENT_MAX_MA ((uint32_t)1300)
#define Y35A_PD1502_SMB358_CHG_CURRENT_MA ((uint32_t)1200)
enum {
    Y35A_PD1502_SMB358_HARDWARE_VERIFIED = 0,
    Y35A_PD1502_SMB358_HARDWARE_READ_HOLD = 1,
    Y35A_PD1502_SMB358_I2C_WRITES_ALLOWED = 0
};
#define Y35A_PD1502_SMB358_BMS_PSY_NAME "bms"
enum {
    Y35A_PD1502_DT_MAP_VERIFIED = 1,
    Y35A_PD1502_LBC_CHARGING_DISABLED = 1,
    Y35A_PD1502_USE_EXTERNAL_CHARGER = 1,
    Y35A_PD1502_RUNTIME_MAP_VERIFIED = 0,
    Y35A_PD1502_SPMI_TRANSPORT_VERIFIED = 0,
    Y35A_PD1502_VM_BMS_FIELDS_VERIFIED = 0,
    Y35A_PD1502_I2C_TRANSPORT_VERIFIED = 0,
    Y35A_PD1502_SMB358_FIELDS_VERIFIED = 0,
    Y35A_PD1502_CHARGE_SOURCE_VERIFIED = 0
};

/* Fail closed independently of y35a_batt_ro=1. These immutable evidence
 * flags require a reviewed integration change; boot args and policies do
 * not turn file declarations into runtime permission or field validation. */
static inline int y35a_pd1502_battery_sampling_ready(void)
{
    return (Y35A_PD1502_DT_MAP_VERIFIED &
            Y35A_PD1502_RUNTIME_MAP_VERIFIED &
            Y35A_PD1502_SPMI_TRANSPORT_VERIFIED &
            Y35A_PD1502_VM_BMS_FIELDS_VERIFIED &
            Y35A_PD1502_I2C_TRANSPORT_VERIFIED &
            Y35A_PD1502_SMB358_FIELDS_VERIFIED &
            Y35A_PD1502_CHARGE_SOURCE_VERIFIED) != 0;
}

/* Common PM8916 peripheral identity offsets, shared with the LDO map
 * (y35a_spmi_pm8916_status_ro_v1.h). TYPE/SUBTYPE are the only identity
 * bytes here remain UNVERIFIED_ON_PD1502 for VM_BMS and LBC. */
#define Y35A_PM8916_BATTERY_TYPE_OFF ((uint16_t)0x04)
#define Y35A_PM8916_BATTERY_SUBTYPE_OFF ((uint16_t)0x05)

/* Reference identity for the VM_BMS peripheral. UNVERIFIED_ON_PD1502: the
 * design doc records TYPE 0x0b and SUBTYPE 0x0c as the expected pair. A
 * mismatch is reported as a raw observation, never as a hard failure. */
#define Y35A_PM8916_BATTERY_BMS_EXPECTED_TYPE ((uint8_t)0x0b)
#define Y35A_PM8916_BATTERY_BMS_EXPECTED_SUBTYPE ((uint8_t)0x0c)

/* VM_BMS fuel-gauge register offsets. UNVERIFIED_ON_PD1502: Linux
 * qcom-spmi-pmic VM-BMS layout (qcom,pm8916_bms). Each is one raw byte; the
 * multi-byte fields are little-endian pairs read as two consecutive bytes. */
#define Y35A_PM8916_BATTERY_BMS_SOC_LSB_OFF ((uint16_t)0x08)
#define Y35A_PM8916_BATTERY_BMS_SOC_MSB_OFF ((uint16_t)0x09)
#define Y35A_PM8916_BATTERY_BMS_VBAT_LSB_OFF ((uint16_t)0x0a)
#define Y35A_PM8916_BATTERY_BMS_VBAT_MSB_OFF ((uint16_t)0x0b)
#define Y35A_PM8916_BATTERY_BMS_IBAT_LSB_OFF ((uint16_t)0x0c)
#define Y35A_PM8916_BATTERY_BMS_IBAT_MSB_OFF ((uint16_t)0x0d)
#define Y35A_PM8916_BATTERY_BMS_TEMP_LSB_OFF ((uint16_t)0x0e)
#define Y35A_PM8916_BATTERY_BMS_TEMP_MSB_OFF ((uint16_t)0x0f)

/* LBC (charger) register offsets. UNVERIFIED_ON_PD1502: Linux
 * qcom-spmi-pmic pm8916_lbc layout. ENABLE_CTL bit7 was inherited from the
 * LDO model; its LBC meaning and the charger-online bit are UNVERIFIED and
 * exposed only as a raw byte, never as a decoded boolean. */
#define Y35A_PM8916_BATTERY_LBC_ENABLE_CTL_OFF ((uint16_t)0x46)
#define Y35A_PM8916_BATTERY_LBC_ONLINE_OFF ((uint16_t)0x10) /* raw; bit layout UNVERIFIED */

/* Highest offset read below either base; used to reject 16-bit overflow. */
#define Y35A_PM8916_BATTERY_LAST_OFF ((uint16_t)0x46)

/* Local error codes. Stored in the result `error` field on failure; a
 * nonzero return from the injected callback is stored as is. No callback is
 * invoked once one of these is set. */
#define Y35A_PM8916_BATTERY_ERR_NULL ((int)-2001)
#define Y35A_PM8916_BATTERY_ERR_SID ((int)-2002)
#define Y35A_PM8916_BATTERY_ERR_BASE ((int)-2003)
#define Y35A_PM8916_BATTERY_ERR_UNVERIFIED ((int)-2004)

/* Per-probe result. All byte fields are RAW register bytes. */
typedef struct {
    uint8_t type;        /* base + 0x04, raw */
    uint8_t subtype;     /* base + 0x05, raw */
    uint8_t reads_done;  /* successful reads, 0..9 for a full battery probe */
    int error;           /* 0, callback return value, or Y35A_PM8916_BATTERY_ERR_* */
    uint16_t failed_addr;
} y35a_pm8916_battery_identity_t;

/* Raw fuel-gauge snapshot. Every field is a RAW little-endian register pair
 * or raw byte; no conversion, unit, or sign extension is applied. */
typedef struct {
    y35a_pm8916_battery_identity_t identity;
    uint8_t soc_lsb;     /* base + 0x08, raw */
    uint8_t soc_msb;     /* base + 0x09, raw */
    uint8_t vbat_lsb;    /* base + 0x0a, raw */
    uint8_t vbat_msb;    /* base + 0x0b, raw */
    uint8_t ibat_lsb;    /* base + 0x0c, raw */
    uint8_t ibat_msb;    /* base + 0x0d, raw */
    uint8_t temp_lsb;    /* base + 0x0e, raw */
    uint8_t temp_msb;    /* base + 0x0f, raw */
    int ok;              /* 1 only when every read succeeded */
} y35a_pm8916_bms_raw_t;

/* Raw fixture charger snapshot. Both fields, including the inherited EN
 * bit7 meaning on LBC, are UNVERIFIED_ON_PD1502. */
typedef struct {
    y35a_pm8916_battery_identity_t identity;
    uint8_t enable_ctl;  /* base + 0x46, raw */
    uint8_t online;      /* base + 0x10, raw; bit layout UNVERIFIED_ON_PD1502 */
    int ok;              /* 1 only when every read succeeded */
} y35a_pm8916_lbc_raw_t;

/* The only slave id this header may address. */
static inline int y35a_pm8916_battery_sid_allowed(uint8_t sid)
{
    return sid == Y35A_PM8916_BATTERY_SID;
}

/* The legacy raw layout is confined to BMS/CHGR fixtures. Other declared
 * pages are metadata only and cannot inherit this byte-offset layout. */
static inline int y35a_pm8916_battery_base_ok(uint16_t base)
{
    return base <= (uint16_t)(0xffffu - (unsigned)Y35A_PM8916_BATTERY_LAST_OFF) &&
           (base == Y35A_PM8916_BATTERY_VM_BMS_BASE ||
            base == Y35A_PM8916_BATTERY_LBC_CHGR_BASE);
}

static inline void y35a_pm8916_battery_identity_clear(
    y35a_pm8916_battery_identity_t *id, int error)
{
    id->type = 0;
    id->subtype = 0;
    id->reads_done = 0;
    id->error = error;
    id->failed_addr = 0;
}

/* Reads TYPE then SUBTYPE for one base, via read_fn only, stopping at the
 * first failure. Returns 0 when both identity bytes were read. */
static inline int y35a_pm8916_battery_read_identity(
    y35a_spmi_read_fn read_fn,
    void *ctx,
    uint8_t sid,
    uint16_t base,
    y35a_pm8916_battery_identity_t *out)
{
    if (out == NULL)
        return -1;
    y35a_pm8916_battery_identity_clear(out, 0);

    if (read_fn == NULL) {
        out->error = Y35A_PM8916_BATTERY_ERR_NULL;
        return -1;
    }
    if (!y35a_pm8916_battery_sid_allowed(sid)) {
        out->error = Y35A_PM8916_BATTERY_ERR_SID;
        return -1;
    }
    if (!y35a_pm8916_battery_base_ok(base)) {
        out->error = Y35A_PM8916_BATTERY_ERR_BASE;
        return -1;
    }

    out->error = read_fn(ctx, sid, (uint16_t)(base + Y35A_PM8916_BATTERY_TYPE_OFF), &out->type);
    if (out->error != 0) {
        out->failed_addr = (uint16_t)(base + Y35A_PM8916_BATTERY_TYPE_OFF);
        return -1;
    }
    out->reads_done = 1;

    out->error = read_fn(ctx, sid, (uint16_t)(base + Y35A_PM8916_BATTERY_SUBTYPE_OFF), &out->subtype);
    if (out->error != 0) {
        out->failed_addr = (uint16_t)(base + Y35A_PM8916_BATTERY_SUBTYPE_OFF);
        return -1;
    }
    out->reads_done = 2;
    out->error = 0;
    return 0;
}

/* Reads the VM_BMS raw snapshot: TYPE, SUBTYPE, then the four raw pairs
 * (SOC, VBAT, IBAT, TEMP), each little-endian LSB then MSB. Stops at the
 * first failing read; bytes never read stay 0. Returns 0 when all reads
 * succeeded (out->ok == 1), or -1 on a refused argument or a read failure. */
static inline int y35a_pm8916_battery_read_bms(
    y35a_spmi_read_fn read_fn,
    void *ctx,
    y35a_pm8916_bms_raw_t *out)
{
    uint16_t base = Y35A_PM8916_BATTERY_VM_BMS_BASE;
    const uint16_t offs[8] = {
        Y35A_PM8916_BATTERY_BMS_SOC_LSB_OFF, Y35A_PM8916_BATTERY_BMS_SOC_MSB_OFF,
        Y35A_PM8916_BATTERY_BMS_VBAT_LSB_OFF, Y35A_PM8916_BATTERY_BMS_VBAT_MSB_OFF,
        Y35A_PM8916_BATTERY_BMS_IBAT_LSB_OFF, Y35A_PM8916_BATTERY_BMS_IBAT_MSB_OFF,
        Y35A_PM8916_BATTERY_BMS_TEMP_LSB_OFF, Y35A_PM8916_BATTERY_BMS_TEMP_MSB_OFF
    };
    uint8_t *fields[8];
    size_t i;

    if (out == NULL)
        return -1;
    out->soc_lsb = out->soc_msb = 0;
    out->vbat_lsb = out->vbat_msb = 0;
    out->ibat_lsb = out->ibat_msb = 0;
    out->temp_lsb = out->temp_msb = 0;
    out->ok = 0;
    fields[0] = &out->soc_lsb;  fields[1] = &out->soc_msb;
    fields[2] = &out->vbat_lsb; fields[3] = &out->vbat_msb;
    fields[4] = &out->ibat_lsb; fields[5] = &out->ibat_msb;
    fields[6] = &out->temp_lsb; fields[7] = &out->temp_msb;

    if (read_fn == NULL) {
        y35a_pm8916_battery_identity_clear(&out->identity, Y35A_PM8916_BATTERY_ERR_NULL);
        return -1;
    }
    if (!y35a_pm8916_battery_sid_allowed(Y35A_PM8916_BATTERY_VM_BMS_SID)) {
        y35a_pm8916_battery_identity_clear(&out->identity, Y35A_PM8916_BATTERY_ERR_SID);
        return -1;
    }
    if (!y35a_pm8916_battery_base_ok(base)) {
        y35a_pm8916_battery_identity_clear(&out->identity, Y35A_PM8916_BATTERY_ERR_BASE);
        return -1;
    }
    y35a_pm8916_battery_identity_clear(&out->identity, 0);

    if (y35a_pm8916_battery_read_identity(read_fn, ctx, Y35A_PM8916_BATTERY_VM_BMS_SID, base,
                                          &out->identity) != 0)
        return -1;

    for (i = 0; i < 8; ++i) {
        uint16_t addr = (uint16_t)(base + offs[i]);
        int rc = read_fn(ctx, Y35A_PM8916_BATTERY_VM_BMS_SID, addr, fields[i]);
        if (rc != 0) {
            out->identity.error = rc;
            out->identity.failed_addr = addr;
            return -1;
        }
        ++out->identity.reads_done;
    }
    out->identity.error = 0;
    out->ok = 1;
    return 0;
}

/* Reads the LBC raw snapshot: TYPE, SUBTYPE, ENABLE_CTL, ONLINE. Stops at
 * the first failing read; bytes never read stay 0. Returns 0 when all four
 * reads succeeded (out->ok == 1). */
static inline int y35a_pm8916_battery_read_lbc(
    y35a_spmi_read_fn read_fn,
    void *ctx,
    y35a_pm8916_lbc_raw_t *out)
{
    uint16_t base = Y35A_PM8916_BATTERY_LBC_BASE;

    if (out == NULL)
        return -1;
    out->enable_ctl = 0;
    out->online = 0;
    out->ok = 0;
    if (read_fn == NULL) {
        y35a_pm8916_battery_identity_clear(&out->identity, Y35A_PM8916_BATTERY_ERR_NULL);
        return -1;
    }
    if (!y35a_pm8916_battery_sid_allowed(Y35A_PM8916_BATTERY_LBC_SID)) {
        y35a_pm8916_battery_identity_clear(&out->identity, Y35A_PM8916_BATTERY_ERR_SID);
        return -1;
    }
    if (!y35a_pm8916_battery_base_ok(base)) {
        y35a_pm8916_battery_identity_clear(&out->identity, Y35A_PM8916_BATTERY_ERR_BASE);
        return -1;
    }
    y35a_pm8916_battery_identity_clear(&out->identity, 0);

    if (y35a_pm8916_battery_read_identity(read_fn, ctx, Y35A_PM8916_BATTERY_LBC_SID, base,
                                          &out->identity) != 0)
        return -1;

    out->identity.error = read_fn(ctx, Y35A_PM8916_BATTERY_LBC_SID,
                                  (uint16_t)(base + Y35A_PM8916_BATTERY_LBC_ENABLE_CTL_OFF),
                                  &out->enable_ctl);
    if (out->identity.error != 0) {
        out->identity.failed_addr = (uint16_t)(base + Y35A_PM8916_BATTERY_LBC_ENABLE_CTL_OFF);
        return -1;
    }
    ++out->identity.reads_done;

    out->identity.error = read_fn(ctx, Y35A_PM8916_BATTERY_LBC_SID,
                                  (uint16_t)(base + Y35A_PM8916_BATTERY_LBC_ONLINE_OFF),
                                  &out->online);
    if (out->identity.error != 0) {
        out->identity.failed_addr = (uint16_t)(base + Y35A_PM8916_BATTERY_LBC_ONLINE_OFF);
        return -1;
    }
    ++out->identity.reads_done;
    out->identity.error = 0;
    out->ok = 1;
    return 0;
}

/* ---- raw bit interpretation (no unit conversion) ---------------------- */

/* The only decoded bit in the LDO map is ENABLE_CTL bit7 (EN). This helper
 * exposes that inherited bit in fixtures only; its LBC meaning is unverified
 * and it never establishes actual charging or external-power presence. */
static inline int y35a_pm8916_battery_lbc_enabled(uint8_t enable_ctl_raw)
{
    return (enable_ctl_raw & Y35A_PM8916_ENABLE_CTL_EN_BIT) != 0;
}

/* Whether the VM_BMS identity matches the UNVERIFIED_ON_PD1502 reference.
 * A non-matching identity is an observation, not a hard error. */
static inline int y35a_pm8916_battery_bms_identity_matches(
    const y35a_pm8916_battery_identity_t *id)
{
    return id->type == Y35A_PM8916_BATTERY_BMS_EXPECTED_TYPE &&
           id->subtype == Y35A_PM8916_BATTERY_BMS_EXPECTED_SUBTYPE;
}

/* ---- one-line serialization ------------------------------------------- */

typedef struct {
    char *dst;
    size_t cap;
    size_t len;
} y35a_pm8916_battery_buf_t;

static inline void y35a_pm8916_battery_put_text(y35a_pm8916_battery_buf_t *b, const char *s)
{
    while (*s) {
        if (b->len + 1 < b->cap)
            b->dst[b->len] = *s;
        ++b->len;
        ++s;
    }
}

static inline void y35a_pm8916_battery_put_hex(y35a_pm8916_battery_buf_t *b, const char *label,
                                               unsigned v, int digits)
{
    static const char hex[] = "0123456789ABCDEF";
    char out[5];
    int i;
    y35a_pm8916_battery_put_text(b, label);
    for (i = 0; i < digits; ++i)
        out[i] = hex[(v >> (4 * (digits - 1 - i))) & 0x0f];
    out[digits] = 0;
    y35a_pm8916_battery_put_text(b, out);
}

static inline void y35a_pm8916_battery_put_dec(y35a_pm8916_battery_buf_t *b, const char *label, int v)
{
    char digits[3 * sizeof(int) + 2];
    size_t i = sizeof(digits) - 1;
    unsigned n = v < 0 ? 0u - (unsigned)v : (unsigned)v;
    digits[i] = 0;
    do {
        digits[--i] = (char)('0' + n % 10u);
        n /= 10u;
    } while (n);
    y35a_pm8916_battery_put_text(b, label);
    if (v < 0)
        y35a_pm8916_battery_put_text(b, "-");
    y35a_pm8916_battery_put_text(b, digits + i);
}

/* Space including NUL for one battery line. */
enum { Y35A_PM8916_BATTERY_LINE_CAP = 160 };

/* Formats one raw VM_BMS line: "bms type=.. sub=.. soc=.. vbat=.. ibat=..
 * temp=..". Fields are raw bytes (2 hex digits); a failed read is shown as
 * "e=<error>@<addr>". Returns the required length excluding NUL even when
 * truncated. A null or invalid result formats as "pm8916_battery invalid". */
static inline size_t y35a_pm8916_battery_format_bms(char *dst, size_t cap,
                                                    const y35a_pm8916_bms_raw_t *b)
{
    y35a_pm8916_battery_buf_t out = { dst, dst ? cap : 0, 0 };
    y35a_pm8916_battery_put_text(&out, "bms");
    if (b == NULL) {
        y35a_pm8916_battery_put_text(&out, " invalid");
    } else {
        y35a_pm8916_battery_put_hex(&out, " type=", b->identity.type, 2);
        y35a_pm8916_battery_put_hex(&out, " sub=", b->identity.subtype, 2);
        y35a_pm8916_battery_put_hex(&out, " soc=", b->soc_lsb, 2);
        y35a_pm8916_battery_put_hex(&out, "", b->soc_msb, 2);
        y35a_pm8916_battery_put_hex(&out, " vbat=", b->vbat_lsb, 2);
        y35a_pm8916_battery_put_hex(&out, "", b->vbat_msb, 2);
        y35a_pm8916_battery_put_hex(&out, " ibat=", b->ibat_lsb, 2);
        y35a_pm8916_battery_put_hex(&out, "", b->ibat_msb, 2);
        y35a_pm8916_battery_put_hex(&out, " temp=", b->temp_lsb, 2);
        y35a_pm8916_battery_put_hex(&out, "", b->temp_msb, 2);
        if (!b->ok) {
            y35a_pm8916_battery_put_text(&out, " e=");
            y35a_pm8916_battery_put_dec(&out, "", b->identity.error);
            y35a_pm8916_battery_put_hex(&out, "@", b->identity.failed_addr, 4);
        }
    }
    if (out.cap)
        dst[out.len < out.cap ? out.len : out.cap - 1] = 0;
    return out.len;
}

/* Formats one raw LBC line: "lbc type=.. sub=.. en=.. online=..". Returns the
 * required length excluding NUL. A null result formats as "lbc invalid". */
static inline size_t y35a_pm8916_battery_format_lbc(char *dst, size_t cap,
                                                    const y35a_pm8916_lbc_raw_t *l)
{
    y35a_pm8916_battery_buf_t out = { dst, dst ? cap : 0, 0 };
    y35a_pm8916_battery_put_text(&out, "lbc");
    if (l == NULL) {
        y35a_pm8916_battery_put_text(&out, " invalid");
    } else {
        y35a_pm8916_battery_put_hex(&out, " type=", l->identity.type, 2);
        y35a_pm8916_battery_put_hex(&out, " sub=", l->identity.subtype, 2);
        y35a_pm8916_battery_put_hex(&out, " en=", l->enable_ctl, 2);
        y35a_pm8916_battery_put_hex(&out, " online=", l->online, 2);
        if (!l->ok) {
            y35a_pm8916_battery_put_text(&out, " e=");
            y35a_pm8916_battery_put_dec(&out, "", l->identity.error);
            y35a_pm8916_battery_put_hex(&out, "@", l->identity.failed_addr, 4);
        }
    }
    if (out.cap)
        dst[out.len < out.cap ? out.len : out.cap - 1] = 0;
    return out.len;
}

#ifdef __cplusplus
} /* extern "C" */
#endif

#endif /* Y35A_PM8916_BATTERY_RO_V1_H */
