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

/* v142 speaker extension. M0 above remains a RAM-only contract. This separate
 * opt-in prepares a muted Primary path; it never grants amp/clock writes.
 * DTB10 sound: qcom,msm-ext-pa=primary, qcom,msm-smart-pa=tfa98xx.
 * UNVERIFIED: PRI pin functions, LPASS base/clock/reset bits, amplifier gain
 * register encoding and power/reset sequence. No SEC register alias is used. */
#ifndef Y35A_TFA9897_PRI_ENABLED
#define Y35A_TFA9897_PRI_ENABLED 0
#endif
#if Y35A_TFA9897_PRI_ENABLED != 0 && Y35A_TFA9897_PRI_ENABLED != 1
#error Y35A_TFA9897_PRI_ENABLED_must_be_zero_or_one
#endif

enum {
    Y35A_PRI_PRIMARY = 0, Y35A_PRI_SECONDARY = 1,
    /* Software PCM amplitude ceiling only; NOT a verified amp register.
     * 1024/32768 full-scale is a conservative engineering limit, not a
     * measured speaker-safe acoustic level. Hardware stays muted. */
    Y35A_PRI_GAIN_Q15_MAX = 1024,
    Y35A_PRI_DISABLED = -32, Y35A_PRI_DENY_SECONDARY = -33,
    Y35A_PRI_DENY_ROUTE = -34, Y35A_PRI_DENY_GAIN = -35,
    Y35A_PRI_DENY_UNMUTE = -36, Y35A_PRI_NO_CAPTURE = -37,
    Y35A_PRI_UNVERIFIED_BITS = -38, Y35A_PRI_DENY_FORMAT = -39,
    Y35A_PRI_LIVE_NOT_BOUND = -40
};

typedef struct {
    uint32_t enabled, route, gain_q15, default_muted;
} y35a_tfa_pri_config;

typedef struct {
    uint32_t route, rate_hz, channels, slot_bits, bitclock_hz;
    uint32_t codec_mclk_hz, osr_hz, lpass_base;
    uint32_t pins_verified, clock_bits_verified, program_permitted;
} y35a_tfa_pri_clocks;

typedef struct {
    int code;
    uint32_t muted, amp_enabled, gain_q15, revision_classified;
    uint32_t test_tone_permitted;
    y35a_tfa_result probe;
    y35a_tfa_pri_clocks clocks;
} y35a_tfa_pri_state;

static inline y35a_tfa_pri_config y35a_tfa_pri_defaults(void)
{
    const y35a_tfa_pri_config c = {0u, Y35A_PRI_PRIMARY, 0u, 1u};
    return c;
}

static inline y35a_tfa_pri_state y35a_tfa_pri_reset(void)
{
    y35a_tfa_pri_state s = {Y35A_PRI_DISABLED, 1u, 0u, 0u, 0u, 0u,
        {Y35A_TFA_UNKNOWN, Y35A_TFA_CONFIG, 0u, 0u, 0u, 0u},
        {Y35A_PRI_PRIMARY, 0u, 0u, 0u, 0u, 0u, 0u, 0u, 0u, 0u, 0u}};
    return s;
}

/* Exact, unique literal token in the bounded boot field. The new key has
 * no bitmap alias. Reject duplicate keys, alternate numbers and truncation. */
static inline int y35a_tfa_pri_requested(const char *line, size_t cap)
{
    static const char key[] = "y35a_tfa_pri";
    size_t n = 0u, i = 0u;
    unsigned seen = 0u;
    if (!line || !cap) return 0;
    if (cap > 256u) cap = 256u;
    while (n < cap && line[n]) {
        unsigned char c = (unsigned char)line[n++];
        if ((c < 0x21u && c != ' ' && c != '\t') || c > 0x7eu ||
            c == '"' || c == '\'' || c == '\\') return 0;
    }
    if (n == cap) return 0;
    while (i < n) {
        size_t start, len, k = 0u;
        while (i < n && (line[i] == ' ' || line[i] == '\t')) ++i;
        start = i;
        while (i < n && line[i] != ' ' && line[i] != '\t') ++i;
        len = i - start;
        while (k < sizeof(key) - 1u && k < len && line[start+k] == key[k]) ++k;
        if (k == sizeof(key) - 1u && (k == len || line[start+k] == '=')) {
            if (++seen != 1u || len != sizeof(key) + 1u ||
                line[start+k] != '=' || line[start+k+1u] != '1') return 0;
        }
    }
    return seen == 1u;
}

static inline int y35a_tfa_pri_config_check(const y35a_tfa_pri_config *c)
{
    if (!Y35A_TFA9897_PRI_ENABLED) return Y35A_PRI_DISABLED;
    if (!c) return Y35A_TFA_BAD_ARG;
    if (c->enabled != 1u) return Y35A_PRI_DISABLED;
    if (c->route == Y35A_PRI_SECONDARY) return Y35A_PRI_DENY_SECONDARY;
    if (c->route != Y35A_PRI_PRIMARY) return Y35A_PRI_DENY_ROUTE;
    if (c->gain_q15 > Y35A_PRI_GAIN_Q15_MAX) return Y35A_PRI_DENY_GAIN;
    if (c->default_muted != 1u) return Y35A_PRI_DENY_UNMUTE;
    return Y35A_TFA_OK;
}

/* REV classifier: count is the actual transport length or Y35A_TFA_* error.
 * High byte is retained, never treated as a proven silicon stepping. */
static inline y35a_tfa_result y35a_tfa_pri_revision(int count, const uint8_t *wire)
{
    y35a_tfa_result r = {Y35A_TFA_LENGTH, Y35A_TFA_REV, 0u, 0u, 0u, 0u};
    if (count != 2) { r.code = count < 0 ? count : Y35A_TFA_LENGTH; return r; }
    if (!wire) { r.code = Y35A_TFA_BAD_ARG; return r; }
    r.revision = (uint16_t)(((uint32_t)wire[0] << 8) | wire[1]);
    r.have_revision = 1u;
    r.code = (r.revision & 0xffu) == Y35A_TFA_FAMILY
        ? Y35A_TFA_OK : Y35A_TFA_MISMATCH;
    return r;
}

/* Primary MI2S/LPASS skeleton. Values below describe a proposed PCM format,
 * not clock register programming. 9.6 MHz is the DT codec MCLK request, not
 * proof of PRI OSR parent/rate. Unknown addresses/bits stay zero and deny. */
static inline int y35a_tfa_pri_clock_prepare(y35a_tfa_pri_clocks *p,
    uint32_t route, uint32_t rate, uint32_t channels, uint32_t slot_bits)
{
    const y35a_tfa_pri_clocks empty = {0u,0u,0u,0u,0u,0u,0u,0u,0u,0u,0u};
    if (!p) return Y35A_TFA_BAD_ARG;
    *p = empty;
    if (route == Y35A_PRI_SECONDARY) return Y35A_PRI_DENY_SECONDARY;
    if (route != Y35A_PRI_PRIMARY) return Y35A_PRI_DENY_ROUTE;
    if (rate != 48000u || channels != 2u || slot_bits != 16u)
        return Y35A_PRI_DENY_FORMAT;
    p->route = route; p->rate_hz = rate; p->channels = channels;
    p->slot_bits = slot_bits; p->bitclock_hz = rate * channels * slot_bits;
    p->codec_mclk_hz = 9600000u;
    return Y35A_PRI_UNVERIFIED_BITS;
}

static inline int y35a_tfa_pri_set_gain(y35a_tfa_pri_state *s, uint32_t gain)
{
    if (!s) return Y35A_TFA_BAD_ARG;
    s->muted = 1u; s->amp_enabled = 0u; s->test_tone_permitted = 0u;
    if (gain > Y35A_PRI_GAIN_Q15_MAX) {
        s->gain_q15 = 0u; return Y35A_PRI_DENY_GAIN;
    }
    s->gain_q15 = gain;
    return Y35A_TFA_OK;
}

/* Preparation consumes an already authorized M0 RAM capture. Even a valid
 * REV never promotes capture metadata into permission for hardware writes. */
static inline int y35a_tfa_pri_prepare(const y35a_tfa_pri_config *c,
    const y35a_tfa_result *revision, y35a_tfa_pri_state *s)
{
    int rc;
    if (!s) return Y35A_TFA_BAD_ARG;
    *s = y35a_tfa_pri_reset();
    rc = y35a_tfa_pri_config_check(c);
    if (rc != Y35A_TFA_OK) { s->code = rc; return rc; }
    if (!revision) { s->code = Y35A_PRI_NO_CAPTURE; return s->code; }
    s->probe = *revision;
    if (revision->code != Y35A_TFA_OK) { s->code = revision->code; return s->code; }
    if (revision->have_revision != 1u || revision->stage != Y35A_TFA_REV ||
        (revision->revision & 0xffu) != Y35A_TFA_FAMILY) {
        s->code = Y35A_TFA_MISMATCH; return s->code;
    }
    s->revision_classified = 1u;
    (void)y35a_tfa_pri_set_gain(s, c->gain_q15);
    s->code = y35a_tfa_pri_clock_prepare(&s->clocks, c->route, 48000u, 2u, 16u);
    return s->code;
}

/* Intentional hard stop until a reviewed board register/clock/pin backend
 * and independent live REV/pin evidence exist. A runtime flag cannot skip it. */
static inline int y35a_tfa_pri_unmute(y35a_tfa_pri_state *s)
{
    if (!s) return Y35A_TFA_BAD_ARG;
    s->muted = 1u; s->amp_enabled = 0u; s->test_tone_permitted = 0u;
    s->clocks.program_permitted = 0u;
    s->code = Y35A_PRI_UNVERIFIED_BITS;
    return s->code;
}

#endif /* Y35A_TFA9897_RO_CORE_H */
