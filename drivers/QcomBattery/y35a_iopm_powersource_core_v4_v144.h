/*
 * y35a_iopm_powersource_core_v4_v144.h
 *
 * Pure property-mapping core from the read-only PM8916 VM_BMS / LBC snapshots
 * (y35a_pm8916_battery_ro_v1.h) to the IOPMPowerSource property set that XNU
 * publishes to the IORegistry (iokit/IOKit/pwr_mgt/IOPM.h, IOPMPowerSource.h).
 *
 * Derived from y35a_iopm_powersource_core_v1.h (which is left untouched). v2
 * closes the 16G102 powerd contract gaps listed in
 * KIMITK-aux-v26-and-batt-contract-gate.md section 3.2:
 *   - P0  Temperature: snapshot.temperature_centi_c (0.01 C, default 2000 =
 *         20.00 C), result.temperature_known, policy.temp_scale_enum; the raw
 *         TEMP register is only converted when the policy names its encoding.
 *   - P0/P1 AppleRawExternalConnected: snapshot.apple_raw_external_connected,
 *         mirrored from external_connected until a VBUS sense bit is verified.
 *   - P1  BatteryInstalled: always OSBoolean (published from present); the
 *         required-key descriptor table marks every boolean key OSBoolean and
 *         every integer key OSNumber(kCFNumberIntType).
 *   - P1  MaxCapacity > 0 guard: validate() reports MAX_CAPACITY_ZERO and the
 *         required-key check reports MISSING_MAX_CAPACITY.
 *   - P2  InstantAmperage: snapshot.instant_amperage_ma, mirrored from the
 *         measured amperage (result.instant_amperage_known).
 *   - P2  aux.amperage_ma is no longer dead: aux.amperage_valid selects it as
 *         the amperage source over the IBAT register.
 *   - P2  NULL bms/policy: state = NOT_INSTALLED and status = BMS_READ_FAILED.
 *
 * Scope and limits:
 *  - No MMIO, no register access, no callback, no I/O. Every function is pure:
 *    it only reads caller-owned structs and writes caller-owned outputs.
 *  - No dynamic allocation, no STL, no libc, no global state.
 *  - Nothing here touches hardware: it never issues a bus transaction and never
 *    accesses a register. All hardware reads happen upstream in
 *    y35a_pm8916_battery_read_bms / y35a_pm8916_battery_read_lbc, behind an
 *    injected read-only callback.
 *  - The raw BMS/LBC values are UNVERIFIED_ON_PD1502 (see
 *    y35a_pm8916_battery_ro_v1.h): no real-device sample exists yet. Every
 *    unit conversion and every interpretation bit is therefore an explicit
 *    input of y35a_iopm_ps_policy_t. A wrong assumption stays one struct
 *    field away and is never hidden in this header.
 *  - Safety rule: a failed, incomplete, absent or unconfirmed read never
 *    produces a fabricated 100 %, and never produces the shutdown-level 0 %
 *    (AtCriticalLevel=1) that would make XNU shut the device down. The output
 *    is a safe unknown state.
 *  - IsCharging=1 always implies ExternalConnected=1 and
 *    AppleRawExternalConnected=1 (see y35a_iopm_ps_enforce_invariants).
 *
 * Evidence the property names and setters rely on (read-only, 2026-12-31):
 *  - IOPM.h: kIOPMPSExternalConnectedKey "ExternalConnected",
 *    kIOPMPSExternalChargeCapableKey "ExternalChargeCapable",
 *    kIOPMPSBatteryInstalledKey "BatteryInstalled",
 *    kIOPMPSIsChargingKey "IsCharging", kIOPMFullyChargedKey "FullyCharged",
 *    kIOPMPSAtWarnLevelKey "AtWarnLevel", kIOPMPSAtCriticalLevelKey
 *    "AtCriticalLevel", kIOPMPSCurrentCapacityKey "CurrentCapacity",
 *    kIOPMPSMaxCapacityKey "MaxCapacity", kIOPMPSCycleCountKey "CycleCount",
 *    kIOPMPSAmperageKey "Amperage", kIOPMPSVoltageKey "Voltage",
 *    kIOPMPSErrorConditionKey "ErrorCondition",
 *    kIOPMPSLegacyBatteryInfoKey "LegacyBatteryInfo",
 *    kIOPMPSBatteryHealthKey "BatteryHealth", kIOPMPSHealthConfidenceKey
 *    "HealthConfidence".
 *  - 16G102 powerd (KIMITK-16g102-batt-recents-mic-hud-contracts.md 1.2):
 *    "AppleRawExternalConnected" and "Temperature" (0.01 C, default 2000,
 *    buckets 2500 / 3500 / 4000) and "InstantAmperage"; every boolean key is
 *    compared by pointer against *kCFBooleanTrue, every integer key is read
 *    with kCFNumberIntType (= 9).
 *
 * Pure header, C11 / C++17 compatible, extern "C" linked.
 *
 * v4 (AWS-ZCJ, derived from v3): the unknown state omits CurrentCapacity.
 *   - soc_valid == 0 and current_capacity_pct == -1 (unknown): CurrentCapacity
 *     is not published, and clear_stale_capacity = 1 tells the shell to remove
 *     any earlier value. Neither 0, 50 nor 0xFFFFFFFF is ever sent.
 *   - soc_valid == 1 and 0 <= current_capacity_pct <= 100: the measured
 *     percentage is published, 0 and 50 included, with clear_stale_capacity = 0.
 *   - soc_valid == 0 with any other pct, MaxCapacity == 0 and any 50 sentinel
 *     are rejected (y35a_iopm_ps_v4_capacity_plan, y35a_iopm_ps_v4_publish_check).
 *   - UNVERIFIED: iOS 12 powerd behaviour when CurrentCapacity is absent, and
 *     the XNU removal call for a published key. live-52 real-device bytes decide.
 */
#ifndef Y35A_IOPM_POWERSOURCE_CORE_V4_V144_H
#define Y35A_IOPM_POWERSOURCE_CORE_V4_V144_H

#include <stddef.h>
#include <stdint.h>

#include "y35a_pm8916_battery_ro_v1.h"
#include "y35a_batt_verified_inputs_gate_v144.h"

/* v1, v2, v3 and v4 must not be included in the same translation unit: they define
 * the same function names with different struct layouts. */
#ifdef Y35A_IOPM_POWERSOURCE_CORE_V1_H
#error "y35a_iopm_powersource_core_v3_v144.h and y35a_iopm_powersource_core_v1.h cannot be included together"
#endif
#ifdef Y35A_IOPM_POWERSOURCE_CORE_V2_H
#error "y35a_iopm_powersource_core_v4_v144.h and y35a_iopm_powersource_core_v2.h cannot be included together"
#endif
#ifdef Y35A_IOPM_POWERSOURCE_CORE_V3_V144_H
#error "y35a_iopm_powersource_core_v4_v144.h and y35a_iopm_powersource_core_v3_v144.h cannot be included together"
#endif

/* v3 gate A (inherited Y35A_BATT_V144_VERIFIED_INPUTS_ENABLE) is tightened to 0
 * here: v3 is the fail-closed no-50 path and refuses the experimental
 * producers. UNVERIFIED_ON_PD1502. */
#if Y35A_BATT_V144_VERIFIED_INPUTS_ENABLE != 0
#error "y35a_iopm_powersource_core_v3_v144.h requires Y35A_BATT_V144_VERIFIED_INPUTS_ENABLE == 0"
#endif

/* v3 gate B: SoC is published only when this switch is 1 AND the BMS read
 * proves soc_verified == 1. Default 0 (UNVERIFIED_ON_PD1502): every percentage
 * is then Y35A_IOPM_PS_SOC_UNKNOWN_PCT (-1). */
#ifndef Y35A_IOPM_PS_V3_VERIFIED_SOC_ENABLE
#define Y35A_IOPM_PS_V3_VERIFIED_SOC_ENABLE 0
#endif
#if Y35A_IOPM_PS_V3_VERIFIED_SOC_ENABLE != 0 && Y35A_IOPM_PS_V3_VERIFIED_SOC_ENABLE != 1
#error "Y35A_IOPM_PS_V3_VERIFIED_SOC_ENABLE must be 0 or 1"
#endif

#ifdef __cplusplus
extern "C" {
#endif

/* ---- fixed IOPMPowerSource properties ---------------------------------- */

/* XNU IOPM.h kIOPMPSCurrentCapacityKey / kIOPMPSMaxCapacityKey are unsigned. */
typedef uint32_t y35a_iopm_ps_capacity_t;

/* MaxCapacity is the reference capacity. Capacity is reported on a 0..100
 * scale, so CurrentCapacity / MaxCapacity equals the reported percentage. */
#define Y35A_IOPM_PS_MAX_CAPACITY ((y35a_iopm_ps_capacity_t)100u)
#define Y35A_IOPM_PS_CAPACITY_SCALE 100u

/* 16G102 powerd reads Temperature as centi-Celsius (0.01 C). 2000 is the
 * value powerd itself falls back to (0x7d0 = 20.00 C). */
#define Y35A_IOPM_PS_TEMP_CENTI_PER_C 100
#define Y35A_IOPM_PS_TEMP_DEFAULT_CENTI_C ((int32_t)2000)
#define Y35A_IOPM_PS_TEMP_BUCKET_25_CENTI_C ((int32_t)2500)
#define Y35A_IOPM_PS_TEMP_BUCKET_35_CENTI_C ((int32_t)3500)
#define Y35A_IOPM_PS_TEMP_BUCKET_40_CENTI_C ((int32_t)4000)

/* XNU enum for kIOPMPSBatteryHealthKey (IOPM.h). */
#define Y35A_IOPM_PS_HEALTH_UNDEFINED 0u
#define Y35A_IOPM_PS_HEALTH_POOR 1u
#define Y35A_IOPM_PS_HEALTH_FAIR 2u
#define Y35A_IOPM_PS_HEALTH_GOOD 3u

/* XNU enum for kIOPMPSHealthConfidenceKey (IOPM.h). */
#define Y35A_IOPM_PS_CONFIDENCE_UNDEFINED 0u
#define Y35A_IOPM_PS_CONFIDENCE_LOW 1u
#define Y35A_IOPM_PS_CONFIDENCE_MEDIUM 2u
#define Y35A_IOPM_PS_CONFIDENCE_HIGH 3u

/* A percentage above this value is treated as a raw register code instead
 * of a percentage (policy.soc_is_percent == 0). */
#define Y35A_IOPM_PS_SOC_PERCENT_MAX 100u

/* Values of the optional charger.online_charge_bit byte. */
#define Y35A_IOPM_PS_CHG_BIT_UNKNOWN ((uint8_t)0xffu)

/* v4 unknown state: CurrentCapacity is omitted, never published as a number.
 * While soc_valid is 0 the slot below stays 0 for arithmetic only;
 * y35a_iopm_ps_v4_capacity_plan() publishes nothing and sets
 * clear_stale_capacity. The published percentage is Y35A_IOPM_PS_SOC_UNKNOWN_PCT (-1).
 * UNVERIFIED_ON_PD1502 / live-52: iOS 12 powerd behaviour for an absent
 * CurrentCapacity. */
#define Y35A_IOPM_PS_UNKNOWN_CAPACITY ((y35a_iopm_ps_capacity_t)0u)
#define Y35A_IOPM_PS_SOC_UNKNOWN_PCT ((int32_t)-1)

/* Status bits: why the last evaluation is in a degraded or unknown state. */
#define Y35A_IOPM_PS_STATUS_OK ((uint16_t)0u)
#define Y35A_IOPM_PS_STATUS_BMS_READ_FAILED ((uint16_t)(1u << 0))
#define Y35A_IOPM_PS_STATUS_BMS_IDENTITY_MISMATCH ((uint16_t)(1u << 1))
#define Y35A_IOPM_PS_STATUS_BMS_SOC_UNVERIFIED ((uint16_t)(1u << 2))
#define Y35A_IOPM_PS_STATUS_BMS_SOC_OUT_OF_RANGE ((uint16_t)(1u << 3))
#define Y35A_IOPM_PS_STATUS_BMS_VBAT_OUT_OF_RANGE ((uint16_t)(1u << 4))
#define Y35A_IOPM_PS_STATUS_LBC_READ_FAILED ((uint16_t)(1u << 5))
#define Y35A_IOPM_PS_STATUS_LBC_ONLINE_UNVERIFIED ((uint16_t)(1u << 6))
#define Y35A_IOPM_PS_STATUS_LBC_ONLINE_OUT_OF_RANGE ((uint16_t)(1u << 7))
#define Y35A_IOPM_PS_STATUS_NO_USABLE_SOC ((uint16_t)(1u << 8))
#define Y35A_IOPM_PS_STATUS_NO_USABLE_VOLTAGE ((uint16_t)(1u << 9))
/* v2: the raw TEMP register could not be converted with the policy encoding
 * (policy.temp_scale_enum == UNKNOWN, or the window refused the reading). */
#define Y35A_IOPM_PS_STATUS_TEMP_UNVERIFIED ((uint16_t)(1u << 10))
#define Y35A_IOPM_PS_STATUS_TEMP_OUT_OF_RANGE ((uint16_t)(1u << 11))
/* v2: IsCharging was cleared because ExternalConnected was 0 (no power
 * source to charge from). Set by y35a_iopm_ps_enforce_invariants. */
#define Y35A_IOPM_PS_STATUS_CHARGING_WITHOUT_EXTERNAL ((uint16_t)(1u << 12))
/* v2: the caller's policy is missing, so nothing could be evaluated. */
#define Y35A_IOPM_PS_STATUS_POLICY_MISSING ((uint16_t)(1u << 13))
/* v2: the battery was published as present by the explicit bring-up
 * override although the BMS read failed. Bring-up only; the production path
 * must never set ov.bringup_force_present. */
#define Y35A_IOPM_PS_STATUS_BRINGUP_PRESENT_OVERRIDE ((uint16_t)(1u << 14))

typedef enum {
    /* Battery present and its percentage was read from the BMS. */
    Y35A_IOPM_PS_STATE_VALID = 0,
    /* Battery present, but its percentage is the safe unknown value. */
    Y35A_IOPM_PS_STATE_UNKNOWN = 1,
    /* No battery: the BMS read failed, or the policy says it is absent. */
    Y35A_IOPM_PS_STATE_NOT_INSTALLED = 2
} y35a_iopm_ps_state_t;

/* One IOPMPSLocationKey value (IOPM.h: 0 unspecified). */
typedef enum {
    Y35A_IOPM_PS_LOCATION_UNSPECIFIED = 0,
    Y35A_IOPM_PS_LOCATION_LEFT = 1001,
    Y35A_IOPM_PS_LOCATION_RIGHT = 1002
} y35a_iopm_ps_location_t;

/* Encoding of the raw 16-bit TEMP register, as an explicit policy input.
 * UNKNOWN (0) is the zero value and the default: nothing is converted and
 * temperature_known stays 0. The encoding is UNVERIFIED_ON_PD1502 until a
 * real-device sample confirms it (the charger core owns the raw sample; see
 * y35a_pm8916_charger_bms_core_v2.h). */
typedef enum {
    Y35A_IOPM_PS_TEMP_SCALE_UNKNOWN = 0, /* not verified: do not convert */
    Y35A_IOPM_PS_TEMP_SCALE_WHOLE_C = 1, /* raw is whole degrees C */
    Y35A_IOPM_PS_TEMP_SCALE_DECI_C = 2,  /* raw is 0.1 C */
    Y35A_IOPM_PS_TEMP_SCALE_CENTI_C = 3, /* raw is 0.01 C (powerd unit) */
    Y35A_IOPM_PS_TEMP_SCALE_DECI_K = 4   /* raw is 0.1 K (2732 = 0 C) */
} y35a_iopm_ps_temp_scale_t;

/* Every unit and bit meaning the raw snapshots need, all in one struct.
 * The defaults below are the ones written in KIMITK-peripherals-m0-design.md
 * 1.1 and are UNVERIFIED_ON_PD1502: real-device samples must confirm each
 * one. The zero value is not a valid policy. */
typedef struct {
    /* SOC register, 16 bits little-endian. */
    uint8_t soc_is_percent;      /* 1: register value is already 0..100 % */
    uint8_t soc_scale_divisor;   /* not a percentage: value / divisor, rounded */
    /* VBAT register, 16 bits little-endian, microvolts. */
    uint32_t vbat_microvolts_per_count;
    /* IBAT register, 16 bits little-endian, raw count. */
    int32_t ibat_sign_mask;      /* sign bit mask, 0 when unsigned */
    uint16_t ibat_sign_bias;     /* subtracted from the sign-extended count */
    uint32_t ibat_ma_per_count_milli; /* mA per count, times 1000 */
    /* LBC ONLINE register: bit of raw byte lbc.online that means the
     * charger is plugged in, or Y35A_IOPM_PS_CHG_BIT_UNKNOWN when the bit
     * is not verified yet. */
    uint8_t charger_online_charge_bit;
    /* Plausibility window for the raw 16-bit VBAT value. 0 disables it. */
    uint16_t vbat_raw_min;
    uint16_t vbat_raw_max;
    /* Charge status thresholds, in reported percent. */
    uint8_t fully_charged_percent;
    uint8_t warn_level_percent;
    uint8_t critical_level_percent;
    /* TEMP register, 16 bits little-endian, two's complement. UNKNOWN keeps
     * temperature_known = 0. The converted value is always centi-Celsius. */
    uint8_t temp_scale_enum;     /* y35a_iopm_ps_temp_scale_t */
    int16_t temp_min_c;          /* plausibility window, whole C, inclusive;
                                  * 0..0 disables the window */
    int16_t temp_max_c;
} y35a_iopm_ps_policy_t;

static inline void y35a_iopm_ps_policy_default(y35a_iopm_ps_policy_t *p)
{
    p->soc_is_percent = 1;
    p->soc_scale_divisor = 0;
    p->vbat_microvolts_per_count = 1000u;
    /* y35a_pm8916_battery_ro_v1.h keeps IBAT as a raw 16-bit little-endian
     * count and applies no sign extension (offset-binary layout: 0x8000 is
     * zero, sign bit = bit 15, 1 mA per count). */
    p->ibat_sign_mask = 0x8000;
    p->ibat_sign_bias = 0x8000u;
    p->ibat_ma_per_count_milli = 1000u;
    p->charger_online_charge_bit = Y35A_IOPM_PS_CHG_BIT_UNKNOWN;
    p->vbat_raw_min = 0;
    p->vbat_raw_max = 0;
    p->fully_charged_percent = 99;
    p->warn_level_percent = 20;
    p->critical_level_percent = 5;
    /* Not verified on PD1502: no TEMP conversion until the policy says so. */
    p->temp_scale_enum = (uint8_t)Y35A_IOPM_PS_TEMP_SCALE_UNKNOWN;
    p->temp_min_c = -40;
    p->temp_max_c = 85;
}

static inline int y35a_iopm_ps_policy_valid(const y35a_iopm_ps_policy_t *p)
{
    if (p == NULL)
        return 0;
    if (p->soc_is_percent > 1)
        return 0;
    if (p->soc_is_percent ? p->soc_scale_divisor != 0 : p->soc_scale_divisor == 0)
        return 0;
    if (p->vbat_microvolts_per_count == 0)
        return 0;
    if (p->ibat_ma_per_count_milli == 0)
        return 0;
    if (p->charger_online_charge_bit != Y35A_IOPM_PS_CHG_BIT_UNKNOWN &&
        p->charger_online_charge_bit > 7u)
        return 0;
    if (p->vbat_raw_min != 0 && p->vbat_raw_max != 0 &&
        p->vbat_raw_min > p->vbat_raw_max)
        return 0;
    if (p->fully_charged_percent > Y35A_IOPM_PS_SOC_PERCENT_MAX)
        return 0;
    if (p->critical_level_percent > p->warn_level_percent)
        return 0;
    if (p->temp_scale_enum > (uint8_t)Y35A_IOPM_PS_TEMP_SCALE_DECI_K)
        return 0;
    if (p->temp_min_c > p->temp_max_c)
        return 0;
    return 1;
}

/* Inputs the snapshots do not contain. */
typedef struct {
    uint8_t present;    /* 0: battery removed; 1: battery installed */
    uint8_t forced;     /* 1: override the percentage with forced_capacity */
    y35a_iopm_ps_capacity_t forced_capacity; /* 0..100, the bring-up test */
    uint32_t cycle_count;                    /* IOPMPS CycleCount, optional */
    y35a_iopm_ps_location_t location;
    /* v2: explicit bring-up switch for a bench test with no usable BMS read.
     * 1: a failed BMS read (bms->ok == 0) still publishes the battery as
     * present (with the forced capacity when forced == 1) and the result
     * carries Y35A_IOPM_PS_STATUS_BRINGUP_PRESENT_OVERRIDE. The production
     * path must leave this 0 and never publish BatteryInstalled=true from a
     * failed read; y35a_iopm_ps_validate_result() reports the override. */
    uint8_t bringup_force_present;
} y35a_iopm_ps_overrides_t;

/* Inputs that only an upstream driver can read, each with its own validity
 * flag: an invalid member is ignored and never replaced by a guess. */
typedef struct {
    uint8_t identity_matches;  /* 1: the BMS identity is confirmed */
    uint8_t charger_online;    /* ExternalConnected source, valid when set */
    int32_t amperage_ma;       /* IOPMPS Amperage in mA; used only when
                                * amperage_valid is 1 */
    uint8_t amperage_valid;    /* v2: 1 = amperage_ma is a measured value and
                                * replaces the IBAT register value */
    uint8_t battery_health;    /* Y35A_IOPM_PS_HEALTH_*, valid when set */
    uint8_t health_confidence; /* Y35A_IOPM_PS_CONFIDENCE_*, with health */
    uint8_t smb358_status_verified; /* v144: current sample AND PD1502 semantics */
    uint8_t charger_is_charging; /* v144: measured activity, separate from online */
} y35a_iopm_ps_aux_t;

/* Snapshot-backed and static values for one IOPMPowerSource. Every member
 * maps to one setter in the IOKit shell (XNU names in the comments). */
typedef struct {
    uint8_t present;         /* setBatteryInstalled, OSBoolean (hard gate) */
    uint8_t external_connected;      /* setExternalConnected, OSBoolean */
    uint8_t apple_raw_external_connected; /* kIOPMPSAppleRawExternalConnectedKey,
                                           * OSBoolean; mirrored from
                                           * external_connected until a VBUS
                                           * sense bit is verified */
    uint8_t external_charge_capable; /* setExternalChargeCapable, OSBoolean */
    uint8_t is_charging;     /* setIsCharging, OSBoolean */
    uint8_t fully_charged;   /* setPSProperty(kIOPMFullyChargedKey), OSBoolean */
    uint8_t at_warn_level;   /* setAtWarnLevel, OSBoolean */
    uint8_t at_critical_level; /* setAtCriticalLevel, OSBoolean */
    y35a_iopm_ps_capacity_t current_capacity; /* setCurrentCapacity, 0..100; v4: published only when soc_valid == 1 */
    y35a_iopm_ps_capacity_t max_capacity;     /* setMaxCapacity, always 100 */
    uint32_t voltage_mv;     /* setVoltage, mV; 0 means unknown */
    int32_t amperage_ma;     /* setAmperage, mA; 0 means unknown */
    int32_t instant_amperage_ma; /* kIOPMPSInstantAmperageKey, signed mA */
    int32_t temperature_centi_c; /* kIOPMPS temperature, 0.01 C; always
                                  * Y35A_IOPM_PS_TEMP_DEFAULT_CENTI_C (2000)
                                  * unless temperature_known says otherwise */
    uint32_t cycle_count;    /* setCycleCount */
    int location;            /* setLocation */
    uint8_t battery_health;  /* setPSProperty(kIOPMPSBatteryHealthKey) */
    uint8_t health_confidence; /* setPSProperty(kIOPMPSHealthConfidenceKey) */
} y35a_iopm_ps_snapshot_t;

/* Output of one evaluation. */
typedef struct {
    y35a_iopm_ps_snapshot_t props;
    y35a_iopm_ps_state_t state;
    uint16_t status;         /* Y35A_IOPM_PS_STATUS_* bits */
    int soc_known;           /* 1: props.current_capacity is a measured value */
    int soc_valid;           /* v3: 1 only for a measured 0..100 value; equals soc_known */
    int32_t current_capacity_pct; /* v3: 0..100 when soc_valid, otherwise -1 (never 50) */
    int voltage_known;       /* 1: props.voltage_mv is a measured value */
    int charger_known;       /* 1: props.external_connected was confirmed */
    int temperature_known;   /* v2: 1: props.temperature_centi_c is measured */
    int instant_amperage_known; /* v2: 1: props.instant_amperage_ma is measured */
} y35a_iopm_ps_result_t;

/* v3 gate B helper: 1 only when the SoC gate is explicitly open. */
static inline int y35a_iopm_ps_v3_soc_gate_open(void)
{
    return Y35A_IOPM_PS_V3_VERIFIED_SOC_ENABLE == 1;
}

/* v3 publish rule: the only percentage a shell may publish. -1 unless the
 * result is soc_valid and inside 0..100. Unknown, absent, failed, gated-off
 * and forced reads publish -1; a measured 50 publishes 50. */
static inline int32_t y35a_iopm_ps_v3_publish_pct(const y35a_iopm_ps_result_t *r)
{
    if (r == NULL || r->soc_valid != 1)
        return Y35A_IOPM_PS_SOC_UNKNOWN_PCT;
    if (r->current_capacity_pct < 0 || r->current_capacity_pct > 100)
        return Y35A_IOPM_PS_SOC_UNKNOWN_PCT;
    return r->current_capacity_pct;
}

/* Output of one read attempt. */
typedef struct {
    int error;               /* 0, a probe error code or callback value */
    int read_ok;             /* 1: the probe read every byte */
    y35a_iopm_ps_result_t ps;
} y35a_iopm_ps_sample_t;

/* ---- integer helpers (no libc) ----------------------------------------- */

static inline int y35a_iopm_ps_str_eq(const char *a, const char *b)
{
    if (a == NULL || b == NULL)
        return 0;
    while (*a != 0 && *a == *b) {
        ++a;
        ++b;
    }
    return *a == *b;
}

/* ---- 16G102 powerd required property keys ------------------------------ */

/* The CF/OS type a key must be published as. powerd compares every boolean
 * by pointer against *kCFBooleanTrue (an OSNumber(1) is rejected) and reads
 * every integer with CFNumberGetValue(val, kCFNumberIntType = 9). */
typedef enum {
    Y35A_IOPM_PS_KEY_KIND_BOOL = 0,    /* OSBoolean */
    Y35A_IOPM_PS_KEY_KIND_INT = 1      /* OSNumber, kCFNumberIntType (int32) */
} y35a_iopm_ps_key_kind_t;

typedef struct {
    const char *name;           /* IORegistry key */
    y35a_iopm_ps_key_kind_t kind;
    uint8_t required;           /* 1: powerd hard requirement, 0: recommended */
    uint8_t present_if_absent;  /* 1: powerd supplies this default when the
                                 * key is missing */
} y35a_iopm_ps_key_desc_t;

/* powerd defaults when Temperature is missing (0x7d0 = 2000 = 20.00 C). */
#define Y35A_IOPM_PS_KEY_TEMP_DEFAULT_CENTI_C ((int32_t)2000)

/* The fixed table. Returned by y35a_iopm_ps_required_keys(); every key is
 * either a hard gate or one of the keys powerd / SpringBoard consume. */
static inline const y35a_iopm_ps_key_desc_t *y35a_iopm_ps_required_keys(size_t *count)
{
    static const y35a_iopm_ps_key_desc_t keys[] = {
        { "BatteryInstalled", Y35A_IOPM_PS_KEY_KIND_BOOL, 1u, 0u },
        { "CurrentCapacity", Y35A_IOPM_PS_KEY_KIND_INT, 1u, 0u },
        { "MaxCapacity", Y35A_IOPM_PS_KEY_KIND_INT, 1u, 0u },
        { "ExternalConnected", Y35A_IOPM_PS_KEY_KIND_BOOL, 1u, 0u },
        { "IsCharging", Y35A_IOPM_PS_KEY_KIND_BOOL, 1u, 0u },
        { "AppleRawExternalConnected", Y35A_IOPM_PS_KEY_KIND_BOOL, 0u, 0u },
        { "ExternalChargeCapable", Y35A_IOPM_PS_KEY_KIND_BOOL, 0u, 0u },
        { "FullyCharged", Y35A_IOPM_PS_KEY_KIND_BOOL, 0u, 0u },
        { "Temperature", Y35A_IOPM_PS_KEY_KIND_INT, 0u, 1u },
        { "Voltage", Y35A_IOPM_PS_KEY_KIND_INT, 0u, 0u },
        { "Amperage", Y35A_IOPM_PS_KEY_KIND_INT, 0u, 0u },
        { "InstantAmperage", Y35A_IOPM_PS_KEY_KIND_INT, 0u, 0u },
        { "CycleCount", Y35A_IOPM_PS_KEY_KIND_INT, 0u, 0u },
        { "AtCriticalLevel", Y35A_IOPM_PS_KEY_KIND_BOOL, 0u, 0u }
    };
    if (count != NULL)
        *count = sizeof(keys) / sizeof(keys[0]);
    return keys;
}

/* Violation bits for y35a_iopm_ps_validate(). */
#define Y35A_IOPM_PS_VIOL_NONE ((uint32_t)0u)
#define Y35A_IOPM_PS_VIOL_MISSING_BATTERY_INSTALLED ((uint32_t)(1u << 0))
#define Y35A_IOPM_PS_VIOL_MISSING_CURRENT_CAPACITY ((uint32_t)(1u << 1))
#define Y35A_IOPM_PS_VIOL_MISSING_MAX_CAPACITY ((uint32_t)(1u << 2))
#define Y35A_IOPM_PS_VIOL_MAX_CAPACITY_ZERO ((uint32_t)(1u << 3))
#define Y35A_IOPM_PS_VIOL_MISSING_EXTERNAL_CONNECTED ((uint32_t)(1u << 4))
#define Y35A_IOPM_PS_VIOL_MISSING_IS_CHARGING ((uint32_t)(1u << 5))
#define Y35A_IOPM_PS_VIOL_CHARGING_WITHOUT_EXTERNAL ((uint32_t)(1u << 6))
#define Y35A_IOPM_PS_VIOL_APPLE_RAW_EXTERNAL_MISMATCH ((uint32_t)(1u << 7))
#define Y35A_IOPM_PS_VIOL_CAPACITY_ABOVE_MAX ((uint32_t)(1u << 8))
#define Y35A_IOPM_PS_VIOL_MAX_CAPACITY_NOT_100 ((uint32_t)(1u << 9))
#define Y35A_IOPM_PS_VIOL_INSTANT_AMPERAGE_MISMATCH ((uint32_t)(1u << 10))
/* v2: the battery was published as present from the bring-up override, not
 * from a successful BMS read. Never allowed on the production path. */
#define Y35A_IOPM_PS_VIOL_BRINGUP_PRESENT ((uint32_t)(1u << 11))
/* v4: CurrentCapacity is present while soc_valid is not 1. An unknown state
 * must omit the key, so any published value (0, 50, 0xFFFFFFFF or a stale
 * number) is a violation. */
#define Y35A_IOPM_PS_VIOL_CURRENT_CAPACITY_UNKNOWN_PUBLISHED ((uint32_t)(1u << 12))
/* v4: soc_valid and current_capacity_pct disagree, a valid pct is outside
 * 0..100, or the published CurrentCapacity differs from the measured value. */
#define Y35A_IOPM_PS_VIOL_SOC_PCT_MISMATCH ((uint32_t)(1u << 13))
/* v4: the plan or the result is NULL, or soc_valid is neither 0 nor 1. */
#define Y35A_IOPM_PS_VIOL_CAPACITY_PLAN_INVALID ((uint32_t)(1u << 14))

/* What the IOKit shell actually published for one key (the test model). */
typedef struct {
    const char *name;            /* key name, matched by string compare */
    y35a_iopm_ps_key_kind_t kind;
    int present;                 /* 1: the key exists in the dictionary */
    int bool_value;              /* when kind == BOOL: 0/1 */
    int32_t int_value;           /* when kind == INT */
} y35a_iopm_ps_published_key_t;

/* Validates the snapshot against the 16G102 contract. Returns the violation
 * bits above; 0 means clean. The MaxCapacity > 0 guard and the
 * BatteryInstalled / IsCharging -> ExternalConnected gates live here. */
static inline uint32_t y35a_iopm_ps_validate(const y35a_iopm_ps_snapshot_t *s)
{
    uint32_t v = Y35A_IOPM_PS_VIOL_NONE;
    if (s == NULL)
        return Y35A_IOPM_PS_VIOL_MISSING_BATTERY_INSTALLED |
               Y35A_IOPM_PS_VIOL_MISSING_MAX_CAPACITY;
    if (s->max_capacity == 0u)
        v |= Y35A_IOPM_PS_VIOL_MAX_CAPACITY_ZERO;
    else if (s->max_capacity != Y35A_IOPM_PS_MAX_CAPACITY)
        v |= Y35A_IOPM_PS_VIOL_MAX_CAPACITY_NOT_100;
    if (s->current_capacity > s->max_capacity)
        v |= Y35A_IOPM_PS_VIOL_CAPACITY_ABOVE_MAX;
    if (s->is_charging && !s->external_connected)
        v |= Y35A_IOPM_PS_VIOL_CHARGING_WITHOUT_EXTERNAL;
    if (s->is_charging && !s->apple_raw_external_connected)
        v |= Y35A_IOPM_PS_VIOL_APPLE_RAW_EXTERNAL_MISMATCH;
    if (s->apple_raw_external_connected && !s->external_connected)
        v |= Y35A_IOPM_PS_VIOL_APPLE_RAW_EXTERNAL_MISMATCH;
    if (s->instant_amperage_ma != s->amperage_ma)
        v |= Y35A_IOPM_PS_VIOL_INSTANT_AMPERAGE_MISMATCH;
    return v;
}

/* Validate a complete result: the snapshot gates plus the bring-up override
 * marker. Returns violation bits, 0 when the result is safe to publish. */
static inline uint32_t y35a_iopm_ps_validate_result(const y35a_iopm_ps_result_t *r)
{
    uint32_t v;
    if (r == NULL)
        return Y35A_IOPM_PS_VIOL_MISSING_BATTERY_INSTALLED |
               Y35A_IOPM_PS_VIOL_MISSING_MAX_CAPACITY;
    v = y35a_iopm_ps_validate(&r->props);
    if (r->props.present &&
        (r->status & Y35A_IOPM_PS_STATUS_BRINGUP_PRESENT_OVERRIDE) != 0)
        v |= Y35A_IOPM_PS_VIOL_BRINGUP_PRESENT;
    return v;
}

/* Checks what the shell published against the required-key table. Every
 * required key must exist with the right type; a key with kind INT must be an
 * OSNumber, a key with kind BOOL must be an OSBoolean. v4: CurrentCapacity is
 * required only while soc_valid is 1, and must be absent otherwise, because an
 * unknown state never publishes a number. Returns violation bits, 0 when
 * clean. */
static inline uint32_t y35a_iopm_ps_validate_published_v4(
    const y35a_iopm_ps_published_key_t *pub, size_t count, int soc_valid)
{
    size_t n = 0;
    const y35a_iopm_ps_key_desc_t *keys = y35a_iopm_ps_required_keys(&n);
    uint32_t v = Y35A_IOPM_PS_VIOL_NONE;
    size_t i;
    size_t j;
    for (i = 0; i < n; ++i) {
        int found = 0;
        for (j = 0; j < count && pub != NULL; ++j) {
            if (pub[j].name == NULL)
                continue;
            if (pub[j].name[0] == keys[i].name[0] &&
                y35a_iopm_ps_str_eq(pub[j].name, keys[i].name)) {
                found = 1;
                if (pub[j].kind != keys[i].kind)
                    v |= (uint32_t)1u << (16u + i);
                if (keys[i].kind == Y35A_IOPM_PS_KEY_KIND_INT &&
                    y35a_iopm_ps_str_eq(keys[i].name, "MaxCapacity") &&
                    pub[j].int_value <= 0)
                    v |= Y35A_IOPM_PS_VIOL_MAX_CAPACITY_ZERO;
                break;
            }
        }
        if (i == 1u) {
            if (soc_valid == 1) {
                if (!found)
                    v |= Y35A_IOPM_PS_VIOL_MISSING_CURRENT_CAPACITY;
            } else if (found) {
                v |= Y35A_IOPM_PS_VIOL_CURRENT_CAPACITY_UNKNOWN_PUBLISHED;
            }
            continue;
        }
        if (!found) {
            switch (i) {
            case 0: v |= Y35A_IOPM_PS_VIOL_MISSING_BATTERY_INSTALLED; break;
            case 2: v |= Y35A_IOPM_PS_VIOL_MISSING_MAX_CAPACITY; break;
            case 3: v |= Y35A_IOPM_PS_VIOL_MISSING_EXTERNAL_CONNECTED; break;
            case 4: v |= Y35A_IOPM_PS_VIOL_MISSING_IS_CHARGING; break;
            default: break;
            }
        }
    }
    return v;
}

/* Two-argument gate kept for existing callers: it behaves as before v4, so
 * CurrentCapacity is required. Callers that know soc_valid must use
 * y35a_iopm_ps_validate_published_v4(). */
static inline uint32_t y35a_iopm_ps_validate_published(
    const y35a_iopm_ps_published_key_t *pub, size_t count)
{
    return y35a_iopm_ps_validate_published_v4(pub, count, 1);
}

/* v4 capacity plan for one result. publish_current_capacity == 0 means the
 * CurrentCapacity key is not published at all. clear_stale_capacity == 1 tells
 * the shell to remove a CurrentCapacity left by an earlier sample.
 * current_capacity is meaningful only when publish_current_capacity == 1. */
typedef struct {
    uint8_t publish_current_capacity;
    uint8_t clear_stale_capacity;
    y35a_iopm_ps_capacity_t current_capacity;
} y35a_iopm_ps_capacity_plan_t;

/* Fills the plan and returns violation bits, 0 when the result is consistent.
 * soc_valid == 0 with pct == -1 is the unknown state: nothing is published and
 * any stale value is cleared. soc_valid == 1 with 0..100 publishes the measured
 * percentage, 0 and 50 included. Every other combination fails closed to the
 * unknown form and reports a violation. */
static inline uint32_t y35a_iopm_ps_v4_capacity_plan(
    const y35a_iopm_ps_result_t *r, y35a_iopm_ps_capacity_plan_t *plan)
{
    if (plan == NULL)
        return Y35A_IOPM_PS_VIOL_CAPACITY_PLAN_INVALID;
    plan->publish_current_capacity = 0u;
    plan->clear_stale_capacity = 1u;
    plan->current_capacity = Y35A_IOPM_PS_UNKNOWN_CAPACITY;
    if (r == NULL)
        return Y35A_IOPM_PS_VIOL_CAPACITY_PLAN_INVALID;
    if (r->soc_valid == 1) {
        if (r->current_capacity_pct < 0 ||
            r->current_capacity_pct > (int32_t)Y35A_IOPM_PS_SOC_PERCENT_MAX ||
            r->props.current_capacity != (y35a_iopm_ps_capacity_t)r->current_capacity_pct)
            return Y35A_IOPM_PS_VIOL_SOC_PCT_MISMATCH;
        plan->publish_current_capacity = 1u;
        plan->clear_stale_capacity = 0u;
        plan->current_capacity = (y35a_iopm_ps_capacity_t)r->current_capacity_pct;
        return Y35A_IOPM_PS_VIOL_NONE;
    }
    if (r->soc_valid == 0) {
        if (r->current_capacity_pct != Y35A_IOPM_PS_SOC_UNKNOWN_PCT)
            return Y35A_IOPM_PS_VIOL_SOC_PCT_MISMATCH;
        return Y35A_IOPM_PS_VIOL_NONE;
    }
    return Y35A_IOPM_PS_VIOL_CAPACITY_PLAN_INVALID;
}

/* Full publish check for one result and the shell's published dictionary: the
 * capacity plan, the required-key gate for soc_valid, and, when a value is
 * published, that it equals the measured percentage. Returns violation bits. */
static inline uint32_t y35a_iopm_ps_v4_publish_check(
    const y35a_iopm_ps_result_t *r, const y35a_iopm_ps_published_key_t *pub,
    size_t count)
{
    y35a_iopm_ps_capacity_plan_t plan;
    uint32_t v;
    size_t j;
    plan.publish_current_capacity = 0u;
    plan.clear_stale_capacity = 0u;
    plan.current_capacity = 0u;
    v = y35a_iopm_ps_v4_capacity_plan(r, &plan);
    if (r == NULL)
        return v;
    v |= y35a_iopm_ps_validate_published_v4(pub, count, r->soc_valid);
    if (plan.publish_current_capacity == 1u) {
        for (j = 0; j < count && pub != NULL; ++j) {
            if (pub[j].name != NULL &&
                y35a_iopm_ps_str_eq(pub[j].name, "CurrentCapacity") &&
                (pub[j].int_value < 0 ||
                 (uint32_t)pub[j].int_value != (uint32_t)plan.current_capacity))
                v |= Y35A_IOPM_PS_VIOL_SOC_PCT_MISMATCH;
        }
    }
    return v;
}

/* ---- integer helpers (no libc) ----------------------------------------- */

static inline uint16_t y35a_iopm_ps_u16le(uint8_t lsb, uint8_t msb)
{
    return (uint16_t)((uint16_t)lsb | (uint16_t)((uint16_t)msb << 8));
}

/* Rounds half up: (n + d / 2) / d without 64-bit intermediates. */
static inline uint32_t y35a_iopm_ps_div_round(uint32_t n, uint32_t d)
{
    return (n + d / 2u) / d;
}

static inline uint32_t y35a_iopm_ps_clamp(uint32_t v, uint32_t lo, uint32_t hi)
{
    if (v < lo)
        return lo;
    if (v > hi)
        return hi;
    return v;
}

/* IOPMPowerSource::capacityPercentRemaining() formula, integer division. */
static inline y35a_iopm_ps_capacity_t y35a_iopm_ps_percent(
    y35a_iopm_ps_capacity_t current, y35a_iopm_ps_capacity_t max)
{
    if (max == 0)
        return 0;
    return (y35a_iopm_ps_capacity_t)(((uint64_t)Y35A_IOPM_PS_CAPACITY_SCALE *
                                      (uint64_t)current) / (uint64_t)max);
}

/* ---- field mapping ------------------------------------------------------ */

/* Returns 1 and writes a 0..100 percentage, or returns 0 when the SOC field
 * is unusable: a scale larger than the field, or a raw code that is neither
 * a percentage nor below the field width. */
static inline int y35a_iopm_ps_map_soc(uint16_t soc_raw,
                                       const y35a_iopm_ps_policy_t *p,
                                       y35a_iopm_ps_capacity_t *out)
{
    uint32_t pct;
    if (p->soc_is_percent) {
        if (soc_raw > Y35A_IOPM_PS_SOC_PERCENT_MAX)
            return 0;
        pct = soc_raw;
    } else {
        if (p->soc_scale_divisor == 0 || p->soc_scale_divisor > 0xffu)
            return 0;
        if (soc_raw >= 256u) /* wider than the raw code this scale was set for */
            return 0;
        pct = y35a_iopm_ps_div_round(soc_raw, p->soc_scale_divisor);
    }
    *out = y35a_iopm_ps_clamp(pct, 0u, Y35A_IOPM_PS_SOC_PERCENT_MAX);
    return 1;
}

/* Returns 1 and writes a 0..100 percentage, or returns 0 when the raw field
 * cannot be confirmed as an already-scaled percentage (policy.soc_is_percent
 * is 0, so the scale is unknown): the value is never guessed. */
static inline int y35a_iopm_ps_map_soc_confirmed(uint16_t soc_raw,
                                                 const y35a_iopm_ps_policy_t *p,
                                                 y35a_iopm_ps_capacity_t *out)
{
    if (!p->soc_is_percent)
        return 0;
    return y35a_iopm_ps_map_soc(soc_raw, p, out);
}

/* Returns 1 and writes millivolts, or returns 0 when the raw value is outside
 * the plausibility window or the result overflows 32 bits. */
static inline int y35a_iopm_ps_map_voltage(uint16_t vbat_raw,
                                           const y35a_iopm_ps_policy_t *p,
                                           uint32_t *out)
{
    uint32_t uv;
    if (p->vbat_raw_min != 0 || p->vbat_raw_max != 0) {
        if (vbat_raw < p->vbat_raw_min || vbat_raw > p->vbat_raw_max)
            return 0;
    }
    if ((uint64_t)vbat_raw * (uint64_t)p->vbat_microvolts_per_count >
        (uint64_t)0xffffffffu)
        return 0;
    uv = (uint32_t)((uint64_t)vbat_raw * (uint64_t)p->vbat_microvolts_per_count);
    *out = uv / 1000u;
    return 1;
}

/* IBAT count to milliamps. The sign mask selects the sign bit of the raw
 * 16-bit count (0 = unsigned); sign_bias is then subtracted, and the result
 * is scaled and truncated toward zero. */
static inline int32_t y35a_iopm_ps_map_amperage(uint16_t ibat_raw,
                                                const y35a_iopm_ps_policy_t *p)
{
    int32_t v = (int32_t)ibat_raw;
    int64_t ma;
    /* A nonzero bias is an offset-binary count: the raw field minus the
     * bias is the value, with no sign extension. Only a zero bias uses the
     * sign bit (two's complement); applying both would count 0x10000 twice. */
    if (p->ibat_sign_bias == 0 && (p->ibat_sign_mask & 0x8000) != 0 &&
        (v & 0x8000) != 0)
        v -= 0x10000;
    v -= (int32_t)p->ibat_sign_bias;
    ma = ((int64_t)v * (int64_t)p->ibat_ma_per_count_milli) / 1000;
    if (ma > 0x7fffffff)
        return 0x7fffffff;
    if (ma < -0x7fffffff - 1)
        return -0x7fffffff - 1;
    return (int32_t)ma;
}

/* Raw 16-bit TEMP register (two's complement) to centi-Celsius, rounded half
 * away from zero, then checked against the policy's plausibility window.
 * Returns 1 and writes centi-C when usable; returns 0 when the policy
 * encoding is UNKNOWN, the raw value is outside the window, or the result
 * cannot be represented in int32. Never guesses a unit. */
static inline int y35a_iopm_ps_map_temperature(uint16_t temp_raw,
                                               const y35a_iopm_ps_policy_t *p,
                                               int32_t *out_centi_c)
{
    int32_t raw = (int32_t)temp_raw;
    int64_t centi;
    if (temp_raw >= 0x8000u)
        raw -= 0x10000; /* two's complement, documented choice */
    switch ((y35a_iopm_ps_temp_scale_t)p->temp_scale_enum) {
    case Y35A_IOPM_PS_TEMP_SCALE_WHOLE_C:
        centi = (int64_t)raw * 100;
        break;
    case Y35A_IOPM_PS_TEMP_SCALE_DECI_C:
        centi = (int64_t)raw * 10;
        break;
    case Y35A_IOPM_PS_TEMP_SCALE_CENTI_C:
        centi = (int64_t)raw;
        break;
    case Y35A_IOPM_PS_TEMP_SCALE_DECI_K:
        centi = (int64_t)raw * 10 - 27315;
        break;
    case Y35A_IOPM_PS_TEMP_SCALE_UNKNOWN:
    default:
        return 0;
    }
    if (centi > 0x7fffffff || centi < -0x7fffffff - 1)
        return 0;
    /* Plausibility window in whole degrees C, truncated toward zero. A window
     * of 0..0 is disabled; otherwise both ends are inclusive. */
    {
        int32_t whole = (int32_t)(centi / 100);
        if (!(p->temp_min_c == 0 && p->temp_max_c == 0)) {
            if (whole < (int32_t)p->temp_min_c || whole > (int32_t)p->temp_max_c)
                return 0;
        }
    }
    *out_centi_c = (int32_t)centi;
    return 1;
}

/* Level flags come from the published percentage, and only when it is a
 * measured value: the unknown value never triggers warn, critical or fully
 * charged. */
static inline void y35a_iopm_ps_levels(y35a_iopm_ps_snapshot_t *s,
                                       const y35a_iopm_ps_policy_t *p,
                                       uint8_t charging)
{
    uint32_t rem = y35a_iopm_ps_percent(s->current_capacity, s->max_capacity);
    s->at_critical_level = (uint8_t)(rem <= p->critical_level_percent ? 1 : 0);
    s->at_warn_level = (uint8_t)(rem <= p->warn_level_percent ? 1 : 0);
    s->fully_charged = (uint8_t)((p->fully_charged_percent != 0 &&
                                  rem >= p->fully_charged_percent) ? 1 : 0);
    s->is_charging = (uint8_t)((charging && !s->fully_charged) ? 1 : 0);
}

/* Final consistency gate, applied to every result before it is returned and
 * by the charger core after its own overrides:
 *   - IsCharging=1 implies ExternalConnected=1 and AppleRawExternalConnected=1;
 *   - AppleRawExternalConnected mirrors ExternalConnected (no separate VBUS
 *     sense bit is verified on PD1502 yet);
 *   - InstantAmperage mirrors Amperage;
 *   - MaxCapacity is never 0 (the powerd MaxCapacity > 0 guard);
 *   - Temperature is never left as an unverified conversion.
 * Returns 1 when IsCharging had to be cleared, and then sets
 * Y35A_IOPM_PS_STATUS_CHARGING_WITHOUT_EXTERNAL in *status (when non-NULL). */
static inline int y35a_iopm_ps_enforce_invariants(y35a_iopm_ps_snapshot_t *s,
                                                  uint16_t *status)
{
    int cleared = 0;
    if (s == NULL)
        return 0;
    if (s->is_charging && (!s->external_connected || !s->present)) {
        s->is_charging = 0;
        cleared = 1;
        if (status != NULL)
            *status |= Y35A_IOPM_PS_STATUS_CHARGING_WITHOUT_EXTERNAL;
    }
    s->apple_raw_external_connected = (uint8_t)(s->external_connected ? 1 : 0);
    s->instant_amperage_ma = s->amperage_ma;
    if (s->max_capacity == 0u)
        s->max_capacity = Y35A_IOPM_PS_MAX_CAPACITY;
    return cleared;
}

/* Maps the two snapshots and the overrides. Never fails: an unusable input
 * becomes the safe unknown state and sets the matching status bits. */
static inline void y35a_iopm_ps_evaluate(const y35a_pm8916_bms_raw_t *bms,
                                         const y35a_pm8916_lbc_raw_t *lbc,
                                         const y35a_iopm_ps_policy_t *policy,
                                         const y35a_iopm_ps_overrides_t *ov,
                                         const y35a_iopm_ps_aux_t *aux,
                                         y35a_iopm_ps_result_t *out)
{
    y35a_iopm_ps_snapshot_t *s = &out->props;
    /* An LBC snapshot is optional (NULL). Its failure (ok == 0) never changes
     * battery presence: PD1502 disables LBC charging, so only the BMS snapshot
     * gates bms_ok. A failed LBC read is handled where the charger is derived. */
    int bms_ok = (bms != NULL && bms->ok != 0);
    int present;
    int charger_known = 0;
    int external = 0;
    int charge_capable = 0;
    int charge_active = 0;
    uint16_t status = Y35A_IOPM_PS_STATUS_OK;

    s->present = 0;
    s->external_connected = 0;
    s->apple_raw_external_connected = 0;
    s->external_charge_capable = 0;
    s->is_charging = 0;
    s->fully_charged = 0;
    s->at_warn_level = 0;
    s->at_critical_level = 0;
    s->current_capacity = Y35A_IOPM_PS_UNKNOWN_CAPACITY;
    s->max_capacity = Y35A_IOPM_PS_MAX_CAPACITY;
    s->voltage_mv = 0;
    s->amperage_ma = 0;
    s->instant_amperage_ma = 0;
    s->temperature_centi_c = Y35A_IOPM_PS_TEMP_DEFAULT_CENTI_C;
    s->cycle_count = 0;
    s->location = (int)Y35A_IOPM_PS_LOCATION_UNSPECIFIED;
    s->battery_health = Y35A_IOPM_PS_HEALTH_UNDEFINED;
    s->health_confidence = Y35A_IOPM_PS_CONFIDENCE_UNDEFINED;
    out->state = Y35A_IOPM_PS_STATE_NOT_INSTALLED;
    out->status = status;
    out->soc_known = 0;
    out->soc_valid = 0;
    out->current_capacity_pct = Y35A_IOPM_PS_SOC_UNKNOWN_PCT;
    out->voltage_known = 0;
    out->charger_known = 0;
    out->temperature_known = 0;
    out->instant_amperage_known = 0;

    if (ov != NULL) {
        s->cycle_count = ov->cycle_count;
        if (ov->location == Y35A_IOPM_PS_LOCATION_LEFT ||
            ov->location == Y35A_IOPM_PS_LOCATION_RIGHT)
            s->location = (int)ov->location;
    }

    /* v2: a NULL snapshot or a NULL policy means nothing could be read or
     * interpreted: report "no battery" with the read-failure bit instead of
     * the ambiguous present=0 / UNKNOWN / OK. */
    if (bms == NULL || policy == NULL) {
        out->state = Y35A_IOPM_PS_STATE_NOT_INSTALLED;
        out->status = (uint16_t)(Y35A_IOPM_PS_STATUS_BMS_READ_FAILED |
                                 (policy == NULL ? Y35A_IOPM_PS_STATUS_POLICY_MISSING
                                                 : Y35A_IOPM_PS_STATUS_OK));
#if Y35A_BATT_V144_VERIFIED_INPUTS_ENABLE
        if (policy != NULL && aux != NULL && aux->smb358_status_verified == 1u) {
            out->charger_known = 1;
            s->external_connected = (uint8_t)(aux->charger_online == 1u);
            s->apple_raw_external_connected = s->external_connected;
        }
#endif
        return;
    }

    /* Battery presence: a failed BMS read is reported as no battery. The
     * only exception is the explicit bring-up switch, which marks the result
     * so the production path can reject it. */
    present = (bms_ok || (ov != NULL && ov->bringup_force_present != 0)) &&
              (ov == NULL || ov->present != 0);
    if (!bms_ok) {
        status |= Y35A_IOPM_PS_STATUS_BMS_READ_FAILED;
        if (present)
            status |= Y35A_IOPM_PS_STATUS_BRINGUP_PRESENT_OVERRIDE;
    }
    s->present = (uint8_t)(present ? 1 : 0);

    /* Charger: only a confirmed source may say "external power". The
     * fallback chain is explicit: a caller-confirmed charger, then an LBC
     * bit verified by policy, otherwise the charger is reported unknown. */
#if Y35A_BATT_V144_VERIFIED_INPUTS_ENABLE
    if (aux != NULL && aux->smb358_status_verified == 1u) {
        charger_known = 1;
        external = aux->charger_online == 1u;
    }
#else
    if (aux != NULL && aux->smb358_status_verified == 1u && aux->charger_online) {
        charger_known = 1;
        external = 1;
    }
#endif
    else if (lbc != NULL && lbc->ok &&
               policy->charger_online_charge_bit != Y35A_IOPM_PS_CHG_BIT_UNKNOWN) {
        charger_known = 1;
        external = (lbc->online &
                    (uint8_t)(1u << policy->charger_online_charge_bit)) != 0;
    } else {
        status |= Y35A_IOPM_PS_STATUS_LBC_ONLINE_UNVERIFIED;
    }
    /* B1: verified external input is independent of battery presence.
     * Charging activity always requires an installed battery. */
#if Y35A_BATT_V144_VERIFIED_INPUTS_ENABLE
    external = external && (present ||
        (aux != NULL && aux->smb358_status_verified == 1u));
#else
    external = external && present;
#endif
    charge_capable = charger_known && external && present;
    charge_active = charge_capable;
#if Y35A_BATT_V144_VERIFIED_INPUTS_ENABLE
    charge_active = charge_active && bms_ok && aux != NULL &&
        aux->smb358_status_verified == 1u && aux->charger_is_charging == 1u;
#endif
    s->external_connected = (uint8_t)(external ? 1 : 0);
    s->apple_raw_external_connected = (uint8_t)(external ? 1 : 0);
    s->external_charge_capable = (uint8_t)(charge_capable ? 1 : 0);
    out->charger_known = charger_known;

    if (present) {
        y35a_iopm_ps_capacity_t pct = 0;
        uint32_t mv = 0;
        int32_t centi_c = 0;

        /* R9 is an unconditional safety correction. A successful transport
         * or a forced bench percentage is not verified SOC evidence. */
        if (!y35a_iopm_ps_v3_soc_gate_open() || !bms_ok ||
            bms->soc_verified != 1u || (ov != NULL && ov->forced)) {
            status |= Y35A_IOPM_PS_STATUS_BMS_SOC_UNVERIFIED;
        } else {
            uint16_t soc_raw = y35a_iopm_ps_u16le(bms->soc_lsb, bms->soc_msb);
            if (y35a_iopm_ps_map_soc_confirmed(soc_raw, policy, &pct)) {
                out->soc_known = 1;
            } else if (policy->soc_is_percent) {
                status |= Y35A_IOPM_PS_STATUS_BMS_SOC_OUT_OF_RANGE;
            } else {
                status |= Y35A_IOPM_PS_STATUS_BMS_SOC_UNVERIFIED;
            }
        }
        if (out->soc_known) {
            s->current_capacity = pct;
            out->soc_valid = 1;
            out->current_capacity_pct = (int32_t)pct;
        } else {
            s->current_capacity = Y35A_IOPM_PS_UNKNOWN_CAPACITY;
            status |= Y35A_IOPM_PS_STATUS_NO_USABLE_SOC;
        }

        if (y35a_iopm_ps_map_voltage(y35a_iopm_ps_u16le(bms->vbat_lsb, bms->vbat_msb),
                                     policy, &mv)) {
            s->voltage_mv = mv;
            out->voltage_known = 1;
        } else {
            status |= Y35A_IOPM_PS_STATUS_BMS_VBAT_OUT_OF_RANGE;
        }

        /* Amperage: a caller-measured value (aux.amperage_valid) wins over
         * the IBAT register; otherwise the register value is used. */
        if (aux != NULL && aux->amperage_valid) {
            s->amperage_ma = aux->amperage_ma;
            out->instant_amperage_known = 1;
        } else if (bms->ok != 0) {
            s->amperage_ma = y35a_iopm_ps_map_amperage(
                y35a_iopm_ps_u16le(bms->ibat_lsb, bms->ibat_msb), policy);
            out->instant_amperage_known = 1;
        } else {
            /* A failed BMS read leaves the IBAT bytes unread: publish 0 (unknown). */
            s->amperage_ma = 0;
            out->instant_amperage_known = 0;
        }
        s->instant_amperage_ma = s->amperage_ma;

        /* Temperature: converted only when the policy names the raw encoding
         * and the reading is inside the plausibility window. Otherwise the
         * powerd default (2000 = 20.00 C) stays and temperature_known is 0. */
        if ((y35a_iopm_ps_temp_scale_t)policy->temp_scale_enum ==
            Y35A_IOPM_PS_TEMP_SCALE_UNKNOWN) {
            status |= Y35A_IOPM_PS_STATUS_TEMP_UNVERIFIED;
        } else if (y35a_iopm_ps_map_temperature(
                       y35a_iopm_ps_u16le(bms->temp_lsb, bms->temp_msb),
                       policy, &centi_c)) {
            s->temperature_centi_c = centi_c;
            out->temperature_known = 1;
        } else {
            status |= Y35A_IOPM_PS_STATUS_TEMP_OUT_OF_RANGE;
        }

        if (aux != NULL) {
            if (aux->identity_matches)
                s->present = 1;
            if (aux->battery_health <= Y35A_IOPM_PS_HEALTH_GOOD) {
                s->battery_health = aux->battery_health;
                s->health_confidence =
                    aux->health_confidence <= Y35A_IOPM_PS_CONFIDENCE_HIGH
                        ? aux->health_confidence
                        : Y35A_IOPM_PS_CONFIDENCE_LOW;
            }
        }
        /* Identity is an observation on the BMS snapshot alone. */
        if ((aux == NULL || !aux->identity_matches) &&
            !y35a_pm8916_battery_bms_identity_matches(&bms->identity))
            status |= Y35A_IOPM_PS_STATUS_BMS_IDENTITY_MISMATCH;
    }

    if (present && out->soc_known)
        y35a_iopm_ps_levels(s, policy, (uint8_t)(charge_active ? 1 : 0));
#if Y35A_BATT_V144_VERIFIED_INPUTS_ENABLE
    else if (present)
        s->is_charging = (uint8_t)(charge_active ? 1 : 0);
#endif

    if (!present)
        out->state = Y35A_IOPM_PS_STATE_NOT_INSTALLED;
    else if (out->soc_known)
        out->state = Y35A_IOPM_PS_STATE_VALID;
    else
        out->state = Y35A_IOPM_PS_STATE_UNKNOWN;

    (void)y35a_iopm_ps_enforce_invariants(s, &status);
    out->status = status;
}

/* Short OSSymbol name for ErrorCondition. NULL means: do not set the
 * property (XNU treats a NULL symbol as no error). */
static inline const char *y35a_iopm_ps_error_condition_name(uint16_t status)
{
    if (status == Y35A_IOPM_PS_STATUS_OK)
        return NULL;
    if ((status & Y35A_IOPM_PS_STATUS_BMS_READ_FAILED) != 0)
        return "Y35aBmsReadFailed";
    if ((status & Y35A_IOPM_PS_STATUS_LBC_ONLINE_UNVERIFIED) != 0)
        return "Y35aChargerUnverified";
    if ((status & Y35A_IOPM_PS_STATUS_NO_USABLE_SOC) != 0)
        return "Y35aSocUnknown";
    return "Y35aBatteryDegraded";
}

/* Short OSSymbol name for Model, so clients can tell the source apart. */
static inline const char *y35a_iopm_ps_model_name(void)
{
    return "Y35aPM8916VM_BMS";
}

/* ---- read attempt ------------------------------------------------------- */

/* One complete read-only sample: BMS, then LBC, through the probe callbacks,
 * then the mapping above. A failed read becomes the safe unknown state and
 * carries the error code. Callers keep the previous result until a fresh
 * result is VALID. */
static inline void y35a_iopm_ps_sample(y35a_spmi_read_fn read_fn, void *ctx,
                                       const y35a_iopm_ps_policy_t *policy,
                                       const y35a_iopm_ps_overrides_t *ov,
                                       const y35a_iopm_ps_aux_t *aux,
                                       y35a_iopm_ps_sample_t *out)
{
    y35a_pm8916_bms_raw_t bms;
    y35a_pm8916_lbc_raw_t lbc;

    bms.ok = 0;
    y35a_pm8916_battery_identity_clear(&bms.identity, 0);
    lbc.ok = 0;
    y35a_pm8916_battery_identity_clear(&lbc.identity, 0);

    out->error = 0;
    out->read_ok = 0;
    if (read_fn == NULL || policy == NULL) {
        out->error = Y35A_PM8916_BATTERY_ERR_NULL;
        y35a_iopm_ps_evaluate(NULL, NULL, policy, ov, aux, &out->ps);
        return;
    }

    out->error = y35a_pm8916_battery_read_bms(read_fn, ctx, &bms);
    if (out->error != 0) {
        /* The probe keeps the callback's code in identity.error. */
        if (bms.identity.error != 0)
            out->error = bms.identity.error;
        y35a_iopm_ps_evaluate(&bms, NULL, policy, ov, aux, &out->ps);
        return;
    }
    out->error = y35a_pm8916_battery_read_lbc(read_fn, ctx, &lbc);
    if (out->error != 0 && lbc.identity.error != 0)
        out->error = lbc.identity.error;
    out->read_ok = (out->error == 0) ? 1 : 0;
    if (out->error != 0)
        lbc.ok = 0;
    y35a_iopm_ps_evaluate(&bms, &lbc, policy, ov, aux, &out->ps);
}

/* ---- one-line serialization ------------------------------------------- */

typedef struct {
    char *dst;
    size_t cap;
    size_t len;
} y35a_iopm_ps_buf_t;

static inline void y35a_iopm_ps_put_text(y35a_iopm_ps_buf_t *b, const char *s)
{
    while (*s) {
        if (b->len + 1 < b->cap)
            b->dst[b->len] = *s;
        ++b->len;
        ++s;
    }
}

static inline void y35a_iopm_ps_put_u32(y35a_iopm_ps_buf_t *b, const char *label,
                                        uint32_t v)
{
    /* Fixed size: 10 digits of a uint32_t plus NUL and slack. */
    char digits[14];
    size_t i = sizeof(digits) - 1;
    digits[i] = 0;
    do {
        digits[--i] = (char)('0' + v % 10u);
        v /= 10u;
    } while (v);
    y35a_iopm_ps_put_text(b, label);
    y35a_iopm_ps_put_text(b, digits + i);
}

static inline void y35a_iopm_ps_put_hex16(y35a_iopm_ps_buf_t *b, uint16_t v)
{
    static const char hex[] = "0123456789ABCDEF";
    char nib[5];
    int i;
    for (i = 0; i < 4; ++i)
        nib[i] = hex[(v >> (4 * (3 - i))) & 0x0fu];
    nib[4] = 0;
    y35a_iopm_ps_put_text(b, nib);
}

static inline const char *y35a_iopm_ps_state_name(y35a_iopm_ps_state_t state)
{
    switch (state) {
    case Y35A_IOPM_PS_STATE_VALID: return "valid";
    case Y35A_IOPM_PS_STATE_UNKNOWN: return "unknown";
    case Y35A_IOPM_PS_STATE_NOT_INSTALLED: return "notinstalled";
    }
    return "unknown";
}

/* Space including NUL for one power source line. */
enum { Y35A_IOPM_PS_LINE_CAP = 128 };

/* "ps state=.. inst=.. ext=.. chg=.. full=.. cap=../100 volt=.. warn=..
 * crit=.. st=..", every field in hexadecimal so status bits are readable.
 * A null result formats as "ps invalid". Returns the required length
 * excluding NUL even when truncated. */
static inline size_t y35a_iopm_ps_format(char *dst, size_t cap,
                                         const y35a_iopm_ps_result_t *r)
{
    y35a_iopm_ps_buf_t out = { dst, dst ? cap : 0, 0 };
    y35a_iopm_ps_put_text(&out, "ps");
    if (r == NULL) {
        y35a_iopm_ps_put_text(&out, " invalid");
    } else {
        y35a_iopm_ps_put_text(&out, " state=");
        y35a_iopm_ps_put_text(&out, y35a_iopm_ps_state_name(r->state));
        y35a_iopm_ps_put_text(&out, " inst=");
        y35a_iopm_ps_put_text(&out, r->props.present ? "1" : "0");
        y35a_iopm_ps_put_text(&out, " ext=");
        y35a_iopm_ps_put_text(&out, r->props.external_connected ? "1" : "0");
        y35a_iopm_ps_put_text(&out, " chg=");
        y35a_iopm_ps_put_text(&out, r->props.is_charging ? "1" : "0");
        y35a_iopm_ps_put_text(&out, " full=");
        y35a_iopm_ps_put_text(&out, r->props.fully_charged ? "1" : "0");
        y35a_iopm_ps_put_u32(&out, " cap=", r->props.current_capacity);
        y35a_iopm_ps_put_text(&out, "/");
        y35a_iopm_ps_put_u32(&out, "", r->props.max_capacity);
        y35a_iopm_ps_put_u32(&out, " volt=", r->props.voltage_mv);
        y35a_iopm_ps_put_text(&out, " warn=");
        y35a_iopm_ps_put_text(&out, r->props.at_warn_level ? "1" : "0");
        y35a_iopm_ps_put_text(&out, " crit=");
        y35a_iopm_ps_put_text(&out, r->props.at_critical_level ? "1" : "0");
        if (r->current_capacity_pct < 0)
            y35a_iopm_ps_put_text(&out, " pct=-1");
        else
            y35a_iopm_ps_put_u32(&out, " pct=", (uint32_t)r->current_capacity_pct);
        y35a_iopm_ps_put_text(&out, " st=0x");
        y35a_iopm_ps_put_hex16(&out, r->status);
    }
    if (out.cap)
        dst[out.len < out.cap ? out.len : out.cap - 1] = 0;
    return out.len;
}

#ifdef __cplusplus
} /* extern "C" */
#endif

#endif /* Y35A_IOPM_POWERSOURCE_CORE_V4_V144_H */
