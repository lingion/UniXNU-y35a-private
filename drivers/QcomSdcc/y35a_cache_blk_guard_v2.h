#ifndef Y35A_CACHE_V2_BLK_GUARD_H
#define Y35A_CACHE_V2_BLK_GUARD_H

#include <stddef.h>
#include <stdint.h>
#include <string.h>

/* All LBAs count 512-byte sectors. GPT endpoints are inclusive. */
enum {
    Y35A_CACHE_V2_SECTOR_BYTES = 512,
    Y35A_CACHE_V2_SECTORS = 307200,
    Y35A_CACHE_V2_BYTES = Y35A_CACHE_V2_SECTORS * Y35A_CACHE_V2_SECTOR_BYTES,
    Y35A_CACHE_V2_CARD_SECTORS = 30535680,
    Y35A_CACHE_V2_MAX_BLOCKS = 65535,
    Y35A_CACHE_V2_FLUSH_ARG = 0x03200101,
    Y35A_CACHE_V2_FLUSH_MS = 30000,
    Y35A_CACHE_V2_MAX_POLLS = 65535
};
enum { Y35A_CACHE_V2_READ, Y35A_CACHE_V2_WRITE, Y35A_CACHE_V2_RELATIVE, Y35A_CACHE_V2_ABSOLUTE };
enum { Y35A_CACHE_V2_CLOSED, Y35A_CACHE_V2_RO, Y35A_CACHE_V2_RW };
enum { Y35A_CACHE_V2_OK, Y35A_CACHE_V2_DENIED, Y35A_CACHE_V2_RANGE, Y35A_CACHE_V2_IO, Y35A_CACHE_V2_TIMEOUT };

typedef struct y35a_cache_v2_target {
    uint64_t first_lba, last_lba;
    uint8_t disk_guid[16], type_guid[16], partition_guid[16]; /* raw GPT bytes */
} y35a_cache_v2_target;

typedef struct y35a_cache_v2_gpt {
    y35a_cache_v2_target target;
    uint8_t name_utf16le[72];
    unsigned verified; /* signature, locations, header and entry-array CRCs */
} y35a_cache_v2_gpt;

struct y35a_cache_v2_domain;

/* A guard is a session grant. Queue it BY VALUE together with each request.
 * A replacement guard starts empty. The domain outlives all such guards. */
typedef struct y35a_cache_v2_guard {
    const struct y35a_cache_v2_domain *issuer;
    uint64_t incarnation, generation;
} y35a_cache_v2_guard;

/* Only the trusted verifier fills the evidence after begin() clears it.
 * Recheck card identity, user area and sector addressing, reciprocal GPT
 * headers, both CRCs per mirror, identical arrays and usable bounds, and
 * uniqueness/non-overlap across ALL entries. Never restamp old evidence. */
typedef struct y35a_cache_v2_proof {
    const struct y35a_cache_v2_domain *issuer;
    uint64_t incarnation, generation;
    y35a_cache_v2_gpt primary, backup;
    uint64_t card_sectors, sector_bytes, first_usable, last_usable;
    uint64_t backup_bytes;
    uint8_t backup_sha256[32]; /* Original backup, independent of the live volume. */
    unsigned media_verified, mirrors_verified, unique_nonoverlap, backup_verified;
    unsigned volume_verified, user_authorized, rw_enabled;
    unsigned cache_enabled, flush_supported;
    unsigned recovery_verified; /* Unknown writes reconciled and remount verified. */
} y35a_cache_v2_proof;

/* Synchronous, serialized transport. transfer returns actual BYTES, including
 * any partial sector, or zero on error. Stop all DMA before returning. Each
 * wait must enforce its absolute deadline in the now_ms clock domain.
 * cache_ready is a nonblocking live status check (no commands). Exactly 1
 * means this verified card still has cache enabled and supports FLUSH_CACHE.
 * CMD6 and DAT return 1 only after validating success. CMD13 returns raw R1. */
typedef struct y35a_cache_v2_ops {
    void *ctx;
    uint64_t (*now_ms)(void *ctx);
    uint32_t transfer_ms;
    uint64_t (*transfer)(void *ctx, unsigned op, uint32_t lba, uint32_t count,
                         void *data, uint64_t deadline_ms);
    int (*cache_ready)(void *ctx);
    int (*cmd6)(void *ctx, uint32_t argument, uint64_t deadline_ms);
    int (*wait_dat)(void *ctx, uint64_t deadline_ms);
    uint32_t (*cmd13)(void *ctx, uint64_t deadline_ms);
} y35a_cache_v2_ops;

/* One private, stable domain per controller. Initially zero, with pin set
 * once from a trusted record BEFORE any GPT scan. Provision a fresh nonzero
 * incarnation from the owner for each new domain lifetime (even at the same
 * address). Retain this object across reset, reselection, guard replacement
 * and remount. It must never be cleared, copied or rolled back.
 * After power loss advance the external incarnation without wrapping and
 * start poisoned if durability is uncertain. RAM is not a log.
 * Hold one external gate over calls and callbacks. Drain earlier requests
 * before barriers and stop admission before shutdown. busy only guards
 * synchronous reentry. Neither buffers nor callback state may alias this. */
typedef struct y35a_cache_v2_domain {
    y35a_cache_v2_target pin;
    uint64_t incarnation, generation, verified_first;
    unsigned pending, mode, busy, dirty, poisoned;
    y35a_cache_v2_ops ops;
} y35a_cache_v2_domain;

static inline int y35a_cache_v2_valid_extent(const y35a_cache_v2_target *t)
{
    return t->first_lba > 0 && t->first_lba % 8 == 0 &&
           t->last_lba < Y35A_CACHE_V2_CARD_SECTORS && t->last_lba >= t->first_lba &&
           t->last_lba - t->first_lba == Y35A_CACHE_V2_SECTORS - 1;
}

static inline int y35a_cache_v2_matches(const y35a_cache_v2_gpt *copy, const y35a_cache_v2_target *pin)
{
    static const uint8_t name[72] = { 'c', 0, 'a', 0, 'c', 0, 'h', 0, 'e' };
    const y35a_cache_v2_target *t = &copy->target;
    return copy->verified == 1 && memcmp(copy->name_utf16le, name, sizeof name) == 0 &&
           t->first_lba == pin->first_lba && t->last_lba == pin->last_lba &&
           memcmp(t->disk_guid, pin->disk_guid, 16) == 0 &&
           memcmp(t->type_guid, pin->type_guid, 16) == 0 &&
           memcmp(t->partition_guid, pin->partition_guid, 16) == 0;
}

/* The only reset path, also safe from a callback. Cancel both reservations
 * and active grants. UINT64_MAX is a permanent closed tombstone. */
static inline void y35a_cache_v2_revoke(y35a_cache_v2_domain *d)
{
    if (!d) return;
    d->mode = Y35A_CACHE_V2_CLOSED;
    d->pending = 0;
    if (d->dirty) d->poisoned = 1;
    if (d->generation < UINT64_MAX) ++d->generation;
}

static inline void y35a_cache_v2_reset(y35a_cache_v2_domain *d)
{
    y35a_cache_v2_revoke(d);
}

/* Reserve one generation for verification, leaving room for its grant.
 * A new reservation supersedes any unfinished proof or previous session. */
static inline int y35a_cache_v2_begin(y35a_cache_v2_domain *d, y35a_cache_v2_proof *p)
{
    if (!d || d->busy) return Y35A_CACHE_V2_DENIED;
    y35a_cache_v2_revoke(d);
    if (!p || !d->incarnation || d->generation >= UINT64_MAX - 1) return Y35A_CACHE_V2_DENIED;
    memset(p, 0, sizeof *p);
    p->issuer = d;
    p->incarnation = d->incarnation;
    p->generation = d->generation;
    d->pending = 1;
    return Y35A_CACHE_V2_OK;
}

static inline int y35a_cache_v2_evidence(const y35a_cache_v2_target *pin,
                                         const y35a_cache_v2_proof *p)
{
    static const uint8_t zero[16] = { 0 };
    static const uint8_t original[32] = {
        0x25, 0x0c, 0x9e, 0xfd, 0xd9, 0xf3, 0x23, 0xd2, 0x7c, 0x25, 0x15, 0x07, 0x82, 0xdf, 0xfc, 0x19,
        0x9c, 0x93, 0x9b, 0xc6, 0xe8, 0xb2, 0x86, 0x9c, 0xb9, 0xb6, 0x34, 0xe7, 0x7a, 0x52, 0xe8, 0xef
    };
    if (p->media_verified != 1 || p->card_sectors != Y35A_CACHE_V2_CARD_SECTORS ||
        p->sector_bytes != Y35A_CACHE_V2_SECTOR_BYTES || p->mirrors_verified != 1 ||
        p->unique_nonoverlap != 1 || p->first_usable < 2 || p->last_usable >= p->card_sectors - 1 ||
        pin->first_lba < p->first_usable || pin->last_lba > p->last_usable ||
        !y35a_cache_v2_valid_extent(pin)) return 0;
    if (memcmp(pin->disk_guid, zero, 16) == 0 || memcmp(pin->type_guid, zero, 16) == 0 ||
        memcmp(pin->partition_guid, zero, 16) == 0 ||
        !y35a_cache_v2_matches(&p->primary, pin) || !y35a_cache_v2_matches(&p->backup, pin))
        return 0;
    return p->backup_verified == 1 && p->backup_bytes == Y35A_CACHE_V2_BYTES &&
           memcmp(p->backup_sha256, original, sizeof original) == 0 &&
           p->volume_verified == 1 && p->user_authorized <= 1 && p->rw_enabled <= 1 &&
           p->cache_enabled <= 1 && p->flush_supported <= 1;
}

/* Consume BEFORE verification, even on failure. Busy calls cannot change an
 * in-flight mount. A stale grant never authorizes I/O on a newer session. */
static inline int y35a_cache_v2_mount(y35a_cache_v2_domain *d, const y35a_cache_v2_proof *p,
                                      const y35a_cache_v2_ops *ops, y35a_cache_v2_guard *out,
                                      unsigned recovery)
{
    if (!d || d->busy) return Y35A_CACHE_V2_DENIED;
    const int fresh = d->pending == 1 && p && p->issuer == d &&
                      d->incarnation != 0 && p->incarnation == d->incarnation &&
                      p->generation != 0 && p->generation == d->generation;
    y35a_cache_v2_revoke(d);
    if (!out) return Y35A_CACHE_V2_DENIED;
    out->issuer = NULL;
    out->incarnation = 0;
    out->generation = 0;
    if (!fresh || d->generation == UINT64_MAX || !ops || !ops->transfer || !ops->now_ms ||
        !ops->transfer_ms || recovery > 1 || d->poisoned != recovery ||
        p->recovery_verified != recovery || !y35a_cache_v2_evidence(&d->pin, p))
        return Y35A_CACHE_V2_DENIED;

    unsigned mode = Y35A_CACHE_V2_RO;
    const y35a_cache_v2_ops transport = *ops;
    const uint64_t generation = d->generation;
    const uint64_t first = d->pin.first_lba;
    if (p->user_authorized && p->rw_enabled && p->cache_enabled && p->flush_supported) {
        if (!transport.cache_ready || !transport.cmd6 || !transport.wait_dat || !transport.cmd13)
            return Y35A_CACHE_V2_DENIED;
        d->busy = 1;
        const int ready = transport.cache_ready(transport.ctx);
        d->busy = 0;
        if (generation != d->generation) return Y35A_CACHE_V2_DENIED;
        if (ready == 1) mode = Y35A_CACHE_V2_RW;
    }
    d->verified_first = first;
    d->ops = transport;
    d->mode = mode;
    d->poisoned = 0;
    d->dirty = 0;
    out->issuer = d;
    out->incarnation = d->incarnation;
    out->generation = generation;
    return Y35A_CACHE_V2_OK;
}

static inline int y35a_cache_v2_init(y35a_cache_v2_domain *d, const y35a_cache_v2_proof *p,
                                     const y35a_cache_v2_ops *ops, y35a_cache_v2_guard *out)
{
    return y35a_cache_v2_mount(d, p, ops, out, 0);
}

/* Only after independent recovery, a fresh begin and a full new proof. */
static inline int y35a_cache_v2_remount(y35a_cache_v2_domain *d, const y35a_cache_v2_proof *p,
                                        const y35a_cache_v2_ops *ops, y35a_cache_v2_guard *out)
{
    return y35a_cache_v2_mount(d, p, ops, out, 1);
}

static inline int y35a_cache_v2_live(const y35a_cache_v2_domain *d, y35a_cache_v2_guard grant)
{
    return d && grant.issuer == d && d->incarnation && grant.incarnation == d->incarnation &&
           grant.generation != 0 && grant.generation != UINT64_MAX &&
           grant.generation == d->generation && !d->pending && !d->poisoned &&
           (d->mode == Y35A_CACHE_V2_RO || d->mode == Y35A_CACHE_V2_RW);
}

/* Check authority before inspecting or mutating the current mount. */
static inline int y35a_cache_v2_accept(y35a_cache_v2_domain *d, y35a_cache_v2_guard grant)
{
    if (!y35a_cache_v2_live(d, grant) || d->busy) return 0;
    if (d->pin.first_lba == d->verified_first && y35a_cache_v2_valid_extent(&d->pin)) return 1;
    y35a_cache_v2_revoke(d);
    return 0;
}

/* Check revocation on both sides of each status callback. */
static inline int y35a_cache_v2_writable(y35a_cache_v2_domain *d, y35a_cache_v2_guard grant)
{
    return y35a_cache_v2_live(d, grant) && d->mode == Y35A_CACHE_V2_RW &&
           d->ops.cache_ready(d->ops.ctx) == 1 && y35a_cache_v2_live(d, grant);
}

static inline int y35a_cache_v2_check_step(y35a_cache_v2_domain *d, y35a_cache_v2_guard grant,
                                           uint64_t *last, uint64_t deadline, int success, int require_cache)
{
    if (!y35a_cache_v2_live(d, grant)) return Y35A_CACHE_V2_IO;
    const uint64_t now = d->ops.now_ms(d->ops.ctx);
    if (now < *last || now >= deadline) return Y35A_CACHE_V2_TIMEOUT;
    *last = now;
    if (success != 1 || !y35a_cache_v2_live(d, grant)) return Y35A_CACHE_V2_IO;
    if (require_cache && !y35a_cache_v2_writable(d, grant)) return Y35A_CACHE_V2_IO;
    return Y35A_CACHE_V2_OK;
}

/* One command per request. LBA is an integral sector index. Reject the
 * entire invalid request before narrowing or calling the transport. The
 * caller must check the original byte offset before converting it to LBA. */
static inline int y35a_cache_v2_io(y35a_cache_v2_domain *d, y35a_cache_v2_guard grant,
                                   unsigned space, unsigned op, uint64_t lba, uint64_t nblocks,
                                   void *data, size_t bytes)
{
    if (!y35a_cache_v2_accept(d, grant) || !data ||
        (op != Y35A_CACHE_V2_READ && op != Y35A_CACHE_V2_WRITE) ||
        (op == Y35A_CACHE_V2_WRITE && d->mode != Y35A_CACHE_V2_RW))
        return Y35A_CACHE_V2_DENIED;
    const uint64_t first = d->verified_first;
    if (space == Y35A_CACHE_V2_ABSOLUTE) {
        if (lba < first) return Y35A_CACHE_V2_RANGE;
        lba -= first;
    } else if (space != Y35A_CACHE_V2_RELATIVE) return Y35A_CACHE_V2_DENIED;
    if (lba >= Y35A_CACHE_V2_SECTORS || !nblocks || nblocks > Y35A_CACHE_V2_SECTORS - lba ||
        nblocks > Y35A_CACHE_V2_MAX_BLOCKS || bytes != nblocks * Y35A_CACHE_V2_SECTOR_BYTES)
        return Y35A_CACHE_V2_RANGE;
    const uintptr_t addr = (uintptr_t)data;
    const uintptr_t state = (uintptr_t)d;
    if (addr % Y35A_CACHE_V2_SECTOR_BYTES || bytes - 1 > UINTPTR_MAX - addr ||
        (addr <= state ? state - addr < bytes : addr - state < sizeof *d))
        return Y35A_CACHE_V2_RANGE;

    const y35a_cache_v2_ops *ops = &d->ops;
    const int write = op == Y35A_CACHE_V2_WRITE;
    d->busy = 1;
    uint64_t last = ops->now_ms(ops->ctx);
    int result = Y35A_CACHE_V2_OK;
    if (!y35a_cache_v2_live(d, grant) || (write && !y35a_cache_v2_writable(d, grant))) {
        result = Y35A_CACHE_V2_DENIED;
    } else if (last > UINT64_MAX - ops->transfer_ms) {
        result = Y35A_CACHE_V2_TIMEOUT;
    } else {
        const uint64_t deadline = last + ops->transfer_ms;
        if (write) d->dirty = 1; /* Even an error may have programmed bytes. */
        const uint64_t done = ops->transfer(ops->ctx, op, (uint32_t)(first + lba),
                                            (uint32_t)nblocks, data, deadline);
        result = y35a_cache_v2_check_step(d, grant, &last, deadline, done == bytes, write);
    }
    if (result != Y35A_CACHE_V2_OK) y35a_cache_v2_revoke(d);
    d->busy = 0;
    return result;
}

static inline int y35a_cache_v2_flush(y35a_cache_v2_domain *d, y35a_cache_v2_guard grant)
{
    if (!y35a_cache_v2_accept(d, grant)) return Y35A_CACHE_V2_DENIED;
    if (!d->dirty) return Y35A_CACHE_V2_OK;

    d->busy = 1;
    const y35a_cache_v2_ops *ops = &d->ops;
    uint64_t last = ops->now_ms(ops->ctx);
    int result = Y35A_CACHE_V2_TIMEOUT;
    if (!y35a_cache_v2_writable(d, grant)) result = Y35A_CACHE_V2_IO;
    else if (last <= UINT64_MAX - Y35A_CACHE_V2_FLUSH_MS) {
        const uint64_t deadline = last + Y35A_CACHE_V2_FLUSH_MS;
        const int sent = ops->cmd6(ops->ctx, Y35A_CACHE_V2_FLUSH_ARG, deadline);
        result = y35a_cache_v2_check_step(d, grant, &last, deadline, sent, 1);
        if (result == Y35A_CACHE_V2_OK) {
            const int released = ops->wait_dat(ops->ctx, deadline);
            result = y35a_cache_v2_check_step(d, grant, &last, deadline, released, 1);
        }
        /* A stalled clock must not turn a stuck PROGRAMMING into an infinite loop. */
        for (unsigned polls = 0; result == Y35A_CACHE_V2_OK; ++polls) {
            if (polls == Y35A_CACHE_V2_MAX_POLLS) {
                result = Y35A_CACHE_V2_TIMEOUT;
                break;
            }
            const uint32_t r1 = ops->cmd13(ops->ctx, deadline);
            const int valid = r1 == 0x900 || r1 == 0xe00;
            result = y35a_cache_v2_check_step(d, grant, &last, deadline, valid, 1);
            if (r1 != 0xe00) break;
        }
    }
    if (result == Y35A_CACHE_V2_OK) d->dirty = 0;
    else y35a_cache_v2_revoke(d); /* Keep dirty and latch poison across guard replacement. */
    d->busy = 0;
    return result;
}

static inline int y35a_cache_v2_sync(y35a_cache_v2_domain *d, y35a_cache_v2_guard grant)
{
    return y35a_cache_v2_flush(d, grant);
}

static inline int y35a_cache_v2_shutdown(y35a_cache_v2_domain *d, y35a_cache_v2_guard grant)
{
    const int result = y35a_cache_v2_flush(d, grant);
    if (result == Y35A_CACHE_V2_OK) y35a_cache_v2_revoke(d);
    return result;
}

#endif /* Y35A_CACHE_V2_BLK_GUARD_H */
