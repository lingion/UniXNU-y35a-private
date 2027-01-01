/*
 * y35a_pd1502_batt_id_select_v143.h
 *
 * Offline battery-ID -> profile -> SOC decode chain for vivo Y35A (PD1502, PM8916 VADC).
 * Pure header: no global mutable state, no MMIO, no I/O, no allocation. Every function is
 * static inline and a function of its arguments only.
 *
 * Two default-OFF gates:
 *   Y35A_PD1502_BATT_ID_SELECT_ENABLE (this header, defaults to 0)
 *   Y35A_PD1502_OCV_LUT_ENABLE        (included LUT header, defaults to 0)
 * With either gate off the chain fails closed and writes UNKNOWN.
 *
 * Hardware inputs (all from the read-only dtb10.dts parse, KIMITK-CZ-dtb10-resolve-report.md):
 *   batt_id is VADC chan@31, reg 0x31, calibration-type "ratiometric", scale-function 0x00,
 *   pre-div 0x00 (dtb10.dts:7300-7309).
 *   VADC reference 0x708 = 1800 mV at 15-bit resolution 0x0f (dtb10.dts:7183-7184).
 *   qcom,rpull-up-kohm = 0x64 = 100 kOhm (dtb10.dts:8625).
 *   qcom,vref-batt-therm = 0x1b7740 = 1,800,000 uV (dtb10.dts:8626).
 *   atl-ds  qcom,batt-id-kohm = 0x64 = 100 kOhm (dtb10.dts:8633).
 *   sony-xwd qcom,batt-id-kohm = 0x32 = 50 kOhm (dtb10.dts:8667).
 *
 * Divider model (DERIVED, assumption stated in the JSON "derived_candidate"):
 *   100 kOhm pull-up from the 1800 mV reference to the batt_id node, profile resistor from
 *   the node to ground:  V = 1800 mV * R_id / (100 kOhm + R_id)
 *     100 kOhm (atl-ds)  -> 900 mV   (15-bit code 16383)
 *      50 kOhm (sony-xwd) -> 600 mV   (15-bit code 10922)
 *   voltage midpoint (900 + 600) / 2 = 750 mV (15-bit code 13653)
 *
 * Thresholds: dtb10.dts contains NO batt_id decision threshold. The windows below are
 * DERIVED and UNVERIFIED, not A-grade evidence. They are two disjoint acceptance windows
 * with a guard band between them, so the guard band doubles as the hysteresis (no state):
 *   sony-xwd  520 .. 680 mV   (600 - 80 .. 600 + 80)
 *   guard     681 .. 819 mV   -> AMBIGUOUS, UNKNOWN, never guessed
 *   atl-ds    820 .. 980 mV   (900 - 80 .. 900 + 80)
 * Any reading inside 0 .. 1800 mV that is not in an acceptance window is AMBIGUOUS.
 * Any reading below 0 mV or above 1800 mV is OUT_OF_RANGE. Both return UNKNOWN.
 *
 * The profile is only ever returned when calibrated == 1. Any other value of calibrated
 * (0, 2, -1, ...) returns UNKNOWN with the UNCALIBRATED flag.
 *
 * The header includes y35a_pd1502_ocv_lut_v143.h; keep that header on the include path.
 */

#ifndef Y35A_PD1502_BATT_ID_SELECT_V143_H
#define Y35A_PD1502_BATT_ID_SELECT_V143_H

#include <stddef.h>
#include <stdint.h>

#include "y35a_pd1502_ocv_lut_v143.h"

#ifndef Y35A_PD1502_BATT_ID_SELECT_ENABLE
#define Y35A_PD1502_BATT_ID_SELECT_ENABLE 0
#endif

/* Reference and divider constants (dtb10.dts). */
#define Y35A_BATT_ID_VREF_MV 1800
#define Y35A_BATT_ID_RPULL_UP_KOHM 100
#define Y35A_BATT_ID_ATL_DS_KOHM 100
#define Y35A_BATT_ID_SONY_XWD_KOHM 50
#define Y35A_BATT_ID_ADC_BITS 15
#define Y35A_BATT_ID_ADC_FULL_CODE 32767

/* Nominal node voltages produced by the divider. */
#define Y35A_BATT_ID_NOMINAL_ATL_MV 900
#define Y35A_BATT_ID_NOMINAL_SONY_MV 600
#define Y35A_BATT_ID_MIDPOINT_MV 750

/* DERIVED acceptance tolerance around each nominal voltage. */
#define Y35A_BATT_ID_TOLERANCE_MV 80
#define Y35A_BATT_ID_SONY_MV_MIN (Y35A_BATT_ID_NOMINAL_SONY_MV - Y35A_BATT_ID_TOLERANCE_MV)
#define Y35A_BATT_ID_SONY_MV_MAX (Y35A_BATT_ID_NOMINAL_SONY_MV + Y35A_BATT_ID_TOLERANCE_MV)
#define Y35A_BATT_ID_ATL_MV_MIN (Y35A_BATT_ID_NOMINAL_ATL_MV - Y35A_BATT_ID_TOLERANCE_MV)
#define Y35A_BATT_ID_ATL_MV_MAX (Y35A_BATT_ID_NOMINAL_ATL_MV + Y35A_BATT_ID_TOLERANCE_MV)

#define Y35A_BATT_ID_MV_UNKNOWN (-1)
#define Y35A_BATT_ID_SOC_UNKNOWN Y35A_OCV_SOC_UNKNOWN

/* Chain flags live in the upper bits; the LUT flags (0x1..0x4) pass through untouched. */
#define Y35A_BATT_ID_FLAG_GATED ((uint32_t)0x100u)
#define Y35A_BATT_ID_FLAG_UNCALIBRATED ((uint32_t)0x200u)
#define Y35A_BATT_ID_FLAG_OUT_OF_RANGE ((uint32_t)0x400u)
#define Y35A_BATT_ID_FLAG_AMBIGUOUS ((uint32_t)0x800u)
#define Y35A_BATT_ID_FLAG_LUT_GATED ((uint32_t)0x1000u)
#define Y35A_BATT_ID_FLAG_LUT_ERROR ((uint32_t)0x2000u)

typedef enum {
    Y35A_BATT_ID_OK = 0,
    Y35A_BATT_ID_ERR_GATED = -1,
    Y35A_BATT_ID_ERR_NULL = -2,
    Y35A_BATT_ID_ERR_UNCALIBRATED = -3,
    Y35A_BATT_ID_ERR_OUT_OF_RANGE = -4,
    Y35A_BATT_ID_ERR_AMBIGUOUS = -5,
    Y35A_BATT_ID_ERR_LUT_GATED = -6,
    Y35A_BATT_ID_ERR_LUT = -7,
    Y35A_BATT_ID_ERR_INTERNAL = -8
} y35a_batt_id_status_t;

/* 1 when lo <= mv <= hi, else 0. */
static inline int32_t y35a_pd1502_batt_id_band_contains(int32_t mv, int32_t lo, int32_t hi)
{
    return (mv >= lo && mv <= hi) ? 1 : 0;
}

/*
 * Divider math: out_mv = round(1800 mV * r_id_kohm / (100 kOhm + r_id_kohm)).
 * Returns ERR_OUT_OF_RANGE for a negative or absurd resistance (the result is still written
 * as Y35A_BATT_ID_MV_UNKNOWN).
 */
static inline y35a_batt_id_status_t y35a_pd1502_batt_id_divider_mv(int32_t r_id_kohm, int32_t *out_mv)
{
    int64_t den;
    int64_t num;

    if (out_mv == NULL) {
        return Y35A_BATT_ID_ERR_NULL;
    }
    *out_mv = Y35A_BATT_ID_MV_UNKNOWN;
    if (r_id_kohm < 0 || r_id_kohm > 1000000) {
        return Y35A_BATT_ID_ERR_OUT_OF_RANGE;
    }
    den = (int64_t)Y35A_BATT_ID_RPULL_UP_KOHM + (int64_t)r_id_kohm;
    num = (int64_t)Y35A_BATT_ID_VREF_MV * (int64_t)r_id_kohm;
    *out_mv = (int32_t)((num + den / 2) / den);
    return Y35A_BATT_ID_OK;
}

/* 15-bit ratiometric code -> mV: out_mv = round(code * 1800 mV / 32767). */
static inline y35a_batt_id_status_t y35a_pd1502_batt_id_code_to_mv(int32_t code, int32_t *out_mv)
{
    if (out_mv == NULL) {
        return Y35A_BATT_ID_ERR_NULL;
    }
    *out_mv = Y35A_BATT_ID_MV_UNKNOWN;
    if (code < 0 || code > Y35A_BATT_ID_ADC_FULL_CODE) {
        return Y35A_BATT_ID_ERR_OUT_OF_RANGE;
    }
    *out_mv = (int32_t)(((int64_t)code * (int64_t)Y35A_BATT_ID_VREF_MV + (int64_t)Y35A_BATT_ID_ADC_FULL_CODE / 2)
        / (int64_t)Y35A_BATT_ID_ADC_FULL_CODE);
    return Y35A_BATT_ID_OK;
}

/*
 * Self-check of the divider constants against the hardware numbers.
 * Returns OK only when 100 kOhm -> 900 mV, 50 kOhm -> 600 mV, the midpoint is 750 mV, each
 * nominal voltage sits inside its own window, the midpoint sits in neither window, and the
 * two windows do not overlap.
 */
static inline y35a_batt_id_status_t y35a_pd1502_batt_id_divider_check(void)
{
    int32_t mv = Y35A_BATT_ID_MV_UNKNOWN;
    int32_t atl = Y35A_BATT_ID_NOMINAL_ATL_MV;
    int32_t sony = Y35A_BATT_ID_NOMINAL_SONY_MV;
    int32_t mid = Y35A_BATT_ID_MIDPOINT_MV;
    int32_t atl_min = Y35A_BATT_ID_ATL_MV_MIN;
    int32_t atl_max = Y35A_BATT_ID_ATL_MV_MAX;
    int32_t sony_min = Y35A_BATT_ID_SONY_MV_MIN;
    int32_t sony_max = Y35A_BATT_ID_SONY_MV_MAX;

    if (y35a_pd1502_batt_id_divider_mv(Y35A_BATT_ID_ATL_DS_KOHM, &mv) != Y35A_BATT_ID_OK) {
        return Y35A_BATT_ID_ERR_INTERNAL;
    }
    if (mv != atl) {
        return Y35A_BATT_ID_ERR_INTERNAL;
    }
    if (y35a_pd1502_batt_id_divider_mv(Y35A_BATT_ID_SONY_XWD_KOHM, &mv) != Y35A_BATT_ID_OK) {
        return Y35A_BATT_ID_ERR_INTERNAL;
    }
    if (mv != sony) {
        return Y35A_BATT_ID_ERR_INTERNAL;
    }
    if ((atl + sony) / 2 != mid) {
        return Y35A_BATT_ID_ERR_INTERNAL;
    }
    if (!y35a_pd1502_batt_id_band_contains(atl, atl_min, atl_max)) {
        return Y35A_BATT_ID_ERR_INTERNAL;
    }
    if (!y35a_pd1502_batt_id_band_contains(sony, sony_min, sony_max)) {
        return Y35A_BATT_ID_ERR_INTERNAL;
    }
    if (y35a_pd1502_batt_id_band_contains(mid, atl_min, atl_max)) {
        return Y35A_BATT_ID_ERR_INTERNAL;
    }
    if (y35a_pd1502_batt_id_band_contains(mid, sony_min, sony_max)) {
        return Y35A_BATT_ID_ERR_INTERNAL;
    }
    if (sony_max >= atl_min) {
        return Y35A_BATT_ID_ERR_INTERNAL;
    }
    return Y35A_BATT_ID_OK;
}

/*
 * batt_id node voltage (mV) -> OCV profile. Fail-closed:
 *   gate off            -> ERR_GATED,        profile UNKNOWN
 *   calibrated != 1     -> ERR_UNCALIBRATED, profile UNKNOWN
 *   mv < 0 or mv > 1800 -> ERR_OUT_OF_RANGE, profile UNKNOWN
 *   not in a window     -> ERR_AMBIGUOUS,    profile UNKNOWN
 */
static inline y35a_batt_id_status_t y35a_pd1502_batt_id_mv_to_profile(int32_t calibrated, int32_t batt_id_mv,
    int32_t *out_profile, uint32_t *out_flags)
{
    if (out_profile == NULL || out_flags == NULL) {
        if (out_profile != NULL) {
            *out_profile = Y35A_OCV_PROFILE_UNKNOWN;
        }
        if (out_flags != NULL) {
            *out_flags = 0u;
        }
        return Y35A_BATT_ID_ERR_NULL;
    }
    *out_profile = Y35A_OCV_PROFILE_UNKNOWN;
    *out_flags = 0u;

    if (!Y35A_PD1502_BATT_ID_SELECT_ENABLE) {
        *out_flags |= Y35A_BATT_ID_FLAG_GATED;
        return Y35A_BATT_ID_ERR_GATED;
    }
    if (calibrated != 1) {
        *out_flags |= Y35A_BATT_ID_FLAG_UNCALIBRATED;
        return Y35A_BATT_ID_ERR_UNCALIBRATED;
    }
    if (batt_id_mv < 0 || batt_id_mv > Y35A_BATT_ID_VREF_MV) {
        *out_flags |= Y35A_BATT_ID_FLAG_OUT_OF_RANGE;
        return Y35A_BATT_ID_ERR_OUT_OF_RANGE;
    }
    if (y35a_pd1502_batt_id_band_contains(batt_id_mv, Y35A_BATT_ID_SONY_MV_MIN, Y35A_BATT_ID_SONY_MV_MAX)) {
        *out_profile = Y35A_OCV_PROFILE_SONY_XWD;
        return Y35A_BATT_ID_OK;
    }
    if (y35a_pd1502_batt_id_band_contains(batt_id_mv, Y35A_BATT_ID_ATL_MV_MIN, Y35A_BATT_ID_ATL_MV_MAX)) {
        *out_profile = Y35A_OCV_PROFILE_ATL_DS;
        return Y35A_BATT_ID_OK;
    }
    *out_flags |= Y35A_BATT_ID_FLAG_AMBIGUOUS;
    return Y35A_BATT_ID_ERR_AMBIGUOUS;
}

/*
 * End-to-end: batt_id mV + temperature + OCV mV -> profile and SOC percent.
 * Calls y35a_ocv_mv_to_soc_pct() directly for the SOC step.
 *
 * On any failure out_soc is Y35A_OCV_SOC_UNKNOWN and the status says why. On a LUT failure
 * out_profile still reports the profile that the batt_id window selected (the ID decision
 * did succeed); callers must treat any non-OK status as "no value".
 */
static inline y35a_batt_id_status_t y35a_pd1502_decode_soc_from_id_ocv(int32_t calibrated, int32_t batt_id_mv,
    int32_t temp_c, int32_t ocv_mv, int32_t *out_profile, int32_t *out_soc, uint32_t *out_flags)
{
    int32_t profile = Y35A_OCV_PROFILE_UNKNOWN;
    uint32_t sel_flags = 0u;
    uint32_t lut_flags = 0u;
    int32_t soc = Y35A_OCV_SOC_UNKNOWN;
    y35a_batt_id_status_t sel;
    y35a_ocv_status_t lut;

    if (out_profile == NULL || out_soc == NULL || out_flags == NULL) {
        if (out_profile != NULL) {
            *out_profile = Y35A_OCV_PROFILE_UNKNOWN;
        }
        if (out_soc != NULL) {
            *out_soc = Y35A_OCV_SOC_UNKNOWN;
        }
        if (out_flags != NULL) {
            *out_flags = 0u;
        }
        return Y35A_BATT_ID_ERR_NULL;
    }
    *out_profile = Y35A_OCV_PROFILE_UNKNOWN;
    *out_soc = Y35A_OCV_SOC_UNKNOWN;
    *out_flags = 0u;

    sel = y35a_pd1502_batt_id_mv_to_profile(calibrated, batt_id_mv, &profile, &sel_flags);
    if (sel != Y35A_BATT_ID_OK) {
        *out_flags = sel_flags;
        return sel;
    }
    lut = y35a_ocv_mv_to_soc_pct(profile, temp_c, ocv_mv, &soc, &lut_flags);
    if (lut != Y35A_OCV_OK) {
        *out_profile = profile;
        *out_soc = Y35A_OCV_SOC_UNKNOWN;
        *out_flags = sel_flags | lut_flags;
        if (lut == Y35A_OCV_ERR_GATED) {
            *out_flags |= Y35A_BATT_ID_FLAG_LUT_GATED;
            return Y35A_BATT_ID_ERR_LUT_GATED;
        }
        *out_flags |= Y35A_BATT_ID_FLAG_LUT_ERROR;
        return Y35A_BATT_ID_ERR_LUT;
    }
    *out_profile = profile;
    *out_soc = soc;
    *out_flags = sel_flags | lut_flags;
    return Y35A_BATT_ID_OK;
}

#endif /* Y35A_PD1502_BATT_ID_SELECT_V143_H */
