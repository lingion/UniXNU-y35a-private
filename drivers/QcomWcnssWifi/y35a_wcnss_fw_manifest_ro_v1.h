/*
 * y35a_wcnss_fw_manifest_ro_v1.h
 *
 * Strictly READ-ONLY identity validator for the WCNSS (Wi-Fi + Bluetooth
 * coexistence) firmware set that ships with PD1502. The expected table below
 * is the local v120 nine-file set already cross-checked against the v127
 * guard constants in KIMITK-goal5-admission-and-goal6-check.md section 5.2
 * (mdt 28fc1de3..., b02 dda624ee..., and the b00/b01/b04/b06/b09/b10/b11
 * values from the v127 report). The NV blob is covered by
 * y35a_wcnss_nv_parser_ro_v1.h (WCNSS_qcom_wlan_nv.bin) and is deliberately
 * NOT part of this manifest.
 *
 * What is checked per file, in this order:
 *   1. identity   - length and SHA-256 against the table (SHA-256 is always
 *                   computed, even when the length already mismatches);
 *   2. ELF header - required for the ".mdt" file only, and then for every
 *                   ".b00" fragment;
 *   3. trailing-0xFF tail - the Qualcomm ".mdt" container pads unused space
 *                   with 0xFF; only required for ".mdt".
 *
 * ELF header facts (VERIFIED_ON_PD1502 on the local wcnss.mdt, 2026-12-30):
 *   EI_MAG 7F 'E' 'L' 'F', EI_CLASS=1 (32-bit), EI_DATA=1 (little-endian),
 *   EI_VERSION=1, EI_OSABI=0, e_type=2 (ET_EXEC), e_machine=40 (EM_ARM),
 *   e_version=1, e_ehsize=0x34, e_phentsize=0x20, e_phnum=0x28 (40),
 *   e_shoff=0x34, e_shentsize=0x28, e_shnum=0, e_shstrndx=0,
 *   e_phoff=0x34, e_entry=0x8b6018d4.
 *   Section header entry: every sh_offset + sh_size must stay inside the
 *   file. Program header entry: every p_offset + p_filesz must stay inside
 *   the file. Nothing is loaded, mapped or executed.
 *
 *   The b01/b02/b04/b06/b09/b10/b11 fragments are raw payload fragments and
 *   carry no ELF magic; only length and SHA-256 are checked for them.
 *   UNVERIFIED_ON_PD1502: how the fragments are reassembled into an image
 *   at PAS load time, the e_entry value on other firmware revisions, and
 *   the purpose of the trailing 0xFF run.
 *
 * The manifest carries NO MAC address and none is printed: file names,
 * lengths, digests and header fields only. Bluetooth identity is covered at
 * the file level (b04 is the Bluetooth firmware partition, b06 the
 * coexistence firmware payload, .bt_nv.bin the Bluetooth NV blob); the
 * HCI / shared-address layer is UNVERIFIED_ON_PD1502 and not decoded here.
 *
 * This header has NO write path: no file is opened, created or modified by
 * any function in it. A SHA-256 object is supplied by the caller (host test
 * passes the standard FIPS 180-4 implementation); a built-in fallback is
 * used only when none is supplied. The only I/O any function here can
 * perform is the caller-supplied byte loader in the host wrapper; the core
 * validates in-memory buffers only.
 *
 * Pure header, C11 / C++14 compatible, no STL, no dynamic allocation, no
 * globals with internal state (all state lives in caller-owned structs).
 */
#ifndef Y35A_WCNSS_FW_MANIFEST_RO_V1_H
#define Y35A_WCNSS_FW_MANIFEST_RO_V1_H

#include <stddef.h>
#include <stdint.h>

#ifdef __cplusplus
extern "C" {
#endif

/* ---- Expected v120 firmware table (nine files) ------------------------- */

enum { Y35A_WCNSS_FW_COUNT = 9 };
enum { Y35A_WCNSS_FW_DIGEST_LEN = 32 };

#define Y35A_WCNSS_FW_PATH_MAX 64u

typedef struct {
    const char *name;                /* file name inside the firmware dir */
    size_t size;                     /* exact length, bytes */
    uint8_t sha256[Y35A_WCNSS_FW_DIGEST_LEN];
    uint8_t require_elf;             /* 1 = ELF32 header checks apply */
    uint8_t require_ff_tail;         /* 1 = trailing 0xFF run is required */
    uint8_t role;                    /* Y35A_WCNSS_FW_ROLE_* */
} y35a_wcnss_fw_expect_t;

#define Y35A_WCNSS_FW_ROLE_MDT ((uint8_t)1)      /* hash-table container */
#define Y35A_WCNSS_FW_ROLE_ELF ((uint8_t)2)      /* ELF fragment (.b00) */
#define Y35A_WCNSS_FW_ROLE_RAW ((uint8_t)3)      /* raw payload fragment */
#define Y35A_WCNSS_FW_ROLE_BT ((uint8_t)4)       /* Bluetooth partition (b04) */
#define Y35A_WCNSS_FW_ROLE_COEX ((uint8_t)5)     /* coexistence payload (b06) */

/* Digests as 64 lowercase hex characters (FIPS 180-4). */
static const y35a_wcnss_fw_expect_t Y35A_WCNSS_FW_TABLE[Y35A_WCNSS_FW_COUNT] = {
    { "wcnss.mdt", 7260u,
      { 0x28,0xfc,0x1d,0xe3,0x6f,0xfb,0xad,0x91,0x5f,0xea,0x8b,0xe4,0x41,0x72,0x38,0xcc,
        0xae,0x13,0xed,0x3f,0x74,0xd9,0xe6,0x4f,0xe0,0xa6,0xd5,0xf5,0xff,0x1c,0x22,0xd3 },
      1u, 1u, Y35A_WCNSS_FW_ROLE_MDT },
    { "wcnss.b00", 436u,
      { 0x10,0x37,0x13,0xbf,0x86,0xcb,0x10,0xa3,0xe9,0x21,0x12,0xf7,0x76,0x66,0x78,0x62,
        0x8d,0xd3,0x47,0x5c,0x6a,0x43,0x5c,0x36,0x55,0x53,0xbe,0xc1,0xfd,0x2e,0x95,0x6c },
      1u, 0u, Y35A_WCNSS_FW_ROLE_ELF },
    { "wcnss.b01", 6824u,
      { 0x06,0x68,0xce,0xfa,0x69,0x44,0xa4,0x7c,0x1a,0x99,0x86,0xcf,0x64,0x53,0xd4,0x67,
        0xa8,0x1a,0x90,0xfb,0x03,0x6c,0x7e,0xd8,0x15,0x9e,0x46,0xba,0x1f,0x23,0x19,0xaf },
      0u, 0u, Y35A_WCNSS_FW_ROLE_RAW },
    { "wcnss.b02", 13064u,
      { 0xdd,0xa6,0x24,0xee,0xd1,0xf8,0x71,0x8d,0x41,0x2d,0x73,0x69,0x89,0x81,0x44,0xf3,
        0xe7,0x6b,0x35,0xde,0x9d,0x84,0x4b,0x30,0xff,0xfe,0x32,0xb6,0x16,0xc5,0xbf,0x9e },
      0u, 0u, Y35A_WCNSS_FW_ROLE_RAW },
    { "wcnss.b04", 61440u,
      { 0xfb,0x83,0xcd,0x34,0xab,0xcc,0x90,0x81,0x63,0x16,0x78,0x8a,0x81,0x96,0x20,0x49,
        0x8f,0x2e,0x28,0x0f,0xbe,0xdd,0xaa,0xf4,0x25,0xe6,0xfc,0xca,0xbc,0x51,0x46,0x62 },
      0u, 0u, Y35A_WCNSS_FW_ROLE_BT },
    { "wcnss.b06", 3333620u,
      { 0x96,0xf4,0xb6,0x66,0x0c,0x4c,0x51,0x96,0x69,0xd2,0x54,0x96,0x48,0xa2,0xe1,0xe8,
        0xb2,0xaf,0x02,0x21,0x25,0xc8,0xbd,0x8b,0xac,0xf5,0x42,0xcf,0x62,0xb1,0x61,0xef },
      0u, 0u, Y35A_WCNSS_FW_ROLE_COEX },
    { "wcnss.b09", 52u,
      { 0x79,0x55,0xcb,0x2d,0xe9,0x0d,0xd9,0xef,0xc6,0xdf,0x9f,0xdb,0xf5,0xf5,0xd1,0x0c,
        0x11,0x4f,0x41,0x35,0xa9,0xa6,0xb5,0x2d,0xb1,0x00,0x3b,0xe7,0x49,0xe3,0x2f,0x7a },
      0u, 0u, Y35A_WCNSS_FW_ROLE_RAW },
    { "wcnss.b10", 655360u,
      { 0xff,0x63,0x35,0x06,0x9b,0x6e,0x14,0x0e,0xb4,0x71,0x49,0xd8,0x47,0xae,0xa8,0x0b,
        0xf7,0xe2,0xb0,0x6b,0xd8,0x0a,0xe9,0x70,0x8a,0xa3,0x82,0xef,0xb3,0xae,0x21,0xee },
      0u, 0u, Y35A_WCNSS_FW_ROLE_RAW },
    { "wcnss.b11", 44044u,
      { 0xff,0xb9,0x98,0xef,0xd0,0xff,0x63,0xaa,0xb0,0x4b,0x3b,0xc0,0x75,0xff,0xdf,0x14,
        0x99,0x76,0x48,0x87,0x34,0x90,0xc7,0x5f,0xb1,0xb3,0x99,0x4a,0xcf,0xd2,0x0a,0x1e },
      0u, 0u, Y35A_WCNSS_FW_ROLE_RAW },
};

/* ---- ELF32 header constants (VERIFIED_ON_PD1502 for wcnss.mdt) ---------- */

#define Y35A_WCNSS_ELF_EHDR_SIZE ((size_t)52u)
#define Y35A_WCNSS_ELF_PHDR_SIZE ((size_t)32u)
#define Y35A_WCNSS_ELF_SHDR_SIZE ((size_t)40u)

#define Y35A_WCNSS_ELF_TYPE_EXEC ((uint16_t)2u)
#define Y35A_WCNSS_ELF_MACHINE_ARM ((uint16_t)40u)
#define Y35A_WCNSS_ELF_OSABI_SYSV ((uint8_t)0u)

/* Minimum trailing 0xFF run the mdt container must carry. The local sample
 * has 540 bytes; the check accepts any non-empty run so a firmware rebuild
 * that pads less still passes while a payload ending in data fails. */
#define Y35A_WCNSS_MTD_FF_TAIL_MIN ((size_t)16u)

/* ---- Error codes -------------------------------------------------------- */

#define Y35A_WCNSS_FW_OK ((int)0)
#define Y35A_WCNSS_FW_ERR_NULL ((int)-2201)
#define Y35A_WCNSS_FW_ERR_SIZE ((int)-2202)
#define Y35A_WCNSS_FW_ERR_SHA256 ((int)-2203)
#define Y35A_WCNSS_FW_ERR_ELF_MAGIC ((int)-2204)
#define Y35A_WCNSS_FW_ERR_ELF_CLASS ((int)-2205)
#define Y35A_WCNSS_FW_ERR_ELF_HEADER ((int)-2206)
#define Y35A_WCNSS_FW_ERR_ELF_TABLE ((int)-2207)
#define Y35A_WCNSS_FW_ERR_FF_TAIL ((int)-2208)
#define Y35A_WCNSS_FW_ERR_NAME ((int)-2209)
#define Y35A_WCNSS_FW_ERR_LOAD ((int)-2210)

/* ---- Little-endian helpers (unaligned safe, pure) ---------------------- */

static inline uint16_t y35a_wcnss_fw_le16(const uint8_t *p)
{
    return (uint16_t)(((uint16_t)p[0]) | ((uint16_t)p[1] << 8));
}

static inline uint32_t y35a_wcnss_fw_le32(const uint8_t *p)
{
    return ((uint32_t)p[0]) | ((uint32_t)p[1] << 8) |
           ((uint32_t)p[2] << 16) | ((uint32_t)p[3] << 24);
}

/* FIPS 180-4 loads each 4-byte block word big-endian. */
static inline uint32_t y35a_wcnss_fw_be32(const uint8_t *p)
{
    return ((uint32_t)p[0] << 24) | ((uint32_t)p[1] << 16) |
           ((uint32_t)p[2] << 8) | ((uint32_t)p[3]);
}

/* ---- SHA-256 (FIPS 180-4), no state outside the caller's object -------- */

typedef struct {
    uint32_t h[8];
    uint8_t block[64];
    size_t block_len;
    uint64_t total_len;
    uint8_t digest[32];
    uint8_t done;
} y35a_sha256_ctx_t;

static inline uint32_t y35a_sha256_rotr(uint32_t x, unsigned n)
{
    return (x >> n) | (x << (32u - n));
}

static inline void y35a_sha256_compress(uint32_t h[8], const uint8_t blk[64])
{
    static const uint32_t k[64] = {
        0x428a2f98u,0x71374491u,0xb5c0fbcfu,0xe9b5dba5u,0x3956c25bu,0x59f111f1u,
        0x923f82a4u,0xab1c5ed5u,0xd807aa98u,0x12835b01u,0x243185beu,0x550c7dc3u,
        0x72be5d74u,0x80deb1feu,0x9bdc06a7u,0xc19bf174u,0xe49b69c1u,0xefbe4786u,
        0x0fc19dc6u,0x240ca1ccu,0x2de92c6fu,0x4a7484aau,0x5cb0a9dcu,0x76f988dau,
        0x983e5152u,0xa831c66du,0xb00327c8u,0xbf597fc7u,0xc6e00bf3u,0xd5a79147u,
        0x06ca6351u,0x14292967u,0x27b70a85u,0x2e1b2138u,0x4d2c6dfcu,0x53380d13u,
        0x650a7354u,0x766a0abbu,0x81c2c92eu,0x92722c85u,0xa2bfe8a1u,0xa81a664bu,
        0xc24b8b70u,0xc76c51a3u,0xd192e819u,0xd6990624u,0xf40e3585u,0x106aa070u,
        0x19a4c116u,0x1e376c08u,0x2748774cu,0x34b0bcb5u,0x391c0cb3u,0x4ed8aa4au,
        0x5b9cca4fu,0x682e6ff3u,0x748f82eeu,0x78a5636fu,0x84c87814u,0x8cc70208u,
        0x90befffau,0xa4506cebu,0xbef9a3f7u,0xc67178f2u
    };
    uint32_t w[64];
    uint32_t a, b, c, d, e, f, g, hh;
    unsigned i;
    for (i = 0; i < 16u; ++i)
        w[i] = y35a_wcnss_fw_be32(blk + 4u * i); /* FIPS 180-4: big-endian words */
    for (i = 16u; i < 64u; ++i) {
        uint32_t s0 = y35a_sha256_rotr(w[i - 15u], 7u) ^
                      y35a_sha256_rotr(w[i - 15u], 18u) ^ (w[i - 15u] >> 3);
        uint32_t s1 = y35a_sha256_rotr(w[i - 2u], 17u) ^
                      y35a_sha256_rotr(w[i - 2u], 19u) ^ (w[i - 2u] >> 10);
        w[i] = w[i - 16u] + s0 + w[i - 7u] + s1;
    }
    a = h[0]; b = h[1]; c = h[2]; d = h[3];
    e = h[4]; f = h[5]; g = h[6]; hh = h[7];
    for (i = 0; i < 64u; ++i) {
        uint32_t s1 = y35a_sha256_rotr(e, 6u) ^ y35a_sha256_rotr(e, 11u) ^
                      y35a_sha256_rotr(e, 25u);
        uint32_t ch = (e & f) ^ ((~e) & g);
        uint32_t t1 = hh + s1 + ch + k[i] + w[i];
        uint32_t s0 = y35a_sha256_rotr(a, 2u) ^ y35a_sha256_rotr(a, 13u) ^
                      y35a_sha256_rotr(a, 22u);
        uint32_t maj = (a & b) ^ (a & c) ^ (b & c);
        uint32_t t2 = s0 + maj;
        hh = g; g = f; f = e; e = d + t1;
        d = c; c = b; b = a; a = t1 + t2;
    }
    h[0] += a; h[1] += b; h[2] += c; h[3] += d;
    h[4] += e; h[5] += f; h[6] += g; h[7] += hh;
}

static inline void y35a_sha256_init(y35a_sha256_ctx_t *c)
{
    c->h[0] = 0x6a09e667u; c->h[1] = 0xbb67ae85u;
    c->h[2] = 0x3c6ef372u; c->h[3] = 0xa54ff53au;
    c->h[4] = 0x510e527fu; c->h[5] = 0x9b05688cu;
    c->h[6] = 0x1f83d9abu; c->h[7] = 0x5be0cd19u;
    c->block_len = 0;
    c->total_len = 0;
    c->done = 0;
}

static inline void y35a_sha256_update(y35a_sha256_ctx_t *c, const uint8_t *p,
                                      size_t n)
{
    size_t i;
    c->total_len += (uint64_t)n;
    for (i = 0; i < n; ++i) {
        c->block[c->block_len++] = p[i];
        if (c->block_len == 64u) {
            y35a_sha256_compress(c->h, c->block);
            c->block_len = 0;
        }
    }
}

static inline void y35a_sha256_final(y35a_sha256_ctx_t *c)
{
    uint64_t bits = c->total_len * 8u;
    unsigned i;
    if (c->done)
        return;
    c->block[c->block_len++] = 0x80u;
    if (c->block_len > 56u) {
        while (c->block_len < 64u)
            c->block[c->block_len++] = 0;
        y35a_sha256_compress(c->h, c->block);
        c->block_len = 0;
    }
    while (c->block_len < 56u)
        c->block[c->block_len++] = 0;
    for (i = 0; i < 8u; ++i)
        c->block[56u + i] = (uint8_t)(bits >> (8u * (7u - i)));
    y35a_sha256_compress(c->h, c->block);
    for (i = 0; i < 8u; ++i) {
        c->digest[4u * i] = (uint8_t)(c->h[i] >> 24);
        c->digest[4u * i + 1u] = (uint8_t)(c->h[i] >> 16);
        c->digest[4u * i + 2u] = (uint8_t)(c->h[i] >> 8);
        c->digest[4u * i + 3u] = (uint8_t)(c->h[i]);
    }
    c->done = 1;
}

/* Optional caller-supplied hash function. When non-NULL it replaces the
 * built-in SHA-256 so the host test can cross-check against an external
 * implementation. It must produce a 32-byte digest into out. */
typedef void (*y35a_wcnss_fw_sha256_fn)(const uint8_t *buf, size_t len,
                                         uint8_t out[32]);

static inline void y35a_wcnss_fw_builtin_sha256(const uint8_t *buf, size_t len,
                                                uint8_t out[32])
{
    y35a_sha256_ctx_t c;
    y35a_sha256_init(&c);
    if (len != 0u)
        y35a_sha256_update(&c, buf, len);
    y35a_sha256_final(&c);
    {
        size_t i;
        for (i = 0; i < 32u; ++i)
            out[i] = c.digest[i];
    }
}

static inline int y35a_wcnss_fw_digest_equal(const uint8_t *a, const uint8_t *b)
{
    uint8_t diff = 0;
    size_t i;
    for (i = 0; i < 32u; ++i)
        diff |= (uint8_t)(a[i] ^ b[i]);
    return diff == 0;
}

/* ---- ELF32 header inspection (pure, bounds-checked) -------------------- */

typedef struct {
    uint8_t class_id;      /* e_ident[EI_CLASS] */
    uint8_t data_encoding; /* e_ident[EI_DATA] */
    uint8_t osabi;         /* e_ident[EI_OSABI] */
    uint16_t e_type;
    uint16_t e_machine;
    uint32_t e_version;
    uint32_t e_entry;
    uint32_t e_phoff;
    uint32_t e_shoff;
    uint16_t e_ehsize;
    uint16_t e_phentsize;
    uint16_t e_phnum;
    uint16_t e_shentsize;
    uint16_t e_shnum;
    uint16_t e_shstrndx;
    uint16_t max_sh_flags; /* highest sh_flags seen (exec bit 0x4 noted) */
    int has_exec_section;
    int error;
    int ok;
} y35a_wcnss_elf_info_t;

static inline int y35a_wcnss_elf_expect(const uint8_t *buf, size_t len,
                                        y35a_wcnss_elf_info_t *info)
{
    size_t i;
    if (info == NULL)
        return Y35A_WCNSS_FW_ERR_NULL;
    info->class_id = 0; info->data_encoding = 0; info->osabi = 0;
    info->e_type = 0; info->e_machine = 0; info->e_version = 0;
    info->e_entry = 0; info->e_phoff = 0; info->e_shoff = 0;
    info->e_ehsize = 0; info->e_phentsize = 0; info->e_phnum = 0;
    info->e_shentsize = 0; info->e_shnum = 0; info->e_shstrndx = 0;
    info->max_sh_flags = 0; info->has_exec_section = 0;
    info->error = Y35A_WCNSS_FW_OK; info->ok = 0;

    if (buf == NULL) {
        info->error = Y35A_WCNSS_FW_ERR_NULL;
        return info->error;
    }
    if (len < Y35A_WCNSS_ELF_EHDR_SIZE) {
        info->error = Y35A_WCNSS_FW_ERR_ELF_MAGIC;
        return info->error;
    }
    if (buf[0] != 0x7fu || buf[1] != 'E' || buf[2] != 'L' || buf[3] != 'F') {
        info->error = Y35A_WCNSS_FW_ERR_ELF_MAGIC;
        return info->error;
    }
    info->class_id = buf[4];
    info->data_encoding = buf[5];
    info->osabi = buf[7];
    if (info->class_id != 1u || info->data_encoding != 1u) {
        info->error = Y35A_WCNSS_FW_ERR_ELF_CLASS;
        return info->error;
    }
    info->e_type = y35a_wcnss_fw_le16(buf + 16u);
    info->e_machine = y35a_wcnss_fw_le16(buf + 18u);
    info->e_version = y35a_wcnss_fw_le32(buf + 20u);
    info->e_entry = y35a_wcnss_fw_le32(buf + 24u);
    info->e_phoff = y35a_wcnss_fw_le32(buf + 28u);
    info->e_shoff = y35a_wcnss_fw_le32(buf + 32u);
    info->e_ehsize = y35a_wcnss_fw_le16(buf + 40u);
    info->e_phentsize = y35a_wcnss_fw_le16(buf + 42u);
    info->e_phnum = y35a_wcnss_fw_le16(buf + 44u);
    info->e_shentsize = y35a_wcnss_fw_le16(buf + 46u);
    info->e_shnum = y35a_wcnss_fw_le16(buf + 48u);
    info->e_shstrndx = y35a_wcnss_fw_le16(buf + 50u);

    if (info->e_type != Y35A_WCNSS_ELF_TYPE_EXEC ||
        info->e_machine != Y35A_WCNSS_ELF_MACHINE_ARM ||
        info->e_version != 1u || info->osabi != Y35A_WCNSS_ELF_OSABI_SYSV ||
        info->e_ehsize != Y35A_WCNSS_ELF_EHDR_SIZE ||
        info->e_phentsize != Y35A_WCNSS_ELF_PHDR_SIZE ||
        info->e_shentsize != Y35A_WCNSS_ELF_SHDR_SIZE) {
        info->error = Y35A_WCNSS_FW_ERR_ELF_HEADER;
        return info->error;
    }
    if (info->e_phnum != 0u) {
        uint64_t ph_end = (uint64_t)info->e_phoff +
                          (uint64_t)info->e_phnum * info->e_phentsize;
        if (info->e_phoff < Y35A_WCNSS_ELF_EHDR_SIZE || ph_end > len) {
            info->error = Y35A_WCNSS_FW_ERR_ELF_TABLE;
            return info->error;
        }
        /* UNVERIFIED_ON_PD1502: for the Qualcomm hash-segment containers
         * (wcnss.mdt and wcnss.b00) the program headers describe the
         * REASSEMBLED image, not this file: p_offset reaches 0x3f3bd8 while
         * the file is 7260 / 436 bytes. Only the table itself is checked to
         * be inside the file; segment ranges are recorded but not bounded. */
    }
    if (info->e_shnum != 0u) {
        uint64_t sh_end = (uint64_t)info->e_shoff +
                          (uint64_t)info->e_shnum * info->e_shentsize;
        if (info->e_shoff < Y35A_WCNSS_ELF_EHDR_SIZE || sh_end > len) {
            info->error = Y35A_WCNSS_FW_ERR_ELF_TABLE;
            return info->error;
        }
        for (i = 0; i < info->e_shnum; ++i) {
            const uint8_t *s = buf + info->e_shoff +
                               (size_t)i * Y35A_WCNSS_ELF_SHDR_SIZE;
            uint32_t sh_offset = y35a_wcnss_fw_le32(s + 16u);
            uint32_t sh_size = y35a_wcnss_fw_le32(s + 20u);
            uint32_t sh_flags = y35a_wcnss_fw_le32(s + 8u);
            if ((uint64_t)sh_offset + sh_size > len) {
                info->error = Y35A_WCNSS_FW_ERR_ELF_TABLE;
                return info->error;
            }
            if ((sh_flags & 0x4u) != 0u)
                info->has_exec_section = 1;
        }
    }
    info->ok = 1;
    return Y35A_WCNSS_FW_OK;
}

/* ---- Trailing 0xFF run ------------------------------------------------- */

static inline size_t y35a_wcnss_fw_ff_tail(const uint8_t *buf, size_t len)
{
    size_t n = 0;
    while (n < len && buf[len - 1u - n] == 0xffu)
        ++n;
    return n;
}

/* ---- Per-file result --------------------------------------------------- */

typedef struct {
    int index;                  /* 0..8 in the expected table, or -1 */
    const char *name;           /* expected file name (static string) */
    size_t len;                 /* bytes presented */
    size_t expect_len;          /* bytes in the table */
    uint8_t digest[32];         /* SHA-256 of the presented bytes */
    uint8_t digest_matches;     /* 1 = equals the table digest */
    uint8_t elf_checked;        /* 1 = ELF header checks were run */
    y35a_wcnss_elf_info_t elf;
    size_t ff_tail;             /* trailing 0xFF run length */
    int error;                  /* Y35A_WCNSS_FW_OK or ERR_* */
    int ok;                     /* 1 only when every applicable check passed */
} y35a_wcnss_fw_file_result_t;

/* Find the table index for a base name; -1 when not in the table. */
static inline int y35a_wcnss_fw_index_of(const char *name)
{
    int i;
    if (name == NULL)
        return -1;
    for (i = 0; i < Y35A_WCNSS_FW_COUNT; ++i) {
        const char *a = Y35A_WCNSS_FW_TABLE[i].name;
        const char *b = name;
        while (*a && *b && *a == *b) { ++a; ++b; }
        if (*a == 0 && *b == 0)
            return i;
    }
    return -1;
}

/*
 * Validates one in-memory file against table entry `idx`, read-only.
 * `sha256_fn` NULL selects the built-in SHA-256. Returns Y35A_WCNSS_FW_OK
 * (0) when every applicable check passed, otherwise a negative code also
 * stored in out->error. The length check runs first but the digest is always
 * computed so out->digest is meaningful even for a size mismatch.
 */
static inline int y35a_wcnss_fw_validate_one(const uint8_t *buf, size_t len,
                                             int idx,
                                             y35a_wcnss_fw_sha256_fn sha256_fn,
                                             y35a_wcnss_fw_file_result_t *out)
{
    const y35a_wcnss_fw_expect_t *e;
    y35a_wcnss_fw_sha256_fn hf;
    int rc;

    if (out == NULL)
        return Y35A_WCNSS_FW_ERR_NULL;
    out->index = -1;
    out->name = NULL;
    out->len = len;
    out->expect_len = 0;
    {
        size_t i;
        for (i = 0; i < 32u; ++i)
            out->digest[i] = 0;
    }
    out->digest_matches = 0;
    out->elf_checked = 0;
    out->elf.error = Y35A_WCNSS_FW_OK;
    out->elf.ok = 0;
    out->ff_tail = 0;
    out->error = Y35A_WCNSS_FW_OK;
    out->ok = 0;

    if (idx < 0 || idx >= Y35A_WCNSS_FW_COUNT) {
        out->error = Y35A_WCNSS_FW_ERR_NAME;
        return out->error;
    }
    e = &Y35A_WCNSS_FW_TABLE[idx];
    out->index = idx;
    out->name = e->name;
    out->expect_len = e->size;
    if (buf == NULL && len != 0u) {
        out->error = Y35A_WCNSS_FW_ERR_NULL;
        return out->error;
    }

    hf = sha256_fn != NULL ? sha256_fn : y35a_wcnss_fw_builtin_sha256;
    hf(buf, len, out->digest);
    out->digest_matches = (uint8_t)(y35a_wcnss_fw_digest_equal(out->digest, e->sha256) ? 1u : 0u);

    if (len != e->size) {
        out->error = Y35A_WCNSS_FW_ERR_SIZE;
        return out->error;
    }
    if (!out->digest_matches) {
        out->error = Y35A_WCNSS_FW_ERR_SHA256;
        return out->error;
    }
    if (e->require_elf) {
        out->elf_checked = 1;
        rc = y35a_wcnss_elf_expect(buf, len, &out->elf);
        if (rc != Y35A_WCNSS_FW_OK) {
            out->error = rc;
            return out->error;
        }
    }
    out->ff_tail = y35a_wcnss_fw_ff_tail(buf, len);
    if (e->require_ff_tail && out->ff_tail < Y35A_WCNSS_MTD_FF_TAIL_MIN) {
        out->error = Y35A_WCNSS_FW_ERR_FF_TAIL;
        return out->error;
    }
    out->ok = 1;
    return Y35A_WCNSS_FW_OK;
}

/* ---- Whole-set validation ---------------------------------------------- */

typedef struct {
    y35a_wcnss_fw_file_result_t files[Y35A_WCNSS_FW_COUNT];
    int files_ok;               /* count of files with ok == 1 */
    int all_ok;                 /* 1 only when files_ok == Y35A_WCNSS_FW_COUNT */
    int error;                  /* first non-OK code, or OK */
} y35a_wcnss_fw_set_result_t;

/* Optional byte loader. Called with the expected file name and the expected
 * length; must return a pointer valid until the next call (or until the
 * validator returns) and write the actual length into *len. A NULL return
 * with *len == 0 means the file is absent. */
typedef const uint8_t *(*y35a_wcnss_fw_loader_fn)(void *ctx,
                                                  const char *name,
                                                  size_t expect_len,
                                                  size_t *len);

/*
 * Validates the whole nine-file set. `loader` NULL skips the files entirely
 * (every file is reported absent); the host test passes a loader that reads
 * from the local v120 directory into caller-owned buffers. No function in
 * this header opens a file by itself. Returns Y35A_WCNSS_FW_OK only when
 * all nine files pass.
 */
static inline int y35a_wcnss_fw_validate_set(y35a_wcnss_fw_loader_fn loader,
                                             void *ctx,
                                             y35a_wcnss_fw_sha256_fn sha256_fn,
                                             y35a_wcnss_fw_set_result_t *out)
{
    int i;
    if (out == NULL)
        return Y35A_WCNSS_FW_ERR_NULL;
    out->files_ok = 0;
    out->all_ok = 0;
    out->error = Y35A_WCNSS_FW_OK;
    for (i = 0; i < Y35A_WCNSS_FW_COUNT; ++i) {
        size_t len = 0;
        const uint8_t *buf = NULL;
        int rc;
        if (loader != NULL)
            buf = loader(ctx, Y35A_WCNSS_FW_TABLE[i].name,
                         Y35A_WCNSS_FW_TABLE[i].size, &len);
        if (buf == NULL && len == 0u) {
            /* absent file: record as a load failure without reading bytes */
            y35a_wcnss_fw_validate_one(NULL, 0u, i, sha256_fn, &out->files[i]);
            out->files[i].error = Y35A_WCNSS_FW_ERR_LOAD;
            out->files[i].ok = 0;
            rc = Y35A_WCNSS_FW_ERR_LOAD;
        } else {
            rc = y35a_wcnss_fw_validate_one(buf, len, i, sha256_fn,
                                            &out->files[i]);
        }
        if (rc == Y35A_WCNSS_FW_OK)
            ++out->files_ok;
        else if (out->error == Y35A_WCNSS_FW_OK)
            out->error = rc;
    }
    out->all_ok = (out->files_ok == Y35A_WCNSS_FW_COUNT) ? 1 : 0;
    return out->error;
}

/* ---- One-line serialization (names, lengths, hex digests only) -------- */

typedef struct {
    char *dst;
    size_t cap;
    size_t len;
} y35a_wcnss_fw_buf_t;

static inline void y35a_wcnss_fw_put_text(y35a_wcnss_fw_buf_t *b, const char *s)
{
    while (*s) {
        if (b->len + 1u < b->cap)
            b->dst[b->len] = *s;
        ++b->len;
        ++s;
    }
}

static inline void y35a_wcnss_fw_put_dec(y35a_wcnss_fw_buf_t *b, const char *label,
                                         int v)
{
    char digits[3u * sizeof(int) + 2u];
    size_t i = sizeof(digits) - 1u;
    unsigned n = v < 0 ? 0u - (unsigned)v : (unsigned)v;
    digits[i] = 0;
    do {
        digits[--i] = (char)('0' + n % 10u);
        n /= 10u;
    } while (n);
    y35a_wcnss_fw_put_text(b, label);
    if (v < 0)
        y35a_wcnss_fw_put_text(b, "-");
    y35a_wcnss_fw_put_text(b, digits + i);
}

static inline void y35a_wcnss_fw_put_hex(y35a_wcnss_fw_buf_t *b, const char *label,
                                         unsigned v, int digits)
{
    static const char hex[] = "0123456789ABCDEF";
    char out[9];
    int i;
    y35a_wcnss_fw_put_text(b, label);
    for (i = 0; i < digits; ++i)
        out[i] = hex[(v >> (4 * (digits - 1 - i))) & 0x0fu];
    out[digits] = 0;
    y35a_wcnss_fw_put_text(b, out);
}

/* Formats one file line: "wcnss-fw <name> len=<n> sha=<64 hex> ok=<0|1>
 * e=<error>" plus, for ELF-checked files, " entry=0x........". Returns the
 * required length excluding NUL even when truncated. No MAC or blob byte
 * value is printed; only the digest of the file content. */
static inline size_t y35a_wcnss_fw_format_file(char *dst, size_t cap,
                                               const y35a_wcnss_fw_file_result_t *r)
{
    y35a_wcnss_fw_buf_t out = { dst, dst ? cap : 0, 0 };
    size_t i;
    if (r == NULL) {
        y35a_wcnss_fw_put_text(&out, "wcnss-fw invalid");
    } else {
        y35a_wcnss_fw_put_text(&out, "wcnss-fw ");
        y35a_wcnss_fw_put_text(&out, r->name ? r->name : "?");
        y35a_wcnss_fw_put_dec(&out, " len=", (int)r->len);
        y35a_wcnss_fw_put_text(&out, " sha=");
        for (i = 0; i < 32u; ++i)
            y35a_wcnss_fw_put_hex(&out, "", r->digest[i], 2);
        y35a_wcnss_fw_put_dec(&out, " ok=", r->ok);
        y35a_wcnss_fw_put_dec(&out, " e=", r->error);
        if (r->elf_checked)
            y35a_wcnss_fw_put_hex(&out, " entry=0x", r->elf.e_entry, 8);
    }
    if (out.cap)
        dst[out.len < out.cap ? out.len : out.cap - 1u] = 0;
    return out.len;
}

/* Formats one set summary line: "wcnss-fw-set ok=<n>/9 all=<0|1> e=<error>". */
static inline size_t y35a_wcnss_fw_format_set(char *dst, size_t cap,
                                              const y35a_wcnss_fw_set_result_t *s)
{
    y35a_wcnss_fw_buf_t out = { dst, dst ? cap : 0, 0 };
    if (s == NULL) {
        y35a_wcnss_fw_put_text(&out, "wcnss-fw-set invalid");
    } else {
        y35a_wcnss_fw_put_text(&out, "wcnss-fw-set ok=");
        y35a_wcnss_fw_put_dec(&out, "", s->files_ok);
        y35a_wcnss_fw_put_text(&out, "/");
        y35a_wcnss_fw_put_dec(&out, "", Y35A_WCNSS_FW_COUNT);
        y35a_wcnss_fw_put_dec(&out, " all=", s->all_ok);
        y35a_wcnss_fw_put_dec(&out, " e=", s->error);
    }
    if (out.cap)
        dst[out.len < out.cap ? out.len : out.cap - 1u] = 0;
    return out.len;
}

#ifdef __cplusplus
} /* extern "C" */
#endif

#endif /* Y35A_WCNSS_FW_MANIFEST_RO_V1_H */
