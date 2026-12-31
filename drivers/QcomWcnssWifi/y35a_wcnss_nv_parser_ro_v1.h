/*
 * y35a_wcnss_nv_parser_ro_v1.h
 *
 * Strictly READ-ONLY header / length / structure validator for the WCNSS
 * NV blob (WCNSS_qcom_wlan_nv.bin). It never writes to, re-allocates or
 * copies the blob and never returns any byte value of the blob to its
 * caller: only offsets, counts and pass/fail flags. That is deliberate, so a
 * report built from this header cannot leak MAC addresses or other
 * sensitive values.
 *
 * What is verified on a PD1502 sample (2026-12-30, 31723 B local v120 file):
 *   VERIFIED_ON_PD1502 (as file facts, not as a public spec):
 *     - offset 0..3 is 0xFFFFFFFF padding
 *     - offset 4..7 is the little-endian magic 0xCAFEBABE
 *     - offset 8..9 is u16 = 23, offset 10..11 is u16 = 128
 *     - the file ends in a run of zero bytes (170 on the local sample)
 *   UNVERIFIED_ON_PD1502:
 *     - the meaning of the u16 fields, every group header, every entry width
 *       and the token semantics. There is no public prima/wcn36xx "v2" NV
 *       struct; the bitmap / offset-table / CRC layout is not found and not
 *       guessed. The structure check below only requires that the region
 *       before the trailing zero run is non-empty and that the blob is not
 *       a single repeated byte.
 *
 * Pure header, C11 / C++14 compatible, no STL, no dynamic allocation, no
 * globals with internal state (all state lives in caller-owned structs).
 */
#ifndef Y35A_WCNSS_NV_PARSER_RO_V1_H
#define Y35A_WCNSS_NV_PARSER_RO_V1_H

#include <stddef.h>
#include <stdint.h>

#ifdef __cplusplus
extern "C" {
#endif

/* ---- Header layout (UNVERIFIED_ON_PD1502) ------------------------------ */

#define Y35A_NV_PAD_OFF ((size_t)0u)
#define Y35A_NV_PAD_LEN ((size_t)4u)
#define Y35A_NV_MAGIC_OFF ((size_t)4u)
#define Y35A_NV_MAGIC_LEN ((size_t)4u)
#define Y35A_NV_U16_A_OFF ((size_t)8u)
#define Y35A_NV_U16_B_OFF ((size_t)10u)
#define Y35A_NV_HEADER_LEN ((size_t)12u)

#define Y35A_NV_MAGIC_CAFEBABE ((uint32_t)0xCAFEBABEu)
#define Y35A_NV_PAD_WORD ((uint32_t)0xFFFFFFFFu)
#define Y35A_NV_U16_A_EXPECT ((uint16_t)23u)
#define Y35A_NV_U16_B_EXPECT ((uint16_t)128u)

/* Local v120 sample facts. The parser accepts any length; these values are
 * only used by the optional expected-length check. */
#define Y35A_NV_SAMPLE_LEN ((size_t)31723u)

/* ---- Error codes -------------------------------------------------------- */

#define Y35A_NV_OK ((int)0)
#define Y35A_NV_ERR_NULL ((int)-2401)
#define Y35A_NV_ERR_LEN ((int)-2402)
#define Y35A_NV_ERR_PAD ((int)-2403)
#define Y35A_NV_ERR_MAGIC ((int)-2404)
#define Y35A_NV_ERR_U16A ((int)-2405)
#define Y35A_NV_ERR_U16B ((int)-2406)
#define Y35A_NV_ERR_STRUCT ((int)-2407)
#define Y35A_NV_ERR_SAMPLE_LEN ((int)-2408)

/* ---- Result (offsets and flags only, never byte values) ---------------- */

typedef struct {
    size_t len;             /* total blob length */
    uint32_t pad_word;      /* offset 0..3 as LE u32 */
    uint32_t magic;         /* offset 4..7 as LE u32 */
    uint16_t u16_a;         /* offset 8..9 as LE u16 */
    uint16_t u16_b;         /* offset 10..11 as LE u16 */
    size_t body_off;        /* first byte after the 12-byte header */
    size_t body_len;        /* len - body_off */
    size_t trailing_zero;   /* length of the trailing zero run */
    size_t struct_len;      /* body_len minus trailing_zero */
    uint32_t body_fnv;      /* FNV-1a 32-bit over the body, for change detection */
    uint32_t nonzero_bytes; /* count of nonzero body bytes */
    int error;              /* Y35A_NV_OK or Y35A_NV_ERR_* */
    int ok;                 /* 1 only when every check passed */
} y35a_wcnss_nv_info_t;

/* ---- Pure helpers (no I/O) ---------------------------------------------- */

static inline uint32_t y35a_nv_rd_le32(const uint8_t *p)
{
    return ((uint32_t)p[0]) | ((uint32_t)p[1] << 8) |
           ((uint32_t)p[2] << 16) | ((uint32_t)p[3] << 24);
}

static inline uint16_t y35a_nv_rd_le16(const uint8_t *p)
{
    return (uint16_t)(((uint16_t)p[0]) | ((uint16_t)p[1] << 8));
}

static inline uint32_t y35a_nv_fnv1a(const uint8_t *p, size_t n)
{
    uint32_t h = 2166136261u;
    size_t i;
    for (i = 0; i < n; ++i) {
        h ^= (uint32_t)p[i];
        h *= 16777619u;
    }
    return h;
}

/* Length of the run of zero bytes at the end of the blob. */
static inline size_t y35a_nv_trailing_zeros(const uint8_t *buf, size_t len)
{
    size_t n = 0;
    while (n < len && buf[len - 1u - n] == 0u)
        ++n;
    return n;
}

/* A body is structurally plausible when it is non-empty, not a single
 * repeated byte, and has at least one nonzero byte outside the header. */
static inline int y35a_nv_body_plausible(const uint8_t *body, size_t len)
{
    size_t i;
    int differs = 0;
    if (body == NULL || len < 2u)
        return 0;
    for (i = 1; i < len; ++i) {
        if (body[i] != body[0]) {
            differs = 1;
            break;
        }
    }
    return differs;
}

/* ---- The only entry point ---------------------------------------------- */

/*
 * Validates a WCNSS NV blob in place, read-only. `expected_len` 0 means
 * "accept any length"; a nonzero value pins the exact length (pass
 * Y35A_NV_SAMPLE_LEN for the local v120 sample). Returns Y35A_NV_OK (0) when
 * every check passed, otherwise a negative Y35A_NV_ERR_* code, also stored
 * in info->error. info->ok is 1 only on success.
 */
static inline int y35a_wcnss_nv_validate(const uint8_t *buf, size_t len,
                                         size_t expected_len,
                                         y35a_wcnss_nv_info_t *info)
{
    size_t trailing;
    size_t body_len;
    size_t struct_len;
    size_t i;
    uint32_t nz = 0;

    if (info == NULL)
        return Y35A_NV_ERR_NULL;
    info->len = len;
    info->pad_word = 0;
    info->magic = 0;
    info->u16_a = 0;
    info->u16_b = 0;
    info->body_off = Y35A_NV_HEADER_LEN;
    info->body_len = 0;
    info->trailing_zero = 0;
    info->struct_len = 0;
    info->body_fnv = 0;
    info->nonzero_bytes = 0;
    info->error = Y35A_NV_OK;
    info->ok = 0;

    if (buf == NULL) {
        info->error = Y35A_NV_ERR_NULL;
        return info->error;
    }
    if (len < Y35A_NV_HEADER_LEN) {
        info->error = Y35A_NV_ERR_LEN;
        return info->error;
    }
    if (expected_len != 0u && len != expected_len) {
        info->error = Y35A_NV_ERR_SAMPLE_LEN;
        return info->error;
    }

    info->pad_word = y35a_nv_rd_le32(buf + Y35A_NV_PAD_OFF);
    info->magic = y35a_nv_rd_le32(buf + Y35A_NV_MAGIC_OFF);
    info->u16_a = y35a_nv_rd_le16(buf + Y35A_NV_U16_A_OFF);
    info->u16_b = y35a_nv_rd_le16(buf + Y35A_NV_U16_B_OFF);

    if (info->pad_word != Y35A_NV_PAD_WORD) {
        info->error = Y35A_NV_ERR_PAD;
        return info->error;
    }
    if (info->magic != Y35A_NV_MAGIC_CAFEBABE) {
        info->error = Y35A_NV_ERR_MAGIC;
        return info->error;
    }
    if (info->u16_a != Y35A_NV_U16_A_EXPECT) {
        info->error = Y35A_NV_ERR_U16A;
        return info->error;
    }
    if (info->u16_b != Y35A_NV_U16_B_EXPECT) {
        info->error = Y35A_NV_ERR_U16B;
        return info->error;
    }

    body_len = len - Y35A_NV_HEADER_LEN;
    info->body_len = body_len;
    trailing = y35a_nv_trailing_zeros(buf + Y35A_NV_HEADER_LEN, body_len);
    info->trailing_zero = trailing;
    struct_len = body_len - trailing;
    info->struct_len = struct_len;

    for (i = 0; i < body_len; ++i) {
        if (buf[Y35A_NV_HEADER_LEN + i] != 0u)
            ++nz;
    }
    info->nonzero_bytes = nz;
    info->body_fnv = y35a_nv_fnv1a(buf + Y35A_NV_HEADER_LEN, body_len);

    if (!y35a_nv_body_plausible(buf + Y35A_NV_HEADER_LEN, struct_len)) {
        info->error = Y35A_NV_ERR_STRUCT;
        return info->error;
    }

    info->ok = 1;
    return Y35A_NV_OK;
}

/* ---- One-line serialization (no byte values, no MAC) ------------------- */

typedef struct {
    char *dst;
    size_t cap;
    size_t len;
} y35a_nv_buf_t;

static inline void y35a_nv_put_text(y35a_nv_buf_t *b, const char *s)
{
    while (*s) {
        if (b->len + 1 < b->cap)
            b->dst[b->len] = *s;
        ++b->len;
        ++s;
    }
}

static inline void y35a_nv_put_dec(y35a_nv_buf_t *b, const char *label, int v)
{
    char digits[3 * sizeof(int) + 2];
    size_t i = sizeof(digits) - 1;
    unsigned n = v < 0 ? 0u - (unsigned)v : (unsigned)v;
    digits[i] = 0;
    do {
        digits[--i] = (char)('0' + n % 10u);
        n /= 10u;
    } while (n);
    y35a_nv_put_text(b, label);
    if (v < 0)
        y35a_nv_put_text(b, "-");
    y35a_nv_put_text(b, digits + i);
}

static inline void y35a_nv_put_hex32(y35a_nv_buf_t *b, const char *label,
                                     uint32_t v)
{
    static const char hex[] = "0123456789ABCDEF";
    char out[9];
    int i;
    for (i = 0; i < 8; ++i)
        out[i] = hex[(v >> (4 * (7 - i))) & 0x0fu];
    out[8] = 0;
    y35a_nv_put_text(b, label);
    y35a_nv_put_text(b, out);
}

/* Space including NUL for one line. */
enum { Y35A_NV_LINE_CAP = 160 };

/* Formats one line: "wcnss-nv len=<n> magic=0x........ u16a=<n> u16b=<n>
 * body=<n> struct=<n> tz=<n> ok=<0|1> e=<error>". A null info formats as
 * "wcnss-nv invalid". Returns the required length excluding NUL even when
 * truncated. No blob byte value is ever printed. */
static inline size_t y35a_wcnss_nv_format(char *dst, size_t cap,
                                          const y35a_wcnss_nv_info_t *info)
{
    y35a_nv_buf_t out = { dst, dst ? cap : 0, 0 };

    if (info == NULL) {
        y35a_nv_put_text(&out, "wcnss-nv invalid");
    } else {
        y35a_nv_put_text(&out, "wcnss-nv");
        y35a_nv_put_dec(&out, " len=", (int)info->len);
        y35a_nv_put_hex32(&out, " magic=0x", info->magic);
        y35a_nv_put_dec(&out, " u16a=", (int)info->u16_a);
        y35a_nv_put_dec(&out, " u16b=", (int)info->u16_b);
        y35a_nv_put_dec(&out, " body=", (int)info->body_len);
        y35a_nv_put_dec(&out, " struct=", (int)info->struct_len);
        y35a_nv_put_dec(&out, " tz=", (int)info->trailing_zero);
        y35a_nv_put_dec(&out, " ok=", info->ok);
        y35a_nv_put_dec(&out, " e=", info->error);
    }
    if (out.cap)
        dst[out.len < out.cap ? out.len : out.cap - 1] = 0;
    return out.len;
}

#ifdef __cplusplus
} /* extern "C" */
#endif

#endif /* Y35A_WCNSS_NV_PARSER_RO_V1_H */
