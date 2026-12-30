/*
 * y35a_sd_card_exfat_ro_v1.h
 *
 * Strictly READ-ONLY exFAT volume boot record (VBR) core for the Y35A
 * TF/microSD card path (SDHC2). Pure C11 / C++17, no STL, no dynamic
 * allocation, no mutable global state, no register access, no card command
 * and no device output path of any kind.
 *
 * The only function that touches the medium is y35a_sd_exfat_probe(), which
 * reuses the single read-only callback type y35a_sd_read_block512_fn from
 * y35a_sd_card_mbr_ro_v1.h and reads exactly 12 consecutive 512-byte blocks
 * starting at partition_lba (the volume's first sector):
 *
 *   partition_lba + 0 .. partition_lba + 10   main boot region sectors 0..10
 *   partition_lba + 11                        the boot checksum sector
 *
 * and never requests any other LBA. Sector 12 (OEM parameters) and the
 * alternate boot region are never read.
 *
 * What is checked:
 *   - 'EXFAT   ' signature at bytes 3..10 (8 bytes);
 *   - the 53-byte MustBeZero field at bytes 11..63 is all zero;
 *   - BytesPerSectorShift 9..12 (sector size 512..4096 bytes). This core
 *     reads 512-byte blocks, so a logical sector larger than 512 bytes is a
 *     valid field value but is flagged EXFAT_ST_SECTOR_SIZE_UNSUPPORTED and
 *     the checksum is not computed;
 *   - SectorsPerClusterShift such that BytesPerSectorShift +
 *     SectorsPerClusterShift <= 25 (cluster size at most 32 MiB);
 *   - NumberOfFats 1 or 2 (DriveSelect is recorded but not enforced: real
 *     cards carry 0x80 there);
 *   - PartitionOffset: 0 (superfloppy, or a GPT volume) or the LBA of the
 *     volume's first sector; when non-zero it must equal partition_lba;
 *   - VolumeLength >= 1, FatOffset >= 24 (FatOffset, FatLength and
 *     ClusterHeapOffset are already in sectors and need no further
 *     alignment), FatLength >= 1,
 *     FatOffset + FatLength * NumberOfFats <= ClusterHeapOffset,
 *     ClusterHeapOffset < VolumeLength, ClusterCount 1..0xFFFFFFF5, and the
 *     cluster heap end ClusterHeapOffset +
 *     ClusterCount * 2^SectorsPerClusterShift <= VolumeLength, all in 64-bit
 *     arithmetic with explicit overflow checks;
 *   - FirstClusterOfRootDirectory in 2..ClusterCount + 1;
 *   - when the caller supplies the medium size: PartitionOffset <
 *     total_sectors and PartitionOffset + VolumeLength <= total_sectors
 *     (64-bit, cannot wrap);
 *   - the boot region checksum: a 32-bit rotate-right-add sum over every
 *     byte of main boot region sectors 0..10, skipping bytes 106, 107 and 112
 *     of sector 0 (VolumeFlags and PercentInUse, which the specification
 *     excludes), compared with the 32-bit value stored at bytes 0..3 of the
 *     checksum sector (sector 11). The specification requires that value to
 *     be repeated through the whole checksum sector; every 32-bit word is
 *     checked.
 *   - cluster -> LBA conversion: partition_lba + ClusterHeapOffset +
 *     (cluster - 2) * 2^SectorsPerClusterShift, every step in 64 bits with
 *     explicit overflow checks, result required to fit in 32 bits.
 *
 * This core does not read the FAT, does not parse directory entries and does
 * not validate the OEM parameters or the reserved sectors. It does not
 * require the 0xAA55 boot signature at bytes 510..511 (recorded, not
 * enforced).
 *
 * Return codes (y35a_sd_exfat_parse_vbr, y35a_sd_exfat_cluster_to_lba,
 * y35a_sd_exfat_probe):
 *   Y35A_EXFAT_OK (0)              parsed and every check passed
 *   negative values                errors, listed below
 */
#ifndef Y35A_SD_CARD_EXFAT_RO_V1_H
#define Y35A_SD_CARD_EXFAT_RO_V1_H

#include <stdint.h>

#include "y35a_sd_card_mbr_ro_v1.h"

#if defined(__GNUC__) || defined(__clang__)
#define Y35A_EXFAT_API static inline __attribute__((unused))
#else
#define Y35A_EXFAT_API static inline
#endif

#ifdef __cplusplus
extern "C" {
#endif

/* ---- Policy limits and layout constants --------------------------------- */

#define Y35A_EXFAT_MIN_SHIFT 9u
#define Y35A_EXFAT_MAX_SHIFT 12u
#define Y35A_EXFAT_MAX_SPC_SHIFT 25u
#define Y35A_EXFAT_MAX_CLUSTER_BYTES 0x02000000ULL   /* 32 MiB */
#define Y35A_EXFAT_SIGNATURE_LEN 8u
#define Y35A_EXFAT_MUST_BE_ZERO_OFFSET 11u
#define Y35A_EXFAT_MUST_BE_ZERO_LEN 53u
#define Y35A_EXFAT_BOOT_REGION_SECTORS 12u
#define Y35A_EXFAT_CHECKSUM_SECTORS 11u
#define Y35A_EXFAT_CHECKSUM_SECTOR 11u
#define Y35A_EXFAT_CHECKSUM_OFFSET 0u
#define Y35A_EXFAT_CHECKSUM_WORDS 128u
#define Y35A_EXFAT_FIRST_CLUSTER_MIN 2u
#define Y35A_EXFAT_MAX_CLUSTER_COUNT 0xFFFFFFF5u
#define Y35A_EXFAT_MAX_CLUSTER 0xFFFFFFF6u
#define Y35A_EXFAT_FAT_OFFSET_MIN 24u

/* ---- VBR field offsets (exFAT specification, Main Boot Sector) ----------- */

#define Y35A_EXFAT_VBR_JUMP_OFFSET 0u
#define Y35A_EXFAT_VBR_SIGNATURE_OFFSET 3u
#define Y35A_EXFAT_VBR_PARTITION_OFFSET_OFFSET 64u
#define Y35A_EXFAT_VBR_VOLUME_LENGTH_OFFSET 72u
#define Y35A_EXFAT_VBR_FAT_OFFSET_OFFSET 80u
#define Y35A_EXFAT_VBR_FAT_LENGTH_OFFSET 84u
#define Y35A_EXFAT_VBR_CLUSTER_HEAP_OFFSET_OFFSET 88u
#define Y35A_EXFAT_VBR_CLUSTER_COUNT_OFFSET 92u
#define Y35A_EXFAT_VBR_ROOT_CLUSTER_OFFSET 96u
#define Y35A_EXFAT_VBR_VOLUME_SERIAL_OFFSET 100u
#define Y35A_EXFAT_VBR_FS_REVISION_OFFSET 104u
#define Y35A_EXFAT_VBR_VOLUME_FLAGS_OFFSET 106u
#define Y35A_EXFAT_VBR_BYTES_PER_SECTOR_SHIFT_OFFSET 108u
#define Y35A_EXFAT_VBR_SECTORS_PER_CLUSTER_SHIFT_OFFSET 109u
#define Y35A_EXFAT_VBR_NUM_FATS_OFFSET 110u
#define Y35A_EXFAT_VBR_DRIVE_SELECT_OFFSET 111u
#define Y35A_EXFAT_VBR_PERCENT_IN_USE_OFFSET 112u
#define Y35A_EXFAT_VBR_BOOT_SIGNATURE_OFFSET 510u

/* ---- Return codes ------------------------------------------------------- */

#define Y35A_EXFAT_OK 0
#define Y35A_EXFAT_WARN_UNCHECKED 1
#define Y35A_EXFAT_ERR_ARGS (-201)
#define Y35A_EXFAT_ERR_SIGNATURE (-202)
#define Y35A_EXFAT_ERR_MUST_BE_ZERO (-203)
#define Y35A_EXFAT_ERR_SHIFT (-204)
#define Y35A_EXFAT_ERR_GEOMETRY (-205)
#define Y35A_EXFAT_ERR_CLUSTER_HEAP (-206)
#define Y35A_EXFAT_ERR_ROOT_CLUSTER (-207)
#define Y35A_EXFAT_ERR_VOLUME_RANGE (-208)
#define Y35A_EXFAT_ERR_OVERFLOW (-209)
#define Y35A_EXFAT_ERR_CHECKSUM (-210)
#define Y35A_EXFAT_ERR_VBR_READ (-211)
#define Y35A_EXFAT_ERR_CHECKSUM_READ (-212)
#define Y35A_EXFAT_ERR_LBA_OVERFLOW (-213)
#define Y35A_EXFAT_ERR_PARTITION_OFFSET (-214)

/* ---- Status bits -------------------------------------------------------- */

#define Y35A_EXFAT_ST_BAD_ARGS 0x00000001u
#define Y35A_EXFAT_ST_SIGNATURE_OK 0x00000002u
#define Y35A_EXFAT_ST_SIGNATURE_BAD 0x00000004u
#define Y35A_EXFAT_ST_MUST_BE_ZERO_BAD 0x00000008u
#define Y35A_EXFAT_ST_SHIFT_BAD 0x00000010u
#define Y35A_EXFAT_ST_GEOMETRY_BAD 0x00000020u
#define Y35A_EXFAT_ST_CLUSTER_HEAP_BAD 0x00000040u
#define Y35A_EXFAT_ST_ROOT_CLUSTER_BAD 0x00000080u
#define Y35A_EXFAT_ST_VOLUME_RANGE_BAD 0x00000100u
#define Y35A_EXFAT_ST_OVERFLOW 0x00000200u
#define Y35A_EXFAT_ST_CHECKSUM_OK 0x00000400u
#define Y35A_EXFAT_ST_CHECKSUM_BAD 0x00000800u
#define Y35A_EXFAT_ST_VBR_READ_FAILED 0x00001000u
#define Y35A_EXFAT_ST_CHECKSUM_READ_FAILED 0x00002000u
#define Y35A_EXFAT_ST_LBA_OVERFLOW 0x00004000u
#define Y35A_EXFAT_ST_SECTOR_SIZE_UNSUPPORTED 0x00008000u
#define Y35A_EXFAT_ST_VBR_VALID 0x00010000u
#define Y35A_EXFAT_ST_PARTITION_OFFSET_BAD 0x00020000u
#define Y35A_EXFAT_ST_CHECKSUM_REPEAT_BAD 0x00040000u

/* ---- Data structures ---------------------------------------------------- */

typedef struct {
    int vbr_valid;                 /* 1 only when every check (checksum
                                      included) passed */
    uint64_t partition_offset;
    uint64_t volume_length;
    uint32_t fat_offset;
    uint32_t fat_length;
    uint32_t cluster_heap_offset;
    uint32_t cluster_count;
    uint32_t first_cluster_of_root_directory;
    uint32_t volume_serial;
    uint16_t fs_revision;
    uint16_t volume_flags;
    uint8_t bytes_per_sector_shift;
    uint8_t sectors_per_cluster_shift;
    uint8_t num_fats;
    uint8_t drive_select;
    uint8_t percent_in_use;
    uint32_t bytes_per_sector;     /* 1 << bytes_per_sector_shift */
    uint32_t sectors_per_cluster;  /* 1 << sectors_per_cluster_shift */
    uint32_t cluster_bytes;        /* bytes_per_sector * sectors_per_cluster */
    uint32_t boot_signature;       /* bytes 510..511, verbatim */
    int has_boot_signature;        /* 0xAA55 present (informational) */
    int signature_valid;
    int must_be_zero_valid;
    int shift_valid;
    int geometry_valid;
    int cluster_heap_valid;
    int root_cluster_valid;
    int volume_range_valid;
    int partition_offset_valid;
    int overflow;
    uint32_t computed_checksum;    /* main boot region 0..10 checksum */
    uint32_t stored_checksum;      /* checksum sector bytes 0..3 */
    int checksum_checked;
    int checksum_valid;
    uint32_t flags;                /* Y35A_EXFAT_ST_* */
} y35a_exfat_vbr_t;

/* ---- Small helpers ------------------------------------------------------ */

/* 64-bit product with overflow detection: returns 0 on overflow. */
Y35A_EXFAT_API int y35a_exfat_mul_u64(uint64_t a, uint64_t b, uint64_t *out)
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

/* 64-bit sum with overflow detection: returns 0 on overflow. */
Y35A_EXFAT_API int y35a_exfat_add_u64(uint64_t a, uint64_t b, uint64_t *out)
{
    if (out == 0) {
        return 0;
    }
    if (b > UINT64_MAX - a) {
        return 0;
    }
    *out = a + b;
    return 1;
}

Y35A_EXFAT_API void y35a_exfat_vbr_clear(y35a_exfat_vbr_t *v)
{
    if (v == 0) {
        return;
    }
    v->vbr_valid = 0;
    v->partition_offset = 0u;
    v->volume_length = 0u;
    v->fat_offset = 0u;
    v->fat_length = 0u;
    v->cluster_heap_offset = 0u;
    v->cluster_count = 0u;
    v->first_cluster_of_root_directory = 0u;
    v->volume_serial = 0u;
    v->fs_revision = 0u;
    v->volume_flags = 0u;
    v->bytes_per_sector_shift = 0u;
    v->sectors_per_cluster_shift = 0u;
    v->num_fats = 0u;
    v->drive_select = 0u;
    v->percent_in_use = 0u;
    v->bytes_per_sector = 0u;
    v->sectors_per_cluster = 0u;
    v->cluster_bytes = 0u;
    v->boot_signature = 0u;
    v->has_boot_signature = 0;
    v->signature_valid = 0;
    v->must_be_zero_valid = 0;
    v->shift_valid = 0;
    v->geometry_valid = 0;
    v->cluster_heap_valid = 0;
    v->root_cluster_valid = 0;
    v->volume_range_valid = 0;
    v->partition_offset_valid = 0;
    v->overflow = 0;
    v->computed_checksum = 0u;
    v->stored_checksum = 0u;
    v->checksum_checked = 0;
    v->checksum_valid = 0;
    v->flags = 0u;
}

/* ---- Main boot region checksum ------------------------------------------ */

/*
 * Fold one byte of the main boot region into a running checksum: rotate the
 * sum right by one bit, then add the byte. Bytes 106, 107 and 112 of sector
 * 0 (the VolumeFlags and PercentInUse fields), identified by the absolute
 * region offset `offset`, are excluded by the exFAT specification: they are
 * skipped entirely (no rotation, no addition), so their values never affect
 * the result.
 */
Y35A_EXFAT_API uint32_t y35a_exfat_checksum_byte(uint32_t sum, uint8_t value,
                                               uint32_t offset)
{
    uint32_t rotated = (sum >> 1) | ((sum & 1u) << 31);

    if (offset == Y35A_EXFAT_VBR_VOLUME_FLAGS_OFFSET ||
        offset == Y35A_EXFAT_VBR_VOLUME_FLAGS_OFFSET + 1u ||
        offset == Y35A_EXFAT_VBR_PERCENT_IN_USE_OFFSET) {
        return sum;
    }
    return rotated + (uint32_t)value;
}

/* Fold one whole sector of the main boot region into the running sum. */
Y35A_EXFAT_API uint32_t y35a_exfat_checksum_sector(uint32_t sum,
                                                 const uint8_t *blk,
                                                 uint32_t sector_index)
{
    uint32_t i;
    uint32_t base = sector_index * Y35A_SD_BLOCK_SIZE;

    if (blk == 0) {
        return sum;
    }
    for (i = 0u; i < Y35A_SD_BLOCK_SIZE; ++i) {
        sum = y35a_exfat_checksum_byte(sum, blk[i], base + i);
    }
    return sum;
}

/* ---- Pure VBR parser (no I/O) ------------------------------------------- */

/*
 * Parse a 512-byte main boot sector. blk is never modified. total_sectors is
 * the medium size in sectors (0 = unknown).
 *
 * Checks run in this order and the first failure is returned; every field
 * that was read stays populated on the error path:
 *   arguments                     -> ERR_ARGS
 *   'EXFAT   '                    -> ERR_SIGNATURE
 *   53 zero bytes                 -> ERR_MUST_BE_ZERO
 *   sector / cluster shifts       -> ERR_SHIFT
 *   NumberOfFats, DriveSelect,    -> ERR_GEOMETRY
 *     PartitionOffset alignment
 *   VolumeLength, FatOffset, FatLength, ClusterHeapOffset arithmetic
 *                                 -> ERR_CLUSTER_HEAP (ERR_OVERFLOW when an
 *                                    intermediate product does not fit in 64
 *                                    bits)
 *   FirstClusterOfRootDirectory   -> ERR_ROOT_CLUSTER
 *   heap end <= VolumeLength      -> ERR_CLUSTER_HEAP
 *   partition inside the medium   -> ERR_VOLUME_RANGE
 *
 * On success out->vbr_valid is 1. The checksum is not part of this function
 * (it needs the whole boot region); y35a_sd_exfat_probe() clears vbr_valid
 * again until the checksum has been verified.
 */
Y35A_EXFAT_API int y35a_sd_exfat_parse_vbr(const uint8_t *blk,
                                        uint64_t total_sectors,
                                        y35a_exfat_vbr_t *out)
{
    uint64_t sector_bytes;
    uint64_t cluster_sectors;
    uint64_t cluster_bytes;
    uint64_t heap_end;
    uint64_t fat_bytes;
    uint64_t fat_end;
    uint64_t end;
    uint32_t i;

    if (blk == 0 || out == 0) {
        return Y35A_EXFAT_ERR_ARGS;
    }
    y35a_exfat_vbr_clear(out);
    out->partition_offset = y35a_sd_le64(blk + Y35A_EXFAT_VBR_PARTITION_OFFSET_OFFSET);
    out->volume_length = y35a_sd_le64(blk + Y35A_EXFAT_VBR_VOLUME_LENGTH_OFFSET);
    out->fat_offset = y35a_sd_le32(blk + Y35A_EXFAT_VBR_FAT_OFFSET_OFFSET);
    out->fat_length = y35a_sd_le32(blk + Y35A_EXFAT_VBR_FAT_LENGTH_OFFSET);
    out->cluster_heap_offset = y35a_sd_le32(blk + Y35A_EXFAT_VBR_CLUSTER_HEAP_OFFSET_OFFSET);
    out->cluster_count = y35a_sd_le32(blk + Y35A_EXFAT_VBR_CLUSTER_COUNT_OFFSET);
    out->first_cluster_of_root_directory = y35a_sd_le32(blk + Y35A_EXFAT_VBR_ROOT_CLUSTER_OFFSET);
    out->volume_serial = y35a_sd_le32(blk + Y35A_EXFAT_VBR_VOLUME_SERIAL_OFFSET);
    out->fs_revision = (uint16_t)((uint16_t)blk[Y35A_EXFAT_VBR_FS_REVISION_OFFSET] |
                                  ((uint16_t)blk[Y35A_EXFAT_VBR_FS_REVISION_OFFSET + 1u] << 8));
    out->volume_flags = (uint16_t)((uint16_t)blk[Y35A_EXFAT_VBR_VOLUME_FLAGS_OFFSET] |
                                   ((uint16_t)blk[Y35A_EXFAT_VBR_VOLUME_FLAGS_OFFSET + 1u] << 8));
    out->bytes_per_sector_shift = blk[Y35A_EXFAT_VBR_BYTES_PER_SECTOR_SHIFT_OFFSET];
    out->sectors_per_cluster_shift = blk[Y35A_EXFAT_VBR_SECTORS_PER_CLUSTER_SHIFT_OFFSET];
    out->num_fats = blk[Y35A_EXFAT_VBR_NUM_FATS_OFFSET];
    out->drive_select = blk[Y35A_EXFAT_VBR_DRIVE_SELECT_OFFSET];
    out->percent_in_use = blk[Y35A_EXFAT_VBR_PERCENT_IN_USE_OFFSET];
    out->boot_signature = (uint32_t)blk[Y35A_EXFAT_VBR_BOOT_SIGNATURE_OFFSET] |
                          ((uint32_t)blk[Y35A_EXFAT_VBR_BOOT_SIGNATURE_OFFSET + 1u] << 8);
    out->has_boot_signature =
        (blk[Y35A_EXFAT_VBR_BOOT_SIGNATURE_OFFSET] == 0x55u &&
         blk[Y35A_EXFAT_VBR_BOOT_SIGNATURE_OFFSET + 1u] == 0xAAu) ? 1 : 0;

    /* Signature. */
    for (i = 0u; i < Y35A_EXFAT_SIGNATURE_LEN; ++i) {
        if (blk[Y35A_EXFAT_VBR_SIGNATURE_OFFSET + i] != (uint8_t)"EXFAT   "[i]) {
            out->flags |= Y35A_EXFAT_ST_SIGNATURE_BAD;
            return Y35A_EXFAT_ERR_SIGNATURE;
        }
    }
    out->signature_valid = 1;
    out->flags |= Y35A_EXFAT_ST_SIGNATURE_OK;

    /* MustBeZero. */
    for (i = 0u; i < Y35A_EXFAT_MUST_BE_ZERO_LEN; ++i) {
        if (blk[Y35A_EXFAT_MUST_BE_ZERO_OFFSET + i] != 0u) {
            out->flags |= Y35A_EXFAT_ST_MUST_BE_ZERO_BAD;
            return Y35A_EXFAT_ERR_MUST_BE_ZERO;
        }
    }
    out->must_be_zero_valid = 1;

    /* Shifts. */
    if (out->bytes_per_sector_shift < Y35A_EXFAT_MIN_SHIFT ||
        out->bytes_per_sector_shift > Y35A_EXFAT_MAX_SHIFT ||
        out->sectors_per_cluster_shift > Y35A_EXFAT_MAX_SPC_SHIFT ||
        out->sectors_per_cluster_shift >
            Y35A_EXFAT_MAX_SPC_SHIFT - out->bytes_per_sector_shift) {
        out->flags |= Y35A_EXFAT_ST_SHIFT_BAD;
        return Y35A_EXFAT_ERR_SHIFT;
    }
    sector_bytes = 1ULL << out->bytes_per_sector_shift;
    cluster_sectors = 1ULL << out->sectors_per_cluster_shift;
    if (y35a_exfat_mul_u64(sector_bytes, cluster_sectors, &cluster_bytes) == 0 ||
        cluster_bytes > Y35A_EXFAT_MAX_CLUSTER_BYTES) {
        out->overflow = 1;
        out->flags |= Y35A_EXFAT_ST_SHIFT_BAD | Y35A_EXFAT_ST_OVERFLOW;
        return Y35A_EXFAT_ERR_SHIFT;
    }
    out->bytes_per_sector = (uint32_t)sector_bytes;
    out->sectors_per_cluster = (uint32_t)cluster_sectors;
    out->cluster_bytes = (uint32_t)cluster_bytes;
    out->shift_valid = 1;
    if (sector_bytes != Y35A_SD_BLOCK_SIZE) {
        out->flags |= Y35A_EXFAT_ST_SECTOR_SIZE_UNSUPPORTED;
    }

    /* Geometry: FAT count, drive select, partition offset alignment. */
    if (out->num_fats != 1u && out->num_fats != 2u) {
        out->flags |= Y35A_EXFAT_ST_GEOMETRY_BAD;
        return Y35A_EXFAT_ERR_GEOMETRY;
    }
    out->geometry_valid = 1;

    /* VolumeLength and cluster heap layout (all values in sectors). */
    if (out->volume_length < 1u ||
        (uint64_t)out->fat_offset < Y35A_EXFAT_FAT_OFFSET_MIN ||
        out->fat_length < 1u ||
        out->cluster_count < 1u ||
        out->cluster_count > Y35A_EXFAT_MAX_CLUSTER_COUNT) {
        out->flags |= Y35A_EXFAT_ST_CLUSTER_HEAP_BAD;
        return Y35A_EXFAT_ERR_CLUSTER_HEAP;
    }
    if (y35a_exfat_mul_u64((uint64_t)out->fat_length,
                           (uint64_t)out->num_fats, &fat_bytes) == 0 ||
        y35a_exfat_add_u64((uint64_t)out->fat_offset, fat_bytes,
                           &fat_end) == 0) {
        out->overflow = 1;
        out->flags |= Y35A_EXFAT_ST_CLUSTER_HEAP_BAD | Y35A_EXFAT_ST_OVERFLOW;
        return Y35A_EXFAT_ERR_OVERFLOW;
    }
    if (fat_end > (uint64_t)out->cluster_heap_offset) {
        out->flags |= Y35A_EXFAT_ST_CLUSTER_HEAP_BAD;
        return Y35A_EXFAT_ERR_CLUSTER_HEAP;
    }
    if ((uint64_t)out->cluster_heap_offset >= out->volume_length) {
        out->flags |= Y35A_EXFAT_ST_CLUSTER_HEAP_BAD;
        return Y35A_EXFAT_ERR_CLUSTER_HEAP;
    }
    if (y35a_exfat_mul_u64((uint64_t)out->cluster_count, cluster_sectors,
                           &heap_end) == 0 ||
        y35a_exfat_add_u64((uint64_t)out->cluster_heap_offset, heap_end,
                           &heap_end) == 0) {
        out->overflow = 1;
        out->flags |= Y35A_EXFAT_ST_CLUSTER_HEAP_BAD | Y35A_EXFAT_ST_OVERFLOW;
        return Y35A_EXFAT_ERR_OVERFLOW;
    }
    if (heap_end > out->volume_length) {
        out->flags |= Y35A_EXFAT_ST_CLUSTER_HEAP_BAD;
        return Y35A_EXFAT_ERR_CLUSTER_HEAP;
    }
    out->cluster_heap_valid = 1;

    /* FirstClusterOfRootDirectory in 2..ClusterCount + 1. */
    if (out->first_cluster_of_root_directory < Y35A_EXFAT_FIRST_CLUSTER_MIN ||
        (uint64_t)out->first_cluster_of_root_directory >
            (uint64_t)out->cluster_count + 1u) {
        out->flags |= Y35A_EXFAT_ST_ROOT_CLUSTER_BAD;
        return Y35A_EXFAT_ERR_ROOT_CLUSTER;
    }
    out->root_cluster_valid = 1;

    /* Volume must end inside the medium when the medium size is known. */
    if (total_sectors != 0u) {
        if (out->partition_offset >= total_sectors) {
            out->flags |= Y35A_EXFAT_ST_VOLUME_RANGE_BAD;
            return Y35A_EXFAT_ERR_VOLUME_RANGE;
        }
        if (y35a_exfat_add_u64(out->partition_offset, out->volume_length,
                               &end) == 0) {
            out->overflow = 1;
            out->flags |= Y35A_EXFAT_ST_VOLUME_RANGE_BAD |
                          Y35A_EXFAT_ST_OVERFLOW;
            return Y35A_EXFAT_ERR_OVERFLOW;
        }
        if (end > total_sectors) {
            out->flags |= Y35A_EXFAT_ST_VOLUME_RANGE_BAD;
            return Y35A_EXFAT_ERR_VOLUME_RANGE;
        }
    }
    out->volume_range_valid = 1;

    out->vbr_valid = 1;
    out->flags |= Y35A_EXFAT_ST_VBR_VALID;
    return Y35A_EXFAT_OK;
}

/* ---- Cluster -> LBA ----------------------------------------------------- */

/*
 * Convert a data cluster number (2..ClusterCount + 1) to an absolute 32-bit
 * LBA:
 *   partition_lba + ClusterHeapOffset
 *                 + (cluster - 2) * 2^SectorsPerClusterShift
 * partition_lba is the absolute LBA of the volume's first sector (0 for a
 * superfloppy). Every step is 64-bit with explicit overflow checks.
 *
 * Returns Y35A_EXFAT_OK with *lba set, ERR_ARGS on a null pointer or an
 * invalid VBR, ERR_ROOT_CLUSTER when the cluster is out of range or above
 * the exFAT cluster limit, ERR_OVERFLOW when an intermediate product or sum
 * does not fit in 64 bits, and ERR_LBA_OVERFLOW when the resulting LBA does
 * not fit in 32 bits.
 */
Y35A_EXFAT_API int y35a_sd_exfat_cluster_to_lba(const y35a_exfat_vbr_t *vbr,
                                             uint32_t partition_lba,
                                             uint32_t cluster,
                                             uint32_t *lba)
{
    uint64_t offset;
    uint64_t value;
    uint64_t base;

    if (vbr == 0 || lba == 0 || vbr->vbr_valid == 0) {
        return Y35A_EXFAT_ERR_ARGS;
    }
    if (cluster < Y35A_EXFAT_FIRST_CLUSTER_MIN ||
        (uint64_t)cluster > (uint64_t)vbr->cluster_count + 1u ||
        cluster > Y35A_EXFAT_MAX_CLUSTER) {
        return Y35A_EXFAT_ERR_ROOT_CLUSTER;
    }
    if (y35a_exfat_mul_u64((uint64_t)(cluster - 2u),
                           (uint64_t)vbr->sectors_per_cluster, &offset) == 0) {
        return Y35A_EXFAT_ERR_OVERFLOW;
    }
    if (y35a_exfat_add_u64((uint64_t)partition_lba,
                           (uint64_t)vbr->cluster_heap_offset, &base) == 0 ||
        y35a_exfat_add_u64(base, offset, &value) == 0) {
        return Y35A_EXFAT_ERR_OVERFLOW;
    }
    if (value > 0xFFFFFFFFULL) {
        return Y35A_EXFAT_ERR_LBA_OVERFLOW;
    }
    *lba = (uint32_t)value;
    return Y35A_EXFAT_OK;
}

/* ---- The only entry point that touches the medium ----------------------- */

/*
 * Probe the medium read-only. partition_lba is the absolute LBA of the
 * volume's first sector. Steps, in order:
 *   1. read partition_lba (sector 0) and run y35a_sd_exfat_parse_vbr(); field
 *      errors are returned before anything else is read;
 *   2. a PartitionOffset that is non-zero must equal partition_lba, otherwise
 *      ERR_PARTITION_OFFSET; a logical sector size other than 512 bytes stops
 *      here with WARN_UNCHECKED (vbr_valid stays 0, no checksum is read);
 *   3. read partition_lba + 1 .. + 10, folding every byte into the checksum;
 *   4. read partition_lba + 11 (the checksum sector), compare its first
 *      32-bit word with the checksum and verify the word is repeated through
 *      the sector.
 * Returns Y35A_EXFAT_OK when every check passed, Y35A_EXFAT_WARN_UNCHECKED
 * when the fields passed but the checksum could not be verified, otherwise
 * the first negative error; out is fully initialised on every path.
 */
Y35A_EXFAT_API int y35a_sd_exfat_probe(y35a_sd_read_block512_fn read_block512,
                                    void *ctx,
                                    y35a_sd_sector_count_fn sector_count,
                                    uint32_t partition_lba,
                                    y35a_exfat_vbr_t *out)
{
    uint8_t blk[Y35A_SD_BLOCK_SIZE];
    uint64_t total = 0u;
    uint64_t lba64;
    uint32_t i;
    uint32_t sum;
    uint32_t stored;
    int rc;

    if (out == 0) {
        return Y35A_EXFAT_ERR_ARGS;
    }
    y35a_exfat_vbr_clear(out);
    if (read_block512 == 0) {
        out->flags |= Y35A_EXFAT_ST_BAD_ARGS;
        return Y35A_EXFAT_ERR_ARGS;
    }
    if (sector_count != 0) {
        total = sector_count(ctx);
    }
    lba64 = (uint64_t)partition_lba + (uint64_t)Y35A_EXFAT_CHECKSUM_SECTOR;
    if (lba64 > 0xFFFFFFFFULL) {
        out->flags |= Y35A_EXFAT_ST_LBA_OVERFLOW;
        return Y35A_EXFAT_ERR_LBA_OVERFLOW;
    }

    /* Sector 0: signature, MustBeZero and every field check. */
    for (i = 0u; i < Y35A_SD_BLOCK_SIZE; ++i) {
        blk[i] = 0u;
    }
    if (read_block512(ctx, partition_lba, blk) != 0) {
        out->flags |= Y35A_EXFAT_ST_VBR_READ_FAILED;
        return Y35A_EXFAT_ERR_VBR_READ;
    }
    rc = y35a_sd_exfat_parse_vbr(blk, total, out);
    if (rc != Y35A_EXFAT_OK) {
        return rc;
    }
    out->vbr_valid = 0;
    out->flags &= ~Y35A_EXFAT_ST_VBR_VALID;

    /* PartitionOffset consistency and sector size. */
    if (out->partition_offset != 0u &&
        out->partition_offset != (uint64_t)partition_lba) {
        out->flags |= Y35A_EXFAT_ST_PARTITION_OFFSET_BAD;
        return Y35A_EXFAT_ERR_PARTITION_OFFSET;
    }
    out->partition_offset_valid = 1;
    if (out->bytes_per_sector != Y35A_SD_BLOCK_SIZE) {
        return Y35A_EXFAT_WARN_UNCHECKED;
    }

    /* Main boot region sectors 1..10. */
    sum = y35a_exfat_checksum_sector(0u, blk, 0u);
    for (i = 1u; i < Y35A_EXFAT_CHECKSUM_SECTORS; ++i) {
        uint64_t sector_lba64 = (uint64_t)partition_lba + (uint64_t)i;
        uint32_t j;
        uint32_t sector_lba;

        if (sector_lba64 > 0xFFFFFFFFULL) {
            out->flags |= Y35A_EXFAT_ST_LBA_OVERFLOW;
            return Y35A_EXFAT_ERR_LBA_OVERFLOW;
        }
        sector_lba = (uint32_t)sector_lba64;
        for (j = 0u; j < Y35A_SD_BLOCK_SIZE; ++j) {
            blk[j] = 0u;
        }
        if (read_block512(ctx, sector_lba, blk) != 0) {
            out->flags |= Y35A_EXFAT_ST_VBR_READ_FAILED;
            return Y35A_EXFAT_ERR_VBR_READ;
        }
        sum = y35a_exfat_checksum_sector(sum, blk, i);
    }

    /* Checksum sector (sector 11). */
    for (i = 0u; i < Y35A_SD_BLOCK_SIZE; ++i) {
        blk[i] = 0u;
    }
    if (read_block512(ctx, (uint32_t)lba64, blk) != 0) {
        out->flags |= Y35A_EXFAT_ST_CHECKSUM_READ_FAILED;
        return Y35A_EXFAT_ERR_CHECKSUM_READ;
    }
    stored = y35a_sd_le32(blk + Y35A_EXFAT_CHECKSUM_OFFSET);
    out->computed_checksum = sum;
    out->stored_checksum = stored;
    out->checksum_checked = 1;
    if (sum != stored) {
        out->flags |= Y35A_EXFAT_ST_CHECKSUM_BAD;
        return Y35A_EXFAT_ERR_CHECKSUM;
    }
    for (i = 1u; i < Y35A_EXFAT_CHECKSUM_WORDS; ++i) {
        if (y35a_sd_le32(blk + 4u * i) != stored) {
            out->flags |= Y35A_EXFAT_ST_CHECKSUM_BAD |
                          Y35A_EXFAT_ST_CHECKSUM_REPEAT_BAD;
            return Y35A_EXFAT_ERR_CHECKSUM;
        }
    }
    out->checksum_valid = 1;
    out->flags |= Y35A_EXFAT_ST_CHECKSUM_OK;
    out->vbr_valid = 1;
    out->flags |= Y35A_EXFAT_ST_VBR_VALID;
    return Y35A_EXFAT_OK;
}

#ifdef __cplusplus
} /* extern "C" */
#endif

#endif /* Y35A_SD_CARD_EXFAT_RO_V1_H */
