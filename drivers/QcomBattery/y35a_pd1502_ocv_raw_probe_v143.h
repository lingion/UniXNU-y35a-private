/*
 * y35a_pd1502_ocv_raw_probe_v143.h
 *
 * Default-off, zero-write, read-only probe draft for the VM_BMS OCV_DATA0
 * field (offset 0x6A..0x6B on SID0 at 0x4000) on PD1502. It is a draft only:
 * no runtime path wires it in, and nothing here is claimed as verified on
 * PD1502 hardware.
 *
 * Basis (KIMITK-DM, 2027-01-01): the reference driver qpnp-vm-bms.c reads
 * 0x6A as two bytes into a u16 (little-endian on the reference ARM target)
 * and converts raw VADC codes with uv = 3 * floor(raw * 97656 / 1000). The
 * unit is NOT mV. On PD1502 neither endianness nor scaling has been read from
 * hardware, so every class below is a value-window hypothesis, not proof.
 *
 * Design constraints:
 *   - Gate: Y35A_PD1502_OCV_RAW_PROBE_ENABLE defaults to 0. With the gate at
 *     0 the probe refuses before any callback is invoked.
 *   - Zero write: the only callback type is a single-byte reader. There is no
 *     write callback, no register-write function and no MMIO accessor here.
 *   - Single-byte reads only: 0x406A and 0x406B are each read as one byte,
 *     never as a combined two-byte transfer. Excluded offsets 0x08..0x0f and
 *     0xB0..0xB2 are never addressed by this file.
 *   - Three consecutive attempts: each attempt reads 0x406A then 0x406B; the
 *     probe accepts the pair only when all three attempts succeeded and both
 *     bytes match across all three attempts. Otherwise ok stays 0.
 *   - Raw bytes are retained on every path; no conversion is applied to the
 *     register bytes. The helper that turns a u16 into microvolts is a pure
 *     arithmetic reference for the x3 / x1 hypotheses and is labelled
 *     UNVERIFIED_ON_PD1502.
 *
 * Pure header, C11 / C++17 compatible, no STL, no dynamic allocation, no
 * globals with internal state (all state lives in caller-owned structs).
 */
#ifndef Y35A_PD1502_OCV_RAW_PROBE_V143_H
#define Y35A_PD1502_OCV_RAW_PROBE_V143_H

#include <stddef.h>
#include <stdint.h>

#ifdef __cplusplus
extern "C" {
#endif

#ifndef Y35A_PD1502_OCV_RAW_PROBE_ENABLE
#define Y35A_PD1502_OCV_RAW_PROBE_ENABLE 0
#endif

#if (Y35A_PD1502_OCV_RAW_PROBE_ENABLE != 0) && (Y35A_PD1502_OCV_RAW_PROBE_ENABLE != 1)
#error "Y35A_PD1502_OCV_RAW_PROBE_ENABLE must be 0 or 1"
#endif

/* DTB10 declarations for VM_BMS: SID0, base 0x4000. Metadata only; this file
 * grants no page scan and no read permission by itself. */
#define Y35A_OCV_RAW_SID ((uint8_t)0)
#define Y35A_OCV_RAW_BASE ((uint16_t)0x4000)
#define Y35A_OCV_RAW_OFF_LSB ((uint16_t)0x6A) /* OCV_DATA0_REG low byte */
#define Y35A_OCV_RAW_OFF_MSB ((uint16_t)0x6B) /* OCV_DATA0_REG high byte */
#define Y35A_OCV_RAW_ADDR_LSB ((uint16_t)0x406A)
#define Y35A_OCV_RAW_ADDR_MSB ((uint16_t)0x406B)
#define Y35A_OCV_RAW_REPEAT 3
#define Y35A_OCV_RAW_READS_PER_ATTEMPT 2
#define Y35A_OCV_RAW_READS_TOTAL 6

/* Value windows from KIMITK-DM (reference-driver constants, PD1502 UNVERIFIED):
 *   x3 VADC path (raw VADC code times VBATT_MUL_FACTOR=3): 10241..14848
 *   x1 path (missing the times-3 factor):                 30721..44544
 *   mV stored directly:                                   3000..4350
 * The three windows are pairwise disjoint for a single u16. */
#define Y35A_OCV_RAW_VADC_X3_MIN ((uint16_t)10241) /* 0x2801 */
#define Y35A_OCV_RAW_VADC_X3_MAX ((uint16_t)14848) /* 0x3A00 */
#define Y35A_OCV_RAW_NO_X3_MIN ((uint16_t)30721)   /* 0x7801 */
#define Y35A_OCV_RAW_NO_X3_MAX ((uint16_t)44544)   /* 0xAE00 */
#define Y35A_OCV_RAW_MV_MIN ((uint16_t)3000)
#define Y35A_OCV_RAW_MV_MAX ((uint16_t)4350)
/* Byte pairs whose LE and BE readings both fall in the x3 VADC window. */
#define Y35A_OCV_RAW_AMBIGUOUS_X3_PAIR_COUNT 324
/* Byte pairs where LE and BE both land in some hypothesis window (the seven
 * named single-hypothesis classes plus AMBIGUOUS). This is the exact size of
 * the AMBIGUOUS class; it includes the 324 x3-window pairs above. */
#define Y35A_OCV_RAW_AMBIGUOUS_PAIR_COUNT 5929
/* Byte pairs where LE and BE land in the same hypothesis window. */
#define Y35A_OCV_RAW_AMBIGUOUS_SAME_WINDOW_PAIR_COUNT 3265
/* Byte pairs where LE and BE land in different hypothesis windows. */
#define Y35A_OCV_RAW_AMBIGUOUS_CROSS_WINDOW_PAIR_COUNT 2664

/* Reference conversion constants (qpnp-vm-bms.c, SM-G360T1). */
#define Y35A_OCV_RAW_V_PER_BIT_MUL 97656u
#define Y35A_OCV_RAW_V_PER_BIT_DIV 1000u
#define Y35A_OCV_RAW_VBATT_MUL_FACTOR 3u

/* Window a u16 lands in; NONE means no hypothesis window matched. */
enum {
    Y35A_OCV_RAW_WIN_NONE = 0,
    Y35A_OCV_RAW_WIN_VADC_X3 = 1,
    Y35A_OCV_RAW_WIN_NO_X3 = 2,
    Y35A_OCV_RAW_WIN_MV_DIRECT = 3
};

/* Joint classification of a byte pair. A pair is AMBIGUOUS whenever two or
 * more hypotheses survive, whether they are the two endiannesses of one
 * window or two different windows; value alone cannot resolve it. */
enum {
    Y35A_OCV_RAW_CLASS_UNVERIFIED = 0, /* no hypothesis window matched */
    Y35A_OCV_RAW_CLASS_LE_VADC_X3 = 1, /* only LE in x3 window */
    Y35A_OCV_RAW_CLASS_BE_VADC_X3 = 2, /* only BE in x3 window */
    Y35A_OCV_RAW_CLASS_LE_NO_X3 = 3,   /* only LE in x1 window */
    Y35A_OCV_RAW_CLASS_LE_MV = 4,      /* only LE in mV window */
    Y35A_OCV_RAW_CLASS_BE_NO_X3 = 5,   /* only BE in x1 window */
    Y35A_OCV_RAW_CLASS_BE_MV = 6,      /* only BE in mV window */
    Y35A_OCV_RAW_CLASS_AMBIGUOUS = 7   /* more than one plausible hypothesis */
};

/* Local error codes. A nonzero callback return is stored as is.
 * Relocated in v144 from -3001..-3005 (which collided with
 * Y35aTsensThermalRo/y35a_tsens_thermal_bridge.h) to the free range
 * -4930..-4939; see KIMITK-EI-ocv-reloc-report.md. */
#define Y35A_OCV_RAW_ERR_NULL ((int)-4930)
#define Y35A_OCV_RAW_ERR_SID ((int)-4931)
#define Y35A_OCV_RAW_ERR_BASE ((int)-4932)
#define Y35A_OCV_RAW_ERR_GATED ((int)-4933)
#define Y35A_OCV_RAW_ERR_INCONSISTENT ((int)-4934)

/* Single-byte read callback. Signature-compatible with y35a_spmi_read_fn.
 * The probe never asks for more than one byte and never passes a NULL
 * out_byte. */
typedef int (*y35a_ocv_raw_read_fn)(void *ctx, uint8_t sid, uint16_t addr, uint8_t *out_byte);

/* Probe result. Every byte field is a raw register byte. ok is 1 only when
 * the gate is on and three consecutive attempts produced identical bytes. */
typedef struct {
    uint8_t gate;          /* value of Y35A_PD1502_OCV_RAW_PROBE_ENABLE */
    uint8_t sid;           /* always Y35A_OCV_RAW_SID (0) */
    uint16_t base;         /* always Y35A_OCV_RAW_BASE (0x4000) */
    uint16_t off_lsb;      /* always 0x6A */
    uint16_t off_msb;      /* always 0x6B */
    uint8_t sample_b0[3];  /* raw byte at 0x406A per attempt; 0 if not read */
    uint8_t sample_b1[3];  /* raw byte at 0x406B per attempt; 0 if not read */
    uint8_t reads_done;    /* successful single-byte reads, 0..6 */
    uint8_t attempts_done; /* complete two-byte attempts, 0..3 */
    uint8_t consistent;    /* 1 when 3 attempts succeeded and bytes matched */
    uint8_t b0;            /* accepted 0x406A byte, 0 unless consistent */
    uint8_t b1;            /* accepted 0x406B byte, 0 unless consistent */
    uint16_t le;           /* b0 + 256 * b1, 0 unless consistent */
    uint16_t be;           /* b1 + 256 * b0, 0 unless consistent */
    uint8_t le_window;     /* Y35A_OCV_RAW_WIN_* for le */
    uint8_t be_window;     /* Y35A_OCV_RAW_WIN_* for be */
    uint8_t cls;           /* Y35A_OCV_RAW_CLASS_* joint verdict */
    int ok;                /* 1 only when gate on and three consistent reads */
    int error;             /* 0, callback return value, or Y35A_OCV_RAW_ERR_* */
    uint16_t failed_addr;  /* address of the first failed read, else 0 */
} y35a_pd1502_ocv_raw_probe_result_t;

/* Window of a 16-bit value under the three reference hypotheses. */
static inline uint8_t y35a_pd1502_ocv_raw_window(uint16_t v)
{
    if (v >= Y35A_OCV_RAW_VADC_X3_MIN && v <= Y35A_OCV_RAW_VADC_X3_MAX)
        return Y35A_OCV_RAW_WIN_VADC_X3;
    if (v >= Y35A_OCV_RAW_NO_X3_MIN && v <= Y35A_OCV_RAW_NO_X3_MAX)
        return Y35A_OCV_RAW_WIN_NO_X3;
    if (v >= Y35A_OCV_RAW_MV_MIN && v <= Y35A_OCV_RAW_MV_MAX)
        return Y35A_OCV_RAW_WIN_MV_DIRECT;
    return Y35A_OCV_RAW_WIN_NONE;
}

/* Reference arithmetic only (UNVERIFIED_ON_PD1502): microvolts for a raw u16.
 * mul3 nonzero applies VBATT_MUL_FACTOR=3 (the reference x3 path);
 * mul3 zero omits it (the x1 hypothesis). Integer floor division, no float. */
static inline uint64_t y35a_pd1502_ocv_raw_vadc_uv(uint16_t raw, int mul3)
{
    uint64_t uv = ((uint64_t)raw * (uint64_t)Y35A_OCV_RAW_V_PER_BIT_MUL) /
                  (uint64_t)Y35A_OCV_RAW_V_PER_BIT_DIV;
    if (mul3 != 0)
        uv *= (uint64_t)Y35A_OCV_RAW_VBATT_MUL_FACTOR;
    return uv;
}

/* Joint classification of the raw pair. Any pair with two or more plausible
 * hypotheses (LE and BE both land in some hypothesis window, same window or
 * different windows) is AMBIGUOUS: value alone cannot pick endianness or
 * scaling. The 324 x3-window pairs such as [0x2C,0x31] are inside the 5929
 * AMBIGUOUS pairs and are reported as AMBIGUOUS, never resolved by value.
 * le_window / be_window may be NULL. */
static inline uint8_t y35a_pd1502_ocv_raw_classify_pair(
    uint8_t b0, uint8_t b1, uint8_t *le_window, uint8_t *be_window)
{
    uint16_t le = (uint16_t)((uint16_t)b0 + (uint16_t)((uint16_t)b1 << 8));
    uint16_t be = (uint16_t)((uint16_t)b1 + (uint16_t)((uint16_t)b0 << 8));
    uint8_t lw = y35a_pd1502_ocv_raw_window(le);
    uint8_t bw = y35a_pd1502_ocv_raw_window(be);
    uint8_t cls;

    if (le_window != NULL)
        *le_window = lw;
    if (be_window != NULL)
        *be_window = bw;

    if (lw != Y35A_OCV_RAW_WIN_NONE && bw != Y35A_OCV_RAW_WIN_NONE) {
        cls = Y35A_OCV_RAW_CLASS_AMBIGUOUS;
    } else if (lw != Y35A_OCV_RAW_WIN_NONE) {
        if (lw == Y35A_OCV_RAW_WIN_VADC_X3)
            cls = Y35A_OCV_RAW_CLASS_LE_VADC_X3;
        else if (lw == Y35A_OCV_RAW_WIN_NO_X3)
            cls = Y35A_OCV_RAW_CLASS_LE_NO_X3;
        else
            cls = Y35A_OCV_RAW_CLASS_LE_MV;
    } else if (bw != Y35A_OCV_RAW_WIN_NONE) {
        if (bw == Y35A_OCV_RAW_WIN_VADC_X3)
            cls = Y35A_OCV_RAW_CLASS_BE_VADC_X3;
        else if (bw == Y35A_OCV_RAW_WIN_NO_X3)
            cls = Y35A_OCV_RAW_CLASS_BE_NO_X3;
        else
            cls = Y35A_OCV_RAW_CLASS_BE_MV;
    } else {
        cls = Y35A_OCV_RAW_CLASS_UNVERIFIED;
    }
    return cls;
}

/* Stable ASCII name for a class value; never NULL. */
static inline const char *y35a_pd1502_ocv_raw_class_name(uint8_t cls)
{
    switch (cls) {
    case Y35A_OCV_RAW_CLASS_LE_VADC_X3:
        return "LE_VADC_X3";
    case Y35A_OCV_RAW_CLASS_BE_VADC_X3:
        return "BE_VADC_X3";
    case Y35A_OCV_RAW_CLASS_LE_NO_X3:
        return "LE_NO_X3";
    case Y35A_OCV_RAW_CLASS_LE_MV:
        return "LE_MV";
    case Y35A_OCV_RAW_CLASS_BE_NO_X3:
        return "BE_NO_X3";
    case Y35A_OCV_RAW_CLASS_BE_MV:
        return "BE_MV";
    case Y35A_OCV_RAW_CLASS_AMBIGUOUS:
        return "AMBIGUOUS";
    default:
        return "UNVERIFIED";
    }
}

/* Clears every field of the result. */
static inline void y35a_pd1502_ocv_raw_probe_clear(y35a_pd1502_ocv_raw_probe_result_t *out)
{
    size_t i;

    out->gate = (uint8_t)Y35A_PD1502_OCV_RAW_PROBE_ENABLE;
    out->sid = Y35A_OCV_RAW_SID;
    out->base = Y35A_OCV_RAW_BASE;
    out->off_lsb = Y35A_OCV_RAW_OFF_LSB;
    out->off_msb = Y35A_OCV_RAW_OFF_MSB;
    for (i = 0; i < (size_t)Y35A_OCV_RAW_REPEAT; ++i) {
        out->sample_b0[i] = 0;
        out->sample_b1[i] = 0;
    }
    out->reads_done = 0;
    out->attempts_done = 0;
    out->consistent = 0;
    out->b0 = 0;
    out->b1 = 0;
    out->le = 0;
    out->be = 0;
    out->le_window = Y35A_OCV_RAW_WIN_NONE;
    out->be_window = Y35A_OCV_RAW_WIN_NONE;
    out->cls = Y35A_OCV_RAW_CLASS_UNVERIFIED;
    out->ok = 0;
    out->error = 0;
    out->failed_addr = 0;
}

/* Runs the gated probe. Returns 0 only when the gate is on and three
 * consecutive attempts read the same pair; otherwise -1 with out->error set.
 * Addresses are fixed: SID0, 0x406A and 0x406B, one byte each, 0x406A first
 * in every attempt. Nothing is read when the gate is off. */
static inline int y35a_pd1502_ocv_raw_probe(
    y35a_ocv_raw_read_fn read_fn,
    void *ctx,
    y35a_pd1502_ocv_raw_probe_result_t *out)
{
    if (out == NULL)
        return -1;
    y35a_pd1502_ocv_raw_probe_clear(out);

#if Y35A_PD1502_OCV_RAW_PROBE_ENABLE == 0
    (void)read_fn;
    (void)ctx;
    out->error = Y35A_OCV_RAW_ERR_GATED;
    return -1;
#else
    size_t attempt;
    int rc;

    if (read_fn == NULL) {
        out->error = Y35A_OCV_RAW_ERR_NULL;
        return -1;
    }

    for (attempt = 0; attempt < (size_t)Y35A_OCV_RAW_REPEAT; ++attempt) {
        uint8_t byte_lsb = 0;
        uint8_t byte_msb = 0;

        rc = read_fn(ctx, Y35A_OCV_RAW_SID, Y35A_OCV_RAW_ADDR_LSB, &byte_lsb);
        if (rc != 0) {
            out->error = rc;
            out->failed_addr = Y35A_OCV_RAW_ADDR_LSB;
            return -1;
        }
        out->sample_b0[attempt] = byte_lsb;
        ++out->reads_done;

        rc = read_fn(ctx, Y35A_OCV_RAW_SID, Y35A_OCV_RAW_ADDR_MSB, &byte_msb);
        if (rc != 0) {
            out->error = rc;
            out->failed_addr = Y35A_OCV_RAW_ADDR_MSB;
            return -1;
        }
        out->sample_b1[attempt] = byte_msb;
        ++out->reads_done;
        ++out->attempts_done;
    }

    if (out->sample_b0[0] != out->sample_b0[1] || out->sample_b0[0] != out->sample_b0[2] ||
        out->sample_b1[0] != out->sample_b1[1] || out->sample_b1[0] != out->sample_b1[2]) {
        out->error = Y35A_OCV_RAW_ERR_INCONSISTENT;
        return -1;
    }

    out->consistent = 1;
    out->b0 = out->sample_b0[0];
    out->b1 = out->sample_b1[0];
    out->le = (uint16_t)((uint16_t)out->b0 + (uint16_t)((uint16_t)out->b1 << 8));
    out->be = (uint16_t)((uint16_t)out->b1 + (uint16_t)((uint16_t)out->b0 << 8));
    out->cls = y35a_pd1502_ocv_raw_classify_pair(
        out->b0, out->b1, &out->le_window, &out->be_window);
    out->ok = 1;
    out->error = 0;
    return 0;
#endif
}

#ifdef __cplusplus
} /* extern "C" */
#endif

#endif /* Y35A_PD1502_OCV_RAW_PROBE_V143_H */
