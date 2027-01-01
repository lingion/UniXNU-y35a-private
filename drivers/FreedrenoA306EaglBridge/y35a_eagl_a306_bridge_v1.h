/*
 * y35a_eagl_a306_bridge_v1.h
 *
 * Pure-offline bridge that links the v138 libY35aEaglGldShim lifecycle and
 * frame-submission slots to the verified Adreno 306 PM4 / ring-fence core
 * (y35a_a306_ring_fence_core_v1.h).
 *
 * Truthfulness guarantees:
 *   - Zero MMIO writes, zero IORegistry / IOKit / syscall calls. The ring
 *     words, fence word and IB words live in static memory inside the bridge
 *     and are only ever encoded (dry-run), never submitted to hardware.
 *   - Without a connected kernel GPU channel every hardware-dependent slot
 *     returns Y35A_SHIM_ERR_DEVICE_UNBOUND (-13) and clears its output
 *     pointers. Real render completion is never fabricated: the fence word
 *     only changes through the core's CP_MEM_WRITE encoding and is only
 *     "observed" by an explicit dry-run replay that the caller asks for.
 *   - All other GLD slots still resolve to the v138 shim functions and keep
 *     returning Y35A_SHIM_ERR_BACKEND_UNIMPLEMENTED (-6) with NULL outputs.
 *   - The 129-entry table keeps the exact 16G102 slot order, plugin offsets
 *     and names; together with gldInitializeLibrary and gldTerminateLibrary
 *     the exported _gld* symbol set stays at 131 entries.
 *   - All object handles are slot indices packed with a generation counter
 *     inside the object table, so a stale, foreign or out-of-range handle is
 *     rejected instead of dereferenced.
 */

#ifndef Y35A_EAGL_A306_BRIDGE_V1_H
#define Y35A_EAGL_A306_BRIDGE_V1_H

#include <stddef.h>
#include <stdint.h>

#include "y35a_a306_ring_fence_core_v1.h"
#include "y35a_eagl_gld_shim_v1.h"

#ifdef __cplusplus
extern "C" {
#endif

/* Bridge status: the v138 shim status codes plus the device-unbound error.
 * The shim header is kept byte-identical to the v138 copy, so the new code
 * is defined here instead of being appended to y35a_shim_status_t. */
#define Y35A_SHIM_ERR_DEVICE_UNBOUND ((y35a_shim_status_t)(-13))

/* --------------------------------------------------------------------------
 * Bridge geometry and table sizes (all fixed, static storage).
 * -------------------------------------------------------------------------- */
#define Y35A_A306_BRIDGE_RING_WORDS         ((size_t)Y35A_A306_PM4_RING_WORDS)
#define Y35A_A306_BRIDGE_IB_WORDS           ((size_t)64u)
#define Y35A_A306_BRIDGE_IB_WORD_PA         UINT32_C(0x901f0000)
#define Y35A_A306_BRIDGE_FENCE_WORD_PA      UINT32_C(0x90300000)
#define Y35A_A306_BRIDGE_HANG_LIMIT         3u
#define Y35A_A306_BRIDGE_MAX_CONTEXTS       4u
#define Y35A_A306_BRIDGE_MAX_OBJECTS        16u
#define Y35A_A306_BRIDGE_MAX_FENCES         8u
#define Y35A_A306_BRIDGE_MAX_SUBMISSIONS    64u
#define Y35A_A306_BRIDGE_RING_WRAP_STRIDE   (Y35A_A306_PM4_RING_WORDS - 2u)

/* Builds on the kernel shadow constants from QcomGpuA306Driver.h
 * (kShadowRingBasePa / kShadowIovaBase / kShadowIovaSize). */
#define Y35A_A306_BRIDGE_RING_BASE_PA       UINT32_C(0x90000000)
#define Y35A_A306_BRIDGE_IOVA_BASE          UINT64_C(0x90100000)
#define Y35A_A306_BRIDGE_IOVA_SIZE          UINT64_C(0x00100000)

/* Backend opset version; bump when a field is appended. */
#define Y35A_A306_BRIDGE_BACKEND_OPS_VERSION 2u

/* Bridge status. Values below -13 are bridge-internal failure codes so they
 * never alias a v138 status; they reach GLD callers through gldGetError().
 * DEVICE_UNBOUND shares the v138 shim code (-13). */
typedef enum y35a_a306_bridge_result_e {
    Y35A_A306_BRIDGE_OK = 0,
    Y35A_A306_BRIDGE_ERR_DEVICE_UNBOUND = -13,
    Y35A_A306_BRIDGE_ERR_INVALID_ARG = -14,
    Y35A_A306_BRIDGE_ERR_STALE_HANDLE = -15,
    Y35A_A306_BRIDGE_ERR_OUT_OF_RANGE = -16,
    Y35A_A306_BRIDGE_ERR_TABLE_FULL = -17,
    Y35A_A306_BRIDGE_ERR_RING = -18,
    Y35A_A306_BRIDGE_ERR_FENCE = -19,
    Y35A_A306_BRIDGE_ERR_NOT_INITIALIZED = -20,
    Y35A_A306_BRIDGE_ERR_UNSUPPORTED = -21,
    Y35A_A306_BRIDGE_ERR_NOT_AUTHORIZED = -22
} y35a_a306_bridge_result_t;

/* Convenience macros mirroring the enum for code that wants the plain code. */
#define Y35A_A306_BRIDGE_ERR_INVALID_ARG_CODE      Y35A_A306_BRIDGE_ERR_INVALID_ARG

typedef enum y35a_a306_bridge_obj_kind_e {
    Y35A_A306_BRIDGE_OBJ_NONE = 0,
    Y35A_A306_BRIDGE_OBJ_BUFFER,
    Y35A_A306_BRIDGE_OBJ_TEXTURE,
    Y35A_A306_BRIDGE_OBJ_FRAMEBUFFER
} y35a_a306_bridge_obj_kind_t;

/* Descriptors. Unverified layouts: only the fields listed here are read. */
typedef struct y35a_a306_bridge_buffer_desc_s {
    uint32_t size_bytes;
    uint32_t flags;          /* reserved, must be 0 */
} y35a_a306_bridge_buffer_desc_t;

typedef struct y35a_a306_bridge_texture_desc_s {
    uint32_t fourcc;         /* IOSurface FourCC; validated via the shim mapper */
    uint32_t target;         /* GL_TEXTURE_2D or GL_RENDERBUFFER */
    uint32_t width;
    uint32_t height;
    uint32_t internal_format;/* 0 selects the canonical format */
    uint32_t format;         /* 0 selects the canonical format */
    uint32_t type;           /* 0 selects the canonical format; BGRA takes 0x1401 and 0x8367 */
} y35a_a306_bridge_texture_desc_t;

typedef struct y35a_a306_bridge_framebuffer_desc_s {
    uint32_t color_tex;      /* texture slot index, or 0xffffffff for none */
    uint32_t depth_tex;      /* texture slot index, or 0xffffffff for none */
} y35a_a306_bridge_framebuffer_desc_t;

#define Y35A_A306_BRIDGE_TEX_NONE UINT32_C(0xffffffff)

/* Kernel GPU channel opset. A real binding is supplied by the kernel driver
 * once an IOAcceleratorES channel exists; the bridge itself never fills it.
 * submit is documented to be called only for fully encoded submissions.
 * submit_authorized is the channel's own declaration that it may receive a
 * real submission; the bridge never grants it and never calls submit for a
 * channel bound without it (the refusal is counted in stats.submit_refused
 * and recorded in stats.last_backend_result). */
typedef struct y35a_a306_bridge_backend_ops_s {
    uint32_t version;        /* Y35A_A306_BRIDGE_BACKEND_OPS_VERSION */
    void    *ctx;
    int32_t (*submit)(void *ctx, uint32_t token, uint64_t ring_base_pa,
                      uint32_t ring_start_dword, uint32_t ring_words);
    int32_t (*wait)(void *ctx, uint32_t token);
    uint32_t submit_authorized; /* 1 = real submissions may be handed to submit */
} y35a_a306_bridge_backend_ops_t;

/* A handle is { slot, generation }. 0 is never valid. */
typedef struct y35a_a306_bridge_handle_s {
    uint32_t slot;
    uint32_t generation;
} y35a_a306_bridge_handle_t;

/* Dry-run frame submission. The ring interval [start, start+words) is the
 * complete packet stream the core encoded for this submission, including the
 * trailing fence sequence. */
typedef struct y35a_a306_bridge_submission_s {
    uint32_t context_slot;
    uint32_t context_generation;
    uint32_t fence_token;    /* 0 when the context had no fence object */
    uint32_t ring_start;
    uint32_t ring_words;
    uint32_t packet_words;   /* words before the fence sequence */
} y35a_a306_bridge_submission_t;

typedef struct y35a_a306_bridge_stats_s {
    uint32_t calls_total;
    uint32_t device_unbound_calls;
    uint32_t unbound_slots_attempted;
    uint32_t out_of_range_rejects;
    uint32_t stale_handle_rejects;
    uint32_t devices_created;
    uint32_t contexts_created;
    uint32_t buffers_created;
    uint32_t textures_created;
    uint32_t framebuffers_created;
    uint32_t fences_created;
    uint32_t flush_calls;
    uint32_t finish_calls;
    uint32_t submissions_encoded;
    uint32_t fence_reclaims;
    uint32_t wrap_reclaims;
    uint32_t last_error;
    uint32_t last_error_slot;
    uint32_t last_backend_result;
    uint32_t submit_calls;    /* authorized submit hook invocations */
    uint32_t submit_refused;  /* unauthorized real submissions refused */
} y35a_a306_bridge_stats_t;

/* --------------------------------------------------------------------------
 * Bridge lifecycle (not part of the 131 GLD exports).
 * -------------------------------------------------------------------------- */
Y35A_SHIM_EXPORT void y35a_bridge_reset_for_test(void);

/* Initialises the library state and the Adreno 306 ring-fence core. No
 * kernel channel exists yet, so gldCreateDevice keeps returning
 * Y35A_SHIM_ERR_DEVICE_UNBOUND until y35a_bridge_bind_backend succeeds. */
Y35A_SHIM_EXPORT y35a_a306_bridge_result_t y35a_bridge_init(
    uint32_t renderer_mask, uint32_t flags);

/* Tears down the bridge, drops any bound backend and re-initialises the
 * v138 shim state. */
Y35A_SHIM_EXPORT void y35a_bridge_shutdown(void);

Y35A_SHIM_EXPORT y35a_a306_bridge_result_t y35a_bridge_bind_backend(
    const y35a_a306_bridge_backend_ops_t *ops);

Y35A_SHIM_EXPORT y35a_a306_bridge_result_t y35a_bridge_unbind_backend(void);

/* 1 when a kernel channel is bound, 0 otherwise. */
Y35A_SHIM_EXPORT int y35a_bridge_device_bound(void);

/* --------------------------------------------------------------------------
 * Bridge exports: the 129-slot table plus the two library lifecycle symbols.
 * -------------------------------------------------------------------------- */
Y35A_SHIM_EXPORT const y35a_gld_export_entry_t *y35a_bridge_get_export_table(
    size_t *out_count);

/* Same checks as y35a_shim_validate_export_table, applied to the bridge
 * table; names and plugin offsets must match the v138 shim table verbatim. */
Y35A_SHIM_EXPORT y35a_shim_status_t y35a_bridge_validate_export_table(
    const y35a_gld_export_entry_t *table,
    size_t                         count,
    y35a_shim_sym_resolver_fn_t    resolver,
    void                          *resolver_ctx,
    size_t                        *out_failed_slot);

Y35A_SHIM_EXPORT void gldInitializeLibrary(
    const uint32_t                 *io_services,
    const uint32_t                 *display_masks,
    uint32_t                        renderer_mask,
    y35a_gld_get_surface_props_fn_t get_surface_props,
    y35a_gld_get_new_surface_fn_t   get_new_surface,
    uint32_t                        flags);

Y35A_SHIM_EXPORT void gldTerminateLibrary(void);

/* --------------------------------------------------------------------------
 * Pure-offline inspection helpers.
 * -------------------------------------------------------------------------- */
Y35A_SHIM_EXPORT y35a_a306_bridge_result_t y35a_bridge_get_stats(
    y35a_a306_bridge_stats_t *out_stats);

Y35A_SHIM_EXPORT y35a_a306_bridge_result_t y35a_bridge_ring_snapshot(
    y35a_a306_rf_snapshot *out_snapshot);

/* Copies the live ring interval [rptr, wptr) into out_words. */
Y35A_SHIM_EXPORT y35a_a306_bridge_result_t y35a_bridge_ring_read(
    uint32_t *out_words, size_t out_words_count, size_t *out_written);

Y35A_SHIM_EXPORT y35a_a306_bridge_result_t y35a_bridge_get_submission(
    uint32_t index, y35a_a306_bridge_submission_t *out);

/* Host copy of the 32-bit fence word (never touches hardware memory). */
Y35A_SHIM_EXPORT y35a_a306_bridge_result_t y35a_bridge_fence_word_get(
    uint32_t *out_word);

Y35A_SHIM_EXPORT y35a_a306_bridge_result_t y35a_bridge_ib_words_set(
    const uint32_t *words, size_t count);

/* Emits CP_INDIRECT_BUFFER_PFD over the host IB words at the reserved IOVA
 * address. The bridge re-implements the core's IB1 bounds check because
 * y35a_a306_rf_ib1_check (ring_fence_core_v1.h:412) underflows its 64-bit
 * subtraction when pa >= iova_base + iova_size; the core is called only
 * after the bridge check has passed. */
Y35A_SHIM_EXPORT y35a_a306_bridge_result_t y35a_bridge_ib_emit(uint32_t *out_token);

/* Encodes CP_NOP and the context state packets (WAIT_FOR_IDLE,
 * EVENT_WRITE(HLSQ_FLUSH), MEM_WRITE to the reserved IB word address) into
 * the ring without submitting anything. */
Y35A_SHIM_EXPORT y35a_a306_bridge_result_t y35a_bridge_dryrun_state_packets(
    void *ctx, uint32_t nop_marker, uint32_t *out_words);

/* Dry-run replay of everything the bridge encoded: walks the live ring,
 * validates every packet with the PM4 validator, performs the encoded
 * CP_MEM_WRITE to the host fence word, then observes the fence. No hardware
 * is involved; a success here proves the encoding, not a render. */
Y35A_SHIM_EXPORT y35a_a306_bridge_result_t y35a_bridge_dryrun_replay(
    uint32_t *out_packets, uint32_t *out_fence_token, uint32_t *out_fence_word);

/* --------------------------------------------------------------------------
 * Offline UserClient contract path (selectors 100..104).
 *
 * The bridge owns a private copy of the v140 QcomGpuA306 UserClient contract
 * core and answers the contract selectors offline: zero IOKit, zero MMIO
 * reads or writes, zero allocation. The dry-run gate is CLOSED by default,
 * exactly like the kernel adapter's y35a_gpu_a306_uc_dryrun boot arg: while
 * closed every contract selector is refused with DRYRUN_DISABLED (packed
 * contract word in out[0] when the caller supplied one) and every other
 * selector with NOT_PERMITTED. The bridge never exposes an accelerator
 * match or a GLES bundle name.
 * -------------------------------------------------------------------------- */

/* Opens or closes the bridge's dry-run gate. Default closed after
 * y35a_bridge_init and y35a_bridge_reset_for_test. */
Y35A_SHIM_EXPORT y35a_a306_bridge_result_t y35a_bridge_uc_dryrun_set(int open);
Y35A_SHIM_EXPORT int y35a_bridge_uc_dryrun_open(void);

/* Reports the chip reading observed by the kernel RO probe (source is the
 * Y35A_A306_UC_CHIP_SOURCE_* tri-state). ro_pass 0 clears the RO_PASS gate,
 * the source gates and the reading; ro_pass 1 opens RO_PASS and syncs the
 * reading. With source NONE QUERY_CHIP answers UNVERIFIED and chip id 0:
 * the bridge itself never reads a register, so it never invents a reading. */
Y35A_SHIM_EXPORT y35a_a306_bridge_result_t y35a_bridge_uc_ro_report(
    int ro_pass, uint32_t chip_id, uint32_t source);

typedef struct y35a_a306_bridge_uc_answer_s {
    uint32_t result;           /* Y35A_A306_UC_* result code */
    uint32_t io;               /* IOKit-shaped return value for result */
    uint32_t scalars_written;  /* scalar output words written; 0 on refusal */
    uint32_t structure_bytes;  /* structure bytes written; 0 when none */
} y35a_a306_bridge_uc_answer_t;

/* Answers one UserClient contract selector through the offline core. Returns
 * OK when the call was answered (the contract result is in out_answer) and
 * NOT_INITIALIZED / INVALID_ARG otherwise. */
Y35A_SHIM_EXPORT y35a_a306_bridge_result_t y35a_bridge_uc_call(
    uint32_t selector, const uint64_t *scalar_in, uint32_t scalar_in_count,
    uint64_t *scalar_out, uint32_t scalar_out_count, void *structure_out,
    uint32_t structure_out_size, y35a_a306_bridge_uc_answer_t *out_answer);

/* --------------------------------------------------------------------------
 * Object tables (out-of-range / stale handle protection).
 * -------------------------------------------------------------------------- */
Y35A_SHIM_EXPORT size_t y35a_bridge_live_object_count(y35a_a306_bridge_obj_kind_t kind);

Y35A_SHIM_EXPORT y35a_a306_bridge_result_t y35a_bridge_object_lookup(
    y35a_a306_bridge_obj_kind_t kind, y35a_a306_bridge_handle_t handle,
    uint32_t *out_slot);

Y35A_SHIM_EXPORT y35a_a306_bridge_result_t y35a_bridge_context_lookup(
    y35a_a306_bridge_handle_t handle, uint32_t *out_slot);

Y35A_SHIM_EXPORT y35a_a306_bridge_result_t y35a_bridge_fence_lookup(
    y35a_a306_bridge_handle_t handle, uint32_t *out_slot);

/* --------------------------------------------------------------------------
 * Bridged GLD slots (implemented in y35a_eagl_a306_bridge_v1.c).
 * Every other slot name is resolved to the v138 shim implementation.
 * -------------------------------------------------------------------------- */
Y35A_SHIM_EXPORT uint32_t gldGetVersion(
    uint32_t *out_major, uint32_t *out_minor, uint32_t *out_flags, uint32_t *out_renderer_id);
Y35A_SHIM_EXPORT int32_t gldCreateDevice(
    void **out_device_priv, uint32_t display_mask, void *io_data_out);
Y35A_SHIM_EXPORT int32_t gldDestroyDevice(void *device_priv);
Y35A_SHIM_EXPORT const char *gldGetDeviceString(void *device_priv, uint32_t pname);
Y35A_SHIM_EXPORT int32_t gldGetError(void *ctx);
Y35A_SHIM_EXPORT int32_t gldCreateContext(
    void *device_priv, void *gli_ctx_sub, void *sharegroup_or_pf,
    void *limits_out, void *gli_err_ptr, void *ctx_out);
Y35A_SHIM_EXPORT int32_t gldDestroyContext(void *ctx);
Y35A_SHIM_EXPORT int32_t gldCreateBuffer(void *ctx, void *desc, void **out);
Y35A_SHIM_EXPORT int32_t gldDestroyBuffer(void *ctx, void *buf);
Y35A_SHIM_EXPORT int32_t gldCreateTexture(void *ctx, void *desc, void **out);
Y35A_SHIM_EXPORT int32_t gldDestroyTexture(void *ctx, void *tex);
Y35A_SHIM_EXPORT int32_t gldCreateFramebuffer(void *ctx, void *desc, void **out);
Y35A_SHIM_EXPORT int32_t gldDestroyFramebuffer(void *ctx, void *fb);
Y35A_SHIM_EXPORT int32_t gldCreateFence(void *ctx, void **out);
Y35A_SHIM_EXPORT int32_t gldSetFenceOnContext(void *ctx, void *fence);
Y35A_SHIM_EXPORT int32_t gldWaitForFenceOnContext(void *ctx, void *fence);
Y35A_SHIM_EXPORT int32_t gldGetFenceStatus(void *fence, void *out);
Y35A_SHIM_EXPORT int32_t gldDestroyFence(void *fence);
Y35A_SHIM_EXPORT int32_t gldFlushContext(void *ctx);
Y35A_SHIM_EXPORT int32_t gldFinishContext(void *ctx);
Y35A_SHIM_EXPORT int32_t gldWaitForContext(void *ctx);
Y35A_SHIM_EXPORT int32_t gldPresentFramebufferData(void *ctx, void *drawable);
Y35A_SHIM_EXPORT int32_t gldClearFramebufferData(void *ctx, uint32_t mask);

#ifdef __cplusplus
}
#endif

#endif /* Y35A_EAGL_A306_BRIDGE_V1_H */
