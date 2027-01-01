/* SPDX-License-Identifier: BSD-2-Clause-Patent
 * Offline policy only. No mapping, hardware load, callback or bus command.
 * A METADATA_MATCH is a catalog match, never permission to access hardware.
 * Unknown sensor ID registers have no entries, including register zero.
 */
#ifndef Y35A_CAMERA_CCI_STAGE3_RO_V1_H
#define Y35A_CAMERA_CCI_STAGE3_RO_V1_H

#include <stddef.h>
#include <stdint.h>

#ifdef __cplusplus
extern "C" {
#endif

/* DTB10 facts, not proof of hardware state or wire-address encoding. */
#define Y35A_CAM3_CCI_BASE UINT64_C(0x01b0c000)
#define Y35A_CAM3_CCI_LENGTH UINT64_C(0x1000)
#define Y35A_CAM3_MCLK_HZ UINT32_C(23880000)
#define Y35A_CAM3_FLASH_DT_RAW UINT32_C(0x66)
#define Y35A_CAM3_FLASH_PARENT_BASE UINT64_C(0x078b7000)

/* Unconditional defaults. No caller-supplied attestation can open this API. */
#define Y35A_CAM3_DEFAULT_GATE_OPEN 0u
#define Y35A_CAM3_CCI_CLK_READY 0u
#define Y35A_CAM3_SENSOR_POWER_READY 0u
#define Y35A_CAM3_SENSOR_VERIFIED 0u

enum y35a_cam3_status {
    Y35A_CAM3_METADATA_MATCH = 0,
    Y35A_CAM3_ERR_NULL = -2601,
    Y35A_CAM3_ERR_OPERATION = -2602,
    Y35A_CAM3_ERR_DOMAIN = -2603,
    Y35A_CAM3_ERR_MASTER = -2604,
    Y35A_CAM3_ERR_FLASH = -2605,
    Y35A_CAM3_ERR_SLAVE = -2606,
    Y35A_CAM3_ERR_WIDTH = -2607,
    Y35A_CAM3_ERR_ALIGNMENT = -2608,
    Y35A_CAM3_ERR_RANGE = -2609,
    Y35A_CAM3_ERR_NOT_LISTED = -2610,
    Y35A_CAM3_ERR_ID_UNCONFIRMED = -2611,
    Y35A_CAM3_ERR_GATE_CLOSED = -2612,
    Y35A_CAM3_ERR_EVIDENCE = -2613
};

enum y35a_cam3_domain {
    Y35A_CAM3_DOMAIN_CCI_MMIO = 1,
    Y35A_CAM3_DOMAIN_SENSOR_ID = 2
};

/* These are policy labels for proposed operations, not executable commands. */
enum y35a_cam3_operation {
    Y35A_CAM3_OP_READ = 1,
    Y35A_CAM3_OP_WRITE = 2,
    Y35A_CAM3_OP_RMW = 3,
    Y35A_CAM3_OP_IRQ_ACK = 4,
    Y35A_CAM3_OP_FIFO_POP = 5,
    Y35A_CAM3_OP_POWER_ON = 6,
    Y35A_CAM3_OP_CLOCK_ON = 7,
    Y35A_CAM3_OP_FLASH_TRIGGER = 8
};

typedef struct {
    const char *name;
    uint32_t dt_slave_raw; /* Preserve qcom,slave-addr; do not shift or cast. */
    uint32_t dt_node_reg;  /* Distinct from slave-addr for cm9461/s5k5e2. */
    uint32_t master;
    uint32_t mclk_hz;
    uint32_t dt_line;
    uint8_t isolated;
    uint8_t wire_encoding_verified;
    uint8_t id_register_known;
    uint8_t id_value_known;
    uint8_t device_verified;
} y35a_cam3_sensor_t;

typedef struct {
    const char *name;
    uint64_t address;
    uint64_t bytes;
    uint8_t offset_verified;
    uint8_t read_side_effects_verified;
} y35a_cam3_mmio_candidate_t;

/* Wide fields prevent input truncation, e.g. 0x120 silently becoming 0x20.
 * SENSOR_ID address and bytes remain abstract inputs; no register format is
 * asserted because the sensor ID whitelist is empty. */
typedef struct {
    uint32_t operation;
    uint32_t domain;
    uint32_t master;
    uint32_t dt_slave_raw; /* Must be zero for MMIO metadata requests. */
    uint64_t address;
    uint64_t bytes;
} y35a_cam3_request_t;

typedef struct {
    uint8_t gate_open;
    uint8_t cci_clk_ready;
    uint8_t sensor_power_ready;
    uint8_t sensor_verified;
    uint8_t wire_encoding_verified;
    uint8_t offsets_verified;
    uint8_t read_side_effects_verified;
    uint8_t zero_write_transport_verified;
} y35a_cam3_attestation_t;

size_t y35a_cam3_sensor_count(void);
const y35a_cam3_sensor_t *y35a_cam3_sensor_at(size_t index);
size_t y35a_cam3_mmio_candidate_count(void);
const y35a_cam3_mmio_candidate_t *y35a_cam3_mmio_candidate_at(size_t index);
size_t y35a_cam3_sensor_id_whitelist_count(void);
size_t y35a_cam3_approved_mmio_count(void);
y35a_cam3_attestation_t y35a_cam3_defaults(void);

/* Pure integer interval containment. Rejects wrapping windows and reads. */
int y35a_cam3_range_contains(uint64_t base, uint64_t span,
                            uint64_t address, uint64_t bytes);
/* Validates metadata only; does not read any physical address. */
int y35a_cam3_validate_metadata(const y35a_cam3_request_t *request);
/* Always refuses in this revision, including for a valid catalog entry. */
int y35a_cam3_preflight(const y35a_cam3_request_t *request);

#ifdef __cplusplus
}
#endif
#endif
