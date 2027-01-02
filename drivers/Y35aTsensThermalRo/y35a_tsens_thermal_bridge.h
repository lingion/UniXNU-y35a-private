/* SPDX-License-Identifier: BSD-2-Clause
 * Y35A (MSM8916 / PD1502) TSENS thermal telemetry and high-temperature alert bridge.
 * Header-only, C11 and C++17 compatible. Default-off and read-only by construction.
 *
 * The only hardware access is one 32-bit read callback, and only the five TM status
 * registers in the whitelist below can be requested. No write callback type, MMIO
 * store path or inline assembly exists here. An unbound read callback
 * returns Y35A_TSENS_BRIDGE_UNBOUND and never synthesizes a register value.
 *
 * Whitelist and ADC-to-mC formula: AWS-msm8916-tsens-ro-regs.md sections 1 and 3
 * (upstream Linux v6.12 tsens-v0_1.c and tsens.c). Throttle thresholds 60/80/94 C
 * with 10/10/15 C hysteresis: dtb10-stock.dts node qcom,msm-thermal, lines 7861-7869.
 * Slope and offset coefficients are supplied by the caller and are not verified here.
 */
#ifndef Y35A_TSENS_THERMAL_BRIDGE_H
#define Y35A_TSENS_THERMAL_BRIDGE_H

#include <stddef.h>
#include <stdint.h>

#ifdef __cplusplus
extern "C" {
#endif

enum {
    Y35A_TSENS_BRIDGE_SUCCESS = 0,
    Y35A_TSENS_BRIDGE_GATE_CLOSED = -3001,
    Y35A_TSENS_BRIDGE_BAD_ARGUMENT = -3002,
    Y35A_TSENS_BRIDGE_UNBOUND = -3003,
    Y35A_TSENS_BRIDGE_READ_FAILED = -3004,
    Y35A_TSENS_BRIDGE_SLOT_OUT_OF_RANGE = -3005,
    Y35A_TSENS_BRIDGE_CODE_OUT_OF_RANGE = -3006,
    Y35A_TSENS_BRIDGE_NO_COEFFICIENT = -3007,
    Y35A_TSENS_BRIDGE_BUS_FAULT = -3008
};

enum { Y35A_TSENS_BRIDGE_SENSOR_COUNT = 5 };

/* 0xFFFFFFFF is the TSENS bus-fault sentinel (same value as
 * Y35A_PD1502_TSENS_RAW_BUS_FAULT in y35a_pd1502_tsens_ro_v144.h). The whole
 * 32-bit word is compared before the 10-bit code mask is applied. */
#define Y35A_TSENS_BRIDGE_RAW_BUS_FAULT 0xFFFFFFFFu

enum {
    Y35A_TSENS_BRIDGE_LEVEL_OK = 0,
    Y35A_TSENS_BRIDGE_LEVEL_1 = 1,
    Y35A_TSENS_BRIDGE_LEVEL_2 = 2,
    Y35A_TSENS_BRIDGE_LEVEL_3 = 3
};

enum {
    Y35A_TSENS_BRIDGE_ENTER_L1_MC = 60000,
    Y35A_TSENS_BRIDGE_EXIT_L1_MC = 50000,
    Y35A_TSENS_BRIDGE_ENTER_L2_MC = 80000,
    Y35A_TSENS_BRIDGE_EXIT_L2_MC = 70000,
    Y35A_TSENS_BRIDGE_ENTER_L3_MC = 94000,
    Y35A_TSENS_BRIDGE_EXIT_L3_MC = 79000
};

static const uint32_t y35a_tsens_bridge_status_address[Y35A_TSENS_BRIDGE_SENSOR_COUNT] = {
    0x004a9030u, 0x004a9034u, 0x004a9038u, 0x004a9040u, 0x004a9044u
};

typedef int (*y35a_tsens_bridge_read32_fn)(void *ctx, uint32_t address, uint32_t *word);

typedef struct {
    y35a_tsens_bridge_read32_fn read32;
    void *ctx;
} y35a_tsens_bridge_io;

typedef struct {
    int32_t slope;
    int32_t offset;
    int valid;
} y35a_tsens_bridge_coeff;

typedef struct {
    int level;
} y35a_tsens_bridge_state;

static inline int y35a_tsens_bridge_gate_open(int present, uint32_t value)
{
    return present != 0 && value == 1u;
}

static inline void y35a_tsens_bridge_state_init(y35a_tsens_bridge_state *state)
{
    if (state)
        state->level = Y35A_TSENS_BRIDGE_LEVEL_OK;
}

static inline int y35a_tsens_bridge_read_code(int present, uint32_t value,
                                              const y35a_tsens_bridge_io *io,
                                              unsigned slot, uint16_t *raw_out)
{
    uint32_t word = 0;
    if (!y35a_tsens_bridge_gate_open(present, value))
        return Y35A_TSENS_BRIDGE_GATE_CLOSED;
    if (!io || !raw_out)
        return Y35A_TSENS_BRIDGE_BAD_ARGUMENT;
    if (slot >= Y35A_TSENS_BRIDGE_SENSOR_COUNT)
        return Y35A_TSENS_BRIDGE_SLOT_OUT_OF_RANGE;
    if (!io->read32)
        return Y35A_TSENS_BRIDGE_UNBOUND;
    if (io->read32(io->ctx, y35a_tsens_bridge_status_address[slot], &word) != 0)
        return Y35A_TSENS_BRIDGE_READ_FAILED;
    if (word == Y35A_TSENS_BRIDGE_RAW_BUS_FAULT)
        return Y35A_TSENS_BRIDGE_BUS_FAULT;
    *raw_out = (uint16_t)(word & 0x3FFu);
    return Y35A_TSENS_BRIDGE_SUCCESS;
}

static inline int y35a_tsens_bridge_code_to_mc(const y35a_tsens_bridge_coeff *coeff,
                                               uint32_t raw, int32_t *mc_out)
{
    int64_t den;
    int64_t num;
    int64_t rounded;
    int64_t mc;
    if (!coeff || !mc_out)
        return Y35A_TSENS_BRIDGE_BAD_ARGUMENT;
    if (!coeff->valid || coeff->slope <= 0)
        return Y35A_TSENS_BRIDGE_NO_COEFFICIENT;
    if (raw > 0x3FFu)
        return Y35A_TSENS_BRIDGE_CODE_OUT_OF_RANGE;
    den = coeff->slope;
    num = (int64_t)raw * 1000 - coeff->offset;
    rounded = (num + (num < 0 ? -den / 2 : den / 2)) / den;
    mc = rounded * 1000;
    if (mc < INT32_MIN || mc > INT32_MAX)
        return Y35A_TSENS_BRIDGE_CODE_OUT_OF_RANGE;
    *mc_out = (int32_t)mc;
    return Y35A_TSENS_BRIDGE_SUCCESS;
}

static inline int y35a_tsens_bridge_throttle_update(y35a_tsens_bridge_state *state, int32_t mc)
{
    int level = state->level;
    if (mc >= Y35A_TSENS_BRIDGE_ENTER_L3_MC) {
        level = Y35A_TSENS_BRIDGE_LEVEL_3;
    } else if (mc >= Y35A_TSENS_BRIDGE_ENTER_L2_MC && level < Y35A_TSENS_BRIDGE_LEVEL_2) {
        level = Y35A_TSENS_BRIDGE_LEVEL_2;
    } else if (mc >= Y35A_TSENS_BRIDGE_ENTER_L1_MC && level < Y35A_TSENS_BRIDGE_LEVEL_1) {
        level = Y35A_TSENS_BRIDGE_LEVEL_1;
    }
    for (;;) {
        if (level == Y35A_TSENS_BRIDGE_LEVEL_3 && mc < Y35A_TSENS_BRIDGE_EXIT_L3_MC) {
            level = Y35A_TSENS_BRIDGE_LEVEL_2;
            continue;
        }
        if (level == Y35A_TSENS_BRIDGE_LEVEL_2 && mc < Y35A_TSENS_BRIDGE_EXIT_L2_MC) {
            level = Y35A_TSENS_BRIDGE_LEVEL_1;
            continue;
        }
        if (level == Y35A_TSENS_BRIDGE_LEVEL_1 && mc < Y35A_TSENS_BRIDGE_EXIT_L1_MC) {
            level = Y35A_TSENS_BRIDGE_LEVEL_OK;
            continue;
        }
        break;
    }
    state->level = level;
    return level;
}

static inline int y35a_tsens_bridge_sample(int present, uint32_t value,
                                           const y35a_tsens_bridge_io *io, unsigned slot,
                                           const y35a_tsens_bridge_coeff *coeff,
                                           y35a_tsens_bridge_state *state,
                                           int32_t *mc_out, int *level_out)
{
    uint16_t raw = 0;
    int32_t mc = 0;
    int status;
    if (!y35a_tsens_bridge_gate_open(present, value))
        return Y35A_TSENS_BRIDGE_GATE_CLOSED;
    if (!state || !mc_out || !level_out)
        return Y35A_TSENS_BRIDGE_BAD_ARGUMENT;
    status = y35a_tsens_bridge_read_code(present, value, io, slot, &raw);
    if (status != Y35A_TSENS_BRIDGE_SUCCESS)
        return status;
    status = y35a_tsens_bridge_code_to_mc(coeff, raw, &mc);
    if (status != Y35A_TSENS_BRIDGE_SUCCESS)
        return status;
    *mc_out = mc;
    *level_out = y35a_tsens_bridge_throttle_update(state, mc);
    return Y35A_TSENS_BRIDGE_SUCCESS;
}

#ifdef __cplusplus
}
#endif

#endif
