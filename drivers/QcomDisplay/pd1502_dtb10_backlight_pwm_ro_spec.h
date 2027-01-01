/* PD1502 DTB10 backlight: metadata and pure validation only, C11 / C++17.
 * DTS SHA-256: 4b2a7fda53ab9b4a69aa3bf9c1247feb7f767b577612914b353f076b391a8714
 * Evidence: evidence-001/dtb10.dts and pinned-I2cCore.h.txt (32026779).
 *
 * DT declarations are not observed hardware state or access permissions.
 * There are no bus callbacks, address-to-pointer conversions, command
 * constructors, hardware loads, or hardware stores in this header.
 * Every physical address below is metadata only. The default gate is closed.
 * Even explicitly enabling metadata validation cannot enable hardware access.
 *
 * PWM frequency units, actual APIDs, MPP source encoding, PWM period/duty
 * offsets and enable masks are UNCONFIRMED. No definitions for them are
 * invented here. Common TYPE/SUBTYPE candidates are source-only evidence,
 * not confirmed safe-to-read PWM or MPP registers on this device.
 */
#ifndef PD1502_DTB10_BACKLIGHT_PWM_RO_SPEC_H
#define PD1502_DTB10_BACKLIGHT_PWM_RO_SPEC_H

#include <stddef.h>
#include <stdint.h>

#ifndef PD1502_BL_RO_ENABLE
#define PD1502_BL_RO_ENABLE 0
#endif
#if PD1502_BL_RO_ENABLE != 0 && PD1502_BL_RO_ENABLE != 1
#error "PD1502_BL_RO_ENABLE must be exactly 0 or 1"
#endif

#ifdef __cplusplus
extern "C" {
#endif

#define BLRO_UNKNOWN UINT32_MAX
enum { BLRO_DTB_CONFIRMED = 1, BLRO_HARDWARE_VERIFIED = 0,
       BLRO_PWM_LAYOUT_CONFIRMED = 0 };
enum { BLRO_PWM = 0, BLRO_MPP4 = 1, BLRO_PMIC_COUNT = 2 };
enum { BLRO_CORE = 0, BLRO_OBSERVER = 1, BLRO_CNFG = 2,
       BLRO_RESOURCE_COUNT = 3 };
enum { BLRO_VERSION = 0, BLRO_MAP = 1, BLRO_OWNER = 2, BLRO_STATUS = 3 };
enum blro_error {
    BLRO_OK = 0, BLRO_BADARG, BLRO_GATED, BLRO_BOUNDS, BLRO_REGISTER,
    BLRO_BINDING, BLRO_LAYOUT_UNCONFIRMED
};

typedef struct {
    uint32_t sid, base, length, dtb_confirmed, verified, dts_line;
} blro_pmic_block;

/* Nearest spmi-slave-container reg determines SID. DTS:7036/7506.
 * PWM/LPG:7726-7733; MPP4:7109-7117. PMIC offsets are not CPU addresses. */
static const blro_pmic_block blro_pmic_blocks[BLRO_PMIC_COUNT] = {
    {1u, 0xbc00u, 0x100u, 1u, 0u, 7726u},
    {0u, 0xa300u, 0x100u, 1u, 0u, 7109u}
};

typedef struct {
    uint32_t base, length, dtb_confirmed, verified;
} blro_resource;

/* DTS:7023-7024, exact core / obsrvr / cnfg order after reg-names lookup.
 * cnfg is 0x2100 in DTB10; the pinned I2cCore uses a conservative 0x1000. */
static const blro_resource blro_resources[BLRO_RESOURCE_COUNT] = {
    {0x0200f000u, 0x1000u, 1u, 0u},
    {0x02c00000u, 0x400000u, 1u, 0u},
    {0x0200a000u, 0x2100u, 1u, 0u}
};

/* Raw DT declarations; no conversion to frequency, duty or live state.
 * Preferred panel:3678-3735; controller:3884/3892; PWM provider:7726-7733. */
enum { BLRO_PREFERRED_PANEL_PHANDLE = 0x62, BLRO_PWM_FREQUENCY_RAW = 0x19,
       BLRO_PANEL_BANK_RAW = 0, BLRO_CHANNEL_ID_RAW = 0,
       BLRO_BRIGHTNESS_MIN_RAW = 1, BLRO_BRIGHTNESS_MAX_RAW = 255,
       BLRO_PWM_SIZE0_RAW = 6, BLRO_PWM_SIZE1_RAW = 9,
       BLRO_MPP_PROVIDER_PHANDLE = 0x5d, BLRO_MPP_PIN_RAW = 4,
       BLRO_MPP_GPIO_FLAGS_RAW = 0, BLRO_TLMM_PROVIDER_PHANDLE = 0x48,
       BLRO_ENABLE_GPIO_RAW = 8, BLRO_ENABLE_GPIO_FLAGS_RAW = 0 };
/* DTS:7112-7116. Values are configuration properties, not register masks. */
enum { BLRO_MPP_MODE_RAW = 1, BLRO_MPP_INVERT_RAW = 0,
       BLRO_MPP_SRC_SEL_RAW = 4, BLRO_MPP_VIN_SEL_RAW = 3,
       BLRO_MPP_MASTER_EN_RAW = 1 };

/* These identity candidates are common PMIC layout in pinned I2cCore:637-639.
 * They are not a DTB-confirmed PWM/MPP register specification. Raw full-byte
 * mask 0xff is a host representation mask, not an ENABLE or VREG_OK mask. */
enum { BLRO_COMMON_TYPE_OFFSET = 0x04, BLRO_COMMON_SUBTYPE_OFFSET = 0x05,
       BLRO_RAW_BYTE_MASK = 0xff };

/* Pinned I2cCore:617-628,640-644,654-671,694-710; source-layout evidence only.
 * No OBSRVR command offset/opcode is exposed. STATUS is observational only;
 * stale RDATA is deliberately not an addressed PMIC sample in this spec. */
enum { BLRO_VERSION_OFFSET = 0, BLRO_MAP_BASE_OFFSET = 0x800,
       BLRO_OWNER_BASE_OFFSET = 0x700, BLRO_TABLE_STRIDE = 4,
       BLRO_APID_COUNT = 512, BLRO_OBSERVER_APID_STRIDE = 0x8000,
       BLRO_OBSERVER_EE_STRIDE = 0x1000, BLRO_STATUS_OFFSET = 8,
       BLRO_PPID_SHIFT = 8, BLRO_PPID_MASK = 0xfff, BLRO_OWNER_MASK = 7,
       BLRO_EXPECTED_EE = 0 };
#define BLRO_VERSION_V2_MIN UINT32_C(0x20010000)
#define BLRO_VERSION_V3_MIN UINT32_C(0x30000000)

static inline const blro_pmic_block *blro_pmic_at(uint32_t endpoint)
{
    return endpoint < BLRO_PMIC_COUNT ? &blro_pmic_blocks[endpoint] : NULL;
}

static inline int blro_gate_open(uint32_t present, uint32_t value)
{
    return PD1502_BL_RO_ENABLE == 1 && present == 1u && value == 1u;
}

/* This invariant cannot be overridden with a caller-supplied attestation. */
static inline int blro_hardware_access_allowed(void)
{
    return 0; /* invariant: no hardware access capability */
}

static inline int blro_span_contains(uint32_t length, uint32_t offset,
                                     uint32_t width)
{
    return width != 0u && (uint64_t)offset + width <= length;
}

/* Geometric containment is not a register whitelist or a read grant.
 * The PMIC proposal interface describes one byte, never a burst. */
static inline int blro_pmic_offset_ok(uint32_t endpoint, uint32_t offset,
                                      uint32_t width)
{
    const blro_pmic_block *b = blro_pmic_at(endpoint);
    return b != NULL && width == 1u &&
           blro_span_contains(b->length, offset, width);
}

/* Wide inputs prevent implicit uint8_t/uint16_t truncation of bad arguments. */
static inline int blro_pmic_address_ok(uint32_t endpoint, uint32_t sid,
                                       uint32_t address, uint32_t width)
{
    const blro_pmic_block *b = blro_pmic_at(endpoint);
    return b != NULL && sid == b->sid && address <= 0xffffu &&
           address >= b->base &&
           blro_pmic_offset_ok(endpoint, address - b->base, width);
}

static inline int blro_mask_matches8(uint32_t raw, uint32_t mask, uint32_t expected)
{
    return raw <= 0xffu && mask != 0u && mask <= 0xffu &&
           (expected & ~mask) == 0u && (raw & mask) == expected;
}

/* Only full, uninterpreted identity-byte proposals are representable.
 * Period/duty/ENABLE_CTL offsets from old UNVERIFIED notes are not admitted. */
static inline int blro_identity_candidate(uint32_t offset, uint32_t mask)
{
    return (offset == BLRO_COMMON_TYPE_OFFSET ||
            offset == BLRO_COMMON_SUBTYPE_OFFSET) && mask == BLRO_RAW_BYTE_MASK;
}

static inline int blro_apid_index_ok(uint32_t apid)
{
    return apid < BLRO_APID_COUNT;
}

/* Pure location calculation for read-only arbiter words.
 * Input mapping lengths may shrink the DT window, never enlarge it.
 * Success changes only the caller's ordinary scalar output. Failure leaves
 * it untouched. Neither success nor a matching tuple authorizes a PMIC read. */
static inline enum blro_error blro_arb_offset(uint32_t reg, uint32_t index,
    uint32_t ee, uint32_t mapped_length, uint32_t *offset)
{
    uint64_t off = 0;
    uint32_t resource;
    if (offset == NULL || ee > 7u) return BLRO_BADARG;
    switch (reg) {
    case BLRO_VERSION:
        if (index != 0u) return BLRO_BADARG;
        resource = BLRO_CORE; break;
    case BLRO_MAP:
        if (!blro_apid_index_ok(index)) return BLRO_BOUNDS;
        resource = BLRO_CORE;
        off = (uint64_t)BLRO_MAP_BASE_OFFSET + (uint64_t)BLRO_TABLE_STRIDE * index;
        break;
    case BLRO_OWNER:
        if (!blro_apid_index_ok(index)) return BLRO_BOUNDS;
        resource = BLRO_CNFG;
        off = (uint64_t)BLRO_OWNER_BASE_OFFSET + (uint64_t)BLRO_TABLE_STRIDE * index;
        break;
    case BLRO_STATUS:
        if (!blro_apid_index_ok(index)) return BLRO_BOUNDS;
        resource = BLRO_OBSERVER;
        off = (uint64_t)BLRO_OBSERVER_APID_STRIDE * index +
              (uint64_t)BLRO_OBSERVER_EE_STRIDE * ee + BLRO_STATUS_OFFSET;
        break;
    default: return BLRO_BADARG;
    }
    if (mapped_length > blro_resources[resource].length ||
        off + 4u > mapped_length) return BLRO_BOUNDS; /* exact word bound */
    *offset = (uint32_t)off;
    return BLRO_OK;
}

/* Check caller-supplied copied map/owner words. Actual APIDs remain UNKNOWN.
 * APID is a table index, not PPID. A 512-entry map can describe channels
 * whose STATUS pages cannot fit the 4 MiB observer aperture (index >= 128). */
static inline int blro_binding_matches(uint32_t endpoint, uint32_t sid,
    uint32_t address, uint32_t apid, uint32_t ee, uint32_t version,
    uint32_t map_word, uint32_t owner_word)
{
    uint32_t ignored = 0;
    uint32_t ppid;
    if (!blro_pmic_address_ok(endpoint, sid, address, 1u) ||
        !blro_apid_index_ok(apid) || ee != BLRO_EXPECTED_EE ||
        version < BLRO_VERSION_V2_MIN || version >= BLRO_VERSION_V3_MIN ||
        map_word == 0u || map_word == UINT32_MAX ||
        owner_word == UINT32_MAX) return 0;
    if (blro_arb_offset(BLRO_STATUS, apid, ee,
            blro_resources[BLRO_OBSERVER].length, &ignored) != BLRO_OK) return 0;
    ppid = (sid << 8) | (address >> 8);
    return ((map_word >> BLRO_PPID_SHIFT) & BLRO_PPID_MASK) == ppid &&
           (owner_word & BLRO_OWNER_MASK) == ee;
}

typedef struct {
    uint32_t present, value, endpoint, sid, address, width, mask;
    uint32_t apid, ee, version, map_word, owner_word;
} blro_candidate;

/* Metadata proposal validation stops at UNCONFIRMED even for a synthetic
 * matching map. There is no caller flag that can claim the missing PWM/MPP
 * register safety evidence. No transport or callback can be supplied. */
static inline enum blro_error blro_check_candidate(const blro_candidate *c)
{
    const blro_pmic_block *b;
    if (c == NULL) return BLRO_BADARG;
    if (!blro_gate_open(c->present, c->value)) return BLRO_GATED;
    b = blro_pmic_at(c->endpoint);
    if (b == NULL || !blro_pmic_address_ok(c->endpoint, c->sid, c->address, c->width))
        return BLRO_BOUNDS;
    if (!blro_identity_candidate(c->address - b->base, c->mask)) return BLRO_REGISTER;
    if (!blro_binding_matches(c->endpoint, c->sid, c->address, c->apid, c->ee,
            c->version, c->map_word, c->owner_word)) return BLRO_BINDING;
    return BLRO_LAYOUT_UNCONFIRMED;
}

#ifdef __cplusplus
}
#endif
#endif
