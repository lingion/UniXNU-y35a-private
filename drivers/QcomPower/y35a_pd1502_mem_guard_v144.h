#ifndef Y35A_PD1502_MEM_GUARD_V144_H
#define Y35A_PD1502_MEM_GUARD_V144_H

/*
 * PD1502 single-source DMA memory guard, v144.
 * Ranges are copied from pd1502-phys-memmap.json (2027-01-02, offline, read-only).
 * UNVERIFIED_DT_FIELD marks a value that has no matching dtsi/dtb10 field.
 * Pure functions only: no MMIO, no heap, no floating point, no mutable globals.
 * Error codes: -5510 .. -5519.
 */

#include <stddef.h>
#include <stdint.h>

#if defined(__cplusplus)
#define Y35A_PD1502_MEM_STATIC_ASSERT(cond, msg) static_assert((cond), msg)
#else
#define Y35A_PD1502_MEM_STATIC_ASSERT(cond, msg) _Static_assert((cond), msg)
#endif

#define Y35A_PD1502_MEM_OK                        0
#define Y35A_PD1502_MEM_ERR_ZERO_SIZE             (-5510)
#define Y35A_PD1502_MEM_ERR_OVERFLOW              (-5511)
#define Y35A_PD1502_MEM_ERR_ALIGN                 (-5512)
#define Y35A_PD1502_MEM_ERR_RESERVED_OVERLAP      (-5513)
#define Y35A_PD1502_MEM_ERR_WCNSS_OUTSIDE_SELF    (-5514)
#define Y35A_PD1502_MEM_ERR_OUTSIDE_RAM           (-5515)
#define Y35A_PD1502_MEM_ERR_BAD_OWNER             (-5516)
#define Y35A_PD1502_MEM_ERR_TABLE_OVERLAP         (-5517)
#define Y35A_PD1502_MEM_ERR_TABLE_INVALID         (-5518)
#define Y35A_PD1502_MEM_ERR_RESERVED              (-5519)

#define Y35A_PD1502_DMA_OWNER_GPU                 1u
#define Y35A_PD1502_DMA_OWNER_CAM                 2u
#define Y35A_PD1502_DMA_OWNER_AUDIO               3u
#define Y35A_PD1502_DMA_OWNER_WCNSS               4u

/* RAM container. BASE is verified in msm8916.dtsi:28. SIZE 2 GiB is UNVERIFIED_DT_FIELD (both DTS reg sizes are 0). */
#define Y35A_PD1502_MEM_RAM_BASE                  0x80000000ULL
#define Y35A_PD1502_MEM_RAM_END                   0x100000000ULL

#define Y35A_PD1502_MEM_REGION_COUNT              14

/* FB_cont_splash_mem: dtb10-3a9aa2f.dts:8609. FB identity is by label only, UNVERIFIED. */
#define Y35A_PD1502_MEM_FB_START                  0x83000000ULL
#define Y35A_PD1502_MEM_FB_END                    0x84400000ULL
#define Y35A_PD1502_MEM_FB_BYTES                  20971520ULL
/* PRAM: UNVERIFIED_DT_FIELD (user-given, no match in dtb10 or msm8916.dtsi). */
#define Y35A_PD1502_MEM_PRAM_START                0x859E0000ULL
#define Y35A_PD1502_MEM_PRAM_END                  0x859F1000ULL
#define Y35A_PD1502_MEM_PRAM_BYTES                69632ULL
/* TZ_APPS: msm8916.dtsi:37. */
#define Y35A_PD1502_MEM_TZ_APPS_START             0x86000000ULL
#define Y35A_PD1502_MEM_TZ_APPS_END               0x86300000ULL
#define Y35A_PD1502_MEM_TZ_APPS_BYTES             3145728ULL
/* SMEM: msm8916.dtsi:43 and dtb10-3a9aa2f.dts:5593 agree. */
#define Y35A_PD1502_MEM_SMEM_START                0x86300000ULL
#define Y35A_PD1502_MEM_SMEM_END                  0x86400000ULL
#define Y35A_PD1502_MEM_SMEM_BYTES                1048576ULL
/* HYPERVISOR: msm8916.dtsi:51. */
#define Y35A_PD1502_MEM_HYPERVISOR_START          0x86400000ULL
#define Y35A_PD1502_MEM_HYPERVISOR_END            0x86500000ULL
#define Y35A_PD1502_MEM_HYPERVISOR_BYTES          1048576ULL
/* TZ: msm8916.dtsi:56. */
#define Y35A_PD1502_MEM_TZ_START                  0x86500000ULL
#define Y35A_PD1502_MEM_TZ_END                    0x86680000ULL
#define Y35A_PD1502_MEM_TZ_BYTES                  1572864ULL
/* RESERVED_86680000: msm8916.dtsi:61. Purpose label UNVERIFIED_DT_FIELD. */
#define Y35A_PD1502_MEM_RESERVED_86680000_START   0x86680000ULL
#define Y35A_PD1502_MEM_RESERVED_86680000_END     0x86700000ULL
#define Y35A_PD1502_MEM_RESERVED_86680000_BYTES   524288ULL
/* RMTFS: msm8916.dtsi:67. */
#define Y35A_PD1502_MEM_RMTFS_START               0x86700000ULL
#define Y35A_PD1502_MEM_RMTFS_END                 0x867E0000ULL
#define Y35A_PD1502_MEM_RMTFS_BYTES               917504ULL
/* RFSA: msm8916.dtsi:74. */
#define Y35A_PD1502_MEM_RFSA_START                0x867E0000ULL
#define Y35A_PD1502_MEM_RFSA_END                  0x86800000ULL
#define Y35A_PD1502_MEM_RFSA_BYTES                131072ULL
/* MODEM_ADSP: dtb10-3a9aa2f.dts:8573. Base agrees with dtsi mpss base, size is dtb10-only. */
#define Y35A_PD1502_MEM_MODEM_ADSP_START          0x86800000ULL
#define Y35A_PD1502_MEM_MODEM_ADSP_END            0x8BD00000ULL
#define Y35A_PD1502_MEM_MODEM_ADSP_BYTES          89128960ULL
/* WCNSS_PERIPHERAL: dtb10-3a9aa2f.dts:8583, bound at dtb10:8027. Base is fixed in dtb10 and dynamic in dtsi. */
#define Y35A_PD1502_MEM_WCNSS_START               0x8BD00000ULL
#define Y35A_PD1502_MEM_WCNSS_END                 0x8C300000ULL
#define Y35A_PD1502_MEM_WCNSS_BYTES               6291456ULL
/* MBA_ELF: structural PT_LOAD span from mba-cmnlib-audit.json. No signature check. */
#define Y35A_PD1502_MEM_MBA_ELF_START             0x8EA00000ULL
#define Y35A_PD1502_MEM_MBA_ELF_END               0x8EA4C000ULL
#define Y35A_PD1502_MEM_MBA_ELF_BYTES             311296ULL
/* PSTORE: dtb10-3a9aa2f.dts:5022. */
#define Y35A_PD1502_MEM_PSTORE_START              0x9FF00000ULL
#define Y35A_PD1502_MEM_PSTORE_END                0xA0000000ULL
#define Y35A_PD1502_MEM_PSTORE_BYTES              1048576ULL
/* XNU_RAM: UNVERIFIED_DT_FIELD (user-given, no match in dtb10 or msm8916.dtsi). */
#define Y35A_PD1502_MEM_XNU_RAM_START             0xA0000000ULL
#define Y35A_PD1502_MEM_XNU_RAM_END               0xA9408000ULL
#define Y35A_PD1502_MEM_XNU_RAM_BYTES             155222016ULL

/* external_image is the contiguous tile union TZ_APPS..RFSA (dtsi and dtb10 agree). It is a derived view, not a table entry. */
#define Y35A_PD1502_MEM_EXTERNAL_IMAGE_START      0x86000000ULL
#define Y35A_PD1502_MEM_EXTERNAL_IMAGE_END        0x86800000ULL

#define Y35A_PD1502_MEM_REGION_STATIC_CHECK(label, start, end, bytes) \
    Y35A_PD1502_MEM_STATIC_ASSERT(((start) < (end)) && (((end) - (start)) == (bytes)), label " region order or size mismatch")

Y35A_PD1502_MEM_REGION_STATIC_CHECK("FB_cont_splash_mem", Y35A_PD1502_MEM_FB_START, Y35A_PD1502_MEM_FB_END, Y35A_PD1502_MEM_FB_BYTES);
Y35A_PD1502_MEM_REGION_STATIC_CHECK("PRAM", Y35A_PD1502_MEM_PRAM_START, Y35A_PD1502_MEM_PRAM_END, Y35A_PD1502_MEM_PRAM_BYTES);
Y35A_PD1502_MEM_REGION_STATIC_CHECK("TZ_APPS", Y35A_PD1502_MEM_TZ_APPS_START, Y35A_PD1502_MEM_TZ_APPS_END, Y35A_PD1502_MEM_TZ_APPS_BYTES);
Y35A_PD1502_MEM_REGION_STATIC_CHECK("SMEM", Y35A_PD1502_MEM_SMEM_START, Y35A_PD1502_MEM_SMEM_END, Y35A_PD1502_MEM_SMEM_BYTES);
Y35A_PD1502_MEM_REGION_STATIC_CHECK("HYPERVISOR", Y35A_PD1502_MEM_HYPERVISOR_START, Y35A_PD1502_MEM_HYPERVISOR_END, Y35A_PD1502_MEM_HYPERVISOR_BYTES);
Y35A_PD1502_MEM_REGION_STATIC_CHECK("TZ", Y35A_PD1502_MEM_TZ_START, Y35A_PD1502_MEM_TZ_END, Y35A_PD1502_MEM_TZ_BYTES);
Y35A_PD1502_MEM_REGION_STATIC_CHECK("RESERVED_86680000", Y35A_PD1502_MEM_RESERVED_86680000_START, Y35A_PD1502_MEM_RESERVED_86680000_END, Y35A_PD1502_MEM_RESERVED_86680000_BYTES);
Y35A_PD1502_MEM_REGION_STATIC_CHECK("RMTFS", Y35A_PD1502_MEM_RMTFS_START, Y35A_PD1502_MEM_RMTFS_END, Y35A_PD1502_MEM_RMTFS_BYTES);
Y35A_PD1502_MEM_REGION_STATIC_CHECK("RFSA", Y35A_PD1502_MEM_RFSA_START, Y35A_PD1502_MEM_RFSA_END, Y35A_PD1502_MEM_RFSA_BYTES);
Y35A_PD1502_MEM_REGION_STATIC_CHECK("MODEM_ADSP", Y35A_PD1502_MEM_MODEM_ADSP_START, Y35A_PD1502_MEM_MODEM_ADSP_END, Y35A_PD1502_MEM_MODEM_ADSP_BYTES);
Y35A_PD1502_MEM_REGION_STATIC_CHECK("WCNSS_PERIPHERAL", Y35A_PD1502_MEM_WCNSS_START, Y35A_PD1502_MEM_WCNSS_END, Y35A_PD1502_MEM_WCNSS_BYTES);
Y35A_PD1502_MEM_REGION_STATIC_CHECK("MBA_ELF", Y35A_PD1502_MEM_MBA_ELF_START, Y35A_PD1502_MEM_MBA_ELF_END, Y35A_PD1502_MEM_MBA_ELF_BYTES);
Y35A_PD1502_MEM_REGION_STATIC_CHECK("PSTORE", Y35A_PD1502_MEM_PSTORE_START, Y35A_PD1502_MEM_PSTORE_END, Y35A_PD1502_MEM_PSTORE_BYTES);
Y35A_PD1502_MEM_REGION_STATIC_CHECK("XNU_RAM", Y35A_PD1502_MEM_XNU_RAM_START, Y35A_PD1502_MEM_XNU_RAM_END, Y35A_PD1502_MEM_XNU_RAM_BYTES);

Y35A_PD1502_MEM_STATIC_ASSERT(Y35A_PD1502_MEM_TZ_APPS_END == Y35A_PD1502_MEM_SMEM_START, "external_image chain gap TZ_APPS/SMEM");
Y35A_PD1502_MEM_STATIC_ASSERT(Y35A_PD1502_MEM_SMEM_END == Y35A_PD1502_MEM_HYPERVISOR_START, "external_image chain gap SMEM/HYPERVISOR");
Y35A_PD1502_MEM_STATIC_ASSERT(Y35A_PD1502_MEM_HYPERVISOR_END == Y35A_PD1502_MEM_TZ_START, "external_image chain gap HYPERVISOR/TZ");
Y35A_PD1502_MEM_STATIC_ASSERT(Y35A_PD1502_MEM_TZ_END == Y35A_PD1502_MEM_RESERVED_86680000_START, "external_image chain gap TZ/RESERVED");
Y35A_PD1502_MEM_STATIC_ASSERT(Y35A_PD1502_MEM_RESERVED_86680000_END == Y35A_PD1502_MEM_RMTFS_START, "external_image chain gap RESERVED/RMTFS");
Y35A_PD1502_MEM_STATIC_ASSERT(Y35A_PD1502_MEM_RMTFS_END == Y35A_PD1502_MEM_RFSA_START, "external_image chain gap RMTFS/RFSA");
Y35A_PD1502_MEM_STATIC_ASSERT(Y35A_PD1502_MEM_RFSA_END == Y35A_PD1502_MEM_MODEM_ADSP_START, "external_image chain gap RFSA/MODEM_ADSP");
Y35A_PD1502_MEM_STATIC_ASSERT(Y35A_PD1502_MEM_TZ_APPS_START == Y35A_PD1502_MEM_EXTERNAL_IMAGE_START, "external_image start mismatch");
Y35A_PD1502_MEM_STATIC_ASSERT(Y35A_PD1502_MEM_RFSA_END == Y35A_PD1502_MEM_EXTERNAL_IMAGE_END, "external_image end mismatch");
Y35A_PD1502_MEM_STATIC_ASSERT(Y35A_PD1502_MEM_RAM_BASE < Y35A_PD1502_MEM_RAM_END, "RAM container order");
Y35A_PD1502_MEM_STATIC_ASSERT(Y35A_PD1502_MEM_REGION_COUNT == 14, "PD1502 region count must be 14");

struct y35a_pd1502_mem_region {
    const char *name;
    uint64_t start;
    uint64_t end_exclusive;
    uint64_t bytes;
    int wcnss_self;
};

static inline const struct y35a_pd1502_mem_region *y35a_pd1502_mem_regions(void)
{
    static const struct y35a_pd1502_mem_region regions[Y35A_PD1502_MEM_REGION_COUNT] = {
        {"FB_cont_splash_mem", Y35A_PD1502_MEM_FB_START, Y35A_PD1502_MEM_FB_END, Y35A_PD1502_MEM_FB_BYTES, 0},
        {"PRAM", Y35A_PD1502_MEM_PRAM_START, Y35A_PD1502_MEM_PRAM_END, Y35A_PD1502_MEM_PRAM_BYTES, 0},
        {"TZ_APPS", Y35A_PD1502_MEM_TZ_APPS_START, Y35A_PD1502_MEM_TZ_APPS_END, Y35A_PD1502_MEM_TZ_APPS_BYTES, 0},
        {"SMEM", Y35A_PD1502_MEM_SMEM_START, Y35A_PD1502_MEM_SMEM_END, Y35A_PD1502_MEM_SMEM_BYTES, 0},
        {"HYPERVISOR", Y35A_PD1502_MEM_HYPERVISOR_START, Y35A_PD1502_MEM_HYPERVISOR_END, Y35A_PD1502_MEM_HYPERVISOR_BYTES, 0},
        {"TZ", Y35A_PD1502_MEM_TZ_START, Y35A_PD1502_MEM_TZ_END, Y35A_PD1502_MEM_TZ_BYTES, 0},
        {"RESERVED_86680000", Y35A_PD1502_MEM_RESERVED_86680000_START, Y35A_PD1502_MEM_RESERVED_86680000_END, Y35A_PD1502_MEM_RESERVED_86680000_BYTES, 0},
        {"RMTFS", Y35A_PD1502_MEM_RMTFS_START, Y35A_PD1502_MEM_RMTFS_END, Y35A_PD1502_MEM_RMTFS_BYTES, 0},
        {"RFSA", Y35A_PD1502_MEM_RFSA_START, Y35A_PD1502_MEM_RFSA_END, Y35A_PD1502_MEM_RFSA_BYTES, 0},
        {"MODEM_ADSP", Y35A_PD1502_MEM_MODEM_ADSP_START, Y35A_PD1502_MEM_MODEM_ADSP_END, Y35A_PD1502_MEM_MODEM_ADSP_BYTES, 0},
        {"WCNSS_PERIPHERAL", Y35A_PD1502_MEM_WCNSS_START, Y35A_PD1502_MEM_WCNSS_END, Y35A_PD1502_MEM_WCNSS_BYTES, 1},
        {"MBA_ELF", Y35A_PD1502_MEM_MBA_ELF_START, Y35A_PD1502_MEM_MBA_ELF_END, Y35A_PD1502_MEM_MBA_ELF_BYTES, 0},
        {"PSTORE", Y35A_PD1502_MEM_PSTORE_START, Y35A_PD1502_MEM_PSTORE_END, Y35A_PD1502_MEM_PSTORE_BYTES, 0},
        {"XNU_RAM", Y35A_PD1502_MEM_XNU_RAM_START, Y35A_PD1502_MEM_XNU_RAM_END, Y35A_PD1502_MEM_XNU_RAM_BYTES, 0}
    };
    return regions;
}

static inline int y35a_pd1502_mem_is_pow2(uint64_t value)
{
    return value != 0u && (value & (value - 1u)) == 0u;
}

static inline int y35a_pd1502_mem_owner_valid(uint32_t owner_tag)
{
    return owner_tag == Y35A_PD1502_DMA_OWNER_GPU ||
           owner_tag == Y35A_PD1502_DMA_OWNER_CAM ||
           owner_tag == Y35A_PD1502_DMA_OWNER_AUDIO ||
           owner_tag == Y35A_PD1502_DMA_OWNER_WCNSS;
}

static inline int y35a_pd1502_mem_overlaps(uint64_t a_start, uint64_t a_end, uint64_t b_start, uint64_t b_end)
{
    return (a_start < b_end) && (b_start < a_end);
}

/* Runtime gate 1: table self-check. Runs inside every DMA check, so a corrupt table cannot admit a range. */
static inline int y35a_pd1502_mem_table_selfcheck(void)
{
    const struct y35a_pd1502_mem_region *regions = y35a_pd1502_mem_regions();
    size_t i;
    size_t j;
    size_t wcnss_count = 0;
    for (i = 0; i < Y35A_PD1502_MEM_REGION_COUNT; ++i) {
        if (regions[i].name == NULL) {
            return Y35A_PD1502_MEM_ERR_TABLE_INVALID;
        }
        if (regions[i].start >= regions[i].end_exclusive) {
            return Y35A_PD1502_MEM_ERR_TABLE_INVALID;
        }
        if (regions[i].end_exclusive - regions[i].start != regions[i].bytes) {
            return Y35A_PD1502_MEM_ERR_TABLE_INVALID;
        }
        if (regions[i].start < Y35A_PD1502_MEM_RAM_BASE || regions[i].end_exclusive > Y35A_PD1502_MEM_RAM_END) {
            return Y35A_PD1502_MEM_ERR_TABLE_INVALID;
        }
        if (regions[i].wcnss_self) {
            wcnss_count++;
        }
    }
    if (wcnss_count != 1u) {
        return Y35A_PD1502_MEM_ERR_TABLE_INVALID;
    }
    for (i = 0; i < Y35A_PD1502_MEM_REGION_COUNT; ++i) {
        for (j = i + 1u; j < Y35A_PD1502_MEM_REGION_COUNT; ++j) {
            if (y35a_pd1502_mem_overlaps(regions[i].start, regions[i].end_exclusive,
                                         regions[j].start, regions[j].end_exclusive)) {
                return Y35A_PD1502_MEM_ERR_TABLE_OVERLAP;
            }
        }
    }
    return Y35A_PD1502_MEM_OK;
}

/*
 * Runtime gate 2: per-request DMA range check.
 * Order: table gate, zero size, owner, 64-bit overflow, alignment, RAM container,
 * WCNSS self-window, then zero-byte overlap against every reserved region.
 * Only owner WCNSS may use the WCNSS_PERIPHERAL region, and only inside it.
 */
static inline int y35a_pd1502_mem_check_dma_range(uint64_t base, uint64_t size, uint64_t align, uint32_t owner_tag)
{
    const struct y35a_pd1502_mem_region *regions;
    uint64_t end;
    size_t i;
    int gate = y35a_pd1502_mem_table_selfcheck();
    if (gate != Y35A_PD1502_MEM_OK) {
        return gate;
    }
    if (size == 0u) {
        return Y35A_PD1502_MEM_ERR_ZERO_SIZE;
    }
    if (!y35a_pd1502_mem_owner_valid(owner_tag)) {
        return Y35A_PD1502_MEM_ERR_BAD_OWNER;
    }
    if (base > 0xFFFFFFFFFFFFFFFFULL - size) {
        return Y35A_PD1502_MEM_ERR_OVERFLOW;
    }
    end = base + size;
    if (!y35a_pd1502_mem_is_pow2(align) || (base & (align - 1u)) != 0u) {
        return Y35A_PD1502_MEM_ERR_ALIGN;
    }
    if (base < Y35A_PD1502_MEM_RAM_BASE || end > Y35A_PD1502_MEM_RAM_END) {
        return Y35A_PD1502_MEM_ERR_OUTSIDE_RAM;
    }
    if (owner_tag == Y35A_PD1502_DMA_OWNER_WCNSS) {
        if (base < Y35A_PD1502_MEM_WCNSS_START || end > Y35A_PD1502_MEM_WCNSS_END) {
            return Y35A_PD1502_MEM_ERR_WCNSS_OUTSIDE_SELF;
        }
    }
    regions = y35a_pd1502_mem_regions();
    for (i = 0; i < Y35A_PD1502_MEM_REGION_COUNT; ++i) {
        if (owner_tag == Y35A_PD1502_DMA_OWNER_WCNSS && regions[i].wcnss_self) {
            continue;
        }
        if (y35a_pd1502_mem_overlaps(base, end, regions[i].start, regions[i].end_exclusive)) {
            return Y35A_PD1502_MEM_ERR_RESERVED_OVERLAP;
        }
    }
    return Y35A_PD1502_MEM_OK;
}

#endif
