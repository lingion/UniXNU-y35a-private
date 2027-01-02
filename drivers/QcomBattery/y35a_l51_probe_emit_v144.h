/*
 * y35a_l51_probe_emit_v144.h
 *
 * Offline draft: firmware-side print sites for the live-51 probe family.
 * Header-only, freestanding, C11 and C++17. No allocation, no floating point,
 * no stdio, no register access, no write path.
 *
 * accept_live51_full_v4.py reads exactly these row shapes out of the locked
 * head, each with its own grammar. The three CDC encodings stay separate on
 * purpose (AWS-SS F11):
 *
 *   Y35A-L51:smb s=M m=K e=EEEEEEEE b=CCDD v=0        mandatory, frozen v2
 *   Y35A-L51:ocv s=M m=KK e=EEEEEEEE b=x6 le=LLLL be=BBBB v=0
 *   Y35A-L51:cdc s=M m=K e=EEEEEEEE d=DDDD a=AAAA v=0  mandatory, frozen v2
 *   Y35A-L51:cd  s=M m=K e=EEEEEEEE w=WWWWWWWW l=L p=P v=0
 *   Y35A-L51-BATT: st=M m=K e=EEEEEEEE smb[3d,3e]=CCDD ocv[6a,6b]x3=x6 vadc[6,31]=VVVVBBBB v=0
 *   Y35A-L51-AUDIO: g9=0|1|na st=INT pol=UNVERIFIED cdc_d=II/SS cdc_a=II/SS
 *   Y35A-L51: D=II/SS A=II/SS G9=X                   optional PATHB
 *   Y35A-L51-VADC: ch0a=XXXX ch09=XXXX v=0           optional two-point ref
 *
 * Every value is read through a caller-supplied read-only callback. This
 * header computes an address from a fixed table only; it never issues a
 * store, a write callback, a clock change, a reset or an ack. There is
 * deliberately no write callback typedef in this file.
 *
 * Compile gate: Y35A_L51_PROBE_ENABLE defaults to 0. While it is 0 every
 * entry point returns Y35A_L51_PROBE_ERR_GATED before it looks at any
 * callback, so a closed gate performs zero reads and emits zero lines.
 *
 * A failed read is never published as data. The row is still emitted, with
 * the status and mask the frozen decoders require for that case, which is
 * what lets a real capture stay well-formed when a register read fails.
 * Nothing here is a hardware verdict: hardware_verified is 0 by construction.
 */

#ifndef Y35A_L51_PROBE_EMIT_V144_H
#define Y35A_L51_PROBE_EMIT_V144_H

#include <stddef.h>
#include <stdint.h>

#ifdef __cplusplus
extern "C" {
#endif

#ifndef Y35A_L51_PROBE_ENABLE
#define Y35A_L51_PROBE_ENABLE 0
#endif
#if Y35A_L51_PROBE_ENABLE != 0 && Y35A_L51_PROBE_ENABLE != 1
#error Y35A_L51_PROBE_ENABLE_must_be_zero_or_one
#endif

#if defined(__GNUC__) || defined(__clang__)
#define Y35A_L51_PROBE_API static inline __attribute__((unused))
#else
#define Y35A_L51_PROBE_API static inline
#endif

/* ---- result codes ------------------------------------------------------- */

#define Y35A_L51_PROBE_OK 0
#define Y35A_L51_PROBE_ERR_GATED (-4950)
#define Y35A_L51_PROBE_ERR_NULL_ARG (-4951)
#define Y35A_L51_PROBE_ERR_NO_CALLBACK (-4952)
#define Y35A_L51_PROBE_ERR_BUFFER (-4953)
#define Y35A_L51_PROBE_ERR_BAD_VALUE (-4954)
#define Y35A_L51_PROBE_ERR_NOT_WHITELISTED (-4955)

/* ---- fixed read-only target table --------------------------------------- */
/*
 * The address set is a closed table, not caller input. Each entry mirrors an
 * address an existing af4f1c94 probe header already documents as
 * UNVERIFIED_ON_PD1502:
 *   SMB358  0x57 reg 0x3D / 0x3E        (y35a_smb358_status_ro_v144.h)
 *   VM_BMS  0x406A..0x406D              (OCV_DATA0..3)
 *   PM8916  CDC_D 0xF004 / 0xF005, CDC_A 0xF104 / 0xF105
 *   VADC    chan 6 / 31 / 0x0A / 0x09
 *   TLMM    GPIO38 (SDHC2 card detect), GPIO9 (headset detect)
 */

#define Y35A_L51_PROBE_SMB358_BUS 4u
#define Y35A_L51_PROBE_SMB358_ADDR7 0x57u
#define Y35A_L51_PROBE_REG_STATUS_C 0x3Du
#define Y35A_L51_PROBE_REG_STATUS_D 0x3Eu

#define Y35A_L51_PROBE_REG_OCV_DATA0 0x406Au
#define Y35A_L51_PROBE_REG_OCV_DATA1 0x406Bu

/* VM_BMS (OCV_DATA0/1) is SID 0; PM8916 CDC_D/CDC_A is SID 1
 * (y35a_pm8916_battery_ro_v1.h:48, y35a_pm8916_cdc_ro_probe_v144.h:61). */
#define Y35A_L51_PROBE_SPMI_SID 0u
#define Y35A_L51_PROBE_CDC_SPMI_SID 1u
#define Y35A_L51_PROBE_CDC_D_TYPE 0xF004u
#define Y35A_L51_PROBE_CDC_D_SUB 0xF005u
#define Y35A_L51_PROBE_CDC_A_TYPE 0xF104u
#define Y35A_L51_PROBE_CDC_A_SUB 0xF105u

#define Y35A_L51_PROBE_VADC_CHAN_VBAT 6u
#define Y35A_L51_PROBE_VADC_CHAN_BATT_ID 31u
#define Y35A_L51_PROBE_VADC_CHAN_REF_A 0x0Au
#define Y35A_L51_PROBE_VADC_CHAN_REF_B 0x09u
#define Y35A_L51_PROBE_VADC_BITS 15u
#define Y35A_L51_PROBE_VADC_CODE_MAX 32767u

#define Y35A_L51_PROBE_TLMM_WINDOW 0x01000000u
#define Y35A_L51_PROBE_TLMM_STRIDE 0x1000u
#define Y35A_L51_PROBE_TLMM_REG_IN_OUT 0x4u
#define Y35A_L51_PROBE_GPIO9 9u
#define Y35A_L51_PROBE_GPIO38 38u

/* ---- line budgets (bytes, LF included) ---------------------------------- */

#define Y35A_L51_PROBE_SMB_MAX 64u
#define Y35A_L51_PROBE_OCV_MAX 96u
#define Y35A_L51_PROBE_CDC_MAX 64u
#define Y35A_L51_PROBE_CD_MAX 80u
#define Y35A_L51_PROBE_BATT_MAX 128u
#define Y35A_L51_PROBE_AUDIO_MAX 96u
#define Y35A_L51_PROBE_PATHB_MAX 32u
#define Y35A_L51_PROBE_VADC_MAX 48u

/* ---- decoder status and mask codes -------------------------------------- */
/*
 * The frozen decoder accepts s in {0, 4, 5} (6 only for ocv) and requires the
 * row to be self-consistent:
 *   s=0  mask is full and error is 0
 *   s=4  mask is 0 and error is 0        (no callback)
 *   s=5  mask is not full and error != 0 (read failed)
 * The formatters derive the status from the mask and the error, so a row can
 * never contradict itself.
 */

#define Y35A_L51_PROBE_ST_COMPLETE 0u
#define Y35A_L51_PROBE_ST_NO_CALLBACK 4u
#define Y35A_L51_PROBE_ST_IO 5u

#define Y35A_L51_PROBE_MASK_SMB 0x03u
#define Y35A_L51_PROBE_MASK_OCV 0x3Fu
#define Y35A_L51_PROBE_MASK_CDC 0x0Fu
#define Y35A_L51_PROBE_MASK_CD 0x01u
#define Y35A_L51_PROBE_MASK_BATT 0x0Fu

#define Y35A_L51_PROBE_IO_ERROR 0x00000001u

/* Audio sampler status codes (y35a_audio_gpio9_hph_det_ro_v144.h). The
 * decoder ties g9 to st: g9=na needs one of -4920/-4921/-4924, g9=0|1 needs
 * one of 0/-4922/-4923. Polarity is UNVERIFIED, so a successful raw read is
 * reported as -4922 and a read that did not happen as -4920. */
#define Y35A_L51_PROBE_AUDIO_ST_RAW_READ (-4922)
#define Y35A_L51_PROBE_AUDIO_ST_GATE_CLOSED (-4920)

/* ---- read-only callbacks ------------------------------------------------ */

typedef int (*y35a_l51_probe_i2c_read_fn)(void *ctx, uint8_t bus_alias,
                                          uint8_t addr7, uint8_t reg,
                                          uint8_t *out_byte);

typedef int (*y35a_l51_probe_spmi_read_fn)(void *ctx, uint8_t sid,
                                           uint16_t addr, uint8_t *out_byte);

typedef int (*y35a_l51_probe_vadc_read_fn)(void *ctx, uint8_t chan,
                                           uint16_t *out_code);

typedef int (*y35a_l51_probe_mmio_read32_fn)(void *ctx, uint32_t addr,
                                             uint32_t *out_value);

typedef struct y35a_l51_probe_io {
    void *i2c_ctx;
    y35a_l51_probe_i2c_read_fn i2c_read;
    void *spmi_ctx;
    y35a_l51_probe_spmi_read_fn spmi_read;
    void *vadc_ctx;
    y35a_l51_probe_vadc_read_fn vadc_read;
    void *mmio_ctx;
    y35a_l51_probe_mmio_read32_fn mmio_read32;
} y35a_l51_probe_io_t;

#define Y35A_L51_PROBE_IO_DEFAULT {NULL, NULL, NULL, NULL, NULL, NULL, NULL, NULL}

/* ---- raw sample --------------------------------------------------------- */

typedef struct y35a_l51_probe_sample {
    uint8_t smb_c;
    uint8_t smb_d;
    uint8_t smb_have_c;
    uint8_t smb_have_d;
    uint32_t smb_error;

    uint8_t ocv[6];
    uint16_t ocv_le;
    uint16_t ocv_be;
    uint8_t ocv_have;
    uint32_t ocv_error;

    uint8_t cdc_dt;
    uint8_t cdc_ds;
    uint8_t cdc_at;
    uint8_t cdc_as;
    uint8_t cdc_have_d;
    uint8_t cdc_have_a;
    uint32_t cdc_error;

    uint32_t cd_word;
    uint8_t cd_have;
    uint32_t cd_error;

    uint8_t gpio9_raw;
    uint8_t gpio9_have;

    uint16_t vadc6;
    uint16_t vadc31;
    uint16_t vadc_ref_a;
    uint16_t vadc_ref_b;
    uint8_t vadc_have6;
    uint8_t vadc_have31;
    uint8_t vadc_have_a;
    uint8_t vadc_have_b;
} y35a_l51_probe_sample_t;

#define Y35A_L51_PROBE_SAMPLE_DEFAULT \
    { 0u, 0u, 0u, 0u, 0u, \
      {0u, 0u, 0u, 0u, 0u, 0u}, 0u, 0u, 0u, 0u, \
      0u, 0u, 0u, 0u, 0u, 0u, 0u, \
      0u, 0u, 0u, \
      0u, 0u, \
      0u, 0u, 0u, 0u, 0u, 0u, 0u, 0u }

static inline void y35a_l51_probe_clear_sample(y35a_l51_probe_sample_t *s)
{
    if (s == NULL) {
        return;
    }
    {
        const y35a_l51_probe_sample_t blank = Y35A_L51_PROBE_SAMPLE_DEFAULT;
        *s = blank;
    }
}

/* ---- small formatter helpers -------------------------------------------- */

static inline size_t y35a_l51_probe_hex_lower(char *out, size_t offset,
                                              uint8_t value)
{
    static const char digits[] = "0123456789abcdef";
    out[offset] = digits[(value >> 4) & 0x0Fu];
    out[offset + 1u] = digits[value & 0x0Fu];
    return offset + 2u;
}

static inline size_t y35a_l51_probe_hex_nibble(char *out, size_t offset,
                                               unsigned value)
{
    static const char digits[] = "0123456789abcdef";
    out[offset] = digits[value & 0x0Fu];
    return offset + 1u;
}

static inline size_t y35a_l51_probe_hex16_lower(char *out, size_t offset,
                                                uint16_t value)
{
    offset = y35a_l51_probe_hex_lower(out, offset, (uint8_t)(value >> 8));
    return y35a_l51_probe_hex_lower(out, offset, (uint8_t)(value & 0xFFu));
}

static inline size_t y35a_l51_probe_hex16_upper(char *out, size_t offset,
                                                uint16_t value)
{
    static const char digits[] = "0123456789ABCDEF";
    out[offset] = digits[(value >> 12) & 0x0Fu];
    out[offset + 1u] = digits[(value >> 8) & 0x0Fu];
    out[offset + 2u] = digits[(value >> 4) & 0x0Fu];
    out[offset + 3u] = digits[value & 0x0Fu];
    return offset + 4u;
}

static inline size_t y35a_l51_probe_hex32_lower(char *out, size_t offset,
                                                uint32_t value)
{
    offset = y35a_l51_probe_hex_lower(out, offset, (uint8_t)(value >> 24));
    offset = y35a_l51_probe_hex_lower(out, offset, (uint8_t)(value >> 16));
    offset = y35a_l51_probe_hex_lower(out, offset, (uint8_t)(value >> 8));
    return y35a_l51_probe_hex_lower(out, offset, (uint8_t)(value & 0xFFu));
}

static inline size_t y35a_l51_probe_hex_pair_upper(char *out, size_t offset,
                                                   uint8_t hi, uint8_t lo)
{
    static const char digits[] = "0123456789ABCDEF";
    out[offset] = digits[(hi >> 4) & 0x0Fu];
    out[offset + 1u] = digits[hi & 0x0Fu];
    out[offset + 2u] = '/';
    out[offset + 3u] = digits[(lo >> 4) & 0x0Fu];
    out[offset + 4u] = digits[lo & 0x0Fu];
    return offset + 5u;
}

static inline size_t y35a_l51_probe_put(char *out, size_t offset,
                                        const char *text)
{
    size_t i = 0u;
    while (text[i] != '\0') {
        out[offset + i] = text[i];
        i += 1u;
    }
    return offset + i;
}

static inline size_t y35a_l51_probe_put_uint(char *out, size_t offset,
                                             unsigned value)
{
    char digits[16];
    size_t count = 0u;
    if (value == 0u) {
        out[offset] = '0';
        return offset + 1u;
    }
    while (value > 0u && count < sizeof(digits)) {
        digits[count] = (char)('0' + (value % 10u));
        value /= 10u;
        count += 1u;
    }
    while (count > 0u) {
        count -= 1u;
        out[offset] = digits[count];
        offset += 1u;
    }
    return offset;
}

static inline size_t y35a_l51_probe_put_int(char *out, size_t offset,
                                            int value)
{
    if (value < 0) {
        out[offset] = '-';
        offset += 1u;
        return y35a_l51_probe_put_uint(out, offset,
                                       (unsigned)(-(value + 1)) + 1u);
    }
    return y35a_l51_probe_put_uint(out, offset, (unsigned)value);
}

/*
 * Status for one probe row, derived from its mask and error so the row can
 * never contradict itself. `full` is the mask value for a complete read.
 */
typedef struct y35a_l51_probe_row_state {
    unsigned status;
    unsigned mask;
    uint32_t error;
} y35a_l51_probe_row_state_t;

static inline y35a_l51_probe_row_state_t y35a_l51_probe_row_state(
    unsigned mask, unsigned full, uint32_t error)
{
    y35a_l51_probe_row_state_t st;
    st.mask = mask;
    st.error = error;
    if (error == 0u && mask == full) {
        st.status = Y35A_L51_PROBE_ST_COMPLETE;
    } else if (error == 0u && mask == 0u) {
        st.status = Y35A_L51_PROBE_ST_NO_CALLBACK;
    } else {
        st.status = Y35A_L51_PROBE_ST_IO;
        st.error = (error != 0u) ? error : Y35A_L51_PROBE_IO_ERROR;
        if (st.mask == full) {
            st.mask = 0u;
        }
    }
    return st;
}

/*
 * The frozen decoder only accepts a closed set of mask values per row:
 *   smb  m in {0, 1, 3}   (a STATUS_D-only read has no legal mask)
 *   cdc  m in {0, 1, 3, 7, f}  (a CDC_A-only read has no legal mask)
 *   ocv  m in {0, 1, 3, 7, f, 1f, 3f}  (only 0 or full exist here)
 *   cd   m in {0, 1}
 * A partial read that has no legal mask is reported as a failed read with
 * mask 0 and a nonzero error, so the row never trips the regex.
 */
static inline y35a_l51_probe_row_state_t y35a_l51_probe_legal_state(
    unsigned mask, unsigned full, unsigned partial_bits, uint32_t error)
{
    unsigned clamped = mask;
    if (error == 0u && mask != full && (mask & ~partial_bits) != 0u) {
        clamped = 0u;
        error = Y35A_L51_PROBE_IO_ERROR;
    }
    return y35a_l51_probe_row_state(clamped, full, error);
}

/* ---- row formatters ----------------------------------------------------- */
/*
 * Each formatter is a pure function of the sample it is handed: no read, no
 * write, no callback. It returns the bytes written (LF included) or a
 * negative result code.
 */

Y35A_L51_PROBE_API int y35a_l51_probe_fmt_smb(
    char *out, size_t capacity, const y35a_l51_probe_sample_t *s)
{
    size_t offset = 0u;
    unsigned mask;
    y35a_l51_probe_row_state_t st;
    uint8_t c;
    uint8_t d;

    if (out == NULL || s == NULL || capacity < (size_t)Y35A_L51_PROBE_SMB_MAX + 1u) {
        return Y35A_L51_PROBE_ERR_NULL_ARG;
    }
    mask = (s->smb_have_c != 0u ? 0x01u : 0u) |
           (s->smb_have_d != 0u ? 0x02u : 0u);
    /*
     * smb grammar allows m=3 (both bytes), m=1 (only STATUS_C) and m=0.
     * A STATUS_D-only read (mask 2) is not in the grammar and is published
     * as a failed read so the mandatory row stays parseable.
     */
    st = y35a_l51_probe_legal_state(mask, Y35A_L51_PROBE_MASK_SMB, 0x01u,
                                    s->smb_error);
    /* A failed row never publishes a byte, even when one read succeeded. */
    c = (st.status == Y35A_L51_PROBE_ST_COMPLETE) ? s->smb_c : 0u;
    d = (st.status == Y35A_L51_PROBE_ST_COMPLETE) ? s->smb_d : 0u;

    offset = y35a_l51_probe_put(out, offset, "Y35A-L51:smb s=");
    offset = y35a_l51_probe_put_uint(out, offset, st.status);
    offset = y35a_l51_probe_put(out, offset, " m=");
    offset = y35a_l51_probe_hex_nibble(out, offset, st.mask);
    offset = y35a_l51_probe_put(out, offset, " e=");
    offset = y35a_l51_probe_hex32_lower(out, offset, st.error);
    offset = y35a_l51_probe_put(out, offset, " b=");
    offset = y35a_l51_probe_hex_lower(out, offset, c);
    offset = y35a_l51_probe_hex_lower(out, offset, d);
    offset = y35a_l51_probe_put(out, offset, " v=0\n");
    out[offset] = '\0';
    return (int)offset;
}

Y35A_L51_PROBE_API int y35a_l51_probe_fmt_ocv(
    char *out, size_t capacity, const y35a_l51_probe_sample_t *s)
{
    size_t offset = 0u;
    y35a_l51_probe_row_state_t st;
    int i;

    if (out == NULL || s == NULL || capacity < (size_t)Y35A_L51_PROBE_OCV_MAX + 1u) {
        return Y35A_L51_PROBE_ERR_NULL_ARG;
    }
    st = y35a_l51_probe_row_state(s->ocv_have != 0u
                                      ? (unsigned)Y35A_L51_PROBE_MASK_OCV
                                      : 0u,
                                  Y35A_L51_PROBE_MASK_OCV, s->ocv_error);

    offset = y35a_l51_probe_put(out, offset, "Y35A-L51:ocv s=");
    offset = y35a_l51_probe_put_uint(out, offset, st.status);
    offset = y35a_l51_probe_put(out, offset, " m=");
    offset = y35a_l51_probe_hex_lower(out, offset, (uint8_t)st.mask);
    offset = y35a_l51_probe_put(out, offset, " e=");
    offset = y35a_l51_probe_hex32_lower(out, offset, st.error);
    offset = y35a_l51_probe_put(out, offset, " b=");
    for (i = 0; i < 6; i += 1) {
        offset = y35a_l51_probe_hex_lower(
            out, offset, st.status == Y35A_L51_PROBE_ST_COMPLETE
                             ? s->ocv[i] : 0u);
    }
    offset = y35a_l51_probe_put(out, offset, " le=");
    offset = y35a_l51_probe_hex16_lower(
        out, offset,
        st.status == Y35A_L51_PROBE_ST_COMPLETE ? s->ocv_le : 0u);
    offset = y35a_l51_probe_put(out, offset, " be=");
    offset = y35a_l51_probe_hex16_lower(
        out, offset,
        st.status == Y35A_L51_PROBE_ST_COMPLETE ? s->ocv_be : 0u);
    offset = y35a_l51_probe_put(out, offset, " v=0\n");
    out[offset] = '\0';
    return (int)offset;
}

Y35A_L51_PROBE_API int y35a_l51_probe_fmt_cdc(
    char *out, size_t capacity, const y35a_l51_probe_sample_t *s)
{
    size_t offset = 0u;
    unsigned mask;
    y35a_l51_probe_row_state_t st;

    if (out == NULL || s == NULL || capacity < (size_t)Y35A_L51_PROBE_CDC_MAX + 1u) {
        return Y35A_L51_PROBE_ERR_NULL_ARG;
    }
    /*
     * The frozen decoder's CDC mask is a bit ladder: 0x3 once CDC_D has been
     * read, 0xF when both have. 0x7 is the ladder step after a partial CDC_A
     * pair, 0xC is not in the grammar, so a CDC_A-only read (mask 0xC) is
     * published as a failed read with mask 0 and a nonzero error.
     */
    mask = (s->cdc_have_d != 0u ? 0x03u : 0u) |
           (s->cdc_have_a != 0u ? 0x0Cu : 0u);
    st = y35a_l51_probe_legal_state(mask, Y35A_L51_PROBE_MASK_CDC, 0x03u,
                                    s->cdc_error);

    offset = y35a_l51_probe_put(out, offset, "Y35A-L51:cdc s=");
    offset = y35a_l51_probe_put_uint(out, offset, st.status);
    offset = y35a_l51_probe_put(out, offset, " m=");
    offset = y35a_l51_probe_hex_nibble(out, offset, st.mask);
    offset = y35a_l51_probe_put(out, offset, " e=");
    offset = y35a_l51_probe_hex32_lower(out, offset, st.error);
    offset = y35a_l51_probe_put(out, offset, " d=");
    offset = y35a_l51_probe_hex_lower(out, offset,
                                      st.status == Y35A_L51_PROBE_ST_COMPLETE
                                          ? s->cdc_dt : 0u);
    offset = y35a_l51_probe_hex_lower(out, offset,
                                      st.status == Y35A_L51_PROBE_ST_COMPLETE
                                          ? s->cdc_ds : 0u);
    offset = y35a_l51_probe_put(out, offset, " a=");
    offset = y35a_l51_probe_hex_lower(out, offset,
                                      st.status == Y35A_L51_PROBE_ST_COMPLETE
                                          ? s->cdc_at : 0u);
    offset = y35a_l51_probe_hex_lower(out, offset,
                                      st.status == Y35A_L51_PROBE_ST_COMPLETE
                                          ? s->cdc_as : 0u);
    offset = y35a_l51_probe_put(out, offset, " v=0\n");
    out[offset] = '\0';
    return (int)offset;
}

Y35A_L51_PROBE_API int y35a_l51_probe_fmt_cd(
    char *out, size_t capacity, const y35a_l51_probe_sample_t *s)
{
    size_t offset = 0u;
    y35a_l51_probe_row_state_t st;
    uint32_t word;

    if (out == NULL || s == NULL || capacity < (size_t)Y35A_L51_PROBE_CD_MAX + 1u) {
        return Y35A_L51_PROBE_ERR_NULL_ARG;
    }
    st = y35a_l51_probe_row_state(
        s->cd_have != 0u ? (unsigned)Y35A_L51_PROBE_MASK_CD : 0u,
        Y35A_L51_PROBE_MASK_CD, s->cd_error);
    word = (st.status == Y35A_L51_PROBE_ST_COMPLETE) ? s->cd_word : 0u;

    offset = y35a_l51_probe_put(out, offset, "Y35A-L51:cd s=");
    offset = y35a_l51_probe_put_uint(out, offset, st.status);
    offset = y35a_l51_probe_put(out, offset, " m=");
    offset = y35a_l51_probe_hex_nibble(out, offset, st.mask);
    offset = y35a_l51_probe_put(out, offset, " e=");
    offset = y35a_l51_probe_hex32_lower(out, offset, st.error);
    offset = y35a_l51_probe_put(out, offset, " w=");
    offset = y35a_l51_probe_hex32_lower(out, offset, word);
    offset = y35a_l51_probe_put(out, offset, " l=");
    if (st.status == Y35A_L51_PROBE_ST_COMPLETE) {
        offset = y35a_l51_probe_put_uint(out, offset, (unsigned)(word & 1u));
        offset = y35a_l51_probe_put(out, offset, " p=");
        offset = y35a_l51_probe_put_uint(out, offset,
                                         (unsigned)((word & 1u) ^ 1u));
    } else {
        offset = y35a_l51_probe_put(out, offset, "x p=x");
    }
    offset = y35a_l51_probe_put(out, offset, " v=0\n");
    out[offset] = '\0';
    return (int)offset;
}

Y35A_L51_PROBE_API int y35a_l51_probe_fmt_batt(
    char *out, size_t capacity, const y35a_l51_probe_sample_t *s)
{
    size_t offset = 0u;
    unsigned mask;
    y35a_l51_probe_row_state_t st;
    uint8_t b0;
    uint8_t b1;

    if (out == NULL || s == NULL ||
        capacity < (size_t)Y35A_L51_PROBE_BATT_MAX + 1u) {
        return Y35A_L51_PROBE_ERR_NULL_ARG;
    }
    mask = (s->smb_have_c != 0u ? 0x01u : 0u) |
           (s->smb_have_d != 0u ? 0x02u : 0u) |
           (s->vadc_have6 != 0u ? 0x04u : 0u) |
           (s->vadc_have31 != 0u ? 0x08u : 0u);
    st = y35a_l51_probe_row_state(mask, Y35A_L51_PROBE_MASK_BATT,
                                  s->smb_error | s->ocv_error);
    b0 = s->ocv_have != 0u ? s->ocv[0] : 0u;
    b1 = s->ocv_have != 0u ? s->ocv[1] : 0u;

    offset = y35a_l51_probe_put(out, offset, "Y35A-L51-BATT: st=");
    offset = y35a_l51_probe_put_uint(out, offset, st.status);
    offset = y35a_l51_probe_put(out, offset, " m=");
    offset = y35a_l51_probe_hex_lower(out, offset, (uint8_t)st.mask);
    offset = y35a_l51_probe_put(out, offset, " e=");
    offset = y35a_l51_probe_hex32_lower(out, offset, st.error);
    offset = y35a_l51_probe_put(out, offset, " smb[3d,3e]=");
    offset = y35a_l51_probe_hex_lower(out, offset,
                                      (st.mask & 0x01u) != 0u ? s->smb_c : 0u);
    offset = y35a_l51_probe_hex_lower(out, offset,
                                      (st.mask & 0x02u) != 0u ? s->smb_d : 0u);
    offset = y35a_l51_probe_put(out, offset, " ocv[6a,6b]x3=");
    offset = y35a_l51_probe_hex_lower(out, offset, b0);
    offset = y35a_l51_probe_hex_lower(out, offset, b1);
    offset = y35a_l51_probe_hex_lower(out, offset, b0);
    offset = y35a_l51_probe_hex_lower(out, offset, b1);
    offset = y35a_l51_probe_hex_lower(out, offset, b0);
    offset = y35a_l51_probe_hex_lower(out, offset, b1);
    offset = y35a_l51_probe_put(out, offset, " vadc[6,31]=");
    offset = y35a_l51_probe_hex16_lower(
        out, offset, (st.mask & 0x04u) != 0u ? s->vadc6 : 0u);
    offset = y35a_l51_probe_hex16_lower(
        out, offset, (st.mask & 0x08u) != 0u ? s->vadc31 : 0u);
    offset = y35a_l51_probe_put(out, offset, " v=0\n");
    out[offset] = '\0';
    return (int)offset;
}

Y35A_L51_PROBE_API int y35a_l51_probe_fmt_audio(
    char *out, size_t capacity, const y35a_l51_probe_sample_t *s)
{
    size_t offset = 0u;

    if (out == NULL || s == NULL ||
        capacity < (size_t)Y35A_L51_PROBE_AUDIO_MAX + 1u) {
        return Y35A_L51_PROBE_ERR_NULL_ARG;
    }
    offset = y35a_l51_probe_put(out, offset, "Y35A-L51-AUDIO: g9=");
    if (s->gpio9_have != 0u) {
        offset = y35a_l51_probe_put_uint(out, offset,
                                         (unsigned)(s->gpio9_raw & 1u));
        offset = y35a_l51_probe_put(out, offset, " st=");
        offset = y35a_l51_probe_put_int(
            out, offset, Y35A_L51_PROBE_AUDIO_ST_RAW_READ);
    } else {
        offset = y35a_l51_probe_put(out, offset, "na st=");
        offset = y35a_l51_probe_put_int(
            out, offset, Y35A_L51_PROBE_AUDIO_ST_GATE_CLOSED);
    }
    offset = y35a_l51_probe_put(out, offset, " pol=UNVERIFIED cdc_d=");
    if (s->cdc_have_d != 0u) {
        offset = y35a_l51_probe_hex_pair_upper(out, offset, s->cdc_dt,
                                               s->cdc_ds);
    } else {
        offset = y35a_l51_probe_put(out, offset, "na");
    }
    offset = y35a_l51_probe_put(out, offset, " cdc_a=");
    if (s->cdc_have_a != 0u) {
        offset = y35a_l51_probe_hex_pair_upper(out, offset, s->cdc_at,
                                               s->cdc_as);
    } else {
        offset = y35a_l51_probe_put(out, offset, "na");
    }
    offset = y35a_l51_probe_put(out, offset, "\n");
    out[offset] = '\0';
    return (int)offset;
}

Y35A_L51_PROBE_API int y35a_l51_probe_fmt_pathb(
    char *out, size_t capacity, const y35a_l51_probe_sample_t *s)
{
    size_t offset = 0u;

    if (out == NULL || s == NULL ||
        capacity < (size_t)Y35A_L51_PROBE_PATHB_MAX + 1u) {
        return Y35A_L51_PROBE_ERR_NULL_ARG;
    }
    if (s->cdc_have_d == 0u || s->cdc_have_a == 0u || s->gpio9_have == 0u) {
        return Y35A_L51_PROBE_ERR_BAD_VALUE;
    }
    offset = y35a_l51_probe_put(out, offset, "Y35A-L51: D=");
    offset = y35a_l51_probe_hex_pair_upper(out, offset, s->cdc_dt, s->cdc_ds);
    offset = y35a_l51_probe_put(out, offset, " A=");
    offset = y35a_l51_probe_hex_pair_upper(out, offset, s->cdc_at, s->cdc_as);
    offset = y35a_l51_probe_put(out, offset, " G9=");
    offset = y35a_l51_probe_put_uint(out, offset,
                                     (unsigned)(s->gpio9_raw & 1u));
    offset = y35a_l51_probe_put(out, offset, "\n");
    out[offset] = '\0';
    return (int)offset;
}

Y35A_L51_PROBE_API int y35a_l51_probe_fmt_vadc(
    char *out, size_t capacity, const y35a_l51_probe_sample_t *s)
{
    size_t offset = 0u;

    if (out == NULL || s == NULL ||
        capacity < (size_t)Y35A_L51_PROBE_VADC_MAX + 1u) {
        return Y35A_L51_PROBE_ERR_NULL_ARG;
    }
    if (s->vadc_have_a == 0u || s->vadc_have_b == 0u) {
        return Y35A_L51_PROBE_ERR_BAD_VALUE;
    }
    if (s->vadc_ref_a > Y35A_L51_PROBE_VADC_CODE_MAX ||
        s->vadc_ref_b > Y35A_L51_PROBE_VADC_CODE_MAX) {
        return Y35A_L51_PROBE_ERR_BAD_VALUE;
    }
    offset = y35a_l51_probe_put(out, offset, "Y35A-L51-VADC: ch0a=");
    offset = y35a_l51_probe_hex16_upper(out, offset, s->vadc_ref_a);
    offset = y35a_l51_probe_put(out, offset, " ch09=");
    offset = y35a_l51_probe_hex16_upper(out, offset, s->vadc_ref_b);
    offset = y35a_l51_probe_put(out, offset, " v=0\n");
    out[offset] = '\0';
    return (int)offset;
}

/* ---- read-only capture --------------------------------------------------- */
/*
 * Walks the fixed table and asks the caller for each value. A failed read
 * sets the row's error, leaves its mask bit clear, and is never published as
 * data. No register is written, no clock is changed, no reset is issued.
 */

Y35A_L51_PROBE_API int y35a_l51_probe_capture(
    const y35a_l51_probe_io_t *io, y35a_l51_probe_sample_t *out)
{
    if (out == NULL) {
        return Y35A_L51_PROBE_ERR_NULL_ARG;
    }
    y35a_l51_probe_clear_sample(out);
#if Y35A_L51_PROBE_ENABLE == 0
    (void)io;
    return Y35A_L51_PROBE_ERR_GATED;
#else
    {
    y35a_l51_probe_sample_t s;
    uint8_t byte;
    uint16_t code;
    uint32_t word;

    if (io == NULL) {
        return Y35A_L51_PROBE_ERR_NULL_ARG;
    }
    y35a_l51_probe_clear_sample(&s);

    /* SMB358 STATUS_C / STATUS_D, bus 4, addr7 0x57. */
    if (io->i2c_read == NULL) {
        s.smb_error = 0u;
    } else {
        byte = 0u;
        if (io->i2c_read(io->i2c_ctx, (uint8_t)Y35A_L51_PROBE_SMB358_BUS,
                         (uint8_t)Y35A_L51_PROBE_SMB358_ADDR7,
                         (uint8_t)Y35A_L51_PROBE_REG_STATUS_C, &byte) == 0) {
            s.smb_c = byte;
            s.smb_have_c = 1u;
        } else {
            s.smb_error = Y35A_L51_PROBE_IO_ERROR;
        }
        byte = 0u;
        if (io->i2c_read(io->i2c_ctx, (uint8_t)Y35A_L51_PROBE_SMB358_BUS,
                         (uint8_t)Y35A_L51_PROBE_SMB358_ADDR7,
                         (uint8_t)Y35A_L51_PROBE_REG_STATUS_D, &byte) == 0) {
            s.smb_d = byte;
            s.smb_have_d = 1u;
        } else {
            s.smb_error = Y35A_L51_PROBE_IO_ERROR;
        }
    }

    /* VM_BMS OCV_DATA0 / OCV_DATA1, read once and mirrored three times. */
    if (io->spmi_read == NULL) {
        s.ocv_error = 0u;
        s.cdc_error = 0u;
    } else {
        uint8_t raw[2];
        uint8_t ok = 1u;
        int i;
        for (i = 0; i < 2; i += 1) {
            raw[i] = 0u;
            if (io->spmi_read(io->spmi_ctx,
                              (uint8_t)Y35A_L51_PROBE_SPMI_SID,
                              (uint16_t)(Y35A_L51_PROBE_REG_OCV_DATA0 + i),
                              &raw[i]) != 0) {
                ok = 0u;
            }
        }
        if (ok != 0u) {
            s.ocv[0] = raw[0];
            s.ocv[1] = raw[1];
            s.ocv[2] = raw[0];
            s.ocv[3] = raw[1];
            s.ocv[4] = raw[0];
            s.ocv[5] = raw[1];
            s.ocv_le = (uint16_t)(raw[0] | ((uint16_t)raw[1] << 8));
            s.ocv_be = (uint16_t)(((uint16_t)raw[0] << 8) | raw[1]);
            s.ocv_have = 1u;
        } else {
            s.ocv_error = Y35A_L51_PROBE_IO_ERROR;
        }

        /* PM8916 CDC_D / CDC_A identity bytes, SID 1. */
        {
            uint8_t d_type = 0u;
            uint8_t d_sub = 0u;
            uint8_t a_type = 0u;
            uint8_t a_sub = 0u;
            if (io->spmi_read(io->spmi_ctx,
                              (uint8_t)Y35A_L51_PROBE_CDC_SPMI_SID,
                              (uint16_t)Y35A_L51_PROBE_CDC_D_TYPE,
                              &d_type) != 0 ||
                io->spmi_read(io->spmi_ctx,
                              (uint8_t)Y35A_L51_PROBE_CDC_SPMI_SID,
                              (uint16_t)Y35A_L51_PROBE_CDC_D_SUB,
                              &d_sub) != 0) {
                s.cdc_error = Y35A_L51_PROBE_IO_ERROR;
            } else {
                s.cdc_dt = d_type;
                s.cdc_ds = d_sub;
                s.cdc_have_d = 1u;
            }
            if (io->spmi_read(io->spmi_ctx,
                              (uint8_t)Y35A_L51_PROBE_CDC_SPMI_SID,
                              (uint16_t)Y35A_L51_PROBE_CDC_A_TYPE,
                              &a_type) != 0 ||
                io->spmi_read(io->spmi_ctx,
                              (uint8_t)Y35A_L51_PROBE_CDC_SPMI_SID,
                              (uint16_t)Y35A_L51_PROBE_CDC_A_SUB,
                              &a_sub) != 0) {
                s.cdc_error = Y35A_L51_PROBE_IO_ERROR;
            } else {
                s.cdc_at = a_type;
                s.cdc_as = a_sub;
                s.cdc_have_a = 1u;
            }
        }
    }

    /* PM8916 VADC: chan 6, chan 31, then the 0x0A / 0x09 references. */
    if (io->vadc_read != NULL) {
        code = 0u;
        if (io->vadc_read(io->vadc_ctx,
                          (uint8_t)Y35A_L51_PROBE_VADC_CHAN_VBAT,
                          &code) == 0) {
            s.vadc6 = code;
            s.vadc_have6 = 1u;
        }
        code = 0u;
        if (io->vadc_read(io->vadc_ctx,
                          (uint8_t)Y35A_L51_PROBE_VADC_CHAN_BATT_ID,
                          &code) == 0) {
            s.vadc31 = code;
            s.vadc_have31 = 1u;
        }
        code = 0u;
        if (io->vadc_read(io->vadc_ctx,
                          (uint8_t)Y35A_L51_PROBE_VADC_CHAN_REF_A, &code) == 0 &&
            code <= Y35A_L51_PROBE_VADC_CODE_MAX) {
            s.vadc_ref_a = code;
            s.vadc_have_a = 1u;
        }
        code = 0u;
        if (io->vadc_read(io->vadc_ctx,
                          (uint8_t)Y35A_L51_PROBE_VADC_CHAN_REF_B, &code) == 0 &&
            code <= Y35A_L51_PROBE_VADC_CODE_MAX) {
            s.vadc_ref_b = code;
            s.vadc_have_b = 1u;
        }
    }

    /* TLMM GPIO38 (TF card detect) and GPIO9 (headset detect) IN_OUT words. */
    if (io->mmio_read32 == NULL) {
        s.cd_error = 0u;
        s.gpio9_have = 0u;
    } else {
        word = 0u;
        if (io->mmio_read32(io->mmio_ctx,
                            Y35A_L51_PROBE_TLMM_WINDOW +
                                (uint32_t)Y35A_L51_PROBE_GPIO38 *
                                    Y35A_L51_PROBE_TLMM_STRIDE +
                                Y35A_L51_PROBE_TLMM_REG_IN_OUT,
                            &word) == 0) {
            s.cd_word = word;
            s.cd_have = 1u;
        } else {
            s.cd_error = Y35A_L51_PROBE_IO_ERROR;
        }
        word = 0u;
        if (io->mmio_read32(io->mmio_ctx,
                            Y35A_L51_PROBE_TLMM_WINDOW +
                                (uint32_t)Y35A_L51_PROBE_GPIO9 *
                                    Y35A_L51_PROBE_TLMM_STRIDE +
                                Y35A_L51_PROBE_TLMM_REG_IN_OUT,
                            &word) == 0) {
            s.gpio9_raw = (uint8_t)(word & 1u);
            s.gpio9_have = 1u;
        } else {
            s.gpio9_have = 0u;
        }
    }

    *out = s;
    return Y35A_L51_PROBE_OK;
    }
#endif
}

/* ---- one-shot line emission --------------------------------------------- */
/*
 * Formats one row and hands it to the caller's emit callback. That callback
 * is the only place where the bytes leave this header; nothing here prints,
 * allocates or blocks.
 */

typedef void (*y35a_l51_probe_emit_fn)(void *ctx, const char *line,
                                       size_t length);

Y35A_L51_PROBE_API int y35a_l51_probe_emit_row(
    int (*formatter)(char *, size_t, const y35a_l51_probe_sample_t *),
    char *scratch, size_t capacity, const y35a_l51_probe_sample_t *s,
    y35a_l51_probe_emit_fn emit, void *emit_ctx)
{
    int written;
    if (formatter == NULL || scratch == NULL || s == NULL || emit == NULL) {
        return Y35A_L51_PROBE_ERR_NULL_ARG;
    }
    written = formatter(scratch, capacity, s);
    if (written < 0) {
        return written;
    }
    emit(emit_ctx, scratch, (size_t)written);
    return written;
}

/*
 * One-shot capture and emit of the whole row family. Each row is formatted
 * and handed to the sink separately. The function is gated by the same
 * compile switch: with Y35A_L51_PROBE_ENABLE == 0 it returns
 * Y35A_L51_PROBE_ERR_GATED before it touches io, scratch or emit, so a closed
 * gate performs zero reads and produces zero bytes.
 *
 * The caller owns `scratch` (Y35A_L51_PROBE_BATT_MAX + 1 bytes is enough for
 * every row) and the sink behind `emit`. No allocation, no stdio.
 */
Y35A_L51_PROBE_API int y35a_l51_probe_capture_and_emit(
    const y35a_l51_probe_io_t *io, char *scratch, size_t capacity,
    y35a_l51_probe_emit_fn emit, void *emit_ctx)
{
    if (emit == NULL || scratch == NULL ||
        capacity < (size_t)Y35A_L51_PROBE_BATT_MAX + 1u) {
        return Y35A_L51_PROBE_ERR_NULL_ARG;
    }
#if Y35A_L51_PROBE_ENABLE == 0
    (void)io;
    (void)emit_ctx;
    return Y35A_L51_PROBE_ERR_GATED;
#else
    {
        y35a_l51_probe_sample_t sample;
        int last;
        int rc = y35a_l51_probe_capture(io, &sample);
        if (rc != Y35A_L51_PROBE_OK) {
            return rc;
        }
        last = y35a_l51_probe_emit_row(y35a_l51_probe_fmt_smb, scratch,
                                       capacity, &sample, emit, emit_ctx);
        if (last < 0) {
            return last;
        }
        last = y35a_l51_probe_emit_row(y35a_l51_probe_fmt_ocv, scratch,
                                       capacity, &sample, emit, emit_ctx);
        if (last < 0) {
            return last;
        }
        last = y35a_l51_probe_emit_row(y35a_l51_probe_fmt_cdc, scratch,
                                       capacity, &sample, emit, emit_ctx);
        if (last < 0) {
            return last;
        }
        last = y35a_l51_probe_emit_row(y35a_l51_probe_fmt_cd, scratch,
                                       capacity, &sample, emit, emit_ctx);
        if (last < 0) {
            return last;
        }
        last = y35a_l51_probe_emit_row(y35a_l51_probe_fmt_audio, scratch,
                                       capacity, &sample, emit, emit_ctx);
        if (last < 0) {
            return last;
        }
        last = y35a_l51_probe_emit_row(y35a_l51_probe_fmt_batt, scratch,
                                       capacity, &sample, emit, emit_ctx);
        if (last < 0) {
            return last;
        }
        /*
         * PATHB needs both CDC pairs and GPIO9; when either is missing the
         * formatter refuses with -4954 and no partial PATHB line is emitted.
         */
        last = y35a_l51_probe_emit_row(y35a_l51_probe_fmt_pathb, scratch,
                                       capacity, &sample, emit, emit_ctx);
        if (last < 0 && last != Y35A_L51_PROBE_ERR_BAD_VALUE) {
            return last;
        }
        /*
         * VADC ch0a/ch09 needs both reference codes; when one is missing or
         * above 15 bits no VADC line is emitted.
         */
        last = y35a_l51_probe_emit_row(y35a_l51_probe_fmt_vadc, scratch,
                                       capacity, &sample, emit, emit_ctx);
        if (last == Y35A_L51_PROBE_ERR_BAD_VALUE) {
            return Y35A_L51_PROBE_OK;
        }
        return last < 0 ? last : Y35A_L51_PROBE_OK;
    }
#endif
}

#ifdef __cplusplus
}
#endif

#endif /* Y35A_L51_PROBE_EMIT_V144_H */
