/* SPDX-License-Identifier: BSD-2-Clause-Patent */
#include "y35a_camera_cci_stage3_ro_v1.h"

/* 42d4b725:dtb10.dts lines 2737, 2866, 2797. Ordering follows the
 * pinned QcomCamera table, with cm9461 explicitly kept isolated. */
static const y35a_cam3_sensor_t sensors[] = {
    {"samsung_s5k3m2xx", 0x5au, 0x5au, 0u, Y35A_CAM3_MCLK_HZ, 2737u,
     0u, 0u, 0u, 0u, 0u},
    {"truly_s5k5e2", 0x20u, 0x02u, 0u, Y35A_CAM3_MCLK_HZ, 2866u,
     0u, 0u, 0u, 0u, 0u},
    {"truly_cm9461", 0x6cu, 0x6du, 0u, Y35A_CAM3_MCLK_HZ, 2797u,
     1u, 0u, 0u, 0u, 0u}
};

/* Exact metadata whitelist, not an approved hardware-read whitelist.
 * 42d4b725:y35a_camss_cci_ro_probe_v1.h:62-63 explicitly marks both
 * offsets UNVERIFIED_ON_PD1502. DTB10 proves only base and length.
 * No IRQ ack/clear, FIFO, master window, CAMSS or flash entry exists. */
static const y35a_cam3_mmio_candidate_t mmio_candidates[] = {
    {"CCI_HW_VERSION_UNCONFIRMED", Y35A_CAM3_CCI_BASE, UINT64_C(4), 0u, 0u},
    {"CCI_IRQ_STATUS0_UNCONFIRMED", Y35A_CAM3_CCI_BASE + UINT64_C(0x40),
     UINT64_C(4), 0u, 0u}
};

size_t y35a_cam3_sensor_count(void)
{
    return sizeof(sensors) / sizeof(sensors[0]);
}

const y35a_cam3_sensor_t *y35a_cam3_sensor_at(size_t index)
{
    return index < y35a_cam3_sensor_count() ? &sensors[index] : NULL;
}

size_t y35a_cam3_mmio_candidate_count(void)
{
    return sizeof(mmio_candidates) / sizeof(mmio_candidates[0]);
}

const y35a_cam3_mmio_candidate_t *y35a_cam3_mmio_candidate_at(size_t index)
{
    return index < y35a_cam3_mmio_candidate_count()
               ? &mmio_candidates[index] : NULL;
}

size_t y35a_cam3_sensor_id_whitelist_count(void)
{
    /* Unknown is represented by no entry, never a register-zero sentinel. */
    return 0u;
}

size_t y35a_cam3_approved_mmio_count(void)
{
    return 0u;
}

y35a_cam3_attestation_t y35a_cam3_defaults(void)
{
    const y35a_cam3_attestation_t value = {
        Y35A_CAM3_DEFAULT_GATE_OPEN, Y35A_CAM3_CCI_CLK_READY,
        Y35A_CAM3_SENSOR_POWER_READY, Y35A_CAM3_SENSOR_VERIFIED,
        0u, 0u, 0u, 0u
    };
    return value;
}

int y35a_cam3_range_contains(uint64_t base, uint64_t span,
                            uint64_t address, uint64_t bytes)
{
    uint64_t offset;
    if (span == 0u || bytes == 0u || bytes > span)
        return 0;
    if (span - 1u > UINT64_MAX - base || address < base)
        return 0;
    offset = address - base;
    return offset <= span - bytes;
}

int y35a_cam3_validate_metadata(const y35a_cam3_request_t *request)
{
    size_t i;
    if (request == NULL)
        return Y35A_CAM3_ERR_NULL;
    if (request->operation != Y35A_CAM3_OP_READ)
        return Y35A_CAM3_ERR_OPERATION;
    if (request->domain != Y35A_CAM3_DOMAIN_CCI_MMIO &&
        request->domain != Y35A_CAM3_DOMAIN_SENSOR_ID)
        return Y35A_CAM3_ERR_DOMAIN;
    if (request->master != 0u)
        return Y35A_CAM3_ERR_MASTER;
    if (request->dt_slave_raw == Y35A_CAM3_FLASH_DT_RAW)
        return Y35A_CAM3_ERR_FLASH;

    if (request->domain == Y35A_CAM3_DOMAIN_CCI_MMIO) {
        if (request->dt_slave_raw != 0u)
            return Y35A_CAM3_ERR_SLAVE;
        if (request->bytes != UINT64_C(4))
            return Y35A_CAM3_ERR_WIDTH;
        if ((request->address & UINT64_C(3)) != 0u)
            return Y35A_CAM3_ERR_ALIGNMENT;
        if (!y35a_cam3_range_contains(Y35A_CAM3_CCI_BASE,
                Y35A_CAM3_CCI_LENGTH, request->address, request->bytes))
            return Y35A_CAM3_ERR_RANGE;
        for (i = 0u; i < y35a_cam3_mmio_candidate_count(); ++i) {
            if (request->address == mmio_candidates[i].address &&
                request->bytes == mmio_candidates[i].bytes)
                return Y35A_CAM3_METADATA_MATCH;
        }
        return Y35A_CAM3_ERR_NOT_LISTED;
    }

    /* Do not infer an ID register, address width, bank or expected value. */
    if (request->bytes == 0u ||
        request->bytes - 1u > UINT64_MAX - request->address)
        return Y35A_CAM3_ERR_RANGE;
    for (i = 0u; i < y35a_cam3_sensor_count(); ++i) {
        if (request->dt_slave_raw == sensors[i].dt_slave_raw)
            return Y35A_CAM3_ERR_ID_UNCONFIRMED;
    }
    return Y35A_CAM3_ERR_SLAVE;
}

int y35a_cam3_preflight(const y35a_cam3_request_t *request)
{
    const int status = y35a_cam3_validate_metadata(request);
    const y35a_cam3_attestation_t defaults = y35a_cam3_defaults();
    if (status != Y35A_CAM3_METADATA_MATCH)
        return status;
    if (defaults.gate_open != 1u)
        return Y35A_CAM3_ERR_GATE_CLOSED;
    /* Defense in depth: even a changed gate cannot establish evidence. */
    return Y35A_CAM3_ERR_EVIDENCE;
}
