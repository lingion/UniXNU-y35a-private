/*
 * y35a_pm8916_charger_bms_core_v2.h
 *
 * Pure battery-management core: PM8916 LBC charger state machine, OCV -> SoC
 * interpolation, JEITA temperature hysteresis, low-pass SoC filter with a
 * slew-rate limit, and a one-call mapping to the IOPMPowerSource property set
 * of y35a_iopm_powersource_core_v2.h.
 *
 * Derived from y35a_pm8916_charger_bms_core_v1.h (which is left untouched).
 * v2 closes the 16G102 powerd contract gaps listed in
 * KIMITK-aux-v26-and-batt-contract-gate.md section 3.2:
 *   - P0  Temperature: y35a_bms_chg_policy_t.temp_scale_enum names the raw
 *         TEMP encoding (default UNKNOWN, never assumed to be 1 C before
 *         PD1502 sampling), together with its own plausibility window
 *         temp_min_c / temp_max_c; y35a_iopm_ps_policy_t.temp_scale_enum
 *         selects the core's conversion for the published property. The
 *         result exports temp_c (whole C) and temp_centi_c (0.01 C, rounded
 *         half away from zero, valid only when temp_valid == 1), the state
 *         machine evaluates JEITA on the whole-degree reading, and to_iopm
 *         writes temperature_centi_c + temperature_known into the snapshot.
 *   - P1  y35a_bms_chg_step() takes the caller's ps_policy and uses it for
 *         SOC / VBAT / IBAT conversion instead of a hard-coded default.
 *   - P1  to_iopm enforces IsCharging=1 => ExternalConnected=1 and
 *         AppleRawExternalConnected=1; a charging state without external
 *         power is cleared and flagged.
 *
 * Scope and limits:
 *  - Zero dynamic allocation, zero STL, zero libc, zero global state.
 *  - Zero implicit SPMI / MMIO writes. This header has no callback, no bus
 *    accessor and no register accessor. It only reads caller-owned structs and
 *    writes caller-owned outputs. The charger decision is a set of FLAG BITS
 *    (current limit tier, stop-charging, alarm); turning a flag into a hardware
 *    write is the job of a future, separately reviewed writer header.
 *  - Nothing here is verified on PD1502. Every PM8916 LBC / VM_BMS status code,
 *    bit meaning, battery voltage point and thermistor parameter used below is
 *    UNVERIFIED_ON_PD1502 and lives in ONE explicit policy struct, so a wrong
 *    assumption is one field away and never hidden. Register offsets are not
 *    defined here; the raw bytes come from y35a_pm8916_battery_ro_v1.h.
 *  - Fail-safe rules: an invalid table, a NULL input or an out-of-range reading
 *    never yields a guessed percentage. The result falls back to the safe
 *    unknown value (50 %, the value y35a_iopm_powersource_core_v2.h uses) and
 *    never fabricates 100 % or the shutdown-level 0 %.
 *  - Integer only. Voltage is millivolts, current is milliamps, temperature is
 *    exported as whole degrees Celsius and as centi-Celsius (0.01 C, the
 *    powerd unit). Table voltages are strictly increasing, so SoC is
 *    monotonic in voltage and an OCV between two points is linearly
 *    interpolated with integer arithmetic.
 *
 * Data dependencies (all reused, none redefined):
 *  - y35a_pm8916_battery_ro_v1.h     raw VM_BMS / LBC snapshots, LBC EN bit
 *  - y35a_iopm_powersource_core_v2.h IOPMPowerSource policy / snapshot / result
 *  - y35a_spmi_arbiter_v2_ro_v1.h    read-only arbiter whose adapter has the
 *                                    y35a_spmi_read_fn signature. Nothing here
 *                                    calls it; it is listed for wiring order.
 *
 * Pure header, C11 / C++17 compatible, extern "C" linked.
 */
#ifndef Y35A_PM8916_CHARGER_BMS_CORE_V2_H
#define Y35A_PM8916_CHARGER_BMS_CORE_V2_H

#include <stddef.h>
#include <stdint.h>

#include "y35a_iopm_powersource_core_v4_v144.h"
#include "y35a_pm8916_battery_ro_v1.h"

/* v1 and v2 must not be included in the same translation unit. */
#ifdef Y35A_PM8916_CHARGER_BMS_CORE_V1_H
#error "y35a_pm8916_charger_bms_core_v2.h and y35a_pm8916_charger_bms_core_v1.h cannot be included together"
#endif

#ifdef __cplusplus
extern "C" {
#endif

/* ---- error codes (same negative range as the probe header) -------------- */

#define Y35A_BMS_CHG_ERR_NULL ((int)-2101)
#define Y35A_BMS_CHG_ERR_TABLE ((int)-2102)
#define Y35A_BMS_CHG_ERR_RANGE ((int)-2103)
#define Y35A_BMS_CHG_ERR_STATE ((int)-2104)
#define Y35A_BMS_CHG_ERR_POLICY ((int)-2105)

/* ---- charger state ------------------------------------------------------ */

typedef enum {
    Y35A_BMS_CHG_DISCHARGING = 0,
    Y35A_BMS_CHG_TRICKLE = 1,
    Y35A_BMS_CHG_PRECHARGE = 2,
    Y35A_BMS_CHG_FAST_CC = 3,
    Y35A_BMS_CHG_CV_TAPER = 4,
    Y35A_BMS_CHG_FULL = 5,
    Y35A_BMS_CHG_FAULT_TEMP = 6,
    Y35A_BMS_CHG_FAULT_OVP = 7
} y35a_bms_chg_state_t;

/* The state field is written by plain assignment (always a validated
 * enumerator) and read through its bytes. A caller-owned context can be
 * corrupted, and loading an out-of-range value as an enum is undefined (a
 * sanitizer reports the enum load). unsigned char is allowed to alias any
 * object type, so the byte reads are defined in C11 and C++17. A state is
 * accepted only when byte 0 is a defined enumerator (0..FAULT_OVP) and every
 * remaining byte of the enum object is zero, which is the representation of
 * those enumerators on the targets this code runs on. y35a_bms_chg_step
 * rejects a context whose state bytes fail the check (ERR_STATE), so a
 * corrupted state is data that is never loaded as an enum. */
#define Y35A_BMS_CHG_STATE_INVALID ((uint8_t)0xFFu)

static inline uint8_t y35a_bms_chg_state_read(const y35a_bms_chg_state_t *s)
{
    const unsigned char *b = (const unsigned char *)(const void *)s;
    size_t i;
    size_t n = sizeof(y35a_bms_chg_state_t);
    if (n == 0u || b[0] > (unsigned char)Y35A_BMS_CHG_FAULT_OVP)
        return Y35A_BMS_CHG_STATE_INVALID;
    for (i = 1u; i < n; ++i) {
        if (b[i] != 0u)
            return Y35A_BMS_CHG_STATE_INVALID;
    }
    return (uint8_t)b[0];
}

/* PM8916 LBC CHG_STATUS codes. UNVERIFIED_ON_PD1502: the Linux qcom-spmi-pmic
 * LBC map documents TRICKLE, FAST and TAPER codes but no preconditioning code,
 * so PRECHARGE is decided from voltage, never from a status code. The RO
 * snapshot y35a_pm8916_lbc_raw_t carries no status byte, so the code is an
 * explicit input of y35a_bms_chg_step; OFF means "no usable status byte". */
#define Y35A_BMS_CHG_PMIC_STATUS_OFF ((uint8_t)0)
#define Y35A_BMS_CHG_PMIC_STATUS_TRICKLE ((uint8_t)1)
#define Y35A_BMS_CHG_PMIC_STATUS_FAST ((uint8_t)2)
#define Y35A_BMS_CHG_PMIC_STATUS_TAPER ((uint8_t)3)
#define Y35A_BMS_CHG_PMIC_STATUS_INHIBIT ((uint8_t)4) /* not charging */
#define Y35A_BMS_CHG_PMIC_STATUS_PAUSE ((uint8_t)5)   /* charging paused */

/* Flags set by the state machine. Flags only; no hardware command. */
#define Y35A_BMS_CHG_FLAG_NONE ((uint16_t)0u)
#define Y35A_BMS_CHG_FLAG_BMS_READ_FAILED ((uint16_t)(1u << 0))
#define Y35A_BMS_CHG_FLAG_LBC_READ_FAILED ((uint16_t)(1u << 1))
#define Y35A_BMS_CHG_FLAG_CHARGER_UNVERIFIED ((uint16_t)(1u << 2))
#define Y35A_BMS_CHG_FLAG_STATUS_UNKNOWN ((uint16_t)(1u << 3))
#define Y35A_BMS_CHG_FLAG_OVP ((uint16_t)(1u << 4))
#define Y35A_BMS_CHG_FLAG_OVP_CLEARED ((uint16_t)(1u << 5)) /* step left OVP */
#define Y35A_BMS_CHG_FLAG_TEMP_COLD_STOP ((uint16_t)(1u << 6))
#define Y35A_BMS_CHG_FLAG_TEMP_COOL_REDUCE ((uint16_t)(1u << 7))
#define Y35A_BMS_CHG_FLAG_TEMP_WARM_REDUCE ((uint16_t)(1u << 8))
#define Y35A_BMS_CHG_FLAG_TEMP_HOT_STOP ((uint16_t)(1u << 9))
#define Y35A_BMS_CHG_FLAG_TEMP_INVALID ((uint16_t)(1u << 10))
#define Y35A_BMS_CHG_FLAG_BMS_SOC_UNUSABLE ((uint16_t)(1u << 11))
#define Y35A_BMS_CHG_FLAG_OCV_UNAVAILABLE ((uint16_t)(1u << 12))
#define Y35A_BMS_CHG_FLAG_OCV_OUT_OF_WINDOW ((uint16_t)(1u << 13))
#define Y35A_BMS_CHG_FLAG_CV_TIMEOUT ((uint16_t)(1u << 14))
#define Y35A_BMS_CHG_FLAG_SLEW_LIMITED ((uint16_t)(1u << 15))

/* ---- integer helpers ---------------------------------------------------- */

static inline int64_t y35a_bms_chg_clamp64(int64_t v, int64_t lo, int64_t hi)
{
    if (v < lo)
        return lo;
    if (v > hi)
        return hi;
    return v;
}

/* Divides n / d (d > 0) to the nearest integer, half away from zero. The
 * quotient is split into a 32-bit part and the final rounding step before the
 * cast, so no intermediate can overflow int64 for any int32 inputs. */
static inline int32_t y35a_bms_chg_div_round(int64_t n, int64_t d)
{
    int64_t q;
    int64_t r;
    if (n >= 0) {
        q = n / d;
        r = n % d;
        return (int32_t)(q + (r >= d - r ? 1 : 0));
    }
    q = -n / d;
    r = -n % d;
    return (int32_t)(-(q + (r >= d - r ? 1 : 0)));
}

/* ---- OCV -> SoC table --------------------------------------------------- */

#define Y35A_BMS_CHG_TABLE_MAX_POINTS 32u

/* One table point: OCV in millivolts, SoC in whole percent. UNVERIFIED_ON_PD1502:
 * the numbers are caller-supplied. A single-cell Li-ion curve is a typical
 * shape, not a PD1502 measurement. */
typedef struct {
    int32_t voltage_mv;
    int32_t soc_percent;
} y35a_bms_chg_ocv_point_t;

typedef struct {
    const y35a_bms_chg_ocv_point_t *points;
    size_t count;
} y35a_bms_chg_ocv_table_t;

/* Accepts a table only when points != NULL, 2 <= count <= MAX_POINTS, every
 * point is inside soc_range_lo..soc_range_hi, voltages are STRICTLY increasing
 * and SoC values are strictly increasing. Returns Y35A_BMS_CHG_ERR_NULL for a
 * NULL table or point array, Y35A_BMS_CHG_ERR_RANGE for a bad range,
 * Y35A_BMS_CHG_ERR_TABLE for every other rejection. */
static inline int y35a_bms_chg_ocv_table_validate(const y35a_bms_chg_ocv_table_t *t,
                                                  int32_t soc_range_lo,
                                                  int32_t soc_range_hi)
{
    size_t i;
    if (t == NULL || t->points == NULL)
        return Y35A_BMS_CHG_ERR_NULL;
    if (soc_range_lo < 0 || soc_range_hi > 100 || soc_range_lo >= soc_range_hi)
        return Y35A_BMS_CHG_ERR_RANGE;
    if (t->count < 2u || t->count > Y35A_BMS_CHG_TABLE_MAX_POINTS)
        return Y35A_BMS_CHG_ERR_TABLE;
    for (i = 0; i < t->count; ++i) {
        const y35a_bms_chg_ocv_point_t *p = &t->points[i];
        if (p->soc_percent < soc_range_lo || p->soc_percent > soc_range_hi)
            return Y35A_BMS_CHG_ERR_TABLE;
        if (i > 0u) {
            const y35a_bms_chg_ocv_point_t *q = &t->points[i - 1u];
            if (p->voltage_mv <= q->voltage_mv)
                return Y35A_BMS_CHG_ERR_TABLE;
            if (p->soc_percent <= q->soc_percent)
                return Y35A_BMS_CHG_ERR_TABLE;
        }
    }
    return 0;
}

/* Returns 1 when the table passes validation with the 0..100 range. */
static inline int y35a_bms_chg_ocv_table_ok(const y35a_bms_chg_ocv_table_t *t)
{
    return y35a_bms_chg_ocv_table_validate(t, 0, 100) == 0;
}

/* Piecewise linear interpolation of SoC (whole percent, rounded half away
 * from zero) at ocv_mv, clamped to 0..100 % and to the table ends. The table
 * is re-validated on every call; an invalid table or a NULL out returns
 * nonzero and never writes *out. A voltage outside [first, last] is clamped,
 * never extrapolated. */
static inline int y35a_bms_chg_ocv_interp(const y35a_bms_chg_ocv_table_t *t,
                                          int32_t ocv_mv,
                                          uint8_t *out_percent)
{
    size_t i;
    size_t hi;
    int rc;
    int64_t num;
    int64_t den;
    int32_t pct;
    if (out_percent == NULL)
        return Y35A_BMS_CHG_ERR_NULL;
    rc = y35a_bms_chg_ocv_table_validate(t, 0, 100);
    if (rc != 0)
        return rc;
    if (ocv_mv <= t->points[0].voltage_mv) {
        pct = t->points[0].soc_percent;
    } else if (ocv_mv >= t->points[t->count - 1u].voltage_mv) {
        pct = t->points[t->count - 1u].soc_percent;
    } else {
        hi = 1u;
        while (hi + 1u < t->count && t->points[hi].voltage_mv < ocv_mv)
            ++hi;
        i = hi - 1u;
        den = (int64_t)t->points[hi].voltage_mv - (int64_t)t->points[i].voltage_mv;
        num = ((int64_t)t->points[hi].soc_percent - (int64_t)t->points[i].soc_percent) *
              ((int64_t)ocv_mv - (int64_t)t->points[i].voltage_mv);
        pct = t->points[i].soc_percent + y35a_bms_chg_div_round(num, den);
    }
    pct = (int32_t)y35a_bms_chg_clamp64(pct, 0, 100);
    *out_percent = (uint8_t)pct;
    return 0;
}

/* ---- policy (every value UNVERIFIED_ON_PD1502) -------------------------- */

typedef struct {
    /* LBC ONLINE bit of raw lbc.online that means "charger present". */
    uint8_t charger_online_bit;
    /* LBC CHG_STATUS code -> state. */
    uint8_t pmic_trickle_code;
    uint8_t pmic_fast_code;
    uint8_t pmic_taper_code;
    uint8_t pmic_inhibit_code;
    uint8_t pmic_pause_code;
    /* Discharge current at or above this magnitude (mA) counts as a discharge
     * even when the charger is present. 0 disables the check. */
    uint32_t discharge_current_ma;

    /* Voltage bands (mV), low to high:
     *   <= trickle_max             TRICKLE
     *   (trickle_max, precharge]   PRECHARGE
     *   > precharge_max            FAST_CC, CV_TAPER or FULL from the status
     * An over-voltage cut-off is hardware protection. A reading at or above
     * ovp_mv is reported as FAULT_OVP for one evaluation; the next step leaves
     * it again (flag OVP_CLEARED) because this header cannot write hardware. */
    int32_t trickle_max_mv;
    int32_t precharge_max_mv;
    int32_t cv_start_mv;
    int32_t full_mv;
    int32_t ovp_mv;
    /* OCV plausibility window (mV) for a single cell. 0 disables a bound. */
    int32_t ocv_min_mv;
    int32_t ocv_max_mv;

    /* Optional SoC table for OCV estimation. NULL: OCV is unavailable. */
    const y35a_bms_chg_ocv_table_t *ocv_table;

    /* JEITA hysteresis, whole degrees Celsius. Enter a band at or beyond the
     * enter edge, leave it at or beyond the exit edge (the exit edge is
     * closer to the normal band). Typical Li-ion numbers, UNVERIFIED_ON_PD1502:
     *   cold_stop 0 < cool_enter 10 < cool_exit 15 <= warm_exit 40
     *   < warm_enter 45 < hot_stop 60 */
    int16_t jeita_cold_stop_c;
    int16_t jeita_cool_enter_c;
    int16_t jeita_cool_exit_c;
    int16_t jeita_warm_exit_c;
    int16_t jeita_warm_enter_c;
    int16_t jeita_hot_stop_c;
    int16_t temp_min_c;           /* plausibility window of a reading */
    int16_t temp_max_c;
    /* Encoding of the raw 16-bit TEMP register (y35a_iopm_ps_temp_scale_t).
     * UNKNOWN (the default) means the raw value is not converted: the JEITA
     * evaluation then sees an invalid temperature and stops charging. The
     * encoding must not be assumed to be 1 C before PD1502 sampling. This is
     * the encoding the state machine uses; set the same value on the
     * IOPMPowerSource policy so the published Temperature matches. */
    uint8_t temp_scale_enum;
    uint8_t cool_current_pct;     /* current limit tier, 1..99 */
    uint8_t warm_current_pct;     /* current limit tier, 1..99 */
    /* A taper-status reading becomes FULL when the filtered SoC is at or
     * above cv_taper_soc_percent. 0 disables (taper stays CV_TAPER). */
    uint8_t cv_taper_soc_percent;
    /* Published as fully_charged when the state is FULL, or when a charge is
     * complete and SoC is at or above this value. 0 disables the SoC check. */
    uint8_t fully_charged_percent;

    /* Filter: alpha = filter_alpha_num / filter_alpha_den, 0 < num < den.
     * slew_limit_percent = 0 disables the slew limit. */
    uint32_t filter_alpha_num;
    uint32_t filter_alpha_den;
    uint8_t slew_limit_percent;
    /* Steps to stay in CV_TAPER before CV_TIMEOUT is flagged. */
    uint32_t cv_timeout_samples;
} y35a_bms_chg_policy_t;

/* Fills a usable default policy. Every threshold is UNVERIFIED_ON_PD1502. */
static inline void y35a_bms_chg_policy_default(y35a_bms_chg_policy_t *p)
{
    if (p == NULL)
        return;
    p->charger_online_bit = Y35A_IOPM_PS_CHG_BIT_UNKNOWN;
    p->pmic_trickle_code = Y35A_BMS_CHG_PMIC_STATUS_TRICKLE;
    p->pmic_fast_code = Y35A_BMS_CHG_PMIC_STATUS_FAST;
    p->pmic_taper_code = Y35A_BMS_CHG_PMIC_STATUS_TAPER;
    p->pmic_inhibit_code = Y35A_BMS_CHG_PMIC_STATUS_INHIBIT;
    p->pmic_pause_code = Y35A_BMS_CHG_PMIC_STATUS_PAUSE;
    p->discharge_current_ma = 0u;
    p->trickle_max_mv = 3000;
    p->precharge_max_mv = 3400;
    p->cv_start_mv = 4200;
    p->full_mv = 4350;
    p->ovp_mv = 4600;
    p->ocv_min_mv = 2700;
    p->ocv_max_mv = 4500;
    p->ocv_table = NULL;
    p->jeita_cold_stop_c = 0;
    p->jeita_cool_enter_c = 10;
    p->jeita_cool_exit_c = 15;
    p->jeita_warm_exit_c = 40;
    p->jeita_warm_enter_c = 45;
    p->jeita_hot_stop_c = 60;
    p->temp_min_c = -40;
    p->temp_max_c = 85;
    p->temp_scale_enum = (uint8_t)Y35A_IOPM_PS_TEMP_SCALE_UNKNOWN;
    p->cool_current_pct = 50u;
    p->warm_current_pct = 50u;
    p->cv_taper_soc_percent = 99u;
    p->fully_charged_percent = 99u;
    p->filter_alpha_num = 1u;
    p->filter_alpha_den = 4u;
    p->slew_limit_percent = 3u;
    p->cv_timeout_samples = 600u;
}

/* Validates ordering and ranges. Returns 1 when usable. The five PMIC status
 * codes must be pairwise distinct and none may equal Y35A_BMS_CHG_PMIC_STATUS_OFF,
 * which means "no usable status byte". */
static inline int y35a_bms_chg_policy_valid(const y35a_bms_chg_policy_t *p)
{
    uint8_t codes[5];
    size_t i;
    size_t j;
    if (p == NULL)
        return 0;
    if (p->charger_online_bit != Y35A_IOPM_PS_CHG_BIT_UNKNOWN && p->charger_online_bit > 7u)
        return 0;
    codes[0] = p->pmic_trickle_code;
    codes[1] = p->pmic_fast_code;
    codes[2] = p->pmic_taper_code;
    codes[3] = p->pmic_inhibit_code;
    codes[4] = p->pmic_pause_code;
    for (i = 0; i < 5u; ++i) {
        if (codes[i] == Y35A_BMS_CHG_PMIC_STATUS_OFF)
            return 0;
        for (j = i + 1u; j < 5u; ++j) {
            if (codes[i] == codes[j])
                return 0;
        }
    }
    if (p->trickle_max_mv <= 0 || p->trickle_max_mv >= p->precharge_max_mv ||
        p->precharge_max_mv >= p->cv_start_mv || p->cv_start_mv >= p->full_mv ||
        p->full_mv >= p->ovp_mv)
        return 0;
    if (p->ocv_min_mv < 0 || p->ocv_max_mv < 0 ||
        (p->ocv_min_mv != 0 && p->ocv_max_mv != 0 && p->ocv_min_mv >= p->ocv_max_mv))
        return 0;
    if (p->jeita_cold_stop_c >= p->jeita_cool_enter_c ||
        p->jeita_cool_enter_c >= p->jeita_cool_exit_c ||
        p->jeita_cool_exit_c > p->jeita_warm_exit_c ||
        p->jeita_warm_exit_c >= p->jeita_warm_enter_c ||
        p->jeita_warm_enter_c >= p->jeita_hot_stop_c)
        return 0;
    if (p->temp_min_c > p->temp_max_c || p->jeita_cold_stop_c < p->temp_min_c ||
        p->jeita_hot_stop_c > p->temp_max_c)
        return 0;
    if (p->temp_scale_enum > (uint8_t)Y35A_IOPM_PS_TEMP_SCALE_DECI_K)
        return 0;
    if (p->cool_current_pct == 0u || p->cool_current_pct >= 100u ||
        p->warm_current_pct == 0u || p->warm_current_pct >= 100u)
        return 0;
    if (p->cv_taper_soc_percent > 100u || p->fully_charged_percent > 100u)
        return 0;
    if (p->filter_alpha_num == 0u || p->filter_alpha_num >= p->filter_alpha_den ||
        p->filter_alpha_den > 0x10000u)
        return 0;
    if (p->ocv_table != NULL && !y35a_bms_chg_ocv_table_ok(p->ocv_table))
        return 0;
    return 1;
}

/* ---- filtered SoC ------------------------------------------------------- */

typedef struct {
    uint8_t soc;          /* published, slew-limited, 0..100 */
    uint8_t slew_limited; /* 1 when the slew limit moved soc this step */
    uint8_t reserved;
} y35a_bms_chg_filter_result_t;

/* One low-pass step followed by a slew-rate limit. raw_soc outside 0..100 is
 * rejected with Y35A_BMS_CHG_ERR_RANGE and *state is left unchanged.
 * next = *state + (raw_soc - *state) * alpha_num / alpha_den, evaluated in
 * integers with the product truncated toward zero (the remainder is dropped
 * every step), so the state settles a few percent short of the input instead
 * of converging on it. The slew limit is then applied in both directions.
 * *state is always a value the filter actually reached: seeding is done by
 * the caller (the state machine) and is not slew limited. Filtering alone
 * never reaches 100 % unless raw_soc itself is 100. */
static inline int y35a_bms_chg_filter_step(uint8_t *state, uint8_t raw_soc,
                                           uint32_t alpha_num, uint32_t alpha_den,
                                           uint8_t slew_limit_percent,
                                           y35a_bms_chg_filter_result_t *out)
{
    int64_t next;
    int64_t delta;
    if (state == NULL || out == NULL)
        return Y35A_BMS_CHG_ERR_NULL;
    if (raw_soc > 100u || alpha_num == 0u || alpha_num >= alpha_den || alpha_den > 0x10000u)
        return Y35A_BMS_CHG_ERR_RANGE;
    if (*state > 100u)
        return Y35A_BMS_CHG_ERR_STATE;
    next = (int64_t)*state +
           (((int64_t)raw_soc - (int64_t)*state) * (int64_t)alpha_num) /
               (int64_t)alpha_den;
    next = y35a_bms_chg_clamp64(next, 0, 100);
    out->slew_limited = 0u;
    if (slew_limit_percent != 0u) {
        delta = next - (int64_t)*state;
        if (delta > (int64_t)slew_limit_percent) {
            next = (int64_t)*state + (int64_t)slew_limit_percent;
            out->slew_limited = 1u;
        } else if (delta < -(int64_t)slew_limit_percent) {
            next = (int64_t)*state - (int64_t)slew_limit_percent;
            out->slew_limited = 1u;
        }
    }
    *state = (uint8_t)y35a_bms_chg_clamp64(next, 0, 100);
    out->soc = *state;
    return 0;
}

/* ---- JEITA temperature hysteresis --------------------------------------- */

#define Y35A_BMS_CHG_TEMP_COLD_STOP ((uint8_t)0)
#define Y35A_BMS_CHG_TEMP_COOL ((uint8_t)1)
#define Y35A_BMS_CHG_TEMP_NORMAL ((uint8_t)2)
#define Y35A_BMS_CHG_TEMP_WARM ((uint8_t)3)
#define Y35A_BMS_CHG_TEMP_HOT_STOP ((uint8_t)4)

typedef struct {
    uint8_t band;           /* Y35A_BMS_CHG_TEMP_*; COLD_STOP when invalid */
    uint8_t current_pct;    /* 0 = stop, 1..99 = reduced tier, 100 = full */
    uint8_t stop_charge;    /* flag: charging must stop */
    uint8_t reduce_current; /* flag: current limit tier applies */
    uint8_t valid;          /* 1 when temp_c was inside the plausibility window */
} y35a_bms_chg_temp_result_t;

/* Hysteresis in both directions:
 *   COLD_STOP (<= cold_stop) <-> COOL (< cool_enter / >= cool_exit) <-> NORMAL
 *   NORMAL <-> WARM (>= warm_enter / < warm_exit) <-> HOT_STOP (>= hot_stop)
 * HOT_STOP is released only after the cell has cooled back to the warm tier
 * (temp <= warm_enter), so a reading just under hot_stop stays in HOT_STOP.
 * A reading outside [temp_min_c, temp_max_c] is invalid: stop_charge = 1,
 * valid = 0, band reports COLD_STOP as the safe stop band, and the hysteresis
 * state is kept unchanged for the next valid reading. No hardware is touched;
 * the flags are outputs only. */
static inline int y35a_bms_chg_temp_eval(uint8_t *band_state, int16_t temp_c,
                                         const y35a_bms_chg_policy_t *p,
                                         y35a_bms_chg_temp_result_t *out)
{
    uint8_t band;
    if (band_state == NULL || p == NULL || out == NULL)
        return Y35A_BMS_CHG_ERR_NULL;
    if (!y35a_bms_chg_policy_valid(p))
        return Y35A_BMS_CHG_ERR_POLICY;
    if (*band_state > Y35A_BMS_CHG_TEMP_HOT_STOP)
        return Y35A_BMS_CHG_ERR_STATE;
    band = *band_state;
    out->current_pct = 100u;
    out->stop_charge = 0u;
    out->reduce_current = 0u;
    out->valid = 1u;

    if (temp_c < p->temp_min_c || temp_c > p->temp_max_c) {
        out->band = Y35A_BMS_CHG_TEMP_COLD_STOP;
        out->current_pct = 0u;
        out->stop_charge = 1u;
        out->valid = 0u;
        return 0;
    }

    if (temp_c <= p->jeita_cold_stop_c) {
        band = Y35A_BMS_CHG_TEMP_COLD_STOP;
    } else if (temp_c >= p->jeita_hot_stop_c) {
        band = Y35A_BMS_CHG_TEMP_HOT_STOP;
    } else if (band == Y35A_BMS_CHG_TEMP_COLD_STOP || band == Y35A_BMS_CHG_TEMP_COOL) {
        band = temp_c >= p->jeita_cool_exit_c ? Y35A_BMS_CHG_TEMP_NORMAL : Y35A_BMS_CHG_TEMP_COOL;
    } else if (band == Y35A_BMS_CHG_TEMP_HOT_STOP) {
        /* HOT_STOP holds until the cell has cooled to the warm tier. */
        if (temp_c > p->jeita_warm_enter_c)
            band = Y35A_BMS_CHG_TEMP_HOT_STOP;
        else
            band = temp_c < p->jeita_warm_exit_c ? Y35A_BMS_CHG_TEMP_NORMAL
                                                 : Y35A_BMS_CHG_TEMP_WARM;
    } else if (band == Y35A_BMS_CHG_TEMP_WARM) {
        band = temp_c < p->jeita_warm_exit_c ? Y35A_BMS_CHG_TEMP_NORMAL : Y35A_BMS_CHG_TEMP_WARM;
    } else if (temp_c < p->jeita_cool_enter_c) {
        band = Y35A_BMS_CHG_TEMP_COOL;
    } else if (temp_c >= p->jeita_warm_enter_c) {
        band = Y35A_BMS_CHG_TEMP_WARM;
    } else {
        band = Y35A_BMS_CHG_TEMP_NORMAL;
    }
    *band_state = band;
    out->band = band;
    if (band == Y35A_BMS_CHG_TEMP_COLD_STOP || band == Y35A_BMS_CHG_TEMP_HOT_STOP) {
        out->current_pct = 0u;
        out->stop_charge = 1u;
    } else if (band == Y35A_BMS_CHG_TEMP_COOL) {
        out->current_pct = p->cool_current_pct;
        out->reduce_current = 1u;
    } else if (band == Y35A_BMS_CHG_TEMP_WARM) {
        out->current_pct = p->warm_current_pct;
        out->reduce_current = 1u;
    }
    return 0;
}

/* ---- state machine ------------------------------------------------------ */

/* Charger context. All state lives in this caller-owned struct. */
typedef struct {
    y35a_bms_chg_state_t state;
    uint8_t temp_band;       /* JEITA hysteresis band */
    uint8_t soc_filtered;    /* low-pass + slew-limited SoC */
    uint8_t soc_initialized; /* 0: filter not seeded yet */
    uint8_t ovp_active;      /* 0: no over-voltage on the previous step */
    uint16_t flags;          /* Y35A_BMS_CHG_FLAG_* of the last step */
    uint32_t steps;
    uint32_t cv_samples;     /* consecutive steps in CV_TAPER */
} y35a_bms_chg_ctx_t;

#define Y35A_BMS_CHG_SOC_SOURCE_NONE ((uint8_t)0)
#define Y35A_BMS_CHG_SOC_SOURCE_BMS ((uint8_t)1)
#define Y35A_BMS_CHG_SOC_SOURCE_OCV ((uint8_t)2)

typedef struct {
    y35a_bms_chg_state_t state;  /* state after this step */
    y35a_bms_chg_state_t previous; /* state before this step */
    uint8_t temp_band;
    uint8_t temp_current_pct;    /* 0 stop, 1..99 reduced tier, 100 full */
    uint8_t stop_charge;         /* flag only */
    uint8_t charge_allowed;      /* 1: state is TRICKLE..CV_TAPER and no stop flag */
    uint8_t soc_filtered;        /* filtered SoC; safe unknown (50) when not known */
    uint8_t soc_known;           /* 1: soc_filtered is a measured value */
    uint8_t soc_source;          /* Y35A_BMS_CHG_SOC_SOURCE_* */
    uint8_t raw_soc;             /* SoC before filtering */
    uint8_t fully_charged_percent; /* policy threshold echoed for the mapping */
    uint8_t temp_valid;
    /* v2: temperature exported for the IOPMPowerSource mapping. temp_centi_c
     * is the 0.01 C (centi-Celsius, powerd) value; temp_c is the whole-degree
     * value (temp_centi_c rounded half away from zero). Both are valid only
     * when temp_valid == 1; otherwise they are 0 and the mapping publishes
     * the powerd default (2000 = 20.00 C). */
    int32_t temp_c;
    int32_t temp_centi_c;
    uint16_t flags;
    uint32_t steps;
} y35a_bms_chg_result_t;

static inline void y35a_bms_chg_ctx_init(y35a_bms_chg_ctx_t *c)
{
    if (c == NULL)
        return;
    /* Full-width write of a valid enumerator: the whole state field, not only
     * its first byte, so an uninitialised caller context cannot keep garbage
     * in the high bytes of the enum. */
    c->state = Y35A_BMS_CHG_DISCHARGING;
    c->temp_band = Y35A_BMS_CHG_TEMP_NORMAL;
    c->soc_filtered = (uint8_t)Y35A_IOPM_PS_UNKNOWN_CAPACITY;
    c->soc_initialized = 0u;
    c->ovp_active = 0u;
    c->flags = Y35A_BMS_CHG_FLAG_NONE;
    c->steps = 0u;
    c->cv_samples = 0u;
}

static inline int y35a_bms_chg_state_is_charging(y35a_bms_chg_state_t s)
{
    return s == Y35A_BMS_CHG_TRICKLE || s == Y35A_BMS_CHG_PRECHARGE ||
           s == Y35A_BMS_CHG_FAST_CC || s == Y35A_BMS_CHG_CV_TAPER;
}

static inline int y35a_bms_chg_state_is_fault(y35a_bms_chg_state_t s)
{
    return s == Y35A_BMS_CHG_FAULT_TEMP || s == Y35A_BMS_CHG_FAULT_OVP;
}

/* LBC status code -> "charging status" observation:
 *   0 none, 1 trickle, 2 fast, 3 taper, 4 inhibit (not charging),
 *   5 pause, 6 unknown code. */
static inline int y35a_bms_chg_decode_pmic_status(uint8_t code,
                                                  const y35a_bms_chg_policy_t *p)
{
    if (code == p->pmic_trickle_code)
        return 1;
    if (code == p->pmic_fast_code)
        return 2;
    if (code == p->pmic_taper_code)
        return 3;
    if (code == p->pmic_inhibit_code)
        return 4;
    if (code == p->pmic_pause_code)
        return 5;
    if (code == Y35A_BMS_CHG_PMIC_STATUS_OFF)
        return 0;
    return 6;
}

/* One evaluation from read-only snapshots. bms must be non-NULL and complete
 * (bms->ok); a NULL or failed bms does not move the state machine. lbc may be
 * NULL or failed: the charger is then unknown, which never counts as
 * "charging". lbc_chg_status is the LBC charge-status code (UNVERIFIED_ON_PD1502
 * register location); Y35A_BMS_CHG_PMIC_STATUS_OFF means no usable code, and
 * any code that is neither in the policy nor OFF is flagged STATUS_UNKNOWN and
 * never guessed.
 *
 * v2: ps_policy is the caller's IOPMPowerSource policy and is the ONE
 * conversion source for SOC / VBAT / IBAT, the same policy that
 * y35a_bms_chg_to_iopm() uses, so the state machine and the published
 * properties can never disagree on a unit. A NULL ps_policy returns
 * Y35A_BMS_CHG_ERR_NULL, an invalid one Y35A_BMS_CHG_ERR_POLICY, and neither
 * moves the state machine.
 *
 * Temperature: the raw TEMP register is converted with p->temp_scale_enum
 * and checked against p->temp_min_c / p->temp_max_c (never guessed); the
 * JEITA evaluation runs on the whole-degree value rounded half away from
 * zero. An UNKNOWN encoding or an out-of-window reading is an invalid
 * temperature (temp_valid = 0, FLAG_TEMP_INVALID, FAULT_TEMP), and the
 * hysteresis band is kept unchanged.
 *
 * Priority, highest first:
 *   1. bms read failed: keep state, flag BMS_READ_FAILED, SoC unknown
 *   2. vbatt >= ovp_mv: FAULT_OVP (cleared on the next step, flag OVP_CLEARED)
 *   3. JEITA cold/hot stop, or temperature outside the plausibility window:
 *      FAULT_TEMP
 *   4. no confirmed charger, or discharge current at/above the limit: DISCHARGING
 *   5. LBC status inhibit/pause: DISCHARGING
 *   6. trickle code or vbatt <= trickle_max: TRICKLE
 *   7. vbatt <= precharge_max: PRECHARGE
 *   8. fast code: FAST_CC
 *   9. taper code: FULL when filtered SoC >= cv_taper_soc_percent, else
 *      CV_TAPER (CV_TIMEOUT after cv_timeout_samples steps)
 *  10. vbatt >= full_mv: FULL
 *  11. no status byte: FAST_CC below cv_start_mv, else CV_TAPER
 *  12. any other code: keep the previous state, flag STATUS_UNKNOWN
 * Output flags only; no hardware is touched. */
static inline int y35a_bms_chg_step(y35a_bms_chg_ctx_t *ctx,
                                    const y35a_pm8916_bms_raw_t *bms,
                                    const y35a_pm8916_lbc_raw_t *lbc,
                                    uint8_t lbc_chg_status,
                                    const y35a_bms_chg_policy_t *p,
                                    const y35a_iopm_ps_policy_t *ps_policy,
                                    y35a_bms_chg_result_t *out)
{
    y35a_bms_chg_temp_result_t t;
    y35a_bms_chg_filter_result_t f;
    y35a_bms_chg_state_t prev;
    uint8_t next_raw; /* the state enum is read as a byte: a corrupted value is data, not UB */
    uint16_t flags = Y35A_BMS_CHG_FLAG_NONE;
    int charger_known = 0;
    int charger = 0;
    int pmic;
    int32_t vbatt_mv = -1; /* -1: VBAT unusable (overflows 32-bit mV) */
    int32_t ibat_ma;
    int32_t temp_centi_c = 0;
    int32_t temp_c = 0;
    uint32_t mv_tmp;
    y35a_iopm_ps_capacity_t cap_tmp = 0u;
    uint8_t raw_soc = 0u;
    uint8_t soc_known = 0u;
    uint8_t soc_source = Y35A_BMS_CHG_SOC_SOURCE_NONE;

    if (ctx == NULL || p == NULL || ps_policy == NULL || out == NULL)
        return Y35A_BMS_CHG_ERR_NULL;
    if (!y35a_bms_chg_policy_valid(p) || !y35a_iopm_ps_policy_valid(ps_policy))
        return Y35A_BMS_CHG_ERR_POLICY;
    next_raw = y35a_bms_chg_state_read(&ctx->state);
    if (next_raw > (uint8_t)Y35A_BMS_CHG_FAULT_OVP ||
        ctx->temp_band > Y35A_BMS_CHG_TEMP_HOT_STOP ||
        ctx->soc_filtered > 100u ||
        ctx->soc_initialized > 1u || ctx->ovp_active > 1u)
        return Y35A_BMS_CHG_ERR_STATE;

    prev = (y35a_bms_chg_state_t)next_raw;
    out->previous = prev;
    out->state = prev;
    out->temp_band = ctx->temp_band;
    out->temp_current_pct = 100u;
    out->stop_charge = 0u;
    out->charge_allowed = 0u;
    out->soc_filtered = ctx->soc_filtered;
    out->soc_known = 0u;
    out->soc_source = Y35A_BMS_CHG_SOC_SOURCE_NONE;
    out->raw_soc = 0u;
    out->fully_charged_percent = p->fully_charged_percent;
    out->temp_valid = 0u;
    out->temp_c = 0;
    out->temp_centi_c = 0;
    out->flags = Y35A_BMS_CHG_FLAG_NONE;
    out->steps = ctx->steps;

    if (bms == NULL || bms->ok == 0) {
        flags |= Y35A_BMS_CHG_FLAG_BMS_READ_FAILED;
        ctx->flags = flags;
        out->flags = flags;
        out->steps = ctx->steps;
        return 0;
    }

    /* v2: the caller's ps_policy is the one conversion source for SOC, VBAT
     * and IBAT; nothing is hard-coded here any more. */
    /* ---- raw readings ---- */
    if (y35a_iopm_ps_map_voltage(y35a_iopm_ps_u16le(bms->vbat_lsb, bms->vbat_msb),
                                 ps_policy, &mv_tmp))
        vbatt_mv = (int32_t)mv_tmp; /* < 0xffffffff mV on a 16-bit raw */
    ibat_ma = y35a_iopm_ps_map_amperage(
        y35a_iopm_ps_u16le(bms->ibat_lsb, bms->ibat_msb), ps_policy);
    /* TEMP raw is converted only when the policy names its encoding.
     * UNVERIFIED_ON_PD1502: the register encoding is not confirmed on this
     * device, so an UNKNOWN encoding leaves the reading invalid instead of
     * assuming 1 C. temp_centi_c is always 0.01 C; temp_c is the whole-degree
     * value rounded half away from zero. */
    {
        int32_t centi_tmp = 0;
        /* The state machine owns the TEMP encoding and its plausibility
         * window (p->temp_scale_enum, p->temp_min_c, p->temp_max_c); only the
         * conversion routine is shared with the IOPMPowerSource core, so the
         * reading and the JEITA window always agree. */
        y35a_iopm_ps_policy_t temp_policy = *ps_policy;
        int temp_mapped;
        temp_policy.temp_scale_enum = p->temp_scale_enum;
        temp_policy.temp_min_c = p->temp_min_c;
        temp_policy.temp_max_c = p->temp_max_c;
        temp_mapped = y35a_iopm_ps_map_temperature(
            y35a_iopm_ps_u16le(bms->temp_lsb, bms->temp_msb), &temp_policy, &centi_tmp);
        if (temp_mapped) {
            temp_centi_c = centi_tmp;
            temp_c = y35a_bms_chg_div_round((int64_t)centi_tmp, 100);
        } else {
            temp_c = 0;
        }

        /* ---- temperature: always evaluated so the hysteresis band persists ---- */
        {
            uint8_t band_before = ctx->temp_band;
            if (y35a_bms_chg_temp_eval(&ctx->temp_band, (int16_t)temp_c, p, &t) != 0)
                return Y35A_BMS_CHG_ERR_STATE; /* unreachable after the policy check */
            if (!temp_mapped) {
                /* The raw reading could not be converted (UNKNOWN encoding or
                 * outside the plausibility window): an invalid temperature
                 * with the hysteresis band unchanged, never a guessed value. */
                ctx->temp_band = band_before;
                t.band = Y35A_BMS_CHG_TEMP_COLD_STOP;
                t.current_pct = 0u;
                t.stop_charge = 1u;
                t.reduce_current = 0u;
                t.valid = 0u;
            }
        }
    }
    out->temp_band = t.band;
    out->temp_current_pct = t.current_pct;
    out->temp_valid = t.valid;
    if (t.valid) {
        out->temp_c = temp_c;
        out->temp_centi_c = temp_centi_c;
    } else {
        out->temp_c = 0;
        out->temp_centi_c = 0;
    }
    if (t.stop_charge)
        out->stop_charge = 1u;
    if (t.valid && t.band == Y35A_BMS_CHG_TEMP_COLD_STOP)
        flags |= Y35A_BMS_CHG_FLAG_TEMP_COLD_STOP;
    if (t.valid && t.band == Y35A_BMS_CHG_TEMP_HOT_STOP)
        flags |= Y35A_BMS_CHG_FLAG_TEMP_HOT_STOP;
    if (t.valid && t.band == Y35A_BMS_CHG_TEMP_COOL)
        flags |= Y35A_BMS_CHG_FLAG_TEMP_COOL_REDUCE;
    if (t.valid && t.band == Y35A_BMS_CHG_TEMP_WARM)
        flags |= Y35A_BMS_CHG_FLAG_TEMP_WARM_REDUCE;
    if (!t.valid)
        flags |= Y35A_BMS_CHG_FLAG_TEMP_INVALID;

    /* ---- SoC: BMS register first, OCV table second ---- */
    if (y35a_iopm_ps_map_soc(y35a_iopm_ps_u16le(bms->soc_lsb, bms->soc_msb),
                             ps_policy, &cap_tmp)) {
        raw_soc = (uint8_t)y35a_iopm_ps_clamp(cap_tmp, 0u, 100u);
        soc_known = 1u;
        soc_source = Y35A_BMS_CHG_SOC_SOURCE_BMS;
    } else {
        flags |= Y35A_BMS_CHG_FLAG_BMS_SOC_UNUSABLE;
        /* OCV is the terminal voltage only with no current; any other reading
         * is refused instead of being mistaken for an open-circuit voltage. */
        if (p->ocv_table == NULL) {
            flags |= Y35A_BMS_CHG_FLAG_OCV_UNAVAILABLE;
        } else if (vbatt_mv >= 0 && ibat_ma == 0 &&
                   (p->ocv_min_mv == 0 || vbatt_mv >= p->ocv_min_mv) &&
                   (p->ocv_max_mv == 0 || vbatt_mv <= p->ocv_max_mv) &&
                   y35a_bms_chg_ocv_interp(p->ocv_table, vbatt_mv, &raw_soc) == 0) {
            soc_known = 1u;
            soc_source = Y35A_BMS_CHG_SOC_SOURCE_OCV;
        } else {
            flags |= Y35A_BMS_CHG_FLAG_OCV_OUT_OF_WINDOW;
        }
    }
    if (soc_known) {
        if (!ctx->soc_initialized) {
            ctx->soc_filtered = raw_soc;
            ctx->soc_initialized = 1u;
            out->soc_filtered = raw_soc;
            out->soc_known = 1u;
            out->soc_source = soc_source;
            out->raw_soc = raw_soc;
        } else if (y35a_bms_chg_filter_step(&ctx->soc_filtered, raw_soc, p->filter_alpha_num,
                                            p->filter_alpha_den, p->slew_limit_percent,
                                            &f) == 0) {
            if (f.slew_limited)
                flags |= Y35A_BMS_CHG_FLAG_SLEW_LIMITED;
            out->soc_filtered = f.soc;
            out->soc_known = 1u;
            out->soc_source = soc_source;
            out->raw_soc = raw_soc;
        }
    }
    /* Filter state stays at the last measured value when SoC is unknown, but
     * the published value falls back to the safe unknown percentage. */
    if (!out->soc_known)
        out->soc_filtered = (uint8_t)Y35A_IOPM_PS_UNKNOWN_CAPACITY;

    /* ---- charger presence ---- */
    if (lbc == NULL || lbc->ok == 0) {
        flags |= Y35A_BMS_CHG_FLAG_LBC_READ_FAILED;
    } else if (p->charger_online_bit != Y35A_IOPM_PS_CHG_BIT_UNKNOWN) {
        charger_known = 1;
        charger = (lbc->online & (uint8_t)(1u << p->charger_online_bit)) != 0;
    }
    if (!charger_known)
        flags |= Y35A_BMS_CHG_FLAG_CHARGER_UNVERIFIED;

    /* ---- state decision ---- */
    if (vbatt_mv >= p->ovp_mv) {
        next_raw = (uint8_t)Y35A_BMS_CHG_FAULT_OVP;
        ctx->ovp_active = 1u;
        ctx->cv_samples = 0u;
    } else {
        if (ctx->ovp_active) {
            ctx->ovp_active = 0u;
            flags |= Y35A_BMS_CHG_FLAG_OVP_CLEARED;
        }
        if (vbatt_mv < 0) {
            /* VBAT unusable: no voltage-based decision is safe. */
            next_raw = (uint8_t)prev;
            ctx->cv_samples = 0u;
        } else if (t.stop_charge || t.band == Y35A_BMS_CHG_TEMP_COLD_STOP ||
                   t.band == Y35A_BMS_CHG_TEMP_HOT_STOP || !t.valid) {
            next_raw = (uint8_t)Y35A_BMS_CHG_FAULT_TEMP;
            ctx->cv_samples = 0u;
        } else if (!charger ||
                   (p->discharge_current_ma != 0u &&
                    (int64_t)ibat_ma <= -(int64_t)p->discharge_current_ma)) {
            next_raw = (uint8_t)Y35A_BMS_CHG_DISCHARGING;
            ctx->cv_samples = 0u;
        } else {
            pmic = (lbc != NULL && lbc->ok)
                       ? y35a_bms_chg_decode_pmic_status(lbc_chg_status, p)
                       : 0;
            if (pmic == 6)
                flags |= Y35A_BMS_CHG_FLAG_STATUS_UNKNOWN;
            if (pmic == 4 || pmic == 5) {
                /* inhibit or pause: hardware is not charging */
                next_raw = (uint8_t)Y35A_BMS_CHG_DISCHARGING;
                ctx->cv_samples = 0u;
            } else if (pmic == 1 || vbatt_mv <= p->trickle_max_mv) {
                next_raw = (uint8_t)Y35A_BMS_CHG_TRICKLE;
                ctx->cv_samples = 0u;
            } else if (vbatt_mv <= p->precharge_max_mv) {
                next_raw = (uint8_t)Y35A_BMS_CHG_PRECHARGE;
                ctx->cv_samples = 0u;
            } else if (pmic == 2) {
                next_raw = (uint8_t)Y35A_BMS_CHG_FAST_CC;
                ctx->cv_samples = 0u;
            } else if (pmic == 3 && out->soc_known && p->cv_taper_soc_percent != 0u &&
                       out->soc_filtered >= p->cv_taper_soc_percent) {
                /* Taper status and SoC at the completion level: charge done. */
                next_raw = (uint8_t)Y35A_BMS_CHG_FULL;
                ctx->cv_samples = 0u;
            } else if (pmic == 3) {
                next_raw = (uint8_t)Y35A_BMS_CHG_CV_TAPER;
                if (ctx->cv_samples < 0xffffffffu)
                    ++ctx->cv_samples;
                if (p->cv_timeout_samples != 0u && ctx->cv_samples >= p->cv_timeout_samples)
                    flags |= Y35A_BMS_CHG_FLAG_CV_TIMEOUT;
            } else if (vbatt_mv >= p->full_mv) {
                next_raw = (uint8_t)Y35A_BMS_CHG_FULL;
                ctx->cv_samples = 0u;
            } else if (pmic == 0) {
                /* No usable status byte: voltage decides CC vs CV only. */
                next_raw = vbatt_mv < p->cv_start_mv ? (uint8_t)Y35A_BMS_CHG_FAST_CC
                                                     : (uint8_t)Y35A_BMS_CHG_CV_TAPER;
                if (next_raw == (uint8_t)Y35A_BMS_CHG_CV_TAPER) {
                    if (ctx->cv_samples < 0xffffffffu)
                        ++ctx->cv_samples;
                    if (p->cv_timeout_samples != 0u && ctx->cv_samples >= p->cv_timeout_samples)
                        flags |= Y35A_BMS_CHG_FLAG_CV_TIMEOUT;
                } else {
                    ctx->cv_samples = 0u;
                }
            } else {
                /* Code not in the policy: never guess a charging phase. */
                next_raw = (uint8_t)prev;
                ctx->cv_samples = 0u;
            }
        }
    }
    if (next_raw == (uint8_t)Y35A_BMS_CHG_FAULT_OVP)
        flags |= Y35A_BMS_CHG_FLAG_OVP;

    /* next_raw is validated above (0..FAULT_OVP), so this is a valid
     * enumerator and a full-width write of the state field. */
    ctx->state = (y35a_bms_chg_state_t)next_raw;
    if (ctx->steps < 0xffffffffu)
        ++ctx->steps;
    out->state = (y35a_bms_chg_state_t)next_raw;
    out->charge_allowed = (uint8_t)(y35a_bms_chg_state_is_charging((y35a_bms_chg_state_t)next_raw) &&
                                    !out->stop_charge);
    out->flags = flags;
    out->steps = ctx->steps;
    ctx->flags = flags;
    return 0;
}

/* ---- one-call mapping to the IOPMPowerSource core ----------------------- */

/* Converts the result of one y35a_bms_chg_step into the y35a_iopm_ps_result_t
 * that a later XNU IOPMPowerSource subclass publishes. The core is evaluated
 * first with the caller's own policy, then the charger-specific properties
 * are taken from the state machine:
 *   - is_charging    = charge_allowed (no guess from a status bit)
 *   - fully_charged  = a measured SoC at or above the state machine's
 *                      p->fully_charged_percent (or FULL with a measured SoC);
 *                      never from the unknown 50 %
 *   - current_capacity = r->soc_filtered when r->soc_known, else the safe
 *     unknown value; a capacity forced by the override stays authoritative
 *     when the filter has no measured value. AtWarnLevel / AtCriticalLevel are
 *     recomputed only from a known value, so an unknown SoC never triggers a
 *     shutdown flag.
 *   - temperature    = r->temp_centi_c when r->temp_valid (temperature_known
 *                      = 1); otherwise the powerd default 2000 (20.00 C) with
 *                      temperature_known = 0.
 * v2 consistency gate: IsCharging=1 always implies ExternalConnected=1 and
 * AppleRawExternalConnected=1. When the state machine says "charging" but the
 * published properties have no external power (or no battery), is_charging is
 * forced to 0 and Y35A_IOPM_PS_STATUS_CHARGING_WITHOUT_EXTERNAL is set.
 * The core's status bits are kept; an OVP fault adds the VBAT out-of-range
 * bit. Returns Y35A_BMS_CHG_ERR_NULL or Y35A_BMS_CHG_ERR_POLICY (an invalid
 * ps_policy). */
static inline int y35a_bms_chg_to_iopm(const y35a_bms_chg_result_t *r,
                                       const y35a_pm8916_bms_raw_t *bms,
                                       const y35a_pm8916_lbc_raw_t *lbc,
                                       const y35a_iopm_ps_policy_t *ps_policy,
                                       const y35a_iopm_ps_overrides_t *ov,
                                       const y35a_iopm_ps_aux_t *aux,
                                       y35a_iopm_ps_result_t *out)
{
    y35a_iopm_ps_result_t base;
    uint32_t rem;
    if (r == NULL || ps_policy == NULL || out == NULL)
        return Y35A_BMS_CHG_ERR_NULL;
    if (!y35a_iopm_ps_policy_valid(ps_policy))
        return Y35A_BMS_CHG_ERR_POLICY;
    y35a_iopm_ps_evaluate(bms, lbc, ps_policy, ov, aux, &base);

    out->props = base.props;
    out->state = base.state;
    out->status = base.status;
    out->voltage_known = base.voltage_known;
    out->charger_known = base.charger_known;
    out->temperature_known = base.temperature_known;
    out->instant_amperage_known = base.instant_amperage_known;

    /* v2: temperature from the state machine wins over the core's raw TEMP
     * conversion when it is valid; an invalid reading never raises
     * temperature_known. */
    if (r->temp_valid) {
        out->props.temperature_centi_c = r->temp_centi_c;
        out->temperature_known = 1;
    } else {
        out->props.temperature_centi_c = Y35A_IOPM_PS_TEMP_DEFAULT_CENTI_C;
        out->temperature_known = 0;
    }

    if (r->soc_known && out->props.present) {
        out->props.current_capacity =
            y35a_iopm_ps_clamp(r->soc_filtered, 0u, Y35A_IOPM_PS_SOC_PERCENT_MAX);
        out->soc_known = 1;
        rem = y35a_iopm_ps_percent(out->props.current_capacity, out->props.max_capacity);
        out->props.at_critical_level = (uint8_t)(rem <= ps_policy->critical_level_percent ? 1 : 0);
        out->props.at_warn_level = (uint8_t)(rem <= ps_policy->warn_level_percent ? 1 : 0);
        if (out->state == Y35A_IOPM_PS_STATE_UNKNOWN)
            out->state = Y35A_IOPM_PS_STATE_VALID;
    } else if (ov != NULL && ov->forced != 0 && base.soc_known && base.props.present) {
        /* A forced capacity from the override is authoritative: an unknown
         * filter value must not replace it with the safe 50 %. The core
         * already clamped it and derived the warn/critical levels. */
        out->soc_known = 1;
    } else {
        out->props.current_capacity = Y35A_IOPM_PS_UNKNOWN_CAPACITY;
        out->props.at_critical_level = 0;
        out->props.at_warn_level = 0;
        out->soc_known = 0;
    }

    out->props.is_charging = r->charge_allowed;
    /* FULL and the SoC-completion value only mean "full" on a measured SoC;
     * the core's own levels() already refused to derive them from the unknown
     * 50 %, so this mapping never raises fully_charged on an unknown value. */
    if (out->soc_known && out->props.present && r->fully_charged_percent != 0u)
        out->props.fully_charged =
            (uint8_t)(out->props.current_capacity >= r->fully_charged_percent ? 1 : 0);
    else
        out->props.fully_charged = 0;
    if (r->state == Y35A_BMS_CHG_FULL && out->soc_known && out->props.present)
        out->props.fully_charged = 1;
    if (out->props.is_charging)
        out->props.fully_charged = 0;

    /* v2: IsCharging=1 implies ExternalConnected=1 and
     * AppleRawExternalConnected=1; a charging state without external power
     * is cleared and flagged. */
    (void)y35a_iopm_ps_enforce_invariants(&out->props, &out->status);

    if (r->state == Y35A_BMS_CHG_FAULT_OVP)
        out->status |= Y35A_IOPM_PS_STATUS_BMS_VBAT_OUT_OF_RANGE;
    out->soc_valid = out->soc_known ? 1 : 0;
    out->current_capacity_pct = out->soc_known
        ? (int32_t)out->props.current_capacity
        : Y35A_IOPM_PS_SOC_UNKNOWN_PCT;
    return 0;
}

/* ---- one-line serialization ------------------------------------------- */

typedef struct {
    char *dst;
    size_t cap;
    size_t len;
} y35a_bms_chg_buf_t;

static inline void y35a_bms_chg_put_text(y35a_bms_chg_buf_t *b, const char *s)
{
    while (*s) {
        if (b->len + 1 < b->cap)
            b->dst[b->len] = *s;
        ++b->len;
        ++s;
    }
}

static inline void y35a_bms_chg_put_u32(y35a_bms_chg_buf_t *b, const char *label, uint32_t v)
{
    char digits[14];
    size_t i = sizeof(digits) - 1;
    digits[i] = 0;
    do {
        digits[--i] = (char)('0' + v % 10u);
        v /= 10u;
    } while (v);
    y35a_bms_chg_put_text(b, label);
    y35a_bms_chg_put_text(b, digits + i);
}

/* Takes the address of the state: the value is read by its bytes, so a
 * corrupted byte returns "invalid" and is never a load of an out-of-range
 * enum value. */
static inline const char *y35a_bms_chg_state_name(const y35a_bms_chg_state_t *s)
{
    uint8_t b;
    if (s == NULL)
        return "invalid";
    b = y35a_bms_chg_state_read(s);
    switch (b) {
    case Y35A_BMS_CHG_DISCHARGING: return "discharging";
    case Y35A_BMS_CHG_TRICKLE: return "trickle";
    case Y35A_BMS_CHG_PRECHARGE: return "precharge";
    case Y35A_BMS_CHG_FAST_CC: return "fastcc";
    case Y35A_BMS_CHG_CV_TAPER: return "cvtaper";
    case Y35A_BMS_CHG_FULL: return "full";
    case Y35A_BMS_CHG_FAULT_TEMP: return "faulttemp";
    case Y35A_BMS_CHG_FAULT_OVP: return "faultovp";
    }
    return "invalid";
}

static inline const char *y35a_bms_chg_temp_band_name(uint8_t band)
{
    switch (band) {
    case Y35A_BMS_CHG_TEMP_COLD_STOP: return "coldstop";
    case Y35A_BMS_CHG_TEMP_COOL: return "cool";
    case Y35A_BMS_CHG_TEMP_NORMAL: return "normal";
    case Y35A_BMS_CHG_TEMP_WARM: return "warm";
    case Y35A_BMS_CHG_TEMP_HOT_STOP: return "hotstop";
    }
    return "invalid";
}

/* Space including NUL for one charger line. */
enum { Y35A_BMS_CHG_LINE_CAP = 128 };

/* "chg state=.. from=.. temp=.. pct=.. stop=.. soc=../k=.. band=.. fl=..".
 * A null result formats as "chg invalid". Returns the required length
 * excluding NUL even when truncated. */
static inline size_t y35a_bms_chg_format(char *dst, size_t cap,
                                         const y35a_bms_chg_result_t *r)
{
    y35a_bms_chg_buf_t out = { dst, dst ? cap : 0, 0 };
    y35a_bms_chg_put_text(&out, "chg");
    if (r == NULL) {
        y35a_bms_chg_put_text(&out, " invalid");
    } else {
        y35a_bms_chg_put_text(&out, " state=");
        y35a_bms_chg_put_text(&out, y35a_bms_chg_state_name(&r->state));
        y35a_bms_chg_put_text(&out, " from=");
        y35a_bms_chg_put_text(&out, y35a_bms_chg_state_name(&r->previous));
        y35a_bms_chg_put_text(&out, " temp=");
        y35a_bms_chg_put_text(&out, y35a_bms_chg_temp_band_name(r->temp_band));
        y35a_bms_chg_put_u32(&out, " pct=", r->temp_current_pct);
        y35a_bms_chg_put_text(&out, " stop=");
        y35a_bms_chg_put_text(&out, r->stop_charge ? "1" : "0");
        y35a_bms_chg_put_u32(&out, " soc=", r->soc_filtered);
        y35a_bms_chg_put_text(&out, "/k=");
        y35a_bms_chg_put_text(&out, r->soc_known ? "1" : "0");
        y35a_bms_chg_put_u32(&out, " fl=", r->flags);
    }
    if (out.cap)
        dst[out.len < out.cap ? out.len : out.cap - 1] = 0;
    return out.len;
}

#ifdef __cplusplus
} /* extern "C" */
#endif

#endif /* Y35A_PM8916_CHARGER_BMS_CORE_V2_H */
