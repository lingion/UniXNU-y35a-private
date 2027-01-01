/*
 * Host test for y35a_pd1502_batt_id_select_v143.h (gate on).
 * Build: -DY35A_PD1502_BATT_ID_SELECT_ENABLE=1 -DY35A_PD1502_OCV_LUT_ENABLE=1
 * A failure exits non-zero, so a mutant build that breaks an invariant is caught as red.
 */

#include <stdio.h>

#include "y35a_pd1502_batt_id_select_v143.h"

static int g_checks = 0;
static int g_fails = 0;

#define CHECK(cond, msg) do { \
    g_checks++; \
    if (!(cond)) { g_fails++; fprintf(stderr, "FAIL line %d: %s\n", __LINE__, (msg)); } \
} while (0)

static void test_divider_constants(void)
{
    int32_t mv = 0;

    CHECK(y35a_pd1502_batt_id_divider_check() == Y35A_BATT_ID_OK, "divider self-check");
    CHECK(y35a_pd1502_batt_id_divider_mv(100, &mv) == Y35A_BATT_ID_OK && mv == 900, "100k -> 900 mV");
    CHECK(y35a_pd1502_batt_id_divider_mv(50, &mv) == Y35A_BATT_ID_OK && mv == 600, "50k -> 600 mV");
    CHECK((900 + 600) / 2 == 750, "midpoint 750 mV");
    CHECK(y35a_pd1502_batt_id_divider_mv(0, &mv) == Y35A_BATT_ID_OK && mv == 0, "0k -> 0 mV");
    CHECK(y35a_pd1502_batt_id_divider_mv(-1, &mv) == Y35A_BATT_ID_ERR_OUT_OF_RANGE
        && mv == Y35A_BATT_ID_MV_UNKNOWN, "negative R rejected");
    CHECK(y35a_pd1502_batt_id_divider_mv(100, NULL) == Y35A_BATT_ID_ERR_NULL, "NULL out rejected");

    CHECK(y35a_pd1502_batt_id_code_to_mv(16383, &mv) == Y35A_BATT_ID_OK && mv == 900, "code 16383 -> 900 mV");
    CHECK(y35a_pd1502_batt_id_code_to_mv(10922, &mv) == Y35A_BATT_ID_OK && mv == 600, "code 10922 -> 600 mV");
    CHECK(y35a_pd1502_batt_id_code_to_mv(13653, &mv) == Y35A_BATT_ID_OK && mv == 750, "code 13653 -> 750 mV");
    CHECK(y35a_pd1502_batt_id_code_to_mv(0, &mv) == Y35A_BATT_ID_OK && mv == 0, "code 0 -> 0 mV");
    CHECK(y35a_pd1502_batt_id_code_to_mv(32767, &mv) == Y35A_BATT_ID_OK && mv == 1800, "code 32767 -> 1800 mV");
    CHECK(y35a_pd1502_batt_id_code_to_mv(-1, &mv) == Y35A_BATT_ID_ERR_OUT_OF_RANGE
        && mv == Y35A_BATT_ID_MV_UNKNOWN, "code -1 rejected");
    CHECK(y35a_pd1502_batt_id_code_to_mv(32768, &mv) == Y35A_BATT_ID_ERR_OUT_OF_RANGE, "code 32768 rejected");
}

static void test_profile_windows(void)
{
    int32_t profile = 99;
    uint32_t flags = 0xffffffffu;

    CHECK(y35a_pd1502_batt_id_mv_to_profile(1, 900, &profile, &flags) == Y35A_BATT_ID_OK
        && profile == Y35A_OCV_PROFILE_ATL_DS && flags == 0u, "900 mV -> atl-ds");
    CHECK(y35a_pd1502_batt_id_mv_to_profile(1, 600, &profile, &flags) == Y35A_BATT_ID_OK
        && profile == Y35A_OCV_PROFILE_SONY_XWD && flags == 0u, "600 mV -> sony-xwd");

    CHECK(y35a_pd1502_batt_id_mv_to_profile(1, 820, &profile, &flags) == Y35A_BATT_ID_OK
        && profile == Y35A_OCV_PROFILE_ATL_DS, "820 mV low edge -> atl-ds");
    CHECK(y35a_pd1502_batt_id_mv_to_profile(1, 980, &profile, &flags) == Y35A_BATT_ID_OK
        && profile == Y35A_OCV_PROFILE_ATL_DS, "980 mV high edge -> atl-ds");
    CHECK(y35a_pd1502_batt_id_mv_to_profile(1, 520, &profile, &flags) == Y35A_BATT_ID_OK
        && profile == Y35A_OCV_PROFILE_SONY_XWD, "520 mV low edge -> sony-xwd");
    CHECK(y35a_pd1502_batt_id_mv_to_profile(1, 680, &profile, &flags) == Y35A_BATT_ID_OK
        && profile == Y35A_OCV_PROFILE_SONY_XWD, "680 mV high edge -> sony-xwd");

    CHECK(y35a_pd1502_batt_id_mv_to_profile(1, 750, &profile, &flags) == Y35A_BATT_ID_ERR_AMBIGUOUS
        && profile == Y35A_OCV_PROFILE_UNKNOWN && flags == Y35A_BATT_ID_FLAG_AMBIGUOUS, "750 mV midpoint -> UNKNOWN");
    CHECK(y35a_pd1502_batt_id_mv_to_profile(1, 681, &profile, &flags) == Y35A_BATT_ID_ERR_AMBIGUOUS
        && profile == Y35A_OCV_PROFILE_UNKNOWN, "681 mV -> UNKNOWN");
    CHECK(y35a_pd1502_batt_id_mv_to_profile(1, 819, &profile, &flags) == Y35A_BATT_ID_ERR_AMBIGUOUS
        && profile == Y35A_OCV_PROFILE_UNKNOWN, "819 mV -> UNKNOWN");
    CHECK(y35a_pd1502_batt_id_mv_to_profile(1, 519, &profile, &flags) == Y35A_BATT_ID_ERR_AMBIGUOUS
        && profile == Y35A_OCV_PROFILE_UNKNOWN, "519 mV -> UNKNOWN");
    CHECK(y35a_pd1502_batt_id_mv_to_profile(1, 981, &profile, &flags) == Y35A_BATT_ID_ERR_AMBIGUOUS
        && profile == Y35A_OCV_PROFILE_UNKNOWN, "981 mV -> UNKNOWN");
    CHECK(y35a_pd1502_batt_id_mv_to_profile(1, 0, &profile, &flags) == Y35A_BATT_ID_ERR_AMBIGUOUS
        && profile == Y35A_OCV_PROFILE_UNKNOWN, "0 mV -> UNKNOWN");
    CHECK(y35a_pd1502_batt_id_mv_to_profile(1, 1800, &profile, &flags) == Y35A_BATT_ID_ERR_AMBIGUOUS
        && profile == Y35A_OCV_PROFILE_UNKNOWN, "1800 mV -> UNKNOWN");

    CHECK(y35a_pd1502_batt_id_mv_to_profile(1, -1, &profile, &flags) == Y35A_BATT_ID_ERR_OUT_OF_RANGE
        && profile == Y35A_OCV_PROFILE_UNKNOWN && flags == Y35A_BATT_ID_FLAG_OUT_OF_RANGE, "-1 mV -> out of range");
    CHECK(y35a_pd1502_batt_id_mv_to_profile(1, 1801, &profile, &flags) == Y35A_BATT_ID_ERR_OUT_OF_RANGE
        && profile == Y35A_OCV_PROFILE_UNKNOWN && flags == Y35A_BATT_ID_FLAG_OUT_OF_RANGE, "1801 mV -> out of range");
    CHECK(y35a_pd1502_batt_id_mv_to_profile(1, 900000, &profile, &flags) == Y35A_BATT_ID_ERR_OUT_OF_RANGE
        && profile == Y35A_OCV_PROFILE_UNKNOWN, "900000 mV -> out of range");
}

static void test_calibration_gate(void)
{
    int32_t profile = 99;
    uint32_t flags = 0;

    CHECK(y35a_pd1502_batt_id_mv_to_profile(0, 900, &profile, &flags) == Y35A_BATT_ID_ERR_UNCALIBRATED
        && profile == Y35A_OCV_PROFILE_UNKNOWN && flags == Y35A_BATT_ID_FLAG_UNCALIBRATED, "calibrated 0 -> UNKNOWN");
    CHECK(y35a_pd1502_batt_id_mv_to_profile(0, 600, &profile, &flags) == Y35A_BATT_ID_ERR_UNCALIBRATED
        && profile == Y35A_OCV_PROFILE_UNKNOWN, "calibrated 0 sony voltage -> UNKNOWN");
    CHECK(y35a_pd1502_batt_id_mv_to_profile(2, 900, &profile, &flags) == Y35A_BATT_ID_ERR_UNCALIBRATED
        && profile == Y35A_OCV_PROFILE_UNKNOWN, "calibrated 2 -> UNKNOWN");
    CHECK(y35a_pd1502_batt_id_mv_to_profile(-1, 900, &profile, &flags) == Y35A_BATT_ID_ERR_UNCALIBRATED
        && profile == Y35A_OCV_PROFILE_UNKNOWN, "calibrated -1 -> UNKNOWN");
    CHECK(y35a_pd1502_batt_id_mv_to_profile(0, 900, NULL, &flags) == Y35A_BATT_ID_ERR_NULL, "NULL profile rejected");
    CHECK(y35a_pd1502_batt_id_mv_to_profile(0, 900, &profile, NULL) == Y35A_BATT_ID_ERR_NULL
        && profile == Y35A_OCV_PROFILE_UNKNOWN, "NULL flags rejected");
}

static void test_end_to_end(void)
{
    int32_t profile = 99;
    int32_t soc = 99;
    uint32_t flags = 0xffffffffu;
    y35a_batt_id_status_t st;
    y35a_ocv_status_t lst;
    int32_t ref_soc = 0;
    uint32_t ref_flags = 0;
    int32_t temp;
    int32_t ocv;
    int32_t profile_index;
    int32_t batt_mv;

    st = y35a_pd1502_decode_soc_from_id_ocv(1, 900, 25, 3690, &profile, &soc, &flags);
    CHECK(st == Y35A_BATT_ID_OK && profile == Y35A_OCV_PROFILE_ATL_DS && soc == 11 && flags == 0u,
        "end-to-end atl-ds 25C 3690 mV -> 11 %");

    st = y35a_pd1502_decode_soc_from_id_ocv(1, 600, 25, 3800, &profile, &soc, &flags);
    CHECK(st == Y35A_BATT_ID_OK && profile == Y35A_OCV_PROFILE_SONY_XWD && soc >= 0 && soc <= 100,
        "end-to-end sony-xwd 25C 3800 mV in range");

    st = y35a_pd1502_decode_soc_from_id_ocv(1, 900, 25, 2500, &profile, &soc, &flags);
    CHECK(st == Y35A_BATT_ID_OK && soc == 0 && flags == Y35A_OCV_FLAG_CLAMP_LOW, "end-to-end clamp low");
    st = y35a_pd1502_decode_soc_from_id_ocv(1, 900, 25, 5000, &profile, &soc, &flags);
    CHECK(st == Y35A_BATT_ID_OK && soc == 100 && flags == Y35A_OCV_FLAG_CLAMP_HIGH, "end-to-end clamp high");

    st = y35a_pd1502_decode_soc_from_id_ocv(0, 900, 25, 3690, &profile, &soc, &flags);
    CHECK(st == Y35A_BATT_ID_ERR_UNCALIBRATED && profile == Y35A_OCV_PROFILE_UNKNOWN
        && soc == Y35A_OCV_SOC_UNKNOWN && flags == Y35A_BATT_ID_FLAG_UNCALIBRATED,
        "end-to-end uncalibrated -> UNKNOWN SOC");
    st = y35a_pd1502_decode_soc_from_id_ocv(1, 750, 25, 3690, &profile, &soc, &flags);
    CHECK(st == Y35A_BATT_ID_ERR_AMBIGUOUS && profile == Y35A_OCV_PROFILE_UNKNOWN
        && soc == Y35A_OCV_SOC_UNKNOWN && flags == Y35A_BATT_ID_FLAG_AMBIGUOUS,
        "end-to-end midpoint -> UNKNOWN SOC");
    st = y35a_pd1502_decode_soc_from_id_ocv(1, 2000, 25, 3690, &profile, &soc, &flags);
    CHECK(st == Y35A_BATT_ID_ERR_OUT_OF_RANGE && soc == Y35A_OCV_SOC_UNKNOWN, "end-to-end out of range");
    st = y35a_pd1502_decode_soc_from_id_ocv(1, 900, 61, 3690, &profile, &soc, &flags);
    CHECK(st == Y35A_BATT_ID_ERR_LUT && soc == Y35A_OCV_SOC_UNKNOWN
        && (flags & Y35A_BATT_ID_FLAG_LUT_ERROR) != 0u, "end-to-end temp 61 -> LUT error, UNKNOWN SOC");
    st = y35a_pd1502_decode_soc_from_id_ocv(1, 900, 25, 3690, NULL, &soc, &flags);
    CHECK(st == Y35A_BATT_ID_ERR_NULL && soc == Y35A_OCV_SOC_UNKNOWN, "end-to-end NULL profile rejected");
    st = y35a_pd1502_decode_soc_from_id_ocv(1, 900, 25, 3690, &profile, NULL, &flags);
    CHECK(st == Y35A_BATT_ID_ERR_NULL && profile == Y35A_OCV_PROFILE_UNKNOWN, "end-to-end NULL soc rejected");
    st = y35a_pd1502_decode_soc_from_id_ocv(1, 900, 25, 3690, &profile, &soc, NULL);
    CHECK(st == Y35A_BATT_ID_ERR_NULL && soc == Y35A_OCV_SOC_UNKNOWN, "end-to-end NULL flags rejected");

    for (profile_index = 0; profile_index < 2; profile_index++) {
        batt_mv = (profile_index == 0) ? 900 : 600;
        for (temp = -20; temp <= 60; temp++) {
            for (ocv = 2900; ocv <= 4400; ocv += 7) {
                st = y35a_pd1502_decode_soc_from_id_ocv(1, batt_mv, temp, ocv, &profile, &soc, &flags);
                lst = y35a_ocv_mv_to_soc_pct(profile, temp, ocv, &ref_soc, &ref_flags);
                CHECK(st == Y35A_BATT_ID_OK && lst == Y35A_OCV_OK && soc == ref_soc && flags == ref_flags,
                    "end-to-end matches direct LUT lookup");
                CHECK(soc >= 0 && soc <= 100, "end-to-end SOC in range");
            }
        }
    }
}

int main(void)
{
    test_divider_constants();
    test_profile_windows();
    test_calibration_gate();
    test_end_to_end();
    printf("gate=1 checks=%d fails=%d\n", g_checks, g_fails);
    return (g_fails == 0) ? 0 : 1;
}
