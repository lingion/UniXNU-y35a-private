/*
 * y35a_sdhc2_ro_probe_v1.h
 *
 * Strictly READ-ONLY M0 probe for the Y35A (PD1502) TF/microSD slot on
 * SDHC2, per KIMITK-peripherals-m0-design.md section 1.2.
 *
 * This header defines no write path of any kind: only a read callback type
 * exists (y35a_sdhc2_mmio_read32_fn). There is intentionally no write callback
 * typedef, no volatile register store and no SDHCI command path (no SDHCI
 * command/argument/transfer registers are touched, so no CMD0/CMD8/ACMD41 or
 * any other card command can be issued from here). Every SDHCI register is
 * read exactly once; nothing is cleared, reset or power-cycled.
 *
 * Address annotation (same rule as the design document):
 *   - SDHC2 SDHCI register window 0x07864000 (hc), verified on PD1502 by the
 *     roadmap and the v119 materials. (There is also an MSM-specific SDHC
 *     core window at hc + 0x800; this probe does not read it.)
 *   - TLMM window 0x01000000, stride 0x1000, CTL at +0x0, IN_OUT at +0x4,
 *     GPIO_IN bit0, mux [4:2]: verified on PD1502 (I2cCore.h qup::tlmm).
 *     GPIO107 IO register 0x0106B004 is the verified stride example.
 *   - Card-detect pin GPIO38, active low: UNVERIFIED_ON_PD1502 (roadmap note,
 *     no register-level evidence). Its raw CTL/IN_OUT are reported but the
 *     card-present verdict never depends on them.
 *
 * Pure header, C11 / C++17 compatible, no STL, no dynamic allocation, no
 * mutable global state (all state lives in caller-owned structs).
 */
#ifndef Y35A_SDHC2_RO_PROBE_V1_H
#define Y35A_SDHC2_RO_PROBE_V1_H

#include <stdint.h>

#ifdef __cplusplus
extern "C" {
#endif

/* ---- Addresses ---------------------------------------------------------- */

/* SDHC2 SDHCI register window (sdhci@07864000). VERIFIED_ON_PD1502. */
#define Y35A_SDHC2_BASE ((uint32_t)0x07864000u)

/* TLMM: stride and register offsets, VERIFIED_ON_PD1502. */
#define Y35A_TLMM_WINDOW_BASE ((uint32_t)0x01000000u)
#define Y35A_TLMM_GPIO_STRIDE ((uint32_t)0x1000u)
#define Y35A_TLMM_REG_CTL_OFF ((uint32_t)0x0u)
#define Y35A_TLMM_REG_IN_OUT_OFF ((uint32_t)0x4u)

/* Card-detect pin GPIO38, active low. UNVERIFIED_ON_PD1502. */
#define Y35A_SDHC2_CD_GPIO_UNVERIFIED_ON_PD1502 ((uint32_t)38u)
/* Verified stride example: GPIO107 IO register is 0x0106B004. */
#define Y35A_TLMM_GPIO107_IO_EXPECTED ((uint32_t)0x0106B004u)

/* ---- SDHCI register offsets and fields (SD Host Controller spec 3.0) ---- */

/* SDHCI_PRESENT_STATE 0x24 */
#define Y35A_SDHCI_REG_PRESENT_STATE ((uint32_t)0x24u)
#define Y35A_SDHCI_PS_CMD_INHIBIT ((uint32_t)0x00000001u) /* bit0 */
#define Y35A_SDHCI_PS_DAT_INHIBIT ((uint32_t)0x00000002u) /* bit1 */
#define Y35A_SDHCI_PS_CARD_INSERTED ((uint32_t)0x00010000u) /* bit16 */
#define Y35A_SDHCI_PS_CARD_STABLE ((uint32_t)0x00020000u)   /* bit17 */

/* SDHCI_POWER_CONTROL 0x29 (8-bit register in the 32-bit word at 0x28) */
#define Y35A_SDHCI_REG_HOST_CTRL_POWER ((uint32_t)0x28u)
#define Y35A_SDHCI_HOST_CTRL_BITS ((uint32_t)0x000000FFu)
#define Y35A_SDHCI_POWER_BITS ((uint32_t)0x0000FF00u)
#define Y35A_SDHCI_POWER_BUS_ON ((uint32_t)0x00000100u) /* power ctrl bit0 */
#define Y35A_SDHCI_POWER_VOLTAGE_3V3 ((uint32_t)0x00000E00u) /* power ctrl [3:1] */

/* SDHCI_CLOCK_CONTROL 0x2C (16-bit register in the 32-bit word at 0x2C) */
#define Y35A_SDHCI_REG_CLOCK_CTRL ((uint32_t)0x2Cu)
#define Y35A_SDHCI_CLOCK_INTERNAL_EN ((uint32_t)0x00000001u)
#define Y35A_SDHCI_CLOCK_INTERNAL_STABLE ((uint32_t)0x00000002u)
#define Y35A_SDHCI_CLOCK_SD_EN ((uint32_t)0x00000004u)
#define Y35A_SDHCI_CLOCK_FREQ_MASK ((uint32_t)0x0000FF00u)

/* SDHCI_CAPABILITIES 0x40 / CAPABILITIES_1 0x44 */
#define Y35A_SDHCI_REG_CAPABILITIES ((uint32_t)0x40u)
#define Y35A_SDHCI_REG_CAPABILITIES_1 ((uint32_t)0x44u)
#define Y35A_SDHCI_CAP_BASE_CLOCK_MASK ((uint32_t)0x0000FF00u)
#define Y35A_SDHCI_CAP_BASE_CLOCK_SHIFT 8u
#define Y35A_SDHCI_CAP_TIMEOUT_CLOCK_MASK ((uint32_t)0x000000C0u)
#define Y35A_SDHCI_CAP_TIMEOUT_CLOCK_SHIFT 6u
#define Y35A_SDHCI_CAP_BUS_WIDTH_4BIT ((uint32_t)0x00040000u)

/* SDHCI_HOST_VERSION 0xFE (16-bit register in the 32-bit word at 0xFC) */
#define Y35A_SDHCI_REG_HOST_VERSION ((uint32_t)0xFCu)
#define Y35A_SDHCI_VERSION_MASK ((uint32_t)0x000000FFu)
#define Y35A_SDHCI_VENDOR_MASK ((uint32_t)0x0000FF00u)

/* MSM8916 SDHC: vendor-defined registers just past the standard block are
 * UNVERIFIED_ON_PD1502 for this slot and are deliberately not read. */

/* ---- Callback ----------------------------------------------------------- */

/*
 * Strictly read-only 32-bit MMIO read callback. Implementations MUST NOT
 * write, ack, clear or otherwise side-effect the bus. Return 0 on success,
 * any nonzero value on failure (the failing read is then never used).
 * There is deliberately no corresponding write callback in this file.
 */
typedef int (*y35a_sdhc2_mmio_read32_fn)(void *ctx, uint32_t addr, uint32_t *out_value);

/* ---- Status bits (bitmask) ---------------------------------------------- */

#define Y35A_SDHC2_ST_READ_FAILED ((uint32_t)0x00000001u) /* at least one read returned error */
#define Y35A_SDHC2_ST_CTRL_PRESENT ((uint32_t)0x00000002u) /* 0xFE and 0x40 reads succeeded and are not all-0/all-1 */
#define Y35A_SDHC2_ST_CARD_INSERTED ((uint32_t)0x00000004u) /* PRESENT_STATE bit16 */
#define Y35A_SDHC2_ST_CARD_STABLE ((uint32_t)0x00000008u)   /* PRESENT_STATE bit17 */
#define Y35A_SDHC2_ST_POWER_ON ((uint32_t)0x00000010u)      /* POWER_CTRL bit0 */
#define Y35A_SDHC2_ST_CLOCK_ENABLED ((uint32_t)0x00000020u) /* CLK_CTRL bit0 and bit2 */
#define Y35A_SDHC2_ST_CD_GPIO_READ ((uint32_t)0x00000040u)  /* GPIO38 CTL+IN_OUT read ok */
#define Y35A_SDHC2_ST_CD_GPIO_ABSENT ((uint32_t)0x00000080u) /* CD pin reads not-inserted (active low) */
#define Y35A_SDHC2_ST_CD_GPIO_MUX_LOOKS_GPIO ((uint32_t)0x00000100u) /* GPIO38 mux field == 0 (heuristic) */
#define Y35A_SDHC2_ST_SUSPECT_DEAD_BUS ((uint32_t)0x00000200u) /* inserted but no power and no clock */

/* ---- Raw snapshot ------------------------------------------------------- */

typedef struct {
    uint32_t base;            /* SDHC2 window actually used */
    uint32_t version_word;    /* 0xFC: [7:0] version, [15:8] vendor */
    uint32_t capabilities;    /* 0x40 */
    uint32_t capabilities_1;  /* 0x44 */
    uint32_t present_state;   /* 0x24, raw */
    uint32_t host_ctrl_power; /* 0x28, raw; power ctrl is the low byte (0x29) */
    uint32_t clock_ctrl;      /* 0x2C, raw 32-bit; low 16 bits are CLK_CTRL */
    uint32_t cd_pin;          /* GPIO38, UNVERIFIED_ON_PD1502 */
    uint32_t cd_ctl;          /* TLMM CTL raw */
    uint32_t cd_in_out;       /* TLMM IN_OUT raw */
    int reads_ok;             /* number of successful SDHCI register reads (max 6) */
    int reads_failed;         /* number of failed SDHCI register reads */
    uint32_t flags;           /* Y35A_SDHC2_ST_* */
    int controller_present;   /* 0 or 1 */
    int card_inserted;        /* 0 or 1: PRESENT_STATE bit16, authoritative */
    int cd_gpio_present;      /* 1 = present, 0 = absent, -1 = read failed (UNVERIFIED semantics) */
} y35a_sdhc2_ro_snapshot_t;

/* ---- Pure decoders (no MMIO) -------------------------------------------- */

static inline uint32_t y35a_tlmm_gpio_addr(uint32_t gpio, uint32_t reg_off)
{
    return Y35A_TLMM_WINDOW_BASE + gpio * Y35A_TLMM_GPIO_STRIDE + reg_off;
}

static inline uint32_t y35a_sdhc2_version(const uint32_t version_word)
{
    return version_word & Y35A_SDHCI_VERSION_MASK;
}

static inline uint32_t y35a_sdhc2_vendor(const uint32_t version_word)
{
    return (version_word & Y35A_SDHCI_VENDOR_MASK) >> 8;
}

static inline uint32_t y35a_sdhc2_power_ctrl(const uint32_t host_ctrl_power)
{
    return (host_ctrl_power & Y35A_SDHCI_POWER_BITS) >> 8;
}

static inline int y35a_sdhc2_card_inserted(const uint32_t present_state)
{
    return (present_state & Y35A_SDHCI_PS_CARD_INSERTED) != 0;
}

static inline int y35a_sdhc2_power_on(const uint32_t host_ctrl_power)
{
    return (y35a_sdhc2_power_ctrl(host_ctrl_power) & (Y35A_SDHCI_POWER_BUS_ON >> 8)) != 0;
}

static inline int y35a_sdhc2_clock_enabled(const uint32_t clock_ctrl)
{
    const uint32_t low = clock_ctrl & 0xFFu;
    return (low & (Y35A_SDHCI_CLOCK_INTERNAL_EN | Y35A_SDHCI_CLOCK_SD_EN)) ==
           (Y35A_SDHCI_CLOCK_INTERNAL_EN | Y35A_SDHCI_CLOCK_SD_EN);
}

static inline uint32_t y35a_sdhc2_base_clock_khz(const uint32_t capabilities)
{
    return (capabilities & Y35A_SDHCI_CAP_BASE_CLOCK_MASK) >> Y35A_SDHCI_CAP_BASE_CLOCK_SHIFT;
}

/*
 * Controller-present heuristic: both the host version register (0xFE) and
 * CAPABILITIES (0x40) must have been read successfully and neither may be
 * all-zero or all-ones. An unclocked or unpowered controller may still answer
 * reads; an empty address range reads back 0 or 0xFFFFFFFF.
 */
static inline int y35a_sdhc2_controller_present(const y35a_sdhc2_ro_snapshot_t *s)
{
    const uint32_t v = s->version_word & 0xFFFFu;
    const uint32_t c = s->capabilities;
    const int version_ok = (s->flags & Y35A_SDHC2_ST_READ_FAILED) == 0 && v != 0u && v != 0xFFFFu;
    const int cap_ok = c != 0u && c != 0xFFFFFFFFu;
    return version_ok && cap_ok;
}

/* Card-detect pin decode. Active-low, UNVERIFIED_ON_PD1502. */
static inline int y35a_sdhc2_cd_gpio_present(const uint32_t cd_in_out)
{
    return ((cd_in_out & 1u) == 0u) ? 1 : 0;
}

static inline uint32_t y35a_sdhc2_cd_gpio_mux(const uint32_t cd_ctl)
{
    return (cd_ctl >> 2) & 0x7u;
}

/* ---- The only probe entry point ----------------------------------------- */

/*
 * Reads VERSION, CAPABILITIES, CAPABILITIES_1, PRESENT_STATE, HOST_CTRL/
 * POWER_CTRL, CLK_CTRL from SDHC2 and CTL/IN_OUT of the card-detect pin, all
 * through read32 only. Never writes. Returns 0 when out was populated (even
 * if individual reads failed; inspect flags/reads_failed), -1 on bad args.
 */
static inline int y35a_sdhc2_ro_probe(y35a_sdhc2_mmio_read32_fn read32, void *ctx,
                                      y35a_sdhc2_ro_snapshot_t *out)
{
    uint32_t addr;
    uint32_t value;

    if (read32 == 0 || out == 0) {
        return -1;
    }

    out->base = Y35A_SDHC2_BASE;
    out->version_word = 0;
    out->capabilities = 0;
    out->capabilities_1 = 0;
    out->present_state = 0;
    out->host_ctrl_power = 0;
    out->clock_ctrl = 0;
    out->cd_pin = Y35A_SDHC2_CD_GPIO_UNVERIFIED_ON_PD1502;
    out->cd_ctl = 0;
    out->cd_in_out = 0;
    out->reads_ok = 0;
    out->reads_failed = 0;
    out->flags = 0;
    out->controller_present = 0;
    out->card_inserted = 0;
    out->cd_gpio_present = -1;

#define Y35A_SDHC2_RO_READ(reg_off, field)                                              \
    do {                                                                                \
        addr = out->base + (reg_off);                                                   \
        value = 0u;                                                                     \
        if (read32(ctx, addr, &value) == 0) {                                           \
            out->field = value;                                                         \
            out->reads_ok += 1;                                                         \
        } else {                                                                        \
            out->field = 0u;                                                            \
            out->reads_failed += 1;                                                     \
            out->flags |= Y35A_SDHC2_ST_READ_FAILED;                                    \
        }                                                                               \
    } while (0)

    Y35A_SDHC2_RO_READ(Y35A_SDHCI_REG_HOST_VERSION, version_word);
    Y35A_SDHC2_RO_READ(Y35A_SDHCI_REG_CAPABILITIES, capabilities);
    Y35A_SDHC2_RO_READ(Y35A_SDHCI_REG_CAPABILITIES_1, capabilities_1);
    Y35A_SDHC2_RO_READ(Y35A_SDHCI_REG_PRESENT_STATE, present_state);
    Y35A_SDHC2_RO_READ(Y35A_SDHCI_REG_HOST_CTRL_POWER, host_ctrl_power);
    Y35A_SDHC2_RO_READ(Y35A_SDHCI_REG_CLOCK_CTRL, clock_ctrl);
#undef Y35A_SDHC2_RO_READ

    /* Controller / bus verdicts use only the reads that succeeded; an absent
     * controller (all-0 or all-1 reads) never yields a card-present verdict. */
    out->controller_present = y35a_sdhc2_controller_present(out);
    if (out->controller_present) {
        out->flags |= Y35A_SDHC2_ST_CTRL_PRESENT;
    }
    if (out->controller_present && (out->flags & Y35A_SDHC2_ST_READ_FAILED) == 0) {
        out->card_inserted = y35a_sdhc2_card_inserted(out->present_state);
        if (out->card_inserted) {
            out->flags |= Y35A_SDHC2_ST_CARD_INSERTED;
        }
        if (out->present_state & Y35A_SDHCI_PS_CARD_STABLE) {
            out->flags |= Y35A_SDHC2_ST_CARD_STABLE;
        }
        if (y35a_sdhc2_power_on(out->host_ctrl_power)) {
            out->flags |= Y35A_SDHC2_ST_POWER_ON;
        }
        if (y35a_sdhc2_clock_enabled(out->clock_ctrl)) {
            out->flags |= Y35A_SDHC2_ST_CLOCK_ENABLED;
        }
        if (out->card_inserted &&
            !(out->flags & (Y35A_SDHC2_ST_POWER_ON | Y35A_SDHC2_ST_CLOCK_ENABLED))) {
            out->flags |= Y35A_SDHC2_ST_SUSPECT_DEAD_BUS;
        }
    }

    /* Card-detect pin: diagnostic only, never overrides PRESENT_STATE. */
    if (read32(ctx, y35a_tlmm_gpio_addr(out->cd_pin, Y35A_TLMM_REG_CTL_OFF), &out->cd_ctl) == 0 &&
        read32(ctx, y35a_tlmm_gpio_addr(out->cd_pin, Y35A_TLMM_REG_IN_OUT_OFF), &out->cd_in_out) == 0) {
        out->cd_gpio_present = y35a_sdhc2_cd_gpio_present(out->cd_in_out);
        out->flags |= Y35A_SDHC2_ST_CD_GPIO_READ;
        if (out->cd_gpio_present == 0) {
            out->flags |= Y35A_SDHC2_ST_CD_GPIO_ABSENT;
        }
        if (y35a_sdhc2_cd_gpio_mux(out->cd_ctl) == 0u) {
            out->flags |= Y35A_SDHC2_ST_CD_GPIO_MUX_LOOKS_GPIO;
        }
    }
    return 0;
}

#ifdef __cplusplus
} /* extern "C" */
#endif

#endif /* Y35A_SDHC2_RO_PROBE_V1_H */
