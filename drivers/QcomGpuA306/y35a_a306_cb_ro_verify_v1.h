/*
 * y35a_a306_cb_ro_verify_v1.h
 *
 * A306 (MSM8916) SMMU CB1/CB2 UNVERIFIED_OFFSET release header.
 * STRICTLY READ-ONLY.
 *
 * There is NO write function of any kind in this header: no write32
 * callback, no volatile store, no register write helper, no clear-FSR
 * helper. FSR (CB+0x58) is only ever read, never written back or cleared.
 * The only external interaction is the caller-supplied read32 callback,
 * which must be side-effect free. Every bus access this header makes is
 * a read of one 32-bit word, and every word is read twice.
 *
 * Source: KIMITK-wdt-semantics-and-a306-smmu-offsets.md section 2.6 items
 * 3, 4 and 5 (written 2026-12-30). Register offsets CB_SCTLR=0x0 and
 * CB_FSR=0x58 are verified against Linux v6.12 arm-smmu.h. The CB block
 * bases 0x01f09000 (CB1, gfx3d_user) and 0x01f0a000 (CB2, gfx3d_priv)
 * come from the w56 device tree and stay UNVERIFIED_OFFSET until the
 * readback below passes.
 *
 * CBAR ruling (KIMITK-a306-cbar-and-audio-hud-plan.md sections 1.3-1.5,
 * written 2026-12-30): CBARn describes context bank CBn with the SAME
 * 0-based index n, ARM_SMMU_GR1_CBAR(n) = 0x0 + 4*n inside the GR1 page at
 * B+0x1000 (B = 0x01f00000). The stream ID is NOT the bank index: SID 0
 * (gfx3d_user) and SID 1 (gfx3d_priv) use CB1 and CB2, so they pair with
 * CBAR1 = 0x01f01004 and CBAR2 = 0x01f01008, the same values that
 * y35a_a306_smmu_ro_v1.h carries. CBAR0 = 0x01f01000 describes CB0
 * (control page 0x01f08000), which has no proven stream.
 *
 * Address map (report section 2.6 items 1-3 plus the CBAR ruling):
 *   CB0 control 0x01f08000     CB0 FSR   0x01f08058      CBAR0 0x01f01000
 *   CB1 SCTLR   0x01f09000     CB1 FSR   0x01f09058      CBAR1 0x01f01004
 *   CB2 SCTLR   0x01f0a000     CB2 FSR   0x01f0a058      CBAR2 0x01f01008
 *   CB3 control 0x01f0b000     (CBAR3 0x01f0100c, not used)
 *   S2CR0       0x01f00c00     S2CR1     0x01f00c04
 *
 * CBAR address selection. The static constants CBAR1/CBAR2 above are the
 * expected values, asserted against GR1 page + 4*n below. When S2CRn has
 * TYPE = TRANS (0), CBNDX[7:0] names the bank that stream actually uses;
 * this header then reads CBAR(GR1 page + 4*CBNDX) via
 * y35a_a306_cb_ro_cbar_pa_from_cbndx() instead of the constant. CBNDX 1/2
 * (the main branch of plan section 1.6) reads the same addresses as the
 * constants; any other CBNDX is read at its own CBAR address and recorded
 * in cbar_cbndx[], so the readback stays self-consistent instead of
 * silently reading the wrong bank. The function is pure: no bus access.
 *
 * Hard criteria, all of which must hold before bits 6/7 are set
 * (report section 2.6 items 4 and 5):
 *   1. every block word is readable: two consistent reads, none 0xffffffff;
 *      any 0xffffffff or any read error or mismatch stops at once;
 *   2. nz >= 3: at least three of the four block words are neither 0 nor
 *      0xffffffff;
 *   3. distinct >= 3: the four block words are not one reset default value;
 *   4. the four block words do not all share the same low 3 bits;
 *   5. distinct_all >= distinct + 1, where distinct_all counts the block
 *      words plus the two control words 0x01f08000 and 0x01f0b000, so the
 *      window is not a uniform address mirror;
 *   6. if S2CR TYPE is TRANS and its CBAR is readable, CBAR.TYPE is not 0
 *      while the matching CB block words are all 0.
 * Only when every one of these holds is bits = 0xC0 (bit6 = CB1,
 * bit7 = CB2). Otherwise bits stays 0 and the result is STOP_CRITERIA.
 *
 * Report section 2.6 item 6 (evidence grading) is reported separately in
 * result.grade: VERIFIED_CANDIDATE when the criteria pass and either both
 * S2CR TYPE are BYPASS (1) or both CB M=0 and both FSR=0. The bits 6/7
 * evidence flags follow items 4/5 only; a caller must not write
 * map.verified[6..7]=1 into a new gates header unless grade is
 * VERIFIED_CANDIDATE.
 */

#ifndef Y35A_A306_CB_RO_VERIFY_V1_H
#define Y35A_A306_CB_RO_VERIFY_V1_H

#include <stddef.h>
#include <stdint.h>

#ifdef __cplusplus
extern "C" {
#endif

/* Context-bank block words. */
#define Y35A_A306_CB_RO_CB1_SCTLR_PA 0x01f09000u
#define Y35A_A306_CB_RO_CB1_FSR_PA   0x01f09058u
#define Y35A_A306_CB_RO_CB2_SCTLR_PA 0x01f0a000u
#define Y35A_A306_CB_RO_CB2_FSR_PA   0x01f0a058u

/* Control words on the pages next to the CB blocks. */
#define Y35A_A306_CB_RO_CTRL_PREV_SCTLR_PA 0x01f08000u
#define Y35A_A306_CB_RO_CTRL_PREV_FSR_PA   0x01f08058u
#define Y35A_A306_CB_RO_CTRL_NEXT_SCTLR_PA 0x01f0b000u

/* Optional S2CR / CBAR reads (probe_s2cr = 1 only). */
#define Y35A_A306_CB_RO_S2CR0_PA 0x01f00c00u
#define Y35A_A306_CB_RO_S2CR1_PA 0x01f00c04u

/* gfx_iommu base and the GR1 page that holds CBAR0..CBARn. */
#define Y35A_A306_CB_RO_SMMU_BASE_PA 0x01f00000u
#define Y35A_A306_CB_RO_GR1_PA       0x01f01000u

/* Expected CBARs: gfx3d_user uses CB1, gfx3d_priv uses CB2. */
#define Y35A_A306_CB_RO_CBAR1_PA 0x01f01004u
#define Y35A_A306_CB_RO_CBAR2_PA 0x01f01008u

/* Field extraction for the CBNDX derivation. */
#define Y35A_A306_CB_RO_S2CR_CBNDX_SHIFT 0u
#define Y35A_A306_CB_RO_S2CR_CBNDX_MASK  0xffu
#define Y35A_A306_CB_RO_CBAR_STRIDE      4u
#define Y35A_A306_CB_RO_CBNDX_MAX        255u

/* Slot bit positions in the verified_smmu_slots mask. */
#define Y35A_A306_CB_RO_BIT_CB1 0x40u
#define Y35A_A306_CB_RO_BIT_CB2 0x80u
#define Y35A_A306_CB_RO_BITS_NONE 0x00u
#define Y35A_A306_CB_RO_BITS_CB1_CB2 0xC0u

/* Criteria thresholds from report section 2.6 items 4 and 5. */
#define Y35A_A306_CB_RO_MIN_NZ 3u
#define Y35A_A306_CB_RO_MIN_DISTINCT 3u
#define Y35A_A306_CB_RO_MIN_LOW3_DISTINCT 2u

/* Compile-time guard: the constants agree with the GR1 page geometry. */
typedef char y35a_a306_cb_ro_cbar1_pa_check[
    (Y35A_A306_CB_RO_CBAR1_PA == Y35A_A306_CB_RO_GR1_PA + 4u * 1u &&
     Y35A_A306_CB_RO_GR1_PA == Y35A_A306_CB_RO_SMMU_BASE_PA + 0x1000u)
        ? 1 : -1];
typedef char y35a_a306_cb_ro_cbar2_pa_check[
    (Y35A_A306_CB_RO_CBAR2_PA == Y35A_A306_CB_RO_GR1_PA + 4u * 2u) ? 1 : -1];

typedef enum {
    Y35A_A306_CB_RO_OK = 0,               /* all criteria hold, bits set */
    Y35A_A306_CB_RO_STOP_BAD_ARGUMENT = 1,
    Y35A_A306_CB_RO_STOP_READ_ERROR = 2,
    Y35A_A306_CB_RO_STOP_BUS_ABORT = 3,   /* a word read 0xffffffff */
    Y35A_A306_CB_RO_STOP_READ_MISMATCH = 4,
    Y35A_A306_CB_RO_STOP_CRITERIA = 5     /* readable, criteria not met */
} y35a_a306_cb_ro_status;

typedef enum {
    Y35A_A306_CB_RO_GRADE_READBACK_ONLY = 0,
    Y35A_A306_CB_RO_GRADE_VERIFIED_CANDIDATE = 1
} y35a_a306_cb_ro_grade;

/*
 * Pure CBNDX -> CBAR derivation (plan section 1.6). No bus access.
 * CBARn = GR1 page + 4*n; n is the 0-based context bank index stored in
 * S2CR.CBNDX[7:0], never the stream ID. Returns 1 when n is a legal
 * CBNDX and *pa holds the address, 0 when n > 255 or pa is NULL.
 */
static inline unsigned y35a_a306_cb_ro_cbar_pa_from_cbndx(uint32_t cbndx, uint32_t *pa)
{
    if (pa == NULL || cbndx > Y35A_A306_CB_RO_CBNDX_MAX) {
        return 0u;
    }
    *pa = Y35A_A306_CB_RO_GR1_PA + cbndx * Y35A_A306_CB_RO_CBAR_STRIDE;
    return 1u;
}

/* Pure S2CR.CBNDX[7:0] extraction. No bus access. */
static inline uint32_t y35a_a306_cb_ro_s2cr_cbndx(uint32_t s2cr)
{
    return (s2cr >> Y35A_A306_CB_RO_S2CR_CBNDX_SHIFT) & Y35A_A306_CB_RO_S2CR_CBNDX_MASK;
}

/*
 * Side-effect-free read of one 32-bit word. Returns 0 on success and
 * nonzero on any access failure. This is the ONLY I/O primitive the
 * header knows about; there is no write counterpart.
 */
typedef int (*y35a_a306_cb_ro_read32_fn)(void *cookie, uint32_t pa, uint32_t *word);

typedef struct {
    void *cookie;
    y35a_a306_cb_ro_read32_fn read32;
    /* 1 = also read S2CR0/S2CR1 and, for TRANS, CBAR(GR1 + 4*CBNDX). */
    unsigned probe_s2cr;
} y35a_a306_cb_ro_ctx;

typedef struct {
    /* Raw words, filled only when the matching read succeeded. */
    uint32_t block[4];   /* CB1 SCTLR, CB1 FSR, CB2 SCTLR, CB2 FSR */
    uint32_t ctrl[3];    /* prev 0x0, prev 0x58, next 0x0 */
    uint32_t s2cr[2];    /* S2CR0, S2CR1 (probe_s2cr only) */
    uint32_t cbar[2];    /* CBAR of CBNDX0, CBAR of CBNDX1 (probe_s2cr and TRANS only) */
    uint32_t cbar_pa[2]; /* CBAR address read for stream i (0 = none) */
    uint32_t cbar_cbndx[2]; /* S2CR i CBNDX[7:0] used to derive cbar_pa[i] */
    unsigned reads;               /* bus reads performed so far */
    unsigned cbar_probed_mask;    /* bit i set if CBAR(CBNDX_i) was read */
    unsigned s2cr_probed;
    unsigned all_readable;        /* 1 once block and control words are in */
    unsigned nz;                  /* non-zero, non-0xffffffff block words */
    unsigned distinct;            /* distinct block words */
    unsigned distinct_all;        /* distinct block + control 0x0 words */
    unsigned low3_distinct;       /* distinct low-3-bit patterns */
    unsigned m_bits;              /* block words with bit0 set */
    unsigned criteria_pass;       /* 1 if every item 4/5 condition holds */
    unsigned bits;                /* 0 or 0xC0 */
    unsigned grade;               /* y35a_a306_cb_ro_grade */
    y35a_a306_cb_ro_status status;
} y35a_a306_cb_ro_result;

static inline void y35a_a306_cb_ro_zero(y35a_a306_cb_ro_result *r)
{
    unsigned i;
    for (i = 0u; i < 4u; ++i) {
        r->block[i] = 0u;
    }
    for (i = 0u; i < 3u; ++i) {
        r->ctrl[i] = 0u;
    }
    for (i = 0u; i < 2u; ++i) {
        r->s2cr[i] = 0u;
        r->cbar[i] = 0u;
        r->cbar_pa[i] = 0u;
        r->cbar_cbndx[i] = 0u;
    }
    r->reads = 0u;
    r->cbar_probed_mask = 0u;
    r->s2cr_probed = 0u;
    r->all_readable = 0u;
    r->nz = 0u;
    r->distinct = 0u;
    r->distinct_all = 0u;
    r->low3_distinct = 0u;
    r->m_bits = 0u;
    r->criteria_pass = 0u;
    r->bits = Y35A_A306_CB_RO_BITS_NONE;
    r->grade = (unsigned)Y35A_A306_CB_RO_GRADE_READBACK_ONLY;
    r->status = Y35A_A306_CB_RO_STOP_BAD_ARGUMENT;
}

/*
 * Read one word twice. The first read returning 0xffffffff (or an error)
 * stops immediately; the second read is not issued. Both reads must agree
 * before *out is written. Counts every bus access in r->reads.
 */
static inline y35a_a306_cb_ro_status
y35a_a306_cb_ro_read_twice(const y35a_a306_cb_ro_ctx *c, uint32_t pa,
                           uint32_t *out, y35a_a306_cb_ro_result *r)
{
    uint32_t a = 0xffffffffu;
    uint32_t b = 0xffffffffu;

    r->reads++;
    if (c->read32(c->cookie, pa, &a) != 0) {
        return Y35A_A306_CB_RO_STOP_READ_ERROR;
    }
    if (a == 0xffffffffu) {
        return Y35A_A306_CB_RO_STOP_BUS_ABORT;
    }
    r->reads++;
    if (c->read32(c->cookie, pa, &b) != 0) {
        return Y35A_A306_CB_RO_STOP_READ_ERROR;
    }
    if (b == 0xffffffffu) {
        return Y35A_A306_CB_RO_STOP_BUS_ABORT;
    }
    if (a != b) {
        return Y35A_A306_CB_RO_STOP_READ_MISMATCH;
    }
    *out = a;
    return Y35A_A306_CB_RO_OK;
}

/*
 * Judge already-read words. Pure: no bus access, no writes to anything but
 * r. Implements report section 2.6 items 4 and 5 and sets r->bits to 0xC0
 * only when every condition holds. The CBAR pair checked against block
 * words 2*i and 2*i+1 is the CBAR derived from S2CR i's CBNDX, not a fixed
 * CBAR0/CBAR1 constant.
 */
static inline void y35a_a306_cb_ro_judge(y35a_a306_cb_ro_result *r)
{
    unsigned i;
    unsigned j;
    unsigned nz = 0u;
    unsigned distinct = 0u;
    unsigned distinct_all = 0u;
    unsigned low3_distinct = 0u;
    unsigned m_bits = 0u;
    unsigned ok = 1u;
    uint32_t vals[6];

    for (i = 0u; i < 4u; ++i) {
        const uint32_t w = r->block[i];
        if (w != 0u && w != 0xffffffffu) {
            nz++;
        }
        if ((w & 1u) != 0u) {
            m_bits++;
        }
    }
    for (i = 0u; i < 4u; ++i) {
        unsigned seen = 0u;
        for (j = 0u; j < i; ++j) {
            if (r->block[j] == r->block[i]) {
                seen = 1u;
                break;
            }
        }
        if (seen == 0u) {
            distinct++;
        }
    }
    for (i = 0u; i < 4u; ++i) {
        unsigned seen = 0u;
        for (j = 0u; j < i; ++j) {
            if ((r->block[j] & 7u) == (r->block[i] & 7u)) {
                seen = 1u;
                break;
            }
        }
        if (seen == 0u) {
            low3_distinct++;
        }
    }
    vals[0] = r->block[0];
    vals[1] = r->block[1];
    vals[2] = r->block[2];
    vals[3] = r->block[3];
    vals[4] = r->ctrl[0];
    vals[5] = r->ctrl[2];
    for (i = 0u; i < 6u; ++i) {
        unsigned seen = 0u;
        for (j = 0u; j < i; ++j) {
            if (vals[j] == vals[i]) {
                seen = 1u;
                break;
            }
        }
        if (seen == 0u) {
            distinct_all++;
        }
    }

    r->nz = nz;
    r->distinct = distinct;
    r->distinct_all = distinct_all;
    r->low3_distinct = low3_distinct;
    r->m_bits = m_bits;

    if (nz < Y35A_A306_CB_RO_MIN_NZ) {
        ok = 0u;
    }
    if (distinct < Y35A_A306_CB_RO_MIN_DISTINCT) {
        ok = 0u;
    }
    if (low3_distinct < Y35A_A306_CB_RO_MIN_LOW3_DISTINCT) {
        ok = 0u;
    }
    if (distinct_all < distinct + 1u) {
        ok = 0u;
    }

    /* Item 5 condition 5: TRANS S2CR with CBAR.TYPE=0 must not coincide with
     * all-zero block words for that bank. */
    if (r->s2cr_probed != 0u) {
        for (i = 0u; i < 2u; ++i) {
            const uint32_t s2cr_type = (r->s2cr[i] >> 16) & 3u;
            if (s2cr_type == 0u && (r->cbar_probed_mask & (1u << i)) != 0u) {
                const uint32_t cbar_type = (r->cbar[i] >> 16) & 3u;
                if (cbar_type == 0u &&
                    r->block[2u * i] == 0u && r->block[2u * i + 1u] == 0u) {
                    ok = 0u;
                }
            }
        }
    }

    r->criteria_pass = ok;
    r->bits = (ok != 0u) ? Y35A_A306_CB_RO_BITS_CB1_CB2 : Y35A_A306_CB_RO_BITS_NONE;

    {
        const unsigned m_ok =
            ((r->block[0] & 1u) == 0u) && ((r->block[2] & 1u) == 0u) &&
            (r->block[1] == 0u) && (r->block[3] == 0u);
        const unsigned s2_ok =
            (r->s2cr_probed != 0u) &&
            (((r->s2cr[0] >> 16) & 3u) == 1u) &&
            (((r->s2cr[1] >> 16) & 3u) == 1u);
        r->grade = (unsigned)((ok != 0u && (m_ok != 0u || s2_ok != 0u))
                              ? Y35A_A306_CB_RO_GRADE_VERIFIED_CANDIDATE
                              : Y35A_A306_CB_RO_GRADE_READBACK_ONLY);
    }
}

/*
 * Perform the readback and judge it. Read order: CB1 SCTLR, CB1 FSR,
 * CB2 SCTLR, CB2 FSR, then the three control words, then (probe_s2cr=1)
 * S2CR0, S2CR1 and, for every stream whose S2CR TYPE is TRANS, the CBAR
 * of that stream's CBNDX (GR1 page + 4*CBNDX). Returns Y35A_A306_CB_RO_OK
 * with bits=0xC0 only when every criterion holds; otherwise returns the
 * first stop reason with bits=0.
 */
static inline y35a_a306_cb_ro_status
y35a_a306_cb_ro_verify(const y35a_a306_cb_ro_ctx *ctx, y35a_a306_cb_ro_result *out)
{
    static const uint32_t block_pa[4] = {
        Y35A_A306_CB_RO_CB1_SCTLR_PA,
        Y35A_A306_CB_RO_CB1_FSR_PA,
        Y35A_A306_CB_RO_CB2_SCTLR_PA,
        Y35A_A306_CB_RO_CB2_FSR_PA
    };
    static const uint32_t ctrl_pa[3] = {
        Y35A_A306_CB_RO_CTRL_PREV_SCTLR_PA,
        Y35A_A306_CB_RO_CTRL_PREV_FSR_PA,
        Y35A_A306_CB_RO_CTRL_NEXT_SCTLR_PA
    };
    unsigned i;
    y35a_a306_cb_ro_status rc;

    if (out == NULL) {
        return Y35A_A306_CB_RO_STOP_BAD_ARGUMENT;
    }
    y35a_a306_cb_ro_zero(out);
    if (ctx == NULL || ctx->read32 == NULL) {
        out->status = Y35A_A306_CB_RO_STOP_BAD_ARGUMENT;
        return Y35A_A306_CB_RO_STOP_BAD_ARGUMENT;
    }

    for (i = 0u; i < 4u; ++i) {
        rc = y35a_a306_cb_ro_read_twice(ctx, block_pa[i], &out->block[i], out);
        if (rc != Y35A_A306_CB_RO_OK) {
            out->status = rc;
            return rc;
        }
    }
    for (i = 0u; i < 3u; ++i) {
        rc = y35a_a306_cb_ro_read_twice(ctx, ctrl_pa[i], &out->ctrl[i], out);
        if (rc != Y35A_A306_CB_RO_OK) {
            out->status = rc;
            return rc;
        }
    }
    out->all_readable = 1u;

    if (ctx->probe_s2cr != 0u) {
        rc = y35a_a306_cb_ro_read_twice(ctx, Y35A_A306_CB_RO_S2CR0_PA, &out->s2cr[0], out);
        if (rc != Y35A_A306_CB_RO_OK) {
            out->status = rc;
            return rc;
        }
        rc = y35a_a306_cb_ro_read_twice(ctx, Y35A_A306_CB_RO_S2CR1_PA, &out->s2cr[1], out);
        if (rc != Y35A_A306_CB_RO_OK) {
            out->status = rc;
            return rc;
        }
        out->s2cr_probed = 1u;
        for (i = 0u; i < 2u; ++i) {
            uint32_t pa = 0u;
            if (((out->s2cr[i] >> 16) & 3u) != 0u) {
                continue;
            }
            out->cbar_cbndx[i] = y35a_a306_cb_ro_s2cr_cbndx(out->s2cr[i]);
            if (y35a_a306_cb_ro_cbar_pa_from_cbndx(out->cbar_cbndx[i], &pa) == 0u) {
                out->status = Y35A_A306_CB_RO_STOP_BAD_ARGUMENT;
                return Y35A_A306_CB_RO_STOP_BAD_ARGUMENT;
            }
            rc = y35a_a306_cb_ro_read_twice(ctx, pa, &out->cbar[i], out);
            if (rc != Y35A_A306_CB_RO_OK) {
                out->status = rc;
                return rc;
            }
            out->cbar_pa[i] = pa;
            out->cbar_probed_mask |= (1u << i);
        }
    }

    y35a_a306_cb_ro_judge(out);
    out->status = (out->criteria_pass != 0u) ? Y35A_A306_CB_RO_OK
                                             : Y35A_A306_CB_RO_STOP_CRITERIA;
    return out->status;
}

#ifdef __cplusplus
}
#endif
#endif /* Y35A_A306_CB_RO_VERIFY_V1_H */
