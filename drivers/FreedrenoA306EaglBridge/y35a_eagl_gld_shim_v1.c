/*
 * y35a_eagl_gld_shim_v1.c
 *
 * Minimal offline-compilable libY35aEaglGldShim skeleton for iOS 12.4.1
 * (16G102) EAGL/libGFXShared -> future Mesa Freedreno a306 backend.
 *
 * Zero hardware register access, zero MMIO writes, zero IOKit calls, zero
 * dynamic allocation. Every unimplemented GPU backend entrypoint returns
 * Y35A_SHIM_ERR_BACKEND_UNIMPLEMENTED (-6) and clears output pointers to NULL.
 */

#include "y35a_eagl_gld_shim_v1.h"

#include <string.h>

static y35a_shim_stats_t g_stats;
static y35a_gld_get_surface_props_fn_t g_get_surface_props_cb;
static y35a_gld_get_new_surface_fn_t   g_get_new_surface_cb;

static const char *const k_vendor_str   = "Y35A-Freedreno-Offline-Prototype";
static const char *const k_renderer_str = "Adreno (TM) 306 (Freedreno fd3, UNIMPLEMENTED_BACKEND)";
static const char *const k_version_str  = "OpenGL ES 3.0 Y35A-Shim-v1 (offline-skeleton)";
static const char *const k_ext_str      = "";

static int32_t fail_unimplemented(uint32_t slot, void **out_ptr) {
    if (out_ptr != NULL) {
        *out_ptr = NULL;
    }
    g_stats.unimplemented_calls++;
    g_stats.last_unimplemented_slot = slot;
    g_stats.last_error = (int32_t)Y35A_SHIM_ERR_BACKEND_UNIMPLEMENTED;
    return (int32_t)Y35A_SHIM_ERR_BACKEND_UNIMPLEMENTED;
}

static int is_valid_gl_target(uint32_t target) {
    return (target == Y35A_GL_TEXTURE_2D) || (target == Y35A_GL_RENDERBUFFER);
}

/* --------------------------------------------------------------------------
 * Contract inspection & validation helpers
 * -------------------------------------------------------------------------- */
void y35a_shim_reset_for_test(void) {
    memset(&g_stats, 0, sizeof(g_stats));
    g_get_surface_props_cb = NULL;
    g_get_new_surface_cb   = NULL;
}

y35a_shim_status_t y35a_shim_get_stats(y35a_shim_stats_t *out_stats) {
    if (out_stats == NULL) {
        return Y35A_SHIM_ERR_INVALID_ARG;
    }
    *out_stats = g_stats;
    return Y35A_SHIM_OK;
}

/* Exact 129-entry ordered symbol table observed in 16G102 libGFXShared
 * (_gfx_gld_names @ 0x1b14eb090, mapped to GFXPluginData+0x420..+0x820). */
#define Y35A_GLD_TABLE_ENTRY(slot_enum, sym) \
    { (uint32_t)(slot_enum), \
      (uint32_t)(Y35A_GLD_PLUGIN_TABLE_OFFSET + ((uint32_t)(slot_enum) * 8u)), \
      #sym, \
      (void *)(uintptr_t)(&(sym)) }

/* Suppress -Wpedantic warning on object-vs-function pointer cast inside table
 * solely for dlsym-equivalent slot address checks; ABI calls use typed decls. */
#if defined(__clang__) || defined(__GNUC__)
#pragma GCC diagnostic push
#pragma GCC diagnostic ignored "-Wpedantic"
#endif

static const y35a_gld_export_entry_t g_y35a_gld_export_table[Y35A_GLD_SLOT_COUNT] = {
    Y35A_GLD_TABLE_ENTRY(Y35A_GLD_SLOT_GET_VERSION,                     gldGetVersion),
    Y35A_GLD_TABLE_ENTRY(Y35A_GLD_SLOT_CREATE_DEVICE,                   gldCreateDevice),
    Y35A_GLD_TABLE_ENTRY(Y35A_GLD_SLOT_DESTROY_DEVICE,                  gldDestroyDevice),
    Y35A_GLD_TABLE_ENTRY(Y35A_GLD_SLOT_POPULATE_RENDERER_INFO,          gldPopulateRendererInfo),
    Y35A_GLD_TABLE_ENTRY(Y35A_GLD_SLOT_CREATE_DEVICE_PARTITION_GROUP,   gldCreateDevicePartitionGroup),
    Y35A_GLD_TABLE_ENTRY(Y35A_GLD_SLOT_DESTROY_DEVICE_PARTITION_GROUP,  gldDestroyDevicePartitionGroup),
    Y35A_GLD_TABLE_ENTRY(Y35A_GLD_SLOT_CREATE_DEVICE_PARTITION,         gldCreateDevicePartition),
    Y35A_GLD_TABLE_ENTRY(Y35A_GLD_SLOT_DESTROY_DEVICE_PARTITION,        gldDestroyDevicePartition),
    Y35A_GLD_TABLE_ENTRY(Y35A_GLD_SLOT_GET_DEVICE_PARTITION_INFO,       gldGetDevicePartitionInfo),
    Y35A_GLD_TABLE_ENTRY(Y35A_GLD_SLOT_CHOOSE_PIXEL_FORMAT,             gldChoosePixelFormat),
    Y35A_GLD_TABLE_ENTRY(Y35A_GLD_SLOT_DESTROY_PIXEL_FORMAT,            gldDestroyPixelFormat),
    Y35A_GLD_TABLE_ENTRY(Y35A_GLD_SLOT_CREATE_SHARE_GROUP,              gldCreateShareGroup),
    Y35A_GLD_TABLE_ENTRY(Y35A_GLD_SLOT_DESTROY_SHARE_GROUP,             gldDestroyShareGroup),
    Y35A_GLD_TABLE_ENTRY(Y35A_GLD_SLOT_CREATE_CONTEXT,                  gldCreateContext),
    Y35A_GLD_TABLE_ENTRY(Y35A_GLD_SLOT_RECLAIM_CONTEXT,                 gldReclaimContext),
    Y35A_GLD_TABLE_ENTRY(Y35A_GLD_SLOT_DESTROY_CONTEXT,                 gldDestroyContext),
    Y35A_GLD_TABLE_ENTRY(Y35A_GLD_SLOT_ATTACH_DRAWABLE,                 gldAttachDrawable),
    Y35A_GLD_TABLE_ENTRY(Y35A_GLD_SLOT_POPULATE_CONTEXT_DISPATCH,       gldPopulateContextDispatch),
    Y35A_GLD_TABLE_ENTRY(Y35A_GLD_SLOT_UPDATE_DISPATCH,                 gldUpdateDispatch),
    Y35A_GLD_TABLE_ENTRY(Y35A_GLD_SLOT_UPDATE_READ_FRAMEBUFFER,         gldUpdateReadFramebuffer),
    Y35A_GLD_TABLE_ENTRY(Y35A_GLD_SLOT_UPDATE_DRAW_FRAMEBUFFER,         gldUpdateDrawFramebuffer),
    Y35A_GLD_TABLE_ENTRY(Y35A_GLD_SLOT_UPDATE_TRANSFORM_FEEDBACK_STATE, gldUpdateTransformFeedbackState),
    Y35A_GLD_TABLE_ENTRY(Y35A_GLD_SLOT_GET_DEVICE_STRING,               gldGetDeviceString),
    Y35A_GLD_TABLE_ENTRY(Y35A_GLD_SLOT_GET_ERROR,                       gldGetError),
    Y35A_GLD_TABLE_ENTRY(Y35A_GLD_SLOT_SET_INTEGER,                     gldSetInteger),
    Y35A_GLD_TABLE_ENTRY(Y35A_GLD_SLOT_GET_INTEGER,                     gldGetInteger),
    Y35A_GLD_TABLE_ENTRY(Y35A_GLD_SLOT_CLEAR_FRAMEBUFFER_DATA,          gldClearFramebufferData),
    Y35A_GLD_TABLE_ENTRY(Y35A_GLD_SLOT_BLIT_FRAMEBUFFER_DATA,           gldBlitFramebufferData),
    Y35A_GLD_TABLE_ENTRY(Y35A_GLD_SLOT_READ_FRAMEBUFFER_DATA,           gldReadFramebufferData),
    Y35A_GLD_TABLE_ENTRY(Y35A_GLD_SLOT_PRESENT_FRAMEBUFFER_DATA,        gldPresentFramebufferData),
    Y35A_GLD_TABLE_ENTRY(Y35A_GLD_SLOT_FLUSH_CONTEXT,                   gldFlushContext),
    Y35A_GLD_TABLE_ENTRY(Y35A_GLD_SLOT_FINISH_CONTEXT,                  gldFinishContext),
    Y35A_GLD_TABLE_ENTRY(Y35A_GLD_SLOT_WAIT_FOR_CONTEXT,                gldWaitForContext),
    Y35A_GLD_TABLE_ENTRY(Y35A_GLD_SLOT_TEST_OBJECT,                     gldTestObject),
    Y35A_GLD_TABLE_ENTRY(Y35A_GLD_SLOT_FLUSH_OBJECT,                    gldFlushObject),
    Y35A_GLD_TABLE_ENTRY(Y35A_GLD_SLOT_FINISH_OBJECT,                   gldFinishObject),
    Y35A_GLD_TABLE_ENTRY(Y35A_GLD_SLOT_WAIT_FOR_OBJECT,                 gldWaitForObject),
    Y35A_GLD_TABLE_ENTRY(Y35A_GLD_SLOT_CREATE_TEXTURE,                  gldCreateTexture),
    Y35A_GLD_TABLE_ENTRY(Y35A_GLD_SLOT_IS_TEXTURE_RESIDENT,             gldIsTextureResident),
    Y35A_GLD_TABLE_ENTRY(Y35A_GLD_SLOT_MODIFY_TEXTURE,                  gldModifyTexture),
    Y35A_GLD_TABLE_ENTRY(Y35A_GLD_SLOT_GENERATE_TEX_MIPMAPS,            gldGenerateTexMipmaps),
    Y35A_GLD_TABLE_ENTRY(Y35A_GLD_SLOT_LOAD_TEXTURE,                    gldLoadTexture),
    Y35A_GLD_TABLE_ENTRY(Y35A_GLD_SLOT_UNBIND_TEXTURE,                  gldUnbindTexture),
    Y35A_GLD_TABLE_ENTRY(Y35A_GLD_SLOT_RECLAIM_TEXTURE,                 gldReclaimTexture),
    Y35A_GLD_TABLE_ENTRY(Y35A_GLD_SLOT_DESTROY_TEXTURE,                 gldDestroyTexture),
    Y35A_GLD_TABLE_ENTRY(Y35A_GLD_SLOT_COPY_TEX_SUB_IMAGE,              gldCopyTexSubImage),
    Y35A_GLD_TABLE_ENTRY(Y35A_GLD_SLOT_MODIFY_TEX_SUB_IMAGE,            gldModifyTexSubImage),
    Y35A_GLD_TABLE_ENTRY(Y35A_GLD_SLOT_GET_TEXTURE_LEVEL_INFO,          gldGetTextureLevelInfo),
    Y35A_GLD_TABLE_ENTRY(Y35A_GLD_SLOT_RESTORE_TEXTURE_DATA,            gldRestoreTextureData),
    Y35A_GLD_TABLE_ENTRY(Y35A_GLD_SLOT_GET_TEXTURE_ALLOC_IDENTIFIERS,   gldGetTextureAllocationIdentifiers),
    Y35A_GLD_TABLE_ENTRY(Y35A_GLD_SLOT_COPY_TEXTURE_DATA,               gldCopyTextureData),
    Y35A_GLD_TABLE_ENTRY(Y35A_GLD_SLOT_CREATE_BUFFER,                   gldCreateBuffer),
    Y35A_GLD_TABLE_ENTRY(Y35A_GLD_SLOT_BUFFER_SUB_DATA,                 gldBufferSubData),
    Y35A_GLD_TABLE_ENTRY(Y35A_GLD_SLOT_COPY_BUFFER_SUB_DATA,            gldCopyBufferSubData),
    Y35A_GLD_TABLE_ENTRY(Y35A_GLD_SLOT_LOAD_BUFFER,                     gldLoadBuffer),
    Y35A_GLD_TABLE_ENTRY(Y35A_GLD_SLOT_RESTORE_BUFFER_DATA,             gldRestoreBufferData),
    Y35A_GLD_TABLE_ENTRY(Y35A_GLD_SLOT_UNBIND_BUFFER,                   gldUnbindBuffer),
    Y35A_GLD_TABLE_ENTRY(Y35A_GLD_SLOT_RECLAIM_BUFFER,                  gldReclaimBuffer),
    Y35A_GLD_TABLE_ENTRY(Y35A_GLD_SLOT_DESTROY_BUFFER,                  gldDestroyBuffer),
    Y35A_GLD_TABLE_ENTRY(Y35A_GLD_SLOT_GET_BUFFER_ALLOC_IDENTIFIERS,    gldGetBufferAllocationIdentifiers),
    Y35A_GLD_TABLE_ENTRY(Y35A_GLD_SLOT_GET_MEMORY_PLUGIN,               gldGetMemoryPlugin),
    Y35A_GLD_TABLE_ENTRY(Y35A_GLD_SLOT_SET_MEMORY_PLUGIN,               gldSetMemoryPlugin),
    Y35A_GLD_TABLE_ENTRY(Y35A_GLD_SLOT_TEST_MEMORY_PLUGIN,              gldTestMemoryPlugin),
    Y35A_GLD_TABLE_ENTRY(Y35A_GLD_SLOT_FLUSH_MEMORY_PLUGIN,             gldFlushMemoryPlugin),
    Y35A_GLD_TABLE_ENTRY(Y35A_GLD_SLOT_DESTROY_MEMORY_PLUGIN,           gldDestroyMemoryPlugin),
    Y35A_GLD_TABLE_ENTRY(Y35A_GLD_SLOT_CREATE_FRAMEBUFFER,              gldCreateFramebuffer),
    Y35A_GLD_TABLE_ENTRY(Y35A_GLD_SLOT_LOAD_FRAMEBUFFER,                gldLoadFramebuffer),
    Y35A_GLD_TABLE_ENTRY(Y35A_GLD_SLOT_UNBIND_FRAMEBUFFER,              gldUnbindFramebuffer),
    Y35A_GLD_TABLE_ENTRY(Y35A_GLD_SLOT_DISCARD_FRAMEBUFFER,             gldDiscardFramebuffer),
    Y35A_GLD_TABLE_ENTRY(Y35A_GLD_SLOT_RECLAIM_FRAMEBUFFER,             gldReclaimFramebuffer),
    Y35A_GLD_TABLE_ENTRY(Y35A_GLD_SLOT_DESTROY_FRAMEBUFFER,             gldDestroyFramebuffer),
    Y35A_GLD_TABLE_ENTRY(Y35A_GLD_SLOT_CREATE_PIPELINE_PROGRAM,         gldCreatePipelineProgram),
    Y35A_GLD_TABLE_ENTRY(Y35A_GLD_SLOT_GET_PIPELINE_PROGRAM_INFO,       gldGetPipelineProgramInfo),
    Y35A_GLD_TABLE_ENTRY(Y35A_GLD_SLOT_MODIFY_PIPELINE_PROGRAM,         gldModifyPipelineProgram),
    Y35A_GLD_TABLE_ENTRY(Y35A_GLD_SLOT_UNBIND_PIPELINE_PROGRAM,         gldUnbindPipelineProgram),
    Y35A_GLD_TABLE_ENTRY(Y35A_GLD_SLOT_DESTROY_PIPELINE_PROGRAM,        gldDestroyPipelineProgram),
    Y35A_GLD_TABLE_ENTRY(Y35A_GLD_SLOT_CREATE_PROGRAM,                  gldCreateProgram),
    Y35A_GLD_TABLE_ENTRY(Y35A_GLD_SLOT_DESTROY_PROGRAM,                 gldDestroyProgram),
    Y35A_GLD_TABLE_ENTRY(Y35A_GLD_SLOT_CREATE_VERTEX_ARRAY,             gldCreateVertexArray),
    Y35A_GLD_TABLE_ENTRY(Y35A_GLD_SLOT_MODIFY_VERTEX_ARRAY,             gldModifyVertexArray),
    Y35A_GLD_TABLE_ENTRY(Y35A_GLD_SLOT_FLUSH_VERTEX_ARRAY,              gldFlushVertexArray),
    Y35A_GLD_TABLE_ENTRY(Y35A_GLD_SLOT_UNBIND_VERTEX_ARRAY,             gldUnbindVertexArray),
    Y35A_GLD_TABLE_ENTRY(Y35A_GLD_SLOT_RECLAIM_VERTEX_ARRAY,            gldReclaimVertexArray),
    Y35A_GLD_TABLE_ENTRY(Y35A_GLD_SLOT_DESTROY_VERTEX_ARRAY,            gldDestroyVertexArray),
    Y35A_GLD_TABLE_ENTRY(Y35A_GLD_SLOT_CREATE_FENCE,                    gldCreateFence),
    Y35A_GLD_TABLE_ENTRY(Y35A_GLD_SLOT_SET_FENCE_ON_CONTEXT,            gldSetFenceOnContext),
    Y35A_GLD_TABLE_ENTRY(Y35A_GLD_SLOT_SET_FENCE_ON_QUEUE,              gldSetFenceOnQueue),
    Y35A_GLD_TABLE_ENTRY(Y35A_GLD_SLOT_CLEAR_FENCE,                     gldClearFence),
    Y35A_GLD_TABLE_ENTRY(Y35A_GLD_SLOT_FLUSH_FENCE_ON_QUEUE,            gldFlushFenceOnQueue),
    Y35A_GLD_TABLE_ENTRY(Y35A_GLD_SLOT_FINISH_FENCE_ON_QUEUE,           gldFinishFenceOnQueue),
    Y35A_GLD_TABLE_ENTRY(Y35A_GLD_SLOT_WAIT_FOR_FENCE_ON_CONTEXT,       gldWaitForFenceOnContext),
    Y35A_GLD_TABLE_ENTRY(Y35A_GLD_SLOT_WAIT_FOR_FENCE_ON_QUEUE,         gldWaitForFenceOnQueue),
    Y35A_GLD_TABLE_ENTRY(Y35A_GLD_SLOT_GET_FENCE_STATUS,                gldGetFenceStatus),
    Y35A_GLD_TABLE_ENTRY(Y35A_GLD_SLOT_GET_FENCE_PROFILING_INFO,        gldGetFenceProfilingInfo),
    Y35A_GLD_TABLE_ENTRY(Y35A_GLD_SLOT_DESTROY_FENCE,                   gldDestroyFence),
    Y35A_GLD_TABLE_ENTRY(Y35A_GLD_SLOT_CREATE_QUERY,                    gldCreateQuery),
    Y35A_GLD_TABLE_ENTRY(Y35A_GLD_SLOT_MODIFY_QUERY,                    gldModifyQuery),
    Y35A_GLD_TABLE_ENTRY(Y35A_GLD_SLOT_GET_QUERY_INFO,                  gldGetQueryInfo),
    Y35A_GLD_TABLE_ENTRY(Y35A_GLD_SLOT_DESTROY_QUERY,                   gldDestroyQuery),
    Y35A_GLD_TABLE_ENTRY(Y35A_GLD_SLOT_OBJECT_PURGEABLE,                gldObjectPurgeable),
    Y35A_GLD_TABLE_ENTRY(Y35A_GLD_SLOT_OBJECT_UNPURGEABLE,              gldObjectUnpurgeable),
    Y35A_GLD_TABLE_ENTRY(Y35A_GLD_SLOT_CREATE_SAMPLER,                  gldCreateSampler),
    Y35A_GLD_TABLE_ENTRY(Y35A_GLD_SLOT_DESTROY_SAMPLER,                 gldDestroySampler),
    Y35A_GLD_TABLE_ENTRY(Y35A_GLD_SLOT_CREATE_COMPUTE_CONTEXT,          gldCreateComputeContext),
    Y35A_GLD_TABLE_ENTRY(Y35A_GLD_SLOT_DESTROY_COMPUTE_CONTEXT,         gldDestroyComputeContext),
    Y35A_GLD_TABLE_ENTRY(Y35A_GLD_SLOT_CREATE_QUEUE,                    gldCreateQueue),
    Y35A_GLD_TABLE_ENTRY(Y35A_GLD_SLOT_DESTROY_QUEUE,                   gldDestroyQueue),
    Y35A_GLD_TABLE_ENTRY(Y35A_GLD_SLOT_FLUSH_QUEUE,                     gldFlushQueue),
    Y35A_GLD_TABLE_ENTRY(Y35A_GLD_SLOT_FINISH_QUEUE,                    gldFinishQueue),
    Y35A_GLD_TABLE_ENTRY(Y35A_GLD_SLOT_CREATE_COMPUTE_MODULE,           gldCreateComputeModule),
    Y35A_GLD_TABLE_ENTRY(Y35A_GLD_SLOT_DESTROY_COMPUTE_MODULE,          gldDestroyComputeModule),
    Y35A_GLD_TABLE_ENTRY(Y35A_GLD_SLOT_COMPILE_COMPUTE_MODULE,          gldCompileComputeModule),
    Y35A_GLD_TABLE_ENTRY(Y35A_GLD_SLOT_LINK_COMPUTE_MODULES,            gldLinkComputeModules),
    Y35A_GLD_TABLE_ENTRY(Y35A_GLD_SLOT_WRITE_COMPUTE_MODULE_BINARY,     gldWriteComputeModuleBinary),
    Y35A_GLD_TABLE_ENTRY(Y35A_GLD_SLOT_CREATE_COMPUTE_PROGRAM,          gldCreateComputeProgram),
    Y35A_GLD_TABLE_ENTRY(Y35A_GLD_SLOT_DESTROY_COMPUTE_PROGRAM,         gldDestroyComputeProgram),
    Y35A_GLD_TABLE_ENTRY(Y35A_GLD_SLOT_LINK_COMPUTE_PROGRAM,            gldLinkComputeProgram),
    Y35A_GLD_TABLE_ENTRY(Y35A_GLD_SLOT_BUILD_COMPUTE_PROGRAM,           gldBuildComputeProgram),
    Y35A_GLD_TABLE_ENTRY(Y35A_GLD_SLOT_WRITE_COMPUTE_PROGRAM_BINARY,    gldWriteComputeProgramBinary),
    Y35A_GLD_TABLE_ENTRY(Y35A_GLD_SLOT_CREATE_KERNEL,                   gldCreateKernel),
    Y35A_GLD_TABLE_ENTRY(Y35A_GLD_SLOT_DESTROY_KERNEL,                  gldDestroyKernel),
    Y35A_GLD_TABLE_ENTRY(Y35A_GLD_SLOT_EXECUTE_KERNEL,                  gldExecuteKernel),
    Y35A_GLD_TABLE_ENTRY(Y35A_GLD_SLOT_EXECUTE_NATIVE_KERNEL,           gldExecuteNativeKernel),
    Y35A_GLD_TABLE_ENTRY(Y35A_GLD_SLOT_COPY_BUFFER_DATA_WITH_QUEUE,     gldCopyBufferDataWithQueue),
    Y35A_GLD_TABLE_ENTRY(Y35A_GLD_SLOT_COPY_TEXTURE_DATA_WITH_QUEUE,    gldCopyTextureDataWithQueue),
    Y35A_GLD_TABLE_ENTRY(Y35A_GLD_SLOT_COPY_BUF_TO_TEX_WITH_QUEUE,      gldCopyBufferDataToTextureWithQueue),
    Y35A_GLD_TABLE_ENTRY(Y35A_GLD_SLOT_COPY_TEX_TO_BUF_WITH_QUEUE,      gldCopyTextureDataToBufferWithQueue),
    Y35A_GLD_TABLE_ENTRY(Y35A_GLD_SLOT_READ_TEXTURE_DATA,               gldReadTextureData),
    Y35A_GLD_TABLE_ENTRY(Y35A_GLD_SLOT_FINISH_BUFFER_CPU_ACCESS,        gldFinishBufferCPUAccess)
};

#if defined(__clang__) || defined(__GNUC__)
#pragma GCC diagnostic pop
#endif

Y35A_STATIC_ASSERT(
    sizeof(g_y35a_gld_export_table) / sizeof(g_y35a_gld_export_table[0]) == Y35A_GLD_SYMBOL_COUNT,
    "export table must contain exactly 129 entries");

y35a_shim_status_t y35a_shim_get_export_table(
    const y35a_gld_export_entry_t **out_table,
    size_t                         *out_count) {
    if (out_table == NULL || out_count == NULL) {
        return Y35A_SHIM_ERR_INVALID_ARG;
    }
    *out_table = g_y35a_gld_export_table;
    *out_count = Y35A_GLD_SYMBOL_COUNT;
    return Y35A_SHIM_OK;
}

y35a_shim_status_t y35a_shim_validate_export_table(
    const y35a_gld_export_entry_t *table,
    size_t                         count,
    y35a_shim_sym_resolver_fn_t    resolver,
    void                          *resolver_ctx,
    size_t                        *out_failed_slot) {
    size_t i;
    if (out_failed_slot != NULL) {
        *out_failed_slot = Y35A_GLD_SYMBOL_COUNT;
    }
    if (table == NULL) {
        return Y35A_SHIM_ERR_INVALID_ARG;
    }
    if (count != Y35A_GLD_SYMBOL_COUNT) {
        return Y35A_SHIM_ERR_TABLE_ORDER;
    }
    for (i = 0u; i < Y35A_GLD_SYMBOL_COUNT; ++i) {
        uint32_t expected_off = (uint32_t)(Y35A_GLD_PLUGIN_TABLE_OFFSET + (i * 8u));
        void *resolved;
        if (table[i].slot != (uint32_t)i ||
            table[i].plugin_offset != expected_off ||
            table[i].name == NULL ||
            strcmp(table[i].name, g_y35a_gld_export_table[i].name) != 0) {
            if (out_failed_slot != NULL) {
                *out_failed_slot = i;
            }
            return Y35A_SHIM_ERR_TABLE_ORDER;
        }
        resolved = (resolver != NULL) ? resolver(table[i].name, resolver_ctx) : table[i].fn;
        if (resolved == NULL) {
            if (out_failed_slot != NULL) {
                *out_failed_slot = i;
            }
            return Y35A_SHIM_ERR_SYMBOL_MISSING;
        }
    }
    return Y35A_SHIM_OK;
}

y35a_shim_status_t y35a_shim_validate_gld_version(
    uint32_t        ret,
    uint32_t        major,
    uint32_t        minor,
    uint32_t        flags,
    uint32_t        renderer_id,
    const uint32_t *existing_effective_ids,
    size_t          existing_count,
    uint32_t       *out_effective_id,
    int            *out_is_float_sw,
    uint32_t       *out_float_device_id) {
    uint32_t effective_id;
    size_t i;

    if (out_effective_id == NULL || out_is_float_sw == NULL || out_float_device_id == NULL) {
        return Y35A_SHIM_ERR_INVALID_ARG;
    }
    *out_effective_id = 0u;
    *out_is_float_sw = 0;
    *out_float_device_id = 0u;

    if (existing_count > 0u && existing_effective_ids == NULL) {
        return Y35A_SHIM_ERR_INVALID_ARG;
    }
    if (ret == 0u ||
        major != Y35A_GLD_REQ_MAJOR ||
        minor != Y35A_GLD_REQ_MINOR ||
        flags != Y35A_GLD_REQ_FLAGS) {
        return Y35A_SHIM_ERR_VERSION_MISMATCH;
    }
    if ((renderer_id & ~Y35A_GLD_RENDERER_ID_ALLOWED_MASK) != 0u) {
        return Y35A_SHIM_ERR_RENDERER_ID_INVALID;
    }
    effective_id = renderer_id | Y35A_GLD_RENDERER_ID_OR_FLAG;
    for (i = 0u; i < existing_count; ++i) {
        if (existing_effective_ids[i] == effective_id) {
            return Y35A_SHIM_ERR_RENDERER_ID_COLLISION;
        }
    }
    *out_effective_id = effective_id;
    if ((renderer_id & Y35A_GLD_RENDERER_ID_FLOAT_MASK) == 0x400u) {
        *out_is_float_sw = 1;
        *out_float_device_id = Y35A_GLD_FLOAT_DEVICE_ID_TAG | (renderer_id & Y35A_GLD_RENDERER_ID_ALLOWED_MASK);
    }
    return Y35A_SHIM_OK;
}

y35a_shim_status_t y35a_shim_check_quartzcore_api(
    uint32_t eagl_api,
    uint32_t pf_renderer_caps) {
    /* QuartzCore strictly checks [ctx API] == 3 at 0x185309eb0, 0x185372f48, 0x1854abb60. */
    if (eagl_api != (uint32_t)Y35A_QC_REQ_EAGL_API) {
        return Y35A_SHIM_ERR_UNSUPPORTED_API;
    }
    /* EAGLSharegroup initWithAPI: requires bit 8 (0x100) and, for API 3, 0x20000. */
    if ((pf_renderer_caps & Y35A_GLI_PF_FLAG_ES_BASE_BIT) == 0u ||
        (pf_renderer_caps & Y35A_GLI_PF_FLAG_GLES3_BIT) == 0u) {
        return Y35A_SHIM_ERR_UNSUPPORTED_API;
    }
    return Y35A_SHIM_OK;
}

y35a_shim_status_t y35a_shim_map_iosurface_format(
    uint32_t                          fourcc,
    uint32_t                          target,
    uint32_t                          requested_internal_format,
    uint32_t                          requested_format,
    uint32_t                          requested_type,
    y35a_shim_iosurface_format_map_t *out_map) {
    uint32_t canon_internal;
    uint32_t canon_format;
    uint32_t canon_type;
    uint32_t bgra_dual = 0u;
    int is_rb;

    if (out_map == NULL) {
        return Y35A_SHIM_ERR_INVALID_ARG;
    }
    memset(out_map, 0, sizeof(*out_map));

    if (!is_valid_gl_target(target)) {
        return Y35A_SHIM_ERR_UNSUPPORTED_FORMAT;
    }
    is_rb = (target == Y35A_GL_RENDERBUFFER);

    switch (fourcc) {
        case Y35A_FOURCC_BGRA:
        case Y35A_FOURCC_S32B:
            bgra_dual = 1u;
            canon_internal = is_rb ? Y35A_GL_RGBA8 : Y35A_GL_RGBA;
            canon_format   = Y35A_GL_BGRA_EXT;
            canon_type     = Y35A_GL_UNSIGNED_INT_8_8_8_8_REV;
            if (requested_format != 0u && requested_format != Y35A_GL_BGRA_EXT) {
                return Y35A_SHIM_ERR_UNSUPPORTED_FORMAT;
            }
            if (requested_type != 0u) {
                if (requested_type != Y35A_GL_UNSIGNED_BYTE &&
                    requested_type != Y35A_GL_UNSIGNED_INT_8_8_8_8_REV) {
                    return Y35A_SHIM_ERR_UNSUPPORTED_FORMAT;
                }
                canon_type = requested_type;
            }
            if (requested_internal_format != 0u) {
                if (requested_internal_format != Y35A_GL_RGBA &&
                    requested_internal_format != Y35A_GL_RGBA8 &&
                    requested_internal_format != Y35A_GL_SRGB8_ALPHA8) {
                    return Y35A_SHIM_ERR_UNSUPPORTED_FORMAT;
                }
                canon_internal = requested_internal_format;
            }
            break;

        case Y35A_FOURCC_RGBA:
            canon_internal = is_rb ? Y35A_GL_RGBA8 : Y35A_GL_RGBA;
            canon_format   = Y35A_GL_RGBA;
            canon_type     = Y35A_GL_UNSIGNED_INT_8_8_8_8_REV;
            if (requested_format != 0u && requested_format != Y35A_GL_RGBA) {
                return Y35A_SHIM_ERR_UNSUPPORTED_FORMAT;
            }
            if (requested_type != 0u && requested_type != Y35A_GL_UNSIGNED_INT_8_8_8_8_REV) {
                return Y35A_SHIM_ERR_UNSUPPORTED_FORMAT;
            }
            if (requested_internal_format != 0u) {
                if (requested_internal_format != Y35A_GL_RGBA &&
                    requested_internal_format != Y35A_GL_RGBA8) {
                    return Y35A_SHIM_ERR_UNSUPPORTED_FORMAT;
                }
                canon_internal = requested_internal_format;
            }
            break;

        case Y35A_FOURCC_L565:
            canon_internal = is_rb ? Y35A_GL_RGB565 : Y35A_GL_RGB;
            canon_format   = Y35A_GL_RGB;
            canon_type     = Y35A_GL_UNSIGNED_SHORT_5_6_5;
            if ((requested_format != 0u && requested_format != canon_format) ||
                (requested_type != 0u && requested_type != canon_type) ||
                (requested_internal_format != 0u &&
                 requested_internal_format != Y35A_GL_RGB &&
                 requested_internal_format != Y35A_GL_RGB565)) {
                return Y35A_SHIM_ERR_UNSUPPORTED_FORMAT;
            }
            if (requested_internal_format != 0u) {
                canon_internal = requested_internal_format;
            }
            break;

        case Y35A_FOURCC_5551:
        case Y35A_FOURCC_S555:
        case Y35A_FOURCC_s551:
            canon_internal = is_rb ? Y35A_GL_RGB5_A1 : Y35A_GL_RGBA;
            canon_format   = Y35A_GL_RGBA;
            canon_type     = Y35A_GL_UNSIGNED_SHORT_1_5_5_5_REV;
            if ((requested_format != 0u && requested_format != canon_format) ||
                (requested_type != 0u && requested_type != canon_type) ||
                (requested_internal_format != 0u &&
                 requested_internal_format != Y35A_GL_RGBA &&
                 requested_internal_format != Y35A_GL_RGB5_A1)) {
                return Y35A_SHIM_ERR_UNSUPPORTED_FORMAT;
            }
            if (requested_internal_format != 0u) {
                canon_internal = requested_internal_format;
            }
            break;

        case Y35A_FOURCC_4444:
            canon_internal = is_rb ? Y35A_GL_RGBA4 : Y35A_GL_RGBA;
            canon_format   = Y35A_GL_BGRA_EXT;
            canon_type     = Y35A_GL_UNSIGNED_SHORT_4_4_4_4_REV;
            if ((requested_format != 0u && requested_format != canon_format) ||
                (requested_type != 0u && requested_type != canon_type) ||
                (requested_internal_format != 0u &&
                 requested_internal_format != Y35A_GL_RGBA &&
                 requested_internal_format != Y35A_GL_RGBA4)) {
                return Y35A_SHIM_ERR_UNSUPPORTED_FORMAT;
            }
            if (requested_internal_format != 0u) {
                canon_internal = requested_internal_format;
            }
            break;

        case Y35A_FOURCC_L008:
            canon_internal = Y35A_GL_LUMINANCE;
            canon_format   = Y35A_GL_LUMINANCE;
            canon_type     = Y35A_GL_UNSIGNED_BYTE;
            if ((requested_format != 0u && requested_format != canon_format) ||
                (requested_type != 0u && requested_type != canon_type) ||
                (requested_internal_format != 0u && requested_internal_format != canon_internal)) {
                return Y35A_SHIM_ERR_UNSUPPORTED_FORMAT;
            }
            break;

        case Y35A_FOURCC_A008:
            canon_internal = Y35A_GL_ALPHA;
            canon_format   = Y35A_GL_ALPHA;
            canon_type     = Y35A_GL_UNSIGNED_BYTE;
            if ((requested_format != 0u && requested_format != canon_format) ||
                (requested_type != 0u && requested_type != canon_type) ||
                (requested_internal_format != 0u && requested_internal_format != canon_internal)) {
                return Y35A_SHIM_ERR_UNSUPPORTED_FORMAT;
            }
            break;

        default:
            return Y35A_SHIM_ERR_UNSUPPORTED_FORMAT;
    }

    out_map->fourcc                   = fourcc;
    out_map->target                   = target;
    out_map->internal_format          = canon_internal;
    out_map->format                   = canon_format;
    out_map->type                     = canon_type;
    out_map->is_bgra_dual_type_compat = bgra_dual;
    return Y35A_SHIM_OK;
}

y35a_shim_status_t y35a_shim_validate_iosurface_tex_desc(
    const y35a_gli_iosurface_tex_desc_t *desc) {
    if (desc == NULL) {
        return Y35A_SHIM_ERR_INVALID_ARG;
    }
    if (desc->iosurface_id == 0u ||
        desc->width == 0u ||
        desc->height == 0u ||
        desc->reserved_zero != 0u ||
        !is_valid_gl_target(desc->target)) {
        return Y35A_SHIM_ERR_UNSUPPORTED_FORMAT;
    }
    if (desc->format == Y35A_GL_BGRA_EXT) {
        y35a_shim_iosurface_format_map_t mapped;
        return y35a_shim_map_iosurface_format(
            Y35A_FOURCC_BGRA,
            desc->target,
            desc->internal_format,
            desc->format,
            desc->type,
            &mapped);
    }
    if (desc->format == Y35A_GL_RGBA &&
        (desc->internal_format == Y35A_GL_RGBA || desc->internal_format == Y35A_GL_RGBA8) &&
        (desc->type == Y35A_GL_UNSIGNED_INT_8_8_8_8_REV || desc->type == Y35A_GL_UNSIGNED_BYTE)) {
        return Y35A_SHIM_OK;
    }
    if (desc->format == Y35A_GL_RGB &&
        (desc->internal_format == Y35A_GL_RGB || desc->internal_format == Y35A_GL_RGB565) &&
        desc->type == Y35A_GL_UNSIGNED_SHORT_5_6_5) {
        return Y35A_SHIM_OK;
    }
    if (desc->format == Y35A_GL_LUMINANCE &&
        desc->internal_format == Y35A_GL_LUMINANCE &&
        desc->type == Y35A_GL_UNSIGNED_BYTE) {
        return Y35A_SHIM_OK;
    }
    if (desc->format == Y35A_GL_ALPHA &&
        desc->internal_format == Y35A_GL_ALPHA &&
        desc->type == Y35A_GL_UNSIGNED_BYTE) {
        return Y35A_SHIM_OK;
    }
    return Y35A_SHIM_ERR_UNSUPPORTED_FORMAT;
}

y35a_shim_status_t y35a_shim_validate_native_window(
    const y35a_eagl_native_window_t *win) {
    if (win == NULL) {
        return Y35A_SHIM_ERR_INVALID_ARG;
    }
    if (win->version < 1) {
        return Y35A_SHIM_ERR_INVALID_NATIVE_WINDOW;
    }
    if (win->acquire == NULL ||
        win->release == NULL ||
        win->get_iosurface == NULL ||
        win->present == NULL) {
        return Y35A_SHIM_ERR_INVALID_NATIVE_WINDOW;
    }
    if (win->version >= 2 && win->get_flags == NULL) {
        return Y35A_SHIM_ERR_INVALID_NATIVE_WINDOW;
    }
    return Y35A_SHIM_OK;
}

/* --------------------------------------------------------------------------
 * Separate lifecycle exports
 * -------------------------------------------------------------------------- */
void gldInitializeLibrary(
    const uint32_t                 *io_services,
    const uint32_t                 *display_masks,
    uint32_t                        renderer_mask,
    y35a_gld_get_surface_props_fn_t get_surface_props,
    y35a_gld_get_new_surface_fn_t   get_new_surface,
    uint32_t                        flags) {
    uint32_t svc_count = 0u;
    (void)display_masks;
    if (io_services != NULL) {
        /* Bounded scan only; never dereferenced as an IOKit handle offline. */
        while (svc_count < 32u && io_services[svc_count] != 0u) {
            svc_count++;
        }
    }
    g_get_surface_props_cb         = get_surface_props;
    g_get_new_surface_cb           = get_new_surface;
    g_stats.initialized            = 1u;
    g_stats.init_calls++;
    g_stats.last_renderer_mask     = renderer_mask;
    g_stats.last_init_flags        = flags;
    g_stats.recorded_service_count = svc_count;
    g_stats.last_error             = (int32_t)Y35A_SHIM_OK;
}

void gldTerminateLibrary(void) {
    g_get_surface_props_cb         = NULL;
    g_get_new_surface_cb           = NULL;
    g_stats.initialized            = 0u;
    g_stats.terminate_calls++;
    g_stats.recorded_service_count = 0u;
    g_stats.last_error             = (int32_t)Y35A_SHIM_OK;
}

/* --------------------------------------------------------------------------
 * Implemented metadata/error slots: [0], [22], [23]
 * -------------------------------------------------------------------------- */
uint32_t gldGetVersion(
    uint32_t *out_major,
    uint32_t *out_minor,
    uint32_t *out_flags,
    uint32_t *out_renderer_id) {
    g_stats.version_queries++;
    if (out_major == NULL || out_minor == NULL || out_flags == NULL || out_renderer_id == NULL) {
        g_stats.last_error = (int32_t)Y35A_SHIM_ERR_INVALID_ARG;
        return 0u;
    }
    *out_major       = Y35A_GLD_REQ_MAJOR;
    *out_minor       = Y35A_GLD_REQ_MINOR;
    *out_flags       = Y35A_GLD_REQ_FLAGS;
    *out_renderer_id = Y35A_SHIM_GLD_RENDERER_ID_A306;
    g_stats.last_error = (int32_t)Y35A_SHIM_OK;
    return 1u;
}

const char *gldGetDeviceString(void *device_priv, uint32_t pname) {
    (void)device_priv;
    g_stats.device_string_queries++;
    switch (pname) {
        case Y35A_SHIM_GL_VENDOR_ENUM:
            g_stats.last_error = (int32_t)Y35A_SHIM_OK;
            return k_vendor_str;
        case Y35A_SHIM_GL_RENDERER_ENUM:
            g_stats.last_error = (int32_t)Y35A_SHIM_OK;
            return k_renderer_str;
        case Y35A_SHIM_GL_VERSION_ENUM:
            g_stats.last_error = (int32_t)Y35A_SHIM_OK;
            return k_version_str;
        case Y35A_SHIM_GL_EXTENSIONS_ENUM:
            g_stats.last_error = (int32_t)Y35A_SHIM_OK;
            return k_ext_str;
        default:
            g_stats.last_error = (int32_t)Y35A_SHIM_ERR_INVALID_ARG;
            return NULL;
    }
}

int32_t gldGetError(void *ctx) {
    (void)ctx;
    g_stats.error_queries++;
    return g_stats.last_error;
}

/* --------------------------------------------------------------------------
 * Remaining 126 unimplemented GPU backend slots: fail explicitly with -6
 * -------------------------------------------------------------------------- */
int32_t gldCreateDevice(void **out_device_priv, uint32_t display_mask, void *io_data_out) {
    (void)display_mask; (void)io_data_out;
    return fail_unimplemented((uint32_t)Y35A_GLD_SLOT_CREATE_DEVICE, out_device_priv);
}
int32_t gldDestroyDevice(void *device_priv) {
    (void)device_priv;
    return fail_unimplemented((uint32_t)Y35A_GLD_SLOT_DESTROY_DEVICE, NULL);
}
int32_t gldPopulateRendererInfo(void *device_priv, void *out_info) {
    (void)device_priv; (void)out_info;
    return fail_unimplemented((uint32_t)Y35A_GLD_SLOT_POPULATE_RENDERER_INFO, NULL);
}
int32_t gldCreateDevicePartitionGroup(void *a0, void *a1, void **out) {
    (void)a0; (void)a1;
    return fail_unimplemented((uint32_t)Y35A_GLD_SLOT_CREATE_DEVICE_PARTITION_GROUP, out);
}
int32_t gldDestroyDevicePartitionGroup(void *a0) {
    (void)a0;
    return fail_unimplemented((uint32_t)Y35A_GLD_SLOT_DESTROY_DEVICE_PARTITION_GROUP, NULL);
}
int32_t gldCreateDevicePartition(void *a0, void *a1, void **out) {
    (void)a0; (void)a1;
    return fail_unimplemented((uint32_t)Y35A_GLD_SLOT_CREATE_DEVICE_PARTITION, out);
}
int32_t gldDestroyDevicePartition(void *a0) {
    (void)a0;
    return fail_unimplemented((uint32_t)Y35A_GLD_SLOT_DESTROY_DEVICE_PARTITION, NULL);
}
int32_t gldGetDevicePartitionInfo(void *a0, uint32_t pname, void *out) {
    (void)a0; (void)pname; (void)out;
    return fail_unimplemented((uint32_t)Y35A_GLD_SLOT_GET_DEVICE_PARTITION_INFO, NULL);
}
int32_t gldChoosePixelFormat(void **out_pf, const uint32_t *attribs) {
    (void)attribs;
    return fail_unimplemented((uint32_t)Y35A_GLD_SLOT_CHOOSE_PIXEL_FORMAT, out_pf);
}
int32_t gldDestroyPixelFormat(void *pf) {
    (void)pf;
    return fail_unimplemented((uint32_t)Y35A_GLD_SLOT_DESTROY_PIXEL_FORMAT, NULL);
}
int32_t gldCreateShareGroup(void *a0, void **out) {
    (void)a0;
    return fail_unimplemented((uint32_t)Y35A_GLD_SLOT_CREATE_SHARE_GROUP, out);
}
int32_t gldDestroyShareGroup(void *a0) {
    (void)a0;
    return fail_unimplemented((uint32_t)Y35A_GLD_SLOT_DESTROY_SHARE_GROUP, NULL);
}
int32_t gldCreateContext(void *device_priv, void *gli_ctx_sub, void *sharegroup_or_pf,
                         void *limits_out, void *gli_err_ptr, void *ctx_out) {
    (void)device_priv; (void)gli_ctx_sub; (void)sharegroup_or_pf;
    (void)limits_out; (void)gli_err_ptr; (void)ctx_out;
    return fail_unimplemented((uint32_t)Y35A_GLD_SLOT_CREATE_CONTEXT, NULL);
}
int32_t gldReclaimContext(void *ctx) {
    (void)ctx;
    return fail_unimplemented((uint32_t)Y35A_GLD_SLOT_RECLAIM_CONTEXT, NULL);
}
int32_t gldDestroyContext(void *ctx) {
    (void)ctx;
    return fail_unimplemented((uint32_t)Y35A_GLD_SLOT_DESTROY_CONTEXT, NULL);
}
int32_t gldAttachDrawable(void *gld_ctx, uint32_t type, void *drawable,
                          int32_t virtual_screen, void *options, void *out_info) {
    (void)gld_ctx; (void)type; (void)drawable; (void)virtual_screen; (void)options; (void)out_info;
    return fail_unimplemented((uint32_t)Y35A_GLD_SLOT_ATTACH_DRAWABLE, NULL);
}
int32_t gldPopulateContextDispatch(void *ctx, void *dispatch) {
    (void)ctx; (void)dispatch;
    return fail_unimplemented((uint32_t)Y35A_GLD_SLOT_POPULATE_CONTEXT_DISPATCH, NULL);
}
int32_t gldUpdateDispatch(void *ctx, uint32_t flags) {
    (void)ctx; (void)flags;
    return fail_unimplemented((uint32_t)Y35A_GLD_SLOT_UPDATE_DISPATCH, NULL);
}
int32_t gldUpdateReadFramebuffer(void *ctx) {
    (void)ctx;
    return fail_unimplemented((uint32_t)Y35A_GLD_SLOT_UPDATE_READ_FRAMEBUFFER, NULL);
}
int32_t gldUpdateDrawFramebuffer(void *ctx) {
    (void)ctx;
    return fail_unimplemented((uint32_t)Y35A_GLD_SLOT_UPDATE_DRAW_FRAMEBUFFER, NULL);
}
int32_t gldUpdateTransformFeedbackState(void *ctx) {
    (void)ctx;
    return fail_unimplemented((uint32_t)Y35A_GLD_SLOT_UPDATE_TRANSFORM_FEEDBACK_STATE, NULL);
}
int32_t gldSetInteger(void *ctx, uint32_t pname, const void *val) {
    (void)ctx; (void)pname; (void)val;
    return fail_unimplemented((uint32_t)Y35A_GLD_SLOT_SET_INTEGER, NULL);
}
int32_t gldGetInteger(void *ctx, uint32_t pname, void *val) {
    (void)ctx; (void)pname; (void)val;
    return fail_unimplemented((uint32_t)Y35A_GLD_SLOT_GET_INTEGER, NULL);
}
int32_t gldClearFramebufferData(void *ctx, uint32_t mask) {
    (void)ctx; (void)mask;
    return fail_unimplemented((uint32_t)Y35A_GLD_SLOT_CLEAR_FRAMEBUFFER_DATA, NULL);
}
int32_t gldBlitFramebufferData(void *ctx, void *src, void *dst) {
    (void)ctx; (void)src; (void)dst;
    return fail_unimplemented((uint32_t)Y35A_GLD_SLOT_BLIT_FRAMEBUFFER_DATA, NULL);
}
int32_t gldReadFramebufferData(void *ctx, void *out_buf) {
    (void)ctx; (void)out_buf;
    return fail_unimplemented((uint32_t)Y35A_GLD_SLOT_READ_FRAMEBUFFER_DATA, NULL);
}
int32_t gldPresentFramebufferData(void *ctx, void *drawable) {
    (void)ctx; (void)drawable;
    return fail_unimplemented((uint32_t)Y35A_GLD_SLOT_PRESENT_FRAMEBUFFER_DATA, NULL);
}
int32_t gldFlushContext(void *ctx) {
    (void)ctx;
    return fail_unimplemented((uint32_t)Y35A_GLD_SLOT_FLUSH_CONTEXT, NULL);
}
int32_t gldFinishContext(void *ctx) {
    (void)ctx;
    return fail_unimplemented((uint32_t)Y35A_GLD_SLOT_FINISH_CONTEXT, NULL);
}
int32_t gldWaitForContext(void *ctx) {
    (void)ctx;
    return fail_unimplemented((uint32_t)Y35A_GLD_SLOT_WAIT_FOR_CONTEXT, NULL);
}
int32_t gldTestObject(void *ctx, void *obj) {
    (void)ctx; (void)obj;
    return fail_unimplemented((uint32_t)Y35A_GLD_SLOT_TEST_OBJECT, NULL);
}
int32_t gldFlushObject(void *ctx, void *obj) {
    (void)ctx; (void)obj;
    return fail_unimplemented((uint32_t)Y35A_GLD_SLOT_FLUSH_OBJECT, NULL);
}
int32_t gldFinishObject(void *ctx, void *obj) {
    (void)ctx; (void)obj;
    return fail_unimplemented((uint32_t)Y35A_GLD_SLOT_FINISH_OBJECT, NULL);
}
int32_t gldWaitForObject(void *ctx, void *obj) {
    (void)ctx; (void)obj;
    return fail_unimplemented((uint32_t)Y35A_GLD_SLOT_WAIT_FOR_OBJECT, NULL);
}
int32_t gldCreateTexture(void *ctx, void *desc, void **out) {
    (void)ctx; (void)desc;
    return fail_unimplemented((uint32_t)Y35A_GLD_SLOT_CREATE_TEXTURE, out);
}
int32_t gldIsTextureResident(void *ctx, void *tex) {
    (void)ctx; (void)tex;
    return fail_unimplemented((uint32_t)Y35A_GLD_SLOT_IS_TEXTURE_RESIDENT, NULL);
}
int32_t gldModifyTexture(void *ctx, void *tex, void *desc) {
    (void)ctx; (void)tex; (void)desc;
    return fail_unimplemented((uint32_t)Y35A_GLD_SLOT_MODIFY_TEXTURE, NULL);
}
int32_t gldGenerateTexMipmaps(void *ctx, void *tex) {
    (void)ctx; (void)tex;
    return fail_unimplemented((uint32_t)Y35A_GLD_SLOT_GENERATE_TEX_MIPMAPS, NULL);
}
int32_t gldLoadTexture(void *ctx, void *tex) {
    (void)ctx; (void)tex;
    return fail_unimplemented((uint32_t)Y35A_GLD_SLOT_LOAD_TEXTURE, NULL);
}
int32_t gldUnbindTexture(void *ctx, void *tex) {
    (void)ctx; (void)tex;
    return fail_unimplemented((uint32_t)Y35A_GLD_SLOT_UNBIND_TEXTURE, NULL);
}
int32_t gldReclaimTexture(void *ctx, void *tex) {
    (void)ctx; (void)tex;
    return fail_unimplemented((uint32_t)Y35A_GLD_SLOT_RECLAIM_TEXTURE, NULL);
}
int32_t gldDestroyTexture(void *ctx, void *tex) {
    (void)ctx; (void)tex;
    return fail_unimplemented((uint32_t)Y35A_GLD_SLOT_DESTROY_TEXTURE, NULL);
}
int32_t gldCopyTexSubImage(void *ctx, void *tex, void *desc) {
    (void)ctx; (void)tex; (void)desc;
    return fail_unimplemented((uint32_t)Y35A_GLD_SLOT_COPY_TEX_SUB_IMAGE, NULL);
}
int32_t gldModifyTexSubImage(void *ctx, void *tex, void *desc) {
    (void)ctx; (void)tex; (void)desc;
    return fail_unimplemented((uint32_t)Y35A_GLD_SLOT_MODIFY_TEX_SUB_IMAGE, NULL);
}
int32_t gldGetTextureLevelInfo(void *ctx, void *tex, void *out) {
    (void)ctx; (void)tex; (void)out;
    return fail_unimplemented((uint32_t)Y35A_GLD_SLOT_GET_TEXTURE_LEVEL_INFO, NULL);
}
int32_t gldRestoreTextureData(void *ctx, void *tex) {
    (void)ctx; (void)tex;
    return fail_unimplemented((uint32_t)Y35A_GLD_SLOT_RESTORE_TEXTURE_DATA, NULL);
}
int32_t gldGetTextureAllocationIdentifiers(void *ctx, void *tex, void *out) {
    (void)ctx; (void)tex; (void)out;
    return fail_unimplemented((uint32_t)Y35A_GLD_SLOT_GET_TEXTURE_ALLOC_IDENTIFIERS, NULL);
}
int32_t gldCopyTextureData(void *ctx, void *src, void *dst) {
    (void)ctx; (void)src; (void)dst;
    return fail_unimplemented((uint32_t)Y35A_GLD_SLOT_COPY_TEXTURE_DATA, NULL);
}
int32_t gldCreateBuffer(void *ctx, void *desc, void **out) {
    (void)ctx; (void)desc;
    return fail_unimplemented((uint32_t)Y35A_GLD_SLOT_CREATE_BUFFER, out);
}
int32_t gldBufferSubData(void *ctx, void *buf, void *desc) {
    (void)ctx; (void)buf; (void)desc;
    return fail_unimplemented((uint32_t)Y35A_GLD_SLOT_BUFFER_SUB_DATA, NULL);
}
int32_t gldCopyBufferSubData(void *ctx, void *src, void *dst) {
    (void)ctx; (void)src; (void)dst;
    return fail_unimplemented((uint32_t)Y35A_GLD_SLOT_COPY_BUFFER_SUB_DATA, NULL);
}
int32_t gldLoadBuffer(void *ctx, void *buf) {
    (void)ctx; (void)buf;
    return fail_unimplemented((uint32_t)Y35A_GLD_SLOT_LOAD_BUFFER, NULL);
}
int32_t gldRestoreBufferData(void *ctx, void *buf) {
    (void)ctx; (void)buf;
    return fail_unimplemented((uint32_t)Y35A_GLD_SLOT_RESTORE_BUFFER_DATA, NULL);
}
int32_t gldUnbindBuffer(void *ctx, void *buf) {
    (void)ctx; (void)buf;
    return fail_unimplemented((uint32_t)Y35A_GLD_SLOT_UNBIND_BUFFER, NULL);
}
int32_t gldReclaimBuffer(void *ctx, void *buf) {
    (void)ctx; (void)buf;
    return fail_unimplemented((uint32_t)Y35A_GLD_SLOT_RECLAIM_BUFFER, NULL);
}
int32_t gldDestroyBuffer(void *ctx, void *buf) {
    (void)ctx; (void)buf;
    return fail_unimplemented((uint32_t)Y35A_GLD_SLOT_DESTROY_BUFFER, NULL);
}
int32_t gldGetBufferAllocationIdentifiers(void *ctx, void *buf, void *out) {
    (void)ctx; (void)buf; (void)out;
    return fail_unimplemented((uint32_t)Y35A_GLD_SLOT_GET_BUFFER_ALLOC_IDENTIFIERS, NULL);
}
int32_t gldGetMemoryPlugin(void *ctx, void **out) {
    (void)ctx;
    return fail_unimplemented((uint32_t)Y35A_GLD_SLOT_GET_MEMORY_PLUGIN, out);
}
int32_t gldSetMemoryPlugin(void *ctx, void *plugin) {
    (void)ctx; (void)plugin;
    return fail_unimplemented((uint32_t)Y35A_GLD_SLOT_SET_MEMORY_PLUGIN, NULL);
}
int32_t gldTestMemoryPlugin(void *ctx, void *plugin) {
    (void)ctx; (void)plugin;
    return fail_unimplemented((uint32_t)Y35A_GLD_SLOT_TEST_MEMORY_PLUGIN, NULL);
}
int32_t gldFlushMemoryPlugin(void *ctx, void *plugin) {
    (void)ctx; (void)plugin;
    return fail_unimplemented((uint32_t)Y35A_GLD_SLOT_FLUSH_MEMORY_PLUGIN, NULL);
}
int32_t gldDestroyMemoryPlugin(void *ctx, void *plugin) {
    (void)ctx; (void)plugin;
    return fail_unimplemented((uint32_t)Y35A_GLD_SLOT_DESTROY_MEMORY_PLUGIN, NULL);
}
int32_t gldCreateFramebuffer(void *ctx, void *desc, void **out) {
    (void)ctx; (void)desc;
    return fail_unimplemented((uint32_t)Y35A_GLD_SLOT_CREATE_FRAMEBUFFER, out);
}
int32_t gldLoadFramebuffer(void *ctx, void *fb) {
    (void)ctx; (void)fb;
    return fail_unimplemented((uint32_t)Y35A_GLD_SLOT_LOAD_FRAMEBUFFER, NULL);
}
int32_t gldUnbindFramebuffer(void *ctx, void *fb) {
    (void)ctx; (void)fb;
    return fail_unimplemented((uint32_t)Y35A_GLD_SLOT_UNBIND_FRAMEBUFFER, NULL);
}
int32_t gldDiscardFramebuffer(void *ctx, void *fb) {
    (void)ctx; (void)fb;
    return fail_unimplemented((uint32_t)Y35A_GLD_SLOT_DISCARD_FRAMEBUFFER, NULL);
}
int32_t gldReclaimFramebuffer(void *ctx, void *fb) {
    (void)ctx; (void)fb;
    return fail_unimplemented((uint32_t)Y35A_GLD_SLOT_RECLAIM_FRAMEBUFFER, NULL);
}
int32_t gldDestroyFramebuffer(void *ctx, void *fb) {
    (void)ctx; (void)fb;
    return fail_unimplemented((uint32_t)Y35A_GLD_SLOT_DESTROY_FRAMEBUFFER, NULL);
}
int32_t gldCreatePipelineProgram(void *ctx, void *desc, void **out) {
    (void)ctx; (void)desc;
    return fail_unimplemented((uint32_t)Y35A_GLD_SLOT_CREATE_PIPELINE_PROGRAM, out);
}
int32_t gldGetPipelineProgramInfo(void *ctx, void *prog, void *out) {
    (void)ctx; (void)prog; (void)out;
    return fail_unimplemented((uint32_t)Y35A_GLD_SLOT_GET_PIPELINE_PROGRAM_INFO, NULL);
}
int32_t gldModifyPipelineProgram(void *ctx, void *prog, void *desc) {
    (void)ctx; (void)prog; (void)desc;
    return fail_unimplemented((uint32_t)Y35A_GLD_SLOT_MODIFY_PIPELINE_PROGRAM, NULL);
}
int32_t gldUnbindPipelineProgram(void *ctx, void *prog) {
    (void)ctx; (void)prog;
    return fail_unimplemented((uint32_t)Y35A_GLD_SLOT_UNBIND_PIPELINE_PROGRAM, NULL);
}
int32_t gldDestroyPipelineProgram(void *ctx, void *prog) {
    (void)ctx; (void)prog;
    return fail_unimplemented((uint32_t)Y35A_GLD_SLOT_DESTROY_PIPELINE_PROGRAM, NULL);
}
int32_t gldCreateProgram(void *ctx, void *desc, void **out) {
    (void)ctx; (void)desc;
    return fail_unimplemented((uint32_t)Y35A_GLD_SLOT_CREATE_PROGRAM, out);
}
int32_t gldDestroyProgram(void *ctx, void *prog) {
    (void)ctx; (void)prog;
    return fail_unimplemented((uint32_t)Y35A_GLD_SLOT_DESTROY_PROGRAM, NULL);
}
int32_t gldCreateVertexArray(void *ctx, void *desc, void **out) {
    (void)ctx; (void)desc;
    return fail_unimplemented((uint32_t)Y35A_GLD_SLOT_CREATE_VERTEX_ARRAY, out);
}
int32_t gldModifyVertexArray(void *ctx, void *vao, void *desc) {
    (void)ctx; (void)vao; (void)desc;
    return fail_unimplemented((uint32_t)Y35A_GLD_SLOT_MODIFY_VERTEX_ARRAY, NULL);
}
int32_t gldFlushVertexArray(void *ctx, void *vao) {
    (void)ctx; (void)vao;
    return fail_unimplemented((uint32_t)Y35A_GLD_SLOT_FLUSH_VERTEX_ARRAY, NULL);
}
int32_t gldUnbindVertexArray(void *ctx, void *vao) {
    (void)ctx; (void)vao;
    return fail_unimplemented((uint32_t)Y35A_GLD_SLOT_UNBIND_VERTEX_ARRAY, NULL);
}
int32_t gldReclaimVertexArray(void *ctx, void *vao) {
    (void)ctx; (void)vao;
    return fail_unimplemented((uint32_t)Y35A_GLD_SLOT_RECLAIM_VERTEX_ARRAY, NULL);
}
int32_t gldDestroyVertexArray(void *ctx, void *vao) {
    (void)ctx; (void)vao;
    return fail_unimplemented((uint32_t)Y35A_GLD_SLOT_DESTROY_VERTEX_ARRAY, NULL);
}
int32_t gldCreateFence(void *ctx, void **out) {
    (void)ctx;
    return fail_unimplemented((uint32_t)Y35A_GLD_SLOT_CREATE_FENCE, out);
}
int32_t gldSetFenceOnContext(void *ctx, void *fence) {
    (void)ctx; (void)fence;
    return fail_unimplemented((uint32_t)Y35A_GLD_SLOT_SET_FENCE_ON_CONTEXT, NULL);
}
int32_t gldSetFenceOnQueue(void *queue, void *fence) {
    (void)queue; (void)fence;
    return fail_unimplemented((uint32_t)Y35A_GLD_SLOT_SET_FENCE_ON_QUEUE, NULL);
}
int32_t gldClearFence(void *fence) {
    (void)fence;
    return fail_unimplemented((uint32_t)Y35A_GLD_SLOT_CLEAR_FENCE, NULL);
}
int32_t gldFlushFenceOnQueue(void *queue, void *fence) {
    (void)queue; (void)fence;
    return fail_unimplemented((uint32_t)Y35A_GLD_SLOT_FLUSH_FENCE_ON_QUEUE, NULL);
}
int32_t gldFinishFenceOnQueue(void *queue, void *fence) {
    (void)queue; (void)fence;
    return fail_unimplemented((uint32_t)Y35A_GLD_SLOT_FINISH_FENCE_ON_QUEUE, NULL);
}
int32_t gldWaitForFenceOnContext(void *ctx, void *fence) {
    (void)ctx; (void)fence;
    return fail_unimplemented((uint32_t)Y35A_GLD_SLOT_WAIT_FOR_FENCE_ON_CONTEXT, NULL);
}
int32_t gldWaitForFenceOnQueue(void *queue, void *fence) {
    (void)queue; (void)fence;
    return fail_unimplemented((uint32_t)Y35A_GLD_SLOT_WAIT_FOR_FENCE_ON_QUEUE, NULL);
}
int32_t gldGetFenceStatus(void *fence, void *out) {
    (void)fence; (void)out;
    return fail_unimplemented((uint32_t)Y35A_GLD_SLOT_GET_FENCE_STATUS, NULL);
}
int32_t gldGetFenceProfilingInfo(void *fence, void *out) {
    (void)fence; (void)out;
    return fail_unimplemented((uint32_t)Y35A_GLD_SLOT_GET_FENCE_PROFILING_INFO, NULL);
}
int32_t gldDestroyFence(void *fence) {
    (void)fence;
    return fail_unimplemented((uint32_t)Y35A_GLD_SLOT_DESTROY_FENCE, NULL);
}
int32_t gldCreateQuery(void *ctx, void *desc, void **out) {
    (void)ctx; (void)desc;
    return fail_unimplemented((uint32_t)Y35A_GLD_SLOT_CREATE_QUERY, out);
}
int32_t gldModifyQuery(void *ctx, void *query, void *desc) {
    (void)ctx; (void)query; (void)desc;
    return fail_unimplemented((uint32_t)Y35A_GLD_SLOT_MODIFY_QUERY, NULL);
}
int32_t gldGetQueryInfo(void *ctx, void *query, void *out) {
    (void)ctx; (void)query; (void)out;
    return fail_unimplemented((uint32_t)Y35A_GLD_SLOT_GET_QUERY_INFO, NULL);
}
int32_t gldDestroyQuery(void *ctx, void *query) {
    (void)ctx; (void)query;
    return fail_unimplemented((uint32_t)Y35A_GLD_SLOT_DESTROY_QUERY, NULL);
}
int32_t gldObjectPurgeable(void *ctx, void *obj, void *out) {
    (void)ctx; (void)obj; (void)out;
    return fail_unimplemented((uint32_t)Y35A_GLD_SLOT_OBJECT_PURGEABLE, NULL);
}
int32_t gldObjectUnpurgeable(void *ctx, void *obj, void *out) {
    (void)ctx; (void)obj; (void)out;
    return fail_unimplemented((uint32_t)Y35A_GLD_SLOT_OBJECT_UNPURGEABLE, NULL);
}
int32_t gldCreateSampler(void *ctx, void *desc, void **out) {
    (void)ctx; (void)desc;
    return fail_unimplemented((uint32_t)Y35A_GLD_SLOT_CREATE_SAMPLER, out);
}
int32_t gldDestroySampler(void *ctx, void *sampler) {
    (void)ctx; (void)sampler;
    return fail_unimplemented((uint32_t)Y35A_GLD_SLOT_DESTROY_SAMPLER, NULL);
}
int32_t gldCreateComputeContext(void *dev, void **out) {
    (void)dev;
    return fail_unimplemented((uint32_t)Y35A_GLD_SLOT_CREATE_COMPUTE_CONTEXT, out);
}
int32_t gldDestroyComputeContext(void *cctx) {
    (void)cctx;
    return fail_unimplemented((uint32_t)Y35A_GLD_SLOT_DESTROY_COMPUTE_CONTEXT, NULL);
}
int32_t gldCreateQueue(void *cctx, void **out) {
    (void)cctx;
    return fail_unimplemented((uint32_t)Y35A_GLD_SLOT_CREATE_QUEUE, out);
}
int32_t gldDestroyQueue(void *queue) {
    (void)queue;
    return fail_unimplemented((uint32_t)Y35A_GLD_SLOT_DESTROY_QUEUE, NULL);
}
int32_t gldFlushQueue(void *queue) {
    (void)queue;
    return fail_unimplemented((uint32_t)Y35A_GLD_SLOT_FLUSH_QUEUE, NULL);
}
int32_t gldFinishQueue(void *queue) {
    (void)queue;
    return fail_unimplemented((uint32_t)Y35A_GLD_SLOT_FINISH_QUEUE, NULL);
}
int32_t gldCreateComputeModule(void *cctx, void *desc, void **out) {
    (void)cctx; (void)desc;
    return fail_unimplemented((uint32_t)Y35A_GLD_SLOT_CREATE_COMPUTE_MODULE, out);
}
int32_t gldDestroyComputeModule(void *mod) {
    (void)mod;
    return fail_unimplemented((uint32_t)Y35A_GLD_SLOT_DESTROY_COMPUTE_MODULE, NULL);
}
int32_t gldCompileComputeModule(void *mod, void *opts) {
    (void)mod; (void)opts;
    return fail_unimplemented((uint32_t)Y35A_GLD_SLOT_COMPILE_COMPUTE_MODULE, NULL);
}
int32_t gldLinkComputeModules(void *cctx, void *mods, void **out) {
    (void)cctx; (void)mods;
    return fail_unimplemented((uint32_t)Y35A_GLD_SLOT_LINK_COMPUTE_MODULES, out);
}
int32_t gldWriteComputeModuleBinary(void *mod, void *out) {
    (void)mod; (void)out;
    return fail_unimplemented((uint32_t)Y35A_GLD_SLOT_WRITE_COMPUTE_MODULE_BINARY, NULL);
}
int32_t gldCreateComputeProgram(void *cctx, void *desc, void **out) {
    (void)cctx; (void)desc;
    return fail_unimplemented((uint32_t)Y35A_GLD_SLOT_CREATE_COMPUTE_PROGRAM, out);
}
int32_t gldDestroyComputeProgram(void *prog) {
    (void)prog;
    return fail_unimplemented((uint32_t)Y35A_GLD_SLOT_DESTROY_COMPUTE_PROGRAM, NULL);
}
int32_t gldLinkComputeProgram(void *prog, void *opts) {
    (void)prog; (void)opts;
    return fail_unimplemented((uint32_t)Y35A_GLD_SLOT_LINK_COMPUTE_PROGRAM, NULL);
}
int32_t gldBuildComputeProgram(void *prog, void *opts) {
    (void)prog; (void)opts;
    return fail_unimplemented((uint32_t)Y35A_GLD_SLOT_BUILD_COMPUTE_PROGRAM, NULL);
}
int32_t gldWriteComputeProgramBinary(void *prog, void *out) {
    (void)prog; (void)out;
    return fail_unimplemented((uint32_t)Y35A_GLD_SLOT_WRITE_COMPUTE_PROGRAM_BINARY, NULL);
}
int32_t gldCreateKernel(void *prog, void *name, void **out) {
    (void)prog; (void)name;
    return fail_unimplemented((uint32_t)Y35A_GLD_SLOT_CREATE_KERNEL, out);
}
int32_t gldDestroyKernel(void *kernel) {
    (void)kernel;
    return fail_unimplemented((uint32_t)Y35A_GLD_SLOT_DESTROY_KERNEL, NULL);
}
int32_t gldExecuteKernel(void *queue, void *kernel, void *args) {
    (void)queue; (void)kernel; (void)args;
    return fail_unimplemented((uint32_t)Y35A_GLD_SLOT_EXECUTE_KERNEL, NULL);
}
int32_t gldExecuteNativeKernel(void *queue, void *fn, void *args) {
    (void)queue; (void)fn; (void)args;
    return fail_unimplemented((uint32_t)Y35A_GLD_SLOT_EXECUTE_NATIVE_KERNEL, NULL);
}
int32_t gldCopyBufferDataWithQueue(void *queue, void *src, void *dst) {
    (void)queue; (void)src; (void)dst;
    return fail_unimplemented((uint32_t)Y35A_GLD_SLOT_COPY_BUFFER_DATA_WITH_QUEUE, NULL);
}
int32_t gldCopyTextureDataWithQueue(void *queue, void *src, void *dst) {
    (void)queue; (void)src; (void)dst;
    return fail_unimplemented((uint32_t)Y35A_GLD_SLOT_COPY_TEXTURE_DATA_WITH_QUEUE, NULL);
}
int32_t gldCopyBufferDataToTextureWithQueue(void *queue, void *src, void *dst) {
    (void)queue; (void)src; (void)dst;
    return fail_unimplemented((uint32_t)Y35A_GLD_SLOT_COPY_BUF_TO_TEX_WITH_QUEUE, NULL);
}
int32_t gldCopyTextureDataToBufferWithQueue(void *queue, void *src, void *dst) {
    (void)queue; (void)src; (void)dst;
    return fail_unimplemented((uint32_t)Y35A_GLD_SLOT_COPY_TEX_TO_BUF_WITH_QUEUE, NULL);
}
int32_t gldReadTextureData(void *ctx, void *tex, void *out) {
    (void)ctx; (void)tex; (void)out;
    return fail_unimplemented((uint32_t)Y35A_GLD_SLOT_READ_TEXTURE_DATA, NULL);
}
int32_t gldFinishBufferCPUAccess(void *ctx, void *buf) {
    (void)ctx; (void)buf;
    return fail_unimplemented((uint32_t)Y35A_GLD_SLOT_FINISH_BUFFER_CPU_ACCESS, NULL);
}
