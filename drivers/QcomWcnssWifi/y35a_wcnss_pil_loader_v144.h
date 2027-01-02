/*
 * WCNSS PIL segment loader, v144 (host-checkable, default-off).
 * Validates a PAS-style ELF32 MDT header and relocates its PT_LOAD segments
 * into a peripheral carveout. Zero direct MMIO, zero float, no heap.
 * All memory writes go through caller-supplied copy/zero callbacks.
 * Gate: load and unload need Y35A_WCNSS_PIL_LOADER_V144_ENABLE==1 at compile
 * time AND ctx.armed == Y35A_WCNSS_PIL_V144_ARM_TOKEN at run time.
 * build_plan is pure validation: it never calls the callbacks.
 */
#ifndef Y35A_WCNSS_PIL_LOADER_V144_H
#define Y35A_WCNSS_PIL_LOADER_V144_H

#include <stddef.h>
#include <stdint.h>

#ifndef Y35A_WCNSS_PIL_LOADER_V144_ENABLE
#define Y35A_WCNSS_PIL_LOADER_V144_ENABLE 0
#endif

#define Y35A_WCNSS_PIL_V144_ARM_TOKEN (0x35A1E144u)

#define Y35A_WCNSS_PIL_V144_ERR_DISARMED (-5200)
#define Y35A_WCNSS_PIL_V144_ERR_BAD_ARG (-5201)
#define Y35A_WCNSS_PIL_V144_ERR_BAD_ELF (-5202)
#define Y35A_WCNSS_PIL_V144_ERR_BAD_PHDR (-5203)
#define Y35A_WCNSS_PIL_V144_ERR_BAD_BLOB (-5204)
#define Y35A_WCNSS_PIL_V144_ERR_OUT_OF_CARVEOUT (-5205)
#define Y35A_WCNSS_PIL_V144_ERR_XNU_OVERLAP (-5206)
#define Y35A_WCNSS_PIL_V144_ERR_SEG_CONFLICT (-5207)
#define Y35A_WCNSS_PIL_V144_ERR_ALIGN (-5208)
#define Y35A_WCNSS_PIL_V144_ERR_CALLBACK (-5209)
#define Y35A_WCNSS_PIL_V144_ERR_LINK_WINDOW (-5199)
#define Y35A_WCNSS_PIL_V144_ERR_PAS6_WINDOW (-5179)

#define Y35A_WCNSS_PIL_V144_LINK_BASE (0x8b600000u)
#define Y35A_WCNSS_PIL_V144_LINK_END (0x8bc00000u)
#define Y35A_WCNSS_PIL_V144_PAS6_BASE (0x8bd00000u)
#define Y35A_WCNSS_PIL_V144_RESERVE_SIZE (0x00600000u)
#define Y35A_WCNSS_PIL_V144_SETUP_SIZE (0x005e0000u)

#define Y35A_WCNSS_PIL_V144_ELF_HEADER_SIZE (52u)
#define Y35A_WCNSS_PIL_V144_PHDR_SIZE (32u)
#define Y35A_WCNSS_PIL_V144_PHNUM_MAX (12u)
#define Y35A_WCNSS_PIL_V144_PAGE_SIZE (4096u)
#define Y35A_WCNSS_PIL_V144_PT_LOAD (1u)
#define Y35A_WCNSS_PIL_V144_PF_RELOC (0x08000000u)
#define Y35A_WCNSS_PIL_V144_PF_HASH_MASK (0x07000000u)
#define Y35A_WCNSS_PIL_V144_PF_HASH (0x02000000u)

typedef struct y35a_wcnss_pil_v144_blob {
    const uint8_t *data;
    uint32_t len;
} y35a_wcnss_pil_v144_blob;

typedef struct y35a_wcnss_pil_v144_seg {
    uint32_t index;
    uint32_t paddr;
    uint32_t dst;
    uint32_t filesz;
    uint32_t memsz;
    uint32_t align;
    y35a_wcnss_pil_v144_blob blob;
} y35a_wcnss_pil_v144_seg;

typedef struct y35a_wcnss_pil_v144_plan {
    uint32_t count;
    uint32_t span;
    y35a_wcnss_pil_v144_seg seg[Y35A_WCNSS_PIL_V144_PHNUM_MAX];
} y35a_wcnss_pil_v144_plan;

typedef int (*y35a_wcnss_pil_v144_copy_fn)(void *user, uint32_t dst, const uint8_t *src, uint32_t len);
typedef int (*y35a_wcnss_pil_v144_zero_fn)(void *user, uint32_t dst, uint32_t len);

typedef struct y35a_wcnss_pil_v144_ctx {
    uint32_t armed;
    uint32_t carveout_base;
    uint32_t carveout_size;
    uint32_t xnu_base;
    uint32_t xnu_size;
    uint32_t mem_phys;
    y35a_wcnss_pil_v144_copy_fn copy;
    y35a_wcnss_pil_v144_zero_fn zero;
    void *user;
} y35a_wcnss_pil_v144_ctx;

static inline int y35a_wcnss_pil_v144_arm(y35a_wcnss_pil_v144_ctx *ctx, uint32_t token)
{
    if (ctx == NULL) {
        return Y35A_WCNSS_PIL_V144_ERR_BAD_ARG;
    }
    if (token != Y35A_WCNSS_PIL_V144_ARM_TOKEN) {
        ctx->armed = 0u;
        return Y35A_WCNSS_PIL_V144_ERR_DISARMED;
    }
    ctx->armed = Y35A_WCNSS_PIL_V144_ARM_TOKEN;
    return 0;
}

static inline int y35a_wcnss_pil_v144_gate_open(const y35a_wcnss_pil_v144_ctx *ctx)
{
#if Y35A_WCNSS_PIL_LOADER_V144_ENABLE == 1
    return ctx != NULL && ctx->armed == Y35A_WCNSS_PIL_V144_ARM_TOKEN;
#else
    (void)ctx;
    return 0;
#endif
}

static inline uint32_t y35a_wcnss_pil_v144_le16(const uint8_t *p)
{
    return (uint32_t)p[0] | ((uint32_t)p[1] << 8);
}

static inline uint32_t y35a_wcnss_pil_v144_le32(const uint8_t *p)
{
    return (uint32_t)p[0] | ((uint32_t)p[1] << 8) | ((uint32_t)p[2] << 16) | ((uint32_t)p[3] << 24);
}

static inline int y35a_wcnss_pil_v144_is_pow2(uint32_t value)
{
    return value != 0u && (value & (value - 1u)) == 0u;
}

static inline int y35a_wcnss_pil_v144_build_plan(
    const y35a_wcnss_pil_v144_ctx *ctx,
    const uint8_t *mdt,
    uint32_t mdt_len,
    const y35a_wcnss_pil_v144_blob *blobs,
    y35a_wcnss_pil_v144_plan *out)
{
    uint64_t carve_end;
    uint64_t min_paddr = UINT64_MAX;
    uint64_t max_end = 0u;
    uint64_t phoff;
    uint64_t span;
    uint32_t phnum;
    uint32_t reloc_seen = 0u;
    uint32_t i;
    uint32_t k;
    uint32_t a;
    uint32_t b;

    if (ctx == NULL || mdt == NULL || blobs == NULL || out == NULL) {
        return Y35A_WCNSS_PIL_V144_ERR_BAD_ARG;
    }
    if (ctx->carveout_size == 0u || (uint64_t)ctx->carveout_base + ctx->carveout_size > UINT32_MAX + 1ull) {
        return Y35A_WCNSS_PIL_V144_ERR_BAD_ARG;
    }
    carve_end = (uint64_t)ctx->carveout_base + ctx->carveout_size;
    if (ctx->mem_phys < ctx->carveout_base || (uint64_t)ctx->mem_phys >= carve_end) {
        return Y35A_WCNSS_PIL_V144_ERR_OUT_OF_CARVEOUT;
    }

    out->count = 0u;
    out->span = 0u;

    if (mdt_len < Y35A_WCNSS_PIL_V144_ELF_HEADER_SIZE) {
        return Y35A_WCNSS_PIL_V144_ERR_BAD_ELF;
    }
    if (mdt[0] != 0x7f || mdt[1] != 0x45 || mdt[2] != 0x4c || mdt[3] != 0x46) {
        return Y35A_WCNSS_PIL_V144_ERR_BAD_ELF;
    }
    if (mdt[4] != 1 || mdt[5] != 1 || mdt[6] != 1) {
        return Y35A_WCNSS_PIL_V144_ERR_BAD_ELF;
    }
    if (y35a_wcnss_pil_v144_le16(mdt + 16) != 2u || y35a_wcnss_pil_v144_le16(mdt + 18) != 40u) {
        return Y35A_WCNSS_PIL_V144_ERR_BAD_ELF;
    }
    if (y35a_wcnss_pil_v144_le16(mdt + 42) != Y35A_WCNSS_PIL_V144_PHDR_SIZE) {
        return Y35A_WCNSS_PIL_V144_ERR_BAD_ELF;
    }

    phoff = y35a_wcnss_pil_v144_le32(mdt + 28);
    phnum = y35a_wcnss_pil_v144_le16(mdt + 44);
    if (phnum == 0u || phnum > Y35A_WCNSS_PIL_V144_PHNUM_MAX) {
        return Y35A_WCNSS_PIL_V144_ERR_BAD_PHDR;
    }
    if (phoff < Y35A_WCNSS_PIL_V144_ELF_HEADER_SIZE ||
        phoff + (uint64_t)phnum * Y35A_WCNSS_PIL_V144_PHDR_SIZE > mdt_len) {
        return Y35A_WCNSS_PIL_V144_ERR_BAD_PHDR;
    }

    for (i = 0u; i < phnum; ++i) {
        const uint8_t *ph = mdt + phoff + (uint64_t)i * Y35A_WCNSS_PIL_V144_PHDR_SIZE;
        uint32_t type = y35a_wcnss_pil_v144_le32(ph + 0);
        uint32_t paddr = y35a_wcnss_pil_v144_le32(ph + 12);
        uint32_t filesz = y35a_wcnss_pil_v144_le32(ph + 16);
        uint32_t memsz = y35a_wcnss_pil_v144_le32(ph + 20);
        uint32_t flags = y35a_wcnss_pil_v144_le32(ph + 24);
        uint32_t align = y35a_wcnss_pil_v144_le32(ph + 28);
        int has_blob = blobs[i].data != NULL || blobs[i].len != 0u;
        y35a_wcnss_pil_v144_seg *seg;

        if (type != Y35A_WCNSS_PIL_V144_PT_LOAD || memsz == 0u ||
            (flags & Y35A_WCNSS_PIL_V144_PF_HASH_MASK) == Y35A_WCNSS_PIL_V144_PF_HASH) {
            if (has_blob) {
                return Y35A_WCNSS_PIL_V144_ERR_BAD_BLOB;
            }
            continue;
        }
        if (filesz > memsz) {
            return Y35A_WCNSS_PIL_V144_ERR_BAD_PHDR;
        }
        if ((uint64_t)paddr < Y35A_WCNSS_PIL_V144_LINK_BASE ||
            (uint64_t)paddr + memsz > Y35A_WCNSS_PIL_V144_LINK_END) {
            return Y35A_WCNSS_PIL_V144_ERR_LINK_WINDOW;
        }
        if (align == 0u) {
            align = 1u;
        }
        if (!y35a_wcnss_pil_v144_is_pow2(align) || (paddr % align) != 0u) {
            return Y35A_WCNSS_PIL_V144_ERR_BAD_PHDR;
        }
        if (filesz == 0u) {
            if (has_blob) {
                return Y35A_WCNSS_PIL_V144_ERR_BAD_BLOB;
            }
        } else if (blobs[i].data == NULL || blobs[i].len != filesz) {
            return Y35A_WCNSS_PIL_V144_ERR_BAD_BLOB;
        }
        if (out->count >= Y35A_WCNSS_PIL_V144_PHNUM_MAX) {
            return Y35A_WCNSS_PIL_V144_ERR_BAD_PHDR;
        }
        if ((flags & Y35A_WCNSS_PIL_V144_PF_RELOC) != 0u) {
            reloc_seen = 1u;
        }
        seg = &out->seg[out->count];
        seg->index = i;
        seg->paddr = paddr;
        seg->dst = 0u;
        seg->filesz = filesz;
        seg->memsz = memsz;
        seg->align = align;
        seg->blob = blobs[i];
        out->count += 1u;
        if ((uint64_t)paddr < min_paddr) {
            min_paddr = paddr;
        }
        if ((uint64_t)paddr + memsz > max_end) {
            max_end = (uint64_t)paddr + memsz;
        }
    }

    if (out->count == 0u || reloc_seen == 0u) {
        return Y35A_WCNSS_PIL_V144_ERR_BAD_PHDR;
    }

    span = ((max_end + Y35A_WCNSS_PIL_V144_PAGE_SIZE - 1u) / Y35A_WCNSS_PIL_V144_PAGE_SIZE) *
           Y35A_WCNSS_PIL_V144_PAGE_SIZE - min_paddr;
    if (span > Y35A_WCNSS_PIL_V144_SETUP_SIZE) {
        return Y35A_WCNSS_PIL_V144_ERR_PAS6_WINDOW;
    }
    if ((uint64_t)ctx->mem_phys + span > carve_end) {
        return Y35A_WCNSS_PIL_V144_ERR_OUT_OF_CARVEOUT;
    }
    out->span = (uint32_t)span;

    for (k = 0u; k < out->count; ++k) {
        y35a_wcnss_pil_v144_seg *seg = &out->seg[k];
        uint64_t dst = (uint64_t)ctx->mem_phys + ((uint64_t)seg->paddr - min_paddr);
        uint64_t dst_end = dst + seg->memsz;

        if (dst < Y35A_WCNSS_PIL_V144_PAS6_BASE) {
            return Y35A_WCNSS_PIL_V144_ERR_PAS6_WINDOW;
        }
        if (dst_end > Y35A_WCNSS_PIL_V144_PAS6_BASE + Y35A_WCNSS_PIL_V144_RESERVE_SIZE) {
            return Y35A_WCNSS_PIL_V144_ERR_PAS6_WINDOW;
        }
        if (dst < ctx->carveout_base || dst_end > carve_end) {
            return Y35A_WCNSS_PIL_V144_ERR_OUT_OF_CARVEOUT;
        }
        if (ctx->xnu_size != 0u) {
            uint64_t xnu_end = (uint64_t)ctx->xnu_base + ctx->xnu_size;
            if (!(dst_end <= ctx->xnu_base || dst >= xnu_end)) {
                return Y35A_WCNSS_PIL_V144_ERR_XNU_OVERLAP;
            }
        }
        if ((dst % seg->align) != 0u) {
            return Y35A_WCNSS_PIL_V144_ERR_ALIGN;
        }
        seg->dst = (uint32_t)dst;
    }

    for (a = 0u; a < out->count; ++a) {
        for (b = a + 1u; b < out->count; ++b) {
            const y35a_wcnss_pil_v144_seg *sa = &out->seg[a];
            const y35a_wcnss_pil_v144_seg *sb = &out->seg[b];
            uint64_t lo = sa->dst > sb->dst ? sa->dst : sb->dst;
            uint64_t hi_a = (uint64_t)sa->dst + sa->memsz;
            uint64_t hi_b = (uint64_t)sb->dst + sb->memsz;
            uint64_t hi = hi_a < hi_b ? hi_a : hi_b;
            if (lo < hi) {
                if (lo < (uint64_t)sa->dst + sa->filesz || lo < (uint64_t)sb->dst + sb->filesz) {
                    return Y35A_WCNSS_PIL_V144_ERR_SEG_CONFLICT;
                }
            }
        }
    }

    return 0;
}

static inline int y35a_wcnss_pil_v144_unwind(
    const y35a_wcnss_pil_v144_ctx *ctx,
    const y35a_wcnss_pil_v144_plan *plan,
    uint32_t last)
{
    uint32_t k = last + 1u;
    int rc = 0;

    while (k-- > 0u) {
        const y35a_wcnss_pil_v144_seg *seg = &plan->seg[k];
        if (ctx->zero(ctx->user, seg->dst, seg->memsz) != 0) {
            rc = Y35A_WCNSS_PIL_V144_ERR_CALLBACK;
        }
    }
    return rc;
}

static inline int y35a_wcnss_pil_v144_load(
    const y35a_wcnss_pil_v144_ctx *ctx,
    const y35a_wcnss_pil_v144_plan *plan)
{
    uint32_t k;

    if (!y35a_wcnss_pil_v144_gate_open(ctx)) {
        return Y35A_WCNSS_PIL_V144_ERR_DISARMED;
    }
    if (plan == NULL || ctx->copy == NULL || ctx->zero == NULL ||
        plan->count == 0u || plan->count > Y35A_WCNSS_PIL_V144_PHNUM_MAX) {
        return Y35A_WCNSS_PIL_V144_ERR_BAD_ARG;
    }
    for (k = 0u; k < plan->count; ++k) {
        const y35a_wcnss_pil_v144_seg *seg = &plan->seg[k];
        if (seg->filesz != 0u &&
            ctx->copy(ctx->user, seg->dst, seg->blob.data, seg->filesz) != 0) {
            (void)y35a_wcnss_pil_v144_unwind(ctx, plan, k);
            return Y35A_WCNSS_PIL_V144_ERR_CALLBACK;
        }
        if (seg->memsz > seg->filesz &&
            ctx->zero(ctx->user, seg->dst + seg->filesz, seg->memsz - seg->filesz) != 0) {
            (void)y35a_wcnss_pil_v144_unwind(ctx, plan, k);
            return Y35A_WCNSS_PIL_V144_ERR_CALLBACK;
        }
    }
    return 0;
}

static inline int y35a_wcnss_pil_v144_cleanup(
    const y35a_wcnss_pil_v144_ctx *ctx,
    const y35a_wcnss_pil_v144_plan *plan)
{
    if (!y35a_wcnss_pil_v144_gate_open(ctx)) {
        return Y35A_WCNSS_PIL_V144_ERR_DISARMED;
    }
    if (plan == NULL || ctx->zero == NULL || plan->count == 0u || plan->count > Y35A_WCNSS_PIL_V144_PHNUM_MAX) {
        return Y35A_WCNSS_PIL_V144_ERR_BAD_ARG;
    }
    return y35a_wcnss_pil_v144_unwind(ctx, plan, plan->count - 1u);
}

#endif
