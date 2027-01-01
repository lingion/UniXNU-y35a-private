/*
 * y35a_battery_live_source_v144.h
 *
 * Read-only adapter that joins the SMB358 status, the VM_BMS OCV_DATA0
 * reference, batt_id and the OCV LUT readiness into one output structure.
 * Pure computation: no hardware I/O, no register writes, no allocation.
 * Every gate defaults to 0. With a gate closed the output is the safe
 * unknown state: every *_known flag is 0, capacity_percent holds the legacy
 * sentinel Y35A_BATT_LIVE_V144_UNKNOWN_PERCENT (50, never a measurement),
 * and external/charging flags are 0.
 */
#ifndef Y35A_BATTERY_LIVE_SOURCE_V144_H
#define Y35A_BATTERY_LIVE_SOURCE_V144_H

#include <stdint.h>
#include <string.h>

#ifndef Y35A_BATT_LIVE_V144_ENABLE
#define Y35A_BATT_LIVE_V144_ENABLE 0
#endif
#ifndef Y35A_BATT_LIVE_V144_VERIFIED_VMBMS_SOC
#define Y35A_BATT_LIVE_V144_VERIFIED_VMBMS_SOC 0
#endif
#ifndef Y35A_BATT_LIVE_V144_VERIFIED_SMB358_CHARGER
#define Y35A_BATT_LIVE_V144_VERIFIED_SMB358_CHARGER 0
#endif
#ifndef Y35A_BATT_LIVE_V144_VERIFIED_BATT_ID
#define Y35A_BATT_LIVE_V144_VERIFIED_BATT_ID 0
#endif
#ifndef Y35A_BATT_LIVE_V144_VERIFIED_OCV_LUT
#define Y35A_BATT_LIVE_V144_VERIFIED_OCV_LUT 0
#endif
#ifndef Y35A_BATT_LIVE_V144_VERIFIED_OCV_DATA0
#define Y35A_BATT_LIVE_V144_VERIFIED_OCV_DATA0 0
#endif

#define Y35A_BATT_LIVE_V144_UNKNOWN_PERCENT ((uint8_t)50)
#define Y35A_BATT_LIVE_V144_OK ((int)0)
#define Y35A_BATT_LIVE_V144_ERR_NULL ((int)-14401)
#define Y35A_BATT_LIVE_V144_ERR_DISABLED ((int)-14402)
#define Y35A_BATT_LIVE_V144_ERR_RANGE ((int)-14403)

typedef struct y35a_batt_live_v144_flag {
    uint8_t known;
    uint8_t value;
} y35a_batt_live_v144_flag_t;

typedef struct y35a_batt_live_v144_sources {
    y35a_batt_live_v144_flag_t soc_percent;
    y35a_batt_live_v144_flag_t external_connected;
    y35a_batt_live_v144_flag_t is_charging;
    y35a_batt_live_v144_flag_t batt_id_present;
    y35a_batt_live_v144_flag_t ocv_lut_ready;
    y35a_batt_live_v144_flag_t ocv_data0_known;
    uint16_t ocv_data0_raw;
    uint8_t smb358_byte_captured;
} y35a_batt_live_v144_sources_t;

typedef struct y35a_batt_live_v144 {
    uint8_t gate_enabled;
    uint8_t capacity_known;
    uint8_t capacity_percent;
    uint8_t charger_known;
    uint8_t external_connected;
    uint8_t charging_known;
    uint8_t is_charging;
    uint8_t batt_id_known;
    uint8_t batt_id_present;
    uint8_t ocv_lut_known;
    uint8_t ocv_data0_known;
    uint16_t ocv_data0_raw;
    uint8_t smb358_byte_captured;
} y35a_batt_live_v144_t;

static inline void y35a_batt_live_v144_reset(y35a_batt_live_v144_t *out)
{
    memset(out, 0, sizeof(*out));
    out->capacity_percent = Y35A_BATT_LIVE_V144_UNKNOWN_PERCENT;
}

static inline uint8_t y35a_batt_live_v144_field_usable(
    const y35a_batt_live_v144_flag_t *field, int verified)
{
    return (uint8_t)((Y35A_BATT_LIVE_V144_ENABLE != 0 && verified != 0 && field->known != 0) ? 1 : 0);
}

static inline int y35a_batt_live_v144_compose(
    const y35a_batt_live_v144_sources_t *sources, y35a_batt_live_v144_t *out)
{
    uint8_t soc_ok;
    uint8_t charger_ok;
    uint8_t charging_ok;
    uint8_t batt_id_ok;
    uint8_t lut_ok;
    uint8_t data0_ok;

    if (out == NULL) {
        return Y35A_BATT_LIVE_V144_ERR_NULL;
    }
    y35a_batt_live_v144_reset(out);
    out->gate_enabled = (uint8_t)((Y35A_BATT_LIVE_V144_ENABLE != 0) ? 1 : 0);
    if (sources == NULL) {
        return Y35A_BATT_LIVE_V144_ERR_NULL;
    }
    if (Y35A_BATT_LIVE_V144_ENABLE == 0) {
        return Y35A_BATT_LIVE_V144_ERR_DISABLED;
    }

    soc_ok = y35a_batt_live_v144_field_usable(&sources->soc_percent, Y35A_BATT_LIVE_V144_VERIFIED_VMBMS_SOC);
    charger_ok = y35a_batt_live_v144_field_usable(&sources->external_connected, Y35A_BATT_LIVE_V144_VERIFIED_SMB358_CHARGER);
    charging_ok = y35a_batt_live_v144_field_usable(&sources->is_charging, Y35A_BATT_LIVE_V144_VERIFIED_SMB358_CHARGER);
    batt_id_ok = y35a_batt_live_v144_field_usable(&sources->batt_id_present, Y35A_BATT_LIVE_V144_VERIFIED_BATT_ID);
    lut_ok = y35a_batt_live_v144_field_usable(&sources->ocv_lut_ready, Y35A_BATT_LIVE_V144_VERIFIED_OCV_LUT);
    data0_ok = y35a_batt_live_v144_field_usable(&sources->ocv_data0_known, Y35A_BATT_LIVE_V144_VERIFIED_OCV_DATA0);

    if (soc_ok != 0 && sources->soc_percent.value > 100) {
        return Y35A_BATT_LIVE_V144_ERR_RANGE;
    }
    if (soc_ok != 0) {
        out->capacity_known = 1;
        out->capacity_percent = sources->soc_percent.value;
    }
    if (charger_ok != 0) {
        out->charger_known = 1;
        out->external_connected = (uint8_t)((sources->external_connected.value != 0) ? 1 : 0);
    }
    if (charging_ok != 0 && (sources->is_charging.value == 0 || (out->charger_known != 0 && out->external_connected != 0))) {
        out->charging_known = 1;
        out->is_charging = (uint8_t)((sources->is_charging.value != 0) ? 1 : 0);
    }
    if (batt_id_ok != 0) {
        out->batt_id_known = 1;
        out->batt_id_present = (uint8_t)((sources->batt_id_present.value != 0) ? 1 : 0);
    }
    if (lut_ok != 0 && sources->ocv_lut_ready.value != 0) {
        out->ocv_lut_known = 1;
    }
    if (data0_ok != 0) {
        out->ocv_data0_known = 1;
        out->ocv_data0_raw = sources->ocv_data0_raw;
    }
    out->smb358_byte_captured = (uint8_t)((sources->smb358_byte_captured != 0) ? 1 : 0);
    return Y35A_BATT_LIVE_V144_OK;
}

static inline int y35a_batt_live_v144_invariant_ok(const y35a_batt_live_v144_t *out)
{
    if (out == NULL) {
        return 0;
    }
    if (out->capacity_known == 0 && out->capacity_percent != Y35A_BATT_LIVE_V144_UNKNOWN_PERCENT) {
        return 0;
    }
    if (out->capacity_known != 0 && out->capacity_percent > 100) {
        return 0;
    }
    if (out->external_connected != 0 && out->charger_known == 0) {
        return 0;
    }
    if (out->is_charging != 0 && (out->charging_known == 0 || out->charger_known == 0 || out->external_connected == 0)) {
        return 0;
    }
    if (out->batt_id_present != 0 && out->batt_id_known == 0) {
        return 0;
    }
    if (out->ocv_data0_known == 0 && out->ocv_data0_raw != 0) {
        return 0;
    }
    if (out->gate_enabled == 0 && (out->capacity_known != 0 || out->charger_known != 0 ||
                                   out->charging_known != 0 || out->batt_id_known != 0 ||
                                   out->ocv_lut_known != 0 || out->ocv_data0_known != 0)) {
        return 0;
    }
    return 1;
}

#endif /* Y35A_BATTERY_LIVE_SOURCE_V144_H */
