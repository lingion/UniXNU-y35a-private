/*
 * Gate-OFF test for y35a_pd1502_batt_id_select_v143.h. Built without any -D flags, so both
 * gates keep their default of 0. Every path must fail closed and write UNKNOWN.
 */

#include <stdio.h>

#include "y35a_pd1502_batt_id_select_v143.h"

static int g_checks = 0;
static int g_fails = 0;

#define CHECK(cond, msg) do { \
    g_checks++; \
    if (!(cond)) { g_fails++; fprintf(stderr, "FAIL line %d: %s\n", __LINE__, (msg)); } \
} while (0)

int main(void)
{
    int32_t profile = 99;
    int32_t soc = 99;
    uint32_t flags = 0xffffffffu;
    y35a_batt_id_status_t st;

    CHECK(Y35A_PD1502_BATT_ID_SELECT_ENABLE == 0, "select gate defaults to 0");
    CHECK(Y35A_PD1502_OCV_LUT_ENABLE == 0, "LUT gate defaults to 0");

    st = y35a_pd1502_batt_id_mv_to_profile(1, 900, &profile, &flags);
    CHECK(st == Y35A_BATT_ID_ERR_GATED && profile == Y35A_OCV_PROFILE_UNKNOWN
        && flags == Y35A_BATT_ID_FLAG_GATED, "gate off, calibrated atl voltage -> UNKNOWN");
    st = y35a_pd1502_batt_id_mv_to_profile(1, 600, &profile, &flags);
    CHECK(st == Y35A_BATT_ID_ERR_GATED && profile == Y35A_OCV_PROFILE_UNKNOWN,
        "gate off, calibrated sony voltage -> UNKNOWN");

    st = y35a_pd1502_decode_soc_from_id_ocv(1, 900, 25, 3690, &profile, &soc, &flags);
    CHECK(st == Y35A_BATT_ID_ERR_GATED && profile == Y35A_OCV_PROFILE_UNKNOWN
        && soc == Y35A_OCV_SOC_UNKNOWN && flags == Y35A_BATT_ID_FLAG_GATED,
        "gate off end-to-end -> UNKNOWN");
    st = y35a_pd1502_decode_soc_from_id_ocv(1, 600, 25, 3800, &profile, &soc, &flags);
    CHECK(st == Y35A_BATT_ID_ERR_GATED && soc == Y35A_OCV_SOC_UNKNOWN, "gate off end-to-end sony -> UNKNOWN");

    /* Pure math helpers are not gated: they carry no decision. */
    CHECK(y35a_pd1502_batt_id_divider_check() == Y35A_BATT_ID_OK, "divider self-check still passes with gate off");

    printf("gate=0 checks=%d fails=%d\n", g_checks, g_fails);
    return (g_fails == 0) ? 0 : 1;
}
