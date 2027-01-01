/*
 * y35a_eagl_gld_contract_v1.h
 *
 * Binary contract observed on iOS 12.4.1 (16G102, iPhone7,2 / N61AP)
 * plaintext dyld_shared_cache_arm64 (magic: "dyld_v1   arm64").
 *
 * Purpose:
 *   Single source of truth for the OpenGLES / EAGL / libGFXShared / GLEngine /
 *   QuartzCore GPU driver plugin interface required to bring up a Mesa
 *   Freedreno a306 (chip_id 0x03000600, revn 307, GLES 3.0) EAGL/GLD shim.
 *
 * Rules:
 *   - Every address and constant cites the exact unslid 16G102 DSC address.
 *   - Any layout, offset, or signature not fully decoded from 16G102 binary
 *     evidence is explicitly tagged with UNVERIFIED_ON_16G102.
 *   - Pure header: compiles cleanly under C11 and C++17 with -fsyntax-only
 *     and no platform-only SDK headers required.
 */

#ifndef Y35A_EAGL_GLD_CONTRACT_V1_H
#define Y35A_EAGL_GLD_CONTRACT_V1_H

#include <stddef.h>
#include <stdint.h>

#ifdef __cplusplus
extern "C" {
#endif

/* Marker for fields/layouts/signatures not completely verified on 16G102. */
#ifndef Y35A_UNVERIFIED_ON_16G102
#define Y35A_UNVERIFIED_ON_16G102(reason) /* UNVERIFIED_ON_16G102: reason */
#endif

#if defined(__cplusplus)
#define Y35A_STATIC_ASSERT(cond, msg) static_assert((cond), msg)
#else
#define Y35A_STATIC_ASSERT(cond, msg) _Static_assert((cond), msg)
#endif

/* --------------------------------------------------------------------------
 * 1. 16G102 dyld_shared_cache_arm64 Image Bases (unslid)
 * -------------------------------------------------------------------------- */
#define Y35A_16G102_DSC_BASE_IOSURFACE            UINT64_C(0x1821d7000)
#define Y35A_16G102_DSC_BASE_IOACCELERATOR        UINT64_C(0x182f98000)
#define Y35A_16G102_DSC_BASE_LIBGFXSHARED         UINT64_C(0x184069000)
#define Y35A_16G102_DSC_BASE_OPENGLES             UINT64_C(0x1840ca000)
#define Y35A_16G102_DSC_BASE_QUARTZCORE           UINT64_C(0x1852c5000)
#define Y35A_16G102_DSC_BASE_LIBGPUSUPPORT_MERC   UINT64_C(0x19ced5000)
#define Y35A_16G102_DSC_BASE_AGXGLDRIVER          UINT64_C(0x1a155f000)
#define Y35A_16G102_DSC_BASE_AGXGLTELEMETRY       UINT64_C(0x1a15e5000)
#define Y35A_16G102_DSC_BASE_AGXMETALA8           UINT64_C(0x1a1673000)
#define Y35A_16G102_DSC_BASE_AGXMETALA9           UINT64_C(0x1a1725000)
#define Y35A_16G102_DSC_BASE_APPLEMETALGLRENDERER UINT64_C(0x1a17fb000)
#define Y35A_16G102_DSC_BASE_GLENGINE             UINT64_C(0x1a263f000)
#define Y35A_16G102_DSC_BASE_LIBGPUSUPPORT        UINT64_C(0x1a4fb0000)

/* --------------------------------------------------------------------------
 * 2. IORegistry Discovery & Bundle Selection Contract
 *    Verified in OpenGLES:_eagl_init (0x1840d25d8) and
 *    libGFXShared:_gfxInitializeLibrary (0x18406a9cc).
 * -------------------------------------------------------------------------- */
#define Y35A_IOKIT_CLASS_ACCEL_ES          "IOAcceleratorES"        /* 0x1840d34b8 */
#define Y35A_IOKIT_CLASS_ACCEL_ES_LEGACY   "IOAcceleratorESLegacy"  /* 0x1840d34c8 */

#define Y35A_IOREG_PROP_GL_BUNDLE_NAME     "IOGLESBundleName"       /* CFString @0x1b14eb538 */
#define Y35A_IOREG_PROP_METAL_BUNDLE_NAME  "IOGLESMetalBundleName"  /* CFString @0x1b14eb558 */
#define Y35A_IOREG_PROP_DEFAULT_USE_METAL  "IOGLESDefaultUseMetal"  /* CFString @0x1b14eb5b8 */

#define Y35A_PREFS_DOMAIN_OPENGL           "com.apple.opengl"       /* CFString @0x1b14eb598 */
#define Y35A_PREFS_KEY_USE_METAL           "UseMetal"               /* CFString @0x1b14eb578 */
#define Y35A_PREFS_KEY_USE_TELEMETRY       "UseTelemetry"           /* CFString @0x1b14eb5f8 */
#define Y35A_MG_KEY_INTERNAL_BUILD         "InternalBuild"          /* CFString @0x1b14eb5d8 */

#define Y35A_BUNDLE_ID_OPENGLES            "com.apple.opengles"     /* CFString @0x1b14f52e0 */
#define Y35A_GLENGINE_REL_PATH             "/GLEngine.bundle/GLEngine" /* 0x1840d3509 */
#define Y35A_GLD_BUNDLE_DIR_FMT            "/System/Library/Extensions/%s.bundle" /* 0x184071378 */
#define Y35A_GLD_BUNDLE_BIN_FMT            "%s/%s"                  /* 0x18407139d */
#define Y35A_GLD_BUNDLE_NAME_METAL         "AppleMetalGLRenderer"   /* 0x184071339 */
#define Y35A_GLD_BUNDLE_NAME_TELEMETRY     "AGXGLTelemetry"         /* CFString @0x1b14eb618 */
#define Y35A_GLD_BUNDLE_NAME_SW_FLOAT      "GLRendererFloat"        /* 0x1840713c3 */
#define Y35A_ENV_GL_RESOURCES              "GL_RESOURCES"           /* 0x1840713a3 */
#define Y35A_ENV_GL_BORON                  "GL_BORON"               /* 0x1840d3538 */
#define Y35A_ENV_EAGL_MTENGINE             "EAGL_MTENGINE_FLAG"     /* 0x1840d3328 */
#define Y35A_ENV_ATF_GL_MTENGINE           "ATF_GL_MTENGINE"        /* 0x1840d333b */
#define Y35A_ENV_CA_ENABLE_OGL             "CA_ENABLE_OGL"          /* 0x1854e0bd4 */
#define Y35A_PLIST_CA_CAN_ACCESS_GPU       "CAProcessCanAccessGPU"  /* CFString @0x1b170fb18 */

/* dlopen(path, 5) == RTLD_LAZY (0x1) | RTLD_LOCAL (0x4) on Darwin. */
#define Y35A_GL_DLOPEN_FLAGS               5

/* IOAccelerator user-client contract from _IOAccelDeviceCreateWithAPIProperty (0x182f991ac). */
#define Y35A_IOACCEL_DEVICE_OPEN_TYPE      1u                       /* 0x182f991e4 */
#define Y35A_IOACCEL_SEL_SET_API_PROP      7u                       /* 0x182f9920c, in=16B */
#define Y35A_IOACCEL_SEL_GET_CONFIG        2u                       /* 0x182f99270, out=0x258B */
#define Y35A_IOACCEL_API_PROP_SIZE         16u
#define Y35A_IOACCEL_CONFIG_OUT_SIZE       0x258u

/* --------------------------------------------------------------------------
 * 3. EAGL -> GLEngine Contract (OpenGLES:_eagl_init @ 0x1840d25d8)
 * -------------------------------------------------------------------------- */
#define Y35A_EAGL_GLI_SYMBOL_COUNT         18u                      /* cmp x21, #0x11; b.ls */
#define Y35A_EAGL_GLI_NAME_STRIDE          32u                      /* _eagl_gli_names @0x1840d4ca4 */

/* Flags passed to gliInitializeLibrary (0x1840d2728..0x1840d2754). */
#define Y35A_GLI_INIT_FLAG_NO_COMPUTE      UINT32_C(0x40000000)
#define Y35A_GLI_INIT_FLAG_WITH_COMPUTE    UINT32_C(0x80000000)
#define Y35A_GLI_INIT_FLAG_GL_BORON        UINT32_C(0x20000000)

/* API tables in OpenGLES (__TEXT.__const @0x1840d4c64, @0x1840d4c70, @0x1840d4c7c). */
enum y35a_eagl_api_t {
    Y35A_EAGL_API_GLES1 = 1,
    Y35A_EAGL_API_GLES2 = 2,
    Y35A_EAGL_API_GLES3 = 3
};

#define Y35A_EAGL_API_FLAG_GLES1           16u
#define Y35A_EAGL_API_FLAG_GLES2           32u
#define Y35A_EAGL_API_FLAG_GLES3           64u

/* Bit tested against gli_pixelformat->renderer_caps (+0x0c) in EAGLSharegroup:
 *   tbz w8, #8 (must have 0x100 set); API 3 also requires 0x20000. */
#define Y35A_GLI_PF_FLAG_ES_BASE_BIT       UINT32_C(0x00000100)     /* 0x1840d23b4 */
#define Y35A_GLI_PF_FLAG_GLES3_BIT         UINT32_C(0x00020000)     /* 0x1840d4c70[2] */

/* Default pixel format attrib list passed to gliChoosePixelFormat (0x1840d4c7c). */
#define Y35A_EAGL_DEFAULT_PF_ATTRIB_COUNT  10u
#define Y35A_EAGL_DEFAULT_PF_ATTRIBS_INIT  \
    { 0x4u, 0x8u, 0x20u, 0xcu, 0x18u, 0xdu, 0x8u, 0x7u, 0x0u, 0x0u }

/* Complete ordered list of 18 symbols resolved from GLEngine into _gli_plugin+0x08..+0x90. */
enum y35a_gli_slot_t {
    Y35A_GLI_SLOT_CHOOSE_PIXEL_FORMAT       = 0,  /* +0x08 */
    Y35A_GLI_SLOT_DESTROY_PIXEL_FORMAT      = 1,  /* +0x10 */
    Y35A_GLI_SLOT_QUERY_RENDERER_INFO       = 2,  /* +0x18 */
    Y35A_GLI_SLOT_DESTROY_RENDERER_INFO     = 3,  /* +0x20 */
    Y35A_GLI_SLOT_CREATE_CONTEXT            = 4,  /* +0x28 */
    Y35A_GLI_SLOT_CREATE_CONTEXT_WITH_SHARED = 5, /* +0x30 */
    Y35A_GLI_SLOT_DESTROY_CONTEXT           = 6,  /* +0x38 */
    Y35A_GLI_SLOT_ATTACH_DRAWABLE           = 7,  /* +0x40 */
    Y35A_GLI_SLOT_ATTACH_DRAWABLE_OPTIONS   = 8,  /* +0x48 */
    Y35A_GLI_SLOT_SET_INTEGER               = 9,  /* +0x50 */
    Y35A_GLI_SLOT_GET_INTEGER               = 10, /* +0x58 */
    Y35A_GLI_SLOT_GET_ATTRIBUTE             = 11, /* +0x60 */
    Y35A_GLI_SLOT_SET_ATTRIBUTE             = 12, /* +0x68 */
    Y35A_GLI_SLOT_COPY_ATTRIBUTES           = 13, /* +0x70 */
    Y35A_GLI_SLOT_GET_MEM_ANNOTATION_LIST   = 14, /* +0x78 */
    Y35A_GLI_SLOT_GET_VERSION               = 15, /* +0x80 */
    Y35A_GLI_SLOT_BIND_VIEW_ES              = 16, /* +0x88 */
    Y35A_GLI_SLOT_PRESENT_VIEW_ES           = 17, /* +0x90 */
    Y35A_GLI_SLOT_COUNT                     = 18
};

Y35A_STATIC_ASSERT(Y35A_GLI_SLOT_COUNT == Y35A_EAGL_GLI_SYMBOL_COUNT,
                   "GLI slot enum must match 16G102 _eagl_gli_names count (18)");

/* Observed gliSetInteger selectors from OpenGLES / GLEngine disassembly. */
#define Y35A_GLI_PARAM_MTENGINE            0x139u  /* 0x1840d1424 */
#define Y35A_GLI_PARAM_LINKED_OS_VERSION   0x2bdu  /* 0x1840d1448 */
#define Y35A_GLI_PARAM_CLIENT_LABEL_INT    0x2bfu  /* 0x1840d1514 */
#define Y35A_GLI_PARAM_PRESENT_CHECK       0x2c3u  /* 0x1a27201f8 */
#define Y35A_GLI_PARAM_SET_IOSURFACE_TEX   0x38eu  /* 0x1840d1ebc, 0x1a271ff50 */
#define Y35A_GLI_PARAM_SET_IOSURFACE_INV   0x399u  /* 0x1840d1ef8, 0x1a271ff70 */
#define Y35A_GLI_PARAM_API_GLES3_FLAG      0x39fu  /* 0x1840d14d8 */
#define Y35A_GLI_PARAM_OS_VER_LE3_A        0x3a0u  /* 0x1840d14b8 */
#define Y35A_GLI_PARAM_OS_VER_LE3_B        0x3a1u  /* 0x1840d149c */
#define Y35A_GLI_PARAM_OS_VER_LE2          0x3e3u  /* 0x1840d1470 */
#define Y35A_GLI_PARAM_CTX_USER_DATA       0x7aau  /* 0x1a264b510 */

/* Payload passed to gliSetInteger(ctx, 0x38e, &desc) in OpenGLES (0x1840d1e8c..0x1840d1ec0). */
typedef struct y35a_gli_iosurface_tex_desc_s {
    uint32_t iosurface_id;
    uint32_t target;
    uint32_t internal_format;
    uint32_t width;
    uint32_t height;
    uint32_t format;
    uint32_t type;
    uint32_t plane;
    uint32_t reserved_zero; /* 0x1840d1e9c: str wzr, [sp, #0x24] */
} y35a_gli_iosurface_tex_desc_t;

Y35A_STATIC_ASSERT(sizeof(y35a_gli_iosurface_tex_desc_t) == 36u,
                   "gliSetInteger(0x38e) payload size observed as 9 uint32s");

/* Payload passed to gliSetInteger(ctx, 0x399, &inv) in OpenGLES (0x1840d1ee8..0x1840d1f00). */
typedef struct y35a_gli_iosurface_invert_s {
    uint32_t target;
    uint32_t invert;
} y35a_gli_iosurface_invert_t;

/* Partial _EAGLNativeWindowObject observed in QuartzCore obj-c encoding @0x1854e3e5a:
 * "^{_EAGLNativeWindowObject=iI^?^?^?^?^?^?^?}" and calls in _gliBindViewES (0x1a271fec4)
 * and _gliPresentViewES (0x1a272023c). */
typedef struct y35a_eagl_native_window_s {
    int32_t  version;   /* +0x00; >=2 has callback at +0x30; >=5 passes (self,mode,double time) */
    uint32_t flags;     /* +0x04 */
    int32_t (*acquire)(void *win, void *out_desc); /* +0x08 (0x1a271fec4) */
    void    (*release)(void *win);                 /* +0x10 (0x1a271fdf8, 0x1a271ff84) */
    void   *(*get_iosurface)(void *win);           /* +0x18 (0x1a271fefc) */
    int32_t (*present)(void *win, uint32_t mode /*, double time if version >= 5*/); /* +0x20 */
    void   *cb_28 Y35A_UNVERIFIED_ON_16G102("not directly called in sampled funcs");
    uint32_t (*get_flags)(void *win);              /* +0x30 (0x1a271fee4, version >= 2) */
    void   *cb_38 Y35A_UNVERIFIED_ON_16G102("not directly called in sampled funcs");
} y35a_eagl_native_window_t;

/* Magic value verified on GLIContext+0x7060 (0x1a2640a58, 0x1a264f390, 0x1a264b4ec). */
#define Y35A_GLICONTEXT_MAGIC              UINT32_C(0x3463a223)

/* Observed GLIMacroContext / GLIContext dispatch offsets used by QuartzCore (0x18532ccdc..0x18532ecd0). */
#define Y35A_GLIMACRO_OFF_CTX_ARG          0x000u
#define Y35A_GLIMACRO_OFF_GEN_TEXTURES     0x318u
#define Y35A_GLIMACRO_OFF_GET_INTEGERV     0x348u
#define Y35A_GLIMACRO_OFF_GET_STRING       0x3b0u
#define Y35A_GLIMACRO_OFF_TEX_PARAM_I      0x988u

/* --------------------------------------------------------------------------
 * 4. libGFXShared -> GLD Driver Plugin Contract
 *    Verified in libGFXShared:_gfxInitializeLibrary (0x18406a9cc)
 *    and _gfx_gld_names table (0x1b14eb090).
 * -------------------------------------------------------------------------- */
#define Y35A_GLD_SYMBOL_COUNT              129u                     /* 0x81 (cmp x25, #0x81) */
#define Y35A_GLD_PLUGIN_TABLE_OFFSET       0x420u                   /* str x0, [x8, #0x420] */
#define Y35A_GLD_PLUGIN_TABLE_END_OFFSET   0x828u                   /* 0x420 + 129*8 */

/* Required return values from gldGetVersion(major, minor, caps, renderer_id).
 * Verified at 0x18406b084..0x18406b150. */
#define Y35A_GLD_REQ_MAJOR                 4u
#define Y35A_GLD_REQ_MINOR                 1u
#define Y35A_GLD_REQ_FLAGS                 0x10u
#define Y35A_GLD_RENDERER_ID_ALLOWED_MASK  UINT32_C(0x0000ff00)     /* tst w8, #0xffff00ff == 0 */
#define Y35A_GLD_RENDERER_ID_OR_FLAG       UINT32_C(0x00020000)     /* orr w9, w8, #0x20000 */
#define Y35A_GLD_RENDERER_ID_AGX           UINT32_C(0x00007100)     /* AGXGLDriver @0x1a1565a90 */
#define Y35A_GLD_RENDERER_ID_METAL_GL      UINT32_C(0x00007f00)     /* AppleMetalGLRenderer @0x1a17ffab8 */
#define Y35A_GLD_RENDERER_ID_FLOAT_MASK    UINT32_C(0x00007f00)     /* == 0x400 sets float_device_id */
#define Y35A_GLD_FLOAT_DEVICE_ID_TAG       UINT32_C(0x01020000)

/* Complete ordered list of all 129 mandatory gld* symbols in _gfx_gld_names (0x1b14eb090).
 * Every slot MUST resolve non-NULL via dlsym() or libGFXShared unloads the plugin.
 * gldInitializeLibrary and gldTerminateLibrary are resolved separately (not in this table). */
enum y35a_gld_slot_t {
    Y35A_GLD_SLOT_GET_VERSION                        = 0,   /* +0x420 */
    Y35A_GLD_SLOT_CREATE_DEVICE                      = 1,   /* +0x428 */
    Y35A_GLD_SLOT_DESTROY_DEVICE                     = 2,   /* +0x430 */
    Y35A_GLD_SLOT_POPULATE_RENDERER_INFO             = 3,   /* +0x438 */
    Y35A_GLD_SLOT_CREATE_DEVICE_PARTITION_GROUP      = 4,   /* +0x440 */
    Y35A_GLD_SLOT_DESTROY_DEVICE_PARTITION_GROUP     = 5,   /* +0x448 */
    Y35A_GLD_SLOT_CREATE_DEVICE_PARTITION            = 6,   /* +0x450 */
    Y35A_GLD_SLOT_DESTROY_DEVICE_PARTITION           = 7,   /* +0x458 */
    Y35A_GLD_SLOT_GET_DEVICE_PARTITION_INFO          = 8,   /* +0x460 */
    Y35A_GLD_SLOT_CHOOSE_PIXEL_FORMAT                = 9,   /* +0x468 */
    Y35A_GLD_SLOT_DESTROY_PIXEL_FORMAT               = 10,  /* +0x470 */
    Y35A_GLD_SLOT_CREATE_SHARE_GROUP                 = 11,  /* +0x478 */
    Y35A_GLD_SLOT_DESTROY_SHARE_GROUP                = 12,  /* +0x480 */
    Y35A_GLD_SLOT_CREATE_CONTEXT                     = 13,  /* +0x488 */
    Y35A_GLD_SLOT_RECLAIM_CONTEXT                    = 14,  /* +0x490 */
    Y35A_GLD_SLOT_DESTROY_CONTEXT                    = 15,  /* +0x498 */
    Y35A_GLD_SLOT_ATTACH_DRAWABLE                    = 16,  /* +0x4a0 */
    Y35A_GLD_SLOT_POPULATE_CONTEXT_DISPATCH          = 17,  /* +0x4a8 */
    Y35A_GLD_SLOT_UPDATE_DISPATCH                    = 18,  /* +0x4b0 */
    Y35A_GLD_SLOT_UPDATE_READ_FRAMEBUFFER            = 19,  /* +0x4b8 */
    Y35A_GLD_SLOT_UPDATE_DRAW_FRAMEBUFFER            = 20,  /* +0x4c0 */
    Y35A_GLD_SLOT_UPDATE_TRANSFORM_FEEDBACK_STATE    = 21,  /* +0x4c8 */
    Y35A_GLD_SLOT_GET_DEVICE_STRING                  = 22,  /* +0x4d0 */
    Y35A_GLD_SLOT_GET_ERROR                          = 23,  /* +0x4d8 */
    Y35A_GLD_SLOT_SET_INTEGER                        = 24,  /* +0x4e0 */
    Y35A_GLD_SLOT_GET_INTEGER                        = 25,  /* +0x4e8 */
    Y35A_GLD_SLOT_CLEAR_FRAMEBUFFER_DATA             = 26,  /* +0x4f0 */
    Y35A_GLD_SLOT_BLIT_FRAMEBUFFER_DATA              = 27,  /* +0x4f8 */
    Y35A_GLD_SLOT_READ_FRAMEBUFFER_DATA              = 28,  /* +0x500 */
    Y35A_GLD_SLOT_PRESENT_FRAMEBUFFER_DATA           = 29,  /* +0x508 */
    Y35A_GLD_SLOT_FLUSH_CONTEXT                      = 30,  /* +0x510 */
    Y35A_GLD_SLOT_FINISH_CONTEXT                     = 31,  /* +0x518 */
    Y35A_GLD_SLOT_WAIT_FOR_CONTEXT                   = 32,  /* +0x520 */
    Y35A_GLD_SLOT_TEST_OBJECT                        = 33,  /* +0x528 */
    Y35A_GLD_SLOT_FLUSH_OBJECT                       = 34,  /* +0x530 */
    Y35A_GLD_SLOT_FINISH_OBJECT                      = 35,  /* +0x538 */
    Y35A_GLD_SLOT_WAIT_FOR_OBJECT                    = 36,  /* +0x540 */
    Y35A_GLD_SLOT_CREATE_TEXTURE                     = 37,  /* +0x548 */
    Y35A_GLD_SLOT_IS_TEXTURE_RESIDENT                = 38,  /* +0x550 */
    Y35A_GLD_SLOT_MODIFY_TEXTURE                     = 39,  /* +0x558 */
    Y35A_GLD_SLOT_GENERATE_TEX_MIPMAPS               = 40,  /* +0x560 */
    Y35A_GLD_SLOT_LOAD_TEXTURE                       = 41,  /* +0x568 */
    Y35A_GLD_SLOT_UNBIND_TEXTURE                     = 42,  /* +0x570 */
    Y35A_GLD_SLOT_RECLAIM_TEXTURE                    = 43,  /* +0x578 */
    Y35A_GLD_SLOT_DESTROY_TEXTURE                    = 44,  /* +0x580 */
    Y35A_GLD_SLOT_COPY_TEX_SUB_IMAGE                 = 45,  /* +0x588 */
    Y35A_GLD_SLOT_MODIFY_TEX_SUB_IMAGE               = 46,  /* +0x590 */
    Y35A_GLD_SLOT_GET_TEXTURE_LEVEL_INFO             = 47,  /* +0x598 */
    Y35A_GLD_SLOT_RESTORE_TEXTURE_DATA               = 48,  /* +0x5a0 */
    Y35A_GLD_SLOT_GET_TEXTURE_ALLOC_IDENTIFIERS      = 49,  /* +0x5a8 */
    Y35A_GLD_SLOT_COPY_TEXTURE_DATA                  = 50,  /* +0x5b0 */
    Y35A_GLD_SLOT_CREATE_BUFFER                      = 51,  /* +0x5b8 */
    Y35A_GLD_SLOT_BUFFER_SUB_DATA                    = 52,  /* +0x5c0 */
    Y35A_GLD_SLOT_COPY_BUFFER_SUB_DATA               = 53,  /* +0x5c8 */
    Y35A_GLD_SLOT_LOAD_BUFFER                        = 54,  /* +0x5d0 */
    Y35A_GLD_SLOT_RESTORE_BUFFER_DATA                = 55,  /* +0x5d8 */
    Y35A_GLD_SLOT_UNBIND_BUFFER                      = 56,  /* +0x5e0 */
    Y35A_GLD_SLOT_RECLAIM_BUFFER                     = 57,  /* +0x5e8 */
    Y35A_GLD_SLOT_DESTROY_BUFFER                     = 58,  /* +0x5f0 */
    Y35A_GLD_SLOT_GET_BUFFER_ALLOC_IDENTIFIERS       = 59,  /* +0x5f8 */
    Y35A_GLD_SLOT_GET_MEMORY_PLUGIN                  = 60,  /* +0x600 */
    Y35A_GLD_SLOT_SET_MEMORY_PLUGIN                  = 61,  /* +0x608 */
    Y35A_GLD_SLOT_TEST_MEMORY_PLUGIN                 = 62,  /* +0x610 */
    Y35A_GLD_SLOT_FLUSH_MEMORY_PLUGIN                = 63,  /* +0x618 */
    Y35A_GLD_SLOT_DESTROY_MEMORY_PLUGIN              = 64,  /* +0x620 */
    Y35A_GLD_SLOT_CREATE_FRAMEBUFFER                 = 65,  /* +0x628 */
    Y35A_GLD_SLOT_LOAD_FRAMEBUFFER                   = 66,  /* +0x630 */
    Y35A_GLD_SLOT_UNBIND_FRAMEBUFFER                 = 67,  /* +0x638 */
    Y35A_GLD_SLOT_DISCARD_FRAMEBUFFER                = 68,  /* +0x640 */
    Y35A_GLD_SLOT_RECLAIM_FRAMEBUFFER                = 69,  /* +0x648 */
    Y35A_GLD_SLOT_DESTROY_FRAMEBUFFER                = 70,  /* +0x650 */
    Y35A_GLD_SLOT_CREATE_PIPELINE_PROGRAM            = 71,  /* +0x658 */
    Y35A_GLD_SLOT_GET_PIPELINE_PROGRAM_INFO          = 72,  /* +0x660 */
    Y35A_GLD_SLOT_MODIFY_PIPELINE_PROGRAM            = 73,  /* +0x668 */
    Y35A_GLD_SLOT_UNBIND_PIPELINE_PROGRAM            = 74,  /* +0x670 */
    Y35A_GLD_SLOT_DESTROY_PIPELINE_PROGRAM           = 75,  /* +0x678 */
    Y35A_GLD_SLOT_CREATE_PROGRAM                     = 76,  /* +0x680 */
    Y35A_GLD_SLOT_DESTROY_PROGRAM                    = 77,  /* +0x688 */
    Y35A_GLD_SLOT_CREATE_VERTEX_ARRAY                = 78,  /* +0x690 */
    Y35A_GLD_SLOT_MODIFY_VERTEX_ARRAY                = 79,  /* +0x698 */
    Y35A_GLD_SLOT_FLUSH_VERTEX_ARRAY                 = 80,  /* +0x6a0 */
    Y35A_GLD_SLOT_UNBIND_VERTEX_ARRAY                = 81,  /* +0x6a8 */
    Y35A_GLD_SLOT_RECLAIM_VERTEX_ARRAY               = 82,  /* +0x6b0 */
    Y35A_GLD_SLOT_DESTROY_VERTEX_ARRAY               = 83,  /* +0x6b8 */
    Y35A_GLD_SLOT_CREATE_FENCE                       = 84,  /* +0x6c0 */
    Y35A_GLD_SLOT_SET_FENCE_ON_CONTEXT               = 85,  /* +0x6c8 */
    Y35A_GLD_SLOT_SET_FENCE_ON_QUEUE                 = 86,  /* +0x6d0 */
    Y35A_GLD_SLOT_CLEAR_FENCE                        = 87,  /* +0x6d8 */
    Y35A_GLD_SLOT_FLUSH_FENCE_ON_QUEUE               = 88,  /* +0x6e0 */
    Y35A_GLD_SLOT_FINISH_FENCE_ON_QUEUE              = 89,  /* +0x6e8 */
    Y35A_GLD_SLOT_WAIT_FOR_FENCE_ON_CONTEXT          = 90,  /* +0x6f0 */
    Y35A_GLD_SLOT_WAIT_FOR_FENCE_ON_QUEUE            = 91,  /* +0x6f8 */
    Y35A_GLD_SLOT_GET_FENCE_STATUS                   = 92,  /* +0x700 */
    Y35A_GLD_SLOT_GET_FENCE_PROFILING_INFO           = 93,  /* +0x708 */
    Y35A_GLD_SLOT_DESTROY_FENCE                      = 94,  /* +0x710 */
    Y35A_GLD_SLOT_CREATE_QUERY                       = 95,  /* +0x718 */
    Y35A_GLD_SLOT_MODIFY_QUERY                       = 96,  /* +0x720 */
    Y35A_GLD_SLOT_GET_QUERY_INFO                     = 97,  /* +0x728 */
    Y35A_GLD_SLOT_DESTROY_QUERY                      = 98,  /* +0x730 */
    Y35A_GLD_SLOT_OBJECT_PURGEABLE                   = 99,  /* +0x738 */
    Y35A_GLD_SLOT_OBJECT_UNPURGEABLE                 = 100, /* +0x740 */
    Y35A_GLD_SLOT_CREATE_SAMPLER                     = 101, /* +0x748 */
    Y35A_GLD_SLOT_DESTROY_SAMPLER                    = 102, /* +0x750 */
    Y35A_GLD_SLOT_CREATE_COMPUTE_CONTEXT             = 103, /* +0x758 */
    Y35A_GLD_SLOT_DESTROY_COMPUTE_CONTEXT            = 104, /* +0x760 */
    Y35A_GLD_SLOT_CREATE_QUEUE                       = 105, /* +0x768 */
    Y35A_GLD_SLOT_DESTROY_QUEUE                      = 106, /* +0x770 */
    Y35A_GLD_SLOT_FLUSH_QUEUE                        = 107, /* +0x778 */
    Y35A_GLD_SLOT_FINISH_QUEUE                       = 108, /* +0x780 */
    Y35A_GLD_SLOT_CREATE_COMPUTE_MODULE              = 109, /* +0x788 */
    Y35A_GLD_SLOT_DESTROY_COMPUTE_MODULE             = 110, /* +0x790 */
    Y35A_GLD_SLOT_COMPILE_COMPUTE_MODULE             = 111, /* +0x798 */
    Y35A_GLD_SLOT_LINK_COMPUTE_MODULES               = 112, /* +0x7a0 */
    Y35A_GLD_SLOT_WRITE_COMPUTE_MODULE_BINARY        = 113, /* +0x7a8 */
    Y35A_GLD_SLOT_CREATE_COMPUTE_PROGRAM             = 114, /* +0x7b0 */
    Y35A_GLD_SLOT_DESTROY_COMPUTE_PROGRAM            = 115, /* +0x7b8 */
    Y35A_GLD_SLOT_LINK_COMPUTE_PROGRAM               = 116, /* +0x7c0 */
    Y35A_GLD_SLOT_BUILD_COMPUTE_PROGRAM              = 117, /* +0x7c8 */
    Y35A_GLD_SLOT_WRITE_COMPUTE_PROGRAM_BINARY       = 118, /* +0x7d0 */
    Y35A_GLD_SLOT_CREATE_KERNEL                      = 119, /* +0x7d8 */
    Y35A_GLD_SLOT_DESTROY_KERNEL                     = 120, /* +0x7e0 */
    Y35A_GLD_SLOT_EXECUTE_KERNEL                     = 121, /* +0x7e8 */
    Y35A_GLD_SLOT_EXECUTE_NATIVE_KERNEL              = 122, /* +0x7f0 */
    Y35A_GLD_SLOT_COPY_BUFFER_DATA_WITH_QUEUE        = 123, /* +0x7f8 */
    Y35A_GLD_SLOT_COPY_TEXTURE_DATA_WITH_QUEUE       = 124, /* +0x800 */
    Y35A_GLD_SLOT_COPY_BUF_TO_TEX_WITH_QUEUE         = 125, /* +0x808 */
    Y35A_GLD_SLOT_COPY_TEX_TO_BUF_WITH_QUEUE         = 126, /* +0x810 */
    Y35A_GLD_SLOT_READ_TEXTURE_DATA                  = 127, /* +0x818 */
    Y35A_GLD_SLOT_FINISH_BUFFER_CPU_ACCESS           = 128, /* +0x820 */
    Y35A_GLD_SLOT_COUNT                              = 129
};

Y35A_STATIC_ASSERT(Y35A_GLD_SLOT_COUNT == Y35A_GLD_SYMBOL_COUNT,
                   "GLD slot enum must match 16G102 _gfx_gld_names count (129)");
Y35A_STATIC_ASSERT(Y35A_GLD_PLUGIN_TABLE_OFFSET + (Y35A_GLD_SLOT_COUNT * 8u) ==
                   Y35A_GLD_PLUGIN_TABLE_END_OFFSET,
                   "GFXPluginData gld table must span +0x420..+0x828");

/* Verified core function pointer signatures from libGFXShared/GLEngine/AGXGLDriver/AppleMetalGLRenderer. */
typedef int32_t (*y35a_gld_get_surface_props_fn_t)(void *surf_arg);
typedef int32_t (*y35a_gld_get_new_surface_fn_t)(void *surf_arg);

typedef void (*y35a_gld_initialize_library_fn_t)(
    const uint32_t *io_services,
    const uint32_t *display_masks,
    uint32_t        renderer_mask,
    y35a_gld_get_surface_props_fn_t get_surface_props,
    y35a_gld_get_new_surface_fn_t   get_new_surface,
    uint32_t        flags); /* 0x18406b030..0x18406b054 */

typedef void (*y35a_gld_terminate_library_fn_t)(void); /* 0x18406b47c..0x18406b48c */

typedef uint32_t (*y35a_gld_get_version_fn_t)(
    uint32_t *out_major,
    uint32_t *out_minor,
    uint32_t *out_flags,
    uint32_t *out_renderer_id); /* 0x18406b06c..0x18406b084 */

typedef int32_t (*y35a_gld_create_device_fn_t)(
    void    **out_device_priv,
    uint32_t  display_mask,
    void     *io_data_out Y35A_UNVERIFIED_ON_16G102("exact struct layout beyond +0x00/+0x04/+0x05/+0x180 not decoded"));

typedef int32_t (*y35a_gld_destroy_device_fn_t)(void *device_priv); /* 0x18406b29c..0x18406b2a8 */

typedef int32_t (*y35a_gld_choose_pixel_format_fn_t)(
    void          **out_pf,
    const uint32_t *attribs); /* 0x1a264092c..0x1a2640938 */

typedef int32_t (*y35a_gld_populate_renderer_info_fn_t)(
    void *device_priv,
    void *out_info Y35A_UNVERIFIED_ON_16G102("observed 0x88-byte writes in AppleMetalGLRenderer@0x1a17ff184"));

typedef int32_t (*y35a_gld_create_context_fn_t)(
    void    *device_priv,
    void    *gli_ctx_sub Y35A_UNVERIFIED_ON_16G102("offset x26+x20-0x660 inside 0x678-byte device slot"),
    void    *sharegroup_or_pf,
    void    *limits_out Y35A_UNVERIFIED_ON_16G102("offset x26+x20-0x650"),
    void    *gli_err_ptr,
    void    *ctx_out Y35A_UNVERIFIED_ON_16G102("offset x26+x20-0x3d8")); /* 0x1a2640d24..0x1a2640d38 */

typedef int32_t (*y35a_gld_attach_drawable_fn_t)(
    void    *gld_ctx,
    uint32_t type,
    void    *drawable,
    int32_t  virtual_screen,
    void    *options,
    void    *out_info Y35A_UNVERIFIED_ON_16G102("GLIContext+0x6fc0")); /* 0x1a264f440..0x1a264f464 */

typedef const char *(*y35a_gld_get_device_string_fn_t)(
    void    *device_priv,
    uint32_t pname); /* 0x1f00=GL_VENDOR, 0x1f01=GL_RENDERER, 0x1f02=GL_VERSION, 0x1f03=GL_EXTENSIONS */

/* Unverified full GLDDevice / GLDContext struct sizes (observed from AGXGLDriver@0x1a15d94a0..0x1a15d951f). */
#define Y35A_AGX_LIBINFO_SIZE_DEVICE       0x2b0u
#define Y35A_AGX_LIBINFO_SIZE_SHAREGROUP   0x178u
#define Y35A_AGX_LIBINFO_SIZE_CONTEXT      0x9d8u
#define Y35A_AGX_LIBINFO_SIZE_TEXTURE      0x4d8u
#define Y35A_AGX_LIBINFO_SIZE_BUFFER       0x0e0u
#define Y35A_AGX_LIBINFO_SIZE_FRAMEBUFFER  0x050u
#define Y35A_AGX_LIBINFO_SIZE_QUERY        0x4e8u

/* Observed GLDFunctionDispatch partial map (AppleMetalGLRenderer/AGXGLDriver@0x1a1582244):
 * Only 4 slots of GLIMacroContext are directly verified from QuartzCore; remaining slots are unverified. */
#define Y35A_GLD_POPULATE_DISPATCH_MAX_OFF 0x0c0u Y35A_UNVERIFIED_ON_16G102("AGXGLDriver writes +0x00..+0xc0 in gldPopulateContextDispatch")

/* --------------------------------------------------------------------------
 * 5. IOSurface FourCC Contract (OpenGLES:attachImage & GLEngine:gliBindViewES)
 * -------------------------------------------------------------------------- */
#define Y35A_FOURCC_BGRA  UINT32_C(0x42475241) /* 'BGRA' */
#define Y35A_FOURCC_RGBA  UINT32_C(0x52474241) /* 'RGBA' */
#define Y35A_FOURCC_S32B  UINT32_C(0x53333262) /* 'S32b' */
#define Y35A_FOURCC_L565  UINT32_C(0x4c353635) /* 'L565' */
#define Y35A_FOURCC_L555  UINT32_C(0x4c353535) /* 'L555' */
#define Y35A_FOURCC_S555  UINT32_C(0x53353535) /* 'S555' */
#define Y35A_FOURCC_s551  UINT32_C(0x73353531) /* 's551' */
#define Y35A_FOURCC_5551  UINT32_C(0x35353531) /* '5551' */
#define Y35A_FOURCC_4444  UINT32_C(0x34343434) /* '4444' */
#define Y35A_FOURCC_L008  UINT32_C(0x4c303038) /* 'L008' */
#define Y35A_FOURCC_A008  UINT32_C(0x41303038) /* 'A008' */
#define Y35A_FOURCC_w40a  UINT32_C(0x77343061) /* 'w40a' (XR10_A8_2P) */
#define Y35A_FOURCC_w30r  UINT32_C(0x77333072) /* 'w30r' (XR10) */
#define Y35A_FOURCC_b3a8  UINT32_C(0x62336138) /* 'b3a8' (0x93f9/0x93fa) */

/* GL tokens verified in OpenGLES & QuartzCore create_surface_from_iosurface (0x18532cbd8). */
#define Y35A_GL_TEXTURE_2D                 0x0de1u
#define Y35A_GL_RENDERBUFFER               0x8d41u
#define Y35A_GL_RGBA                       0x1908u
#define Y35A_GL_RGBA8                      0x8058u
#define Y35A_GL_SRGB8_ALPHA8               0x8c43u
#define Y35A_GL_RGB                        0x1907u
#define Y35A_GL_RGB565                     0x8d62u
#define Y35A_GL_BGRA_EXT                   0x80e1u
#define Y35A_GL_UNSIGNED_BYTE              0x1401u
#define Y35A_GL_UNSIGNED_INT_8_8_8_8_REV   0x8367u
#define Y35A_GL_UNSIGNED_SHORT_5_6_5       0x8363u
#define Y35A_GL_UNSIGNED_SHORT_1_5_5_5_REV 0x8034u
#define Y35A_GL_UNSIGNED_SHORT_4_4_4_4_REV 0x8033u

/* Note: QuartzCore create_surface_from_iosurface passes:
 *   internalFormat = GL_RGBA (0x1908), format = GL_BGRA_EXT (0x80e1), type = GL_UNSIGNED_BYTE (0x1401)
 * while EAGLContext attachImage:toCoreSurface:invertedRender: passes:
 *   internalFormat = GL_RGBA8/GL_RGBA, format = GL_BGRA_EXT, type = GL_UNSIGNED_INT_8_8_8_8_REV (0x8367).
 * A Freedreno shim MUST accept BOTH types for BGRA IOSurfaces. */

/* --------------------------------------------------------------------------
 * 6. QuartzCore Renderer Selection Contract
 *    Verified in EAGLServer::renderer() (0x185309dac),
 *    0x1854614e0 (EAGLContext factory), gles_new_context (0x185372f44),
 *    CARenderer::_initWithEAGLContext:options: (0x1854abb18),
 *    and Server::sw_renderer() (0x185445f90).
 * -------------------------------------------------------------------------- */
#define Y35A_QC_REQ_EAGL_API               Y35A_EAGL_API_GLES3 /* cmp w0, #3 at 0x185309eb0, 0x185372f48, 0x1854abb60 */

/* Note: QuartzCore's 0x1854614e0 tries initWithAPI:3 first, falls back to initWithAPI:2,
 * yet EAGLServer::renderer() / gles_new_context / CARenderer strictly check [ctx API] == 3.
 * Therefore Freedreno a306 (ESSL 300 / OpenGL ES 3.0) MUST advertise kEAGLRenderingAPIOpenGLES3. */

#define Y35A_QC_SIZE_GLES_CONTEXT          0x7b8u /* 0x185309eb8, 0x185372f60, 0x1854abb68 */
#define Y35A_QC_SIZE_SW_CONTEXT            0x6720u /* 0x185372dd0, 0x185445fc0 */
#define Y35A_QC_SIZE_NULL_CONTEXT          0x658u /* 0x185372e20 */

#ifdef __cplusplus
}
#endif

#endif /* Y35A_EAGL_GLD_CONTRACT_V1_H */
