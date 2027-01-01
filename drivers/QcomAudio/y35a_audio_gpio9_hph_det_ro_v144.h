#ifndef Y35A_AUDIO_GPIO9_HPH_DET_RO_V144_H
#define Y35A_AUDIO_GPIO9_HPH_DET_RO_V144_H

#include <stddef.h>
#include <stdint.h>

/*
 * Read-only sampler for the headset insertion-detect candidate GPIO9.
 * Source candidate: dtb10.dts:794-806 node headset_gpio_irq, qcom,pins = <0x3f 0x09>.
 * Status: GPIO index UNVERIFIED in its cell semantics; polarity UNVERIFIED.
 * Default configuration is gate closed and polarity UNVERIFIED (zero-initialized).
 * This header performs exactly one volatile load of the caller-supplied IN_OUT word.
 * It never stores to the register and never computes a register address itself.
 */

#define Y35A_HPH_DET_GPIO_INDEX 9u
#define Y35A_HPH_DET_IN_OUT_BIT 0u

#define Y35A_HPH_DET_ERR_GATE_CLOSED         (-4920)
#define Y35A_HPH_DET_ERR_NULL_ARG            (-4921)
#define Y35A_HPH_DET_ERR_POLARITY_UNVERIFIED (-4922)
#define Y35A_HPH_DET_ERR_BAD_POLARITY        (-4923)
#define Y35A_HPH_DET_ERR_BAD_GATE_VALUE      (-4924)
#define Y35A_HPH_DET_ERR_BAD_RAW_BIT         (-4925)

#define Y35A_HPH_DET_POL_UNVERIFIED  0u
#define Y35A_HPH_DET_POL_ACTIVE_LOW  1u
#define Y35A_HPH_DET_POL_ACTIVE_HIGH 2u

#define Y35A_HPH_DET_STATE_NOT_INSERTED 0
#define Y35A_HPH_DET_STATE_INSERTED     1

typedef struct y35a_hph_det_ro_cfg {
    uint32_t gate_open;
    uint32_t polarity;
} y35a_hph_det_ro_cfg_t;

#define Y35A_HPH_DET_RO_DEFAULT_CFG {0u, Y35A_HPH_DET_POL_UNVERIFIED}

static inline int y35a_hph_det_ro_read_raw_bit(
    const y35a_hph_det_ro_cfg_t *cfg,
    const volatile uint32_t *in_out_reg,
    uint32_t *out_raw_bit)
{
    if (cfg == NULL || in_out_reg == NULL || out_raw_bit == NULL) {
        return Y35A_HPH_DET_ERR_NULL_ARG;
    }
    if (cfg->gate_open > 1u) {
        return Y35A_HPH_DET_ERR_BAD_GATE_VALUE;
    }
    if (cfg->gate_open == 0u) {
        return Y35A_HPH_DET_ERR_GATE_CLOSED;
    }
    *out_raw_bit = (*in_out_reg >> Y35A_HPH_DET_IN_OUT_BIT) & 1u;
    return 0;
}

static inline int y35a_hph_det_ro_interpret(
    const y35a_hph_det_ro_cfg_t *cfg,
    uint32_t raw_bit,
    int *out_state)
{
    if (cfg == NULL || out_state == NULL) {
        return Y35A_HPH_DET_ERR_NULL_ARG;
    }
    if (raw_bit > 1u) {
        return Y35A_HPH_DET_ERR_BAD_RAW_BIT;
    }
    switch (cfg->polarity) {
    case Y35A_HPH_DET_POL_UNVERIFIED:
        return Y35A_HPH_DET_ERR_POLARITY_UNVERIFIED;
    case Y35A_HPH_DET_POL_ACTIVE_LOW:
        *out_state = (raw_bit == 0u) ? Y35A_HPH_DET_STATE_INSERTED : Y35A_HPH_DET_STATE_NOT_INSERTED;
        return 0;
    case Y35A_HPH_DET_POL_ACTIVE_HIGH:
        *out_state = (raw_bit == 1u) ? Y35A_HPH_DET_STATE_INSERTED : Y35A_HPH_DET_STATE_NOT_INSERTED;
        return 0;
    default:
        return Y35A_HPH_DET_ERR_BAD_POLARITY;
    }
}

static inline int y35a_hph_det_ro_sample(
    const y35a_hph_det_ro_cfg_t *cfg,
    const volatile uint32_t *in_out_reg,
    int *out_state)
{
    uint32_t raw_bit = 0u;
    int status;

    if (out_state == NULL) {
        return Y35A_HPH_DET_ERR_NULL_ARG;
    }
    status = y35a_hph_det_ro_read_raw_bit(cfg, in_out_reg, &raw_bit);
    if (status != 0) {
        return status;
    }
    return y35a_hph_det_ro_interpret(cfg, raw_bit, out_state);
}

#endif
