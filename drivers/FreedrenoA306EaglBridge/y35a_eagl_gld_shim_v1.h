/*
 * y35a_eagl_gld_shim_v1.h
 *
 * Minimal offline-compilable prototype header for libY35aEaglGldShim,
 * aligned strictly with the iOS 12.4.1 (16G102) EAGL / libGFXShared /
 * GLEngine / QuartzCore binary contract in y35a_eagl_gld_contract_v1.h.
 *
 * Safety & truthfulness guarantees:
 *   - ZERO hardware register access, ZERO MMIO writes, ZERO IOKit calls.
 *   - Every unimplemented GPU backend entrypoint explicitly records and
 *     returns Y35A_SHIM_ERR_BACKEND_UNIMPLEMENTED (-6) and clears output
 *     pointers to NULL. Rendering success is never fabricated.
 *   - Pure C11/C++17 header requiring no platform-only SDK headers.
 *   - All 129 _gfx_gld_names exports plus gldInitializeLibrary and
 *     gldTerminateLibrary (131 total) are declared for strict symbol checks.
 *   - Adreno 306 constants match catalog/offline values (silicon behavior
 *     remains UNVERIFIED_ON_PD1502 until M2b).
 */

#ifndef Y35A_EAGL_GLD_SHIM_V1_H
#define Y35A_EAGL_GLD_SHIM_V1_H

#include <stddef.h>
#include <stdint.h>

#include "y35a_eagl_gld_contract_v1.h"

#ifdef __cplusplus
extern "C" {
#endif

#if defined(__GNUC__) || defined(__clang__)
#define Y35A_SHIM_EXPORT __attribute__((visibility("default")))
#else
#define Y35A_SHIM_EXPORT
#endif

/* Target GPU identity (Mesa Freedreno fd3 / a306 catalog values;
 * silicon runtime remains UNVERIFIED_ON_PD1502). */
#define Y35A_SHIM_A306_CHIP_ID              UINT32_C(0x03000600)
#define Y35A_SHIM_A306_REVN                 307u
#define Y35A_SHIM_A306_GMEM_BYTES           131072u /* 128 KiB */
#define Y35A_SHIM_A306_NUM_SP_CORES         1u
#define Y35A_SHIM_A306_ESSL_LEVEL           300u    /* OpenGL ES 3.0 */

/* Renderer ID proposed for Freedreno a306 GLD plugin.
 * Constraints from libGFXShared (0x18406b08c..0x18406b150):
 *   - (id & 0xffff00ffu) == 0u
 *   - (id & 0x7f00u) != 0x400u (not float SW renderer)
 *   - Distinct from AGX (0x7100) and AppleMetalGLRenderer (0x7f00). */
#define Y35A_SHIM_GLD_RENDERER_ID_A306      UINT32_C(0x00007200)
#define Y35A_SHIM_GLD_EFFECTIVE_ID_A306     (Y35A_SHIM_GLD_RENDERER_ID_A306 | Y35A_GLD_RENDERER_ID_OR_FLAG)

/* GL string query selectors (observed in AGXGLDriver/AppleMetalGLRenderer). */
#define Y35A_SHIM_GL_VENDOR_ENUM            0x1f00u
#define Y35A_SHIM_GL_RENDERER_ENUM          0x1f01u
#define Y35A_SHIM_GL_VERSION_ENUM           0x1f02u
#define Y35A_SHIM_GL_EXTENSIONS_ENUM        0x1f03u

/* Additional GL internal formats observed in OpenGLES attachImage (0x1840d1d18, 0x1840d1d60). */
#define Y35A_GL_RGB5_A1                     0x8057u
#define Y35A_GL_RGBA4                       0x8056u
#define Y35A_GL_LUMINANCE                   0x1909u
#define Y35A_GL_ALPHA                       0x1906u

/* Total exported C functions: 129 table entries + init + terminate. */
#define Y35A_SHIM_TOTAL_GLD_EXPORTS         (Y35A_GLD_SYMBOL_COUNT + 2u)

/* Explicit shim status codes (negative = failure; 0 = success). */
typedef enum y35a_shim_status_e {
    Y35A_SHIM_OK                          = 0,
    Y35A_SHIM_ERR_INVALID_ARG             = -1,
    Y35A_SHIM_ERR_NOT_INITIALIZED         = -2,
    Y35A_SHIM_ERR_ALREADY_INITIALIZED     = -3,
    Y35A_SHIM_ERR_UNSUPPORTED_API         = -4,
    Y35A_SHIM_ERR_UNSUPPORTED_FORMAT      = -5,
    Y35A_SHIM_ERR_BACKEND_UNIMPLEMENTED   = -6,
    Y35A_SHIM_ERR_VERSION_MISMATCH        = -7,
    Y35A_SHIM_ERR_SYMBOL_MISSING          = -8,
    Y35A_SHIM_ERR_RENDERER_ID_INVALID     = -9,
    Y35A_SHIM_ERR_RENDERER_ID_COLLISION   = -10,
    Y35A_SHIM_ERR_TABLE_ORDER             = -11,
    Y35A_SHIM_ERR_INVALID_NATIVE_WINDOW   = -12
} y35a_shim_status_t;

/* Descriptor for one entry in the 129-slot _gfx_gld_names table. */
typedef struct y35a_gld_export_entry_s {
    uint32_t    slot;
    uint32_t    plugin_offset;
    const char *name;
    void       *fn;
} y35a_gld_export_entry_t;

/* Optional symbol lookup callback for export table verification tests. */
typedef void *(*y35a_shim_sym_resolver_fn_t)(const char *name, void *ctx);

/* Validated IOSurface FourCC -> GL format mapping. */
typedef struct y35a_shim_iosurface_format_map_s {
    uint32_t fourcc;
    uint32_t target;
    uint32_t internal_format;
    uint32_t format;
    uint32_t type;
    uint32_t is_bgra_dual_type_compat; /* 1 for BGRA/S32b accepting 0x1401 and 0x8367 */
} y35a_shim_iosurface_format_map_t;

/* Read-only snapshot of shim lifecycle and call telemetry (zero HW state). */
typedef struct y35a_shim_stats_s {
    uint32_t initialized;
    uint32_t init_calls;
    uint32_t terminate_calls;
    uint32_t version_queries;
    uint32_t device_string_queries;
    uint32_t error_queries;
    uint32_t unimplemented_calls;
    int32_t  last_error;
    uint32_t last_renderer_mask;
    uint32_t last_init_flags;
    uint32_t last_unimplemented_slot;
    uint32_t recorded_service_count;
} y35a_shim_stats_t;

/* --------------------------------------------------------------------------
 * Contract inspection & validation helpers (pure offline logic)
 * -------------------------------------------------------------------------- */
Y35A_SHIM_EXPORT void y35a_shim_reset_for_test(void);

Y35A_SHIM_EXPORT y35a_shim_status_t y35a_shim_get_stats(y35a_shim_stats_t *out_stats);

Y35A_SHIM_EXPORT y35a_shim_status_t y35a_shim_get_export_table(
    const y35a_gld_export_entry_t **out_table,
    size_t                         *out_count);

Y35A_SHIM_EXPORT y35a_shim_status_t y35a_shim_validate_export_table(
    const y35a_gld_export_entry_t *table,
    size_t                         count,
    y35a_shim_sym_resolver_fn_t    resolver,
    void                          *resolver_ctx,
    size_t                        *out_failed_slot);

/* Exact libGFXShared gldGetVersion gate (0x18406b084..0x18406b150). */
Y35A_SHIM_EXPORT y35a_shim_status_t y35a_shim_validate_gld_version(
    uint32_t        ret,
    uint32_t        major,
    uint32_t        minor,
    uint32_t        flags,
    uint32_t        renderer_id,
    const uint32_t *existing_effective_ids,
    size_t          existing_count,
    uint32_t       *out_effective_id,
    int            *out_is_float_sw,
    uint32_t       *out_float_device_id);

/* Enforces QuartzCore API == 3 (GLES 3.0) plus EAGLSharegroup caps bits. */
Y35A_SHIM_EXPORT y35a_shim_status_t y35a_shim_check_quartzcore_api(
    uint32_t eagl_api,
    uint32_t pf_renderer_caps);

/* Resolves/validates IOSurface FourCC + GL tuple (BGRA accepts 0x1401 and 0x8367).
 * Pass requested_format=0 and/or requested_type=0 to request canonical defaults;
 * requested_internal_format=0 selects the canonical internal format for target. */
Y35A_SHIM_EXPORT y35a_shim_status_t y35a_shim_map_iosurface_format(
    uint32_t                          fourcc,
    uint32_t                          target,
    uint32_t                          requested_internal_format,
    uint32_t                          requested_format,
    uint32_t                          requested_type,
    y35a_shim_iosurface_format_map_t *out_map);

/* Validates the 36-byte gliSetInteger(0x38e) IOSurface descriptor. */
Y35A_SHIM_EXPORT y35a_shim_status_t y35a_shim_validate_iosurface_tex_desc(
    const y35a_gli_iosurface_tex_desc_t *desc);

/* Validates _EAGLNativeWindowObject callback presence by version. */
Y35A_SHIM_EXPORT y35a_shim_status_t y35a_shim_validate_native_window(
    const y35a_eagl_native_window_t *win);

/* --------------------------------------------------------------------------
 * Separate lifecycle exports (resolved outside _gfx_gld_names)
 * -------------------------------------------------------------------------- */
Y35A_SHIM_EXPORT void gldInitializeLibrary(
    const uint32_t                 *io_services,
    const uint32_t                 *display_masks,
    uint32_t                        renderer_mask,
    y35a_gld_get_surface_props_fn_t get_surface_props,
    y35a_gld_get_new_surface_fn_t   get_new_surface,
    uint32_t                        flags);

Y35A_SHIM_EXPORT void gldTerminateLibrary(void);

/* --------------------------------------------------------------------------
 * All 129 mandatory _gfx_gld_names exports (exact 16G102 order, slots 0..128)
 *
 * Note: Only signatures marked verified in y35a_eagl_gld_contract_v1.h are
 * treated as ABI-exact. Remaining unimplemented entries carry generic
 * placeholder stub signatures tagged UNVERIFIED_ON_16G102 and unconditionally
 * return Y35A_SHIM_ERR_BACKEND_UNIMPLEMENTED.
 * -------------------------------------------------------------------------- */
Y35A_SHIM_EXPORT uint32_t gldGetVersion(
    uint32_t *out_major,
    uint32_t *out_minor,
    uint32_t *out_flags,
    uint32_t *out_renderer_id);                                                      /* [0] */
Y35A_SHIM_EXPORT int32_t gldCreateDevice(
    void **out_device_priv, uint32_t display_mask, void *io_data_out);               /* [1] */
Y35A_SHIM_EXPORT int32_t gldDestroyDevice(void *device_priv);                        /* [2] */
Y35A_SHIM_EXPORT int32_t gldPopulateRendererInfo(void *device_priv, void *out_info); /* [3] */
Y35A_SHIM_EXPORT int32_t gldCreateDevicePartitionGroup(void *a0, void *a1, void **out); /* [4] */
Y35A_SHIM_EXPORT int32_t gldDestroyDevicePartitionGroup(void *a0);                   /* [5] */
Y35A_SHIM_EXPORT int32_t gldCreateDevicePartition(void *a0, void *a1, void **out);   /* [6] */
Y35A_SHIM_EXPORT int32_t gldDestroyDevicePartition(void *a0);                        /* [7] */
Y35A_SHIM_EXPORT int32_t gldGetDevicePartitionInfo(void *a0, uint32_t pname, void *out); /* [8] */
Y35A_SHIM_EXPORT int32_t gldChoosePixelFormat(void **out_pf, const uint32_t *attribs); /* [9] */
Y35A_SHIM_EXPORT int32_t gldDestroyPixelFormat(void *pf);                            /* [10] */
Y35A_SHIM_EXPORT int32_t gldCreateShareGroup(void *a0, void **out);                  /* [11] */
Y35A_SHIM_EXPORT int32_t gldDestroyShareGroup(void *a0);                             /* [12] */
Y35A_SHIM_EXPORT int32_t gldCreateContext(
    void *device_priv, void *gli_ctx_sub, void *sharegroup_or_pf,
    void *limits_out, void *gli_err_ptr, void *ctx_out);                             /* [13] */
Y35A_SHIM_EXPORT int32_t gldReclaimContext(void *ctx);                               /* [14] */
Y35A_SHIM_EXPORT int32_t gldDestroyContext(void *ctx);                               /* [15] */
Y35A_SHIM_EXPORT int32_t gldAttachDrawable(
    void *gld_ctx, uint32_t type, void *drawable,
    int32_t virtual_screen, void *options, void *out_info);                          /* [16] */
Y35A_SHIM_EXPORT int32_t gldPopulateContextDispatch(void *ctx, void *dispatch);      /* [17] */
Y35A_SHIM_EXPORT int32_t gldUpdateDispatch(void *ctx, uint32_t flags);               /* [18] */
Y35A_SHIM_EXPORT int32_t gldUpdateReadFramebuffer(void *ctx);                        /* [19] */
Y35A_SHIM_EXPORT int32_t gldUpdateDrawFramebuffer(void *ctx);                        /* [20] */
Y35A_SHIM_EXPORT int32_t gldUpdateTransformFeedbackState(void *ctx);                 /* [21] */
Y35A_SHIM_EXPORT const char *gldGetDeviceString(void *device_priv, uint32_t pname);  /* [22] */
Y35A_SHIM_EXPORT int32_t gldGetError(void *ctx);                                     /* [23] */
Y35A_SHIM_EXPORT int32_t gldSetInteger(void *ctx, uint32_t pname, const void *val);  /* [24] */
Y35A_SHIM_EXPORT int32_t gldGetInteger(void *ctx, uint32_t pname, void *val);        /* [25] */
Y35A_SHIM_EXPORT int32_t gldClearFramebufferData(void *ctx, uint32_t mask);          /* [26] */
Y35A_SHIM_EXPORT int32_t gldBlitFramebufferData(void *ctx, void *src, void *dst);  /* [27] */
Y35A_SHIM_EXPORT int32_t gldReadFramebufferData(void *ctx, void *out_buf);           /* [28] */
Y35A_SHIM_EXPORT int32_t gldPresentFramebufferData(void *ctx, void *drawable);       /* [29] */
Y35A_SHIM_EXPORT int32_t gldFlushContext(void *ctx);                                 /* [30] */
Y35A_SHIM_EXPORT int32_t gldFinishContext(void *ctx);                                /* [31] */
Y35A_SHIM_EXPORT int32_t gldWaitForContext(void *ctx);                               /* [32] */
Y35A_SHIM_EXPORT int32_t gldTestObject(void *ctx, void *obj);                        /* [33] */
Y35A_SHIM_EXPORT int32_t gldFlushObject(void *ctx, void *obj);                       /* [34] */
Y35A_SHIM_EXPORT int32_t gldFinishObject(void *ctx, void *obj);                      /* [35] */
Y35A_SHIM_EXPORT int32_t gldWaitForObject(void *ctx, void *obj);                     /* [36] */
Y35A_SHIM_EXPORT int32_t gldCreateTexture(void *ctx, void *desc, void **out);        /* [37] */
Y35A_SHIM_EXPORT int32_t gldIsTextureResident(void *ctx, void *tex);                 /* [38] */
Y35A_SHIM_EXPORT int32_t gldModifyTexture(void *ctx, void *tex, void *desc);         /* [39] */
Y35A_SHIM_EXPORT int32_t gldGenerateTexMipmaps(void *ctx, void *tex);                /* [40] */
Y35A_SHIM_EXPORT int32_t gldLoadTexture(void *ctx, void *tex);                       /* [41] */
Y35A_SHIM_EXPORT int32_t gldUnbindTexture(void *ctx, void *tex);                     /* [42] */
Y35A_SHIM_EXPORT int32_t gldReclaimTexture(void *ctx, void *tex);                    /* [43] */
Y35A_SHIM_EXPORT int32_t gldDestroyTexture(void *ctx, void *tex);                    /* [44] */
Y35A_SHIM_EXPORT int32_t gldCopyTexSubImage(void *ctx, void *tex, void *desc);       /* [45] */
Y35A_SHIM_EXPORT int32_t gldModifyTexSubImage(void *ctx, void *tex, void *desc);     /* [46] */
Y35A_SHIM_EXPORT int32_t gldGetTextureLevelInfo(void *ctx, void *tex, void *out);    /* [47] */
Y35A_SHIM_EXPORT int32_t gldRestoreTextureData(void *ctx, void *tex);                /* [48] */
Y35A_SHIM_EXPORT int32_t gldGetTextureAllocationIdentifiers(void *ctx, void *tex, void *out); /* [49] */
Y35A_SHIM_EXPORT int32_t gldCopyTextureData(void *ctx, void *src, void *dst);        /* [50] */
Y35A_SHIM_EXPORT int32_t gldCreateBuffer(void *ctx, void *desc, void **out);         /* [51] */
Y35A_SHIM_EXPORT int32_t gldBufferSubData(void *ctx, void *buf, void *desc);         /* [52] */
Y35A_SHIM_EXPORT int32_t gldCopyBufferSubData(void *ctx, void *src, void *dst);      /* [53] */
Y35A_SHIM_EXPORT int32_t gldLoadBuffer(void *ctx, void *buf);                        /* [54] */
Y35A_SHIM_EXPORT int32_t gldRestoreBufferData(void *ctx, void *buf);                 /* [55] */
Y35A_SHIM_EXPORT int32_t gldUnbindBuffer(void *ctx, void *buf);                      /* [56] */
Y35A_SHIM_EXPORT int32_t gldReclaimBuffer(void *ctx, void *buf);                     /* [57] */
Y35A_SHIM_EXPORT int32_t gldDestroyBuffer(void *ctx, void *buf);                     /* [58] */
Y35A_SHIM_EXPORT int32_t gldGetBufferAllocationIdentifiers(void *ctx, void *buf, void *out); /* [59] */
Y35A_SHIM_EXPORT int32_t gldGetMemoryPlugin(void *ctx, void **out);                  /* [60] */
Y35A_SHIM_EXPORT int32_t gldSetMemoryPlugin(void *ctx, void *plugin);                /* [61] */
Y35A_SHIM_EXPORT int32_t gldTestMemoryPlugin(void *ctx, void *plugin);               /* [62] */
Y35A_SHIM_EXPORT int32_t gldFlushMemoryPlugin(void *ctx, void *plugin);              /* [63] */
Y35A_SHIM_EXPORT int32_t gldDestroyMemoryPlugin(void *ctx, void *plugin);            /* [64] */
Y35A_SHIM_EXPORT int32_t gldCreateFramebuffer(void *ctx, void *desc, void **out);    /* [65] */
Y35A_SHIM_EXPORT int32_t gldLoadFramebuffer(void *ctx, void *fb);                    /* [66] */
Y35A_SHIM_EXPORT int32_t gldUnbindFramebuffer(void *ctx, void *fb);                  /* [67] */
Y35A_SHIM_EXPORT int32_t gldDiscardFramebuffer(void *ctx, void *fb);                 /* [68] */
Y35A_SHIM_EXPORT int32_t gldReclaimFramebuffer(void *ctx, void *fb);                 /* [69] */
Y35A_SHIM_EXPORT int32_t gldDestroyFramebuffer(void *ctx, void *fb);                 /* [70] */
Y35A_SHIM_EXPORT int32_t gldCreatePipelineProgram(void *ctx, void *desc, void **out); /* [71] */
Y35A_SHIM_EXPORT int32_t gldGetPipelineProgramInfo(void *ctx, void *prog, void *out); /* [72] */
Y35A_SHIM_EXPORT int32_t gldModifyPipelineProgram(void *ctx, void *prog, void *desc); /* [73] */
Y35A_SHIM_EXPORT int32_t gldUnbindPipelineProgram(void *ctx, void *prog);            /* [74] */
Y35A_SHIM_EXPORT int32_t gldDestroyPipelineProgram(void *ctx, void *prog);           /* [75] */
Y35A_SHIM_EXPORT int32_t gldCreateProgram(void *ctx, void *desc, void **out);        /* [76] */
Y35A_SHIM_EXPORT int32_t gldDestroyProgram(void *ctx, void *prog);                   /* [77] */
Y35A_SHIM_EXPORT int32_t gldCreateVertexArray(void *ctx, void *desc, void **out);    /* [78] */
Y35A_SHIM_EXPORT int32_t gldModifyVertexArray(void *ctx, void *vao, void *desc);     /* [79] */
Y35A_SHIM_EXPORT int32_t gldFlushVertexArray(void *ctx, void *vao);                  /* [80] */
Y35A_SHIM_EXPORT int32_t gldUnbindVertexArray(void *ctx, void *vao);                 /* [81] */
Y35A_SHIM_EXPORT int32_t gldReclaimVertexArray(void *ctx, void *vao);                /* [82] */
Y35A_SHIM_EXPORT int32_t gldDestroyVertexArray(void *ctx, void *vao);                /* [83] */
Y35A_SHIM_EXPORT int32_t gldCreateFence(void *ctx, void **out);                      /* [84] */
Y35A_SHIM_EXPORT int32_t gldSetFenceOnContext(void *ctx, void *fence);               /* [85] */
Y35A_SHIM_EXPORT int32_t gldSetFenceOnQueue(void *queue, void *fence);               /* [86] */
Y35A_SHIM_EXPORT int32_t gldClearFence(void *fence);                                 /* [87] */
Y35A_SHIM_EXPORT int32_t gldFlushFenceOnQueue(void *queue, void *fence);             /* [88] */
Y35A_SHIM_EXPORT int32_t gldFinishFenceOnQueue(void *queue, void *fence);            /* [89] */
Y35A_SHIM_EXPORT int32_t gldWaitForFenceOnContext(void *ctx, void *fence);           /* [90] */
Y35A_SHIM_EXPORT int32_t gldWaitForFenceOnQueue(void *queue, void *fence);           /* [91] */
Y35A_SHIM_EXPORT int32_t gldGetFenceStatus(void *fence, void *out);                  /* [92] */
Y35A_SHIM_EXPORT int32_t gldGetFenceProfilingInfo(void *fence, void *out);           /* [93] */
Y35A_SHIM_EXPORT int32_t gldDestroyFence(void *fence);                               /* [94] */
Y35A_SHIM_EXPORT int32_t gldCreateQuery(void *ctx, void *desc, void **out);          /* [95] */
Y35A_SHIM_EXPORT int32_t gldModifyQuery(void *ctx, void *query, void *desc);         /* [96] */
Y35A_SHIM_EXPORT int32_t gldGetQueryInfo(void *ctx, void *query, void *out);         /* [97] */
Y35A_SHIM_EXPORT int32_t gldDestroyQuery(void *ctx, void *query);                    /* [98] */
Y35A_SHIM_EXPORT int32_t gldObjectPurgeable(void *ctx, void *obj, void *out);        /* [99] */
Y35A_SHIM_EXPORT int32_t gldObjectUnpurgeable(void *ctx, void *obj, void *out);      /* [100] */
Y35A_SHIM_EXPORT int32_t gldCreateSampler(void *ctx, void *desc, void **out);        /* [101] */
Y35A_SHIM_EXPORT int32_t gldDestroySampler(void *ctx, void *sampler);                /* [102] */
Y35A_SHIM_EXPORT int32_t gldCreateComputeContext(void *dev, void **out);             /* [103] */
Y35A_SHIM_EXPORT int32_t gldDestroyComputeContext(void *cctx);                       /* [104] */
Y35A_SHIM_EXPORT int32_t gldCreateQueue(void *cctx, void **out);                     /* [105] */
Y35A_SHIM_EXPORT int32_t gldDestroyQueue(void *queue);                               /* [106] */
Y35A_SHIM_EXPORT int32_t gldFlushQueue(void *queue);                                 /* [107] */
Y35A_SHIM_EXPORT int32_t gldFinishQueue(void *queue);                                /* [108] */
Y35A_SHIM_EXPORT int32_t gldCreateComputeModule(void *cctx, void *desc, void **out); /* [109] */
Y35A_SHIM_EXPORT int32_t gldDestroyComputeModule(void *mod);                         /* [110] */
Y35A_SHIM_EXPORT int32_t gldCompileComputeModule(void *mod, void *opts);             /* [111] */
Y35A_SHIM_EXPORT int32_t gldLinkComputeModules(void *cctx, void *mods, void **out);  /* [112] */
Y35A_SHIM_EXPORT int32_t gldWriteComputeModuleBinary(void *mod, void *out);          /* [113] */
Y35A_SHIM_EXPORT int32_t gldCreateComputeProgram(void *cctx, void *desc, void **out); /* [114] */
Y35A_SHIM_EXPORT int32_t gldDestroyComputeProgram(void *prog);                       /* [115] */
Y35A_SHIM_EXPORT int32_t gldLinkComputeProgram(void *prog, void *opts);              /* [116] */
Y35A_SHIM_EXPORT int32_t gldBuildComputeProgram(void *prog, void *opts);             /* [117] */
Y35A_SHIM_EXPORT int32_t gldWriteComputeProgramBinary(void *prog, void *out);        /* [118] */
Y35A_SHIM_EXPORT int32_t gldCreateKernel(void *prog, void *name, void **out);        /* [119] */
Y35A_SHIM_EXPORT int32_t gldDestroyKernel(void *kernel);                             /* [120] */
Y35A_SHIM_EXPORT int32_t gldExecuteKernel(void *queue, void *kernel, void *args);    /* [121] */
Y35A_SHIM_EXPORT int32_t gldExecuteNativeKernel(void *queue, void *fn, void *args);  /* [122] */
Y35A_SHIM_EXPORT int32_t gldCopyBufferDataWithQueue(void *queue, void *src, void *dst); /* [123] */
Y35A_SHIM_EXPORT int32_t gldCopyTextureDataWithQueue(void *queue, void *src, void *dst); /* [124] */
Y35A_SHIM_EXPORT int32_t gldCopyBufferDataToTextureWithQueue(void *queue, void *src, void *dst); /* [125] */
Y35A_SHIM_EXPORT int32_t gldCopyTextureDataToBufferWithQueue(void *queue, void *src, void *dst); /* [126] */
Y35A_SHIM_EXPORT int32_t gldReadTextureData(void *ctx, void *tex, void *out);        /* [127] */
Y35A_SHIM_EXPORT int32_t gldFinishBufferCPUAccess(void *ctx, void *buf);             /* [128] */

#ifdef __cplusplus
}
#endif

#endif /* Y35A_EAGL_GLD_SHIM_V1_H */
