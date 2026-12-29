#ifndef Y35A_M7_BOOT_MASK_V2_H
#define Y35A_M7_BOOT_MASK_V2_H

#include "y35a_m7_probe_dispatch_v1.h"

#ifdef __cplusplus
extern "C" {
#endif

/* Wire format for y35a_m7. Bits 0..3 always have enum y35a_m7_bit_v1
 * semantics. Bits 4..7 and 18..31 are reserved and must be zero. */
enum y35a_m7_bit_v2 {
    Y35A_M7_V2_USB_ECM               = 1u << 8,
    Y35A_M7_V2_USB_ECM_MANUAL_PULLUP = 1u << 9,
    Y35A_M7_V2_PHYS_BUTTONS          = 1u << 10,
    Y35A_M7_V2_VKEY_HOME_V2          = 1u << 11,
    Y35A_M7_V2_CON_RING              = 1u << 12,
    Y35A_M7_V2_VAR_MD                = 1u << 13,
    Y35A_M7_V2_EXEC_TRACE            = 1u << 14,
    Y35A_M7_V2_P                     = 1u << 15,
    Y35A_M7_V2_DESKTOP               = 0xff00u,
    Y35A_M7_V2_PSHOLD_SHIFT          = 16,
    Y35A_M7_V2_PSHOLD                = 3u << Y35A_M7_V2_PSHOLD_SHIFT,
    Y35A_M7_V2_KNOWN = Y35A_M7_KNOWN | Y35A_M7_V2_DESKTOP | Y35A_M7_V2_PSHOLD
};

struct y35a_m7_boot_mask_v2 {
    uint32_t probes;  /* v1 bits 0..3, including status-only bit 3 */
    uint32_t desktop; /* flags above, in their wire positions */
    uint32_t pshold;  /* 0 omitted, 1 halt, 2 reboot. No action is performed. */
};

/* All three functions return 0 on success, -1 with zero output on error.
 * The numeric codec checks the wire format before legacy overrides. */
int y35a_m7_decode_v2(uint32_t word, struct y35a_m7_boot_mask_v2 *out);
int y35a_m7_encode_v2(const struct y35a_m7_boot_mask_v2 *fields, uint32_t *out);

/* Resolve the complete XNU line (capacity includes NUL, 256 bytes max).
 * One optional y35a_m7=<1..8 hex digits>, optional 0x. Explicit desktop
 * and y35a_pshold keys win in either order. Resolve ECM before use. */
int y35a_m7_parse_v2(const char *args, size_t capacity, struct y35a_m7_boot_mask_v2 *out);

/* Only callers using this adapter need to link v1. Its parser accepts just
 * the probe nibble. Project it only after validating the entire v2 line. */
static inline struct y35a_m7_result_v1 y35a_m7_probe_dispatch_v2(
    const char *args, size_t capacity, const struct y35a_m7_probes_v1 *probes)
{
    struct y35a_m7_boot_mask_v2 fields;
    if (y35a_m7_parse_v2(args, capacity, &fields) != 0) {
        const struct y35a_m7_result_v1 invalid = {0, 0, 0, 0, 1};
        return invalid;
    }
    /* Immutable tokens keep the freestanding adapter free of a stack buffer. */
    static const char tokens[16][sizeof("y35a_m7=f")] = {
        "y35a_m7=0", "y35a_m7=1", "y35a_m7=2", "y35a_m7=3",
        "y35a_m7=4", "y35a_m7=5", "y35a_m7=6", "y35a_m7=7",
        "y35a_m7=8", "y35a_m7=9", "y35a_m7=a", "y35a_m7=b",
        "y35a_m7=c", "y35a_m7=d", "y35a_m7=e", "y35a_m7=f"
    };
    return y35a_m7_probe_dispatch_v1(tokens[fields.probes], sizeof(tokens[0]), probes);
}

#ifdef __cplusplus
}
#endif
#endif
