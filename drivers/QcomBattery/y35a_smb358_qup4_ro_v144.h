// SPDX-License-Identifier: BSD-2-Clause-Patent
/*
 * y35a_smb358_qup4_ro_v144.h
 *
 * SMB358 (7-bit 0x57, BLSP1 QUP4, i2c@78b8000) register reads for the battery
 * bundle. The transfer engine is the SMB358 half of the order-176 probe header
 * y35a_live54_qup46_ro_v144.h, which read this chip on the PD1502 in live54
 * (rc=0 n=27). The TFA9897 / QUP6 half, with its GCC and TLMM stores, is not
 * carried over: the only stores left here are into the QUP4 controller.
 *
 * "Read only" is about the chip: it receives its address and one register
 * pointer, never a data byte. Clocks and pads are only read; if either is not
 * already usable the sample fails without touching the controller.
 * This copy inside the battery bundle is silicon_verified_total = 0.
 */
#ifndef Y35A_SMB358_QUP4_RO_V144_H
#define Y35A_SMB358_QUP4_RO_V144_H

#include <stddef.h>
#include <stdint.h>

#define Y35A_Q46_PROBE_SMB358 1

#define Y35A_Q46_OK                 0
#define Y35A_Q46_ERR_DISABLED       (-6200)
#define Y35A_Q46_ERR_NOT_REQUESTED  (-6201)
#define Y35A_Q46_ERR_READ           (-6202)
#define Y35A_Q46_ERR_WRITE          (-6203)
#define Y35A_Q46_ERR_BUS_CLOCK      (-6204) /* AHB vote or AHB branch */
#define Y35A_Q46_ERR_APPS_CLOCK     (-6205)
#define Y35A_Q46_ERR_PINMUX         (-6206)
#define Y35A_Q46_ERR_HW_VERSION     (-6207)
#define Y35A_Q46_ERR_BUS_BUSY       (-6208)
#define Y35A_Q46_ERR_STATE          (-6209)
#define Y35A_Q46_ERR_IN_TIMEOUT     (-6210)
#define Y35A_Q46_ERR_NACK           (-6211)
#define Y35A_Q46_ERR_I2C_STATUS     (-6212)
#define Y35A_Q46_ERR_BUS_TIMEOUT    (-6213)
#define Y35A_Q46_ERR_RCG            (-6214)
#define Y35A_Q46_ERR_CBCR           (-6215)
#define Y35A_Q46_ERR_RESTORE        (-6218)

/* GCC (base 0x01800000). APCS_CLOCK_BRANCH_ENA_VOTE is read, never written. */
#define Y35A_Q46_GCC_AHB_VOTE   0x01845004u
#define Y35A_Q46_GCC_AHB_CBCR   0x01801008u
#define Y35A_Q46_QUP4_RCG_CFG   0x01805004u
#define Y35A_Q46_QUP4_CBCR      0x01805020u
#define Y35A_Q46_VOTE_BLSP1_AHB 0x00000400u
#define Y35A_Q46_CBCR_ENABLE    0x00000001u
#define Y35A_Q46_CBCR_CLK_OFF   0x80000000u
#define Y35A_Q46_RCG_CFG_XO     0x00000000u /* reset value, XO bypass */
#define Y35A_Q46_RCG_CFG_XO_D1  0x00000001u /* XO divide by 1: 19.2 MHz */

/* TLMM: one 4 KiB page per pin, CFG at +0. Function field bits [5:2]. */
#define Y35A_Q46_TLMM_CFG(pin)  (0x01000000u + (uint32_t)(pin) * 0x1000u)
#define Y35A_Q46_PIN_FUNC_MASK  0x0000003cu
#define Y35A_Q46_PIN_FUNC_I2C   0x00000008u /* func 2 */
#define Y35A_Q46_PIN_I2C_CFG    0x00000008u /* func 2, no pull, 2 mA, no OE */
#define Y35A_Q46_PIN_CFG_BITS   0x000003ffu

#define Y35A_Q46_QUP4_BASE 0x078b8000u
#define Y35A_Q46_SMB_ADDR7 0x57u

/* QUP SE registers, offsets from the controller base. */
#define Y35A_Q46_SE_CONFIG      0x000u
#define Y35A_Q46_SE_STATE       0x004u
#define Y35A_Q46_SE_IO_MODE     0x008u
#define Y35A_Q46_SE_SW_RESET    0x00cu
#define Y35A_Q46_SE_OPERATIONAL 0x018u
#define Y35A_Q46_SE_ERR_FLAGS   0x01cu
#define Y35A_Q46_SE_ERR_EN      0x020u
#define Y35A_Q46_SE_HW_VERSION  0x030u
#define Y35A_Q46_SE_OUT_FIFO    0x110u
#define Y35A_Q46_SE_MX_READ_CNT 0x208u
#define Y35A_Q46_SE_IN_FIFO     0x218u
#define Y35A_Q46_SE_CLK_CTL     0x400u
#define Y35A_Q46_SE_I2C_STATUS  0x404u

#define Y35A_Q46_ST_MASK        0x3u
#define Y35A_Q46_ST_RUN         0x1u
#define Y35A_Q46_ST_PAUSE       0x3u
#define Y35A_Q46_ST_VALID       0x4u
#define Y35A_Q46_ST_MASTER_GEN  0x10u
#define Y35A_Q46_OP_IN_NOT_EMPTY (1u << 5)
#define Y35A_Q46_OP_IN_SVC      (1u << 9)
#define Y35A_Q46_OP_CLEAR       0xff0u
#define Y35A_Q46_I2C_BUS_ACTIVE (1u << 8)
#define Y35A_Q46_I2C_NACK       (1u << 3)
#define Y35A_Q46_I2C_ERRORS     0x38000fcu
#define Y35A_Q46_I2C_CLEAR      0xfffffcu
#define Y35A_Q46_CONFIG_I2C     ((2u << 8) | 0xfu)
#define Y35A_Q46_IO_PACK        ((1u << 15) | (1u << 14))
#define Y35A_Q46_TAG_START      (1u << 8)
#define Y35A_Q46_TAG_DATA       (2u << 8)
#define Y35A_Q46_TAG_REC        (4u << 8)

#define Y35A_Q46_STATE_POLLS   20000u
#define Y35A_Q46_IN_POLLS      100000u
#define Y35A_Q46_IDLE_POLLS    40000u

typedef struct y35a_q46_ops {
    void *ctx;
    /* Physical address, 32 bit. Return 0 only when the access was made. */
    int (*read32)(void *ctx, uint32_t pa, uint32_t *value);
    int (*write32)(void *ctx, uint32_t pa, uint32_t value);
    void (*delay_us)(void *ctx, uint32_t us);
    void (*emit)(void *ctx, const char *line);
} y35a_q46_ops_t;

typedef struct y35a_q46_run {
    const y35a_q46_ops_t *ops;
    int probe;
    uint32_t base;         /* QUP base */
    uint8_t addr7;
    uint8_t len;           /* read length of the armed transfer */
    uint8_t wire_word;     /* OUT FIFO words accepted for the armed transfer */
    uint8_t wire_armed;
    uint8_t se_written;
    uint32_t writes;
    uint32_t refused;      /* accesses stopped by the allow lists */
    uint32_t last_i2c_status;
} y35a_q46_run_t;

/* Every register pointer that may be sent: the two current settings, CMD_A,
 * the five interrupt status registers, STATUS_C and STATUS_D. */
static inline int y35a_q46_pointer_allowed(int probe, uint8_t reg)
{
    if (probe != Y35A_Q46_PROBE_SMB358) return 0;
    return reg <= 0x01u || reg == 0x30u || (reg >= 0x35u && reg <= 0x39u) ||
           reg == 0x3du || reg == 0x3eu;
}

static inline int y35a_q46_se_offset(const y35a_q46_run_t *r, uint32_t pa, uint32_t *off)
{
    if (pa < r->base || pa - r->base >= 0x600u) return 0;
    *off = pa - r->base;
    return 1;
}

static inline int y35a_q46_read_allowed(const y35a_q46_run_t *r, uint32_t pa)
{
    uint32_t off = 0u;

    if (pa == Y35A_Q46_GCC_AHB_VOTE || pa == Y35A_Q46_GCC_AHB_CBCR ||
        pa == Y35A_Q46_QUP4_RCG_CFG || pa == Y35A_Q46_QUP4_CBCR ||
        pa == Y35A_Q46_TLMM_CFG(14) || pa == Y35A_Q46_TLMM_CFG(15)) return 1;
    if (!y35a_q46_se_offset(r, pa, &off)) return 0;
    return off == Y35A_Q46_SE_STATE || off == Y35A_Q46_SE_OPERATIONAL ||
           off == Y35A_Q46_SE_ERR_FLAGS || off == Y35A_Q46_SE_HW_VERSION ||
           off == Y35A_Q46_SE_IN_FIFO || off == Y35A_Q46_SE_I2C_STATUS;
}

/*
 * The only legal OUT FIFO stream is two words:
 *   START(w) DATA(pointer) | START(r) REC(len)
 * so a chip never receives a data byte after the pointer.
 */
static inline int y35a_q46_fifo_allowed(const y35a_q46_run_t *r, uint32_t word)
{
    const uint32_t lo = word & 0xffffu;
    const uint32_t hi = word >> 16;
    const uint32_t aw = Y35A_Q46_TAG_START | ((uint32_t)r->addr7 << 1);

    if (!r->wire_armed) return 0;
    if (r->wire_word == 0u) {
        return lo == aw && (hi & 0xff00u) == Y35A_Q46_TAG_DATA &&
               y35a_q46_pointer_allowed(r->probe, (uint8_t)hi);
    }
    if (r->wire_word == 1u) {
        return lo == (aw | 1u) && hi == (Y35A_Q46_TAG_REC | (uint32_t)r->len);
    }
    return 0;
}

static inline int y35a_q46_write_allowed(const y35a_q46_run_t *r, uint32_t pa, uint32_t value)
{
    uint32_t off = 0u;

    if (!y35a_q46_se_offset(r, pa, &off)) return 0;
    switch (off) {
    case Y35A_Q46_SE_CONFIG:
    case Y35A_Q46_SE_IO_MODE:
    case Y35A_Q46_SE_SW_RESET:
    case Y35A_Q46_SE_OPERATIONAL:
    case Y35A_Q46_SE_ERR_FLAGS:
    case Y35A_Q46_SE_ERR_EN:
    case Y35A_Q46_SE_MX_READ_CNT:
    case Y35A_Q46_SE_CLK_CTL:
    case Y35A_Q46_SE_I2C_STATUS:
        return 1;
    case Y35A_Q46_SE_STATE:
        return value == Y35A_Q46_ST_RUN || value == Y35A_Q46_ST_PAUSE;
    case Y35A_Q46_SE_OUT_FIFO:
        return y35a_q46_fifo_allowed(r, value);
    default:
        return 0;
    }
}

static inline int y35a_q46_rd(y35a_q46_run_t *r, uint32_t pa, uint32_t *value)
{
    *value = 0xffffffffu;
    if (!y35a_q46_read_allowed(r, pa)) {
        ++r->refused;
        return Y35A_Q46_ERR_READ;
    }
    if (r->ops->read32(r->ops->ctx, pa, value) != 0) return Y35A_Q46_ERR_READ;
    return *value == 0xffffffffu ? Y35A_Q46_ERR_READ : Y35A_Q46_OK;
}

/* The single store path. A refused store is an error, never a silent skip. */
static inline int y35a_q46_wr(y35a_q46_run_t *r, uint32_t pa, uint32_t value)
{
    uint32_t off = 0u;

    if (!y35a_q46_write_allowed(r, pa, value)) {
        ++r->refused;
        return Y35A_Q46_ERR_WRITE;
    }
    if (y35a_q46_se_offset(r, pa, &off)) {
        r->se_written = 1u;
        if (off == Y35A_Q46_SE_OUT_FIFO) ++r->wire_word;
    }
    ++r->writes;
    return r->ops->write32(r->ops->ctx, pa, value) == 0 ? Y35A_Q46_OK : Y35A_Q46_ERR_WRITE;
}

static inline int y35a_q46_se_rd(y35a_q46_run_t *r, uint32_t off, uint32_t *value)
{
    return y35a_q46_rd(r, r->base + off, value);
}

static inline int y35a_q46_se_wr(y35a_q46_run_t *r, uint32_t off, uint32_t value)
{
    return y35a_q46_wr(r, r->base + off, value);
}

/* AHB vote, AHB branch and apps branch all running. Needed before SE access. */
static inline int y35a_q46_clocks(y35a_q46_run_t *r, uint32_t apps_pa,
                                  uint32_t *vote, uint32_t *ahb, uint32_t *apps)
{
    int rc = y35a_q46_rd(r, Y35A_Q46_GCC_AHB_VOTE, vote);

    if (rc != Y35A_Q46_OK) return rc;
    if ((*vote & Y35A_Q46_VOTE_BLSP1_AHB) == 0u) return Y35A_Q46_ERR_BUS_CLOCK;
    rc = y35a_q46_rd(r, Y35A_Q46_GCC_AHB_CBCR, ahb);
    if (rc != Y35A_Q46_OK) return rc;
    if ((*ahb & Y35A_Q46_CBCR_CLK_OFF) != 0u) return Y35A_Q46_ERR_BUS_CLOCK;
    rc = y35a_q46_rd(r, apps_pa, apps);
    if (rc != Y35A_Q46_OK) return rc;
    if ((*apps & Y35A_Q46_CBCR_CLK_OFF) != 0u || (*apps & Y35A_Q46_CBCR_ENABLE) == 0u) {
        return Y35A_Q46_ERR_APPS_CLOCK;
    }
    return Y35A_Q46_OK;
}

static inline int y35a_q46_poll_state(y35a_q46_run_t *r, uint32_t mask, uint32_t want)
{
    uint32_t s = 0u;
    uint32_t i;

    for (i = 0u; i < Y35A_Q46_STATE_POLLS; ++i) {
        int rc = y35a_q46_se_rd(r, Y35A_Q46_SE_STATE, &s);
        if (rc != Y35A_Q46_OK) return rc;
        if ((s & mask) == want) return Y35A_Q46_OK;
        r->ops->delay_us(r->ops->ctx, 1u);
    }
    return Y35A_Q46_ERR_STATE;
}

static inline int y35a_q46_set_state(y35a_q46_run_t *r, uint32_t state)
{
    int rc = y35a_q46_poll_state(r, Y35A_Q46_ST_VALID, Y35A_Q46_ST_VALID);

    if (rc != Y35A_Q46_OK) return rc;
    rc = y35a_q46_se_wr(r, Y35A_Q46_SE_STATE, state);
    if (rc != Y35A_Q46_OK) return rc;
    /* Exact state field: PAUSE must not satisfy a wait for RUN. */
    return y35a_q46_poll_state(r, Y35A_Q46_ST_VALID | Y35A_Q46_ST_MASK,
                               Y35A_Q46_ST_VALID | state);
}

static inline int y35a_q46_check_status(y35a_q46_run_t *r)
{
    uint32_t full = 0u;
    uint32_t flags = 0u;
    uint32_t bad;
    int rc = y35a_q46_se_rd(r, Y35A_Q46_SE_I2C_STATUS, &full);

    if (rc != Y35A_Q46_OK) return rc;
    bad = full & Y35A_Q46_I2C_ERRORS;
    if (bad == 0u) return Y35A_Q46_OK;
    r->last_i2c_status = full;
    rc = y35a_q46_se_wr(r, Y35A_Q46_SE_I2C_STATUS, bad);
    if (rc != Y35A_Q46_OK) return rc;
    rc = y35a_q46_se_rd(r, Y35A_Q46_SE_ERR_FLAGS, &flags);
    if (rc != Y35A_Q46_OK) return rc;
    rc = y35a_q46_se_wr(r, Y35A_Q46_SE_ERR_FLAGS, flags & 0x7fu);
    if (rc != Y35A_Q46_OK) return rc;
    return (bad & Y35A_Q46_I2C_NACK) ? Y35A_Q46_ERR_NACK : Y35A_Q46_ERR_I2C_STATUS;
}

static inline int y35a_q46_engine_init(y35a_q46_run_t *r)
{
    static const uint32_t seq[][2] = {
        {Y35A_Q46_SE_CONFIG, 0u},
        {Y35A_Q46_SE_OPERATIONAL, Y35A_Q46_OP_CLEAR},
        {Y35A_Q46_SE_ERR_FLAGS, 0x7fu},
        {Y35A_Q46_SE_ERR_EN, 0x7cu},
        {Y35A_Q46_SE_CONFIG, Y35A_Q46_CONFIG_I2C},
        {Y35A_Q46_SE_CLK_CTL, 0u},
        {Y35A_Q46_SE_I2C_STATUS, Y35A_Q46_I2C_CLEAR},
    };
    uint32_t i;
    int rc = y35a_q46_se_wr(r, Y35A_Q46_SE_SW_RESET, 1u);

    if (rc != Y35A_Q46_OK) return rc;
    rc = y35a_q46_poll_state(r, Y35A_Q46_ST_VALID, Y35A_Q46_ST_VALID);
    if (rc != Y35A_Q46_OK) return rc;
    for (i = 0u; i < sizeof(seq) / sizeof(seq[0]); ++i) {
        rc = y35a_q46_se_wr(r, seq[i][0], seq[i][1]);
        if (rc != Y35A_Q46_OK) return rc;
    }
    return y35a_q46_poll_state(r, Y35A_Q46_ST_VALID | Y35A_Q46_ST_MASTER_GEN,
                               Y35A_Q46_ST_VALID | Y35A_Q46_ST_MASTER_GEN);
}

static inline int y35a_q46_drain(y35a_q46_run_t *r, uint8_t *buf, uint32_t len)
{
    uint32_t got = 0u;
    uint32_t polls = 0u;

    while (got < len) {
        uint32_t op = 0u;
        uint32_t word = 0u;
        int rc = y35a_q46_check_status(r);

        if (rc != Y35A_Q46_OK) return rc;
        for (;;) {
            rc = y35a_q46_se_rd(r, Y35A_Q46_SE_OPERATIONAL, &op);
            if (rc != Y35A_Q46_OK) return rc;
            if ((op & Y35A_Q46_OP_IN_NOT_EMPTY) != 0u) break;
            rc = y35a_q46_check_status(r);
            if (rc != Y35A_Q46_OK) return rc;
            if (++polls > Y35A_Q46_IN_POLLS) return Y35A_Q46_ERR_IN_TIMEOUT;
            r->ops->delay_us(r->ops->ctx, 1u);
        }
        /* An all-ones IN word is legal data (two 0xFF bytes with tags). */
        if (!y35a_q46_read_allowed(r, r->base + Y35A_Q46_SE_IN_FIFO) ||
            r->ops->read32(r->ops->ctx, r->base + Y35A_Q46_SE_IN_FIFO, &word) != 0) {
            return Y35A_Q46_ERR_READ;
        }
        buf[got++] = (uint8_t)word;
        if (got < len) buf[got++] = (uint8_t)(word >> 16);
        rc = y35a_q46_se_wr(r, Y35A_Q46_SE_OPERATIONAL, Y35A_Q46_OP_IN_SVC);
        if (rc != Y35A_Q46_OK) return rc;
    }
    return Y35A_Q46_OK;
}

static inline int y35a_q46_wait_idle(y35a_q46_run_t *r)
{
    uint32_t i;

    for (i = 0u; i < Y35A_Q46_IDLE_POLLS; ++i) {
        uint32_t s = 0u;
        int rc = y35a_q46_check_status(r);

        if (rc != Y35A_Q46_OK) return rc;
        rc = y35a_q46_se_rd(r, Y35A_Q46_SE_I2C_STATUS, &s);
        if (rc != Y35A_Q46_OK) return rc;
        if ((s & Y35A_Q46_I2C_BUS_ACTIVE) == 0u) return Y35A_Q46_OK;
        r->ops->delay_us(r->ops->ctx, 1u);
    }
    return Y35A_Q46_ERR_BUS_TIMEOUT;
}

/*
 * Pointer write, repeated start, read of len (1 or 2) bytes. out is written
 * only when every step succeeded.
 */
static inline int y35a_q46_read_reg(y35a_q46_run_t *r, uint8_t reg, uint32_t len,
                                    uint32_t clk_ctl, uint8_t *out)
{
    const uint32_t aw = Y35A_Q46_TAG_START | ((uint32_t)r->addr7 << 1);
    uint8_t buf[2] = {0u, 0u};
    uint32_t i;
    int rc;

    if (len == 0u || len > 2u || !y35a_q46_pointer_allowed(r->probe, reg)) {
        ++r->refused;
        return Y35A_Q46_ERR_WRITE;
    }
    r->wire_armed = 0u;
    rc = y35a_q46_engine_init(r);
    if (rc != Y35A_Q46_OK) return rc;
    rc = y35a_q46_se_wr(r, Y35A_Q46_SE_IO_MODE, Y35A_Q46_IO_PACK);
    if (rc != Y35A_Q46_OK) return rc;
    rc = y35a_q46_se_wr(r, Y35A_Q46_SE_MX_READ_CNT, len);
    if (rc != Y35A_Q46_OK) return rc;
    rc = y35a_q46_set_state(r, Y35A_Q46_ST_RUN);
    if (rc != Y35A_Q46_OK) return rc;
    rc = y35a_q46_se_wr(r, Y35A_Q46_SE_CLK_CTL, clk_ctl);
    if (rc != Y35A_Q46_OK) return rc;
    rc = y35a_q46_set_state(r, Y35A_Q46_ST_PAUSE);
    if (rc != Y35A_Q46_OK) return rc;
    r->len = (uint8_t)len;
    r->wire_word = 0u;
    r->wire_armed = 1u;
    rc = y35a_q46_se_wr(r, Y35A_Q46_SE_OUT_FIFO,
                        aw | ((Y35A_Q46_TAG_DATA | (uint32_t)reg) << 16));
    if (rc == Y35A_Q46_OK) {
        rc = y35a_q46_se_wr(r, Y35A_Q46_SE_OUT_FIFO,
                            (aw | 1u) | ((Y35A_Q46_TAG_REC | len) << 16));
    }
    r->wire_armed = 0u;
    if (rc != Y35A_Q46_OK) return rc;
    rc = y35a_q46_set_state(r, Y35A_Q46_ST_RUN);
    if (rc != Y35A_Q46_OK) return rc;
    rc = y35a_q46_drain(r, buf, len);
    if (rc != Y35A_Q46_OK) return rc;
    rc = y35a_q46_wait_idle(r);
    if (rc != Y35A_Q46_OK) return rc;
    for (i = 0u; i < len; ++i) out[i] = buf[i];
    return Y35A_Q46_OK;
}

/* Legacy FS divider, as I2cCore::setClock, for a 100 kHz bus. */
static inline uint32_t y35a_q46_clk_ctl(uint32_t rcg_cfg)
{
    /* Anything but XO is treated as the 50 MHz maximum: never above 100 kHz. */
    const uint32_t src = (rcg_cfg == Y35A_Q46_RCG_CFG_XO || rcg_cfg == Y35A_Q46_RCG_CFG_XO_D1)
                             ? 19200000u : 50000000u;
    return (3u << 8) | (((src / 100000u) / 2u - 3u) & 0xffu);
}

static inline int y35a_q46_hw_version_ok(uint32_t v)
{
    /* QUP hardware 2.x; this phone reads 0x20040000 on QUP4, QUP5 and QUP6. */
    return v >= 0x20010000u && v < 0x30000000u;
}

#endif /* Y35A_SMB358_QUP4_RO_V144_H */
