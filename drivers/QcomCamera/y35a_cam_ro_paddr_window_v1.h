/*
 * y35a_cam_ro_paddr_window_v1.h
 *
 * Strictly read-only physical-window binder for the Y35A QcomCamera IOKit
 * shell (QcomCameraDriver.cpp). The boot gate is only a request. A trusted
 * prior power/clock lease is also required before mapping and every load.
 *
 * Two 0x1000 windows, both PD1502_DT (dtb10.dts):
 *   - CAMSS 0x01b00000 length 0x1000 (irqrouter@1b00000 .. cpp@1b04000 range;
 *     the top-level CAMSS base is still an inference, see the provenance
 *     table in KIMITK-J-cam-cci-audit-report.md section 2.3)
 *   - CCI   0x01b0c000 length 0x1000 (qcom,cci@1b0c000 reg = <0x1b0c000 0x1000>)
 *
 * Every register offset read through this callback (HW_VERSION, IRQ_STATUS,
 * master offsets) is UNVERIFIED_ON_PD1502: the device tree carries bases,
 * lengths and interrupt numbers only, never register offsets.
 *
 * Zero writes: there is no store, no write callback, no I2C path, no clock
 * or power control and no interrupt ack here. The only bus access is one
 * 32-bit little-endian load per call, bounded to the two mapped windows.
 *
 * Mapping lifetime: ml_io_map() has no locally verified unmap counterpart in
 * xnu-4903, so the two mappings are kept for the kernel lifetime, exactly
 * like the M7 v26 page cache in patches/xnu/native-y35a-m7-bind-providers-v26.patch.
 */
#ifndef Y35A_CAM_RO_PADDR_WINDOW_V1_H
#define Y35A_CAM_RO_PADDR_WINDOW_V1_H

#include <stdint.h>
#include <mach/vm_param.h>
#include <libkern/OSByteOrder.h>

#include "y35a_camss_cci_ro_probe_v1.h"

#ifdef __cplusplus
extern "C" {
#endif

/* XNU pexpert symbol, same declaration as the Y35A M7 bind patch. */
extern vm_offset_t ml_io_map(vm_offset_t phys_addr, vm_size_t size);

/* PD1502_DT: dtb10.dts irqrouter@1b00000 and qcom,cci@1b0c000. */
#define Y35A_CAM_RO_WINDOW_LEN ((uint32_t)0x00001000u)
#define Y35A_CAM_RO_CAMSS_WINDOW_PA ((uint32_t)0x01b00000u)
#define Y35A_CAM_RO_CCI_WINDOW_PA ((uint32_t)0x01b0c000u)

#define Y35A_CAM_RO_WINDOW_OK ((int)0)
#define Y35A_CAM_RO_WINDOW_ERR_NULL ((int)-2401)
#define Y35A_CAM_RO_WINDOW_ERR_MAP ((int)-2402)
#define Y35A_CAM_RO_WINDOW_ERR_RANGE ((int)-2403)

typedef struct {
    uint32_t pa;      /* physical base, PD1502_DT */
    uint32_t len;     /* window length, PD1502_DT */
    vm_offset_t va;   /* ml_io_map() result; 0 when not mapped */
} y35a_cam_ro_window_t;

typedef struct {
    y35a_cam_ro_window_t camss;
    y35a_cam_ro_window_t cci;
    uint8_t mapped;   /* 1 only when both windows mapped */
    uint32_t reads;   /* successful 32-bit loads through this callback */
    uint32_t rejects; /* refused addresses (range, alignment, null args) */
    y35a_cam_ro_guard_ops_t guard;
    int last_guard_error;
} y35a_cam_ro_window_ctx_t;

static inline void y35a_cam_ro_window_clear(y35a_cam_ro_window_ctx_t *ctx)
{
    if (ctx == NULL)
        return;
    ctx->camss.pa = 0u;
    ctx->camss.len = 0u;
    ctx->camss.va = 0;
    ctx->cci.pa = 0u;
    ctx->cci.len = 0u;
    ctx->cci.va = 0;
    ctx->mapped = 0u;
    ctx->reads = 0u;
    ctx->rejects = 0u;
    ctx->guard.cookie = NULL;
    ctx->guard.acquire = NULL;
    ctx->guard.release = NULL;
    ctx->last_guard_error = Y35A_CAM_RO_GUARD_NO_PROVIDER;
}

/* Maps exactly the two 0x1000 windows. Either both are mapped (returns OK,
 * ctx->mapped == 1) or neither is (returns ERR_MAP, ctx->mapped == 0). */
static inline int y35a_cam_ro_window_bind_guarded(
    y35a_cam_ro_window_ctx_t *ctx, const y35a_cam_ro_guard_ops_t *guard)
{
    int rc;
    if (ctx == NULL)
        return Y35A_CAM_RO_WINDOW_ERR_NULL;
    y35a_cam_ro_window_clear(ctx);
    rc = y35a_cam_ro_guard_enter(guard, Y35A_CAM_RO_CAMSS_WINDOW_PA);
    if (rc != 0) { ctx->last_guard_error = rc; return rc; }
    guard->release(guard->cookie);
    rc = y35a_cam_ro_guard_enter(guard, Y35A_CAM_RO_CCI_WINDOW_PA);
    if (rc != 0) { ctx->last_guard_error = rc; return rc; }
    guard->release(guard->cookie);
    ctx->guard = *guard;
    ctx->last_guard_error = 0;
    ctx->camss.pa = Y35A_CAM_RO_CAMSS_WINDOW_PA;
    ctx->camss.len = Y35A_CAM_RO_WINDOW_LEN;
    ctx->cci.pa = Y35A_CAM_RO_CCI_WINDOW_PA;
    ctx->cci.len = Y35A_CAM_RO_WINDOW_LEN;

    ctx->camss.va = ml_io_map((vm_offset_t)ctx->camss.pa,
                              (vm_size_t)ctx->camss.len);
    if (ctx->camss.va == 0) {
        ctx->camss.va = 0;
        return Y35A_CAM_RO_WINDOW_ERR_MAP;
    }
    ctx->cci.va = ml_io_map((vm_offset_t)ctx->cci.pa,
                            (vm_size_t)ctx->cci.len);
    if (ctx->cci.va == 0) {
        /* Do not leave one window mapped and the callback armed. */
        ctx->camss.va = 0;
        ctx->cci.va = 0;
        return Y35A_CAM_RO_WINDOW_ERR_MAP;
    }
    ctx->mapped = 1u;
    return Y35A_CAM_RO_WINDOW_OK;
}

/* Legacy call sites have no proof supplier and therefore cannot map/read. */
static inline int y35a_cam_ro_window_bind(y35a_cam_ro_window_ctx_t *ctx)
{
    return y35a_cam_ro_window_bind_guarded(ctx, NULL);
}

/* True only when phys_addr is 4-byte aligned and the 4-byte word lies
 * completely inside w. */
static inline int y35a_cam_ro_window_contains(const y35a_cam_ro_window_t *w,
                                              uint32_t phys_addr)
{
    uint32_t off;
    if (w == NULL || w->va == 0 || w->len < 4u)
        return 0;
    if ((phys_addr & 3u) != 0u)
        return 0;
    if (phys_addr < w->pa)
        return 0;
    off = phys_addr - w->pa;
    return off <= w->len - 4u;
}

/* The one read path: y35a_camss_cci_mmio_read32_fn. Refuses any address
 * outside the two mapped windows (and any misaligned one) without touching
 * memory. */
static inline int y35a_cam_ro_window_read32(void *vctx, uint32_t phys_addr,
                                            uint32_t *out_word)
{
    y35a_cam_ro_window_ctx_t *ctx = (y35a_cam_ro_window_ctx_t *)vctx;
    const y35a_cam_ro_window_t *w = NULL;

    if (ctx == NULL || out_word == NULL) {
        if (ctx != NULL)
            ctx->rejects++;
        return Y35A_CAM_RO_WINDOW_ERR_NULL;
    }
    if (ctx->mapped == 0u) {
        ctx->rejects++;
        return Y35A_CAM_RO_WINDOW_ERR_MAP;
    }
    if (y35a_cam_ro_window_contains(&ctx->camss, phys_addr))
        w = &ctx->camss;
    else if (y35a_cam_ro_window_contains(&ctx->cci, phys_addr))
        w = &ctx->cci;
    if (w == NULL) {
        ctx->rejects++;
        return Y35A_CAM_RO_WINDOW_ERR_RANGE;
    }
    ctx->last_guard_error = y35a_cam_ro_guard_enter(&ctx->guard, phys_addr);
    if (ctx->last_guard_error != 0) {
        ctx->rejects++;
        return ctx->last_guard_error;
    }
    *out_word = OSReadLittleInt32((const void *)(uintptr_t)w->va,
                                  (uintptr_t)(phys_addr - w->pa));
    ctx->guard.release(ctx->guard.cookie);
    ctx->reads++;
    return Y35A_CAM_RO_WINDOW_OK;
}

#ifdef __cplusplus
} /* extern "C" */
#endif

#endif /* Y35A_CAM_RO_PADDR_WINDOW_V1_H */
