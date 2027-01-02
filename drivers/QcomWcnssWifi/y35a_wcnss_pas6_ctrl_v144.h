/* SPDX-License-Identifier: BSD-2-Clause-Patent
 * PD1502 offline PAS6 orchestration contract. No SMC, MMIO or physical casts.
 * Linux v6.12 06090c9b622a7e1f797e775db4c035e0d779b76e:
 * sources/qcom_scm.c:575,664,703,739; qcom_scm.h:97-102;
 * qcom_wcnss.c:36,160,260,314; mdt_loader.c:243,252,345-385.
 *
 * Order invariant: verify -> INIT_IMAGE(original compact MDT) ->
 * MEM_SETUP(6,0x8bd00000,0x5e0000) -> PT_LOAD 2..11 -> AUTH_AND_RESET(6).
 * Stop/failure: confirmed SHUTDOWN(6) -> unload attempts in reverse order ->
 * release metadata. Failed cleanup retains that item and all its parents.
 * The failed load attempt is included: callbacks may partially acquire it.
 * Shutdown is armed BEFORE INIT_IMAGE, including partial INIT failure.
 *
 * All callbacks are injected synchronous, bounded, non-reentrant operations.
 * Every callback returns 0 only for complete success; positive values also
 * fail. SCM adapters must check BOTH transport and secure-service status.
 * init_image must copy the immutable MDT to a physically contiguous, 4 KiB
 * aligned coherent/non-cacheable buffer and keep it until release_metadata.
 * load_segment copies filesz bytes then zeros memsz-filesz; it must not read
 * a split file for filesz=0. unload_segment releases only that attempted
 * mapping/resource, after SHUTDOWN; reserved-memory ownership is external.
 * verify_image checks trusted identities, immutable input lifetimes, board
 * binding, power prerequisites and exclusive runtime carveout ownership.
 * It does NOT stand in for the TrustZone signature check.
 *
 * The host cannot select PD1502's SCM convention from offline sources.
 * SMCCC32/64 IDs are documented in the report; no call words are dispatched
 * here. Metadata bytes and ELF entry are never patched for relocation.
 * AUTHENTICATED means callback success, not PIL_READY, WiFi or Bluetooth.
 * One serialized caller per instance; init() is only for fresh storage.
 * Borrowed MDT/split buffers and callback context outlive successful stop.
 */
#ifndef Y35A_WCNSS_PAS6_CTRL_V144_H
#define Y35A_WCNSS_PAS6_CTRL_V144_H
#include <stddef.h>
#include <stdint.h>
#ifndef Y35A_WCNSS_PAS6_ENABLE
#define Y35A_WCNSS_PAS6_ENABLE 0
#endif
#if Y35A_WCNSS_PAS6_ENABLE != 0 && Y35A_WCNSS_PAS6_ENABLE != 1
#error "Y35A_WCNSS_PAS6_ENABLE must be 0 or 1"
#endif
#ifdef __cplusplus
extern "C" {
#endif
#define Y35A_WCNSS_PAS6_OK 0
#define Y35A_WCNSS_PAS6_ERR_DISABLED (-5220)
#define Y35A_WCNSS_PAS6_ERR_ARG (-5221)
#define Y35A_WCNSS_PAS6_ERR_STATE (-5222)
#define Y35A_WCNSS_PAS6_ERR_IMAGE (-5223)
#define Y35A_WCNSS_PAS6_ERR_MEMORY (-5224)
#define Y35A_WCNSS_PAS6_ERR_INIT_IMAGE (-5225)
#define Y35A_WCNSS_PAS6_ERR_MEM_SETUP (-5226)
#define Y35A_WCNSS_PAS6_ERR_LOAD (-5227)
#define Y35A_WCNSS_PAS6_ERR_AUTH (-5228)
#define Y35A_WCNSS_PAS6_ERR_SHUTDOWN (-5229)
#define Y35A_WCNSS_PAS6_ID 6u
#define Y35A_WCNSS_PAS6_BASE 0x8bd00000ULL
#define Y35A_WCNSS_PAS6_CARVEOUT_SIZE 0x600000ULL
#define Y35A_WCNSS_PAS6_SETUP_SIZE 0x5e0000ULL
#define Y35A_WCNSS_PAS6_LINK_BASE 0x8b600000ULL
#define Y35A_WCNSS_PAS6_PH78_ORIG_PADDR 0x8baed680ULL
#define Y35A_WCNSS_PAS6_PH7_MEMSZ 0x37cf8ULL
#define Y35A_WCNSS_PAS6_PH8_MEMSZ 0x21c44ULL
#define Y35A_WCNSS_PAS6_PH78_DEST \
    (Y35A_WCNSS_PAS6_BASE + (Y35A_WCNSS_PAS6_PH78_ORIG_PADDR - Y35A_WCNSS_PAS6_LINK_BASE))
#define Y35A_WCNSS_PAS6_SEGMENTS 10u
#define Y35A_WCNSS_PAS6_MDT_BYTES 7260u

/* AGY-H3-08: shared pinned rule for the audited PH7/PH8 pure-BSS alias
 * (original paddr 0x8baed680 -> relocated 0x8c1ed680, sizes 0x37cf8/0x21c44).
 * Callers without ELF metadata (e.g. smd_bringup) MUST still confirm filesz==0
 * in their validate callback. UNVERIFIED_ON_PD1502 silicon. */
static inline int y35a_wcnss_pas6_is_ph78_bss_alias(
    uint64_t a_base, uint64_t a_size, uint64_t b_base, uint64_t b_size)
{
    return a_base == Y35A_WCNSS_PAS6_PH78_DEST &&
           b_base == Y35A_WCNSS_PAS6_PH78_DEST &&
           ((b_size == Y35A_WCNSS_PAS6_PH7_MEMSZ && a_size == Y35A_WCNSS_PAS6_PH8_MEMSZ) ||
            (b_size == Y35A_WCNSS_PAS6_PH8_MEMSZ && a_size == Y35A_WCNSS_PAS6_PH7_MEMSZ));
}

typedef enum {
    Y35A_WCNSS_PAS6_OFF = 0,
    Y35A_WCNSS_PAS6_LOADING,
    Y35A_WCNSS_PAS6_LOADED,
    Y35A_WCNSS_PAS6_AUTHENTICATED,
    Y35A_WCNSS_PAS6_FAULT
} y35a_wcnss_pas6_state_t;
typedef struct {
    const uint8_t *bytes;
    size_t size;
} y35a_wcnss_pas6_blob_t;
typedef struct {
    unsigned runtime_enable;
    y35a_wcnss_pas6_blob_t mdt;
    /* Slots correspond to phdr 2..11, including four absent pure-BSS splits. */
    y35a_wcnss_pas6_blob_t splits[Y35A_WCNSS_PAS6_SEGMENTS];
} y35a_wcnss_pas6_config_t;
typedef struct {
    unsigned phdr;
    uint64_t destination;
    uint32_t original_paddr;
    uint32_t filesz;
    uint32_t memsz;
    uint32_t flags;
} y35a_wcnss_pas6_segment_t;
typedef struct {
    uint32_t original_entry;
    uint64_t base;
    uint64_t mem_setup_size;
    y35a_wcnss_pas6_segment_t segments[Y35A_WCNSS_PAS6_SEGMENTS];
} y35a_wcnss_pas6_plan_t;
typedef struct {
    void *ctx;
    int (*verify_image)(void *, const y35a_wcnss_pas6_config_t *,
                        const y35a_wcnss_pas6_plan_t *);
    int (*init_image)(void *, uint32_t, const uint8_t *, size_t);
    int (*mem_setup)(void *, uint32_t, uint64_t, uint64_t);
    int (*load_segment)(void *, const y35a_wcnss_pas6_segment_t *,
                        const uint8_t *, size_t);
    int (*auth_and_reset)(void *, uint32_t);
    int (*shutdown)(void *, uint32_t);
    int (*unload_segment)(void *, const y35a_wcnss_pas6_segment_t *);
    int (*release_metadata)(void *);
} y35a_wcnss_pas6_ops_t;
typedef struct {
    y35a_wcnss_pas6_state_t state;
    y35a_wcnss_pas6_config_t config;
    y35a_wcnss_pas6_plan_t plan;
    y35a_wcnss_pas6_ops_t ops;
    unsigned busy;
    unsigned shutdown_pending;
    unsigned metadata_pending;
    unsigned load_attempts;
    int cause;
    int callback_error;
    int cleanup_error;
} y35a_wcnss_pas6_ctrl_t;

static inline void y35a_wcnss_pas6_config_init(y35a_wcnss_pas6_config_t *c)
{
#ifdef __cplusplus
    y35a_wcnss_pas6_config_t zero = {};
#else
    y35a_wcnss_pas6_config_t zero = {0};
#endif
    if (c != NULL) *c = zero;
}
static inline void y35a_wcnss_pas6_init(y35a_wcnss_pas6_ctrl_t *s)
{
#ifdef __cplusplus
    y35a_wcnss_pas6_ctrl_t zero = {};
#else
    y35a_wcnss_pas6_ctrl_t zero = {0};
#endif
    if (s != NULL) *s = zero;
}
static inline uint32_t y35a_wcnss_pas6_le32(const uint8_t *p)
{
    return (uint32_t)p[0] | ((uint32_t)p[1] << 8) |
           ((uint32_t)p[2] << 16) | ((uint32_t)p[3] << 24);
}
static inline unsigned y35a_wcnss_pas6_le16(const uint8_t *p)
{
    return (unsigned)p[0] | ((unsigned)p[1] << 8);
}
/* This pinned image's ten PT_LOADs, not a generic ELF loader. These constants
 * are structural constraints; trusted-content validation is verify_image's job.
 * Original metadata is passed unchanged to INIT_IMAGE, including hash/cert. */
static inline int y35a_wcnss_pas6_make_plan(const y35a_wcnss_pas6_config_t *c,
                                           y35a_wcnss_pas6_plan_t *out)
{
    static const uint32_t expected[10][4] = {
        {0x8b600000u,0x3308u,0x3438u,0x88000007u},
        {0x8b604000u,0u,0x8000u,0x08000006u},
        {0x8b60c000u,0xf000u,0xf000u,0x08000006u},
        {0x8b61b000u,0u,0xe000u,0x08000006u},
        {0x8b629000u,0x32ddf4u,0x4c4610u,0x08000007u},
        {0x8baed680u,0u,0x37cf8u,0x08000006u},
        {0x8baed680u,0u,0x21c44u,0x08000006u},
        {0x8bb30000u,0x34u,0x1b0u,0x08000006u},
        {0x8bb31000u,0xa0000u,0xa0000u,0x08000006u},
        {0x8bbd1000u,0xac0cu,0xedc0u,0x08000007u}
    };
    y35a_wcnss_pas6_plan_t plan;
    const uint8_t *m;
    uint64_t max_end = 0u;
    unsigned i, j;
    if (c == NULL || out == NULL) return Y35A_WCNSS_PAS6_ERR_ARG;
    if (c->mdt.bytes == NULL || c->mdt.size != Y35A_WCNSS_PAS6_MDT_BYTES)
        return Y35A_WCNSS_PAS6_ERR_IMAGE;
    m = c->mdt.bytes;
    if (m[0] != 0x7fu || m[1] != 'E' || m[2] != 'L' || m[3] != 'F' ||
        m[4] != 1u || m[5] != 1u || m[6] != 1u ||
        y35a_wcnss_pas6_le16(m+16) != 2u ||
        y35a_wcnss_pas6_le16(m+18) != 40u ||
        y35a_wcnss_pas6_le32(m+20) != 1u ||
        y35a_wcnss_pas6_le32(m+28) != 52u ||
        y35a_wcnss_pas6_le16(m+40) != 52u ||
        y35a_wcnss_pas6_le16(m+42) != 32u ||
        y35a_wcnss_pas6_le16(m+44) != 12u ||
        y35a_wcnss_pas6_le32(m+52) != 0u ||
        y35a_wcnss_pas6_le32(m+84) != 0u ||
        (y35a_wcnss_pas6_le32(m+108) & 0x07000000u) != 0x02000000u)
        return Y35A_WCNSS_PAS6_ERR_IMAGE;
    plan.original_entry = y35a_wcnss_pas6_le32(m+24);
    plan.base = Y35A_WCNSS_PAS6_BASE;
    plan.mem_setup_size = Y35A_WCNSS_PAS6_SETUP_SIZE;
    if (plan.original_entry != 0x8b6018d4u) return Y35A_WCNSS_PAS6_ERR_IMAGE;
    for (i = 0u; i < Y35A_WCNSS_PAS6_SEGMENTS; ++i) {
        const uint8_t *p = m + 52u + (i+2u)*32u;
        y35a_wcnss_pas6_segment_t *a = &plan.segments[i];
        uint64_t end;
        a->phdr = i+2u;
        a->original_paddr = y35a_wcnss_pas6_le32(p+12);
        a->filesz = y35a_wcnss_pas6_le32(p+16);
        a->memsz = y35a_wcnss_pas6_le32(p+20);
        a->flags = y35a_wcnss_pas6_le32(p+24);
        if (y35a_wcnss_pas6_le32(p) != 1u ||
            a->original_paddr != expected[i][0] || a->filesz != expected[i][1] ||
            a->memsz != expected[i][2] || a->flags != expected[i][3])
            return Y35A_WCNSS_PAS6_ERR_IMAGE;
        if (a->filesz > a->memsz || a->memsz == 0u ||
            (uint64_t)a->original_paddr < Y35A_WCNSS_PAS6_LINK_BASE)
            return Y35A_WCNSS_PAS6_ERR_MEMORY;
        a->destination = plan.base + (uint64_t)a->original_paddr - Y35A_WCNSS_PAS6_LINK_BASE;
        end = a->destination + (uint64_t)a->memsz;
        if (end < a->destination || a->destination < plan.base ||
            end > plan.base + plan.mem_setup_size ||
            plan.mem_setup_size > Y35A_WCNSS_PAS6_CARVEOUT_SIZE)
            return Y35A_WCNSS_PAS6_ERR_MEMORY;
        if (end > max_end) max_end = end;
        if (c->splits[i].size != (size_t)a->filesz ||
            (a->filesz != 0u && c->splits[i].bytes == NULL) ||
            (a->filesz == 0u && c->splits[i].bytes != NULL))
            return Y35A_WCNSS_PAS6_ERR_IMAGE;
        for (j = 0u; j < i; ++j) {
            const y35a_wcnss_pas6_segment_t *b = &plan.segments[j];
            if (a->destination < b->destination + b->memsz && b->destination < end) {
                /* Only the audited PH7/PH8 contained, pure-BSS alias is legal. */
                if (!(a->phdr == 8u && b->phdr == 7u && a->filesz == 0u &&
                      b->filesz == 0u &&
                      y35a_wcnss_pas6_is_ph78_bss_alias(a->destination, a->memsz,
                                                        b->destination, b->memsz)))
                    return Y35A_WCNSS_PAS6_ERR_MEMORY;
            }
        }
    }
    if (((max_end - plan.base + 4095u) & ~4095ULL) != plan.mem_setup_size)
        return Y35A_WCNSS_PAS6_ERR_MEMORY;
    *out = plan;
    return Y35A_WCNSS_PAS6_OK;
}
#if Y35A_WCNSS_PAS6_ENABLE
/* Caller holds busy throughout callbacks. Never release memory while PAS6 may
 * still be running; a failed SHUTDOWN blocks every subsequent release. */
static inline int y35a_wcnss_pas6_priv_unwind(y35a_wcnss_pas6_ctrl_t *s)
{
    int rc;
    if (s->shutdown_pending != 0u) {
        rc = s->ops.shutdown(s->ops.ctx, Y35A_WCNSS_PAS6_ID);
        if (rc != 0) { s->cleanup_error = rc; return Y35A_WCNSS_PAS6_ERR_SHUTDOWN; }
        s->shutdown_pending = 0u;
    }
    while (s->load_attempts != 0u) {
        rc = s->ops.unload_segment(s->ops.ctx, &s->plan.segments[s->load_attempts-1u]);
        if (rc != 0) { s->cleanup_error = rc; return Y35A_WCNSS_PAS6_ERR_SHUTDOWN; }
        --s->load_attempts;
    }
    if (s->metadata_pending != 0u) {
        rc = s->ops.release_metadata(s->ops.ctx);
        if (rc != 0) { s->cleanup_error = rc; return Y35A_WCNSS_PAS6_ERR_SHUTDOWN; }
        s->metadata_pending = 0u;
    }
    s->cleanup_error = 0;
    return Y35A_WCNSS_PAS6_OK;
}
static inline int y35a_wcnss_pas6_priv_fail(y35a_wcnss_pas6_ctrl_t *s,
                                          int cause, int raw)
{
    int rc;
    s->cause = cause;
    s->callback_error = raw;
    s->state = Y35A_WCNSS_PAS6_FAULT;
    rc = y35a_wcnss_pas6_priv_unwind(s);
    return rc == 0 ? cause : rc;
}
#endif
static inline int y35a_wcnss_pas6_load(y35a_wcnss_pas6_ctrl_t *s,
    const y35a_wcnss_pas6_config_t *c, const y35a_wcnss_pas6_ops_t *ops)
{
#if !Y35A_WCNSS_PAS6_ENABLE
    (void)s; (void)c; (void)ops;
    return Y35A_WCNSS_PAS6_ERR_DISABLED;
#else
    y35a_wcnss_pas6_plan_t plan;
    int rc;
    unsigned i;
    if (s == NULL || c == NULL) return Y35A_WCNSS_PAS6_ERR_ARG;
    if (s->busy || s->state != Y35A_WCNSS_PAS6_OFF || s->shutdown_pending ||
        s->metadata_pending || s->load_attempts) return Y35A_WCNSS_PAS6_ERR_STATE;
    if (c->runtime_enable == 0u) return Y35A_WCNSS_PAS6_ERR_DISABLED;
    if (c->runtime_enable != 1u || ops == NULL || ops->verify_image == NULL ||
        ops->init_image == NULL || ops->mem_setup == NULL || ops->load_segment == NULL ||
        ops->auth_and_reset == NULL || ops->shutdown == NULL ||
        ops->unload_segment == NULL || ops->release_metadata == NULL)
        return Y35A_WCNSS_PAS6_ERR_ARG;
    rc = y35a_wcnss_pas6_make_plan(c, &plan);
    if (rc != 0) return rc;
    s->config = *c;
    s->plan = plan;
    s->ops = *ops;
    s->cause = 0;
    s->callback_error = 0;
    s->cleanup_error = 0;
    s->busy = 1u;
    rc = s->ops.verify_image(s->ops.ctx, &s->config, &s->plan);
    if (rc != 0) {
        s->cause = Y35A_WCNSS_PAS6_ERR_IMAGE;
        s->callback_error = rc;
        s->busy = 0u;
        return s->cause;
    }
    s->state = Y35A_WCNSS_PAS6_LOADING;
    s->metadata_pending = 1u;
    s->shutdown_pending = 1u;
    rc = s->ops.init_image(s->ops.ctx, Y35A_WCNSS_PAS6_ID,
                           s->config.mdt.bytes, s->config.mdt.size);
    if (rc != 0) {
        rc = y35a_wcnss_pas6_priv_fail(s, Y35A_WCNSS_PAS6_ERR_INIT_IMAGE, rc);
        s->busy = 0u; return rc;
    }
    rc = s->ops.mem_setup(s->ops.ctx, Y35A_WCNSS_PAS6_ID,
                          Y35A_WCNSS_PAS6_BASE, Y35A_WCNSS_PAS6_SETUP_SIZE);
    if (rc != 0) {
        rc = y35a_wcnss_pas6_priv_fail(s, Y35A_WCNSS_PAS6_ERR_MEM_SETUP, rc);
        s->busy = 0u; return rc;
    }
    for (i = 0u; i < Y35A_WCNSS_PAS6_SEGMENTS; ++i) {
        ++s->load_attempts;
        rc = s->ops.load_segment(s->ops.ctx, &s->plan.segments[i],
                                 s->config.splits[i].bytes, s->config.splits[i].size);
        if (rc != 0) {
            rc = y35a_wcnss_pas6_priv_fail(s, Y35A_WCNSS_PAS6_ERR_LOAD, rc);
            s->busy = 0u; return rc;
        }
    }
    s->state = Y35A_WCNSS_PAS6_LOADED;
    s->busy = 0u;
    return Y35A_WCNSS_PAS6_OK;
#endif
}
static inline int y35a_wcnss_pas6_auth(y35a_wcnss_pas6_ctrl_t *s)
{
#if !Y35A_WCNSS_PAS6_ENABLE
    (void)s; return Y35A_WCNSS_PAS6_ERR_DISABLED;
#else
    int rc;
    if (s == NULL) return Y35A_WCNSS_PAS6_ERR_ARG;
    if (s->busy || s->state != Y35A_WCNSS_PAS6_LOADED ||
        s->shutdown_pending != 1u || s->metadata_pending != 1u ||
        s->load_attempts != Y35A_WCNSS_PAS6_SEGMENTS) return Y35A_WCNSS_PAS6_ERR_STATE;
    s->busy = 1u;
    rc = s->ops.auth_and_reset(s->ops.ctx, Y35A_WCNSS_PAS6_ID);
    if (rc != 0) rc = y35a_wcnss_pas6_priv_fail(s, Y35A_WCNSS_PAS6_ERR_AUTH, rc);
    else s->state = Y35A_WCNSS_PAS6_AUTHENTICATED;
    s->busy = 0u;
    return rc;
#endif
}
static inline int y35a_wcnss_pas6_start(y35a_wcnss_pas6_ctrl_t *s,
    const y35a_wcnss_pas6_config_t *c, const y35a_wcnss_pas6_ops_t *ops)
{
    int rc = y35a_wcnss_pas6_load(s, c, ops);
    return rc == 0 ? y35a_wcnss_pas6_auth(s) : rc;
}
static inline int y35a_wcnss_pas6_stop(y35a_wcnss_pas6_ctrl_t *s)
{
#if !Y35A_WCNSS_PAS6_ENABLE
    (void)s; return Y35A_WCNSS_PAS6_ERR_DISABLED;
#else
    int rc;
    if (s == NULL) return Y35A_WCNSS_PAS6_ERR_ARG;
    if (s->busy) return Y35A_WCNSS_PAS6_ERR_STATE;
    s->busy = 1u;
    rc = y35a_wcnss_pas6_priv_unwind(s);
    s->state = rc == 0 ? Y35A_WCNSS_PAS6_OFF : Y35A_WCNSS_PAS6_FAULT;
    s->busy = 0u;
    return rc;
#endif
}
#ifdef __cplusplus
}
#endif
#endif /* Y35A_WCNSS_PAS6_CTRL_V144_H */
