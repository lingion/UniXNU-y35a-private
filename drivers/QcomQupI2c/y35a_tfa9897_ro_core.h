#ifndef Y35A_TFA9897_RO_CORE_H
#define Y35A_TFA9897_RO_CORE_H

#include <stddef.h>
#include <stdint.h>

/* Goal 4 M0. Only side-effect-free snapshots are allowed. A live QUP command,
 * including a selector transfer, needs writes and is outside this contract. */
enum {
    Y35A_TFA_QUP6_BASE = 0x078ba000,
    Y35A_TFA_ADDR7 = 0x34,
    Y35A_TFA_REG_REV = 0x03,
    Y35A_TFA_REG_STATUS = 0x00,
    Y35A_TFA_FAMILY = 0x97,
    Y35A_TFA_REV_ONLY = 0,
    Y35A_TFA_REV_AND_STATUS = 1,
    Y35A_TFA_LIMIT_US = 1000  /* per callback, software budget only */
};

/* Logical RAM sources in check order. The first four go to read32. */
typedef enum {
    Y35A_TFA_GCC_AHB_VOTE, Y35A_TFA_GCC_AHB_CBCR, Y35A_TFA_GCC_QUP6_CBCR,
    Y35A_TFA_POWER, Y35A_TFA_REV, Y35A_TFA_STATUS, Y35A_TFA_CONFIG
} y35a_tfa_stage;

/* Only the independent board power-good rule is supplied by the caller. */
typedef struct {
    uint32_t must_set;
    uint32_t must_clear;
} y35a_tfa_rule;

enum {
    Y35A_TFA_OK = 0, Y35A_TFA_UNKNOWN = -1, Y35A_TFA_OFF = -2,
    Y35A_TFA_TIMEOUT = -3, Y35A_TFA_NACK = -4, Y35A_TFA_BUSY = -5,
    Y35A_TFA_ARB_LOST = -6, Y35A_TFA_IO = -7, Y35A_TFA_LENGTH = -8,
    Y35A_TFA_MISMATCH = -9, Y35A_TFA_BAD_ARG = -10,
    Y35A_TFA_NO_VOTE = -11, Y35A_TFA_DISABLED = -12
};

/* Return 0 for read32, the actual byte count for i2cRead16Be, or a negative
 * error above. Supply at most two bytes, MSB first. Both callbacks must honor
 * limit_us without retries. Never access QUP through a gate source. Return
 * UNKNOWN unless gates are stable through the sample. UINT32_MAX is unknown.
 * The adapter must decline unavailable or unauthorized samples, including
 * any that would require a live transfer, bus scan, reset or recovery. */
typedef struct {
    int (*read32)(void *ctx, y35a_tfa_stage source, uint32_t limit_us, uint32_t *raw);
    int (*i2cRead16Be)(void *ctx, uint32_t base, uint8_t addr7, uint8_t reg,
                       uint32_t limit_us, uint8_t wire[2]);
} y35a_tfa_ro_ops;

typedef struct {
    int code;
    y35a_tfa_stage stage;
    uint16_t revision, status;  /* high revision byte and all status bits unverified */
    uint8_t have_revision, have_status;  /* complete words, not an ID verdict */
} y35a_tfa_result;

/* The vote is a request. Only the two CBCRs report CLK_OFF. */
static inline int y35a_tfa_gate_state(y35a_tfa_stage source, uint32_t raw,
                                       const y35a_tfa_rule *power)
{
    const uint32_t blsp1_ahb_vote = 0x00000400u;
    const uint32_t cbcr_clk_off = 0x80000000u;
    const uint32_t qup6_enable = 0x00000001u;
    if (raw == UINT32_MAX)
        return Y35A_TFA_UNKNOWN;
    switch (source) {
    case Y35A_TFA_GCC_AHB_VOTE:
        return (raw & blsp1_ahb_vote) ? Y35A_TFA_OK : Y35A_TFA_NO_VOTE;
    case Y35A_TFA_GCC_AHB_CBCR:
        return (raw & cbcr_clk_off) ? Y35A_TFA_OFF : Y35A_TFA_OK;
    case Y35A_TFA_GCC_QUP6_CBCR:
        if (raw & cbcr_clk_off)
            return Y35A_TFA_OFF;
        return (raw & qup6_enable) ? Y35A_TFA_OK : Y35A_TFA_DISABLED;
    case Y35A_TFA_POWER:
        if (!power || !power->must_set || (power->must_set & power->must_clear))
            return Y35A_TFA_UNKNOWN;
        if ((raw & power->must_clear) || (raw & power->must_set) != power->must_set)
            return Y35A_TFA_OFF;
        return Y35A_TFA_OK;
    default:
        return Y35A_TFA_UNKNOWN;
    }
}

/* Pass NULL for power unless the source mapping and rule are verified. */
static inline y35a_tfa_result y35a_tfa9897_ro_probe(
    const y35a_tfa_ro_ops *ops, void *ctx, const y35a_tfa_rule *power,
    int include_status)
{
    y35a_tfa_result r = {Y35A_TFA_BAD_ARG, Y35A_TFA_CONFIG, 0, 0, 0, 0};
    if (!ops || !ops->read32 || !ops->i2cRead16Be ||
        (include_status != Y35A_TFA_REV_ONLY &&
         include_status != Y35A_TFA_REV_AND_STATUS))
        return r;
    r.code = Y35A_TFA_UNKNOWN;
    if (!power)
        return r;

    for (int sample = 0; sample <= include_status; ++sample) {
        /* Refresh all gates before each sample, including optional STATUS. */
        for (unsigned i = Y35A_TFA_GCC_AHB_VOTE; i <= Y35A_TFA_POWER; ++i) {
            r.stage = (y35a_tfa_stage)i;
            uint32_t raw = UINT32_MAX;
            int rc = ops->read32(ctx, r.stage, Y35A_TFA_LIMIT_US, &raw);
            if (rc != 0) {
                r.code = rc < 0 ? rc : Y35A_TFA_UNKNOWN;
                return r;
            }
            r.code = y35a_tfa_gate_state(r.stage, raw, power);
            if (r.code != Y35A_TFA_OK)
                return r;
        }

        r.stage = sample == 0 ? Y35A_TFA_REV : Y35A_TFA_STATUS;
        const uint8_t reg = sample == 0 ? Y35A_TFA_REG_REV : Y35A_TFA_REG_STATUS;
        uint8_t wire[2] = {0, 0};
        int n = ops->i2cRead16Be(ctx, Y35A_TFA_QUP6_BASE, Y35A_TFA_ADDR7, reg,
                                 Y35A_TFA_LIMIT_US, wire);
        if (n != 2) {
            r.code = n < 0 ? n : Y35A_TFA_LENGTH;
            return r;
        }
        const uint16_t word = (uint16_t)(((uint32_t)wire[0] << 8) | wire[1]);
        if (sample == 0) {
            r.revision = word;
            r.have_revision = 1;
            if ((word & 0xffu) != Y35A_TFA_FAMILY) {
                r.code = Y35A_TFA_MISMATCH;
                return r;
            }
        } else {
            r.status = word;
            r.have_status = 1;
        }
    }
    r.code = Y35A_TFA_OK;
    return r;
}

static inline const char *y35a_tfa_reason(int code)
{
    switch (code) {
    case Y35A_TFA_OK:       return "ok";
    case Y35A_TFA_UNKNOWN:  return "unknown";
    case Y35A_TFA_OFF:      return "off";
    case Y35A_TFA_TIMEOUT:  return "timeout";
    case Y35A_TFA_NACK:     return "nack";
    case Y35A_TFA_BUSY:     return "busy";
    case Y35A_TFA_NO_VOTE:  return "missing";
    case Y35A_TFA_DISABLED: return "disabled";
    case Y35A_TFA_ARB_LOST: return "arb-lost";
    case Y35A_TFA_LENGTH:   return "length";
    case Y35A_TFA_MISMATCH: return "mismatch";
    case Y35A_TFA_BAD_ARG:  return "bad-arg";
    default:                return "io";
    }
}

/* Required length including LF, excluding NUL. A nonempty destination is
 * always terminated. Pass NULL to measure. Only ordinary caller RAM is used. */
static inline size_t y35a_tfa9897_ro_format(char *dst, size_t cap, y35a_tfa_result r)
{
    static const char *const stages[] = {
        "ahb-vote", "ahb-cbcr", "qup6-cbcr", "power", "rev", "status", "config"
    };
    const unsigned stage = (unsigned)r.stage;
    const char *where = stage < sizeof(stages) / sizeof(stages[0])
                            ? stages[stage] : "?";
    char rev[5] = "----", status[5] = "----";
    for (unsigned i = 0; i < 4; ++i) {
        unsigned shift = 12 - 4 * i;
        if (r.have_revision)
            rev[i] = "0123456789abcdef"[(r.revision >> shift) & 15u];
        if (r.have_status)
            status[i] = "0123456789abcdef"[(r.status >> shift) & 15u];
    }
    const char *sep = stage <= Y35A_TFA_GCC_QUP6_CBCR ? "-" : " ";
    const char *parts[] = {"qup6 tfa9897@34 ", where, sep, y35a_tfa_reason(r.code),
                           " rev=", rev, " status_raw=", status, "\n"};
    size_t len = 0;
    for (unsigned i = 0; i < sizeof(parts) / sizeof(parts[0]); ++i) {
        for (const char *p = parts[i]; *p; ++p) {
            if (dst && len + 1 < cap)
                dst[len] = *p;
            ++len;
        }
    }
    if (dst && cap)
        dst[len < cap ? len : cap - 1] = '\0';
    return len;
}

#endif /* Y35A_TFA9897_RO_CORE_H */
