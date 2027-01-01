/* SPDX-License-Identifier: BSD-2-Clause-Patent */
#ifndef Y35A_SDCC_CACHE_RW_JAIL_V1_H
#define Y35A_SDCC_CACHE_RW_JAIL_V1_H

#include <stddef.h>
#include <stdint.h>
#include <string.h>
#ifdef KERNEL
#include <sys/errno.h>
#else
#include <errno.h>
#endif

/* Physical eMMC user-area sectors, inclusive. */
#define Y35A_SDCC_CACHE_FIRST_LBA 6946816ULL
#define Y35A_SDCC_CACHE_LAST_LBA  7254015ULL
#define Y35A_SDCC_CACHE_SECTOR_BYTES 512ULL
#define Y35A_SDCC_CACHE_SECTORS (Y35A_SDCC_CACHE_LAST_LBA - Y35A_SDCC_CACHE_FIRST_LBA + 1ULL)
#define Y35A_SDCC_CACHE_BYTES (Y35A_SDCC_CACHE_SECTORS * Y35A_SDCC_CACHE_SECTOR_BYTES)
#if Y35A_SDCC_CACHE_SECTORS != 307200ULL || Y35A_SDCC_CACHE_BYTES != 157286400ULL
#error "Unexpected Y35A cache extent"
#endif

/* Build a fresh snapshot under the controller lock from the verified GPT pair.
 * A zero-initialized snapshot denies every write. Never take it from the I/O request. */
typedef struct y35a_sdcc_cache_target {
    uint64_t y35a_cache_rw;
    uint64_t first_lba;
    uint64_t last_lba;
    uint8_t partition_guid[16]; /* UniquePartitionGUID at GPT entry offset 16 */
    unsigned gpt_verified;
} y35a_sdcc_cache_target;

/* Match one literal word in the bounded, NUL-padded ARM CommandLine field.
 * Reject conflicting keys, truncation, quoting and hidden suffixes. */
static inline unsigned y35a_sdcc_cache_rw_requested(const char *line, size_t size)
{
    static const char key[] = "y35a_cache_rw";
    static const char enable[] = "y35a_cache_rw=1";
    size_t pos = 0;
    unsigned seen = 0;
    if (!line || !size || size > 256) return 0;
    while (pos < size && line[pos]) {
        if (line[pos] == ' ') {
            ++pos;
            continue;
        }
        const size_t start = pos;
        while (pos < size && line[pos] && line[pos] != ' ') {
            const unsigned char c = (unsigned char)line[pos++];
            if (c < 0x21 || c > 0x7e || c == '"' || c == '\'' || c == '\\') return 0;
        }
        const size_t length = pos - start;
        if (length >= sizeof(key) - 1 && !memcmp(line + start, key, sizeof(key) - 1)) {
            if (seen || length != sizeof(enable) - 1 || memcmp(line + start, enable, length))
                return 0;
            seen = 1;
        }
    }
    if (pos == size) return 0;
    while (pos < size) {
        if (line[pos++] != 0) return 0;
    }
    return seen;
}

/* Case-folded substring test over the bounded CommandLine slice. */
static inline int y35a_sdcc_cache_ci_find(const char *line, size_t end,
                                          const char *key, size_t key_len)
{
    for (size_t i = 0; i + key_len <= end; ++i) {
        size_t k = 0;
        while (k < key_len) {
            unsigned char a = (unsigned char)line[i + k];
            const unsigned char b = (unsigned char)key[k];
            if (a >= 'A' && a <= 'Z') a = (unsigned char)(a + ('a' - 'A'));
            if (a != b) break;
            ++k;
        }
        if (k == key_len) return 1;
    }
    return 0;
}

/* Any Stage-1 trial token anywhere on the bounded ARM CommandLine forbids the
 * v2 mount, whatever the ADT cache-grant property says. Malformed, quoted,
 * unterminated or out-of-range input counts as a trial request, so this gate
 * never admits a line the grant parser would reject. */
static inline int y35a_sdcc_cache_trial_line(const char *line, size_t size)
{
    static const char sdccw[] = "sdccw";
    static const char trial[] = "y35a_cache_trial";
    static const char mode[] = "y35a_cache_mode";
    static const char restore[] = "y35a_cache_restore";
    size_t end = 0;
    if (!line || !size || size > 256) return 1;
    while (end < size && line[end]) {
        const unsigned char c = (unsigned char)line[end];
        if (c != ' ' && (c < 0x21 || c > 0x7e || c == '"' || c == '\'' || c == '\\'))
            return 1;
        ++end;
    }
    if (end == size) return 1;          /* no terminator: not a bounded C string */
    for (size_t i = end + 1; i < size; ++i) {
        if (line[i]) return 1;          /* hidden suffix after the terminator */
    }
    return y35a_sdcc_cache_ci_find(line, end, sdccw, sizeof(sdccw) - 1) ||
           y35a_sdcc_cache_ci_find(line, end, trial, sizeof(trial) - 1) ||
           y35a_sdcc_cache_ci_find(line, end, mode, sizeof(mode) - 1) ||
           y35a_sdcc_cache_ci_find(line, end, restore, sizeof(restore) - 1);
}

/* Check the entire physical request BEFORE splitting it or narrowing for SDHCI.
 * Zero admits the request to the transport. Every policy refusal is EROFS. */
static inline int y35a_sdcc_cache_check_lba(const y35a_sdcc_cache_target *target,
                                            uint64_t lba, uint64_t sectors, uint64_t bytes)
{
    /* FFA09AF4-1E61-61AE-EC82-31BC1A3C7DA3 in GPT wire order. */
    static const uint8_t guid[16] = {
        0xf4, 0x9a, 0xa0, 0xff, 0x61, 0x1e, 0xae, 0x61,
        0xec, 0x82, 0x31, 0xbc, 0x1a, 0x3c, 0x7d, 0xa3
    };
    if (!target || target->y35a_cache_rw != 1 || target->gpt_verified != 1 ||
        target->first_lba != Y35A_SDCC_CACHE_FIRST_LBA ||
        target->last_lba != Y35A_SDCC_CACHE_LAST_LBA ||
        memcmp(target->partition_guid, guid, sizeof(guid))) return EROFS;

    /* Subtract only after checking both endpoints. The product is then at most 150 MiB. */
    if (lba < Y35A_SDCC_CACHE_FIRST_LBA || lba > Y35A_SDCC_CACHE_LAST_LBA ||
        !sectors || sectors > Y35A_SDCC_CACHE_LAST_LBA - lba + 1) return EROFS;
    return bytes == sectors * Y35A_SDCC_CACHE_SECTOR_BYTES ? 0 : EROFS;
}

/* Absolute byte address. Reject partial sectors instead of rounding either end. */
static inline int y35a_sdcc_cache_check_bytes(const y35a_sdcc_cache_target *target,
                                              uint64_t offset, uint64_t bytes)
{
    if (offset % Y35A_SDCC_CACHE_SECTOR_BYTES || bytes % Y35A_SDCC_CACHE_SECTOR_BYTES)
        return EROFS;
    return y35a_sdcc_cache_check_lba(target, offset / Y35A_SDCC_CACHE_SECTOR_BYTES,
                                    bytes / Y35A_SDCC_CACHE_SECTOR_BYTES, bytes);
}

/* Cache child sector zero maps to the pinned first LBA. Only return a checked address. */
static inline int y35a_sdcc_cache_map_child(const y35a_sdcc_cache_target *target,
                                            uint64_t block, uint64_t sectors, uint64_t bytes,
                                            uint64_t *physical_lba)
{
    if (!physical_lba) return EROFS;
    *physical_lba = 0;
    if (block >= Y35A_SDCC_CACHE_SECTORS) return EROFS;
    const uint64_t lba = Y35A_SDCC_CACHE_FIRST_LBA + block;
    if (y35a_sdcc_cache_check_lba(target, lba, sectors, bytes)) return EROFS;
    *physical_lba = lba;
    return 0;
}

#if defined(Y35A_SDCC_CACHE_JAIL_SELFTEST) && !defined(KERNEL)
#include <stdio.h>

/* Compile this header as a host translation unit with the self-test flag. */
static unsigned checks, failures;
static void expect_result(int line, int actual, int expected)
{
    ++checks;
    if (actual != expected) {
        ++failures;
        fprintf(stderr, "line %d: got %d, expected %d\n", line, actual, expected);
    }
}
#define EXPECT(expr, expected) expect_result(__LINE__, (expr), (expected))

int main(void)
{
    const char command[256] = "-v y35a_cache_rw=1 debug=1";
    const char hidden[] = "y35a_cache_rw=1\0x";
    const char *bad[] = {"", "y35a_cache_rw=0", "y35a_cache_rw=2", "y35a_cache_rw=01",
                         "y35a_cache_rw=1x", "other=y35a_cache_rw=1", "'y35a_cache_rw=1'",
                         "y35a_cache_rw=1 y35a_cache_rw=0", "y35a_cache_rw=1 y35a_cache_rw=1"};
    for (size_t i = 0; i < sizeof(bad) / sizeof(bad[0]); ++i)
        EXPECT(y35a_sdcc_cache_rw_requested(bad[i], strlen(bad[i]) + 1), 0);
    EXPECT(y35a_sdcc_cache_rw_requested(NULL, 0), 0);
    EXPECT(y35a_sdcc_cache_rw_requested(hidden, sizeof(hidden)), 0);
    EXPECT(y35a_sdcc_cache_rw_requested("y35a_cache_rw=1", sizeof("y35a_cache_rw=1") - 1), 0);

    /* Stage-1 trial words forbid the v2 mount, in any case and any position. */
    EXPECT(y35a_sdcc_cache_trial_line(NULL, 0), 1);
    EXPECT(y35a_sdcc_cache_trial_line(command, sizeof(command)), 0);
    EXPECT(y35a_sdcc_cache_trial_line("-v y35a_cache_rw=1 debug=1",
                                     sizeof("-v y35a_cache_rw=1 debug=1")), 0);
    EXPECT(y35a_sdcc_cache_trial_line("-v y35a_cache_rw=1 debug=1", 26), 1);
    EXPECT(y35a_sdcc_cache_trial_line(
        "y35a_cache_rw=1 sdccw=1 y35a_cache_trial=1 y35a_cache_mode=write",
        sizeof("y35a_cache_rw=1 sdccw=1 y35a_cache_trial=1 y35a_cache_mode=write")), 1);
    EXPECT(y35a_sdcc_cache_trial_line("sdccw=1", sizeof("sdccw=1")), 1);
    EXPECT(y35a_sdcc_cache_trial_line("SDCCW=1", sizeof("SDCCW=1")), 1);
    EXPECT(y35a_sdcc_cache_trial_line("y35a_cache_trial=1", sizeof("y35a_cache_trial=1")), 1);
    EXPECT(y35a_sdcc_cache_trial_line("y35a_cache_mode=write", sizeof("y35a_cache_mode=write")), 1);
    EXPECT(y35a_sdcc_cache_trial_line("y35a_cache_restore=1", sizeof("y35a_cache_restore=1")), 1);
    EXPECT(y35a_sdcc_cache_trial_line("other=y35a_cache_trial=1", sizeof("other=y35a_cache_trial=1")), 1);
    EXPECT(y35a_sdcc_cache_trial_line("y35a_cache_trial", sizeof("y35a_cache_trial") - 1), 1);
    EXPECT(y35a_sdcc_cache_trial_line("y35a_cache_rw=1 \"sdccw\"", sizeof("y35a_cache_rw=1 \"sdccw\"")), 1);
    EXPECT(y35a_sdcc_cache_trial_line(hidden, sizeof(hidden)), 1);

    /* goal5-real-efff9d92-gpt.json, partitionGuid and inclusive endpoints. */
    y35a_sdcc_cache_target t = {
        0, 6946816, 7254015,
        {0xf4, 0x9a, 0xa0, 0xff, 0x61, 0x1e, 0xae, 0x61,
         0xec, 0x82, 0x31, 0xbc, 0x1a, 0x3c, 0x7d, 0xa3}, 1
    };
    EXPECT(y35a_sdcc_cache_check_lba(NULL, 6946816, 1, 512), EROFS);
    EXPECT(y35a_sdcc_cache_check_lba(&t, 6946816, 1, 512), EROFS);
    t.y35a_cache_rw = 2;
    EXPECT(y35a_sdcc_cache_check_lba(&t, 6946816, 1, 512), EROFS);
    t.y35a_cache_rw = y35a_sdcc_cache_rw_requested(command, sizeof(command));
    EXPECT(y35a_sdcc_cache_check_lba(&t, 6946815, 1, 512), EROFS);
    EXPECT(y35a_sdcc_cache_check_lba(&t, 7254016, 1, 512), EROFS);
    EXPECT(y35a_sdcc_cache_check_lba(&t, 6946815, 2, 1024), EROFS);
    EXPECT(y35a_sdcc_cache_check_lba(&t, 7254015, 2, 1024), EROFS);
    EXPECT(y35a_sdcc_cache_check_lba(&t, 6946816, 0, 0), EROFS);
    EXPECT(y35a_sdcc_cache_check_lba(&t, 6946816, 8, 4095), EROFS);
    EXPECT(y35a_sdcc_cache_check_lba(&t, UINT64_MAX, 2, 1024), EROFS);
    EXPECT(y35a_sdcc_cache_check_lba(&t, 6946816, UINT64_MAX, 512), EROFS);
    EXPECT(y35a_sdcc_cache_check_lba(&t, 6946816, (1ULL << 55) + 1, 512), EROFS);
    EXPECT(y35a_sdcc_cache_check_bytes(&t, 3556769791ULL, 512), EROFS);
    EXPECT(y35a_sdcc_cache_check_bytes(&t, 3556769792ULL, 157286401), EROFS);
    EXPECT(y35a_sdcc_cache_check_bytes(&t, 3714055680ULL, 1024), EROFS);
    EXPECT(y35a_sdcc_cache_check_bytes(&t, 3556769792ULL, UINT64_MAX - 511), EROFS);
    EXPECT(y35a_sdcc_cache_check_bytes(&t, UINT64_MAX - 511, 1024), EROFS);
    for (size_t i = 0; i < sizeof(t.partition_guid); ++i) {
        t.partition_guid[i] ^= 1;
        EXPECT(y35a_sdcc_cache_check_lba(&t, 6946816, 1, 512), EROFS);
        t.partition_guid[i] ^= 1;
    }
    t.gpt_verified = 0;
    EXPECT(y35a_sdcc_cache_check_lba(&t, 6946816, 1, 512), EROFS);
    t.gpt_verified = 1;
    ++t.last_lba;
    EXPECT(y35a_sdcc_cache_check_lba(&t, 6946816, 1, 512), EROFS);
    --t.last_lba;
    --t.first_lba;
    EXPECT(y35a_sdcc_cache_check_lba(&t, 6946816, 1, 512), EROFS);
    ++t.first_lba;
    EXPECT(y35a_sdcc_cache_check_lba(&t, 6946816, 1, 512), 0);
    EXPECT(y35a_sdcc_cache_check_lba(&t, 7000000, 8, 4096), 0);
    EXPECT(y35a_sdcc_cache_check_lba(&t, 7254015, 1, 512), 0);
    EXPECT(y35a_sdcc_cache_check_bytes(&t, 3556769792ULL, 157286400), 0);
    uint64_t physical = 0;
    EXPECT(y35a_sdcc_cache_map_child(&t, 307199, 1, 512, &physical), 0);
    EXPECT(physical == 7254015, 1);
    EXPECT(y35a_sdcc_cache_map_child(&t, 307199, 2, 1024, &physical), EROFS);
    EXPECT(physical == 0, 1);
    EXPECT(y35a_sdcc_cache_map_child(&t, UINT64_MAX, 1, 512, &physical), EROFS);
    printf("%u checks, %u failures, EROFS=%d\n", checks, failures, EROFS);
    return failures ? 1 : 0;
}
#undef EXPECT
#endif
#endif /* Y35A_SDCC_CACHE_RW_JAIL_V1_H */
