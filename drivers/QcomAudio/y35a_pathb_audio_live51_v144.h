/*
 * Read-only Path B live51 snapshot for Y35A.
 * The default build gate and per-context gate are both closed. The only
 * peripheral inputs are fixed CDC identity-byte EXT_READL requests and a
 * GPIO9 raw-bit reader. Returned CDC bytes remain unverified raw values; the
 * GPIO9 sample is not interpreted as insertion state.
 */
#ifndef Y35A_PATHB_AUDIO_LIVE51_V144_H
#define Y35A_PATHB_AUDIO_LIVE51_V144_H

#include <stddef.h>
#include <stdint.h>

#ifdef __cplusplus
extern "C" {
#endif

#ifndef Y35A_PATHB_AUDIO_LIVE51_V144_ENABLE
#define Y35A_PATHB_AUDIO_LIVE51_V144_ENABLE 0
#endif
#if Y35A_PATHB_AUDIO_LIVE51_V144_ENABLE != 0 && \
    Y35A_PATHB_AUDIO_LIVE51_V144_ENABLE != 1
#error Y35A_PATHB_AUDIO_LIVE51_V144_ENABLE_must_be_zero_or_one
#endif

#if defined(__GNUC__) || defined(__clang__)
#define Y35A_PATHB_AUDIO_LIVE51_V144_API static inline __attribute__((unused))
#else
#define Y35A_PATHB_AUDIO_LIVE51_V144_API static inline
#endif

#define Y35A_L51_E_GATE_CLOSED       (-4940)
#define Y35A_L51_E_NULL_ARG          (-4941)
#define Y35A_L51_E_BAD_GATE          (-4942)
#define Y35A_L51_E_NOT_INITIALIZED   (-4943)
#define Y35A_L51_E_NO_CALLBACK        (-4944)
#define Y35A_L51_E_NOT_WHITELISTED   (-4945)
#define Y35A_L51_E_CDC_READ           (-4946)
#define Y35A_L51_E_GPIO9_READ         (-4947)
#define Y35A_L51_E_LATCHED            (-4948)
#define Y35A_L51_E_LOG_BUFFER         (-4949)
#define Y35A_L51_ERR_MIN              (-4949)
#define Y35A_L51_ERR_MAX              (-4940)

#define Y35A_L51_SPMI_SID             1u
#define Y35A_L51_CDC_D_TYPE_ADDR      0xF004u
#define Y35A_L51_CDC_D_SUBTYPE_ADDR   0xF005u
#define Y35A_L51_CDC_A_TYPE_ADDR      0xF104u
#define Y35A_L51_CDC_A_SUBTYPE_ADDR   0xF105u
#define Y35A_L51_GPIO9_INDEX           9u
#define Y35A_L51_GPIO9_RAW_BIT         0u
#define Y35A_L51_LOG_LINE_LIMIT        96u
#define Y35A_L51_LOG_LINE_BYTES ((size_t)31u)
typedef char y35a_l51_log_line_size_matches_v144[
    (Y35A_L51_LOG_LINE_BYTES ==
     sizeof("Y35A-L51: D=00/00 A=00/00 G9=0\n") - 1u) ? 1 : -1];
#define Y35A_L51_LOG_BUFFER_BYTES (Y35A_L51_LOG_LINE_BYTES + 1u)

#define Y35A_L51_CTX_MAGIC 0x4C353159u
#define Y35A_L51_CTX_INITIALIZER { 0u, 0u, 0u }

typedef int (*y35a_l51_ext_readl_byte_fn)(void *ctx, uint8_t sid,
                                          uint16_t address, uint8_t *out_byte);
typedef int (*y35a_l51_gpio9_read_bit_fn)(void *ctx, uint32_t *out_bit);

typedef struct y35a_l51_io {
    void *spmi_ctx;
    y35a_l51_ext_readl_byte_fn ext_readl_byte;
    void *gpio9_ctx;
    y35a_l51_gpio9_read_bit_fn gpio9_read_bit;
} y35a_l51_io_t;

typedef struct y35a_l51_sample {
    uint8_t cdc_d_type;
    uint8_t cdc_d_subtype;
    uint8_t cdc_a_type;
    uint8_t cdc_a_subtype;
    uint8_t gpio9_raw_bit;
    uint8_t valid;
} y35a_l51_sample_t;

typedef struct y35a_l51_ctx {
    uint32_t magic;
    uint32_t gate_open;
    uint32_t latched;
} y35a_l51_ctx_t;

Y35A_PATHB_AUDIO_LIVE51_V144_API int y35a_pathb_live51_whitelisted_ext_readl(
    uint8_t sid, uint16_t address)
{
    return sid == (uint8_t)Y35A_L51_SPMI_SID &&
           address >= (uint16_t)0xF000u && address <= (uint16_t)0xF1FFu;
}

Y35A_PATHB_AUDIO_LIVE51_V144_API int y35a_pathb_live51_ctx_check_(
    const y35a_l51_ctx_t *ctx)
{
    if (ctx == NULL) {
        return Y35A_L51_E_NULL_ARG;
    }
    if (ctx->magic != Y35A_L51_CTX_MAGIC) {
        return Y35A_L51_E_NOT_INITIALIZED;
    }
    return 0;
}

Y35A_PATHB_AUDIO_LIVE51_V144_API int y35a_pathb_live51_init(
    y35a_l51_ctx_t *ctx)
{
    if (ctx == NULL) {
        return Y35A_L51_E_NULL_ARG;
    }
    if (ctx->magic == Y35A_L51_CTX_MAGIC && ctx->latched != 0u) {
        return Y35A_L51_E_LATCHED;
    }
    ctx->magic = Y35A_L51_CTX_MAGIC;
    ctx->gate_open = 0u;
    ctx->latched = 0u;
    return 0;
}

Y35A_PATHB_AUDIO_LIVE51_V144_API int y35a_pathb_live51_set_gate(
    y35a_l51_ctx_t *ctx, uint32_t open)
{
    int status = y35a_pathb_live51_ctx_check_(ctx);
    if (status != 0) {
        return status;
    }
    if (ctx->latched != 0u) {
        return Y35A_L51_E_LATCHED;
    }
    if (open > 1u) {
        return Y35A_L51_E_BAD_GATE;
    }
    if (open == 0u) {
        ctx->gate_open = 0u;
        return 0;
    }
#if Y35A_PATHB_AUDIO_LIVE51_V144_ENABLE
    ctx->gate_open = 1u;
    return 0;
#else
    ctx->gate_open = 0u;
    return Y35A_L51_E_GATE_CLOSED;
#endif
}

Y35A_PATHB_AUDIO_LIVE51_V144_API int y35a_pathb_live51_latch(
    y35a_l51_ctx_t *ctx)
{
    int status = y35a_pathb_live51_ctx_check_(ctx);
    if (status != 0) {
        return status;
    }
    ctx->latched = 1u;
    ctx->gate_open = 0u;
    return Y35A_L51_E_LATCHED;
}

Y35A_PATHB_AUDIO_LIVE51_V144_API int y35a_pathb_live51_read_cdc_byte_(
    const y35a_l51_io_t *io, uint16_t address, uint8_t *out_byte)
{
    if (!y35a_pathb_live51_whitelisted_ext_readl(
            (uint8_t)Y35A_L51_SPMI_SID, address)) {
        return Y35A_L51_E_NOT_WHITELISTED;
    }
    if (io->ext_readl_byte(io->spmi_ctx, (uint8_t)Y35A_L51_SPMI_SID,
                           address, out_byte) != 0) {
        return Y35A_L51_E_CDC_READ;
    }
    return 0;
}

Y35A_PATHB_AUDIO_LIVE51_V144_API void y35a_pathb_live51_clear_sample_(
    y35a_l51_sample_t *sample)
{
    sample->cdc_d_type = 0u;
    sample->cdc_d_subtype = 0u;
    sample->cdc_a_type = 0u;
    sample->cdc_a_subtype = 0u;
    sample->gpio9_raw_bit = 0u;
    sample->valid = 0u;
}

Y35A_PATHB_AUDIO_LIVE51_V144_API int y35a_pathb_live51_capture(
    y35a_l51_ctx_t *ctx, const y35a_l51_io_t *io,
    y35a_l51_sample_t *out_sample)
{
    y35a_l51_sample_t sample;
    uint32_t raw_bit = 0u;
    int status;

    if (out_sample == NULL) {
        return Y35A_L51_E_NULL_ARG;
    }
    y35a_pathb_live51_clear_sample_(out_sample);
    if (ctx == NULL || io == NULL) {
        return Y35A_L51_E_NULL_ARG;
    }
    status = y35a_pathb_live51_ctx_check_(ctx);
    if (status != 0) {
        return status;
    }
    if (ctx->latched != 0u) {
        return Y35A_L51_E_LATCHED;
    }
    if (ctx->gate_open > 1u) {
        return Y35A_L51_E_BAD_GATE;
    }
#if !Y35A_PATHB_AUDIO_LIVE51_V144_ENABLE
    return Y35A_L51_E_GATE_CLOSED;
#else
    if (ctx->gate_open == 0u) {
        return Y35A_L51_E_GATE_CLOSED;
    }
#endif
    if (io->ext_readl_byte == NULL || io->gpio9_read_bit == NULL) {
        return Y35A_L51_E_NO_CALLBACK;
    }

    y35a_pathb_live51_clear_sample_(&sample);
    status = y35a_pathb_live51_read_cdc_byte_(
        io, (uint16_t)Y35A_L51_CDC_D_TYPE_ADDR, &sample.cdc_d_type);
    if (status != 0) {
        return status;
    }
    status = y35a_pathb_live51_read_cdc_byte_(
        io, (uint16_t)Y35A_L51_CDC_D_SUBTYPE_ADDR, &sample.cdc_d_subtype);
    if (status != 0) {
        return status;
    }
    status = y35a_pathb_live51_read_cdc_byte_(
        io, (uint16_t)Y35A_L51_CDC_A_TYPE_ADDR, &sample.cdc_a_type);
    if (status != 0) {
        return status;
    }
    status = y35a_pathb_live51_read_cdc_byte_(
        io, (uint16_t)Y35A_L51_CDC_A_SUBTYPE_ADDR, &sample.cdc_a_subtype);
    if (status != 0) {
        return status;
    }
    if (io->gpio9_read_bit(io->gpio9_ctx, &raw_bit) != 0 || raw_bit > 1u) {
        return Y35A_L51_E_GPIO9_READ;
    }
    sample.gpio9_raw_bit = (uint8_t)raw_bit;
    sample.valid = 1u;
    *out_sample = sample;
    return 0;
}

Y35A_PATHB_AUDIO_LIVE51_V144_API void y35a_pathb_live51_put_hex_byte_(
    char *out, size_t *offset, uint8_t value)
{
    static const char digits[] = "0123456789ABCDEF";
    out[*offset] = digits[(value >> 4) & 0x0Fu];
    ++*offset;
    out[*offset] = digits[value & 0x0Fu];
    ++*offset;
}

Y35A_PATHB_AUDIO_LIVE51_V144_API int y35a_pathb_live51_format_log(
    const y35a_l51_sample_t *sample, char *out, size_t capacity,
    size_t *out_length)
{
    size_t offset = 0u;
    const size_t required = sizeof("Y35A-L51: D=00/00 A=00/00 G9=0\n");

    if (sample == NULL || out == NULL || out_length == NULL) {
        return Y35A_L51_E_NULL_ARG;
    }
    *out_length = 0u;
    if (capacity == 0u) {
        return Y35A_L51_E_LOG_BUFFER;
    }
    out[0] = '\0';
    if (sample->valid != 1u) {
        return Y35A_L51_E_NOT_INITIALIZED;
    }
    if (sample->gpio9_raw_bit > 1u) {
        return Y35A_L51_E_GPIO9_READ;
    }
    if (capacity < required) {
        return Y35A_L51_E_LOG_BUFFER;
    }

    out[offset++] = 'Y';
    out[offset++] = '3';
    out[offset++] = '5';
    out[offset++] = 'A';
    out[offset++] = '-';
    out[offset++] = 'L';
    out[offset++] = '5';
    out[offset++] = '1';
    out[offset++] = ':';
    out[offset++] = ' ';
    out[offset++] = 'D';
    out[offset++] = '=';
    y35a_pathb_live51_put_hex_byte_(out, &offset, sample->cdc_d_type);
    out[offset++] = '/';
    y35a_pathb_live51_put_hex_byte_(out, &offset, sample->cdc_d_subtype);
    out[offset++] = ' ';
    out[offset++] = 'A';
    out[offset++] = '=';
    y35a_pathb_live51_put_hex_byte_(out, &offset, sample->cdc_a_type);
    out[offset++] = '/';
    y35a_pathb_live51_put_hex_byte_(out, &offset, sample->cdc_a_subtype);
    out[offset++] = ' ';
    out[offset++] = 'G';
    out[offset++] = '9';
    out[offset++] = '=';
    out[offset++] = (char)('0' + sample->gpio9_raw_bit);
    out[offset++] = '\n';
    out[offset] = '\0';
    *out_length = offset;
    return 0;
}

#ifdef __cplusplus
} /* extern "C" */
#endif

#endif
