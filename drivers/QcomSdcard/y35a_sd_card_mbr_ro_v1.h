/*
 * y35a_sd_card_mbr_ro_v1.h
 *
 * Strictly READ-ONLY LBA0 MBR / LBA1 GPT header parser for the Y35A
 * TF/microSD card path (SDHC2). Pure C11 / C++17, no STL, no dynamic
 * allocation, no mutable global state, and no write path of any kind.
 *
 * Sector access goes through exactly one injected callback:
 *
 *     int read_block512(void *ctx, uint32_t lba, uint8_t out512[512]);
 *
 * which returns 0 on success and any nonzero value on failure. There is no
 * write callback typedef, no register access, no card command and no file
 * output in this header. Every 512-byte buffer handed to the parser is read
 * through const pointers only; the parser fills its own stack buffer from the
 * callback and never modifies a sector after the callback returns.
 *
 * What the parser checks:
 *   1. LBA0 MBR signature 0x55AA at offset 510..511.
 *   2. The four 16-byte partition table entries at offset 446..509, including
 *      FAT32 (0x0B/0x0C), exFAT/NTFS (0x07), Linux (0x82/0x83/0x85/0x8E/0xFD)
 *      and Protective GPT (0xEE) type recognition.
 *   3. 32-bit LBA / sector-count overflow protection: a partition whose
 *      exclusive end (lba_start + sector_count) does not fit in 32 bits is
 *      flagged and its end_lba is never computed with wrapped arithmetic.
 *   4. A partition that starts at LBA0 (overrun), and, when the caller can
 *      supply the disk sector count, a partition that ends past the disk.
 *   5. When the MBR contains a 0xEE entry, the LBA1 EFI PART header:
 *      signature, header size, CRC-32 (over header_size bytes with the CRC
 *      field zeroed), and sector-boundary sanity of the LBA fields and the
 *      partition entry array (all of it must stay inside LBA1 and inside the
 *      first usable LBA).
 *
 * It does not read, validate or walk the GPT partition entry array itself
 * (LBA2..), does not check the backup header, does not detect overlapping
 * MBR partitions, does not validate CHS fields or the MBR boot indicator,
 * and reports the GPT revision without enforcing it. The GPT entry count is
 * capped at 4096 and the entry size at 4096 bytes as a sanity bound. Those
 * are out of scope or policy limits of this v1 core.
 *
 * Return codes (y35a_sd_card_parse and y35a_sd_parse_gpt_header):
 *   Y35A_SD_CARD_OK (0)              parsed and every check passed
 *   Y35A_SD_CARD_WARN_PARTITION (1)  MBR valid; a partition flag is set
 *   negative values                  errors, listed below
 */
#ifndef Y35A_SD_CARD_MBR_RO_V1_H
#define Y35A_SD_CARD_MBR_RO_V1_H

#include <stdint.h>

/*
 * Every function is header-only and static; the unused attribute keeps a
 * translation unit that calls only some of them warning-free under
 * -Wall -Wextra -Werror.
 */
#if defined(__GNUC__) || defined(__clang__)
#define Y35A_SD_CARD_API static inline __attribute__((unused))
#else
#define Y35A_SD_CARD_API static inline
#endif

#ifdef __cplusplus
extern "C" {
#endif

/* ---- Geometry and layout constants -------------------------------------- */

#define Y35A_SD_BLOCK_SIZE 512u

#define Y35A_MBR_DISK_SIGNATURE_OFFSET 440u
#define Y35A_MBR_TABLE_OFFSET 446u
#define Y35A_MBR_ENTRY_SIZE 16u
#define Y35A_MBR_ENTRY_COUNT 4u
#define Y35A_MBR_SIGNATURE_OFFSET 510u

#define Y35A_GPT_HEADER_LBA 1u
#define Y35A_GPT_SIGNATURE "EFI PART"
#define Y35A_GPT_SIGNATURE_LEN 8u
#define Y35A_GPT_REVISION_OFFSET 8u
#define Y35A_GPT_HEADER_SIZE_OFFSET 12u
#define Y35A_GPT_CRC32_OFFSET 16u
#define Y35A_GPT_MY_LBA_OFFSET 24u
#define Y35A_GPT_ALTERNATE_LBA_OFFSET 32u
#define Y35A_GPT_FIRST_USABLE_LBA_OFFSET 40u
#define Y35A_GPT_LAST_USABLE_LBA_OFFSET 48u
#define Y35A_GPT_DISK_GUID_OFFSET 56u
#define Y35A_GPT_ENTRY_LBA_OFFSET 72u
#define Y35A_GPT_NUM_ENTRIES_OFFSET 80u
#define Y35A_GPT_ENTRY_SIZE_OFFSET 84u
#define Y35A_GPT_ENTRY_CRC32_OFFSET 88u
#define Y35A_GPT_MIN_HEADER_SIZE 92u
#define Y35A_GPT_MAX_HEADER_SIZE 512u
#define Y35A_GPT_MIN_ENTRY_SIZE 128u
#define Y35A_GPT_MAX_ENTRY_SIZE 4096u
#define Y35A_GPT_MAX_ENTRIES 4096u

/* MBR partition type codes (the subset this parser names). */
#define Y35A_MBR_TYPE_EMPTY 0x00u
#define Y35A_MBR_TYPE_FAT12 0x01u
#define Y35A_MBR_TYPE_FAT16_SMALL 0x04u
#define Y35A_MBR_TYPE_FAT16 0x06u
#define Y35A_MBR_TYPE_EXFAT_NTFS 0x07u
#define Y35A_MBR_TYPE_FAT32_CHS 0x0Bu
#define Y35A_MBR_TYPE_FAT32_LBA 0x0Cu
#define Y35A_MBR_TYPE_FAT16_LBA 0x0Eu
#define Y35A_MBR_TYPE_LINUX_SWAP 0x82u
#define Y35A_MBR_TYPE_LINUX 0x83u
#define Y35A_MBR_TYPE_LINUX_EXTENDED 0x85u
#define Y35A_MBR_TYPE_LINUX_LVM 0x8Eu
#define Y35A_MBR_TYPE_PROTECTIVE_GPT 0xEEu
#define Y35A_MBR_TYPE_EFI_SYSTEM 0xEFu
#define Y35A_MBR_TYPE_LINUX_RAID 0xFDu

/* ---- Return codes ------------------------------------------------------- */

#define Y35A_SD_CARD_OK 0
#define Y35A_SD_CARD_WARN_PARTITION 1
#define Y35A_SD_CARD_ERR_ARGS (-1)
#define Y35A_SD_CARD_ERR_MBR_READ (-2)
#define Y35A_SD_CARD_ERR_MBR_SIGNATURE (-3)
#define Y35A_SD_CARD_ERR_GPT_READ (-4)
#define Y35A_SD_CARD_ERR_GPT_SIGNATURE (-5)
#define Y35A_SD_CARD_ERR_GPT_HEADER_SIZE (-6)
#define Y35A_SD_CARD_ERR_GPT_CRC32 (-7)
#define Y35A_SD_CARD_ERR_GPT_LBA_FIELDS (-8)
#define Y35A_SD_CARD_ERR_GPT_ENTRY_AREA (-9)

/* ---- Status bits (y35a_sd_card_info_t.flags) ---------------------------- */

#define Y35A_SD_CARD_ST_BAD_ARGS 0x00000001u
#define Y35A_SD_CARD_ST_MBR_READ_FAILED 0x00000002u
#define Y35A_SD_CARD_ST_MBR_SIGNATURE_OK 0x00000004u
#define Y35A_SD_CARD_ST_MBR_SIGNATURE_BAD 0x00000008u
#define Y35A_SD_CARD_ST_PROTECTIVE_GPT 0x00000010u
#define Y35A_SD_CARD_ST_GPT_READ_FAILED 0x00000020u
#define Y35A_SD_CARD_ST_GPT_VALID 0x00000040u
#define Y35A_SD_CARD_ST_PARTITION_OVERFLOW 0x00000080u
#define Y35A_SD_CARD_ST_PARTITION_OVERRUN 0x00000100u
#define Y35A_SD_CARD_ST_PARTITION_BEYOND_DISK 0x00000200u

/* ---- Callbacks (the only inputs; both are read-only) -------------------- */

/*
 * Read one 512-byte sector at 32-bit LBA into out512. Returns 0 on success,
 * any nonzero value on failure (the sector is then not parsed). The callback
 * is the caller's only means of getting data in; this header defines no
 * callback that writes to a device.
 */
typedef int (*y35a_sd_read_block512_fn)(void *ctx, uint32_t lba,
                                        uint8_t out512[Y35A_SD_BLOCK_SIZE]);

/*
 * Optional total sector count of the medium, used only for boundary checks.
 * Return 0 when unknown.
 */
typedef uint64_t (*y35a_sd_sector_count_fn)(void *ctx);

/* ---- Data structures ---------------------------------------------------- */

typedef struct {
    uint8_t boot_indicator;
    uint8_t type;
    uint8_t start_chs[3];
    uint8_t end_chs[3];
    uint32_t lba_start;
    uint32_t sector_count;
    int present;             /* type != 0x00 */
    int is_fat32;            /* 0x0B or 0x0C */
    int is_exfat;            /* 0x07 (also NTFS / HPFS) */
    int is_linux;            /* 0x82, 0x83, 0x85, 0x8E or 0xFD */
    int is_protective_gpt;   /* 0xEE */
    int is_overflow;         /* lba_start + sector_count > 2^32 */
    int is_overrun;          /* present, sector_count > 0, lba_start == 0 */
    int is_beyond_disk;      /* end past the medium; only when total known */
    uint32_t end_lba;        /* inclusive last LBA; valid only when
                                present && sector_count > 0 && !is_overflow */
} y35a_sd_mbr_partition_t;

typedef struct {
    uint8_t disk_signature[4]; /* MBR bytes 440..443 */
    int mbr_signature_valid;   /* 0x55AA at 510..511 */
    int protective_gpt;        /* a 0xEE entry is present */
    int has_partition;         /* at least one entry with type != 0x00 */
    int has_overflow;
    int has_overrun;
    int has_beyond_disk;
    y35a_sd_mbr_partition_t parts[Y35A_MBR_ENTRY_COUNT];
} y35a_sd_mbr_info_t;

typedef struct {
    int header_valid;       /* 1 only when every GPT header check passed */
    uint32_t revision;
    uint32_t header_size;
    uint32_t header_crc32;  /* stored in the header */
    uint32_t computed_crc32;/* computed with bytes 16..19 treated as zero */
    uint64_t my_lba;
    uint64_t alternate_lba;
    uint64_t first_usable_lba;
    uint64_t last_usable_lba;
    uint8_t disk_guid[16];
    uint64_t entry_lba;
    uint32_t num_entries;
    uint32_t entry_size;
    uint32_t entries_crc32;
} y35a_sd_gpt_header_t;

typedef struct {
    y35a_sd_mbr_info_t mbr;
    int gpt_present;   /* MBR has 0xEE and the LBA1 header passed all checks */
    y35a_sd_gpt_header_t gpt;
    uint32_t flags;    /* Y35A_SD_CARD_ST_* */
} y35a_sd_card_info_t;

/* ---- Little-endian readers ---------------------------------------------- */

Y35A_SD_CARD_API uint32_t y35a_sd_le32(const uint8_t *p)
{
    return ((uint32_t)p[0]) | ((uint32_t)p[1] << 8) |
           ((uint32_t)p[2] << 16) | ((uint32_t)p[3] << 24);
}

Y35A_SD_CARD_API uint64_t y35a_sd_le64(const uint8_t *p)
{
    return (uint64_t)y35a_sd_le32(p) | ((uint64_t)y35a_sd_le32(p + 4) << 32);
}

/* ---- CRC-32 (reflected IEEE, polynomial 0xEDB88320) --------------------- */

/*
 * Running CRC without the final XOR. Start with 0xFFFFFFFF and finish with
 * ^ 0xFFFFFFFF to get the standard CRC-32 (check value of "123456789" is
 * 0xCBF43926). This is the CRC GPT headers use.
 */
Y35A_SD_CARD_API uint32_t y35a_sd_crc32_update(uint32_t crc, const uint8_t *data,
                                            uint32_t len)
{
    uint32_t i;
    uint32_t bit;

    for (i = 0; i < len; ++i) {
        crc ^= (uint32_t)data[i];
        for (bit = 0; bit < 8u; ++bit) {
            if ((crc & 1u) != 0u) {
                crc = (crc >> 1) ^ 0xEDB88320u;
            } else {
                crc = crc >> 1;
            }
        }
    }
    return crc;
}

Y35A_SD_CARD_API uint32_t y35a_sd_crc32(const uint8_t *data, uint32_t len)
{
    return y35a_sd_crc32_update(0xFFFFFFFFu, data, len) ^ 0xFFFFFFFFu;
}

/*
 * CRC-32 of a GPT header: the first header_size bytes with the stored CRC
 * field (bytes 16..19) treated as zero. The buffer is read only; the zeroing
 * happens on a four-byte local array. Returns 0 for a size outside
 * 20..512 (the caller validates header_size first).
 */
Y35A_SD_CARD_API uint32_t y35a_sd_gpt_header_crc32(const uint8_t *blk,
                                                uint32_t header_size)
{
    uint8_t zero4[4] = { 0u, 0u, 0u, 0u };
    uint32_t crc;

    if (blk == 0 || header_size < Y35A_GPT_CRC32_OFFSET + 4u ||
        header_size > Y35A_GPT_MAX_HEADER_SIZE) {
        return 0u;
    }
    crc = 0xFFFFFFFFu;
    crc = y35a_sd_crc32_update(crc, blk, Y35A_GPT_CRC32_OFFSET);
    crc = y35a_sd_crc32_update(crc, zero4, 4u);
    crc = y35a_sd_crc32_update(crc, blk + Y35A_GPT_CRC32_OFFSET + 4u,
                               header_size - (Y35A_GPT_CRC32_OFFSET + 4u));
    return crc ^ 0xFFFFFFFFu;
}

/* ---- MBR partition type helpers ----------------------------------------- */

Y35A_SD_CARD_API int y35a_sd_mbr_type_is_fat32(uint8_t type)
{
    return (type == Y35A_MBR_TYPE_FAT32_CHS ||
            type == Y35A_MBR_TYPE_FAT32_LBA) ? 1 : 0;
}

Y35A_SD_CARD_API int y35a_sd_mbr_type_is_exfat(uint8_t type)
{
    return (type == Y35A_MBR_TYPE_EXFAT_NTFS) ? 1 : 0;
}

Y35A_SD_CARD_API int y35a_sd_mbr_type_is_linux(uint8_t type)
{
    return (type == Y35A_MBR_TYPE_LINUX_SWAP ||
            type == Y35A_MBR_TYPE_LINUX ||
            type == Y35A_MBR_TYPE_LINUX_EXTENDED ||
            type == Y35A_MBR_TYPE_LINUX_LVM ||
            type == Y35A_MBR_TYPE_LINUX_RAID) ? 1 : 0;
}

Y35A_SD_CARD_API int y35a_sd_mbr_type_is_protective_gpt(uint8_t type)
{
    return (type == Y35A_MBR_TYPE_PROTECTIVE_GPT) ? 1 : 0;
}

Y35A_SD_CARD_API const char *y35a_sd_mbr_type_name(uint8_t type)
{
    switch (type) {
    case Y35A_MBR_TYPE_EMPTY:
        return "empty";
    case Y35A_MBR_TYPE_FAT12:
        return "fat12";
    case Y35A_MBR_TYPE_FAT16_SMALL:
        return "fat16_lt32m";
    case Y35A_MBR_TYPE_FAT16:
        return "fat16";
    case Y35A_MBR_TYPE_EXFAT_NTFS:
        return "exfat_or_ntfs";
    case Y35A_MBR_TYPE_FAT32_CHS:
        return "fat32_chs";
    case Y35A_MBR_TYPE_FAT32_LBA:
        return "fat32_lba";
    case Y35A_MBR_TYPE_FAT16_LBA:
        return "fat16_lba";
    case Y35A_MBR_TYPE_LINUX_SWAP:
        return "linux_swap";
    case Y35A_MBR_TYPE_LINUX:
        return "linux";
    case Y35A_MBR_TYPE_LINUX_EXTENDED:
        return "linux_extended";
    case Y35A_MBR_TYPE_LINUX_LVM:
        return "linux_lvm";
    case Y35A_MBR_TYPE_PROTECTIVE_GPT:
        return "protective_gpt";
    case Y35A_MBR_TYPE_EFI_SYSTEM:
        return "efi_system";
    case Y35A_MBR_TYPE_LINUX_RAID:
        return "linux_raid";
    default:
        return "unknown";
    }
}

/* ---- Pure parsers (no I/O) ---------------------------------------------- */

Y35A_SD_CARD_API void y35a_sd_mbr_info_clear(y35a_sd_mbr_info_t *info)
{
    uint32_t i;
    uint32_t j;

    if (info == 0) {
        return;
    }
    info->disk_signature[0] = 0u;
    info->disk_signature[1] = 0u;
    info->disk_signature[2] = 0u;
    info->disk_signature[3] = 0u;
    info->mbr_signature_valid = 0;
    info->protective_gpt = 0;
    info->has_partition = 0;
    info->has_overflow = 0;
    info->has_overrun = 0;
    info->has_beyond_disk = 0;
    for (i = 0; i < Y35A_MBR_ENTRY_COUNT; ++i) {
        y35a_sd_mbr_partition_t *p = &info->parts[i];
        p->boot_indicator = 0u;
        p->type = 0u;
        for (j = 0; j < 3u; ++j) {
            p->start_chs[j] = 0u;
            p->end_chs[j] = 0u;
        }
        p->lba_start = 0u;
        p->sector_count = 0u;
        p->present = 0;
        p->is_fat32 = 0;
        p->is_exfat = 0;
        p->is_linux = 0;
        p->is_protective_gpt = 0;
        p->is_overflow = 0;
        p->is_overrun = 0;
        p->is_beyond_disk = 0;
        p->end_lba = 0u;
    }
}

Y35A_SD_CARD_API void y35a_sd_gpt_header_clear(y35a_sd_gpt_header_t *hdr)
{
    uint32_t i;

    if (hdr == 0) {
        return;
    }
    hdr->header_valid = 0;
    hdr->revision = 0u;
    hdr->header_size = 0u;
    hdr->header_crc32 = 0u;
    hdr->computed_crc32 = 0u;
    hdr->my_lba = 0u;
    hdr->alternate_lba = 0u;
    hdr->first_usable_lba = 0u;
    hdr->last_usable_lba = 0u;
    for (i = 0; i < 16u; ++i) {
        hdr->disk_guid[i] = 0u;
    }
    hdr->entry_lba = 0u;
    hdr->num_entries = 0u;
    hdr->entry_size = 0u;
    hdr->entries_crc32 = 0u;
}

Y35A_SD_CARD_API void y35a_sd_card_info_clear(y35a_sd_card_info_t *info)
{
    if (info == 0) {
        return;
    }
    y35a_sd_mbr_info_clear(&info->mbr);
    info->gpt_present = 0;
    y35a_sd_gpt_header_clear(&info->gpt);
    info->flags = 0u;
}

/*
 * Parse a 512-byte LBA0 sector. mbr is never modified. total_sectors is the
 * medium size (0 = unknown). Returns 0 when out was populated (even if the
 * signature is bad or a partition is flagged), -1 on null arguments.
 *
 * Overflow rule: end_exclusive = lba_start + sector_count, computed in 64
 * bits. When end_exclusive > 2^32 the inclusive end LBA would not fit in 32
 * bits; is_overflow is set, end_lba stays 0 and the wrapped value is never
 * exposed. A protective 0xEE entry with sector_count 0xFFFFFFFF (the usual
 * "whole disk" placeholder) is not treated as beyond the disk. An
 * overflowing partition is still flagged beyond the disk when total_sectors
 * is known and end_exclusive > total_sectors, because that comparison is
 * done in 64 bits and cannot wrap.
 */
Y35A_SD_CARD_API int y35a_sd_parse_mbr(const uint8_t *mbr, uint64_t total_sectors,
                                    y35a_sd_mbr_info_t *out)
{
    uint32_t i;
    uint32_t j;

    if (mbr == 0 || out == 0) {
        return -1;
    }
    y35a_sd_mbr_info_clear(out);
    out->mbr_signature_valid =
        (mbr[Y35A_MBR_SIGNATURE_OFFSET] == 0x55u &&
         mbr[Y35A_MBR_SIGNATURE_OFFSET + 1u] == 0xAAu) ? 1 : 0;
    for (j = 0; j < 4u; ++j) {
        out->disk_signature[j] = mbr[Y35A_MBR_DISK_SIGNATURE_OFFSET + j];
    }

    for (i = 0; i < Y35A_MBR_ENTRY_COUNT; ++i) {
        const uint8_t *e = mbr + Y35A_MBR_TABLE_OFFSET + i * Y35A_MBR_ENTRY_SIZE;
        y35a_sd_mbr_partition_t *p = &out->parts[i];
        uint64_t end_exclusive;
        int whole_disk_placeholder;

        p->boot_indicator = e[0];
        p->start_chs[0] = e[1];
        p->start_chs[1] = e[2];
        p->start_chs[2] = e[3];
        p->type = e[4];
        p->end_chs[0] = e[5];
        p->end_chs[1] = e[6];
        p->end_chs[2] = e[7];
        p->lba_start = y35a_sd_le32(e + 8);
        p->sector_count = y35a_sd_le32(e + 12);
        p->present = (p->type != Y35A_MBR_TYPE_EMPTY) ? 1 : 0;
        p->is_fat32 = y35a_sd_mbr_type_is_fat32(p->type);
        p->is_exfat = y35a_sd_mbr_type_is_exfat(p->type);
        p->is_linux = y35a_sd_mbr_type_is_linux(p->type);
        p->is_protective_gpt = y35a_sd_mbr_type_is_protective_gpt(p->type);

        if (p->present == 0) {
            continue;
        }
        out->has_partition = 1;
        if (p->is_protective_gpt != 0) {
            out->protective_gpt = 1;
        }
        if (p->sector_count == 0u) {
            continue;
        }
        end_exclusive = (uint64_t)p->lba_start + (uint64_t)p->sector_count;
        if (end_exclusive > 0x100000000ULL) {
            p->is_overflow = 1;
            out->has_overflow = 1;
        } else {
            p->end_lba = (uint32_t)(end_exclusive - 1u);
        }
        if (p->lba_start == 0u) {
            p->is_overrun = 1;
            out->has_overrun = 1;
        }
        whole_disk_placeholder =
            (p->is_protective_gpt != 0 &&
             p->sector_count == 0xFFFFFFFFu) ? 1 : 0;
        if (total_sectors != 0u && whole_disk_placeholder == 0 &&
            end_exclusive > total_sectors) {
            p->is_beyond_disk = 1;
            out->has_beyond_disk = 1;
        }
    }
    return 0;
}

/*
 * Find the first present partition of a given type. Returns its index 0..3,
 * or -1 when absent or on null arguments.
 */
Y35A_SD_CARD_API int y35a_sd_mbr_find_partition(const y35a_sd_mbr_info_t *mbr,
                                             uint8_t type)
{
    uint32_t i;

    if (mbr == 0) {
        return -1;
    }
    for (i = 0; i < Y35A_MBR_ENTRY_COUNT; ++i) {
        if (mbr->parts[i].present != 0 && mbr->parts[i].type == type) {
            return (int)i;
        }
    }
    return -1;
}

/*
 * Validate a 512-byte LBA1 GPT header. blk is never modified. total_sectors
 * is the medium size (0 = unknown); when known, the backup header LBA must be
 * the last sector.
 *
 * Checks, in order:
 *   signature "EFI PART"                 -> ERR_GPT_SIGNATURE
 *   92 <= header_size <= 512             -> ERR_GPT_HEADER_SIZE
 *   CRC-32 over header_size bytes with   -> ERR_GPT_CRC32
 *   bytes 16..19 zeroed matches stored
 *   my_lba == 1, alternate_lba >= 2,     -> ERR_GPT_LBA_FIELDS
 *   alternate_lba != my_lba, first_usable >= 2,
 *   first_usable <= last_usable < alternate_lba,
 *   and (total known) alternate_lba == total - 1
 *   entry count/size/lba sane and the    -> ERR_GPT_ENTRY_AREA
 *   entry array [entry_lba, entry_lba + blocks)
 *   lies inside [2, first_usable_lba) and
 *   inside the medium
 *
 * On any error the struct still carries the raw fields read so far and
 * header_valid is 0.
 */
Y35A_SD_CARD_API int y35a_sd_parse_gpt_header(const uint8_t *blk,
                                           uint64_t total_sectors,
                                           y35a_sd_gpt_header_t *out)
{
    uint32_t i;
    uint64_t entry_bytes;
    uint64_t entry_blocks;
    uint64_t entry_end;

    if (blk == 0 || out == 0) {
        return Y35A_SD_CARD_ERR_ARGS;
    }
    y35a_sd_gpt_header_clear(out);
    out->revision = y35a_sd_le32(blk + Y35A_GPT_REVISION_OFFSET);
    out->header_size = y35a_sd_le32(blk + Y35A_GPT_HEADER_SIZE_OFFSET);
    out->header_crc32 = y35a_sd_le32(blk + Y35A_GPT_CRC32_OFFSET);
    out->my_lba = y35a_sd_le64(blk + Y35A_GPT_MY_LBA_OFFSET);
    out->alternate_lba = y35a_sd_le64(blk + Y35A_GPT_ALTERNATE_LBA_OFFSET);
    out->first_usable_lba = y35a_sd_le64(blk + Y35A_GPT_FIRST_USABLE_LBA_OFFSET);
    out->last_usable_lba = y35a_sd_le64(blk + Y35A_GPT_LAST_USABLE_LBA_OFFSET);
    for (i = 0; i < 16u; ++i) {
        out->disk_guid[i] = blk[Y35A_GPT_DISK_GUID_OFFSET + i];
    }
    out->entry_lba = y35a_sd_le64(blk + Y35A_GPT_ENTRY_LBA_OFFSET);
    out->num_entries = y35a_sd_le32(blk + Y35A_GPT_NUM_ENTRIES_OFFSET);
    out->entry_size = y35a_sd_le32(blk + Y35A_GPT_ENTRY_SIZE_OFFSET);
    out->entries_crc32 = y35a_sd_le32(blk + Y35A_GPT_ENTRY_CRC32_OFFSET);

    for (i = 0; i < Y35A_GPT_SIGNATURE_LEN; ++i) {
        if (blk[i] != (uint8_t)Y35A_GPT_SIGNATURE[i]) {
            return Y35A_SD_CARD_ERR_GPT_SIGNATURE;
        }
    }
    if (out->header_size < Y35A_GPT_MIN_HEADER_SIZE ||
        out->header_size > Y35A_GPT_MAX_HEADER_SIZE) {
        return Y35A_SD_CARD_ERR_GPT_HEADER_SIZE;
    }
    out->computed_crc32 = y35a_sd_gpt_header_crc32(blk, out->header_size);
    if (out->computed_crc32 != out->header_crc32) {
        return Y35A_SD_CARD_ERR_GPT_CRC32;
    }
    if (out->my_lba != Y35A_GPT_HEADER_LBA ||
        out->alternate_lba < 2u ||
        out->alternate_lba == out->my_lba ||
        out->first_usable_lba < 2u ||
        out->first_usable_lba > out->last_usable_lba ||
        out->last_usable_lba >= out->alternate_lba) {
        return Y35A_SD_CARD_ERR_GPT_LBA_FIELDS;
    }
    if (total_sectors != 0u) {
        if (total_sectors < 3u ||
            out->alternate_lba != total_sectors - 1u) {
            return Y35A_SD_CARD_ERR_GPT_LBA_FIELDS;
        }
    }
    if (out->num_entries < 1u || out->num_entries > Y35A_GPT_MAX_ENTRIES ||
        out->entry_size < Y35A_GPT_MIN_ENTRY_SIZE ||
        out->entry_size > Y35A_GPT_MAX_ENTRY_SIZE ||
        (out->entry_size % 8u) != 0u ||
        out->entry_lba < 2u) {
        return Y35A_SD_CARD_ERR_GPT_ENTRY_AREA;
    }
    entry_bytes = (uint64_t)out->num_entries * (uint64_t)out->entry_size;
    entry_blocks = (entry_bytes + (Y35A_SD_BLOCK_SIZE - 1u)) / Y35A_SD_BLOCK_SIZE;
    if (out->entry_lba > UINT64_MAX - entry_blocks) {
        return Y35A_SD_CARD_ERR_GPT_ENTRY_AREA;
    }
    entry_end = out->entry_lba + entry_blocks;
    if (entry_end > out->first_usable_lba) {
        return Y35A_SD_CARD_ERR_GPT_ENTRY_AREA;
    }
    if (total_sectors != 0u && entry_end > total_sectors) {
        return Y35A_SD_CARD_ERR_GPT_ENTRY_AREA;
    }
    out->header_valid = 1;
    return Y35A_SD_CARD_OK;
}

/* ---- The only entry point that touches the medium ----------------------- */

/*
 * Read LBA0, parse the MBR, and when the MBR declares a protective GPT
 * (0xEE) read LBA1 and validate the GPT header. No other LBA is ever
 * requested. out is caller-owned and fully initialised on every path.
 *
 * Returns Y35A_SD_CARD_OK, Y35A_SD_CARD_WARN_PARTITION (MBR valid, a
 * partition flag set) or a negative Y35A_SD_CARD_ERR_* code. On a GPT error
 * the MBR fields in out remain populated; on a read error nothing past the
 * failed read is used.
 */
Y35A_SD_CARD_API int y35a_sd_card_parse(y35a_sd_read_block512_fn read_block512,
                                     void *ctx,
                                     y35a_sd_sector_count_fn sector_count,
                                     y35a_sd_card_info_t *out)
{
    uint8_t block[Y35A_SD_BLOCK_SIZE];
    uint64_t total = 0u;
    uint32_t i;
    int has_warn = 0;
    int rc;

    if (out == 0) {
        return Y35A_SD_CARD_ERR_ARGS;
    }
    y35a_sd_card_info_clear(out);
    if (read_block512 == 0) {
        out->flags |= Y35A_SD_CARD_ST_BAD_ARGS;
        return Y35A_SD_CARD_ERR_ARGS;
    }
    if (sector_count != 0) {
        total = sector_count(ctx);
    }
    for (i = 0; i < Y35A_SD_BLOCK_SIZE; ++i) {
        block[i] = 0u;
    }
    if (read_block512(ctx, 0u, block) != 0) {
        out->flags |= Y35A_SD_CARD_ST_MBR_READ_FAILED;
        return Y35A_SD_CARD_ERR_MBR_READ;
    }
    rc = y35a_sd_parse_mbr(block, total, &out->mbr);
    if (rc != 0) {
        out->flags |= Y35A_SD_CARD_ST_BAD_ARGS;
        return Y35A_SD_CARD_ERR_ARGS;
    }
    if (out->mbr.mbr_signature_valid == 0) {
        out->flags |= Y35A_SD_CARD_ST_MBR_SIGNATURE_BAD;
        return Y35A_SD_CARD_ERR_MBR_SIGNATURE;
    }
    out->flags |= Y35A_SD_CARD_ST_MBR_SIGNATURE_OK;
    if (out->mbr.protective_gpt != 0) {
        out->flags |= Y35A_SD_CARD_ST_PROTECTIVE_GPT;
    }
    for (i = 0; i < Y35A_MBR_ENTRY_COUNT; ++i) {
        const y35a_sd_mbr_partition_t *part = &out->mbr.parts[i];
        if (part->present == 0) {
            continue;
        }
        if (part->is_overflow != 0) {
            out->flags |= Y35A_SD_CARD_ST_PARTITION_OVERFLOW;
            has_warn = 1;
        }
        if (part->is_overrun != 0) {
            out->flags |= Y35A_SD_CARD_ST_PARTITION_OVERRUN;
            has_warn = 1;
        }
        if (part->is_beyond_disk != 0) {
            out->flags |= Y35A_SD_CARD_ST_PARTITION_BEYOND_DISK;
            has_warn = 1;
        }
    }
    if (out->mbr.protective_gpt == 0) {
        return (has_warn != 0) ? Y35A_SD_CARD_WARN_PARTITION : Y35A_SD_CARD_OK;
    }

    for (i = 0; i < Y35A_SD_BLOCK_SIZE; ++i) {
        block[i] = 0u;
    }
    if (read_block512(ctx, Y35A_GPT_HEADER_LBA, block) != 0) {
        out->flags |= Y35A_SD_CARD_ST_GPT_READ_FAILED;
        return Y35A_SD_CARD_ERR_GPT_READ;
    }
    rc = y35a_sd_parse_gpt_header(block, total, &out->gpt);
    if (rc != Y35A_SD_CARD_OK) {
        return rc;
    }
    out->gpt_present = 1;
    out->flags |= Y35A_SD_CARD_ST_GPT_VALID;
    return (has_warn != 0) ? Y35A_SD_CARD_WARN_PARTITION : Y35A_SD_CARD_OK;
}

#ifdef __cplusplus
} /* extern "C" */
#endif

#endif /* Y35A_SD_CARD_MBR_RO_V1_H */
