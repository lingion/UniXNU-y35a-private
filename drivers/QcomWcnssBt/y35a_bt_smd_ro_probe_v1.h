/*
 * y35a_bt_smd_ro_probe_v1.h
 *
 * Executable read-only probe skeleton for the WCN3620 (MSM8916) Bluetooth
 * SMD channels on PD1502 (vivo Y35A). This file is the missing "real code"
 * behind the comments and contracts of v143-aws-bt-smd-integration and
 * v143-aws-fast-bt-contract-harness: a default-closed boot-arg gate, a
 * read-only memory snapshot window, SMD 20-byte channel header validation
 * and fail-closed rejection of null pointers, out-of-range reads and
 * uncalibrated addresses.
 *
 * Hard properties, by construction:
 *   - 0 MMIO, 0 SMD write, 0 doorbell ring, 0 firmware load, 0 device I/O.
 *     Every input buffer is a const pointer to caller-owned memory; there
 *     is no volatile, no __asm__, no barrier and no register write helper.
 *   - 0 heap allocation: no malloc / calloc / realloc / free / new /
 *     alloca anywhere.
 *   - No hardware register address, channel offset or base address is
 *     defined in this file. The base address and the two channel offsets
 *     are injected by the caller through y35a_bt_smd_ro_calibration_t and
 *     are only ever used when cal->verified is exactly 1 (a caller-asserted
 *     "this base and these offsets were verified on the device"). An
 *     unverified, zero-based or overflowing calibration is refused.
 *   - The gate is closed unless the boot-arg token "y35a_bt_smd_ro=1"
 *     appears exactly once in the caller-supplied command line, spelled
 *     exactly like that (no sign, no leading zero, no trailing character,
 *     no duplicate key, no "y35a_bt_smd_ro" without a value). Every other
 *     spelling keeps the gate closed.
 *   - Compiles as C11 and as C++17 with -Wall -Wextra -Werror
 *     -pedantic-errors.
 *   - Includes only <stddef.h>, <stdint.h> and <string.h> (string.h for
 *     memcmp/memset only, in the C11 7.1.2p6 freestanding set).
 *   - Error code range -3100 .. -3199. Adjacent ranges already in use:
 *     drivers/QcomWcnssBt/QcomWcnssBtStage3Core.h owns -2900..-2909,
 *     drivers/QcomWcnssBt/y35a_bt_hci_smd_stage3_v1.h owns -2700..-2799,
 *     drivers/QcomWcnssWifi/y35a_wcnss_smd_dxe_core_v1.h owns -2501..-2599.
 *
 * UNVERIFIED_ON_PD1502 (carried over unchanged, none is invented here):
 *   - Which HCI packet kind travels over APPS_RIVA_BT_ACL and which over
 *     APPS_RIVA_BT_CMD. This probe never infers a role from a packet type;
 *     the role is always an explicit caller argument.
 *   - Whether "ACL before CMD" is a hardware, firmware or driver-order
 *     requirement. This probe performs no state transition and enforces
 *     no ordering; it only reads.
 *   - The SMD 20-byte header field order, the meaning of type / ctx /
 *     owner and the doorbell / WCNSS_CTRL handshake mechanics. Only the
 *     header size (20), the payload ceiling (0xFFFF), the single known
 *     flag bit (bit 0) and the all-zero reserved bytes are enforced, and
 *     those four rules are the ones already recorded in
 *     drivers/QcomWcnssWifi/y35a_wcnss_smd_dxe_core_v1.h.
 *   - The real base address and channel offsets of the BT SMD edge on
 *     PD1502. They are never defined here; a caller must inject them and
 *     set verified = 1 only after a real read-only confirmation.
 */
#ifndef Y35A_BT_SMD_RO_PROBE_V1_H
#define Y35A_BT_SMD_RO_PROBE_V1_H

#include <stddef.h>
#include <stdint.h>
#include <string.h>

#ifdef __cplusplus
extern "C" {
#endif

#if defined(__GNUC__) || defined(__clang__)
#define Y35A_BT_SMD_RO_INLINE static inline __attribute__((unused))
#else
#define Y35A_BT_SMD_RO_INLINE static inline
#endif

#if defined(__cplusplus)
#define Y35A_BT_SMD_RO_STATIC_ASSERT(cond, msg) static_assert(cond, msg)
#else
#define Y35A_BT_SMD_RO_STATIC_ASSERT(cond, msg) _Static_assert(cond, msg)
#endif

/* ====================================================================== */
/* Error codes: this probe owns -3100 .. -3199                            */
/* ====================================================================== */

/* The only success value. It means "every read-only check passed and the
 * returned bytes were already in the caller's snapshot", never "the
 * channel is usable" and never "go ahead and transmit". */
#define Y35A_BT_SMD_RO_OK ((int)0)
#define Y35A_BT_SMD_RO_ERR_NULL ((int)-3100)
#define Y35A_BT_SMD_RO_ERR_ARG ((int)-3101)
#define Y35A_BT_SMD_RO_ERR_GATE_CLOSED ((int)-3102)
#define Y35A_BT_SMD_RO_ERR_UNVERIFIED ((int)-3103)
#define Y35A_BT_SMD_RO_ERR_CALIB ((int)-3104)
#define Y35A_BT_SMD_RO_ERR_RANGE ((int)-3105)
#define Y35A_BT_SMD_RO_ERR_TRUNC ((int)-3106)
#define Y35A_BT_SMD_RO_ERR_HDR ((int)-3107)

/* ====================================================================== */
/* Boot-arg gate: "y35a_bt_smd_ro=1" only, default closed                 */
/* ====================================================================== */

/* The key is value-identical to QcomWcnssBtStage3Core.h's kBootArg. */
#define Y35A_BT_SMD_RO_BOOT_ARG "y35a_bt_smd_ro"
#define Y35A_BT_SMD_RO_KEY_LEN ((size_t)14u)
Y35A_BT_SMD_RO_STATIC_ASSERT(sizeof(Y35A_BT_SMD_RO_BOOT_ARG) - 1u == Y35A_BT_SMD_RO_KEY_LEN,
                             "boot-arg key length must match the literal");

typedef struct {
    unsigned open;      /* 1 only for a single exact "y35a_bt_smd_ro=1" */
    unsigned present;   /* 1 when the key appeared at least once */
    unsigned count;     /* number of key occurrences in the command line */
    unsigned value;     /* 1 only when the value was exactly "1" */
    unsigned malformed; /* 1 when an occurrence had a missing or bad value */
} y35a_bt_smd_ro_gate_t;

/* A command-line token is a maximal run of non-whitespace characters. */
Y35A_BT_SMD_RO_INLINE int y35a_bt_smd_ro_is_ws(char c)
{
    return c == ' ' || c == '\t' || c == '\n' || c == '\r' || c == '\v' || c == '\f';
}

/*
 * Parses the gate out of a NUL-terminated command line. The gate opens
 * only when the exact token "y35a_bt_smd_ro=1" appears exactly once.
 * Rejected spellings, all leaving the gate closed: the bare key without
 * "=", any value other than the single character '1' ("0", "2", "01",
 * "+1", "0x1", "1x", "1=1", "" ), the key as a prefix of a longer token
 * ("y35a_bt_smd_ro_extra=1"), and a duplicate key even when both copies
 * are "=1". On a NULL cmdline the gate is left closed and ERR_NULL is
 * returned; on a NULL out pointer ERR_NULL is returned.
 */
Y35A_BT_SMD_RO_INLINE int y35a_bt_smd_ro_parse_gate(const char *cmdline,
                                                    y35a_bt_smd_ro_gate_t *out)
{
    size_t i;
    unsigned opens;

    if (out == NULL)
        return Y35A_BT_SMD_RO_ERR_NULL;
    memset(out, 0, sizeof(*out));
    if (cmdline == NULL)
        return Y35A_BT_SMD_RO_ERR_NULL;

    i = (size_t)0;
    opens = 0u;
    while (cmdline[i] != '\0') {
        size_t start;
        size_t len;
        size_t k;
        int key_ok;

        while (y35a_bt_smd_ro_is_ws(cmdline[i]))
            i++;
        if (cmdline[i] == '\0')
            break;
        start = i;
        while (cmdline[i] != '\0' && !y35a_bt_smd_ro_is_ws(cmdline[i]))
            i++;
        len = i - start;

        key_ok = 1;
        if (len < Y35A_BT_SMD_RO_KEY_LEN) {
            key_ok = 0;
        } else {
            for (k = (size_t)0; k < Y35A_BT_SMD_RO_KEY_LEN; ++k) {
                if (cmdline[start + k] != Y35A_BT_SMD_RO_BOOT_ARG[k]) {
                    key_ok = 0;
                    break;
                }
            }
        }
        if (!key_ok)
            continue;
        if (len == Y35A_BT_SMD_RO_KEY_LEN) {
            out->present = 1u;
            out->count += 1u;
            out->malformed = 1u;
            continue;
        }
        if (cmdline[start + Y35A_BT_SMD_RO_KEY_LEN] != '=')
            continue;
        out->present = 1u;
        out->count += 1u;
        {
            size_t vstart = start + Y35A_BT_SMD_RO_KEY_LEN + 1u;
            size_t vlen = len - Y35A_BT_SMD_RO_KEY_LEN - 1u;
            if (vlen == 1u && cmdline[vstart] == '1') {
                out->value = 1u;
                opens += 1u;
            } else {
                out->malformed = 1u;
            }
        }
    }
    if (out->count == 1u && opens == 1u && out->malformed == 0u)
        out->open = 1u;
    return Y35A_BT_SMD_RO_OK;
}

/* A NULL gate is treated as closed. */
Y35A_BT_SMD_RO_INLINE int y35a_bt_smd_ro_gate_is_open(const y35a_bt_smd_ro_gate_t *gate)
{
    if (gate == NULL)
        return 0;
    return gate->open == 1u && gate->present == 1u && gate->count == 1u &&
           gate->value == 1u && gate->malformed == 0u;
}

/* ====================================================================== */
/* Named SMD channel roles (names only; no offsets, no addresses here)    */
/* ====================================================================== */

#define Y35A_BT_SMD_RO_ROLE_ACL ((int)0)
#define Y35A_BT_SMD_RO_ROLE_CMD ((int)1)
#define Y35A_BT_SMD_RO_ROLE_COUNT ((int)2)
Y35A_BT_SMD_RO_STATIC_ASSERT(Y35A_BT_SMD_RO_ROLE_COUNT == 2,
                             "the BT SMD edge has exactly two named channels");

#define Y35A_BT_SMD_RO_ACL_PORT "APPS_RIVA_BT_ACL"
#define Y35A_BT_SMD_RO_CMD_PORT "APPS_RIVA_BT_CMD"

/* ====================================================================== */
/* Caller-injected calibration and read-only memory snapshot              */
/* ====================================================================== */

/*
 * base, acl_offset and cmd_offset are injected by the caller. This file
 * defines no default for any of them: a zero base is refused, and the
 * whole struct is refused unless verified is exactly 1. Setting verified
 * is the caller's statement that the base and offsets were confirmed by a
 * real read-only probe on the device; this header can never assert it.
 */
typedef struct {
    uint64_t base;
    uint32_t acl_offset;
    uint32_t cmd_offset;
    unsigned verified;
} y35a_bt_smd_ro_calibration_t;

/*
 * A window of caller-owned, read-only memory that stands in for device
 * memory in offline tests. bytes[0] corresponds to address origin. The
 * pointer is const: this header has no write path into it.
 */
typedef struct {
    const uint8_t *bytes;
    size_t length;
    uint64_t origin;
} y35a_bt_smd_ro_snapshot_t;

/* Resolves the channel address as base + injected offset, with the
 * calibration verified and the addition overflow-checked. *out is written
 * only on OK. */
Y35A_BT_SMD_RO_INLINE int y35a_bt_smd_ro_channel_address(const y35a_bt_smd_ro_calibration_t *cal,
                                                         int role,
                                                         uint64_t *out)
{
    uint64_t off;

    if (cal == NULL || out == NULL)
        return Y35A_BT_SMD_RO_ERR_NULL;
    if (cal->verified != 1u)
        return Y35A_BT_SMD_RO_ERR_UNVERIFIED;
    if (cal->base == (uint64_t)0u)
        return Y35A_BT_SMD_RO_ERR_CALIB;
    if (role == Y35A_BT_SMD_RO_ROLE_ACL) {
        off = (uint64_t)cal->acl_offset;
    } else if (role == Y35A_BT_SMD_RO_ROLE_CMD) {
        off = (uint64_t)cal->cmd_offset;
    } else {
        return Y35A_BT_SMD_RO_ERR_ARG;
    }
    if (off > (uint64_t)UINT64_MAX - cal->base)
        return Y35A_BT_SMD_RO_ERR_RANGE;
    *out = cal->base + off;
    return Y35A_BT_SMD_RO_OK;
}

/* True only when [addr, addr + len) lies inside the snapshot window. The
 * arithmetic is overflow-safe and rejects a NULL or empty snapshot. */
Y35A_BT_SMD_RO_INLINE int y35a_bt_smd_ro_snapshot_contains(const y35a_bt_smd_ro_snapshot_t *snap,
                                                           uint64_t addr,
                                                           size_t len)
{
    uint64_t delta;

    if (snap == NULL)
        return 0;
    if (snap->bytes == NULL || snap->length == (size_t)0u)
        return 0;
    if (addr < snap->origin)
        return 0;
    delta = addr - snap->origin;
    if (delta > (uint64_t)snap->length)
        return 0;
    /* Fail closed on a window that would run past the top of the address
     * space: such a read is not representable and is refused outright. */
    if ((uint64_t)len > (uint64_t)UINT64_MAX - addr)
        return 0;
    if ((uint64_t)len > (uint64_t)snap->length - delta)
        return 0;
    return 1;
}

/* ====================================================================== */
/* SMD 20-byte channel header, read-only decode and validation            */
/* Value-identical to y35a_wcnss_smd_dxe_core_v1.h (commit 42d4b725).      */
/* ====================================================================== */

#define Y35A_BT_SMD_RO_HDR_LEN ((size_t)20u)
#define Y35A_BT_SMD_RO_HDR_OFF_LEN ((size_t)0u)
#define Y35A_BT_SMD_RO_HDR_OFF_TYPE ((size_t)4u)
#define Y35A_BT_SMD_RO_HDR_OFF_CTX ((size_t)8u)
#define Y35A_BT_SMD_RO_HDR_OFF_FLAGS ((size_t)12u)
#define Y35A_BT_SMD_RO_HDR_OFF_OWNER ((size_t)13u)
#define Y35A_BT_SMD_RO_HDR_OFF_RESERVED ((size_t)14u)
#define Y35A_BT_SMD_RO_HDR_RESERVED_LEN ((size_t)6u)
#define Y35A_BT_SMD_RO_MAX_PAYLOAD ((uint32_t)0xFFFFu)
#define Y35A_BT_SMD_RO_FLAGS_KNOWN ((uint8_t)1u)

typedef struct {
    uint32_t len;
    uint32_t type;
    uint32_t ctx;
    uint8_t pkt_type;
    uint8_t owner;
    uint8_t reserved[6];
} y35a_bt_smd_ro_hdr_t;

Y35A_BT_SMD_RO_INLINE uint32_t y35a_bt_smd_ro_rd32le(const uint8_t *p)
{
    return ((uint32_t)p[0]) | ((uint32_t)p[1] << 8) | ((uint32_t)p[2] << 16) |
           ((uint32_t)p[3] << 24);
}

/*
 * Decodes and validates one SMD header from a caller-owned read-only
 * buffer. Rejections, in order: NULL in or out (ERR_NULL); fewer than 20
 * bytes available (ERR_TRUNC); payload length above 0xFFFF (ERR_HDR);
 * unknown flag bits outside bit 0 (ERR_HDR); any nonzero reserved byte
 * (ERR_HDR); a payload length larger than the bytes actually available
 * after the header (ERR_TRUNC). *out is written only on OK.
 */
Y35A_BT_SMD_RO_INLINE int y35a_bt_smd_ro_hdr_decode(const uint8_t *in,
                                                    size_t buf_len,
                                                    y35a_bt_smd_ro_hdr_t *out)
{
    y35a_bt_smd_ro_hdr_t h;
    size_t i;

    if (in == NULL || out == NULL)
        return Y35A_BT_SMD_RO_ERR_NULL;
    if (buf_len < Y35A_BT_SMD_RO_HDR_LEN)
        return Y35A_BT_SMD_RO_ERR_TRUNC;

    h.len = y35a_bt_smd_ro_rd32le(in + Y35A_BT_SMD_RO_HDR_OFF_LEN);
    h.type = y35a_bt_smd_ro_rd32le(in + Y35A_BT_SMD_RO_HDR_OFF_TYPE);
    h.ctx = y35a_bt_smd_ro_rd32le(in + Y35A_BT_SMD_RO_HDR_OFF_CTX);
    h.pkt_type = in[Y35A_BT_SMD_RO_HDR_OFF_FLAGS];
    h.owner = in[Y35A_BT_SMD_RO_HDR_OFF_OWNER];
    for (i = (size_t)0; i < Y35A_BT_SMD_RO_HDR_RESERVED_LEN; ++i)
        h.reserved[i] = in[Y35A_BT_SMD_RO_HDR_OFF_RESERVED + i];

    if (h.len > Y35A_BT_SMD_RO_MAX_PAYLOAD)
        return Y35A_BT_SMD_RO_ERR_HDR;
    if ((h.pkt_type & (uint8_t)(~Y35A_BT_SMD_RO_FLAGS_KNOWN)) != 0u)
        return Y35A_BT_SMD_RO_ERR_HDR;
    for (i = (size_t)0; i < Y35A_BT_SMD_RO_HDR_RESERVED_LEN; ++i) {
        if (h.reserved[i] != 0u)
            return Y35A_BT_SMD_RO_ERR_HDR;
    }
    if ((uint64_t)h.len > (uint64_t)(buf_len - Y35A_BT_SMD_RO_HDR_LEN))
        return Y35A_BT_SMD_RO_ERR_TRUNC;

    *out = h;
    return Y35A_BT_SMD_RO_OK;
}

/* ====================================================================== */
/* Read-only probe result and entry points                                */
/* ====================================================================== */

/*
 * Fixed-size, hardware-free result. Every field is zero unless the
 * corresponding check passed, so a rejected call never leaks a
 * half-filled address or header to the caller.
 */
typedef struct {
    int rc;
    unsigned gate_open;
    unsigned calibration_verified;
    int role;
    uint64_t channel_addr;
    y35a_bt_smd_ro_hdr_t hdr;
} y35a_bt_smd_ro_probe_result_t;

/*
 * The single read-only probe. Check order, fixed:
 *   out == NULL                      -> ERR_NULL
 *   snap/cal/gate == NULL            -> ERR_NULL
 *   gate not open                    -> ERR_GATE_CLOSED
 *   cal->verified != 1               -> ERR_UNVERIFIED
 *   unknown role                     -> ERR_ARG
 *   base == 0 / address overflow     -> ERR_CALIB / ERR_RANGE
 *   header window outside snapshot   -> ERR_RANGE
 *   short window / bad header        -> ERR_TRUNC / ERR_HDR
 *   otherwise                        -> OK
 * *out is zeroed first on every path, including every rejection. Nothing
 * here writes to the snapshot, to the calibration, to the gate or to any
 * device register; the only bytes read are the caller's const snapshot.
 */
Y35A_BT_SMD_RO_INLINE int y35a_bt_smd_ro_probe(const y35a_bt_smd_ro_snapshot_t *snap,
                                               const y35a_bt_smd_ro_calibration_t *cal,
                                               const y35a_bt_smd_ro_gate_t *gate,
                                               int role,
                                               y35a_bt_smd_ro_probe_result_t *out)
{
    uint64_t addr;
    int rc;

    if (out == NULL)
        return Y35A_BT_SMD_RO_ERR_NULL;
    memset(out, 0, sizeof(*out));
    if (snap == NULL || cal == NULL || gate == NULL) {
        out->rc = Y35A_BT_SMD_RO_ERR_NULL;
        return out->rc;
    }
    if (!y35a_bt_smd_ro_gate_is_open(gate)) {
        out->rc = Y35A_BT_SMD_RO_ERR_GATE_CLOSED;
        return out->rc;
    }
    out->gate_open = 1u;
    if (cal->verified != 1u) {
        out->rc = Y35A_BT_SMD_RO_ERR_UNVERIFIED;
        return out->rc;
    }
    out->calibration_verified = 1u;
    if (role != Y35A_BT_SMD_RO_ROLE_ACL && role != Y35A_BT_SMD_RO_ROLE_CMD) {
        out->rc = Y35A_BT_SMD_RO_ERR_ARG;
        return out->rc;
    }
    out->role = role;

    rc = y35a_bt_smd_ro_channel_address(cal, role, &addr);
    if (rc != Y35A_BT_SMD_RO_OK) {
        out->rc = rc;
        return out->rc;
    }
    if (!y35a_bt_smd_ro_snapshot_contains(snap, addr, Y35A_BT_SMD_RO_HDR_LEN)) {
        out->rc = Y35A_BT_SMD_RO_ERR_RANGE;
        return out->rc;
    }
    out->channel_addr = addr;
    {
        size_t delta = (size_t)(addr - snap->origin);
        rc = y35a_bt_smd_ro_hdr_decode(snap->bytes + delta, snap->length - delta, &out->hdr);
        if (rc != Y35A_BT_SMD_RO_OK) {
            memset(&out->hdr, 0, sizeof(out->hdr));
            out->rc = rc;
            return out->rc;
        }
    }
    out->rc = Y35A_BT_SMD_RO_OK;
    return out->rc;
}

/* Convenience: parse the raw command line, then run the same probe. The
 * result is identical to y35a_bt_smd_ro_probe() with the parsed gate, and
 * a NULL or malformed command line leaves the gate closed. */
Y35A_BT_SMD_RO_INLINE int y35a_bt_smd_ro_probe_cmdline(const char *cmdline,
                                                       const y35a_bt_smd_ro_snapshot_t *snap,
                                                       const y35a_bt_smd_ro_calibration_t *cal,
                                                       int role,
                                                       y35a_bt_smd_ro_probe_result_t *out)
{
    y35a_bt_smd_ro_gate_t gate;

    if (out == NULL)
        return Y35A_BT_SMD_RO_ERR_NULL;
    if (y35a_bt_smd_ro_parse_gate(cmdline, &gate) != Y35A_BT_SMD_RO_OK) {
        memset(out, 0, sizeof(*out));
        out->rc = Y35A_BT_SMD_RO_ERR_NULL;
        return out->rc;
    }
    return y35a_bt_smd_ro_probe(snap, cal, &gate, role, out);
}

#ifdef __cplusplus
}
#endif

#endif /* Y35A_BT_SMD_RO_PROBE_V1_H */
