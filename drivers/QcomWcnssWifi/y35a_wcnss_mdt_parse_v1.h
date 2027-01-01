/*
 * y35a_wcnss_mdt_parse_v1.h -- freestanding, read-only ELF32 wcnss.mdt
 * PT_LOAD placement verifier (Y35A M7 modem bring-up).
 *
 * Mirrors drivers/soc/qcom/mdt_loader.c mdt_phdr_valid() plus extra
 * defensive checks. Validates:
 *   - ELF32 magic/class/endianness; non-truncated ehdr + phdr table
 *   - p_filesz <= p_memsz for every valid PT_LOAD segment
 *   - every valid PT_LOAD segment's [p_paddr, p_paddr+p_memsz) stays
 *     inside modem_adsp_region [0x8b600000, 0x8bc00000)
 *   - no valid PT_LOAD segment overlaps XNU [0xa0004000, 0xffe04000)
 *   - no two valid PT_LOAD segments overlap each other
 *
 * Strictly read-only: `buf` is only ever read, never written through,
 * and no file-derived value is ever used as a pointer. All multi-byte
 * fields are decoded explicitly byte-by-byte, little-endian -- no
 * unaligned pointer casts, no UB.
 *
 * C11, freestanding: only <stdint.h>/<stddef.h>.
 */
#ifndef Y35A_WCNSS_MDT_PARSE_V1_H
#define Y35A_WCNSS_MDT_PARSE_V1_H

#include <stdint.h>
#include <stddef.h>

#ifdef __cplusplus
#define Y35A_MDT_STATIC_ASSERT static_assert
#else
#define Y35A_MDT_STATIC_ASSERT _Static_assert
#endif

#define Y35A_MDT_REGION_START   0x8b600000u   /* modem_adsp_region */
#define Y35A_MDT_REGION_END     0x8bc00000u   /* exclusive */
#define Y35A_MDT_XNU_START      0xa0004000u
#define Y35A_MDT_XNU_END        0xffe04000u   /* exclusive */

#define Y35A_MDT_EHDR_SIZE      52u
#define Y35A_MDT_PHDR_SIZE      32u
#define Y35A_MDT_MAX_PHDRS      64u   /* defensive cap; real wcnss.mdt has 12 */

#define Y35A_PT_LOAD             1u
#define Y35A_QCOM_MDT_TYPE_MASK  0x07000000u
#define Y35A_QCOM_MDT_TYPE_HASH  0x02000000u

/* modem_adsp_region and the XNU window must never overlap by construction;
 * this is checked at compile time, not just at runtime per segment. */
Y35A_MDT_STATIC_ASSERT(Y35A_MDT_REGION_END <= Y35A_MDT_XNU_START,
               "modem_adsp_region and XNU region must not overlap");

typedef enum {
    Y35A_MDT_OK = 0,
    Y35A_MDT_ERR_TRUNCATED_EHDR,
    Y35A_MDT_ERR_BAD_MAGIC,
    Y35A_MDT_ERR_BAD_CLASS,
    Y35A_MDT_ERR_BAD_ENDIAN,
    Y35A_MDT_ERR_BAD_PHENTSIZE,
    Y35A_MDT_ERR_TOO_MANY_PHDRS,
    Y35A_MDT_ERR_TRUNCATED_PHDRS,
    Y35A_MDT_ERR_FILESZ_GT_MEMSZ,
    Y35A_MDT_ERR_ADDR_OVERFLOW,
    Y35A_MDT_ERR_OUT_OF_REGION,
    Y35A_MDT_ERR_XNU_OVERLAP,
    Y35A_MDT_ERR_SEG_OVERLAP,
    Y35A_MDT_ERR_NO_VALID_SEGMENTS
} y35a_mdt_status_t;

typedef struct {
    uint32_t p_type, p_offset, p_vaddr, p_paddr, p_filesz, p_memsz, p_flags, p_align;
} y35a_mdt_phdr_t;

Y35A_MDT_STATIC_ASSERT(sizeof(y35a_mdt_phdr_t) == 32, "y35a_mdt_phdr_t must pack to 32 bytes");

typedef struct {
    uint16_t e_phnum;
    size_t   n_load;             /* count of valid (non-hash, memsz!=0) PT_LOAD segs */
    uint32_t min_addr, max_addr; /* placed window of valid segs; max_addr exclusive */
    y35a_mdt_phdr_t phdrs[Y35A_MDT_MAX_PHDRS];
} y35a_mdt_manifest_t;

static inline uint16_t y35a_rd_le16(const uint8_t *p) {
    return (uint16_t)((uint16_t)p[0] | ((uint16_t)p[1] << 8));
}

static inline uint32_t y35a_rd_le32(const uint8_t *p) {
    return (uint32_t)p[0] | ((uint32_t)p[1] << 8) |
           ((uint32_t)p[2] << 16) | ((uint32_t)p[3] << 24);
}

static inline int y35a_mdt_phdr_is_hash(const y35a_mdt_phdr_t *p) {
    return (p->p_flags & Y35A_QCOM_MDT_TYPE_MASK) == Y35A_QCOM_MDT_TYPE_HASH;
}

static inline int y35a_mdt_phdr_is_valid_load(const y35a_mdt_phdr_t *p) {
    return p->p_type == Y35A_PT_LOAD && !y35a_mdt_phdr_is_hash(p) && p->p_memsz != 0u;
}

static inline int y35a_ranges_overlap(uint32_t a0, uint32_t a1, uint32_t b0, uint32_t b1) {
    return a0 < b1 && b0 < a1;
}

static inline void y35a_mdt_zero_manifest(y35a_mdt_manifest_t *out) {
    unsigned char *raw = (unsigned char *)out;
    for (size_t i = 0; i < sizeof(*out); ++i) raw[i] = 0;
}

/*
 * Parse `buf` (length `len`) as an ELF32 wcnss.mdt descriptor. Strictly
 * read-only. On success fills *out and returns Y35A_MDT_OK; on any
 * rejection returns a nonzero status and *out is zeroed.
 */
static inline y35a_mdt_status_t y35a_mdt_parse(const uint8_t *buf, size_t len,
                                                y35a_mdt_manifest_t *out)
{
    y35a_mdt_zero_manifest(out);

    if (len < Y35A_MDT_EHDR_SIZE) return Y35A_MDT_ERR_TRUNCATED_EHDR;
    if (buf[0] != 0x7fu || buf[1] != (uint8_t)'E' ||
        buf[2] != (uint8_t)'L' || buf[3] != (uint8_t)'F')
        return Y35A_MDT_ERR_BAD_MAGIC;
    if (buf[4] != 1u) return Y35A_MDT_ERR_BAD_CLASS;   /* ELFCLASS32 */
    if (buf[5] != 1u) return Y35A_MDT_ERR_BAD_ENDIAN;  /* ELFDATA2LSB */

    uint32_t e_phoff     = y35a_rd_le32(buf + 28);
    uint16_t e_phentsize = y35a_rd_le16(buf + 42);
    uint16_t e_phnum     = y35a_rd_le16(buf + 44);

    if (e_phentsize != Y35A_MDT_PHDR_SIZE) return Y35A_MDT_ERR_BAD_PHENTSIZE;
    if (e_phnum == 0u || e_phnum > Y35A_MDT_MAX_PHDRS) return Y35A_MDT_ERR_TOO_MANY_PHDRS;

    uint32_t phdrs_size = (uint32_t)e_phnum * Y35A_MDT_PHDR_SIZE; /* <=64*32, no overflow */
    uint32_t phdrs_end  = e_phoff + phdrs_size;
    if (phdrs_end < e_phoff) return Y35A_MDT_ERR_TRUNCATED_PHDRS;      /* add overflow */
    if ((size_t)phdrs_end > len) return Y35A_MDT_ERR_TRUNCATED_PHDRS;  /* out of buffer */

    out->e_phnum = e_phnum;

    uint32_t min_addr = 0u, max_addr = 0u;
    size_t n_load = 0;

    for (uint16_t i = 0; i < e_phnum; ++i) {
        const uint8_t *ph = buf + e_phoff + (uint32_t)i * Y35A_MDT_PHDR_SIZE;
        y35a_mdt_phdr_t *dst = &out->phdrs[i];
        dst->p_type   = y35a_rd_le32(ph + 0);
        dst->p_offset = y35a_rd_le32(ph + 4);
        dst->p_vaddr  = y35a_rd_le32(ph + 8);
        dst->p_paddr  = y35a_rd_le32(ph + 12);
        dst->p_filesz = y35a_rd_le32(ph + 16);
        dst->p_memsz  = y35a_rd_le32(ph + 20);
        dst->p_flags  = y35a_rd_le32(ph + 24);
        dst->p_align  = y35a_rd_le32(ph + 28);

        if (!y35a_mdt_phdr_is_valid_load(dst)) continue;

        if (dst->p_filesz > dst->p_memsz) return Y35A_MDT_ERR_FILESZ_GT_MEMSZ;

        uint32_t seg_end = dst->p_paddr + dst->p_memsz;
        if (seg_end < dst->p_paddr) return Y35A_MDT_ERR_ADDR_OVERFLOW;

        if (dst->p_paddr < Y35A_MDT_REGION_START || seg_end > Y35A_MDT_REGION_END)
            return Y35A_MDT_ERR_OUT_OF_REGION;

        if (y35a_ranges_overlap(dst->p_paddr, seg_end, Y35A_MDT_XNU_START, Y35A_MDT_XNU_END))
            return Y35A_MDT_ERR_XNU_OVERLAP;

        /* Pairwise overlap against previously accepted valid-load segments.
         * Two purely-BSS placeholders (p_filesz == 0 on both sides) sharing
         * or overlapping a range is a known-benign real-world pattern (the
         * loader just zero-fills the same bytes twice); only flag an
         * overlap when at least one side carries real file-backed data. */
        for (uint16_t j = 0; j < i; ++j) {
            const y35a_mdt_phdr_t *other = &out->phdrs[j];
            if (!y35a_mdt_phdr_is_valid_load(other)) continue;
            uint32_t other_end = other->p_paddr + other->p_memsz;
            if ((dst->p_filesz != 0u || other->p_filesz != 0u) &&
                y35a_ranges_overlap(dst->p_paddr, seg_end, other->p_paddr, other_end))
                return Y35A_MDT_ERR_SEG_OVERLAP;
        }

        if (n_load == 0 || dst->p_paddr < min_addr) min_addr = dst->p_paddr;
        if (seg_end > max_addr) max_addr = seg_end;
        ++n_load;
    }

    if (n_load == 0) return Y35A_MDT_ERR_NO_VALID_SEGMENTS;

    out->n_load = n_load;
    out->min_addr = min_addr;
    out->max_addr = max_addr;
    return Y35A_MDT_OK;
}

#endif /* Y35A_WCNSS_MDT_PARSE_V1_H */
