/* SPDX-License-Identifier: BSD-2-Clause-Patent */
#include "y35a_camera_cci_stage3_ro_wrap_v1.h"

y35a_cam3_wrap_config_t y35a_cam3_wrap_default_config(void)
{
    const y35a_cam3_wrap_config_t value = {0u, 0u, 0u};
    return value;
}

/* Empty by design: no sensor ID register, width, bank or expected value is
 * confirmed, so no read can be classified as an allowed ID read. */
size_t y35a_cam3_wrap_id_whitelist_count(void)
{
    return 0u;
}

int y35a_cam3_wrap_sensor_id_allowed(uint32_t dt_slave_raw, uint64_t address,
                                     uint64_t bytes, uint32_t value)
{
    (void)dt_slave_raw;
    (void)address;
    (void)bytes;
    (void)value;
    return 0;
}

/* Flash (tps61310, raw 0x66) is never an accessible target in this wrapper. */
int y35a_cam3_wrap_flash_access_allowed(void)
{
    return 0;
}

/* Verifies the DTB10 parent relation only. A match is a catalog fact, not
 * permission to touch the flash controller; access stays refused. */
int y35a_cam3_wrap_verify_flash_parent(uint64_t parent_base,
                                       uint32_t child_reg_raw)
{
    if (child_reg_raw != Y35A_CAM3_FLASH_DT_RAW)
        return Y35A_CAM3_ERR_FLASH;
    if (parent_base != Y35A_CAM3_FLASH_PARENT_BASE)
        return Y35A_CAM3_WRAP_ERR_PARENT;
    return Y35A_CAM3_METADATA_MATCH;
}

int y35a_cam3_wrap_read_sensor_id(const y35a_cam3_wrap_t *wrap,
                                  const y35a_cam3_request_t *request,
                                  uint32_t *value)
{
    int status;
    if (wrap == NULL || request == NULL || value == NULL)
        return Y35A_CAM3_ERR_NULL;
    *value = 0u;
    if (wrap->config.enabled != 1u)
        return Y35A_CAM3_ERR_GATE_CLOSED;
    if (wrap->config.cci_clk_prior != 1u ||
        wrap->config.sensor_power_prior != 1u)
        return Y35A_CAM3_WRAP_ERR_PRIOR;
    if (request->domain != Y35A_CAM3_DOMAIN_SENSOR_ID)
        return Y35A_CAM3_ERR_DOMAIN;
    status = y35a_cam3_preflight(request);
    if (status != Y35A_CAM3_METADATA_MATCH)
        return status;
    if (y35a_cam3_wrap_id_whitelist_count() == 0u)
        return Y35A_CAM3_WRAP_ERR_WHITELIST_EMPTY;
    /* No read transport is connected in this revision. */
    return Y35A_CAM3_ERR_EVIDENCE;
}
