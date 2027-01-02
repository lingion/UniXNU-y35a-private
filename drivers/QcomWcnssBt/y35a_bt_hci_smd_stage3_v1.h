/* SPDX-License-Identifier: BSD-2-Clause-Patent
 *
 * y35a_bt_hci_smd_stage3_v1.h
 *
 * Stage-3: WCN3620 (MSM8916) Bluetooth HCI-over-SMD transport binding and
 * default fail-closed gate, for PD1502 (vivo Y35A). Pure offline, read-only
 * design: this file issues no MMIO access, no SMD write, no doorbell ring,
 * no firmware load and no device I/O of any kind.
 *
 * This header binds, without re-deriving or contradicting, two already
 * independently specified pieces:
 *
 *   1. The channel-agnostic HCI H4 packet-type byte and per-kind header
 *      sizes in y35a_wcn3620_bt_hci_core_v1.h (same directory tree,
 *      m7-v115-prep/y35a_wcn3620_bt_hci_core_v1.h). Redefined here by
 *      value (not by #include, to keep this file self-contained) as
 *      Y35A_BT_STAGE3_PKT_*; the four byte values and four header
 *      lengths are copied unchanged.
 *   2. The channel-agnostic SMD channel state machine (CLOSED / OPENING /
 *      OPENED / CLOSING / RESET) in the read-only repository header
 *      drivers/QcomWcnssWifi/y35a_wcnss_smd_dxe_core_v1.h, read with
 *      `git -C /Users/lingion_k/unixnu-ci-package-worktree show
 *      42d4b725:drivers/QcomWcnssWifi/y35a_wcnss_smd_dxe_core_v1.h`
 *      (commit 42d4b725, lines 223-238 for the state/event enums, lines
 *      338-381 for the transition table). The five states, six events
 *      and every (state, event) transition below are value-identical to
 *      that verified, unmodified repository file.
 *
 * to the two named WCN3620 Bluetooth SMD-TTY ports. Their identities are
 * NOT re-read from the DTB by this file; they are carried over unchanged,
 * by value, from two already-confirmed sources:
 *
 *   - drivers/QcomWcnssWifi/y35a_wcnss_dtb10_ro_spec_v1.h (read-only repo,
 *     commit 42d4b725, lines 65-66):
 *       Y35A_WCNSS_BT_ACL_PORT "APPS_RIVA_BT_ACL"
 *       Y35A_WCNSS_BT_CMD_PORT "APPS_RIVA_BT_CMD"
 *   - v141-km-bt-smd-wcn3620-audit/y35a_wcnss_pil_smd_bt_spec_v1.h (same
 *     m7-v115-prep tree, lines 187-194, 444-451), which additionally
 *     names the smdtty node path and the DTB10 alias for each port and
 *     records the fixed open order (ACL channel before CMD channel):
 *       ACL: node "smdtty-apps-riva-bt-acl", alias "smd2"
 *            (DTB10 lines 6496 / 8536, dt_confirmed=1, verified=0)
 *       CMD: node "qcom,smdtty-apps-riva-bt-cmd", alias "smd3"
 *            (DTB10 lines 6501 / 8537, dt_confirmed=1, verified=0)
 *
 * What Stage-3 adds that neither source had:
 *   - One transport struct carrying TWO independent SMD channel states
 *     (role ACL, role CMD) instead of the single undifferentiated
 *     6-state "BT channel" walk used in y35a_wcnss_pil_smd_bt_spec_v1.h
 *     section 4.3, so a caller advances each named channel with its own
 *     (role, event) pair and the gate below can check "this specific
 *     role's channel is OPENED", not just "the combined BT walk moved
 *     one more step".
 *   - A single default-closed frame gate, y35a_bt_stage3_frame_gate(),
 *     that combines an H4 frame's syntactic validity (known packet type,
 *     non-zero length, header present, within the caller's buffer) with
 *     the addressed role's channel state. Every path through it returns
 *     one of: ERR_NULL / ERR_ARG / ERR_ZERO_LEN / ERR_TRUNC /
 *     ERR_CAPACITY / ERR_NOT_INIT / ERR_STATE / ERR_HARDWARE_HOLD. There
 *     is no success/"go ahead and transmit" return value anywhere in
 *     this file: even a frame that is well-formed and addressed to an
 *     OPENED channel only returns ERR_HARDWARE_HOLD, this project's
 *     usual "accepted but inert" value (see
 *     v141-km-bt-smd-wcn3620-audit/KIMITK-AZ-bt-smd-wcn3620-report.md
 *     section 1). y35a_bt_stage3_smd_step(), the per-role open/close
 *     walk, follows the same rule: an accepted transition returns
 *     ERR_HARDWARE_HOLD, never OK, so no call sequence through this
 *     header can authorize a real SMD write. OK is reserved for purely
 *     administrative, non-hardware calls (init, port identity lookup,
 *     evidence status).
 *
 * UNVERIFIED_ON_PD1502 (marked on every item; none is invented):
 *   - Which HCI packet kind (H4 indicator CMD / ACL / SCO / EVT) actually
 *     travels over which of the two ports on PD1502 is
 *     UNVERIFIED_ON_PD1502. Neither DTB10 nor the read-only repository
 *     states this; only the port NAMES suggest a natural split (ACL data
 *     on the ACL port, everything else on the CMD port). This file
 *     encodes that split only inside y35a_bt_stage3_default_role_for_pkt_type(),
 *     clearly named "default", callable on its own, and never consulted
 *     by y35a_bt_stage3_frame_gate() itself (the gate takes an explicit
 *     role argument from the caller and never guesses one).
 *   - Whether "ACL channel before CMD channel" is an OS requirement, a
 *     vendor-driver convention or a hardware dependency is
 *     UNVERIFIED_ON_PD1502. It is reused unchanged as a closed, defensive
 *     default: enforcing it can only reject more attempts, never fewer,
 *     so it cannot hide a real bring-up error.
 *   - The SMD doorbell write, the 20-byte SMD header on the wire, the
 *     WCNSS_CTRL handshake and any real per-packet transport mechanics
 *     are UNVERIFIED_ON_PD1502 and are absent here by construction: see
 *     the "no success return" property above.
 *
 * Hard properties (unchanged from the two sources this binds):
 *   - 0 malloc / calloc / realloc / free / new / alloca anywhere.
 *   - 0 MMIO: no volatile, no register write helper, no pointer
 *     dereference of a device address, no __asm__, no barriers. Every
 *     buffer the caller supplies stays a plain pointer; every state
 *     lives in a caller-owned struct. There is no file-scope mutable
 *     object.
 *   - Compiles as C11 and as C++17 with -Wall -Wextra -Werror -pedantic.
 *   - Only <stddef.h>, <stdint.h>, <string.h> are included (string.h for
 *     memcmp only, in the C11 7.1.2p6 freestanding set).
 *   - Error code range -2700 .. -2799. Adjacent ranges already in use in
 *     this project: y35a_wcn3620_bt_hci_core_v1.h owns -2600..-2699;
 *     drivers/QcomWcnssWifi/y35a_wcnss_smd_dxe_core_v1.h owns
 *     -2501..-2599; earlier cores own -2101..-2500. No collision.
 */
#ifndef Y35A_BT_HCI_SMD_STAGE3_V1_H
#define Y35A_BT_HCI_SMD_STAGE3_V1_H

#include <stddef.h>
#include <stdint.h>
#include <string.h>

#ifdef __cplusplus
extern "C" {
#endif

#if defined(__GNUC__) || defined(__clang__)
#define Y35A_BT_STAGE3_INLINE static inline __attribute__((unused))
#else
#define Y35A_BT_STAGE3_INLINE static inline
#endif

#if defined(__cplusplus)
#define Y35A_BT_STAGE3_STATIC_ASSERT(cond, msg) static_assert(cond, msg)
#else
#define Y35A_BT_STAGE3_STATIC_ASSERT(cond, msg) _Static_assert(cond, msg)
#endif

/* ====================================================================== */
/* Error codes: this core owns -2700 .. -2799                             */
/* ====================================================================== */

#define Y35A_BT_STAGE3_OK ((int)0)
#define Y35A_BT_STAGE3_ERR_NULL ((int)-2700)
#define Y35A_BT_STAGE3_ERR_ARG ((int)-2701)
#define Y35A_BT_STAGE3_ERR_STATE ((int)-2702)
#define Y35A_BT_STAGE3_ERR_NOT_INIT ((int)-2703)
#define Y35A_BT_STAGE3_ERR_ZERO_LEN ((int)-2704)
#define Y35A_BT_STAGE3_ERR_TRUNC ((int)-2705)
#define Y35A_BT_STAGE3_ERR_CAPACITY ((int)-2706)
/* Accepted-but-inert: returned by every successful state transition and
 * by every well-formed, in-sequence frame. Never a license to transmit. */
#define Y35A_BT_STAGE3_ERR_HARDWARE_HOLD ((int)-2707)

/* ====================================================================== */
/* Evidence status (carried unchanged: dt_confirmed=1, verified=0)        */
/* ====================================================================== */

typedef struct {
    unsigned dt_confirmed;
    unsigned verified;
} y35a_bt_stage3_evidence_t;

Y35A_BT_STAGE3_INLINE y35a_bt_stage3_evidence_t y35a_bt_stage3_evidence_status(void)
{
    y35a_bt_stage3_evidence_t e;
    e.dt_confirmed = 1u;
    e.verified = 0u;
    return e;
}

/* ====================================================================== */
/* Channel roles and the two named ports (value-identical to the sources  */
/* cited above; this file does not re-read the DTB)                       */
/* ====================================================================== */

#define Y35A_BT_STAGE3_ROLE_ACL ((int)0)
#define Y35A_BT_STAGE3_ROLE_CMD ((int)1)
#define Y35A_BT_STAGE3_ROLE_COUNT ((int)2)
Y35A_BT_STAGE3_STATIC_ASSERT(Y35A_BT_STAGE3_ROLE_COUNT == 2,
                             "stage3 models exactly 2 named BT SMD ports");

#define Y35A_BT_STAGE3_ACL_NODE "smdtty-apps-riva-bt-acl"
#define Y35A_BT_STAGE3_ACL_PORT "APPS_RIVA_BT_ACL"
#define Y35A_BT_STAGE3_ACL_ALIAS "smd2"
#define Y35A_BT_STAGE3_CMD_NODE "qcom,smdtty-apps-riva-bt-cmd"
#define Y35A_BT_STAGE3_CMD_PORT "APPS_RIVA_BT_CMD"
#define Y35A_BT_STAGE3_CMD_ALIAS "smd3"

typedef struct {
    int role;
    const char *node;
    const char *port;
    const char *alias;
} y35a_bt_stage3_port_t;

/* Pure data lookup. Returns ERR_ARG for any role other than ACL/CMD; out
 * is left untouched on failure. */
Y35A_BT_STAGE3_INLINE int y35a_bt_stage3_port_for_role(int role,
                                                       y35a_bt_stage3_port_t *out)
{
    if (out == NULL)
        return Y35A_BT_STAGE3_ERR_NULL;
    if (role == Y35A_BT_STAGE3_ROLE_ACL) {
        out->role = role;
        out->node = Y35A_BT_STAGE3_ACL_NODE;
        out->port = Y35A_BT_STAGE3_ACL_PORT;
        out->alias = Y35A_BT_STAGE3_ACL_ALIAS;
        return Y35A_BT_STAGE3_OK;
    }
    if (role == Y35A_BT_STAGE3_ROLE_CMD) {
        out->role = role;
        out->node = Y35A_BT_STAGE3_CMD_NODE;
        out->port = Y35A_BT_STAGE3_CMD_PORT;
        out->alias = Y35A_BT_STAGE3_CMD_ALIAS;
        return Y35A_BT_STAGE3_OK;
    }
    return Y35A_BT_STAGE3_ERR_ARG;
}

/* ====================================================================== */
/* Per-role SMD channel state machine                                     */
/* Value-identical to drivers/QcomWcnssWifi/y35a_wcnss_smd_dxe_core_v1.h   */
/* (commit 42d4b725): 5 states, 6 events, the same transition table.      */
/* ====================================================================== */

#define Y35A_BT_STAGE3_SMD_CLOSED ((int)0)
#define Y35A_BT_STAGE3_SMD_OPENING ((int)1)
#define Y35A_BT_STAGE3_SMD_OPENED ((int)2)
#define Y35A_BT_STAGE3_SMD_CLOSING ((int)3)
#define Y35A_BT_STAGE3_SMD_RESET ((int)4)
#define Y35A_BT_STAGE3_SMD_STATE_COUNT ((int)5)
Y35A_BT_STAGE3_STATIC_ASSERT(Y35A_BT_STAGE3_SMD_STATE_COUNT == 5,
                             "5 SMD channel states, matching commit 42d4b725");

#define Y35A_BT_STAGE3_SMD_EV_OPEN ((int)0)
#define Y35A_BT_STAGE3_SMD_EV_OPENED ((int)1)
#define Y35A_BT_STAGE3_SMD_EV_CLOSE ((int)2)
#define Y35A_BT_STAGE3_SMD_EV_CLOSED ((int)3)
#define Y35A_BT_STAGE3_SMD_EV_RESET ((int)4)
#define Y35A_BT_STAGE3_SMD_EV_RESET_DONE ((int)5)
#define Y35A_BT_STAGE3_SMD_EV_COUNT ((int)6)
Y35A_BT_STAGE3_STATIC_ASSERT(Y35A_BT_STAGE3_SMD_EV_COUNT == 6,
                             "6 SMD channel events, matching commit 42d4b725");

typedef struct {
    unsigned inited;
    int acl_state;
    int cmd_state;
    uint32_t holds;
    uint32_t rejects;
} y35a_bt_stage3_transport_t;

Y35A_BT_STAGE3_INLINE int y35a_bt_stage3_init(y35a_bt_stage3_transport_t *t)
{
    if (t == NULL)
        return Y35A_BT_STAGE3_ERR_NULL;
    t->acl_state = Y35A_BT_STAGE3_SMD_CLOSED;
    t->cmd_state = Y35A_BT_STAGE3_SMD_CLOSED;
    t->holds = 0u;
    t->rejects = 0u;
    t->inited = 1u;
    return Y35A_BT_STAGE3_OK;
}

/* Internal: returns a pointer to the addressed role's state field, or
 * NULL for any role other than ACL/CMD. Never dereferenced on NULL. */
Y35A_BT_STAGE3_INLINE int *y35a_bt_stage3__state_slot(y35a_bt_stage3_transport_t *t,
                                                      int role)
{
    if (role == Y35A_BT_STAGE3_ROLE_ACL)
        return &t->acl_state;
    if (role == Y35A_BT_STAGE3_ROLE_CMD)
        return &t->cmd_state;
    return NULL;
}

/*
 * Advances the addressed role's channel by one event. Rejections, in
 * order: NULL transport, uninitialized transport, unknown role, unknown
 * event, CMD-before-ACL-ready ordering, then the (state, event)
 * transition table itself (copied unchanged from commit 42d4b725):
 *
 *   CLOSED / RESET  --OPEN--------> OPENING
 *   OPENING         --OPENED------> OPENED
 *   OPENED          --CLOSE-------> CLOSING
 *   CLOSING/OPENING --CLOSED------> CLOSED
 *   any state       --RESET-------> RESET   (always accepted)
 *   RESET           --RESET_DONE--> CLOSED
 *   any other (state, event) pair is rejected, the state is left
 *   unchanged, and `rejects` is incremented.
 *
 * An accepted transition increments `holds` and returns
 * ERR_HARDWARE_HOLD (never OK): this function changes only the in-memory
 * state field, never a register, a doorbell or a firmware call.
 */
Y35A_BT_STAGE3_INLINE int y35a_bt_stage3_smd_step(y35a_bt_stage3_transport_t *t,
                                                  int role,
                                                  int ev)
{
    int *state;

    if (t == NULL)
        return Y35A_BT_STAGE3_ERR_NULL;
    if (!t->inited)
        return Y35A_BT_STAGE3_ERR_NOT_INIT;
    state = y35a_bt_stage3__state_slot(t, role);
    if (state == NULL) {
        t->rejects += 1u;
        return Y35A_BT_STAGE3_ERR_ARG;
    }
    if (ev < Y35A_BT_STAGE3_SMD_EV_OPEN || ev >= Y35A_BT_STAGE3_SMD_EV_COUNT) {
        t->rejects += 1u;
        return Y35A_BT_STAGE3_ERR_ARG;
    }
    /* Fixed cross-channel order: the CMD port may only start opening once
     * the ACL port has reached OPENED (UNVERIFIED_ON_PD1502 as a hardware
     * fact; kept as a closed, defensive default -- see file header). */
    if (role == Y35A_BT_STAGE3_ROLE_CMD && ev == Y35A_BT_STAGE3_SMD_EV_OPEN &&
        t->acl_state != Y35A_BT_STAGE3_SMD_OPENED) {
        t->rejects += 1u;
        return Y35A_BT_STAGE3_ERR_STATE;
    }
    switch (ev) {
    case Y35A_BT_STAGE3_SMD_EV_OPEN:
        if (*state == Y35A_BT_STAGE3_SMD_CLOSED || *state == Y35A_BT_STAGE3_SMD_RESET) {
            *state = Y35A_BT_STAGE3_SMD_OPENING;
            t->holds += 1u;
            return Y35A_BT_STAGE3_ERR_HARDWARE_HOLD;
        }
        break;
    case Y35A_BT_STAGE3_SMD_EV_OPENED:
        if (*state == Y35A_BT_STAGE3_SMD_OPENING) {
            *state = Y35A_BT_STAGE3_SMD_OPENED;
            t->holds += 1u;
            return Y35A_BT_STAGE3_ERR_HARDWARE_HOLD;
        }
        break;
    case Y35A_BT_STAGE3_SMD_EV_CLOSE:
        if (*state == Y35A_BT_STAGE3_SMD_OPENED) {
            *state = Y35A_BT_STAGE3_SMD_CLOSING;
            t->holds += 1u;
            return Y35A_BT_STAGE3_ERR_HARDWARE_HOLD;
        }
        break;
    case Y35A_BT_STAGE3_SMD_EV_CLOSED:
        if (*state == Y35A_BT_STAGE3_SMD_CLOSING || *state == Y35A_BT_STAGE3_SMD_OPENING) {
            *state = Y35A_BT_STAGE3_SMD_CLOSED;
            t->holds += 1u;
            return Y35A_BT_STAGE3_ERR_HARDWARE_HOLD;
        }
        break;
    case Y35A_BT_STAGE3_SMD_EV_RESET:
        *state = Y35A_BT_STAGE3_SMD_RESET;
        t->holds += 1u;
        return Y35A_BT_STAGE3_ERR_HARDWARE_HOLD;
    case Y35A_BT_STAGE3_SMD_EV_RESET_DONE:
        if (*state == Y35A_BT_STAGE3_SMD_RESET) {
            *state = Y35A_BT_STAGE3_SMD_CLOSED;
            t->holds += 1u;
            return Y35A_BT_STAGE3_ERR_HARDWARE_HOLD;
        }
        break;
    default:
        break;
    }
    t->rejects += 1u;
    return Y35A_BT_STAGE3_ERR_STATE;
}

/* True only once both named ports have independently reached OPENED. */
Y35A_BT_STAGE3_INLINE int y35a_bt_stage3_transport_ready(const y35a_bt_stage3_transport_t *t)
{
    if (t == NULL || !t->inited)
        return 0;
    return t->acl_state == Y35A_BT_STAGE3_SMD_OPENED &&
           t->cmd_state == Y35A_BT_STAGE3_SMD_OPENED;
}

/* ====================================================================== */
/* HCI H4 packet-type byte (value-identical to y35a_wcn3620_bt_hci_core_v1.h) */
/* ====================================================================== */

#define Y35A_BT_STAGE3_PKT_CMD ((uint8_t)0x01u)
#define Y35A_BT_STAGE3_PKT_ACL ((uint8_t)0x02u)
#define Y35A_BT_STAGE3_PKT_SCO ((uint8_t)0x03u)
#define Y35A_BT_STAGE3_PKT_EVT ((uint8_t)0x04u)

/* Bare SMD header bytes (NO H4 indicator byte, matching btqcomsmd.c):
 * CMD=3 (opcode[2]|plen[1]), ACL=4 (handle[2]|dlen[2]),
 * SCO=3 (handle[2]|dlen[1]), EVT=2 (event[1]|plen[1]), else 0.
 * AGY-H46 B3 fix: previous values included the H4 indicator and were
 * double-counted with `1u + hdr_len` in frame_gate(). */
Y35A_BT_STAGE3_INLINE size_t y35a_bt_stage3_pkt_hdr_len(uint8_t pkt_type)
{
    switch (pkt_type) {
    case Y35A_BT_STAGE3_PKT_CMD:
        return (size_t)3u;
    case Y35A_BT_STAGE3_PKT_ACL:
        return (size_t)4u;
    case Y35A_BT_STAGE3_PKT_SCO:
        return (size_t)3u;
    case Y35A_BT_STAGE3_PKT_EVT:
        return (size_t)2u;
    default:
        return (size_t)0u;
    }
}

/* Standard H4 (UART) header bytes including the 1-byte packet indicator. */
Y35A_BT_STAGE3_INLINE size_t y35a_bt_stage3_h4_pkt_hdr_len(uint8_t pkt_type)
{
    size_t bare = y35a_bt_stage3_pkt_hdr_len(pkt_type);
    return bare == 0u ? (size_t)0u : (1u + bare);
}

/*
 * UNVERIFIED_ON_PD1502 default only (see file header): suggests which
 * named role a packet kind would naturally travel on, from the port
 * NAMES alone. Never consulted by y35a_bt_stage3_frame_gate(); a caller
 * may ignore this entirely and pass its own role.
 */
Y35A_BT_STAGE3_INLINE int y35a_bt_stage3_default_role_for_pkt_type(uint8_t pkt_type,
                                                                   int *out_role)
{
    if (out_role == NULL)
        return Y35A_BT_STAGE3_ERR_NULL;
    switch (pkt_type) {
    case Y35A_BT_STAGE3_PKT_ACL:
        *out_role = Y35A_BT_STAGE3_ROLE_ACL;
        return Y35A_BT_STAGE3_OK;
    case Y35A_BT_STAGE3_PKT_CMD:
    case Y35A_BT_STAGE3_PKT_EVT:
    case Y35A_BT_STAGE3_PKT_SCO:
        *out_role = Y35A_BT_STAGE3_ROLE_CMD;
        return Y35A_BT_STAGE3_OK;
    default:
        return Y35A_BT_STAGE3_ERR_ARG;
    }
}

/* ====================================================================== */
/* Default-closed frame gate                                              */
/* ====================================================================== */

/*
 * Checks, in this fixed order: NULL transport; unknown role; unknown H4
 * packet type; zero frame length; frame length exceeding the caller's
 * buffer capacity; frame length too short to hold even the packet
 * kind's header (truncated); uninitialized transport; addressed role's
 * channel not OPENED. Only when every one of those passes does it
 * return ERR_HARDWARE_HOLD, incrementing `holds`; every rejection
 * increments `rejects` (when a transport is available to hold the
 * counter). There is no other return value: ERR_HARDWARE_HOLD is the
 * ceiling, not a different, successful, 9th outcome -- nothing in this
 * function performs, queues or requests an SMD write, a doorbell ring
 * or a firmware action.
 */
Y35A_BT_STAGE3_INLINE int y35a_bt_stage3_frame_gate(y35a_bt_stage3_transport_t *t,
                                                    int role,
                                                    uint8_t pkt_type,
                                                    size_t frame_len,
                                                    size_t cap)
{
    size_t hdr_len;

    if (t == NULL)
        return Y35A_BT_STAGE3_ERR_NULL;
    if (role != Y35A_BT_STAGE3_ROLE_ACL && role != Y35A_BT_STAGE3_ROLE_CMD) {
        if (t->inited)
            t->rejects += 1u;
        return Y35A_BT_STAGE3_ERR_ARG;
    }
    hdr_len = y35a_bt_stage3_pkt_hdr_len(pkt_type);
    if (hdr_len == 0u) {
        if (t->inited)
            t->rejects += 1u;
        return Y35A_BT_STAGE3_ERR_ARG;
    }
    if (frame_len == 0u) {
        if (t->inited)
            t->rejects += 1u;
        return Y35A_BT_STAGE3_ERR_ZERO_LEN;
    }
    if (frame_len > cap) {
        if (t->inited)
            t->rejects += 1u;
        return Y35A_BT_STAGE3_ERR_CAPACITY;
    }
    if (frame_len < hdr_len) {
        /* Shorter than the bare SMD header (e.g. <3B for CMD, so 3B bare
         * HCI_OP_RESET 03 0C 00 with plen=0 is allowed to reach the hold
         * ceiling). Truncated frames are refused with ERR_TRUNC. */
        if (t->inited)
            t->rejects += 1u;
        return Y35A_BT_STAGE3_ERR_TRUNC;
    }
    if (!t->inited)
        return Y35A_BT_STAGE3_ERR_NOT_INIT;
    if (*y35a_bt_stage3__state_slot(t, role) != Y35A_BT_STAGE3_SMD_OPENED) {
        t->rejects += 1u;
        return Y35A_BT_STAGE3_ERR_STATE;
    }
    t->holds += 1u;
    return Y35A_BT_STAGE3_ERR_HARDWARE_HOLD;
}

/*
 * Byte-level gate distinguishing bare SMD frames (is_h4 == 0, btqcomsmd.c,
 * e.g. 3B HCI_OP_RESET = 03 0C 00) from standard H4 UART frames (is_h4 == 1,
 * e.g. 4B HCI_OP_RESET = 01 03 0C 00). Never returns OK: the ceiling stays
 * Y35A_BT_STAGE3_ERR_HARDWARE_HOLD.
 */
Y35A_BT_STAGE3_INLINE int y35a_bt_stage3_frame_gate_bytes(
    y35a_bt_stage3_transport_t *t,
    int role,
    uint8_t pkt_type,
    const uint8_t *frame,
    size_t frame_len,
    size_t cap,
    unsigned is_h4)
{
    size_t bare_hdr;
    const uint8_t *body;
    size_t body_len;
    size_t expected_len;

    if (t == NULL || frame == NULL)
        return Y35A_BT_STAGE3_ERR_NULL;
    if (role != Y35A_BT_STAGE3_ROLE_ACL && role != Y35A_BT_STAGE3_ROLE_CMD) {
        if (t->inited)
            t->rejects += 1u;
        return Y35A_BT_STAGE3_ERR_ARG;
    }
    bare_hdr = y35a_bt_stage3_pkt_hdr_len(pkt_type);
    if (bare_hdr == 0u || is_h4 > 1u) {
        if (t->inited)
            t->rejects += 1u;
        return Y35A_BT_STAGE3_ERR_ARG;
    }
    if (frame_len == 0u) {
        if (t->inited)
            t->rejects += 1u;
        return Y35A_BT_STAGE3_ERR_ZERO_LEN;
    }
    if (frame_len > cap) {
        if (t->inited)
            t->rejects += 1u;
        return Y35A_BT_STAGE3_ERR_CAPACITY;
    }
    if (is_h4 != 0u) {
        if (frame[0] != pkt_type) {
            if (t->inited)
                t->rejects += 1u;
            return Y35A_BT_STAGE3_ERR_ARG;
        }
        if (frame_len < 1u + bare_hdr) {
            if (t->inited)
                t->rejects += 1u;
            return Y35A_BT_STAGE3_ERR_TRUNC;
        }
        body = frame + 1u;
        body_len = frame_len - 1u;
    } else {
        if (frame_len < bare_hdr) {
            if (t->inited)
                t->rejects += 1u;
            return Y35A_BT_STAGE3_ERR_TRUNC;
        }
        body = frame;
        body_len = frame_len;
    }
    switch (pkt_type) {
    case Y35A_BT_STAGE3_PKT_CMD:
    case Y35A_BT_STAGE3_PKT_SCO:
        expected_len = bare_hdr + (size_t)body[2];
        break;
    case Y35A_BT_STAGE3_PKT_ACL:
        expected_len = bare_hdr +
                       (size_t)((uint16_t)body[2] | ((uint16_t)body[3] << 8));
        break;
    case Y35A_BT_STAGE3_PKT_EVT:
        expected_len = bare_hdr + (size_t)body[1];
        break;
    default:
        expected_len = 0u;
        break;
    }
    if (body_len != expected_len) {
        if (t->inited)
            t->rejects += 1u;
        /* Bare event codes 0x01..0x04 are ordinary HCI events, so the first
         * byte alone cannot identify an H4 prefix.  Only a frame that fails
         * the bare length check and is a consistent H4 event is called one. */
        if (is_h4 == 0u && pkt_type == Y35A_BT_STAGE3_PKT_EVT &&
            frame[0] == Y35A_BT_STAGE3_PKT_EVT && frame_len >= 3u &&
            frame_len == 3u + (size_t)frame[2])
            return Y35A_BT_STAGE3_ERR_ARG;
        return (body_len < expected_len) ? Y35A_BT_STAGE3_ERR_TRUNC
                                         : Y35A_BT_STAGE3_ERR_ARG;
    }
    if (!t->inited)
        return Y35A_BT_STAGE3_ERR_NOT_INIT;
    if (*y35a_bt_stage3__state_slot(t, role) != Y35A_BT_STAGE3_SMD_OPENED) {
        t->rejects += 1u;
        return Y35A_BT_STAGE3_ERR_STATE;
    }
    t->holds += 1u;
    return Y35A_BT_STAGE3_ERR_HARDWARE_HOLD;
}

#ifdef __cplusplus
}
#endif

#endif /* Y35A_BT_HCI_SMD_STAGE3_V1_H */
