/* SPDX-License-Identifier: BSD-2-Clause-Patent
 * Offline read-only wrapper. Default closed. No mapping, clock, power, reset,
 * flash, IRQ or bus command exists here. The read callback is a test seam that
 * production must leave NULL; v142 preflight refuses every request first.
 */
#ifndef Y35A_CAMERA_CCI_STAGE3_RO_WRAP_V1_H
#define Y35A_CAMERA_CCI_STAGE3_RO_WRAP_V1_H

#include <stddef.h>
#include <stdint.h>
#include "y35a_camera_cci_stage3_ro_v1.h"

#ifdef __cplusplus
extern "C" {
#endif

enum y35a_cam3_wrap_status {
    Y35A_CAM3_WRAP_ERR_PRIOR = -2621,
    Y35A_CAM3_WRAP_ERR_WHITELIST_EMPTY = -2622,
    Y35A_CAM3_WRAP_ERR_PARENT = -2623
};

/* Every field starts at zero. Priors are unconfirmed until evidence exists. */
typedef struct {
    uint8_t enabled;
    uint8_t cci_clk_prior;
    uint8_t sensor_power_prior;
} y35a_cam3_wrap_config_t;

typedef int (*y35a_cam3_wrap_read_fn)(void *context, uint64_t address,
                                      uint32_t *value);

typedef struct {
    y35a_cam3_wrap_config_t config;
    y35a_cam3_wrap_read_fn read;
    void *context;
} y35a_cam3_wrap_t;

y35a_cam3_wrap_config_t y35a_cam3_wrap_default_config(void);
size_t y35a_cam3_wrap_id_whitelist_count(void);
int y35a_cam3_wrap_sensor_id_allowed(uint32_t dt_slave_raw, uint64_t address,
                                     uint64_t bytes, uint32_t value);
int y35a_cam3_wrap_flash_access_allowed(void);
int y35a_cam3_wrap_verify_flash_parent(uint64_t parent_base,
                                       uint32_t child_reg_raw);
int y35a_cam3_wrap_read_sensor_id(const y35a_cam3_wrap_t *wrap,
                                  const y35a_cam3_request_t *request,
                                  uint32_t *value);

#ifdef __cplusplus
}
#endif
#endif
