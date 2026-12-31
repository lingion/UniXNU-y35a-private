/*
 * y35a_wcnss_ieee80211_sta_core_v1.h
 *
 * Pure offline WCNSS / WCN3620 (MSM8916) Wi-Fi driver core, v1: the
 * IEEE 802.11 STA management-frame, state-machine and 802.3 / LLC-SNAP
 * encapsulation layer. It holds five independent, side-effect-free
 * pieces that a later Goal 6 transport layer can wire to real hardware:
 *
 *   1. 802.11 MAC header codec: 24 B (3-address), 26 B (QoS data),
 *      30 B (4-address WDS) and 32 B (QoS + 4-address) frames, frame
 *      control field decode, optional trailing FCS check (CRC-32).
 *   2. Management frame IE parser: SSID (0..32 B), Supported Rates,
 *      DS Parameter Set, RSN IE (strict boundary walk, no overrun),
 *      strict truncation / IE length-overrun rejection, plus
 *      Beacon / ProbeResp / Auth / AssocResp / Deauth decoders.
 *   3. STA connection state machine:
 *      DOWN -> IDLE -> SCANNING -> AUTHENTICATING -> ASSOCIATING ->
 *      ASSOCIATED -> EAPOL_4WAY -> CONNECTED -> DISCONNECTING / ERROR.
 *      Illegal transitions and forged / oversized / truncated responses
 *      are rejected with the state unchanged and rejected += 1.
 *   4. Fixed-size BSS table (caller-owned, no allocation): dedup by
 *      BSSID, insertion sort by RSSI descending, bounded entry count.
 *   5. 802.11 Data <-> 802.3 Ethernet lossless conversion with the
 *      RFC1042 LLC/SNAP header AA-AA-03-00-00-00, EtherType >= 0x0600,
 *      length-overflow rejection and unicast / multicast / broadcast
 *      MAC classification.
 *
 * Hard properties of this file:
 *   - 0 malloc / calloc / realloc / free / new / alloca anywhere.
 *   - 0 MMIO: no volatile, no register write helper, no direct pointer
 *     dereference of a device address, no __asm__. Every buffer is a
 *     pointer the caller supplied; every state lives in caller-owned
 *     structs. There is no file-scope mutable object.
 *   - Compiles as C11 and as C++17 with -Wall -Wextra -Werror.
 *   - Only <stddef.h>, <stdint.h> and <string.h> are included (string.h
 *     for memcpy / memset only, which are in the C11 7.1.2p6 freestanding
 *     set).
 *
 * What is VERIFIED against IEEE 802.11-2016 public definitions (recorded
 * here from the public standard text, NOT from a PD1502 read):
 *   - Frame control: protocol version bits 0-1, type bits 2-3, subtype
 *     bits 4-7, ToDS bit 8, FromDS bit 9, MoreFrag bit 10, Retry bit 11,
 *     PwrMgmt bit 12, MoreData bit 13, Protected bit 14, Order bit 15.
 *   - MAC header lengths: 24 B base (3 addresses), +2 B QoS control for
 *     QoS data subtypes (subtype bit 3 set), +6 B address 4 when ToDS and
 *     FromDS are both set.
 *   - Management subtype codes: AssocReq 0, AssocResp 1, ReassocReq 2,
 *     ReassocResp 3, ProbeReq 4, ProbeResp 5, Beacon 8, Disassoc 10,
 *     Auth 11, Deauth 12, Action 13.
 *   - IE format: id (1 B), length (1 B), body (length B). SSID id 0
 *     (0..32 B), Supported Rates id 1, DS Parameter Set id 3 (1 B
 *     channel), RSN id 48, Extended Rates id 50, HT Capabilities id 45
 *     (26 B), Vendor Specific id 221.
 *   - RSN IE: version LE16 (1), group cipher suite (4 B), pairwise
 *     count LE16 + count * 4 B suites, AKM count LE16 + count * 4 B
 *     suites, RSN capabilities LE16, optional PMKID count + list,
 *     optional group management cipher suite.
 *   - EAPOL-Key (802.1X type 3): 4 B EAPOL header (version, type,
 *     length BE16) + 95 B key descriptor (descriptor type, key info
 *     BE16, key length BE16, replay counter 8 B, nonce 32 B, IV 16 B,
 *     RSC 8 B, key ID 8 B, MIC 16 B, key data length BE16) + key data.
 *     Key info bits: descriptor version 0-2, pairwise bit 3, install
 *     bit 6, ack bit 7, mic bit 8, secure bit 9, error bit 10, request
 *     bit 11, encrypted key data bit 12, SMK bit 13.
 *   - LLC/SNAP RFC1042: AA AA 03 00 00 00 followed by a 2-byte
 *     EtherType; a field below 0x0600 (1536) is a length, not an
 *     EtherType, and is rejected by this core.
 *
 * UNVERIFIED_ON_PD1502 (marked on every item below; none is invented):
 *   - The on-air frames produced by the WCN3620 firmware (whether the
 *     driver sees a trailing 4-byte FCS, whether hardware strips it,
 *     and which management subtypes the firmware itself answers) are
 *     UNVERIFIED_ON_PD1502. This core supports both a no-FCS and a
 *     trailing-FCS view; the caller picks one per receive path.
 *   - The exact WDI / DXE TX descriptor flags used to send management
 *     frames (and whether the firmware adds a WDI header in front of
 *     the 802.11 header) are UNVERIFIED_ON_PD1502. The builders here
 *     produce the raw 802.11 MPDU bytes only; the DXE / WDI framing is
 *     owned by y35a_wcnss_smd_dxe_core_v1.h and its WDI helpers.
 *   - The RSN / WPA1 security policy of the target network (whether
 *     WPA2-PSK, 802.1X or open) and the EAPOL-Key key descriptor
 *     version the AP uses (2 = HMAC-SHA1 + AES key wrap, 3 = AES-128-
 *     CMAC) are UNVERIFIED_ON_PD1502. The core accepts versions 2 and
 *     3 and rejects every other value; the MIC / PTK derivation is NOT
 *     implemented here.
 *   - The maximum management frame length accepted on WCN3620 is
 *     UNVERIFIED_ON_PD1502. This file uses the IEEE 802.11 ceiling
 *     (32 B max header + 2304 B MSDU + 4 B FCS = 2340 B) as the hard
 *     upper bound; anything longer is rejected with ERR_LEN.
 *   - The RSSI scale reported by the firmware (dBm vs raw register
 *     units) is UNVERIFIED_ON_PD1502. The BSS table stores a signed
 *     dBm value in [-128, 0] supplied by the caller and does not
 *     convert from raw units.
 *   - The 802.11 Data -> 802.3 conversion for protected frames is
 *     UNVERIFIED_ON_PD1502 and not implemented: a frame with the
 *     Protected bit set is rejected with ERR_FRAME (no decryption here).
 */
#ifndef Y35A_WCNSS_IEEE80211_STA_CORE_V1_H
#define Y35A_WCNSS_IEEE80211_STA_CORE_V1_H

#include <stddef.h>
#include <stdint.h>
#include <string.h>

#ifdef __cplusplus
extern "C" {
#endif

#define Y35A_WIFI_STA_INLINE static inline

#if defined(__cplusplus)
#define Y35A_WIFI_STA_STATIC_ASSERT(cond, msg) static_assert(cond, msg)
#else
#define Y35A_WIFI_STA_STATIC_ASSERT(cond, msg) _Static_assert(cond, msg)
#endif

/* ====================================================================== */
/* Error codes                                                            */
/* ====================================================================== */

#define Y35A_WIFI_STA_OK ((int)0)

/* MAC header errors: -2601 .. -2619 */
#define Y35A_WIFI_STA_ERR_NULL ((int)-2601)
#define Y35A_WIFI_STA_ERR_ARG ((int)-2602)
#define Y35A_WIFI_STA_ERR_STATE ((int)-2603)
#define Y35A_WIFI_STA_ERR_LEN ((int)-2604)
#define Y35A_WIFI_STA_ERR_TRUNC ((int)-2605)
#define Y35A_WIFI_STA_ERR_FRAME ((int)-2606)
#define Y35A_WIFI_STA_ERR_VERSION ((int)-2607)
#define Y35A_WIFI_STA_ERR_FCS ((int)-2608)
#define Y35A_WIFI_STA_ERR_IE ((int)-2609)
#define Y35A_WIFI_STA_ERR_IE_LEN ((int)-2610)
#define Y35A_WIFI_STA_ERR_RSN ((int)-2611)
#define Y35A_WIFI_STA_ERR_SSID ((int)-2612)

/* BSS table errors: -2620 .. -2639 */
#define Y35A_WIFI_STA_ERR_FULL ((int)-2620)
#define Y35A_WIFI_STA_ERR_NOT_FOUND ((int)-2621)

/* State machine errors: -2640 .. -2659 */
#define Y35A_WIFI_STA_ERR_EVENT ((int)-2640)
#define Y35A_WIFI_STA_ERR_RESPONSE ((int)-2641)
#define Y35A_WIFI_STA_ERR_STATUS ((int)-2642)
#define Y35A_WIFI_STA_ERR_NO_BSS ((int)-2643)

/* 802.3 / LLC-SNAP conversion errors: -2660 .. -2679 */
#define Y35A_WIFI_STA_ERR_ETHERTYPE ((int)-2660)
#define Y35A_WIFI_STA_ERR_LLC ((int)-2661)
#define Y35A_WIFI_STA_ERR_OVERFLOW ((int)-2662)
#define Y35A_WIFI_STA_ERR_ADDR ((int)-2663)

/* ====================================================================== */
/* Byte helpers and MAC address helpers                                   */
/* ====================================================================== */

Y35A_WIFI_STA_INLINE uint16_t y35a_wifi_sta_rd16le(const uint8_t *p)
{
    return (uint16_t)(((uint16_t)p[0]) | ((uint16_t)((uint16_t)p[1] << 8)));
}

Y35A_WIFI_STA_INLINE void y35a_wifi_sta_wr16le(uint8_t *p, uint16_t v)
{
    p[0] = (uint8_t)(v & 0xFFu);
    p[1] = (uint8_t)((v >> 8) & 0xFFu);
}

Y35A_WIFI_STA_INLINE uint16_t y35a_wifi_sta_rd16be(const uint8_t *p)
{
    return (uint16_t)(((uint16_t)p[0] << 8) | (uint16_t)p[1]);
}

Y35A_WIFI_STA_INLINE void y35a_wifi_sta_wr16be(uint8_t *p, uint16_t v)
{
    p[0] = (uint8_t)((v >> 8) & 0xFFu);
    p[1] = (uint8_t)(v & 0xFFu);
}

Y35A_WIFI_STA_INLINE uint32_t y35a_wifi_sta_rd32le(const uint8_t *p)
{
    return ((uint32_t)p[0]) | ((uint32_t)p[1] << 8) |
           ((uint32_t)p[2] << 16) | ((uint32_t)p[3] << 24);
}

Y35A_WIFI_STA_INLINE void y35a_wifi_sta_wr32le(uint8_t *p, uint32_t v)
{
    p[0] = (uint8_t)(v & 0xFFu);
    p[1] = (uint8_t)((v >> 8) & 0xFFu);
    p[2] = (uint8_t)((v >> 16) & 0xFFu);
    p[3] = (uint8_t)((v >> 24) & 0xFFu);
}

Y35A_WIFI_STA_INLINE uint64_t y35a_wifi_sta_rd64le(const uint8_t *p)
{
    uint64_t lo = (uint64_t)y35a_wifi_sta_rd32le(p);
    uint64_t hi = (uint64_t)y35a_wifi_sta_rd32le(p + 4u);
    return lo | (hi << 32);
}

Y35A_WIFI_STA_INLINE uint64_t y35a_wifi_sta_rd64be(const uint8_t *p)
{
    uint64_t hi = 0u;
    uint64_t lo = 0u;
    int i;
    for (i = 0; i < 4; ++i) {
        hi = (hi << 8) | (uint64_t)p[i];
        lo = (lo << 8) | (uint64_t)p[i + 4];
    }
    return (hi << 32) | lo;
}

Y35A_WIFI_STA_INLINE int y35a_wifi_sta_mac_copy(uint8_t dst[6], const uint8_t src[6])
{
    if (dst == NULL || src == NULL)
        return Y35A_WIFI_STA_ERR_NULL;
    memcpy(dst, src, 6u);
    return Y35A_WIFI_STA_OK;
}

Y35A_WIFI_STA_INLINE int y35a_wifi_sta_mac_equal(const uint8_t a[6],
                                                 const uint8_t b[6])
{
    int i;
    if (a == NULL || b == NULL)
        return 0;
    for (i = 0; i < 6; ++i) {
        if (a[i] != b[i])
            return 0;
    }
    return 1;
}

Y35A_WIFI_STA_INLINE int y35a_wifi_sta_mac_is_zero(const uint8_t mac[6])
{
    int i;
    if (mac == NULL)
        return 1;
    for (i = 0; i < 6; ++i) {
        if (mac[i] != 0u)
            return 0;
    }
    return 1;
}

/* ====================================================================== */
/* MAC address classification                                             */
/* ====================================================================== */

#define Y35A_WIFI_STA_MAC_LEN 6u
#define Y35A_WIFI_STA_MAC_IG_BIT 0x01u
#define Y35A_WIFI_STA_MAC_UL_BIT 0x02u

typedef enum {
    Y35A_WIFI_STA_MAC_UNICAST = 0,
    Y35A_WIFI_STA_MAC_MULTICAST = 1,
    Y35A_WIFI_STA_MAC_BROADCAST = 2,
    Y35A_WIFI_STA_MAC_INVALID = 3
} y35a_wifi_sta_mac_class_t;

/* I/G bit (bit 0 of the first octet) 0 = individual (unicast), 1 = group.
 * U/L bit (bit 1) is local / global and is not used for classification.
 * All-ones is broadcast, all-zeros is an invalid address. */
Y35A_WIFI_STA_INLINE y35a_wifi_sta_mac_class_t
y35a_wifi_sta_mac_classify(const uint8_t mac[6])
{
    int i;
    if (mac == NULL)
        return Y35A_WIFI_STA_MAC_INVALID;
    for (i = 0; i < 6; ++i) {
        if (mac[i] != 0xFFu) {
            if ((mac[0] & Y35A_WIFI_STA_MAC_IG_BIT) != 0u)
                return Y35A_WIFI_STA_MAC_MULTICAST;
            if (y35a_wifi_sta_mac_is_zero(mac))
                return Y35A_WIFI_STA_MAC_INVALID;
            return Y35A_WIFI_STA_MAC_UNICAST;
        }
    }
    return Y35A_WIFI_STA_MAC_BROADCAST;
}

Y35A_WIFI_STA_INLINE int y35a_wifi_sta_mac_is_group(const uint8_t mac[6])
{
    y35a_wifi_sta_mac_class_t c = y35a_wifi_sta_mac_classify(mac);
    return (c == Y35A_WIFI_STA_MAC_MULTICAST ||
            c == Y35A_WIFI_STA_MAC_BROADCAST) ? 1 : 0;
}

/* ====================================================================== */
/* FCS: IEEE 802.11 CRC-32 (poly 0x04C11DB7 reflected, init / xor 0xFFFFFFFF)*/
/* ====================================================================== */

#define Y35A_WIFI_STA_FCS_LEN 4u
#define Y35A_WIFI_STA_CRC32_CHECK 0xCBF43926u

Y35A_WIFI_STA_INLINE uint32_t y35a_wifi_sta_crc32(const uint8_t *data,
                                                  size_t len)
{
    uint32_t crc = 0xFFFFFFFFu;
    size_t i;
    int b;
    if (data == NULL)
        return 0u;
    for (i = 0; i < len; ++i) {
        crc ^= (uint32_t)data[i];
        for (b = 0; b < 8; ++b) {
            if ((crc & 1u) != 0u)
                crc = (crc >> 1) ^ 0xEDB88320u;
            else
                crc >>= 1;
        }
    }
    return crc ^ 0xFFFFFFFFu;
}

/* Checks a frame that carries its 4-byte FCS in the last four octets.
 * Returns 1 on a matching FCS, 0 on mismatch or invalid arguments. */
Y35A_WIFI_STA_INLINE int y35a_wifi_sta_fcs_check(const uint8_t *frame,
                                                 size_t frame_len)
{
    uint32_t want;
    uint32_t got;
    if (frame == NULL || frame_len < Y35A_WIFI_STA_FCS_LEN)
        return 0;
    want = y35a_wifi_sta_crc32(frame, frame_len - Y35A_WIFI_STA_FCS_LEN);
    got = y35a_wifi_sta_rd32le(frame + frame_len - Y35A_WIFI_STA_FCS_LEN);
    return (want == got) ? 1 : 0;
}

/* ====================================================================== */
/* Frame control, types and subtypes                                      */
/* ====================================================================== */

#define Y35A_WIFI_STA_FC_PROTO_MASK 0x0003u
#define Y35A_WIFI_STA_FC_PROTO_VAL 0x0000u
#define Y35A_WIFI_STA_FC_TYPE_MASK 0x000Cu
#define Y35A_WIFI_STA_FC_TYPE_SHIFT 2u
#define Y35A_WIFI_STA_FC_SUBTYPE_MASK 0x00F0u
#define Y35A_WIFI_STA_FC_SUBTYPE_SHIFT 4u
#define Y35A_WIFI_STA_FC_TO_DS 0x0100u
#define Y35A_WIFI_STA_FC_FROM_DS 0x0200u
#define Y35A_WIFI_STA_FC_MORE_FRAG 0x0400u
#define Y35A_WIFI_STA_FC_RETRY 0x0800u
#define Y35A_WIFI_STA_FC_PWR_MGMT 0x1000u
#define Y35A_WIFI_STA_FC_MORE_DATA 0x2000u
#define Y35A_WIFI_STA_FC_PROTECTED 0x4000u
#define Y35A_WIFI_STA_FC_ORDER 0x8000u

#define Y35A_WIFI_STA_TYPE_MGMT 0u
#define Y35A_WIFI_STA_TYPE_CTRL 1u
#define Y35A_WIFI_STA_TYPE_DATA 2u
#define Y35A_WIFI_STA_TYPE_EXT 3u

#define Y35A_WIFI_STA_ST_ASSOC_REQ 0u
#define Y35A_WIFI_STA_ST_ASSOC_RESP 1u
#define Y35A_WIFI_STA_ST_REASSOC_REQ 2u
#define Y35A_WIFI_STA_ST_REASSOC_RESP 3u
#define Y35A_WIFI_STA_ST_PROBE_REQ 4u
#define Y35A_WIFI_STA_ST_PROBE_RESP 5u
#define Y35A_WIFI_STA_ST_BEACON 8u
#define Y35A_WIFI_STA_ST_DISASSOC 10u
#define Y35A_WIFI_STA_ST_AUTH 11u
#define Y35A_WIFI_STA_ST_DEAUTH 12u
#define Y35A_WIFI_STA_ST_ACTION 13u

#define Y35A_WIFI_STA_ST_DATA 0u
#define Y35A_WIFI_STA_ST_NULL_DATA 4u
#define Y35A_WIFI_STA_ST_QOS_DATA 8u
#define Y35A_WIFI_STA_ST_QOS_NULL 12u
#define Y35A_WIFI_STA_ST_QOS_SUBTYPE_BIT 0x08u

/* ====================================================================== */
/* MAC header codec                                                       */
/* ====================================================================== */

#define Y35A_WIFI_STA_MAC_HDR_LEN 24u
#define Y35A_WIFI_STA_MAC_HDR_QOS_LEN 26u
#define Y35A_WIFI_STA_MAC_HDR_4ADDR_LEN 30u
#define Y35A_WIFI_STA_MAC_HDR_QOS_4ADDR_LEN 32u
#define Y35A_WIFI_STA_MAX_HEADER_LEN 32u
#define Y35A_WIFI_STA_MAX_MSDU_LEN 2304u
#define Y35A_WIFI_STA_MAX_FRAME_LEN (Y35A_WIFI_STA_MAX_MSDU_LEN + \
                                      Y35A_WIFI_STA_MAX_HEADER_LEN + \
                                      Y35A_WIFI_STA_FCS_LEN)

typedef struct y35a_wifi_sta_mac_hdr {
    uint16_t frame_control;
    uint16_t duration_id;
    uint8_t addr1[6];
    uint8_t addr2[6];
    uint8_t addr3[6];
    uint16_t seq_ctrl;
    uint16_t qos_ctrl;
    uint8_t addr4[6];
    uint8_t hdr_len;
    uint8_t type;
    uint8_t subtype;
    uint8_t to_ds;
    uint8_t from_ds;
    uint8_t has_qos;
    uint8_t has_addr4;
    uint8_t fcs_valid;
} y35a_wifi_sta_mac_hdr_t;

/* Parses a 802.11 MAC header. fcs_present != 0 means the frame carries a
 * 4-byte trailing FCS, which is length-checked and CRC-checked. Control
 * frames and extension (type 3) frames are rejected with ERR_FRAME.
 * The body starts at buf + hdr_len; see y35a_wifi_sta_mac_hdr_body_len. */
Y35A_WIFI_STA_INLINE int y35a_wifi_sta_mac_hdr_parse_ex(const uint8_t *buf,
    size_t len, int fcs_present, y35a_wifi_sta_mac_hdr_t *out)
{
    uint16_t fc;
    uint8_t type;
    uint8_t subtype;
    size_t hdr_len;

    if (buf == NULL || out == NULL)
        return Y35A_WIFI_STA_ERR_NULL;
    memset(out, 0, sizeof(*out));
    if (len > Y35A_WIFI_STA_MAX_FRAME_LEN)
        return Y35A_WIFI_STA_ERR_LEN;
    if (len < Y35A_WIFI_STA_MAC_HDR_LEN)
        return Y35A_WIFI_STA_ERR_TRUNC;
    fc = y35a_wifi_sta_rd16le(buf);
    if ((fc & Y35A_WIFI_STA_FC_PROTO_MASK) != Y35A_WIFI_STA_FC_PROTO_VAL)
        return Y35A_WIFI_STA_ERR_VERSION;
    type = (uint8_t)((fc & Y35A_WIFI_STA_FC_TYPE_MASK) >>
                     Y35A_WIFI_STA_FC_TYPE_SHIFT);
    subtype = (uint8_t)((fc & Y35A_WIFI_STA_FC_SUBTYPE_MASK) >>
                        Y35A_WIFI_STA_FC_SUBTYPE_SHIFT);
    if (type == Y35A_WIFI_STA_TYPE_CTRL || type == Y35A_WIFI_STA_TYPE_EXT)
        return Y35A_WIFI_STA_ERR_FRAME;
    out->frame_control = fc;
    out->type = type;
    out->subtype = subtype;
    out->to_ds = (uint8_t)((fc & Y35A_WIFI_STA_FC_TO_DS) != 0u ? 1u : 0u);
    out->from_ds = (uint8_t)((fc & Y35A_WIFI_STA_FC_FROM_DS) != 0u ? 1u : 0u);
    out->has_addr4 = (uint8_t)((out->to_ds && out->from_ds) ? 1u : 0u);
    out->has_qos = (uint8_t)((type == Y35A_WIFI_STA_TYPE_DATA &&
                              (subtype & Y35A_WIFI_STA_ST_QOS_SUBTYPE_BIT) != 0u)
                             ? 1u : 0u);
    hdr_len = (size_t)Y35A_WIFI_STA_MAC_HDR_LEN;
    if (out->has_qos)
        hdr_len += 2u;
    if (out->has_addr4)
        hdr_len += 6u;
    if (len < hdr_len)
        return Y35A_WIFI_STA_ERR_TRUNC;
    if (fcs_present) {
        if (len < hdr_len + Y35A_WIFI_STA_FCS_LEN)
            return Y35A_WIFI_STA_ERR_TRUNC;
        if (!y35a_wifi_sta_fcs_check(buf, len))
            return Y35A_WIFI_STA_ERR_FCS;
        out->fcs_valid = 1u;
    }
    out->duration_id = y35a_wifi_sta_rd16le(buf + 2u);
    memcpy(out->addr1, buf + 4u, 6u);
    memcpy(out->addr2, buf + 10u, 6u);
    memcpy(out->addr3, buf + 16u, 6u);
    out->seq_ctrl = y35a_wifi_sta_rd16le(buf + 22u);
    if (out->has_qos)
        out->qos_ctrl = y35a_wifi_sta_rd16le(buf + 24u);
    if (out->has_addr4)
        memcpy(out->addr4, buf + hdr_len - 6u, 6u);
    out->hdr_len = (uint8_t)hdr_len;
    return Y35A_WIFI_STA_OK;
}

Y35A_WIFI_STA_INLINE int y35a_wifi_sta_mac_hdr_parse(const uint8_t *buf,
    size_t len, y35a_wifi_sta_mac_hdr_t *out)
{
    return y35a_wifi_sta_mac_hdr_parse_ex(buf, len, 0, out);
}

Y35A_WIFI_STA_INLINE int y35a_wifi_sta_mac_hdr_parse_fcs(const uint8_t *buf,
    size_t len, y35a_wifi_sta_mac_hdr_t *out)
{
    return y35a_wifi_sta_mac_hdr_parse_ex(buf, len, 1, out);
}

/* Body length = frame length minus header minus optional FCS. */
Y35A_WIFI_STA_INLINE size_t y35a_wifi_sta_mac_hdr_body_len(
    const y35a_wifi_sta_mac_hdr_t *h, size_t frame_len)
{
    size_t skip;
    if (h == NULL)
        return 0u;
    skip = (size_t)h->hdr_len + (h->fcs_valid ? (size_t)Y35A_WIFI_STA_FCS_LEN : 0u);
    if (frame_len < skip)
        return 0u;
    return frame_len - skip;
}

Y35A_WIFI_STA_INLINE int y35a_wifi_sta_mac_hdr_encode(
    const y35a_wifi_sta_mac_hdr_t *h, uint8_t *out, size_t out_cap,
    size_t *out_len)
{
    size_t hdr_len;
    size_t pos;
    uint8_t expect_addr4;
    uint8_t expect_qos;

    if (h == NULL || out == NULL || out_len == NULL)
        return Y35A_WIFI_STA_ERR_NULL;
    if ((h->frame_control & Y35A_WIFI_STA_FC_PROTO_MASK) !=
        Y35A_WIFI_STA_FC_PROTO_VAL)
        return Y35A_WIFI_STA_ERR_VERSION;
    expect_addr4 = (uint8_t)(((h->frame_control & Y35A_WIFI_STA_FC_TO_DS) != 0u &&
                              (h->frame_control & Y35A_WIFI_STA_FC_FROM_DS) != 0u)
                             ? 1u : 0u);
    expect_qos = (uint8_t)((h->type == Y35A_WIFI_STA_TYPE_DATA &&
                            (h->subtype & Y35A_WIFI_STA_ST_QOS_SUBTYPE_BIT) != 0u)
                           ? 1u : 0u);
    if (h->has_addr4 != expect_addr4 || h->has_qos != expect_qos)
        return Y35A_WIFI_STA_ERR_ARG;
    hdr_len = (size_t)Y35A_WIFI_STA_MAC_HDR_LEN;
    if (h->has_qos)
        hdr_len += 2u;
    if (h->has_addr4)
        hdr_len += 6u;
    if (out_cap < hdr_len)
        return Y35A_WIFI_STA_ERR_OVERFLOW;
    if (y35a_wifi_sta_mac_is_zero(h->addr2))
        return Y35A_WIFI_STA_ERR_ADDR;
    y35a_wifi_sta_wr16le(out, h->frame_control);
    y35a_wifi_sta_wr16le(out + 2u, h->duration_id);
    memcpy(out + 4u, h->addr1, 6u);
    memcpy(out + 10u, h->addr2, 6u);
    memcpy(out + 16u, h->addr3, 6u);
    y35a_wifi_sta_wr16le(out + 22u, h->seq_ctrl);
    pos = Y35A_WIFI_STA_MAC_HDR_LEN;
    if (h->has_qos) {
        y35a_wifi_sta_wr16le(out + pos, h->qos_ctrl);
        pos += 2u;
    }
    if (h->has_addr4) {
        memcpy(out + pos, h->addr4, 6u);
        pos += 6u;
    }
    *out_len = pos;
    return Y35A_WIFI_STA_OK;
}

/* Fixed (non-IE) parameter length of a management subtype, or -1 when the
 * subtype is not supported by this core (Action, TimingAdv, ...). */
Y35A_WIFI_STA_INLINE int y35a_wifi_sta_mgmt_fixed_len(uint8_t subtype)
{
    switch (subtype) {
    case Y35A_WIFI_STA_ST_ASSOC_REQ:
        return 4;
    case Y35A_WIFI_STA_ST_ASSOC_RESP:
        return 6;
    case Y35A_WIFI_STA_ST_REASSOC_REQ:
        return 10;
    case Y35A_WIFI_STA_ST_REASSOC_RESP:
        return 6;
    case Y35A_WIFI_STA_ST_PROBE_REQ:
        return 0;
    case Y35A_WIFI_STA_ST_PROBE_RESP:
        return 12;
    case Y35A_WIFI_STA_ST_BEACON:
        return 12;
    case Y35A_WIFI_STA_ST_DISASSOC:
        return 2;
    case Y35A_WIFI_STA_ST_AUTH:
        return 6;
    case Y35A_WIFI_STA_ST_DEAUTH:
        return 2;
    default:
        return -1;
    }
}

/* ====================================================================== */
/* Information element parser                                             */
/* ====================================================================== */

#define Y35A_WIFI_STA_IE_SSID 0u
#define Y35A_WIFI_STA_IE_SUPPORTED_RATES 1u
#define Y35A_WIFI_STA_IE_DS_PARAM 3u
#define Y35A_WIFI_STA_IE_HT_CAP 45u
#define Y35A_WIFI_STA_IE_RSN 48u
#define Y35A_WIFI_STA_IE_EXTENDED_RATES 50u
#define Y35A_WIFI_STA_IE_VENDOR 221u
#define Y35A_WIFI_STA_IE_HDR_LEN 2u
#define Y35A_WIFI_STA_IE_MAX_SSID_LEN 32u
#define Y35A_WIFI_STA_MAX_RATES 16u
#define Y35A_WIFI_STA_MAX_RATES_PER_IE 8u
#define Y35A_WIFI_STA_HT_CAP_LEN 26u
#define Y35A_WIFI_STA_DS_CHANNEL_MIN 1u
#define Y35A_WIFI_STA_DS_CHANNEL_MAX 14u

typedef struct y35a_wifi_sta_ie_iter {
    const uint8_t *buf;
    size_t len;
    size_t pos;
} y35a_wifi_sta_ie_iter_t;

Y35A_WIFI_STA_INLINE int y35a_wifi_sta_ie_iter_init(
    y35a_wifi_sta_ie_iter_t *it, const uint8_t *buf, size_t len)
{
    if (it == NULL)
        return Y35A_WIFI_STA_ERR_NULL;
    if (buf == NULL && len > 0u)
        return Y35A_WIFI_STA_ERR_NULL;
    it->buf = buf;
    it->len = len;
    it->pos = 0u;
    return Y35A_WIFI_STA_OK;
}

/* Returns 1 with the next IE, 0 at the end of the buffer, or a negative
 * error on a truncated header (ERR_TRUNC) or an IE whose length field
 * runs past the buffer end (ERR_IE_LEN). */
Y35A_WIFI_STA_INLINE int y35a_wifi_sta_ie_iter_next(
    y35a_wifi_sta_ie_iter_t *it, uint8_t *id, const uint8_t **data,
    uint8_t *data_len)
{
    uint8_t elen;
    if (it == NULL || id == NULL || data == NULL || data_len == NULL)
        return Y35A_WIFI_STA_ERR_NULL;
    if (it->pos >= it->len)
        return 0;
    if (it->len - it->pos < Y35A_WIFI_STA_IE_HDR_LEN)
        return Y35A_WIFI_STA_ERR_TRUNC;
    *id = it->buf[it->pos];
    elen = it->buf[it->pos + 1u];
    if ((size_t)elen > it->len - it->pos - Y35A_WIFI_STA_IE_HDR_LEN)
        return Y35A_WIFI_STA_ERR_IE_LEN;
    *data = it->buf + it->pos + Y35A_WIFI_STA_IE_HDR_LEN;
    *data_len = elen;
    it->pos += (size_t)Y35A_WIFI_STA_IE_HDR_LEN + (size_t)elen;
    return 1;
}

/* Returns 1 and the first matching IE, 0 when not present, negative on a
 * malformed IE chain. Every IE before the match is boundary-checked. */
Y35A_WIFI_STA_INLINE int y35a_wifi_sta_ie_find(const uint8_t *ies, size_t len,
    uint8_t id, const uint8_t **data, uint8_t *data_len)
{
    size_t pos = 0u;
    if (data == NULL || data_len == NULL)
        return Y35A_WIFI_STA_ERR_NULL;
    if (ies == NULL && len > 0u)
        return Y35A_WIFI_STA_ERR_NULL;
    *data = NULL;
    *data_len = 0u;
    while (pos < len) {
        uint8_t eid;
        uint8_t elen;
        if (len - pos < Y35A_WIFI_STA_IE_HDR_LEN)
            return Y35A_WIFI_STA_ERR_TRUNC;
        eid = ies[pos];
        elen = ies[pos + 1u];
        if ((size_t)elen > len - pos - Y35A_WIFI_STA_IE_HDR_LEN)
            return Y35A_WIFI_STA_ERR_IE_LEN;
        if (eid == id) {
            *data = ies + pos + Y35A_WIFI_STA_IE_HDR_LEN;
            *data_len = elen;
            return 1;
        }
        pos += (size_t)Y35A_WIFI_STA_IE_HDR_LEN + (size_t)elen;
    }
    return 0;
}

/* Appends one IE (id, length, body) at *pos. */
Y35A_WIFI_STA_INLINE int y35a_wifi_sta_ie_append(uint8_t *out, size_t out_cap,
    size_t *pos, uint8_t id, const uint8_t *data, uint8_t len)
{
    if (out == NULL || pos == NULL)
        return Y35A_WIFI_STA_ERR_NULL;
    if (data == NULL && len > 0u)
        return Y35A_WIFI_STA_ERR_NULL;
    if (*pos > out_cap || out_cap - *pos < (size_t)Y35A_WIFI_STA_IE_HDR_LEN + len)
        return Y35A_WIFI_STA_ERR_OVERFLOW;
    out[*pos] = id;
    out[*pos + 1u] = len;
    if (len > 0u)
        memcpy(out + *pos + Y35A_WIFI_STA_IE_HDR_LEN, data, len);
    *pos += (size_t)Y35A_WIFI_STA_IE_HDR_LEN + (size_t)len;
    return Y35A_WIFI_STA_OK;
}

/* ====================================================================== */
/* RSN IE                                                                 */
/* ====================================================================== */

#define Y35A_WIFI_STA_RSN_VERSION_1 1u
#define Y35A_WIFI_STA_RSN_MIN_LEN 2u
#define Y35A_WIFI_STA_RSN_SUITE_LEN 4u
#define Y35A_WIFI_STA_RSN_MAX_SUITES 8u
#define Y35A_WIFI_STA_RSN_MAX_PMKIDS 4u
#define Y35A_WIFI_STA_RSN_PMKID_LEN 16u
#define Y35A_WIFI_STA_RSN_SUITE_OUI_0 0x00u
#define Y35A_WIFI_STA_RSN_SUITE_OUI_1 0x0Fu
#define Y35A_WIFI_STA_RSN_SUITE_OUI_2 0xACu
#define Y35A_WIFI_STA_RSN_CIPHER_WEP40 1u
#define Y35A_WIFI_STA_RSN_CIPHER_TKIP 2u
#define Y35A_WIFI_STA_RSN_CIPHER_CCMP 4u
#define Y35A_WIFI_STA_RSN_CIPHER_WEP104 5u
#define Y35A_WIFI_STA_RSN_AKM_8021X 1u
#define Y35A_WIFI_STA_RSN_AKM_PSK 2u
#define Y35A_WIFI_STA_RSN_AKM_FT_8021X 3u
#define Y35A_WIFI_STA_RSN_AKM_FT_PSK 4u
#define Y35A_WIFI_STA_RSN_AKM_8021X_SHA256 5u
#define Y35A_WIFI_STA_RSN_AKM_PSK_SHA256 6u
#define Y35A_WIFI_STA_RSN_AKM_SAE 8u

typedef struct y35a_wifi_sta_rsn_info {
    uint8_t present;
    uint8_t group_cipher[4];
    uint8_t pairwise_count;
    uint8_t pairwise[Y35A_WIFI_STA_RSN_MAX_SUITES][4];
    uint8_t akm_count;
    uint8_t akm[Y35A_WIFI_STA_RSN_MAX_SUITES][4];
    uint16_t capabilities;
    uint8_t has_pmkid;
    uint8_t pmkid_count;
    uint8_t has_group_mgmt;
    uint8_t group_mgmt[4];
    uint8_t len;
    uint8_t trailing_len;
} y35a_wifi_sta_rsn_info_t;

Y35A_WIFI_STA_INLINE int y35a_wifi_sta_rsn_suite_is_rsn(const uint8_t suite[4])
{
    if (suite == NULL)
        return 0;
    return (suite[0] == Y35A_WIFI_STA_RSN_SUITE_OUI_0 &&
            suite[1] == Y35A_WIFI_STA_RSN_SUITE_OUI_1 &&
            suite[2] == Y35A_WIFI_STA_RSN_SUITE_OUI_2) ? 1 : 0;
}

Y35A_WIFI_STA_INLINE uint8_t y35a_wifi_sta_rsn_suite_type(const uint8_t suite[4])
{
    if (suite == NULL)
        return 0xFFu;
    return suite[3];
}

/* Parses the body of an RSN IE (id 48). Every field is boundary-checked
 * against len; the version must be 1; pairwise and AKM counts must be in
 * 1..Y35A_WIFI_STA_RSN_MAX_SUITES; PMKID count must be 0..4; any byte past
 * the mandatory fields is walked in order (PMKID list, group management
 * cipher suite) and the remainder is reported as trailing_len. */
Y35A_WIFI_STA_INLINE int y35a_wifi_sta_rsn_parse(const uint8_t *ie, size_t len,
                                                 y35a_wifi_sta_rsn_info_t *out)
{
    size_t off;
    uint16_t count;
    uint8_t i;

    if (ie == NULL || out == NULL)
        return Y35A_WIFI_STA_ERR_NULL;
    memset(out, 0, sizeof(*out));
    if (len < Y35A_WIFI_STA_RSN_MIN_LEN || len > 255u)
        return Y35A_WIFI_STA_ERR_RSN;
    if (y35a_wifi_sta_rd16le(ie) != Y35A_WIFI_STA_RSN_VERSION_1)
        return Y35A_WIFI_STA_ERR_RSN;
    off = 2u;
    if (len - off < Y35A_WIFI_STA_RSN_SUITE_LEN + 2u)
        return Y35A_WIFI_STA_ERR_RSN;
    memcpy(out->group_cipher, ie + off, Y35A_WIFI_STA_RSN_SUITE_LEN);
    off += Y35A_WIFI_STA_RSN_SUITE_LEN;
    count = y35a_wifi_sta_rd16le(ie + off);
    off += 2u;
    if (count == 0u || count > Y35A_WIFI_STA_RSN_MAX_SUITES)
        return Y35A_WIFI_STA_ERR_RSN;
    if ((size_t)count > (len - off) / Y35A_WIFI_STA_RSN_SUITE_LEN)
        return Y35A_WIFI_STA_ERR_RSN;
    out->pairwise_count = (uint8_t)count;
    for (i = 0; i < out->pairwise_count; ++i) {
        memcpy(out->pairwise[i], ie + off, Y35A_WIFI_STA_RSN_SUITE_LEN);
        off += Y35A_WIFI_STA_RSN_SUITE_LEN;
    }
    if (len - off < 2u)
        return Y35A_WIFI_STA_ERR_RSN;
    count = y35a_wifi_sta_rd16le(ie + off);
    off += 2u;
    if (count == 0u || count > Y35A_WIFI_STA_RSN_MAX_SUITES)
        return Y35A_WIFI_STA_ERR_RSN;
    if ((size_t)count > (len - off) / Y35A_WIFI_STA_RSN_SUITE_LEN)
        return Y35A_WIFI_STA_ERR_RSN;
    out->akm_count = (uint8_t)count;
    for (i = 0; i < out->akm_count; ++i) {
        memcpy(out->akm[i], ie + off, Y35A_WIFI_STA_RSN_SUITE_LEN);
        off += Y35A_WIFI_STA_RSN_SUITE_LEN;
    }
    if (len - off < 2u)
        return Y35A_WIFI_STA_ERR_RSN;
    out->capabilities = y35a_wifi_sta_rd16le(ie + off);
    off += 2u;
    if (off < len) {
        if (len - off < 2u)
            return Y35A_WIFI_STA_ERR_RSN;
        count = y35a_wifi_sta_rd16le(ie + off);
        off += 2u;
        if (count > Y35A_WIFI_STA_RSN_MAX_PMKIDS)
            return Y35A_WIFI_STA_ERR_RSN;
        if ((size_t)count * Y35A_WIFI_STA_RSN_PMKID_LEN > len - off)
            return Y35A_WIFI_STA_ERR_RSN;
        out->has_pmkid = 1u;
        out->pmkid_count = (uint8_t)count;
        off += (size_t)count * Y35A_WIFI_STA_RSN_PMKID_LEN;
    }
    if (off < len) {
        if (len - off < Y35A_WIFI_STA_RSN_SUITE_LEN)
            return Y35A_WIFI_STA_ERR_RSN;
        memcpy(out->group_mgmt, ie + off, Y35A_WIFI_STA_RSN_SUITE_LEN);
        out->has_group_mgmt = 1u;
        off += Y35A_WIFI_STA_RSN_SUITE_LEN;
    }
    out->len = (uint8_t)len;
    out->trailing_len = (uint8_t)(len - off);
    out->present = 1u;
    return Y35A_WIFI_STA_OK;
}

/* ====================================================================== */
/* Management frame parse result and decoders                             */
/* ====================================================================== */

typedef struct y35a_wifi_sta_parse_result {
    y35a_wifi_sta_mac_hdr_t hdr;
    const uint8_t *fixed;
    size_t fixed_len;
    const uint8_t *ies;
    size_t ies_len;
    uint8_t has_ssid;
    uint8_t ssid_len;
    uint8_t ssid[Y35A_WIFI_STA_IE_MAX_SSID_LEN];
    uint8_t rates_len;
    uint8_t rates[Y35A_WIFI_STA_MAX_RATES];
    uint8_t has_ds_param;
    uint8_t channel;
    uint8_t has_rsn;
    uint8_t wpa_present;
    uint8_t has_ht_cap;
    uint16_t ie_count;
    y35a_wifi_sta_rsn_info_t rsn;
} y35a_wifi_sta_parse_result_t;

/* Generic management frame parse: header + fixed parameters (by subtype)
 * + a strictly walked IE chain. Every IE boundary is validated before any
 * field is copied; duplicate SSID / DS / RSN IEs are rejected. */
Y35A_WIFI_STA_INLINE int y35a_wifi_sta_mgmt_parse(const uint8_t *buf,
    size_t len, int fcs_present, y35a_wifi_sta_parse_result_t *out)
{
    y35a_wifi_sta_mac_hdr_t hdr;
    int fixed_len;
    size_t body_len;
    size_t ies_len;
    size_t pos;
    uint16_t ie_count;
    int rc;

    if (buf == NULL || out == NULL)
        return Y35A_WIFI_STA_ERR_NULL;
    memset(out, 0, sizeof(*out));
    rc = y35a_wifi_sta_mac_hdr_parse_ex(buf, len, fcs_present, &hdr);
    if (rc != Y35A_WIFI_STA_OK)
        return rc;
    if (hdr.type != Y35A_WIFI_STA_TYPE_MGMT)
        return Y35A_WIFI_STA_ERR_FRAME;
    fixed_len = y35a_wifi_sta_mgmt_fixed_len(hdr.subtype);
    if (fixed_len < 0)
        return Y35A_WIFI_STA_ERR_FRAME;
    body_len = y35a_wifi_sta_mac_hdr_body_len(&hdr, len);
    if (body_len < (size_t)fixed_len)
        return Y35A_WIFI_STA_ERR_TRUNC;
    out->hdr = hdr;
    out->fixed = buf + hdr.hdr_len;
    out->fixed_len = (size_t)fixed_len;
    out->ies = buf + hdr.hdr_len + (size_t)fixed_len;
    ies_len = body_len - (size_t)fixed_len;
    out->ies_len = ies_len;
    pos = 0u;
    ie_count = 0u;
    while (pos < ies_len) {
        uint8_t id;
        uint8_t elen;
        const uint8_t *data;
        if (ies_len - pos < Y35A_WIFI_STA_IE_HDR_LEN)
            return Y35A_WIFI_STA_ERR_TRUNC;
        id = out->ies[pos];
        elen = out->ies[pos + 1u];
        if ((size_t)elen > ies_len - pos - Y35A_WIFI_STA_IE_HDR_LEN)
            return Y35A_WIFI_STA_ERR_IE_LEN;
        data = out->ies + pos + Y35A_WIFI_STA_IE_HDR_LEN;
        if (id == Y35A_WIFI_STA_IE_SSID) {
            if (out->has_ssid)
                return Y35A_WIFI_STA_ERR_IE;
            if (elen > Y35A_WIFI_STA_IE_MAX_SSID_LEN)
                return Y35A_WIFI_STA_ERR_SSID;
            out->has_ssid = 1u;
            out->ssid_len = elen;
            if (elen > 0u)
                memcpy(out->ssid, data, elen);
        } else if (id == Y35A_WIFI_STA_IE_SUPPORTED_RATES ||
                   id == Y35A_WIFI_STA_IE_EXTENDED_RATES) {
            if (elen == 0u || elen > Y35A_WIFI_STA_MAX_RATES_PER_IE)
                return Y35A_WIFI_STA_ERR_IE_LEN;
            if ((size_t)out->rates_len + (size_t)elen >
                Y35A_WIFI_STA_MAX_RATES)
                return Y35A_WIFI_STA_ERR_IE_LEN;
            memcpy(out->rates + out->rates_len, data, elen);
            out->rates_len = (uint8_t)(out->rates_len + elen);
        } else if (id == Y35A_WIFI_STA_IE_DS_PARAM) {
            if (elen != 1u)
                return Y35A_WIFI_STA_ERR_IE_LEN;
            if (out->has_ds_param)
                return Y35A_WIFI_STA_ERR_IE;
            if (data[0] < Y35A_WIFI_STA_DS_CHANNEL_MIN ||
                data[0] > Y35A_WIFI_STA_DS_CHANNEL_MAX)
                return Y35A_WIFI_STA_ERR_IE;
            out->has_ds_param = 1u;
            out->channel = data[0];
        } else if (id == Y35A_WIFI_STA_IE_RSN) {
            if (out->has_rsn)
                return Y35A_WIFI_STA_ERR_IE;
            rc = y35a_wifi_sta_rsn_parse(data, elen, &out->rsn);
            if (rc != Y35A_WIFI_STA_OK)
                return rc;
            out->has_rsn = 1u;
        } else if (id == Y35A_WIFI_STA_IE_HT_CAP) {
            if (elen != Y35A_WIFI_STA_HT_CAP_LEN)
                return Y35A_WIFI_STA_ERR_IE_LEN;
            out->has_ht_cap = 1u;
        } else if (id == Y35A_WIFI_STA_IE_VENDOR) {
            if (elen >= 4u && data[0] == 0x00u && data[1] == 0x50u &&
                data[2] == 0xF2u && data[3] == 0x01u)
                out->wpa_present = 1u;
        }
        pos += (size_t)Y35A_WIFI_STA_IE_HDR_LEN + (size_t)elen;
        ie_count += 1u;
    }
    out->ie_count = ie_count;
    return Y35A_WIFI_STA_OK;
}

/* Beacon / ProbeResp capability information bits. */
#define Y35A_WIFI_STA_CAP_ESS 0x0001u
#define Y35A_WIFI_STA_CAP_IBSS 0x0002u
#define Y35A_WIFI_STA_CAP_CF_POLL 0x0004u
#define Y35A_WIFI_STA_CAP_CF_POLL_REQ 0x0008u
#define Y35A_WIFI_STA_CAP_PRIVACY 0x0010u
#define Y35A_WIFI_STA_CAP_SHORT_PREAMBLE 0x0020u
#define Y35A_WIFI_STA_CAP_PBCC 0x0040u
#define Y35A_WIFI_STA_CAP_CHANNEL_AGILITY 0x0080u
#define Y35A_WIFI_STA_CAP_SPECTRUM_MGMT 0x0100u
#define Y35A_WIFI_STA_CAP_QOS 0x0200u
#define Y35A_WIFI_STA_CAP_SHORT_SLOT 0x0400u
#define Y35A_WIFI_STA_CAP_APSD 0x0800u
#define Y35A_WIFI_STA_CAP_RADIO_MEASUREMENT 0x1000u
#define Y35A_WIFI_STA_CAP_DSSS_OFDM 0x2000u
#define Y35A_WIFI_STA_CAP_DELAYED_BA 0x4000u
#define Y35A_WIFI_STA_CAP_IMMEDIATE_BA 0x8000u

typedef struct y35a_wifi_sta_beacon_info {
    y35a_wifi_sta_mac_hdr_t hdr;
    uint64_t timestamp;
    uint16_t beacon_interval;
    uint16_t capability;
    uint8_t bssid[6];
    uint8_t has_ssid;
    uint8_t ssid_len;
    uint8_t ssid[Y35A_WIFI_STA_IE_MAX_SSID_LEN];
    uint8_t rates_len;
    uint8_t rates[Y35A_WIFI_STA_MAX_RATES];
    uint8_t has_ds_param;
    uint8_t channel;
    uint8_t has_rsn;
    uint8_t wpa_present;
    uint8_t has_ht_cap;
    uint16_t ie_count;
    y35a_wifi_sta_rsn_info_t rsn;
} y35a_wifi_sta_beacon_info_t;

Y35A_WIFI_STA_INLINE int y35a_wifi_sta_beacon_decode(const uint8_t *buf,
    size_t len, int fcs_present, y35a_wifi_sta_beacon_info_t *out)
{
    y35a_wifi_sta_parse_result_t pr;
    int rc;

    if (buf == NULL || out == NULL)
        return Y35A_WIFI_STA_ERR_NULL;
    memset(out, 0, sizeof(*out));
    rc = y35a_wifi_sta_mgmt_parse(buf, len, fcs_present, &pr);
    if (rc != Y35A_WIFI_STA_OK)
        return rc;
    if (pr.hdr.subtype != Y35A_WIFI_STA_ST_BEACON &&
        pr.hdr.subtype != Y35A_WIFI_STA_ST_PROBE_RESP)
        return Y35A_WIFI_STA_ERR_FRAME;
    if (pr.fixed_len != 12u)
        return Y35A_WIFI_STA_ERR_FRAME;
    /* In Beacon and ProbeResp addr2 (TA) and addr3 (BSSID) are the BSSID. */
    if (!y35a_wifi_sta_mac_equal(pr.hdr.addr2, pr.hdr.addr3))
        return Y35A_WIFI_STA_ERR_ADDR;
    out->hdr = pr.hdr;
    out->timestamp = y35a_wifi_sta_rd64le(pr.fixed);
    out->beacon_interval = y35a_wifi_sta_rd16le(pr.fixed + 8u);
    out->capability = y35a_wifi_sta_rd16le(pr.fixed + 10u);
    y35a_wifi_sta_mac_copy(out->bssid, pr.hdr.addr3);
    out->has_ssid = pr.has_ssid;
    out->ssid_len = pr.ssid_len;
    if (pr.ssid_len > 0u)
        memcpy(out->ssid, pr.ssid, pr.ssid_len);
    out->rates_len = pr.rates_len;
    if (pr.rates_len > 0u)
        memcpy(out->rates, pr.rates, pr.rates_len);
    out->has_ds_param = pr.has_ds_param;
    out->channel = pr.channel;
    out->has_rsn = pr.has_rsn;
    out->rsn = pr.rsn;
    out->wpa_present = pr.wpa_present;
    out->has_ht_cap = pr.has_ht_cap;
    out->ie_count = pr.ie_count;
    return Y35A_WIFI_STA_OK;
}

typedef struct y35a_wifi_sta_auth_info {
    y35a_wifi_sta_mac_hdr_t hdr;
    uint16_t algorithm;
    uint16_t sequence;
    uint16_t status;
} y35a_wifi_sta_auth_info_t;

/* Authentication frame (subtype 11): algorithm LE16, transaction sequence
 * LE16, status LE16. Only Open System (0) and Shared Key (1) are accepted;
 * sequence must be 1..4. */
Y35A_WIFI_STA_INLINE int y35a_wifi_sta_auth_decode(const uint8_t *buf,
    size_t len, int fcs_present, y35a_wifi_sta_auth_info_t *out)
{
    y35a_wifi_sta_parse_result_t pr;
    int rc;

    if (buf == NULL || out == NULL)
        return Y35A_WIFI_STA_ERR_NULL;
    memset(out, 0, sizeof(*out));
    rc = y35a_wifi_sta_mgmt_parse(buf, len, fcs_present, &pr);
    if (rc != Y35A_WIFI_STA_OK)
        return rc;
    if (pr.hdr.subtype != Y35A_WIFI_STA_ST_AUTH || pr.fixed_len != 6u)
        return Y35A_WIFI_STA_ERR_FRAME;
    out->hdr = pr.hdr;
    out->algorithm = y35a_wifi_sta_rd16le(pr.fixed);
    out->sequence = y35a_wifi_sta_rd16le(pr.fixed + 2u);
    out->status = y35a_wifi_sta_rd16le(pr.fixed + 4u);
    if (out->algorithm > 1u)
        return Y35A_WIFI_STA_ERR_FRAME;
    if (out->sequence < 1u || out->sequence > 4u)
        return Y35A_WIFI_STA_ERR_FRAME;
    return Y35A_WIFI_STA_OK;
}

#define Y35A_WIFI_STA_AID_MASK 0x3FFFu
#define Y35A_WIFI_STA_AID_FIELD_MASK 0xC000u
#define Y35A_WIFI_STA_AID_MIN 1u
#define Y35A_WIFI_STA_AID_MAX 2007u

typedef struct y35a_wifi_sta_assoc_resp_info {
    y35a_wifi_sta_mac_hdr_t hdr;
    uint16_t capability;
    uint16_t status;
    uint16_t aid;
    uint8_t has_rsn;
    y35a_wifi_sta_rsn_info_t rsn;
} y35a_wifi_sta_assoc_resp_info_t;

/* Association / Reassociation Response: capability LE16, status LE16,
 * AID LE16. When status == 0 the AID field must carry bits 15-14 = 11 and
 * a value in 1..2007. */
Y35A_WIFI_STA_INLINE int y35a_wifi_sta_assoc_resp_decode(const uint8_t *buf,
    size_t len, int fcs_present, y35a_wifi_sta_assoc_resp_info_t *out)
{
    y35a_wifi_sta_parse_result_t pr;
    uint16_t raw_aid;
    int rc;

    if (buf == NULL || out == NULL)
        return Y35A_WIFI_STA_ERR_NULL;
    memset(out, 0, sizeof(*out));
    rc = y35a_wifi_sta_mgmt_parse(buf, len, fcs_present, &pr);
    if (rc != Y35A_WIFI_STA_OK)
        return rc;
    if ((pr.hdr.subtype != Y35A_WIFI_STA_ST_ASSOC_RESP &&
         pr.hdr.subtype != Y35A_WIFI_STA_ST_REASSOC_RESP) || pr.fixed_len != 6u)
        return Y35A_WIFI_STA_ERR_FRAME;
    out->hdr = pr.hdr;
    out->capability = y35a_wifi_sta_rd16le(pr.fixed);
    out->status = y35a_wifi_sta_rd16le(pr.fixed + 2u);
    raw_aid = y35a_wifi_sta_rd16le(pr.fixed + 4u);
    out->has_rsn = pr.has_rsn;
    out->rsn = pr.rsn;
    if (out->status == 0u) {
        if ((raw_aid & Y35A_WIFI_STA_AID_FIELD_MASK) !=
            Y35A_WIFI_STA_AID_FIELD_MASK)
            return Y35A_WIFI_STA_ERR_RESPONSE;
        out->aid = (uint16_t)(raw_aid & Y35A_WIFI_STA_AID_MASK);
        if (out->aid < Y35A_WIFI_STA_AID_MIN || out->aid > Y35A_WIFI_STA_AID_MAX)
            return Y35A_WIFI_STA_ERR_RESPONSE;
    } else {
        out->aid = 0u;
    }
    return Y35A_WIFI_STA_OK;
}

typedef struct y35a_wifi_sta_deauth_info {
    y35a_wifi_sta_mac_hdr_t hdr;
    uint16_t reason;
} y35a_wifi_sta_deauth_info_t;

/* Deauthentication / Disassociation: a single reason code LE16 (0 is
 * reserved and rejected). */
Y35A_WIFI_STA_INLINE int y35a_wifi_sta_deauth_decode(const uint8_t *buf,
    size_t len, int fcs_present, y35a_wifi_sta_deauth_info_t *out)
{
    y35a_wifi_sta_parse_result_t pr;
    int rc;

    if (buf == NULL || out == NULL)
        return Y35A_WIFI_STA_ERR_NULL;
    memset(out, 0, sizeof(*out));
    rc = y35a_wifi_sta_mgmt_parse(buf, len, fcs_present, &pr);
    if (rc != Y35A_WIFI_STA_OK)
        return rc;
    if ((pr.hdr.subtype != Y35A_WIFI_STA_ST_DEAUTH &&
         pr.hdr.subtype != Y35A_WIFI_STA_ST_DISASSOC) || pr.fixed_len != 2u)
        return Y35A_WIFI_STA_ERR_FRAME;
    out->hdr = pr.hdr;
    out->reason = y35a_wifi_sta_rd16le(pr.fixed);
    if (out->reason == 0u)
        return Y35A_WIFI_STA_ERR_FRAME;
    return Y35A_WIFI_STA_OK;
}

/* ====================================================================== */
/* Frame builders                                                         */
/* ====================================================================== */

Y35A_WIFI_STA_INLINE int y35a_wifi_sta_build_mgmt_hdr(uint8_t *out,
    size_t out_cap, uint8_t subtype, const uint8_t *addr1,
    const uint8_t *addr2, const uint8_t *addr3, uint16_t seq_ctrl,
    size_t *out_len)
{
    uint16_t fc;
    if (out == NULL || addr1 == NULL || addr2 == NULL || addr3 == NULL ||
        out_len == NULL)
        return Y35A_WIFI_STA_ERR_NULL;
    if (out_cap < Y35A_WIFI_STA_MAC_HDR_LEN)
        return Y35A_WIFI_STA_ERR_OVERFLOW;
    if (subtype > 15u)
        return Y35A_WIFI_STA_ERR_ARG;
    if (y35a_wifi_sta_mac_is_zero(addr2))
        return Y35A_WIFI_STA_ERR_ADDR;
    fc = (uint16_t)(((uint16_t)subtype << Y35A_WIFI_STA_FC_SUBTYPE_SHIFT) |
                    ((uint16_t)Y35A_WIFI_STA_TYPE_MGMT <<
                     Y35A_WIFI_STA_FC_TYPE_SHIFT));
    y35a_wifi_sta_wr16le(out, fc);
    y35a_wifi_sta_wr16le(out + 2u, 0u);
    memcpy(out + 4u, addr1, 6u);
    memcpy(out + 10u, addr2, 6u);
    memcpy(out + 16u, addr3, 6u);
    y35a_wifi_sta_wr16le(out + 22u, seq_ctrl);
    *out_len = Y35A_WIFI_STA_MAC_HDR_LEN;
    return Y35A_WIFI_STA_OK;
}

Y35A_WIFI_STA_INLINE int y35a_wifi_sta_build_probe_req(uint8_t *out,
    size_t out_cap, const uint8_t *sa, const uint8_t *ssid, uint8_t ssid_len,
    const uint8_t *rates, uint8_t rates_len, uint16_t seq_ctrl,
    size_t *out_len)
{
    uint8_t bcast[6];
    size_t pos;
    int rc;

    if (out == NULL || sa == NULL || out_len == NULL)
        return Y35A_WIFI_STA_ERR_NULL;
    if (ssid == NULL && ssid_len > 0u)
        return Y35A_WIFI_STA_ERR_NULL;
    if (rates == NULL && rates_len > 0u)
        return Y35A_WIFI_STA_ERR_NULL;
    if (ssid_len > Y35A_WIFI_STA_IE_MAX_SSID_LEN)
        return Y35A_WIFI_STA_ERR_SSID;
    if (rates_len > Y35A_WIFI_STA_MAX_RATES_PER_IE)
        return Y35A_WIFI_STA_ERR_ARG;
    memset(bcast, 0xFF, sizeof(bcast));
    rc = y35a_wifi_sta_build_mgmt_hdr(out, out_cap, Y35A_WIFI_STA_ST_PROBE_REQ,
                                      bcast, sa, bcast, seq_ctrl, &pos);
    if (rc != Y35A_WIFI_STA_OK)
        return rc;
    rc = y35a_wifi_sta_ie_append(out, out_cap, &pos, Y35A_WIFI_STA_IE_SSID,
                                 ssid, ssid_len);
    if (rc != Y35A_WIFI_STA_OK)
        return rc;
    rc = y35a_wifi_sta_ie_append(out, out_cap, &pos,
                                 Y35A_WIFI_STA_IE_SUPPORTED_RATES, rates,
                                 rates_len);
    if (rc != Y35A_WIFI_STA_OK)
        return rc;
    *out_len = pos;
    return Y35A_WIFI_STA_OK;
}

Y35A_WIFI_STA_INLINE int y35a_wifi_sta_build_auth(uint8_t *out, size_t out_cap,
    const uint8_t *ra, const uint8_t *ta, const uint8_t *bssid, uint16_t alg,
    uint16_t seq, uint16_t status, uint16_t seq_ctrl, size_t *out_len)
{
    size_t pos;
    int rc;

    if (out == NULL || ra == NULL || ta == NULL || bssid == NULL ||
        out_len == NULL)
        return Y35A_WIFI_STA_ERR_NULL;
    if (out_cap < Y35A_WIFI_STA_MAC_HDR_LEN + 6u)
        return Y35A_WIFI_STA_ERR_OVERFLOW;
    rc = y35a_wifi_sta_build_mgmt_hdr(out, out_cap, Y35A_WIFI_STA_ST_AUTH,
                                      ra, ta, bssid, seq_ctrl, &pos);
    if (rc != Y35A_WIFI_STA_OK)
        return rc;
    y35a_wifi_sta_wr16le(out + pos, alg);
    y35a_wifi_sta_wr16le(out + pos + 2u, seq);
    y35a_wifi_sta_wr16le(out + pos + 4u, status);
    *out_len = pos + 6u;
    return Y35A_WIFI_STA_OK;
}

Y35A_WIFI_STA_INLINE int y35a_wifi_sta_build_assoc_req(uint8_t *out,
    size_t out_cap, const uint8_t *sa, const uint8_t *bssid,
    uint16_t capability, uint16_t listen_interval, const uint8_t *ssid,
    uint8_t ssid_len, const uint8_t *rates, uint8_t rates_len,
    const uint8_t *rsn_ie, size_t rsn_ie_len, uint16_t seq_ctrl,
    size_t *out_len)
{
    size_t pos;
    int rc;

    if (out == NULL || sa == NULL || bssid == NULL || out_len == NULL)
        return Y35A_WIFI_STA_ERR_NULL;
    if (ssid == NULL && ssid_len > 0u)
        return Y35A_WIFI_STA_ERR_NULL;
    if (rates == NULL && rates_len > 0u)
        return Y35A_WIFI_STA_ERR_NULL;
    if (ssid_len > Y35A_WIFI_STA_IE_MAX_SSID_LEN)
        return Y35A_WIFI_STA_ERR_SSID;
    if (rates_len > Y35A_WIFI_STA_MAX_RATES_PER_IE)
        return Y35A_WIFI_STA_ERR_ARG;
    if (rsn_ie != NULL || rsn_ie_len > 0u) {
        if (rsn_ie == NULL || rsn_ie_len < Y35A_WIFI_STA_IE_HDR_LEN ||
            rsn_ie_len > 255u + Y35A_WIFI_STA_IE_HDR_LEN)
            return Y35A_WIFI_STA_ERR_ARG;
        if (rsn_ie[0] != Y35A_WIFI_STA_IE_RSN ||
            (size_t)rsn_ie[1] + Y35A_WIFI_STA_IE_HDR_LEN != rsn_ie_len)
            return Y35A_WIFI_STA_ERR_ARG;
    }
    rc = y35a_wifi_sta_build_mgmt_hdr(out, out_cap, Y35A_WIFI_STA_ST_ASSOC_REQ,
                                      bssid, sa, bssid, seq_ctrl, &pos);
    if (rc != Y35A_WIFI_STA_OK)
        return rc;
    if (out_cap < pos + 4u)
        return Y35A_WIFI_STA_ERR_OVERFLOW;
    y35a_wifi_sta_wr16le(out + pos, capability);
    y35a_wifi_sta_wr16le(out + pos + 2u, listen_interval);
    pos += 4u;
    rc = y35a_wifi_sta_ie_append(out, out_cap, &pos, Y35A_WIFI_STA_IE_SSID,
                                 ssid, ssid_len);
    if (rc != Y35A_WIFI_STA_OK)
        return rc;
    rc = y35a_wifi_sta_ie_append(out, out_cap, &pos,
                                 Y35A_WIFI_STA_IE_SUPPORTED_RATES, rates,
                                 rates_len);
    if (rc != Y35A_WIFI_STA_OK)
        return rc;
    if (rsn_ie_len > 0u) {
        if (out_cap - pos < rsn_ie_len)
            return Y35A_WIFI_STA_ERR_OVERFLOW;
        memcpy(out + pos, rsn_ie, rsn_ie_len);
        pos += rsn_ie_len;
    }
    *out_len = pos;
    return Y35A_WIFI_STA_OK;
}

Y35A_WIFI_STA_INLINE int y35a_wifi_sta_build_deauth(uint8_t *out,
    size_t out_cap, const uint8_t *sa, const uint8_t *bssid, uint16_t reason,
    uint16_t seq_ctrl, size_t *out_len)
{
    size_t pos;
    int rc;

    if (out == NULL || sa == NULL || bssid == NULL || out_len == NULL)
        return Y35A_WIFI_STA_ERR_NULL;
    if (reason == 0u)
        return Y35A_WIFI_STA_ERR_ARG;
    if (out_cap < Y35A_WIFI_STA_MAC_HDR_LEN + 2u)
        return Y35A_WIFI_STA_ERR_OVERFLOW;
    rc = y35a_wifi_sta_build_mgmt_hdr(out, out_cap, Y35A_WIFI_STA_ST_DEAUTH,
                                      bssid, sa, bssid, seq_ctrl, &pos);
    if (rc != Y35A_WIFI_STA_OK)
        return rc;
    y35a_wifi_sta_wr16le(out + pos, reason);
    *out_len = pos + 2u;
    return Y35A_WIFI_STA_OK;
}

/* 802.11 Null Data frame (subtype 4, ToDS, no body) with optional PwrMgmt. */
Y35A_WIFI_STA_INLINE int y35a_wifi_sta_build_null_data(uint8_t *out,
    size_t out_cap, const uint8_t *ra, const uint8_t *ta,
    const uint8_t *bssid, uint8_t pwr_mgmt, uint16_t duration,
    uint16_t seq_ctrl, size_t *out_len)
{
    uint16_t fc;
    if (out == NULL || ra == NULL || ta == NULL || bssid == NULL ||
        out_len == NULL)
        return Y35A_WIFI_STA_ERR_NULL;
    if (out_cap < Y35A_WIFI_STA_MAC_HDR_LEN)
        return Y35A_WIFI_STA_ERR_OVERFLOW;
    if (y35a_wifi_sta_mac_is_zero(ta))
        return Y35A_WIFI_STA_ERR_ADDR;
    fc = (uint16_t)(((uint16_t)Y35A_WIFI_STA_ST_NULL_DATA <<
                     Y35A_WIFI_STA_FC_SUBTYPE_SHIFT) |
                    ((uint16_t)Y35A_WIFI_STA_TYPE_DATA <<
                     Y35A_WIFI_STA_FC_TYPE_SHIFT) |
                    Y35A_WIFI_STA_FC_TO_DS);
    if (pwr_mgmt != 0u)
        fc = (uint16_t)(fc | Y35A_WIFI_STA_FC_PWR_MGMT);
    y35a_wifi_sta_wr16le(out, fc);
    y35a_wifi_sta_wr16le(out + 2u, duration);
    memcpy(out + 4u, ra, 6u);
    memcpy(out + 10u, ta, 6u);
    memcpy(out + 16u, bssid, 6u);
    y35a_wifi_sta_wr16le(out + 22u, seq_ctrl);
    *out_len = Y35A_WIFI_STA_MAC_HDR_LEN;
    return Y35A_WIFI_STA_OK;
}

/* ====================================================================== */
/* BSS table (caller-owned, fixed size)                                   */
/* ====================================================================== */

#define Y35A_WIFI_STA_BSS_MAX 16u

typedef struct y35a_wifi_sta_bss_entry {
    uint8_t bssid[6];
    uint8_t has_ssid;
    uint8_t ssid_len;
    uint8_t ssid[Y35A_WIFI_STA_IE_MAX_SSID_LEN];
    uint8_t channel;
    uint8_t rates_len;
    uint8_t rates[Y35A_WIFI_STA_MAX_RATES];
    uint8_t has_rsn;
    uint8_t rsn_version_ok;
    uint8_t group_cipher[4];
    uint8_t pairwise_count;
    uint8_t pairwise[4];
    uint8_t akm_count;
    uint8_t akm[4];
    uint8_t wpa_present;
    uint8_t has_ht_cap;
    uint8_t seen_count;
    uint16_t capability;
    uint16_t beacon_interval;
    int16_t rssi;
} y35a_wifi_sta_bss_entry_t;

typedef struct y35a_wifi_sta_bss_table {
    y35a_wifi_sta_bss_entry_t entries[Y35A_WIFI_STA_BSS_MAX];
    uint8_t count;
    uint8_t sorted;
} y35a_wifi_sta_bss_table_t;

Y35A_WIFI_STA_INLINE void y35a_wifi_sta_bss_table_init(
    y35a_wifi_sta_bss_table_t *t)
{
    if (t == NULL)
        return;
    memset(t, 0, sizeof(*t));
}

/* Stable insertion sort, highest RSSI first (entries with equal RSSI keep
 * their previous relative order). */
Y35A_WIFI_STA_INLINE void y35a_wifi_sta_bss_table_sort(
    y35a_wifi_sta_bss_table_t *t)
{
    uint8_t i;
    if (t == NULL)
        return;
    for (i = 1u; i < t->count; ++i) {
        y35a_wifi_sta_bss_entry_t key = t->entries[i];
        uint8_t j = i;
        while (j > 0u && t->entries[j - 1u].rssi < key.rssi) {
            t->entries[j] = t->entries[j - 1u];
            --j;
        }
        t->entries[j] = key;
    }
    t->sorted = 1u;
}

/* Inserts or refreshes one BSS. An entry with the same BSSID is replaced
 * in place and seen_count is incremented (saturating at 255); a new BSSID
 * when the table is full returns ERR_FULL. The table stays RSSI-sorted. */
Y35A_WIFI_STA_INLINE int y35a_wifi_sta_bss_table_insert(
    y35a_wifi_sta_bss_table_t *t, const y35a_wifi_sta_bss_entry_t *e)
{
    uint8_t i;
    if (t == NULL || e == NULL)
        return Y35A_WIFI_STA_ERR_NULL;
    if (y35a_wifi_sta_mac_classify(e->bssid) != Y35A_WIFI_STA_MAC_UNICAST)
        return Y35A_WIFI_STA_ERR_ADDR;
    if (e->ssid_len > Y35A_WIFI_STA_IE_MAX_SSID_LEN)
        return Y35A_WIFI_STA_ERR_SSID;
    if (e->rates_len > Y35A_WIFI_STA_MAX_RATES)
        return Y35A_WIFI_STA_ERR_ARG;
    if (e->rssi > 0 || e->rssi < -128)
        return Y35A_WIFI_STA_ERR_ARG;
    for (i = 0u; i < t->count; ++i) {
        if (y35a_wifi_sta_mac_equal(t->entries[i].bssid, e->bssid)) {
            y35a_wifi_sta_bss_entry_t merged = *e;
            if (t->entries[i].seen_count < 255u)
                merged.seen_count = (uint8_t)(t->entries[i].seen_count + 1u);
            else
                merged.seen_count = 255u;
            t->entries[i] = merged;
            y35a_wifi_sta_bss_table_sort(t);
            return Y35A_WIFI_STA_OK;
        }
    }
    if (t->count >= Y35A_WIFI_STA_BSS_MAX)
        return Y35A_WIFI_STA_ERR_FULL;
    t->entries[t->count] = *e;
    t->count = (uint8_t)(t->count + 1u);
    y35a_wifi_sta_bss_table_sort(t);
    return Y35A_WIFI_STA_OK;
}

/* Returns the index of the entry, or ERR_NOT_FOUND. */
Y35A_WIFI_STA_INLINE int y35a_wifi_sta_bss_table_find(
    const y35a_wifi_sta_bss_table_t *t, const uint8_t *bssid)
{
    uint8_t i;
    if (t == NULL || bssid == NULL)
        return Y35A_WIFI_STA_ERR_NULL;
    for (i = 0u; i < t->count; ++i) {
        if (y35a_wifi_sta_mac_equal(t->entries[i].bssid, bssid))
            return (int)i;
    }
    return Y35A_WIFI_STA_ERR_NOT_FOUND;
}

Y35A_WIFI_STA_INLINE const y35a_wifi_sta_bss_entry_t *
y35a_wifi_sta_bss_table_best(const y35a_wifi_sta_bss_table_t *t)
{
    if (t == NULL || t->count == 0u)
        return NULL;
    return &t->entries[0];
}

/* Builds a BSS entry from a decoded Beacon / ProbeResp plus the RSSI the
 * caller measured. rssi must be in [-128, 0] dBm. */
Y35A_WIFI_STA_INLINE int y35a_wifi_sta_bss_from_beacon(
    const y35a_wifi_sta_beacon_info_t *b, int16_t rssi,
    y35a_wifi_sta_bss_entry_t *e)
{
    if (b == NULL || e == NULL)
        return Y35A_WIFI_STA_ERR_NULL;
    memset(e, 0, sizeof(*e));
    if (y35a_wifi_sta_mac_classify(b->bssid) != Y35A_WIFI_STA_MAC_UNICAST)
        return Y35A_WIFI_STA_ERR_ADDR;
    if (rssi > 0 || rssi < -128)
        return Y35A_WIFI_STA_ERR_ARG;
    y35a_wifi_sta_mac_copy(e->bssid, b->bssid);
    e->has_ssid = b->has_ssid;
    e->ssid_len = b->ssid_len;
    if (b->ssid_len > 0u)
        memcpy(e->ssid, b->ssid, b->ssid_len);
    e->rates_len = b->rates_len;
    if (b->rates_len > 0u)
        memcpy(e->rates, b->rates, b->rates_len);
    e->channel = (b->has_ds_param != 0u) ? b->channel : 0u;
    e->has_rsn = b->has_rsn;
    if (b->has_rsn) {
        e->rsn_version_ok = 1u;
        memcpy(e->group_cipher, b->rsn.group_cipher, 4u);
        e->pairwise_count = b->rsn.pairwise_count;
        if (b->rsn.pairwise_count > 0u)
            memcpy(e->pairwise, b->rsn.pairwise[0], 4u);
        e->akm_count = b->rsn.akm_count;
        if (b->rsn.akm_count > 0u)
            memcpy(e->akm, b->rsn.akm[0], 4u);
    }
    e->wpa_present = b->wpa_present;
    e->has_ht_cap = b->has_ht_cap;
    e->capability = b->capability;
    e->beacon_interval = b->beacon_interval;
    e->rssi = rssi;
    e->seen_count = 1u;
    return Y35A_WIFI_STA_OK;
}

/* ====================================================================== */
/* EAPOL-Key (802.1X)                                                     */
/* ====================================================================== */

#define Y35A_WIFI_STA_EAPOL_HDR_LEN 4u
#define Y35A_WIFI_STA_EAPOL_KEY_HDR_LEN 99u
#define Y35A_WIFI_STA_EAPOL_TYPE_EAPOL_KEY 3u
#define Y35A_WIFI_STA_EAPOL_DESC_RSN 2u
#define Y35A_WIFI_STA_EAPOL_DESC_WPA 254u
#define Y35A_WIFI_STA_EAPOL_VERSION_1 1u
#define Y35A_WIFI_STA_EAPOL_VERSION_2 2u
#define Y35A_WIFI_STA_EAPOL_KI_VERSION_MASK 0x0007u
#define Y35A_WIFI_STA_EAPOL_KI_PAIRWISE 0x0008u
#define Y35A_WIFI_STA_EAPOL_KI_INSTALL 0x0040u
#define Y35A_WIFI_STA_EAPOL_KI_ACK 0x0080u
#define Y35A_WIFI_STA_EAPOL_KI_MIC 0x0100u
#define Y35A_WIFI_STA_EAPOL_KI_SECURE 0x0200u
#define Y35A_WIFI_STA_EAPOL_KI_ERROR 0x0400u
#define Y35A_WIFI_STA_EAPOL_KI_REQUEST 0x0800u
#define Y35A_WIFI_STA_EAPOL_KI_ENCRYPTED 0x1000u
#define Y35A_WIFI_STA_EAPOL_KI_SMK 0x2000u
#define Y35A_WIFI_STA_EAPOL_NONCE_LEN 32u
#define Y35A_WIFI_STA_EAPOL_IV_LEN 16u
#define Y35A_WIFI_STA_EAPOL_RSC_LEN 8u
#define Y35A_WIFI_STA_EAPOL_ID_LEN 8u
#define Y35A_WIFI_STA_EAPOL_MIC_LEN 16u
#define Y35A_WIFI_STA_EAPOL_REPLAY_LEN 8u

typedef struct y35a_wifi_sta_eapol_key {
    uint8_t version;
    uint8_t type;
    uint16_t body_len;
    uint8_t descriptor_type;
    uint16_t key_info;
    uint16_t key_len;
    uint8_t replay[8];
    uint8_t nonce[32];
    uint8_t iv[16];
    uint8_t rsc[8];
    uint8_t key_id[8];
    uint8_t mic[16];
    uint16_t key_data_len;
    const uint8_t *key_data;
    size_t total_len;
} y35a_wifi_sta_eapol_key_t;

/* Decodes one EAPOL-Key frame. The 802.1X body length must equal
 * frame_len - 4 exactly and key_data_len must equal body_len - 95, so a
 * trailing byte or a short key data field is rejected with ERR_LEN. */
Y35A_WIFI_STA_INLINE int y35a_wifi_sta_eapol_key_decode(const uint8_t *buf,
    size_t len, y35a_wifi_sta_eapol_key_t *out)
{
    uint16_t body_len;
    uint16_t key_data_len;

    if (buf == NULL || out == NULL)
        return Y35A_WIFI_STA_ERR_NULL;
    memset(out, 0, sizeof(*out));
    if (len < Y35A_WIFI_STA_EAPOL_KEY_HDR_LEN)
        return Y35A_WIFI_STA_ERR_TRUNC;
    if (len > Y35A_WIFI_STA_EAPOL_HDR_LEN + 0xFFFFu)
        return Y35A_WIFI_STA_ERR_LEN;
    if (buf[0] != Y35A_WIFI_STA_EAPOL_VERSION_1 &&
        buf[0] != Y35A_WIFI_STA_EAPOL_VERSION_2)
        return Y35A_WIFI_STA_ERR_FRAME;
    if (buf[1] != Y35A_WIFI_STA_EAPOL_TYPE_EAPOL_KEY)
        return Y35A_WIFI_STA_ERR_FRAME;
    body_len = y35a_wifi_sta_rd16be(buf + 2u);
    if (body_len < Y35A_WIFI_STA_EAPOL_KEY_HDR_LEN -
                    Y35A_WIFI_STA_EAPOL_HDR_LEN)
        return Y35A_WIFI_STA_ERR_LEN;
    if ((size_t)body_len != len - Y35A_WIFI_STA_EAPOL_HDR_LEN)
        return Y35A_WIFI_STA_ERR_LEN;
    if (buf[4] != Y35A_WIFI_STA_EAPOL_DESC_RSN &&
        buf[4] != Y35A_WIFI_STA_EAPOL_DESC_WPA)
        return Y35A_WIFI_STA_ERR_FRAME;
    out->version = buf[0];
    out->type = buf[1];
    out->body_len = body_len;
    out->descriptor_type = buf[4];
    out->key_info = y35a_wifi_sta_rd16be(buf + 5u);
    out->key_len = y35a_wifi_sta_rd16be(buf + 7u);
    memcpy(out->replay, buf + 9u, Y35A_WIFI_STA_EAPOL_REPLAY_LEN);
    memcpy(out->nonce, buf + 17u, Y35A_WIFI_STA_EAPOL_NONCE_LEN);
    memcpy(out->iv, buf + 49u, Y35A_WIFI_STA_EAPOL_IV_LEN);
    memcpy(out->rsc, buf + 65u, Y35A_WIFI_STA_EAPOL_RSC_LEN);
    memcpy(out->key_id, buf + 73u, Y35A_WIFI_STA_EAPOL_ID_LEN);
    memcpy(out->mic, buf + 81u, Y35A_WIFI_STA_EAPOL_MIC_LEN);
    key_data_len = y35a_wifi_sta_rd16be(buf + 97u);
    if ((size_t)Y35A_WIFI_STA_EAPOL_KEY_HDR_LEN + (size_t)key_data_len != len)
        return Y35A_WIFI_STA_ERR_LEN;
    out->key_data_len = key_data_len;
    out->key_data = buf + Y35A_WIFI_STA_EAPOL_KEY_HDR_LEN;
    out->total_len = len;
    return Y35A_WIFI_STA_OK;
}

Y35A_WIFI_STA_INLINE int y35a_wifi_sta_eapol_key_encode(
    const y35a_wifi_sta_eapol_key_t *k, uint8_t *out, size_t out_cap,
    size_t *out_len)
{
    size_t total;
    if (k == NULL || out == NULL || out_len == NULL)
        return Y35A_WIFI_STA_ERR_NULL;
    if (k->key_data == NULL && k->key_data_len > 0u)
        return Y35A_WIFI_STA_ERR_NULL;
    total = (size_t)Y35A_WIFI_STA_EAPOL_KEY_HDR_LEN + (size_t)k->key_data_len;
    if (out_cap < total)
        return Y35A_WIFI_STA_ERR_OVERFLOW;
    if (k->version != Y35A_WIFI_STA_EAPOL_VERSION_1 &&
        k->version != Y35A_WIFI_STA_EAPOL_VERSION_2)
        return Y35A_WIFI_STA_ERR_ARG;
    if (k->descriptor_type != Y35A_WIFI_STA_EAPOL_DESC_RSN &&
        k->descriptor_type != Y35A_WIFI_STA_EAPOL_DESC_WPA)
        return Y35A_WIFI_STA_ERR_ARG;
    out[0] = k->version;
    out[1] = Y35A_WIFI_STA_EAPOL_TYPE_EAPOL_KEY;
    y35a_wifi_sta_wr16be(out + 2u,
        (uint16_t)(total - Y35A_WIFI_STA_EAPOL_HDR_LEN));
    out[4] = k->descriptor_type;
    y35a_wifi_sta_wr16be(out + 5u, k->key_info);
    y35a_wifi_sta_wr16be(out + 7u, k->key_len);
    memcpy(out + 9u, k->replay, Y35A_WIFI_STA_EAPOL_REPLAY_LEN);
    memcpy(out + 17u, k->nonce, Y35A_WIFI_STA_EAPOL_NONCE_LEN);
    memcpy(out + 49u, k->iv, Y35A_WIFI_STA_EAPOL_IV_LEN);
    memcpy(out + 65u, k->rsc, Y35A_WIFI_STA_EAPOL_RSC_LEN);
    memcpy(out + 73u, k->key_id, Y35A_WIFI_STA_EAPOL_ID_LEN);
    memcpy(out + 81u, k->mic, Y35A_WIFI_STA_EAPOL_MIC_LEN);
    y35a_wifi_sta_wr16be(out + 97u, k->key_data_len);
    if (k->key_data_len > 0u)
        memcpy(out + Y35A_WIFI_STA_EAPOL_KEY_HDR_LEN, k->key_data,
               k->key_data_len);
    *out_len = total;
    return Y35A_WIFI_STA_OK;
}

/* Big-endian 8-byte replay counter comparison: 1 when a > b. */
Y35A_WIFI_STA_INLINE int y35a_wifi_sta_eapol_replay_greater(
    const uint8_t a[8], const uint8_t b[8])
{
    int i;
    if (a == NULL || b == NULL)
        return 0;
    for (i = 0; i < 8; ++i) {
        if (a[i] > b[i])
            return 1;
        if (a[i] < b[i])
            return 0;
    }
    return 0;
}

/* ====================================================================== */
/* 802.3 Ethernet <-> 802.11 Data                                         */
/* ====================================================================== */

#define Y35A_WIFI_STA_ETH_HDR_LEN 14u
#define Y35A_WIFI_STA_LLC_SNAP_LEN 8u
#define Y35A_WIFI_STA_ETHERTYPE_MIN 0x0600u
#define Y35A_WIFI_STA_ETHERTYPE_IPV4 0x0800u
#define Y35A_WIFI_STA_ETHERTYPE_ARP 0x0806u
#define Y35A_WIFI_STA_ETHERTYPE_IPV6 0x86DDu
#define Y35A_WIFI_STA_ETHERTYPE_EAPOL 0x888Eu
#define Y35A_WIFI_STA_ETHERNET_MAX_PAYLOAD \
    (Y35A_WIFI_STA_MAX_MSDU_LEN - Y35A_WIFI_STA_LLC_SNAP_LEN)

typedef struct y35a_wifi_sta_tx_params {
    uint8_t to_ds;
    uint8_t from_ds;
    uint8_t protected_frame;
    uint8_t qos;
    uint8_t tid;
    uint8_t pwr_mgmt;
    uint16_t duration;
    uint16_t seq_ctrl;
    uint8_t ra[6];
    uint8_t ta[6];
} y35a_wifi_sta_tx_params_t;

/* Writes the 8-byte RFC1042 LLC/SNAP header: AA AA 03 00 00 00 + BE16. */
Y35A_WIFI_STA_INLINE int y35a_wifi_sta_llc_snap_build(uint8_t *out,
    size_t out_cap, uint16_t ethertype_be)
{
    if (out == NULL)
        return Y35A_WIFI_STA_ERR_NULL;
    if (out_cap < Y35A_WIFI_STA_LLC_SNAP_LEN)
        return Y35A_WIFI_STA_ERR_OVERFLOW;
    if (ethertype_be < Y35A_WIFI_STA_ETHERTYPE_MIN)
        return Y35A_WIFI_STA_ERR_ETHERTYPE;
    out[0] = 0xAAu;
    out[1] = 0xAAu;
    out[2] = 0x03u;
    out[3] = 0x00u;
    out[4] = 0x00u;
    out[5] = 0x00u;
    y35a_wifi_sta_wr16be(out + 6u, ethertype_be);
    return Y35A_WIFI_STA_OK;
}

/* Checks the RFC1042 LLC/SNAP header and returns the EtherType. A field
 * below 0x0600 is a length, not an EtherType, and returns ERR_ETHERTYPE. */
Y35A_WIFI_STA_INLINE int y35a_wifi_sta_llc_snap_check(const uint8_t *buf,
    size_t len, uint16_t *ethertype_be)
{
    uint16_t et;
    if (buf == NULL || ethertype_be == NULL)
        return Y35A_WIFI_STA_ERR_NULL;
    if (len < Y35A_WIFI_STA_LLC_SNAP_LEN)
        return Y35A_WIFI_STA_ERR_TRUNC;
    if (buf[0] != 0xAAu || buf[1] != 0xAAu || buf[2] != 0x03u ||
        buf[3] != 0x00u || buf[4] != 0x00u || buf[5] != 0x00u)
        return Y35A_WIFI_STA_ERR_LLC;
    et = y35a_wifi_sta_rd16be(buf + 6u);
    if (et < Y35A_WIFI_STA_ETHERTYPE_MIN)
        return Y35A_WIFI_STA_ERR_ETHERTYPE;
    *ethertype_be = et;
    return Y35A_WIFI_STA_OK;
}

/* 802.3 frame -> 802.11 Data frame.
 * Address mapping:
 *   ToDS=1 FromDS=0 : addr1=ra(BSSID)  addr2=SA(eth src) addr3=DA(eth dst)
 *   ToDS=0 FromDS=1 : addr1=DA(eth dst) addr2=ra(BSSID)  addr3=SA(eth src)
 *   ToDS=0 FromDS=0 : addr1=DA(eth dst) addr2=SA(eth src) addr3=ra(BSSID)
 *   ToDS=1 FromDS=1 : addr1=ra addr2=ta addr3=DA(eth dst) addr4=SA(eth src)
 * The Ethernet payload is limited to 2296 B so that LLC/SNAP + payload
 * fits the 2304 B MSDU. EtherType must be >= 0x0600. */
Y35A_WIFI_STA_INLINE int y35a_wifi_sta_eth_to_80211(const uint8_t *eth,
    size_t eth_len, const y35a_wifi_sta_tx_params_t *p, uint8_t *out,
    size_t out_cap, size_t *out_len)
{
    uint16_t fc;
    uint16_t ethertype;
    size_t hdr_len;
    size_t payload_len;
    size_t total;
    size_t pos;
    uint8_t addr1[6];
    uint8_t addr2[6];
    uint8_t addr3[6];
    uint8_t addr4[6];
    const uint8_t *da;
    const uint8_t *sa;

    if (eth == NULL || p == NULL || out == NULL || out_len == NULL)
        return Y35A_WIFI_STA_ERR_NULL;
    if (eth_len < Y35A_WIFI_STA_ETH_HDR_LEN)
        return Y35A_WIFI_STA_ERR_TRUNC;
    if (eth_len - Y35A_WIFI_STA_ETH_HDR_LEN >
        Y35A_WIFI_STA_ETHERNET_MAX_PAYLOAD)
        return Y35A_WIFI_STA_ERR_OVERFLOW;
    if (p->to_ds > 1u || p->from_ds > 1u)
        return Y35A_WIFI_STA_ERR_ARG;
    if (p->tid > 15u)
        return Y35A_WIFI_STA_ERR_ARG;
    ethertype = y35a_wifi_sta_rd16be(eth + 12u);
    if (ethertype < Y35A_WIFI_STA_ETHERTYPE_MIN)
        return Y35A_WIFI_STA_ERR_ETHERTYPE;
    da = eth;
    sa = eth + 6u;
    if (y35a_wifi_sta_mac_classify(da) == Y35A_WIFI_STA_MAC_INVALID ||
        y35a_wifi_sta_mac_classify(sa) != Y35A_WIFI_STA_MAC_UNICAST)
        return Y35A_WIFI_STA_ERR_ADDR;
    if (y35a_wifi_sta_mac_classify(p->ra) != Y35A_WIFI_STA_MAC_UNICAST)
        return Y35A_WIFI_STA_ERR_ADDR;
    if (p->to_ds && p->from_ds &&
        y35a_wifi_sta_mac_classify(p->ta) != Y35A_WIFI_STA_MAC_UNICAST)
        return Y35A_WIFI_STA_ERR_ADDR;
    hdr_len = (size_t)Y35A_WIFI_STA_MAC_HDR_LEN;
    if (p->qos)
        hdr_len += 2u;
    if (p->to_ds && p->from_ds)
        hdr_len += 6u;
    payload_len = eth_len - Y35A_WIFI_STA_ETH_HDR_LEN;
    total = hdr_len + (size_t)Y35A_WIFI_STA_LLC_SNAP_LEN + payload_len;
    if (out_cap < total)
        return Y35A_WIFI_STA_ERR_OVERFLOW;
    memset(addr1, 0, sizeof(addr1));
    memset(addr2, 0, sizeof(addr2));
    memset(addr3, 0, sizeof(addr3));
    memset(addr4, 0, sizeof(addr4));
    if (p->to_ds && !p->from_ds) {
        memcpy(addr1, p->ra, 6u);
        memcpy(addr2, sa, 6u);
        memcpy(addr3, da, 6u);
    } else if (!p->to_ds && p->from_ds) {
        memcpy(addr1, da, 6u);
        memcpy(addr2, p->ra, 6u);
        memcpy(addr3, sa, 6u);
    } else if (!p->to_ds && !p->from_ds) {
        memcpy(addr1, da, 6u);
        memcpy(addr2, sa, 6u);
        memcpy(addr3, p->ra, 6u);
    } else {
        memcpy(addr1, p->ra, 6u);
        memcpy(addr2, p->ta, 6u);
        memcpy(addr3, da, 6u);
        memcpy(addr4, sa, 6u);
    }
    fc = (uint16_t)((p->qos != 0u) ?
                    ((uint16_t)Y35A_WIFI_STA_ST_QOS_DATA <<
                     Y35A_WIFI_STA_FC_SUBTYPE_SHIFT) :
                    ((uint16_t)Y35A_WIFI_STA_ST_DATA <<
                     Y35A_WIFI_STA_FC_SUBTYPE_SHIFT));
    fc = (uint16_t)(fc |
                    ((uint16_t)Y35A_WIFI_STA_TYPE_DATA <<
                     Y35A_WIFI_STA_FC_TYPE_SHIFT));
    if (p->to_ds)
        fc = (uint16_t)(fc | Y35A_WIFI_STA_FC_TO_DS);
    if (p->from_ds)
        fc = (uint16_t)(fc | Y35A_WIFI_STA_FC_FROM_DS);
    if (p->protected_frame)
        fc = (uint16_t)(fc | Y35A_WIFI_STA_FC_PROTECTED);
    if (p->pwr_mgmt)
        fc = (uint16_t)(fc | Y35A_WIFI_STA_FC_PWR_MGMT);
    y35a_wifi_sta_wr16le(out, fc);
    y35a_wifi_sta_wr16le(out + 2u, p->duration);
    memcpy(out + 4u, addr1, 6u);
    memcpy(out + 10u, addr2, 6u);
    memcpy(out + 16u, addr3, 6u);
    y35a_wifi_sta_wr16le(out + 22u, p->seq_ctrl);
    pos = Y35A_WIFI_STA_MAC_HDR_LEN;
    if (p->qos) {
        y35a_wifi_sta_wr16le(out + pos, (uint16_t)(p->tid & 0x0Fu));
        pos += 2u;
    }
    if (p->to_ds && p->from_ds) {
        memcpy(out + pos, addr4, 6u);
        pos += 6u;
    }
    out[pos] = 0xAAu;
    out[pos + 1u] = 0xAAu;
    out[pos + 2u] = 0x03u;
    out[pos + 3u] = 0x00u;
    out[pos + 4u] = 0x00u;
    out[pos + 5u] = 0x00u;
    y35a_wifi_sta_wr16be(out + pos + 6u, ethertype);
    pos += Y35A_WIFI_STA_LLC_SNAP_LEN;
    if (payload_len > 0u)
        memcpy(out + pos, eth + Y35A_WIFI_STA_ETH_HDR_LEN, payload_len);
    *out_len = total;
    return Y35A_WIFI_STA_OK;
}

/* 802.11 Data frame -> 802.3 frame (inverse of eth_to_80211).
 * Protected frames are rejected (no decryption here); frames whose body is
 * not an RFC1042 LLC/SNAP frame are rejected with ERR_LLC; a payload over
 * 2296 B is rejected with ERR_OVERFLOW. */
Y35A_WIFI_STA_INLINE int y35a_wifi_sta_80211_to_eth(const uint8_t *frame,
    size_t frame_len, int fcs_present, uint8_t *out, size_t out_cap,
    size_t *out_len)
{
    y35a_wifi_sta_mac_hdr_t hdr;
    const uint8_t *da;
    const uint8_t *sa;
    uint16_t ethertype;
    size_t body_len;
    size_t payload_len;
    size_t total;
    int rc;

    if (frame == NULL || out == NULL || out_len == NULL)
        return Y35A_WIFI_STA_ERR_NULL;
    rc = y35a_wifi_sta_mac_hdr_parse_ex(frame, frame_len, fcs_present, &hdr);
    if (rc != Y35A_WIFI_STA_OK)
        return rc;
    if (hdr.type != Y35A_WIFI_STA_TYPE_DATA)
        return Y35A_WIFI_STA_ERR_FRAME;
    if ((hdr.frame_control & Y35A_WIFI_STA_FC_PROTECTED) != 0u)
        return Y35A_WIFI_STA_ERR_FRAME;
    body_len = y35a_wifi_sta_mac_hdr_body_len(&hdr, frame_len);
    rc = y35a_wifi_sta_llc_snap_check(frame + hdr.hdr_len, body_len,
                                      &ethertype);
    if (rc != Y35A_WIFI_STA_OK)
        return rc;
    payload_len = body_len - Y35A_WIFI_STA_LLC_SNAP_LEN;
    if (payload_len > Y35A_WIFI_STA_ETHERNET_MAX_PAYLOAD)
        return Y35A_WIFI_STA_ERR_OVERFLOW;
    if (hdr.to_ds && !hdr.from_ds) {
        da = hdr.addr3;
        sa = hdr.addr2;
    } else if (!hdr.to_ds && hdr.from_ds) {
        da = hdr.addr1;
        sa = hdr.addr3;
    } else if (!hdr.to_ds && !hdr.from_ds) {
        da = hdr.addr1;
        sa = hdr.addr2;
    } else {
        da = hdr.addr3;
        sa = hdr.addr4;
    }
    if (y35a_wifi_sta_mac_classify(da) == Y35A_WIFI_STA_MAC_INVALID ||
        y35a_wifi_sta_mac_classify(sa) != Y35A_WIFI_STA_MAC_UNICAST)
        return Y35A_WIFI_STA_ERR_ADDR;
    total = (size_t)Y35A_WIFI_STA_ETH_HDR_LEN + payload_len;
    if (out_cap < total)
        return Y35A_WIFI_STA_ERR_OVERFLOW;
    memcpy(out, da, 6u);
    memcpy(out + 6u, sa, 6u);
    y35a_wifi_sta_wr16be(out + 12u, ethertype);
    if (payload_len > 0u)
        memcpy(out + Y35A_WIFI_STA_ETH_HDR_LEN,
               frame + hdr.hdr_len + Y35A_WIFI_STA_LLC_SNAP_LEN, payload_len);
    *out_len = total;
    return Y35A_WIFI_STA_OK;
}

/* ====================================================================== */
/* STA connection state machine                                           */
/* ====================================================================== */

typedef enum {
    Y35A_WIFI_STA_STATE_DOWN = 0,
    Y35A_WIFI_STA_STATE_IDLE = 1,
    Y35A_WIFI_STA_STATE_SCANNING = 2,
    Y35A_WIFI_STA_STATE_AUTHENTICATING = 3,
    Y35A_WIFI_STA_STATE_ASSOCIATING = 4,
    Y35A_WIFI_STA_STATE_ASSOCIATED = 5,
    Y35A_WIFI_STA_STATE_EAPOL_4WAY = 6,
    Y35A_WIFI_STA_STATE_CONNECTED = 7,
    Y35A_WIFI_STA_STATE_DISCONNECTING = 8,
    Y35A_WIFI_STA_STATE_ERROR = 9,
    Y35A_WIFI_STA_STATE_COUNT = 10
} y35a_wifi_sta_state_t;

typedef enum {
    Y35A_WIFI_STA_EV_START = 0,
    Y35A_WIFI_STA_EV_SCAN_REQ = 1,
    Y35A_WIFI_STA_EV_SCAN_DONE = 2,
    Y35A_WIFI_STA_EV_SELECT_BSS = 3,
    Y35A_WIFI_STA_EV_AUTH_OK = 4,
    Y35A_WIFI_STA_EV_ASSOC_OK = 5,
    Y35A_WIFI_STA_EV_EAPOL_START = 6,
    Y35A_WIFI_STA_EV_EAPOL_DONE = 7,
    Y35A_WIFI_STA_EV_DISCONNECT = 8,
    Y35A_WIFI_STA_EV_DISCONNECTED = 9,
    Y35A_WIFI_STA_EV_STOP = 10,
    Y35A_WIFI_STA_EV_FAIL = 11,
    Y35A_WIFI_STA_EV_RESET = 12,
    Y35A_WIFI_STA_EV_COUNT = 13
} y35a_wifi_sta_event_t;

#define Y35A_WIFI_STA_SEC_OPEN 0u
#define Y35A_WIFI_STA_SEC_WPA2_PSK 1u
#define Y35A_WIFI_STA_AUTH_ALG_OPEN 0u
#define Y35A_WIFI_STA_AUTH_ALG_SHARED 1u
#define Y35A_WIFI_STA_AUTH_SEQ_RESPONSE 2u

typedef struct y35a_wifi_sta_sm {
    y35a_wifi_sta_state_t state;
    uint8_t own_mac[6];
    uint8_t bssid[6];
    uint8_t ssid_len;
    uint8_t ssid[Y35A_WIFI_STA_IE_MAX_SSID_LEN];
    uint8_t security;
    uint8_t eapol_round;
    uint8_t ptk_ready;
    uint16_t auth_alg;
    uint16_t assoc_aid;
    uint8_t eapol_replay[8];
    uint32_t transitions;
    uint32_t rejected;
    uint32_t disconnects;
} y35a_wifi_sta_sm_t;

Y35A_WIFI_STA_INLINE void y35a_wifi_sta_sm_init(y35a_wifi_sta_sm_t *sm)
{
    if (sm == NULL)
        return;
    memset(sm, 0, sizeof(*sm));
    sm->state = Y35A_WIFI_STA_STATE_DOWN;
}

/* Must be called in DOWN: own_mac must be a unicast address and security
 * must be SEC_OPEN or SEC_WPA2_PSK. */
Y35A_WIFI_STA_INLINE int y35a_wifi_sta_sm_configure(y35a_wifi_sta_sm_t *sm,
    const uint8_t *own_mac, uint8_t security)
{
    if (sm == NULL || own_mac == NULL)
        return Y35A_WIFI_STA_ERR_NULL;
    if (sm->state != Y35A_WIFI_STA_STATE_DOWN) {
        sm->rejected += 1u;
        return Y35A_WIFI_STA_ERR_STATE;
    }
    if (y35a_wifi_sta_mac_classify(own_mac) != Y35A_WIFI_STA_MAC_UNICAST) {
        sm->rejected += 1u;
        return Y35A_WIFI_STA_ERR_ADDR;
    }
    if (security != Y35A_WIFI_STA_SEC_OPEN &&
        security != Y35A_WIFI_STA_SEC_WPA2_PSK) {
        sm->rejected += 1u;
        return Y35A_WIFI_STA_ERR_ARG;
    }
    memcpy(sm->own_mac, own_mac, 6u);
    sm->security = security;
    return Y35A_WIFI_STA_OK;
}

Y35A_WIFI_STA_INLINE int y35a_wifi_sta_sm_can(const y35a_wifi_sta_sm_t *sm,
    int ev)
{
    if (sm == NULL)
        return 0;
    if (ev < 0 || ev >= (int)Y35A_WIFI_STA_EV_COUNT)
        return 0;
    switch (sm->state) {
    case Y35A_WIFI_STA_STATE_DOWN:
        return (ev == Y35A_WIFI_STA_EV_START || ev == Y35A_WIFI_STA_EV_FAIL ||
                ev == Y35A_WIFI_STA_EV_RESET) ? 1 : 0;
    case Y35A_WIFI_STA_STATE_IDLE:
        return (ev == Y35A_WIFI_STA_EV_SCAN_REQ ||
                ev == Y35A_WIFI_STA_EV_SELECT_BSS ||
                ev == Y35A_WIFI_STA_EV_STOP ||
                ev == Y35A_WIFI_STA_EV_FAIL) ? 1 : 0;
    case Y35A_WIFI_STA_STATE_SCANNING:
        return (ev == Y35A_WIFI_STA_EV_SCAN_DONE ||
                ev == Y35A_WIFI_STA_EV_SELECT_BSS ||
                ev == Y35A_WIFI_STA_EV_DISCONNECT ||
                ev == Y35A_WIFI_STA_EV_FAIL) ? 1 : 0;
    case Y35A_WIFI_STA_STATE_AUTHENTICATING:
        return (ev == Y35A_WIFI_STA_EV_AUTH_OK ||
                ev == Y35A_WIFI_STA_EV_DISCONNECT ||
                ev == Y35A_WIFI_STA_EV_FAIL) ? 1 : 0;
    case Y35A_WIFI_STA_STATE_ASSOCIATING:
        return (ev == Y35A_WIFI_STA_EV_ASSOC_OK ||
                ev == Y35A_WIFI_STA_EV_DISCONNECT ||
                ev == Y35A_WIFI_STA_EV_FAIL) ? 1 : 0;
    case Y35A_WIFI_STA_STATE_ASSOCIATED:
        if (ev == Y35A_WIFI_STA_EV_EAPOL_START)
            return (sm->security == Y35A_WIFI_STA_SEC_WPA2_PSK) ? 1 : 0;
        if (ev == Y35A_WIFI_STA_EV_EAPOL_DONE)
            return (sm->security == Y35A_WIFI_STA_SEC_OPEN) ? 1 : 0;
        return (ev == Y35A_WIFI_STA_EV_DISCONNECT ||
                ev == Y35A_WIFI_STA_EV_FAIL) ? 1 : 0;
    case Y35A_WIFI_STA_STATE_EAPOL_4WAY:
        if (ev == Y35A_WIFI_STA_EV_EAPOL_DONE)
            return (sm->eapol_round == 2u) ? 1 : 0;
        return (ev == Y35A_WIFI_STA_EV_DISCONNECT ||
                ev == Y35A_WIFI_STA_EV_FAIL) ? 1 : 0;
    case Y35A_WIFI_STA_STATE_CONNECTED:
        return (ev == Y35A_WIFI_STA_EV_DISCONNECT ||
                ev == Y35A_WIFI_STA_EV_FAIL) ? 1 : 0;
    case Y35A_WIFI_STA_STATE_DISCONNECTING:
        return (ev == Y35A_WIFI_STA_EV_DISCONNECTED ||
                ev == Y35A_WIFI_STA_EV_STOP ||
                ev == Y35A_WIFI_STA_EV_FAIL) ? 1 : 0;
    case Y35A_WIFI_STA_STATE_ERROR:
        return (ev == Y35A_WIFI_STA_EV_RESET ||
                ev == Y35A_WIFI_STA_EV_STOP) ? 1 : 0;
    default:
        return 0;
    }
}

Y35A_WIFI_STA_INLINE void y35a_wifi_sta_sm_clear_conn(y35a_wifi_sta_sm_t *sm)
{
    sm->assoc_aid = 0u;
    sm->eapol_round = 0u;
    sm->ptk_ready = 0u;
    memset(sm->eapol_replay, 0, sizeof(sm->eapol_replay));
}

/* Applies one event. An illegal event leaves the state unchanged, bumps
 * rejected and returns ERR_STATE. */
Y35A_WIFI_STA_INLINE int y35a_wifi_sta_sm_step(y35a_wifi_sta_sm_t *sm,
    int ev)
{
    if (sm == NULL)
        return Y35A_WIFI_STA_ERR_NULL;
    if (ev < 0 || ev >= (int)Y35A_WIFI_STA_EV_COUNT)
        return Y35A_WIFI_STA_ERR_EVENT;
    if (!y35a_wifi_sta_sm_can(sm, ev)) {
        sm->rejected += 1u;
        return Y35A_WIFI_STA_ERR_STATE;
    }
    switch (ev) {
    case Y35A_WIFI_STA_EV_START:
        sm->state = Y35A_WIFI_STA_STATE_IDLE;
        break;
    case Y35A_WIFI_STA_EV_SCAN_REQ:
        sm->state = Y35A_WIFI_STA_STATE_SCANNING;
        break;
    case Y35A_WIFI_STA_EV_SCAN_DONE:
        sm->state = Y35A_WIFI_STA_STATE_IDLE;
        break;
    case Y35A_WIFI_STA_EV_SELECT_BSS:
        if (y35a_wifi_sta_mac_classify(sm->bssid) !=
            Y35A_WIFI_STA_MAC_UNICAST) {
            sm->rejected += 1u;
            return Y35A_WIFI_STA_ERR_NO_BSS;
        }
        y35a_wifi_sta_sm_clear_conn(sm);
        sm->state = Y35A_WIFI_STA_STATE_AUTHENTICATING;
        break;
    case Y35A_WIFI_STA_EV_AUTH_OK:
        sm->state = Y35A_WIFI_STA_STATE_ASSOCIATING;
        break;
    case Y35A_WIFI_STA_EV_ASSOC_OK:
        sm->state = Y35A_WIFI_STA_STATE_ASSOCIATED;
        break;
    case Y35A_WIFI_STA_EV_EAPOL_START:
        sm->state = Y35A_WIFI_STA_STATE_EAPOL_4WAY;
        sm->eapol_round = 0u;
        sm->ptk_ready = 0u;
        break;
    case Y35A_WIFI_STA_EV_EAPOL_DONE:
        sm->state = Y35A_WIFI_STA_STATE_CONNECTED;
        break;
    case Y35A_WIFI_STA_EV_DISCONNECT:
        if (sm->state == Y35A_WIFI_STA_STATE_CONNECTED)
            sm->disconnects += 1u;
        sm->state = Y35A_WIFI_STA_STATE_DISCONNECTING;
        break;
    case Y35A_WIFI_STA_EV_DISCONNECTED:
        y35a_wifi_sta_sm_clear_conn(sm);
        sm->state = Y35A_WIFI_STA_STATE_IDLE;
        break;
    case Y35A_WIFI_STA_EV_STOP:
        y35a_wifi_sta_sm_clear_conn(sm);
        sm->state = Y35A_WIFI_STA_STATE_DOWN;
        break;
    case Y35A_WIFI_STA_EV_FAIL:
        sm->state = Y35A_WIFI_STA_STATE_ERROR;
        break;
    case Y35A_WIFI_STA_EV_RESET:
        y35a_wifi_sta_sm_clear_conn(sm);
        sm->state = Y35A_WIFI_STA_STATE_DOWN;
        break;
    default:
        return Y35A_WIFI_STA_ERR_EVENT;
    }
    sm->transitions += 1u;
    return Y35A_WIFI_STA_OK;
}

Y35A_WIFI_STA_INLINE const char *y35a_wifi_sta_sm_state_name(
    int st)
{
    switch (st) {
    case Y35A_WIFI_STA_STATE_DOWN:
        return "DOWN";
    case Y35A_WIFI_STA_STATE_IDLE:
        return "IDLE";
    case Y35A_WIFI_STA_STATE_SCANNING:
        return "SCANNING";
    case Y35A_WIFI_STA_STATE_AUTHENTICATING:
        return "AUTHENTICATING";
    case Y35A_WIFI_STA_STATE_ASSOCIATING:
        return "ASSOCIATING";
    case Y35A_WIFI_STA_STATE_ASSOCIATED:
        return "ASSOCIATED";
    case Y35A_WIFI_STA_STATE_EAPOL_4WAY:
        return "EAPOL_4WAY";
    case Y35A_WIFI_STA_STATE_CONNECTED:
        return "CONNECTED";
    case Y35A_WIFI_STA_STATE_DISCONNECTING:
        return "DISCONNECTING";
    case Y35A_WIFI_STA_STATE_ERROR:
        return "ERROR";
    default:
        return "UNKNOWN";
    }
}

/* Selects the target BSS while IDLE or SCANNING and moves to
 * AUTHENTICATING. bssid must be a unicast address. */
Y35A_WIFI_STA_INLINE int y35a_wifi_sta_sm_select_bss(y35a_wifi_sta_sm_t *sm,
    const uint8_t *bssid, const uint8_t *ssid, uint8_t ssid_len,
    uint16_t auth_alg)
{
    int rc;
    if (sm == NULL || bssid == NULL)
        return Y35A_WIFI_STA_ERR_NULL;
    if (ssid == NULL && ssid_len > 0u)
        return Y35A_WIFI_STA_ERR_NULL;
    if (ssid_len > Y35A_WIFI_STA_IE_MAX_SSID_LEN) {
        sm->rejected += 1u;
        return Y35A_WIFI_STA_ERR_SSID;
    }
    if (sm->state != Y35A_WIFI_STA_STATE_IDLE &&
        sm->state != Y35A_WIFI_STA_STATE_SCANNING) {
        sm->rejected += 1u;
        return Y35A_WIFI_STA_ERR_STATE;
    }
    if (y35a_wifi_sta_mac_classify(bssid) != Y35A_WIFI_STA_MAC_UNICAST) {
        sm->rejected += 1u;
        return Y35A_WIFI_STA_ERR_ADDR;
    }
    if (auth_alg > Y35A_WIFI_STA_AUTH_ALG_SHARED) {
        sm->rejected += 1u;
        return Y35A_WIFI_STA_ERR_ARG;
    }
    memcpy(sm->bssid, bssid, 6u);
    sm->ssid_len = ssid_len;
    memset(sm->ssid, 0, sizeof(sm->ssid));
    if (ssid_len > 0u)
        memcpy(sm->ssid, ssid, ssid_len);
    sm->auth_alg = auth_alg;
    rc = y35a_wifi_sta_sm_step(sm, Y35A_WIFI_STA_EV_SELECT_BSS);
    return rc;
}

/* Feeds an Authentication response frame (raw 802.11 bytes). Accepted
 * only in AUTHENTICATING, from the selected BSSID, addressed to own_mac,
 * with the configured algorithm, sequence 2 and status 0. */
Y35A_WIFI_STA_INLINE int y35a_wifi_sta_sm_on_auth(y35a_wifi_sta_sm_t *sm,
    const uint8_t *frame, size_t len, int fcs_present)
{
    y35a_wifi_sta_auth_info_t info;
    int rc;

    if (sm == NULL || frame == NULL)
        return Y35A_WIFI_STA_ERR_NULL;
    if (sm->state != Y35A_WIFI_STA_STATE_AUTHENTICATING) {
        sm->rejected += 1u;
        return Y35A_WIFI_STA_ERR_STATE;
    }
    if (len > Y35A_WIFI_STA_MAX_FRAME_LEN) {
        sm->rejected += 1u;
        return Y35A_WIFI_STA_ERR_LEN;
    }
    rc = y35a_wifi_sta_auth_decode(frame, len, fcs_present, &info);
    if (rc != Y35A_WIFI_STA_OK) {
        sm->rejected += 1u;
        return rc;
    }
    if (info.hdr.to_ds || info.hdr.from_ds ||
        !y35a_wifi_sta_mac_equal(info.hdr.addr1, sm->own_mac) ||
        !y35a_wifi_sta_mac_equal(info.hdr.addr2, sm->bssid) ||
        !y35a_wifi_sta_mac_equal(info.hdr.addr3, sm->bssid)) {
        sm->rejected += 1u;
        return Y35A_WIFI_STA_ERR_ADDR;
    }
    if (info.algorithm != sm->auth_alg ||
        info.sequence != Y35A_WIFI_STA_AUTH_SEQ_RESPONSE) {
        sm->rejected += 1u;
        return Y35A_WIFI_STA_ERR_RESPONSE;
    }
    if (info.status != 0u) {
        sm->rejected += 1u;
        return Y35A_WIFI_STA_ERR_STATUS;
    }
    rc = y35a_wifi_sta_sm_step(sm, Y35A_WIFI_STA_EV_AUTH_OK);
    return rc;
}

/* Feeds an Association / Reassociation response frame. Accepted only in
 * ASSOCIATING, from the selected BSSID, addressed to own_mac, status 0 and
 * a valid AID. On success the state becomes ASSOCIATED. */
Y35A_WIFI_STA_INLINE int y35a_wifi_sta_sm_on_assoc(y35a_wifi_sta_sm_t *sm,
    const uint8_t *frame, size_t len, int fcs_present)
{
    y35a_wifi_sta_assoc_resp_info_t info;
    int rc;

    if (sm == NULL || frame == NULL)
        return Y35A_WIFI_STA_ERR_NULL;
    if (sm->state != Y35A_WIFI_STA_STATE_ASSOCIATING) {
        sm->rejected += 1u;
        return Y35A_WIFI_STA_ERR_STATE;
    }
    if (len > Y35A_WIFI_STA_MAX_FRAME_LEN) {
        sm->rejected += 1u;
        return Y35A_WIFI_STA_ERR_LEN;
    }
    rc = y35a_wifi_sta_assoc_resp_decode(frame, len, fcs_present, &info);
    if (rc != Y35A_WIFI_STA_OK) {
        sm->rejected += 1u;
        return rc;
    }
    if (info.hdr.to_ds || info.hdr.from_ds ||
        !y35a_wifi_sta_mac_equal(info.hdr.addr1, sm->own_mac) ||
        !y35a_wifi_sta_mac_equal(info.hdr.addr2, sm->bssid) ||
        !y35a_wifi_sta_mac_equal(info.hdr.addr3, sm->bssid)) {
        sm->rejected += 1u;
        return Y35A_WIFI_STA_ERR_ADDR;
    }
    if (info.status != 0u) {
        sm->rejected += 1u;
        return Y35A_WIFI_STA_ERR_STATUS;
    }
    rc = y35a_wifi_sta_sm_step(sm, Y35A_WIFI_STA_EV_ASSOC_OK);
    if (rc == Y35A_WIFI_STA_OK)
        sm->assoc_aid = info.aid;
    return rc;
}

/* Feeds an EAPOL-Key frame carried in an 802.11 Data frame (AP -> STA:
 * ToDS=1 FromDS=0, LLC/SNAP EtherType 0x888E).
 *   ASSOCIATED (WPA2-PSK) : M1 (pairwise + ack) -> EAPOL_4WAY, round 1
 *   EAPOL_4WAY, round 1   : M3 (pairwise + ack + mic + install + secure,
 *                           replay counter strictly greater) -> round 2,
 *                           ptk_ready = 1; the caller then sends M4 and
 *                           steps EV_EAPOL_DONE to reach CONNECTED.
 * Anything else (wrong direction, wrong address, non-EAPOL EtherType,
 * wrong key info, duplicate or replayed message) is rejected with the
 * state unchanged and rejected += 1. */
Y35A_WIFI_STA_INLINE int y35a_wifi_sta_sm_on_eapol(y35a_wifi_sta_sm_t *sm,
    const uint8_t *frame, size_t len, int fcs_present)
{
    y35a_wifi_sta_mac_hdr_t hdr;
    y35a_wifi_sta_eapol_key_t ek;
    size_t body_len;
    uint16_t ethertype;
    uint16_t want;
    uint8_t ver;
    int rc;

    if (sm == NULL || frame == NULL)
        return Y35A_WIFI_STA_ERR_NULL;
    if (sm->state != Y35A_WIFI_STA_STATE_ASSOCIATED &&
        sm->state != Y35A_WIFI_STA_STATE_EAPOL_4WAY) {
        sm->rejected += 1u;
        return Y35A_WIFI_STA_ERR_STATE;
    }
    if (sm->state == Y35A_WIFI_STA_STATE_ASSOCIATED &&
        sm->security != Y35A_WIFI_STA_SEC_WPA2_PSK) {
        sm->rejected += 1u;
        return Y35A_WIFI_STA_ERR_STATE;
    }
    if (sm->state == Y35A_WIFI_STA_STATE_EAPOL_4WAY &&
        (sm->eapol_round != 1u)) {
        sm->rejected += 1u;
        return Y35A_WIFI_STA_ERR_RESPONSE;
    }
    if (len > Y35A_WIFI_STA_MAX_FRAME_LEN) {
        sm->rejected += 1u;
        return Y35A_WIFI_STA_ERR_LEN;
    }
    rc = y35a_wifi_sta_mac_hdr_parse_ex(frame, len, fcs_present, &hdr);
    if (rc != Y35A_WIFI_STA_OK) {
        sm->rejected += 1u;
        return rc;
    }
    if (hdr.type != Y35A_WIFI_STA_TYPE_DATA || !hdr.to_ds || hdr.from_ds ||
        (hdr.frame_control & Y35A_WIFI_STA_FC_PROTECTED) != 0u) {
        sm->rejected += 1u;
        return Y35A_WIFI_STA_ERR_FRAME;
    }
    if (!y35a_wifi_sta_mac_equal(hdr.addr1, sm->own_mac) ||
        !y35a_wifi_sta_mac_equal(hdr.addr2, sm->bssid)) {
        sm->rejected += 1u;
        return Y35A_WIFI_STA_ERR_ADDR;
    }
    body_len = y35a_wifi_sta_mac_hdr_body_len(&hdr, len);
    rc = y35a_wifi_sta_llc_snap_check(frame + hdr.hdr_len, body_len,
                                      &ethertype);
    if (rc != Y35A_WIFI_STA_OK || ethertype != Y35A_WIFI_STA_ETHERTYPE_EAPOL) {
        sm->rejected += 1u;
        return (rc != Y35A_WIFI_STA_OK) ? rc : Y35A_WIFI_STA_ERR_LLC;
    }
    rc = y35a_wifi_sta_eapol_key_decode(
        frame + hdr.hdr_len + Y35A_WIFI_STA_LLC_SNAP_LEN,
        body_len - Y35A_WIFI_STA_LLC_SNAP_LEN, &ek);
    if (rc != Y35A_WIFI_STA_OK) {
        sm->rejected += 1u;
        return rc;
    }
    if (ek.descriptor_type != Y35A_WIFI_STA_EAPOL_DESC_RSN ||
        (ek.key_info & Y35A_WIFI_STA_EAPOL_KI_PAIRWISE) == 0u ||
        (ek.key_info & (Y35A_WIFI_STA_EAPOL_KI_ERROR |
                        Y35A_WIFI_STA_EAPOL_KI_REQUEST |
                        Y35A_WIFI_STA_EAPOL_KI_SMK)) != 0u) {
        sm->rejected += 1u;
        return Y35A_WIFI_STA_ERR_RESPONSE;
    }
    ver = (uint8_t)(ek.key_info & Y35A_WIFI_STA_EAPOL_KI_VERSION_MASK);
    if (ver != 2u && ver != 3u) {
        sm->rejected += 1u;
        return Y35A_WIFI_STA_ERR_RESPONSE;
    }
    if (sm->state == Y35A_WIFI_STA_STATE_ASSOCIATED) {
        /* M1: pairwise + ack, no MIC, no install, not secure. */
        if ((ek.key_info & (Y35A_WIFI_STA_EAPOL_KI_ACK |
                            Y35A_WIFI_STA_EAPOL_KI_MIC |
                            Y35A_WIFI_STA_EAPOL_KI_INSTALL |
                            Y35A_WIFI_STA_EAPOL_KI_SECURE)) !=
            Y35A_WIFI_STA_EAPOL_KI_ACK) {
            sm->rejected += 1u;
            return Y35A_WIFI_STA_ERR_RESPONSE;
        }
        memcpy(sm->eapol_replay, ek.replay, Y35A_WIFI_STA_EAPOL_REPLAY_LEN);
        rc = y35a_wifi_sta_sm_step(sm, Y35A_WIFI_STA_EV_EAPOL_START);
        if (rc != Y35A_WIFI_STA_OK)
            return rc;
        sm->eapol_round = 1u;
        return Y35A_WIFI_STA_OK;
    }
    /* M3: pairwise + ack + mic + install + secure, fresh replay counter. */
    want = (uint16_t)(Y35A_WIFI_STA_EAPOL_KI_ACK |
                      Y35A_WIFI_STA_EAPOL_KI_MIC |
                      Y35A_WIFI_STA_EAPOL_KI_INSTALL |
                      Y35A_WIFI_STA_EAPOL_KI_SECURE);
    if ((ek.key_info & want) != want) {
        sm->rejected += 1u;
        return Y35A_WIFI_STA_ERR_RESPONSE;
    }
    if (!y35a_wifi_sta_eapol_replay_greater(ek.replay, sm->eapol_replay)) {
        sm->rejected += 1u;
        return Y35A_WIFI_STA_ERR_RESPONSE;
    }
    memcpy(sm->eapol_replay, ek.replay, Y35A_WIFI_STA_EAPOL_REPLAY_LEN);
    sm->eapol_round = 2u;
    sm->ptk_ready = 1u;
    return Y35A_WIFI_STA_OK;
}

/* ====================================================================== */
/* Compile-time sanity checks                                             */
/* ====================================================================== */

Y35A_WIFI_STA_STATIC_ASSERT(Y35A_WIFI_STA_MAC_HDR_LEN == 24u,
                            "base MAC header is 24 bytes");
Y35A_WIFI_STA_STATIC_ASSERT(Y35A_WIFI_STA_MAC_HDR_QOS_LEN == 26u,
                            "QoS MAC header is 26 bytes");
Y35A_WIFI_STA_STATIC_ASSERT(Y35A_WIFI_STA_MAC_HDR_4ADDR_LEN == 30u,
                            "4-address MAC header is 30 bytes");
Y35A_WIFI_STA_STATIC_ASSERT(Y35A_WIFI_STA_MAC_HDR_QOS_4ADDR_LEN == 32u,
                            "QoS 4-address MAC header is 32 bytes");
Y35A_WIFI_STA_STATIC_ASSERT(Y35A_WIFI_STA_ETH_HDR_LEN == 14u,
                            "802.3 header is 14 bytes");
Y35A_WIFI_STA_STATIC_ASSERT(Y35A_WIFI_STA_LLC_SNAP_LEN == 8u,
                            "LLC/SNAP header is 8 bytes");
Y35A_WIFI_STA_STATIC_ASSERT(Y35A_WIFI_STA_EAPOL_KEY_HDR_LEN == 99u,
                            "EAPOL-Key header is 99 bytes");
Y35A_WIFI_STA_STATIC_ASSERT(Y35A_WIFI_STA_ETHERNET_MAX_PAYLOAD == 2296u,
                            "Ethernet payload ceiling is 2296 bytes");
Y35A_WIFI_STA_STATIC_ASSERT(Y35A_WIFI_STA_MAX_FRAME_LEN == 2340u,
                            "802.11 frame ceiling is 2340 bytes");

/*
 * Zero-hardware-write contract (scanned by test_wcnss_ieee80211_sta_core.cpp):
 * the source contains no volatile qualifier, no inline assembly, no
 * register write or read helper, no MMIO accessor, no barrier intrinsic,
 * no dynamic allocator (malloc / calloc / realloc / free / alloca / new /
 * mmap / mprotect) and no stdlib.h or stdio.h include. Every exported
 * function name carries the y35a_wifi_sta_ prefix.
 */

#ifdef __cplusplus
}
#endif

#endif /* Y35A_WCNSS_IEEE80211_STA_CORE_V1_H */
