#ifndef Y35A_L51_AUDIO_FMT_V144_H
#define Y35A_L51_AUDIO_FMT_V144_H

#include <stddef.h>
#include <stdint.h>
#include <stdio.h>

/*
 * Fixed-format single-line emitter for the Y35A-L51-AUDIO: prefix (v144).
 * Pure formatter: no register access, no write, no address computation.
 * Every value is supplied by the caller. The gpio9 raw bit and status come
 * from the read-only sampler y35a_audio_gpio9_hph_det_ro_v144.h; the CDC
 * identity is supplied by the caller. Polarity is always printed UNVERIFIED.
 *
 * Output: one LF-terminated line, at most 96 bytes including the LF:
 *   Y35A-L51-AUDIO: g9=<0|1|na> st=<int> pol=UNVERIFIED cdc_d=<na|II/SS> cdc_a=<na|II/SS>
 *
 * Returns bytes written (LF included). Returns -4921 when buf or in is NULL,
 * or cap is below 97. Returns -4925 when have_raw is set and the raw bit is
 * not 0 or 1. Both codes are reused from the sampler; no new codes.
 */

#define Y35A_L51_AUDIO_LINE_MAX 96
#define Y35A_L51_AUDIO_ERR_NULL_ARG (-4921)
#define Y35A_L51_AUDIO_ERR_BAD_RAW_BIT (-4925)

typedef struct y35a_l51_audio_in {
    int gpio9_have_raw;
    uint32_t gpio9_raw_bit;
    int gpio9_status;
    int cdc_d_have;
    uint8_t cdc_d_id;
    uint8_t cdc_d_sub;
    int cdc_a_have;
    uint8_t cdc_a_id;
    uint8_t cdc_a_sub;
} y35a_l51_audio_in_t;

#define Y35A_L51_AUDIO_IN_DEFAULT {0, 0u, (-4920), 0, 0u, 0u, 0, 0u, 0u}

static inline int y35a_l51_audio_fmt(char *buf, size_t cap, const y35a_l51_audio_in_t *in)
{
    char gpio9[32];
    char cdc_d[32];
    char cdc_a[32];
    int written;

    if (buf == NULL || in == NULL || cap < (size_t)Y35A_L51_AUDIO_LINE_MAX + 1u) {
        return Y35A_L51_AUDIO_ERR_NULL_ARG;
    }
    if (in->gpio9_have_raw != 0 && in->gpio9_raw_bit > 1u) {
        return Y35A_L51_AUDIO_ERR_BAD_RAW_BIT;
    }
    if (in->gpio9_have_raw != 0) {
        (void)snprintf(gpio9, sizeof gpio9, "%u", (unsigned)in->gpio9_raw_bit);
    } else {
        (void)snprintf(gpio9, sizeof gpio9, "na");
    }
    if (in->cdc_d_have != 0) {
        (void)snprintf(cdc_d, sizeof cdc_d, "%02X/%02X", (unsigned)in->cdc_d_id, (unsigned)in->cdc_d_sub);
    } else {
        (void)snprintf(cdc_d, sizeof cdc_d, "na");
    }
    if (in->cdc_a_have != 0) {
        (void)snprintf(cdc_a, sizeof cdc_a, "%02X/%02X", (unsigned)in->cdc_a_id, (unsigned)in->cdc_a_sub);
    } else {
        (void)snprintf(cdc_a, sizeof cdc_a, "na");
    }
    written = snprintf(buf, cap, "Y35A-L51-AUDIO: g9=%s st=%d pol=UNVERIFIED cdc_d=%s cdc_a=%s\n",
                       gpio9, in->gpio9_status, cdc_d, cdc_a);
    if (written < 0 || (size_t)written >= cap) {
        return Y35A_L51_AUDIO_ERR_NULL_ARG;
    }
    return written;
}

#endif
