/*
 * y35a_sd_card_gpt_fat32_ro_v1.h
 *
 * Strictly READ-ONLY stage-3 core for the Y35A TF/microSD card path (SDHC2):
 *   - a streaming walk of the GPT partition entry array (LBA2..) that checks
 *     the array CRC-32 against the header's partition_entry_array_crc32,
 *     validates every in-use partition's boundaries, and detects pairwise
 *     overlap between in-use partitions;
 *   - a FAT32 BPB parser for the first sector of a partition (boot sector):
 *     0x55AA signature, 512-byte sectors, power-of-two sectors per cluster,
 *     reserved / FAT count / total sectors / root cluster sanity, safe volume
 *     label extraction, data_start_lba and cluster -> LBA conversion with
 *     overflow checks.
 *
 * Pure C11 / C++17. Built on y35a_sd_card_mbr_ro_v1.h and reusing its single
 * read-only callback type (y35a_sd_read_block512_fn). No STL, no dynamic
 * allocation, no mutable global state, no register access, no card command
 * and no device output path of any kind. Partition entries are kept in a
 * fixed-size stack/struct slot array; nothing is ever allocated.
 *
 * The only function that touches the medium is y35a_sd_gpt_fat32_probe(),
 * which reads:
 *   LBA0            MBR (via y35a_sd_card_parse from the v1 header)
 *   LBA1            GPT header (via y35a_sd_card_parse from the v1 header)
 *   LBA2..          the partition entry array, streamed one sector at a time
 *   part.lba_start  the first sector of the chosen partition (FAT32 BPB)
 * and never requests any other LBA.
 *
 * What the streaming walk checks:
 *   - header.entry_size is a multiple of 8 and lies in 128..max(header_size,
 *     128), so every field up to the partition name is inside the entry;
 *   - header.num_entries <= Y35A_GPT_MAX_ENTRIES (v1 header bound); the slot
 *     cap Y35A_GPTF32_MAX_ENTRIES limits storage only, not the walk;
 *   - the array [entry_lba, entry_lba + ceil(num_entries * entry_size / 512))
 *     lies inside [2, first_usable_lba) and, when the medium size is known,
 *     inside the medium, without 64-bit overflow;
 *   - CRC-32 over all num_entries * entry_size bytes (trailing padding bytes
 *     of the last sector excluded) equals header.entries_crc32;
 *   - per in-use entry (type GUID not all zero): first_lba >=
 *     first_usable_lba, last_lba <= last_usable_lba, first_lba <= last_lba,
 *     and when the medium size is known last_lba < total_sectors;
 *   - every pair of in-use entries is disjoint (inclusive ranges).
 *   Up to Y35A_GPTF32_MAX_ENTRIES entries are recorded in the output; the
 *   walk itself covers every entry the header declares.
 *
 * FAT32 BPB policy limits (sanity bounds, not spec values):
 *   bytes_per_sector 512, sectors_per_cluster 1..128, reserved_sectors
 *   1..65535, num_fats 1 or 2, root_entry_count 0, fsinfo 0 or 1,
 *   backup_boot 0 or 1..6, total_sectors 1..2^32-1 (FAT32 does not use the
 *   16-bit field; it must be 0), root_cluster in [2, data_clusters + 1],
 *   data_clusters = fat_sectors * 128 (more than 65525).
 */
#ifndef Y35A_SD_CARD_GPT_FAT32_RO_V1_H
#define Y35A_SD_CARD_GPT_FAT32_RO_V1_H

#include <stdint.h>

#include "y35a_sd_card_mbr_ro_v1.h"

#if defined(__GNUC__) || defined(__clang__)
#define Y35A_GPTF32_API static inline __attribute__((unused))
#else
#define Y35A_GPTF32_API static inline
#endif

#ifdef __cplusplus
extern "C" {
#endif

/* ---- Policy limits ------------------------------------------------------ */

#define Y35A_GPTF32_MAX_ENTRIES 128u
#define Y35A_GPTF32_MAX_FATS 2u

/* ---- GPT entry offsets (UEFI spec 2.8+, 5.3.3) -------------------------- */

#define Y35A_GPT_ENTRY_TYPE_GUID_OFFSET 0u
#define Y35A_GPT_ENTRY_PART_GUID_OFFSET 16u
#define Y35A_GPT_ENTRY_FIRST_LBA_OFFSET 32u
#define Y35A_GPT_ENTRY_LAST_LBA_OFFSET 40u
#define Y35A_GPT_ENTRY_ATTR_OFFSET 48u
#define Y35A_GPT_ENTRY_NAME_OFFSET 56u
#define Y35A_GPT_ENTRY_NAME_MAX 36u       /* UTF-16 code units */

/* ---- FAT32 BPB offsets -------------------------------------------------- */

#define Y35A_FAT32_BPB_JUMP_OFFSET 0u
#define Y35A_FAT32_BPB_OEM_OFFSET 3u
#define Y35A_FAT32_BPB_BYTES_PER_SECTOR_OFFSET 11u
#define Y35A_FAT32_BPB_SECTORS_PER_CLUSTER_OFFSET 13u
#define Y35A_FAT32_BPB_RESERVED_OFFSET 14u
#define Y35A_FAT32_BPB_NUM_FATS_OFFSET 16u
#define Y35A_FAT32_BPB_ROOT_ENTRIES_OFFSET 17u
#define Y35A_FAT32_BPB_TOTAL16_OFFSET 19u
#define Y35A_FAT32_BPB_MEDIA_OFFSET 21u
#define Y35A_FAT32_BPB_FAT_SIZE16_OFFSET 22u
#define Y35A_FAT32_BPB_SECTORS_PER_TRACK_OFFSET 24u
#define Y35A_FAT32_BPB_NUM_HEADS_OFFSET 26u
#define Y35A_FAT32_BPB_HIDDEN_OFFSET 28u
#define Y35A_FAT32_BPB_TOTAL32_OFFSET 32u
#define Y35A_FAT32_BPB_FAT_SIZE32_OFFSET 36u
#define Y35A_FAT32_BPB_EXT_FLAGS_OFFSET 40u
#define Y35A_FAT32_BPB_FS_VERSION_OFFSET 42u
#define Y35A_FAT32_BPB_ROOT_CLUSTER_OFFSET 44u
#define Y35A_FAT32_BPB_FSINFO_OFFSET 48u
#define Y35A_FAT32_BPB_BACKUP_BOOT_OFFSET 50u
#define Y35A_FAT32_BPB_LABEL_OFFSET 71u
#define Y35A_FAT32_BPB_FS_TYPE_OFFSET 82u
#define Y35A_FAT32_BPB_SIGNATURE_OFFSET 510u
#define Y35A_FAT32_BPB_MIN_SIZE 90u
#define Y35A_FAT32_BYTES_PER_SECTOR 512u
#define Y35A_FAT32_MAX_SECTORS_PER_CLUSTER 128u
#define Y35A_FAT32_ROOT_CLUSTER_MIN 2u
#define Y35A_FAT32_FATS_PER_SECTOR 128u
#define Y35A_FAT32_MIN_DATA_CLUSTERS 65525u
#define Y35A_FAT32_LABEL_LEN 11u
#define Y35A_FAT32_MAX_CLUSTER_INDEX 0x0FFFFFF5u

/* ---- Return codes ------------------------------------------------------- */

#define Y35A_GPTF32_OK 0
#define Y35A_GPTF32_WARN_PARTITION 1
#define Y35A_GPTF32_ERR_ARGS (-101)
#define Y35A_GPTF32_ERR_ENTRY_AREA (-102)
#define Y35A_GPTF32_ERR_ENTRY_READ (-103)
#define Y35A_GPTF32_ERR_ENTRY_CRC32 (-104)
#define Y35A_GPTF32_ERR_PARTITION_RANGE (-105)
#define Y35A_GPTF32_ERR_PARTITION_OVERLAP (-106)
#define Y35A_GPTF32_ERR_BPB_READ (-107)
#define Y35A_GPTF32_ERR_BPB_SIGNATURE (-108)
#define Y35A_GPTF32_ERR_BPB_GEOMETRY (-109)
#define Y35A_GPTF32_ERR_BPB_SECTORS (-110)
#define Y35A_GPTF32_ERR_BPB_ROOT_CLUSTER (-111)
#define Y35A_GPTF32_ERR_BPB_FAT32 (-112)

/* ---- Status bits -------------------------------------------------------- */

#define Y35A_GPTF32_ST_BAD_ARGS 0x00000001u
#define Y35A_GPTF32_ST_ENTRY_AREA_BAD 0x00000002u
#define Y35A_GPTF32_ST_ENTRY_READ_FAILED 0x00000004u
#define Y35A_GPTF32_ST_ENTRY_CRC32_OK 0x00000008u
#define Y35A_GPTF32_ST_ENTRY_CRC32_BAD 0x00000010u
#define Y35A_GPTF32_ST_PARTITION_RANGE_BAD 0x00000020u
#define Y35A_GPTF32_ST_PARTITION_OVERLAP 0x00000040u
#define Y35A_GPTF32_ST_ENTRIES_VALID 0x00000080u
#define Y35A_GPTF32_ST_BPB_READ_FAILED 0x00000100u
#define Y35A_GPTF32_ST_BPB_SIGNATURE_OK 0x00000200u
#define Y35A_GPTF32_ST_BPB_SIGNATURE_BAD 0x00000400u
#define Y35A_GPTF32_ST_BPB_VALID 0x00000800u
#define Y35A_GPTF32_ST_BPB_OVERFLOW 0x00001000u
#define Y35A_GPTF32_ST_BPB_GEOMETRY_BAD 0x00002000u
#define Y35A_GPTF32_ST_BPB_SECTORS_BAD 0x00004000u
#define Y35A_GPTF32_ST_BPB_ROOT_CLUSTER_BAD 0x00008000u
#define Y35A_GPTF32_ST_BPB_FAT32_BAD 0x00010000u
#define Y35A_GPTF32_ST_LABEL_TRUNCATED 0x00020000u
#define Y35A_GPTF32_ST_PARTITION_LBA_OVERFLOW 0x00040000u
#define Y35A_GPTF32_ST_ENTRIES_TRUNCATED 0x00080000u

/* ---- Data structures ---------------------------------------------------- */

typedef struct {
    uint8_t type_guid[16];
    uint8_t part_guid[16];
    uint64_t first_lba;      /* inclusive */
    uint64_t last_lba;       /* inclusive; valid when present && !range_bad */
    uint64_t attributes;
    uint16_t name_utf16[Y35A_GPT_ENTRY_NAME_MAX]; /* host byte order */
    uint32_t index;          /* entry position in the array */
    int present;             /* type GUID not all zero */
    int is_basic_data;       /* type GUID EBD0A0A2-B9E5-4433-87C0-68B6B72699C7 */
    int is_range_bad;        /* in use and outside the usable area */
    int is_overlap;          /* in use and overlapping another in-use entry */
} y35a_gpt_partition_t;

typedef struct {
    uint32_t entry_size;
    uint32_t entry_stride_blocks;   /* entry_size / 512 */
    uint32_t entry_offset_in_block; /* entry_size % 512 */
    uint64_t entry_blocks;          /* sectors holding the array */
    uint64_t entry_bytes;           /* num_entries * entry_size */
    uint32_t computed_crc32;
    uint32_t expected_crc32;
    uint32_t num_entries;           /* every entry declared by the header */
    uint32_t present_count;         /* entries with type GUID != 0 */
    uint32_t stored_count;          /* entries kept in parts[] */
    int stored_truncated;           /* present_count > stored_count */
    int blocks_read;
    int crc_checked;
    int crc_ok;
    int has_range_bad;
    int has_overlap;
    int range_bad_index;            /* first offending entry, or -1 */
    int overlap_a;                  /* first pair (a < b), or -1 */
    int overlap_b;
    y35a_gpt_partition_t parts[Y35A_GPTF32_MAX_ENTRIES];
} y35a_gpt_entries_t;

typedef struct {
    int header_valid;   /* every check passed */
    uint32_t bytes_per_sector;
    uint32_t sectors_per_cluster;
    uint32_t reserved_sectors;
    uint32_t num_fats;
    uint32_t root_entry_count;
    uint32_t total_sectors;
    uint32_t fat_size_sectors;
    uint32_t ext_flags;
    uint32_t fs_version;
    uint32_t root_cluster;
    uint32_t fsinfo_sector;
    uint32_t backup_boot_sector;
    uint32_t first_fat_lba;   /* partition relative */
    uint32_t data_start_lba;  /* partition relative; valid when header_valid */
    uint32_t cluster_count;   /* data clusters; valid when header_valid */
    uint8_t label_raw[Y35A_FAT32_LABEL_LEN]; /* bytes 71..81, verbatim */
    char label[Y35A_FAT32_LABEL_LEN + 1u];   /* extracted, NUL terminated */
    int label_len;
    int label_truncated;     /* a printable run exceeded 11 characters */
} y35a_fat32_bpb_t;

typedef struct {
    int entries_valid;
    int bpb_valid;
    int partition_index;    /* index into entries.parts, or -1 */
    uint32_t partition_lba; /* absolute LBA of the partition, 0 when none */
    y35a_sd_card_info_t card;   /* v1 MBR + GPT header result */
    y35a_gpt_entries_t entries;
    y35a_fat32_bpb_t bpb;
    uint32_t flags;         /* Y35A_GPTF32_ST_* */
} y35a_sd_gpt_fat32_info_t;

/* ---- Small helpers ------------------------------------------------------ */

Y35A_GPTF32_API int y35a_gptf32_is_power_of_two(uint32_t v)
{
    return (v != 0u && (v & (v - 1u)) == 0u) ? 1 : 0;
}

Y35A_GPTF32_API int y35a_gptf32_guid_is_zero(const uint8_t g[16])
{
    uint32_t i;

    for (i = 0u; i < 16u; ++i) {
        if (g[i] != 0u) {
            return 0;
        }
    }
    return 1;
}

/* 64-bit product with overflow detection: returns 0 on overflow. */
Y35A_GPTF32_API int y35a_gptf32_mul_u64(uint64_t a, uint64_t b, uint64_t *out)
{
    if (out == 0) {
        return 0;
    }
    if (a != 0u && b > UINT64_MAX / a) {
        return 0;
    }
    *out = a * b;
    return 1;
}

/* Do two inclusive ranges [a0, a1] and [b0, b1] share at least one LBA? */
Y35A_GPTF32_API int y35a_gptf32_ranges_overlap(uint64_t a0, uint64_t a1,
                                             uint64_t b0, uint64_t b1)
{
    if (a1 < b0 || b1 < a0) {
        return 0;
    }
    return 1;
}

/* ---- GPT partition entries ---------------------------------------------- */

Y35A_GPTF32_API void y35a_gpt_entries_clear(y35a_gpt_entries_t *e)
{
    uint32_t i;
    uint32_t j;

    if (e == 0) {
        return;
    }
    e->entry_size = 0u;
    e->entry_stride_blocks = 0u;
    e->entry_offset_in_block = 0u;
    e->entry_blocks = 0u;
    e->entry_bytes = 0u;
    e->computed_crc32 = 0u;
    e->expected_crc32 = 0u;
    e->num_entries = 0u;
    e->present_count = 0u;
    e->stored_count = 0u;
    e->stored_truncated = 0;
    e->blocks_read = 0;
    e->crc_checked = 0;
    e->crc_ok = 0;
    e->has_range_bad = 0;
    e->has_overlap = 0;
    e->range_bad_index = -1;
    e->overlap_a = -1;
    e->overlap_b = -1;
    for (i = 0u; i < Y35A_GPTF32_MAX_ENTRIES; ++i) {
        y35a_gpt_partition_t *p = &e->parts[i];
        for (j = 0u; j < 16u; ++j) {
            p->type_guid[j] = 0u;
            p->part_guid[j] = 0u;
        }
        for (j = 0u; j < Y35A_GPT_ENTRY_NAME_MAX; ++j) {
            p->name_utf16[j] = 0u;
        }
        p->first_lba = 0u;
        p->last_lba = 0u;
        p->attributes = 0u;
        p->index = 0u;
        p->present = 0;
        p->is_basic_data = 0;
        p->is_range_bad = 0;
        p->is_overlap = 0;
    }
}

/*
 * Static validation of a header's partition entry array layout, without
 * reading anything. Returns Y35A_GPTF32_OK or Y35A_GPTF32_ERR_ENTRY_AREA.
 * On success out->entry_blocks / entry_bytes / entry_stride_blocks /
 * entry_offset_in_block / num_entries / expected_crc32 are set.
 */
Y35A_GPTF32_API int y35a_gpt_entries_layout(const y35a_sd_gpt_header_t *hdr,
                                          uint64_t total_sectors,
                                          y35a_gpt_entries_t *out)
{
    uint64_t entry_bytes = 0u;
    uint64_t entry_blocks = 0u;
    uint64_t entry_end;
    uint32_t size_limit;

    if (hdr == 0 || out == 0) {
        return Y35A_GPTF32_ERR_ARGS;
    }
    y35a_gpt_entries_clear(out);
    out->entry_size = hdr->entry_size;
    out->expected_crc32 = hdr->entries_crc32;
    if (hdr->num_entries == 0u ||
        hdr->num_entries > Y35A_GPT_MAX_ENTRIES ||
        hdr->entry_size < Y35A_GPT_MIN_ENTRY_SIZE ||
        hdr->entry_size > Y35A_GPT_MAX_ENTRY_SIZE ||
        (hdr->entry_size % 8u) != 0u ||
        hdr->entry_lba < 2u) {
        return Y35A_GPTF32_ERR_ENTRY_AREA;
    }
    size_limit = (hdr->header_size > Y35A_GPT_MIN_ENTRY_SIZE) ?
                 hdr->header_size : Y35A_GPT_MIN_ENTRY_SIZE;
    if (hdr->entry_size > size_limit) {
        return Y35A_GPTF32_ERR_ENTRY_AREA;
    }
    if (y35a_gptf32_mul_u64((uint64_t)hdr->num_entries,
                            (uint64_t)hdr->entry_size, &entry_bytes) == 0) {
        return Y35A_GPTF32_ERR_ENTRY_AREA;
    }
    if (entry_bytes > UINT64_MAX - (Y35A_SD_BLOCK_SIZE - 1u)) {
        return Y35A_GPTF32_ERR_ENTRY_AREA;
    }
    entry_blocks = (entry_bytes + (Y35A_SD_BLOCK_SIZE - 1u)) / Y35A_SD_BLOCK_SIZE;
    if (hdr->entry_lba > UINT64_MAX - entry_blocks) {
        return Y35A_GPTF32_ERR_ENTRY_AREA;
    }
    entry_end = hdr->entry_lba + entry_blocks;
    if (entry_end > hdr->first_usable_lba) {
        return Y35A_GPTF32_ERR_ENTRY_AREA;
    }
    if (total_sectors != 0u && entry_end > total_sectors) {
        return Y35A_GPTF32_ERR_ENTRY_AREA;
    }
    out->entry_blocks = entry_blocks;
    out->entry_bytes = entry_bytes;
    out->entry_stride_blocks = hdr->entry_size / Y35A_SD_BLOCK_SIZE;
    out->entry_offset_in_block = hdr->entry_size % Y35A_SD_BLOCK_SIZE;
    out->num_entries = hdr->num_entries;
    return Y35A_GPTF32_OK;
}

Y35A_GPTF32_API int y35a_gpt_entry_type_is_basic_data(const uint8_t g[16])
{
    /* On-disk form of EBD0A0A2-B9E5-4433-87C0-68B6B72699C7 (mixed endian). */
    static const uint8_t kBasicData[16] = {
        0xA2u, 0xA0u, 0xD0u, 0xEBu, 0xE5u, 0xB9u, 0x33u, 0x44u,
        0x87u, 0xC0u, 0x68u, 0xB6u, 0xB7u, 0x26u, 0x99u, 0xC7u
    };
    uint32_t i;

    for (i = 0u; i < 16u; ++i) {
        if (g[i] != kBasicData[i]) {
            return 0;
        }
    }
    return 1;
}

/*
 * Stream the GPT partition entry array through read_block512, compute the
 * array CRC-32 over every byte the header declares, validate each in-use
 * partition's boundaries and detect pairwise overlap. Only one 512-byte
 * stack buffer is used; nothing is allocated.
 *
 * Checks in order: arguments (ERR_ARGS), header validity and layout
 * (ERR_ENTRY_AREA), read failures (ERR_ENTRY_READ, stops at the first),
 * CRC-32 (ERR_ENTRY_CRC32), partition range (ERR_PARTITION_RANGE),
 * overlap (ERR_PARTITION_OVERLAP). On a CRC or range error the walk still
 * finishes so that present_count, every entry and the first offending
 * index are reported; the first error in the order above is returned.
 * A successful return fills parts[] for up to Y35A_GPTF32_MAX_ENTRIES
 * in-use entries; further in-use entries are counted and validated but not
 * stored (stored_truncated = 1).
 */
Y35A_GPTF32_API int y35a_gpt_entries_parse(y35a_sd_read_block512_fn read_block512,
                                         void *ctx,
                                         uint64_t total_sectors,
                                         const y35a_sd_gpt_header_t *hdr,
                                         y35a_gpt_entries_t *out)
{
    uint8_t blk[Y35A_SD_BLOCK_SIZE];
    uint64_t num_entries;
    uint64_t entry_size;
    uint64_t array_blocks;
    uint64_t b;
    uint32_t crc;
    uint32_t i;
    uint32_t j;
    uint32_t lba32;
    int rc;
    int result = Y35A_GPTF32_OK;

    if (read_block512 == 0 || hdr == 0 || out == 0) {
        return Y35A_GPTF32_ERR_ARGS;
    }
    rc = y35a_gpt_entries_layout(hdr, total_sectors, out);
    if (rc != Y35A_GPTF32_OK) {
        return rc;
    }
    if (hdr->header_valid == 0) {
        return Y35A_GPTF32_ERR_ARGS;
    }
    num_entries = (uint64_t)out->num_entries;
    entry_size = (uint64_t)out->entry_size;
    array_blocks = out->entry_blocks;
    crc = 0xFFFFFFFFu;

    for (b = 0u; b < array_blocks; ++b) {
        uint64_t lba = hdr->entry_lba + b;
        uint64_t byte_base = b * Y35A_SD_BLOCK_SIZE;
        uint32_t take = Y35A_SD_BLOCK_SIZE;
        uint64_t k;
        uint64_t first_k;
        uint64_t end_k;
        uint64_t sector_end = byte_base + (uint64_t)take;
        uint64_t base;

        if (lba > 0xFFFFFFFFULL) {
            out->crc_checked = 0;
            return Y35A_GPTF32_ERR_ENTRY_AREA;
        }
        lba32 = (uint32_t)lba;
        for (j = 0u; j < Y35A_SD_BLOCK_SIZE; ++j) {
            blk[j] = 0u;
        }
        if (read_block512(ctx, lba32, blk) != 0) {
            out->crc_checked = 0;
            return Y35A_GPTF32_ERR_ENTRY_READ;
        }
        out->blocks_read++;
        if (sector_end > out->entry_bytes) {
            take = (uint32_t)(out->entry_bytes - byte_base);
        }
        crc = y35a_sd_crc32_update(crc, blk, take);

        /* Every entry that touches this sector, clipped to the array bytes. */
        first_k = byte_base / entry_size;
        end_k = (byte_base + (uint64_t)take + entry_size - 1u) / entry_size;
        if (end_k > num_entries) {
            end_k = num_entries;
        }
        /*
         * blk[0] is array byte byte_base. base is the first array byte this
         * sector holds for the current entry: the entry start when it begins
         * in this sector, or byte_base when the entry straddles from an
         * earlier sector. Every src offset below is s - byte_base and stays
         * in [0, take).
         */
        base = byte_base;
        for (k = first_k; k < end_k; ++k) {
            uint64_t start = k * entry_size;
            uint64_t end = start + entry_size;
            uint64_t s;
            uint64_t e;
            const uint8_t *src;
            y35a_gpt_partition_t local;
            y35a_gpt_partition_t *p;

            s = (start > base) ? start : base;
            e = (end < byte_base + (uint64_t)take) ? end :
                byte_base + (uint64_t)take;
            src = blk + (uint32_t)(s - byte_base);
            for (j = 0u; j < 16u; ++j) {
                local.type_guid[j] = 0u;
                local.part_guid[j] = 0u;
            }
            for (j = 0u; j < Y35A_GPT_ENTRY_NAME_MAX; ++j) {
                local.name_utf16[j] = 0u;
            }
            local.first_lba = 0u;
            local.last_lba = 0u;
            local.attributes = 0u;
            local.index = (uint32_t)k;
            local.present = 0;
            local.is_basic_data = 0;
            local.is_range_bad = 0;
            local.is_overlap = 0;
            /*
             * s/e are absolute array byte positions and src = blk + (s-base);
             * a field at entry offset p is at absolute position start + p and
             * lives in this sector's buffer only when [start + p, start + p +
             * width) lies inside [s, e).
             */
            for (j = 0u; j < 16u; ++j) {
                uint64_t pos = start + (uint64_t)j;
                if (pos >= s && pos < e) {
                    local.type_guid[j] = src[(uint32_t)(pos - s)];
                }
                pos = start + (uint64_t)(Y35A_GPT_ENTRY_PART_GUID_OFFSET + j);
                if (pos >= s && pos < e) {
                    local.part_guid[j] = src[(uint32_t)(pos - s)];
                }
            }
            if (start + Y35A_GPT_ENTRY_FIRST_LBA_OFFSET >= s &&
                start + Y35A_GPT_ENTRY_FIRST_LBA_OFFSET + 8u <= e) {
                local.first_lba = y35a_sd_le64(src +
                    (start + Y35A_GPT_ENTRY_FIRST_LBA_OFFSET - s));
            }
            if (start + Y35A_GPT_ENTRY_LAST_LBA_OFFSET >= s &&
                start + Y35A_GPT_ENTRY_LAST_LBA_OFFSET + 8u <= e) {
                local.last_lba = y35a_sd_le64(src +
                    (start + Y35A_GPT_ENTRY_LAST_LBA_OFFSET - s));
            }
            if (start + Y35A_GPT_ENTRY_ATTR_OFFSET >= s &&
                start + Y35A_GPT_ENTRY_ATTR_OFFSET + 8u <= e) {
                local.attributes = y35a_sd_le64(src +
                    (start + Y35A_GPT_ENTRY_ATTR_OFFSET - s));
            }
            for (j = 0u; j < Y35A_GPT_ENTRY_NAME_MAX; ++j) {
                uint64_t pos = start + (uint64_t)Y35A_GPT_ENTRY_NAME_OFFSET +
                               2u * (uint64_t)j;
                if (pos >= s && pos + 2u <= e) {
                    local.name_utf16[j] =
                        (uint16_t)((uint16_t)src[(uint32_t)(pos - s)] |
                                   ((uint16_t)src[(uint32_t)(pos - s) + 1u] << 8));
                }
            }
            if (y35a_gptf32_guid_is_zero(local.type_guid) != 0) {
                continue;
            }
            local.present = 1;
            local.is_basic_data =
                y35a_gpt_entry_type_is_basic_data(local.type_guid);

            /* Range check against the usable area, 64-bit, overflow-free.
             * The usable area itself may exceed 32 bits (a huge disk); the
             * comparison is still exact in 64 bits. */
            if (local.first_lba > local.last_lba) {
                local.is_range_bad = 1;
            }
            if (local.first_lba < hdr->first_usable_lba ||
                local.last_lba > hdr->last_usable_lba) {
                local.is_range_bad = 1;
            }
            if (total_sectors != 0u && local.last_lba >= total_sectors) {
                local.is_range_bad = 1;
            }
            if (local.is_range_bad != 0 && out->has_range_bad == 0) {
                out->has_range_bad = 1;
                out->range_bad_index = (int)local.index;
            }

            if (out->stored_count < Y35A_GPTF32_MAX_ENTRIES) {
                p = &out->parts[out->stored_count];
                out->stored_count++;
            } else {
                p = &local;
                out->stored_truncated = 1;
            }
            p->type_guid[0] = local.type_guid[0];
            p->type_guid[1] = local.type_guid[1];
            p->type_guid[2] = local.type_guid[2];
            p->type_guid[3] = local.type_guid[3];
            p->type_guid[4] = local.type_guid[4];
            p->type_guid[5] = local.type_guid[5];
            p->type_guid[6] = local.type_guid[6];
            p->type_guid[7] = local.type_guid[7];
            p->type_guid[8] = local.type_guid[8];
            p->type_guid[9] = local.type_guid[9];
            p->type_guid[10] = local.type_guid[10];
            p->type_guid[11] = local.type_guid[11];
            p->type_guid[12] = local.type_guid[12];
            p->type_guid[13] = local.type_guid[13];
            p->type_guid[14] = local.type_guid[14];
            p->type_guid[15] = local.type_guid[15];
            p->part_guid[0] = local.part_guid[0];
            p->part_guid[1] = local.part_guid[1];
            p->part_guid[2] = local.part_guid[2];
            p->part_guid[3] = local.part_guid[3];
            p->part_guid[4] = local.part_guid[4];
            p->part_guid[5] = local.part_guid[5];
            p->part_guid[6] = local.part_guid[6];
            p->part_guid[7] = local.part_guid[7];
            p->part_guid[8] = local.part_guid[8];
            p->part_guid[9] = local.part_guid[9];
            p->part_guid[10] = local.part_guid[10];
            p->part_guid[11] = local.part_guid[11];
            p->part_guid[12] = local.part_guid[12];
            p->part_guid[13] = local.part_guid[13];
            p->part_guid[14] = local.part_guid[14];
            p->part_guid[15] = local.part_guid[15];
            for (j = 0u; j < Y35A_GPT_ENTRY_NAME_MAX; ++j) {
                p->name_utf16[j] = local.name_utf16[j];
            }
            p->first_lba = local.first_lba;
            p->last_lba = local.last_lba;
            p->attributes = local.attributes;
            p->index = local.index;
            p->present = 1;
            p->is_basic_data = local.is_basic_data;
            p->is_range_bad = local.is_range_bad;
            p->is_overlap = 0;
            out->present_count++;
        }
    }

    out->crc_checked = 1;
    out->computed_crc32 = crc ^ 0xFFFFFFFFu;
    out->crc_ok = (out->computed_crc32 == hdr->entries_crc32) ? 1 : 0;

    /* Pairwise overlap among in-use entries (inclusive ranges). */
    for (i = 0u; i < out->stored_count; ++i) {
        const y35a_gpt_partition_t *a = &out->parts[i];
        for (j = i + 1u; j < out->stored_count; ++j) {
            const y35a_gpt_partition_t *c = &out->parts[j];
            if (y35a_gptf32_ranges_overlap(a->first_lba, a->last_lba,
                                           c->first_lba, c->last_lba) != 0) {
                out->has_overlap = 1;
                out->parts[i].is_overlap = 1;
                out->parts[j].is_overlap = 1;
                if (out->overlap_a < 0) {
                    out->overlap_a = (int)a->index;
                    out->overlap_b = (int)c->index;
                }
            }
        }
    }
    if (out->crc_ok == 0) {
        result = Y35A_GPTF32_ERR_ENTRY_CRC32;
    } else if (out->has_range_bad != 0) {
        result = Y35A_GPTF32_ERR_PARTITION_RANGE;
    } else if (out->has_overlap != 0) {
        result = Y35A_GPTF32_ERR_PARTITION_OVERLAP;
    }
    return result;
}

/* ---- FAT32 BPB ---------------------------------------------------------- */

Y35A_GPTF32_API void y35a_fat32_bpb_clear(y35a_fat32_bpb_t *b)
{
    uint32_t i;

    if (b == 0) {
        return;
    }
    b->header_valid = 0;
    b->bytes_per_sector = 0u;
    b->sectors_per_cluster = 0u;
    b->reserved_sectors = 0u;
    b->num_fats = 0u;
    b->root_entry_count = 0u;
    b->total_sectors = 0u;
    b->fat_size_sectors = 0u;
    b->ext_flags = 0u;
    b->fs_version = 0u;
    b->root_cluster = 0u;
    b->fsinfo_sector = 0u;
    b->backup_boot_sector = 0u;
    b->first_fat_lba = 0u;
    b->data_start_lba = 0u;
    b->cluster_count = 0u;
    for (i = 0u; i < Y35A_FAT32_LABEL_LEN; ++i) {
        b->label_raw[i] = 0u;
        b->label[i] = 0;
    }
    b->label_len = 0;
    b->label_truncated = 0;
}

/*
 * Extract a volume label from the raw 11-byte field: trailing spaces are
 * dropped, leading spaces are kept, characters below 0x20 or 0x7F..0xFF are
 * skipped, and a run longer than 11 printable characters sets
 * label_truncated and keeps the first 11. The raw field is always copied
 * verbatim into label_raw.
 */
Y35A_GPTF32_API void y35a_fat32_extract_label(const uint8_t raw[Y35A_FAT32_LABEL_LEN],
                                            y35a_fat32_bpb_t *bpb)
{
    uint32_t i;
    uint32_t end = Y35A_FAT32_LABEL_LEN;
    uint32_t out = 0u;
    uint32_t run = 0u;

    for (i = 0u; i < Y35A_FAT32_LABEL_LEN; ++i) {
        bpb->label_raw[i] = raw[i];
        bpb->label[i] = 0;
    }
    while (end > 0u && raw[end - 1u] == 0x20u) {
        end--;
    }
    bpb->label_len = 0;
    bpb->label_truncated = 0;
    for (i = 0u; i < end; ++i) {
        uint8_t c = raw[i];
        if (c < 0x20u || c >= 0x7Fu) {
            continue;
        }
        run++;
        if (run > Y35A_FAT32_LABEL_LEN) {
            bpb->label_truncated = 1;
        }
        if (out < Y35A_FAT32_LABEL_LEN) {
            bpb->label[out] = (char)c;
            out++;
        }
    }
    bpb->label[out] = 0;
    bpb->label_len = (int)out;
}

/*
 * Parse a 512-byte FAT32 boot sector. blk is never modified. total_sectors
 * is the medium size (0 = unknown); when known the partition must end
 * inside it, using the caller-supplied partition_lba as the partition's
 * absolute first LBA.
 *
 * Checks in order (first failure returned, raw fields still populated):
 *   signature 0x55AA at 510..511         -> ERR_BPB_SIGNATURE
 *   bytes_per_sector == 512, sectors_per_cluster a power of two in 1..128,
 *   reserved_sectors 1..65535, num_fats 1..2, root_entry_count == 0,
 *   fsinfo 0 or 1, backup_boot 0 or 1..6 -> ERR_BPB_GEOMETRY
 *   fat_size_sectors >= 1, total16 == 0, total32 >= 1,
 *   (known total) partition_lba + total32 <= total_sectors
 *                                        -> ERR_BPB_SECTORS
 *   root_cluster in [2, cluster_count + 1]  -> ERR_BPB_ROOT_CLUSTER
 *   data_clusters > 65525 (FAT32)        -> ERR_BPB_FAT32
 *   data_start_lba / cluster arithmetic without overflow
 *                                        -> ERR_BPB_GEOMETRY
 */
Y35A_GPTF32_API int y35a_fat32_parse_bpb(const uint8_t *blk,
                                      uint32_t partition_lba,
                                      uint64_t total_sectors,
                                      y35a_fat32_bpb_t *out)
{
    uint64_t data_sectors;
    uint64_t cluster_count;
    uint64_t end_lba;
    uint8_t raw_label[Y35A_FAT32_LABEL_LEN];
    uint32_t i;

    if (blk == 0 || out == 0) {
        return Y35A_GPTF32_ERR_ARGS;
    }
    y35a_fat32_bpb_clear(out);
    out->bytes_per_sector = y35a_sd_le32(blk + Y35A_FAT32_BPB_BYTES_PER_SECTOR_OFFSET) & 0xFFFFu;
    out->sectors_per_cluster = (uint32_t)blk[Y35A_FAT32_BPB_SECTORS_PER_CLUSTER_OFFSET];
    out->reserved_sectors = (uint32_t)y35a_sd_le32(blk + Y35A_FAT32_BPB_RESERVED_OFFSET) & 0xFFFFu;
    out->num_fats = (uint32_t)blk[Y35A_FAT32_BPB_NUM_FATS_OFFSET];
    out->root_entry_count = (uint32_t)y35a_sd_le32(blk + Y35A_FAT32_BPB_ROOT_ENTRIES_OFFSET) & 0xFFFFu;
    out->total_sectors = y35a_sd_le32(blk + Y35A_FAT32_BPB_TOTAL32_OFFSET);
    out->fat_size_sectors = y35a_sd_le32(blk + Y35A_FAT32_BPB_FAT_SIZE32_OFFSET);
    out->ext_flags = (uint32_t)y35a_sd_le32(blk + Y35A_FAT32_BPB_EXT_FLAGS_OFFSET) & 0xFFFFu;
    out->fs_version = (uint32_t)y35a_sd_le32(blk + Y35A_FAT32_BPB_FS_VERSION_OFFSET) & 0xFFFFu;
    out->root_cluster = y35a_sd_le32(blk + Y35A_FAT32_BPB_ROOT_CLUSTER_OFFSET);
    out->fsinfo_sector = (uint32_t)y35a_sd_le32(blk + Y35A_FAT32_BPB_FSINFO_OFFSET) & 0xFFFFu;
    out->backup_boot_sector = (uint32_t)y35a_sd_le32(blk + Y35A_FAT32_BPB_BACKUP_BOOT_OFFSET) & 0xFFFFu;
    for (i = 0u; i < Y35A_FAT32_LABEL_LEN; ++i) {
        raw_label[i] = blk[Y35A_FAT32_BPB_LABEL_OFFSET + i];
    }
    y35a_fat32_extract_label(raw_label, out);

    if (blk[Y35A_FAT32_BPB_SIGNATURE_OFFSET] != 0x55u ||
        blk[Y35A_FAT32_BPB_SIGNATURE_OFFSET + 1u] != 0xAAu) {
        return Y35A_GPTF32_ERR_BPB_SIGNATURE;
    }
    if (out->bytes_per_sector != Y35A_FAT32_BYTES_PER_SECTOR ||
        y35a_gptf32_is_power_of_two(out->sectors_per_cluster) == 0 ||
        out->sectors_per_cluster > Y35A_FAT32_MAX_SECTORS_PER_CLUSTER ||
        out->reserved_sectors < 1u ||
        out->num_fats < 1u || out->num_fats > Y35A_GPTF32_MAX_FATS ||
        out->root_entry_count != 0u ||
        out->fsinfo_sector > 1u ||
        (out->backup_boot_sector != 0u && out->backup_boot_sector > 6u)) {
        return Y35A_GPTF32_ERR_BPB_GEOMETRY;
    }
    if (out->fat_size_sectors < 1u ||
        (y35a_sd_le32(blk + Y35A_FAT32_BPB_TOTAL16_OFFSET) & 0xFFFFu) != 0u ||
        out->total_sectors < 1u) {
        return Y35A_GPTF32_ERR_BPB_SECTORS;
    }
    /* data_start = reserved + num_fats * fat_size, in 64 bits. */
    if (y35a_gptf32_mul_u64((uint64_t)out->num_fats,
                            (uint64_t)out->fat_size_sectors, &data_sectors) == 0) {
        return Y35A_GPTF32_ERR_BPB_GEOMETRY;
    }
    data_sectors += (uint64_t)out->reserved_sectors;
    if (data_sectors > UINT32_MAX) {
        return Y35A_GPTF32_ERR_BPB_GEOMETRY;
    }
    out->first_fat_lba = out->reserved_sectors;
    out->data_start_lba = (uint32_t)data_sectors;
    /* partition_lba + total_sectors, 64-bit, cannot wrap. */
    if (total_sectors != 0u) {
        end_lba = (uint64_t)partition_lba + (uint64_t)out->total_sectors;
        if (end_lba > total_sectors) {
            return Y35A_GPTF32_ERR_BPB_SECTORS;
        }
    }
    if ((uint64_t)out->data_start_lba >= (uint64_t)out->total_sectors) {
        return Y35A_GPTF32_ERR_BPB_SECTORS;
    }
    data_sectors = (uint64_t)out->total_sectors - data_sectors;
    cluster_count = data_sectors / (uint64_t)out->sectors_per_cluster;
    out->cluster_count = (uint32_t)cluster_count;
    if (out->root_cluster < Y35A_FAT32_ROOT_CLUSTER_MIN ||
        (uint64_t)out->root_cluster > cluster_count + 1u) {
        return Y35A_GPTF32_ERR_BPB_ROOT_CLUSTER;
    }
    if (cluster_count <= (uint64_t)Y35A_FAT32_MIN_DATA_CLUSTERS) {
        return Y35A_GPTF32_ERR_BPB_FAT32;
    }
    out->header_valid = 1;
    return Y35A_GPTF32_OK;
}

/*
 * Convert a data cluster number (2..cluster_count + 1) to an absolute
 * 32-bit LBA: partition_lba + data_start_lba + (cluster - 2) *
 * sectors_per_cluster. Every step is 64-bit with explicit overflow checks.
 * Returns Y35A_GPTF32_OK with *lba set, ERR_ARGS on a null pointer or an
 * invalid BPB, ERR_BPB_ROOT_CLUSTER when the cluster is outside
 * 2..cluster_count + 1 or would need a FAT index above the FAT32 limit,
 * ERR_BPB_GEOMETRY when an intermediate product does not fit in 64 bits,
 * and ERR_BPB_SECTORS when the resulting LBA does not fit in 32 bits.
 */
Y35A_GPTF32_API int y35a_fat32_cluster_to_lba(const y35a_fat32_bpb_t *bpb,
                                           uint32_t partition_lba,
                                           uint32_t cluster,
                                           uint32_t *lba)
{
    uint64_t offset;
    uint64_t value;

    if (bpb == 0 || lba == 0 || bpb->header_valid == 0) {
        return Y35A_GPTF32_ERR_ARGS;
    }
    if (cluster < Y35A_FAT32_ROOT_CLUSTER_MIN ||
        (uint64_t)cluster > (uint64_t)bpb->cluster_count + 1u ||
        cluster > Y35A_FAT32_MAX_CLUSTER_INDEX + 2u) {
        return Y35A_GPTF32_ERR_BPB_ROOT_CLUSTER;
    }
    if (y35a_gptf32_mul_u64((uint64_t)(cluster - 2u),
                            (uint64_t)bpb->sectors_per_cluster, &offset) == 0) {
        return Y35A_GPTF32_ERR_BPB_GEOMETRY;
    }
    value = (uint64_t)partition_lba + (uint64_t)bpb->data_start_lba;
    if (value > UINT64_MAX - offset) {
        return Y35A_GPTF32_ERR_BPB_GEOMETRY;
    }
    value += offset;
    if (value > 0xFFFFFFFFULL) {
        return Y35A_GPTF32_ERR_BPB_SECTORS;
    }
    *lba = (uint32_t)value;
    return Y35A_GPTF32_OK;
}

/* Number of 512-byte sectors one cluster spans. */
Y35A_GPTF32_API uint32_t y35a_fat32_cluster_size_sectors(const y35a_fat32_bpb_t *bpb)
{
    if (bpb == 0 || bpb->header_valid == 0) {
        return 0u;
    }
    return bpb->sectors_per_cluster;
}

/* ---- The only entry point that touches the medium ----------------------- */

Y35A_GPTF32_API void y35a_sd_gpt_fat32_info_clear(y35a_sd_gpt_fat32_info_t *info)
{
    if (info == 0) {
        return;
    }
    info->entries_valid = 0;
    info->bpb_valid = 0;
    info->partition_index = -1;
    info->partition_lba = 0u;
    y35a_sd_card_info_clear(&info->card);
    y35a_gpt_entries_clear(&info->entries);
    y35a_fat32_bpb_clear(&info->bpb);
    info->flags = 0u;
}

/*
 * Probe the medium read-only:
 *   1. LBA0 MBR + LBA1 GPT header through y35a_sd_card_parse (v1 header);
 *   2. the GPT entry array through read_block512;
 *   3. the BPB of the first valid in-use entry whose first LBA fits in 32
 *      bits and has the basic data type GUID (when one exists), otherwise
 *      the first valid in-use entry whose first LBA fits in 32 bits.
 * Returns Y35A_GPTF32_OK when the MBR, GPT header, entry array and BPB all
 * pass, otherwise the first negative error from the steps above. info is
 * fully initialised on every path.
 */
Y35A_GPTF32_API int y35a_sd_gpt_fat32_probe(y35a_sd_read_block512_fn read_block512,
                                         void *ctx,
                                         y35a_sd_sector_count_fn sector_count,
                                         y35a_sd_gpt_fat32_info_t *info)
{
    uint8_t blk[Y35A_SD_BLOCK_SIZE];
    uint64_t total = 0u;
    uint32_t i;
    int chosen = -1;
    int rc;

    if (info == 0) {
        return Y35A_GPTF32_ERR_ARGS;
    }
    y35a_sd_gpt_fat32_info_clear(info);
    if (read_block512 == 0) {
        info->flags |= Y35A_GPTF32_ST_BAD_ARGS;
        return Y35A_GPTF32_ERR_ARGS;
    }
    if (sector_count != 0) {
        total = sector_count(ctx);
    }
    rc = y35a_sd_card_parse(read_block512, ctx, sector_count, &info->card);
    if (rc != Y35A_SD_CARD_OK && rc != Y35A_SD_CARD_WARN_PARTITION) {
        return rc;
    }
    if (info->card.gpt_present == 0) {
        info->flags |= Y35A_GPTF32_ST_ENTRY_AREA_BAD;
        return Y35A_GPTF32_ERR_ENTRY_AREA;
    }
    rc = y35a_gpt_entries_parse(read_block512, ctx, total, &info->card.gpt,
                                &info->entries);
    if (rc == Y35A_GPTF32_ERR_ENTRY_AREA) {
        info->flags |= Y35A_GPTF32_ST_ENTRY_AREA_BAD;
    }
    if (rc == Y35A_GPTF32_ERR_ENTRY_READ) {
        info->flags |= Y35A_GPTF32_ST_ENTRY_READ_FAILED;
    }
    if (info->entries.crc_checked != 0) {
        info->flags |= (info->entries.crc_ok != 0) ?
                       Y35A_GPTF32_ST_ENTRY_CRC32_OK : Y35A_GPTF32_ST_ENTRY_CRC32_BAD;
    }
    if (info->entries.has_range_bad != 0) {
        info->flags |= Y35A_GPTF32_ST_PARTITION_RANGE_BAD;
    }
    if (info->entries.has_overlap != 0) {
        info->flags |= Y35A_GPTF32_ST_PARTITION_OVERLAP;
    }
    if (rc != Y35A_GPTF32_OK) {
        return rc;
    }
    info->entries_valid = 1;
    info->flags |= Y35A_GPTF32_ST_ENTRIES_VALID;
    if (info->entries.stored_truncated != 0) {
        info->flags |= Y35A_GPTF32_ST_ENTRIES_TRUNCATED;
    }

    /*
     * Only the entries kept in parts[] can be chosen from. present_count
     * counts every in-use entry the header declares and may exceed the slot
     * cap; parts[] holds stored_count of them.
     */
    for (i = 0u; i < info->entries.stored_count; ++i) {
        const y35a_gpt_partition_t *p = &info->entries.parts[i];
        if (p->first_lba > 0xFFFFFFFFULL) {
            info->flags |= Y35A_GPTF32_ST_PARTITION_LBA_OVERFLOW;
            continue;
        }
        if (chosen < 0 || (p->is_basic_data != 0 &&
                           info->entries.parts[chosen].is_basic_data == 0)) {
            chosen = (int)i;
        }
    }
    if (chosen < 0) {
        return Y35A_GPTF32_ERR_BPB_READ;
    }
    info->partition_index = chosen;
    info->partition_lba = (uint32_t)info->entries.parts[chosen].first_lba;
    for (i = 0u; i < Y35A_SD_BLOCK_SIZE; ++i) {
        blk[i] = 0u;
    }
    if (read_block512(ctx, info->partition_lba, blk) != 0) {
        info->flags |= Y35A_GPTF32_ST_BPB_READ_FAILED;
        return Y35A_GPTF32_ERR_BPB_READ;
    }
    rc = y35a_fat32_parse_bpb(blk, info->partition_lba, total, &info->bpb);
    if (info->bpb.label_truncated != 0) {
        info->flags |= Y35A_GPTF32_ST_LABEL_TRUNCATED;
    }
    if (rc == Y35A_GPTF32_ERR_BPB_SIGNATURE) {
        info->flags |= Y35A_GPTF32_ST_BPB_SIGNATURE_BAD;
        return rc;
    }
    info->flags |= Y35A_GPTF32_ST_BPB_SIGNATURE_OK;
    switch (rc) {
    case Y35A_GPTF32_OK:
        break;
    case Y35A_GPTF32_ERR_BPB_GEOMETRY:
        info->flags |= Y35A_GPTF32_ST_BPB_GEOMETRY_BAD;
        return rc;
    case Y35A_GPTF32_ERR_BPB_SECTORS:
        info->flags |= Y35A_GPTF32_ST_BPB_SECTORS_BAD;
        return rc;
    case Y35A_GPTF32_ERR_BPB_ROOT_CLUSTER:
        info->flags |= Y35A_GPTF32_ST_BPB_ROOT_CLUSTER_BAD;
        return rc;
    case Y35A_GPTF32_ERR_BPB_FAT32:
        info->flags |= Y35A_GPTF32_ST_BPB_FAT32_BAD;
        return rc;
    default:
        return rc;
    }
    info->bpb_valid = 1;
    info->flags |= Y35A_GPTF32_ST_BPB_VALID;
    return Y35A_GPTF32_OK;
}

#ifdef __cplusplus
} /* extern "C" */
#endif

#endif /* Y35A_SD_CARD_GPT_FAT32_RO_V1_H */
