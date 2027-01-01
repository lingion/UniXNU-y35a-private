/* SPDX-License-Identifier: BSD-2-Clause */
/* Offline specification only. No kernel binding and no physical MMIO backend.
 * DTB10: e96ad47, /soc/sdhci@07864000, lines 5467-5501.
 * Register layout: Linux v6.12 (06090c9b), drivers/mmc/host/sdhci.h.
 * layout_verified describes source definitions; verified=0 means no SDCC2
 * silicon observation. A raw snapshot never promotes verified to 1.
 * The caller must separately attest identity, safe mapping, clocks and access;
 * this core neither establishes nor changes any of those conditions.
 * The read callback must perform only the exact-width read requested, report
 * bus faults as errors, and never write/ack/clear/reset/power-cycle anything.
 */
#ifndef Y35A_SDCC2_DTB10_RO_SPEC_V1_H
#define Y35A_SDCC2_DTB10_RO_SPEC_V1_H

#include <stddef.h>
#include <stdint.h>
#include <string.h>

#ifdef __cplusplus
extern "C" {
#endif

#define Y35A_SDCC2_HC_BASE UINT64_C(0x07864900)
#define Y35A_SDCC2_HC_SIZE UINT64_C(0x11c)
#define Y35A_SDCC2_CORE_BASE UINT64_C(0x07864000)
#define Y35A_SDCC2_CORE_SIZE UINT64_C(0x800)
#define Y35A_SDCC2_DT_VERIFIED 1u
#define Y35A_SDCC2_SILICON_VERIFIED 0u
#define Y35A_SDCC2_MMIO_WRITES 0u
#define Y35A_SDCC2_CARD_WRITES 0u
#define Y35A_SDCC2_POWER_SWITCHES 0u
#define Y35A_SDCC2_BOOTARGS_MAX 256u
#define Y35A_SDCC2_REGISTER_COUNT 6u

enum y35a_sdcc2_space { Y35A_SDCC2_HC = 0, Y35A_SDCC2_CORE = 1 };
enum y35a_sdcc2_result {
    Y35A_SDCC2_OK = 0,
    Y35A_SDCC2_CLOSED = 1,
    Y35A_SDCC2_NOT_READY = 2,
    Y35A_SDCC2_BAD_ARGUMENT = -1,
    Y35A_SDCC2_OUT_OF_RANGE = -2,
    Y35A_SDCC2_NOT_WHITELISTED = -3,
    Y35A_SDCC2_READ_ERROR = -4
};
enum y35a_sdcc2_register_id {
    Y35A_SDCC2_HOST_VERSION = 0,
    Y35A_SDCC2_CAPABILITIES = 1,
    Y35A_SDCC2_CAPABILITIES_1 = 2,
    Y35A_SDCC2_PRESENT_STATE = 3,
    Y35A_SDCC2_POWER_CONTROL = 4,
    Y35A_SDCC2_CLOCK_CONTROL = 5
};

typedef struct {
    uint32_t offset;
    uint8_t width;
    uint8_t layout_verified;
    uint8_t verified;
    const char *name;
} y35a_sdcc2_register;

/* Invariant: identity/capabilities first, state next; exactly one read each.
 * POWER_CONTROL is an 8-bit read, CLOCK_CONTROL a 16-bit read. In particular,
 * do not widen CLOCK_CONTROL across TIMEOUT_CONTROL/SOFTWARE_RESET.
 * HOST_VERSION is at +0xfe; +0xfc contains SLOT_INT_STATUS, not the version.
 */
static inline const y35a_sdcc2_register *y35a_sdcc2_register_at(size_t index)
{
    static const y35a_sdcc2_register regs[Y35A_SDCC2_REGISTER_COUNT] = {
        { 0xfeu, 2u, 1u, 0u, "HOST_VERSION" },
        { 0x40u, 4u, 1u, 0u, "CAPABILITIES" },
        { 0x44u, 4u, 1u, 0u, "CAPABILITIES_1" },
        { 0x24u, 4u, 1u, 0u, "PRESENT_STATE" },
        { 0x29u, 1u, 1u, 0u, "POWER_CONTROL" },
        { 0x2cu, 2u, 1u, 0u, "CLOCK_CONTROL" }
    };
    return index < Y35A_SDCC2_REGISTER_COUNT ? &regs[index] : NULL;
}

/* No write, GPIO, regulator, clock-control, IRQ-ack or card-command callback
 * exists. ctx and callback are caller-owned; no default callback is supplied.
 */
typedef int (*y35a_sdcc2_read_fn)(void *ctx, uint64_t physical_address,
                                uint32_t width, uint32_t *value);
typedef struct {
    const char *bootargs;
    size_t bootargs_capacity; /* includes the terminating NUL, at most 256 */
    unsigned dtb_identity_attested;
    unsigned hc_access_attested; /* read-safe mapping/clock/fault handling */
    y35a_sdcc2_read_fn read;
    void *ctx;
} y35a_sdcc2_ro_config;

typedef struct {
    uint32_t raw[Y35A_SDCC2_REGISTER_COUNT];
    uint32_t valid_mask;
    uint32_t reads_attempted;
    uint32_t reads_ok;
    uint32_t failed_index;
    uint32_t mmio_writes;
    uint32_t card_writes;
    uint32_t power_switches;
    uint32_t verified;
    int status;
} y35a_sdcc2_ro_snapshot;

/* Pure bounded parser. Exactly one literal y35a_sdcc2_ro=1 enables reads.
 * Missing/duplicate/malformed values, non-printable bytes, or no bounded NUL
 * fail closed. No strlen on caller data and no prefix/substring matching.
 */
static inline int y35a_sdcc2_requested(const char *args, size_t capacity)
{
    static const char key[] = "y35a_sdcc2_ro";
    const size_t key_len = sizeof(key) - 1u;
    size_t end = 0u, pos = 0u;
    unsigned seen = 0u;
    int enabled = 0;
    if (args == NULL || capacity == 0u || capacity > Y35A_SDCC2_BOOTARGS_MAX)
        return 0;
    while (end < capacity && args[end] != '\0') {
        const unsigned char ch = (unsigned char)args[end];
        if (ch < 32u || ch > 126u) return 0;
        ++end;
    }
    if (end == capacity) return 0;
    while (pos < end) {
        size_t first, len;
        while (pos < end && args[pos] == ' ') ++pos;
        first = pos;
        while (pos < end && args[pos] != ' ') ++pos;
        len = pos - first;
        if (len >= key_len && memcmp(args + first, key, key_len) == 0 &&
            (len == key_len || args[first + key_len] == '=')) {
            ++seen;
            if (seen != 1u) return 0;
            enabled = len == key_len + 2u &&
                      args[first + key_len] == '=' &&
                      args[first + key_len + 1u] == '1';
        }
    }
    return seen == 1u && enabled;
}

static inline int y35a_sdcc2_preflight(const y35a_sdcc2_ro_config *cfg)
{
    if (cfg == NULL) return Y35A_SDCC2_BAD_ARGUMENT;
    if (!y35a_sdcc2_requested(cfg->bootargs, cfg->bootargs_capacity))
        return Y35A_SDCC2_CLOSED;
    if (cfg->dtb_identity_attested != 1u || cfg->hc_access_attested != 1u)
        return Y35A_SDCC2_NOT_READY;
    return cfg->read == NULL ? Y35A_SDCC2_BAD_ARGUMENT : Y35A_SDCC2_OK;
}

static inline int y35a_sdcc2_read_register(const y35a_sdcc2_ro_config *cfg,
                                         int space, uint64_t offset,
                                         uint32_t width, uint32_t *out)
{
    uint64_t size;
    uint32_t value = 0u;
    size_t i;
    int rc;
    if (out == NULL) return Y35A_SDCC2_BAD_ARGUMENT;
    *out = 0u;
    rc = y35a_sdcc2_preflight(cfg);
    if (rc != Y35A_SDCC2_OK) return rc;
    if (space != Y35A_SDCC2_HC && space != Y35A_SDCC2_CORE)
        return Y35A_SDCC2_BAD_ARGUMENT;
    if (width != 1u && width != 2u && width != 4u)
        return Y35A_SDCC2_BAD_ARGUMENT;
    size = space == Y35A_SDCC2_HC ? Y35A_SDCC2_HC_SIZE : Y35A_SDCC2_CORE_SIZE;
    /* Subtraction only after the range check prevents unsigned wraparound. */
    if (offset >= size || (uint64_t)width > size - offset)
        return Y35A_SDCC2_OUT_OF_RANGE;
    if (offset % width != 0u) return Y35A_SDCC2_NOT_WHITELISTED;
    /* No core register is in this minimal whitelist, even within its window. */
    if (space != Y35A_SDCC2_HC) return Y35A_SDCC2_NOT_WHITELISTED;
    for (i = 0u; i < Y35A_SDCC2_REGISTER_COUNT; ++i) {
        const y35a_sdcc2_register *reg = y35a_sdcc2_register_at(i);
        if (offset != reg->offset || width != reg->width) continue;
        if (cfg->read(cfg->ctx, Y35A_SDCC2_HC_BASE + offset, width, &value) != 0)
            return Y35A_SDCC2_READ_ERROR;
        if ((width == 1u && value > 0xffu) || (width == 2u && value > 0xffffu))
            return Y35A_SDCC2_READ_ERROR;
        *out = value;
        return Y35A_SDCC2_OK;
    }
    return Y35A_SDCC2_NOT_WHITELISTED;
}

/* A single bounded snapshot; stop on the first read error, with a validity
 * mask. No retry, fallback address, bus activation or card-presence claim.
 */
static inline int y35a_sdcc2_probe(const y35a_sdcc2_ro_config *cfg,
                                 y35a_sdcc2_ro_snapshot *out)
{
    size_t i;
    int rc;
    if (out == NULL) return Y35A_SDCC2_BAD_ARGUMENT;
    memset(out, 0, sizeof(*out));
    out->failed_index = UINT32_MAX;
    rc = y35a_sdcc2_preflight(cfg);
    out->status = rc;
    if (rc != Y35A_SDCC2_OK) return rc;
    for (i = 0u; i < Y35A_SDCC2_REGISTER_COUNT; ++i) {
        const y35a_sdcc2_register *reg = y35a_sdcc2_register_at(i);
        rc = y35a_sdcc2_read_register(cfg, Y35A_SDCC2_HC, reg->offset,
                                     reg->width, &out->raw[i]);
        if (rc == Y35A_SDCC2_OK || rc == Y35A_SDCC2_READ_ERROR)
            ++out->reads_attempted;
        if (rc != Y35A_SDCC2_OK) {
            out->failed_index = (uint32_t)i;
            out->status = rc;
            return rc;
        }
        out->valid_mask |= (uint32_t)1u << i;
        ++out->reads_ok;
    }
    return out->status;
}

#ifdef __cplusplus
}
#endif
#endif
