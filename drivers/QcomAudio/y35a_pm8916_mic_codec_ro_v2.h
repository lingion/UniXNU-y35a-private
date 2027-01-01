/*
 * y35a_pm8916_mic_codec_ro_v2.h
 *
 * Opt-in, strictly READ-ONLY probe for the PM8916 built-in analog codec
 * (CDC_D @0xf000, CDC_A @0xf100, SID=1) and the headset-detect GPIO9 on
 * the PD1502 (vivo Y35A) board.
 *
 * This header is the kernel-side companion of the offline spec header
 * v142-aws-pm8916-mic-codec-ro-spec/y35a_pm8916_mic_codec_ro_v1.h. It
 * adds the one thing that spec left out on purpose: the opt-in gate.
 * With the gate closed (boot-arg absent, parse failure, or value 0) no
 * callback is invoked at all, so a closed gate performs zero SPMI reads
 * and zero MMIO reads.
 *
 * There is no write path of any kind in this file: the ops struct has
 * only two read callbacks, there is no write callback typedef, no write
 * function, and y35a_pm8916_mic_codec_write_permitted() always returns 0.
 * A READY verdict only means "the read-only prerequisites completed"; it
 * authorizes nothing.
 *
 * Freestanding: C11 and C++17, includes only <stddef.h> and <stdint.h>,
 * no libc call, no dynamic allocation, no floating point, no globals with
 * internal state (every value lives in caller-owned structs).
 *
 * Device-tree facts (all VERIFIED_ON_PD1502 from dtb10.dts, see the v142
 * spec report section 2 for the line numbers):
 *   SID 1                qcom,pm8916@1                       line 7506
 *   CDC_D 0xf000/0x100   msm8x16_wcd_codec@f000              line 7744-7746
 *   CDC_A 0xf100/0x100   msm8x16_wcd_codec@f100              line 7775-7777
 *   headset GPIO 9 func0 qcom,headset-irq-gpio = <0x48 9 0>  line 7770
 *   mic-bias rail 8916_l13                                    line 6052/7762
 *   mic-bias 3 075 000 uV (0x2eebb8)                          line 7763
 *   MCLK 9 600 000 Hz (0x927c00)                              line 7765
 *   micbias type external                                     line 8375
 *   MICBIAS1 external cap present                             line 8388
 *   TERT_MI2S dev-id 2, rx 0x00, tx 0x03                      line 6298-6300
 *   TLMM window 0x01000000                                    line 752
 *
 * UNVERIFIED_ON_PD1502 and deliberately NOT declared here (see the
 * unverified table at the bottom of this file):
 *   - the MBHC (multi-button headset control) block: every bit and every
 *     sub-register of CDC_D/CDC_A that would drive it;
 *   - every MICBIAS enable, trim and comparator bit;
 *   - the CDC_D/CDC_A sub-register layout below the two page bases apart
 *     from the generic TYPE(0x04)/SUBTYPE(0x05) SPMI header offsets;
 *   - the actual TYPE/SUBTYPE byte values read back from these two pages;
 *   - which physical TERT_MI2S pins (or codec sub-block) carry the mic
 *     signal: dtb10 has no qcom,tert-mi2s* pinctrl group.
 */

#ifndef Y35A_PM8916_MIC_CODEC_RO_V2_H
#define Y35A_PM8916_MIC_CODEC_RO_V2_H

#include <stddef.h>
#include <stdint.h>

#ifdef __cplusplus
extern "C" {
#endif

#if defined(__GNUC__) || defined(__clang__)
#define Y35A_PM8916_MIC_API static inline __attribute__((unused))
#else
#define Y35A_PM8916_MIC_API static inline
#endif

/* ------------------------------------------------------------------ */
/* Opt-in gate. Default closed: absent, parse failure or 0 keep it.    */
/* ------------------------------------------------------------------ */
#define Y35A_PM8916_MIC_BOOT_ARG "y35a_audio_pm8916_mic_codec"

typedef int (*y35a_pm8916_mic_bootarg_parse_fn)(const char *key, void *value,
                                                int size);

/* Returns 1 only when the key is present and non-zero. A missing parser,
 * a NULL key, an absent key and a zero value all return 0. */
Y35A_PM8916_MIC_API int y35a_pm8916_mic_codec_gate_open(
    y35a_pm8916_mic_bootarg_parse_fn parse, const char *key) {
  uint32_t value = 0u;
  int present;

  if (parse == NULL || key == NULL) {
    return 0;
  }
  present = parse(key, &value, (int)sizeof(value));
  return (present != 0 && value != 0u) ? 1 : 0;
}

/* ------------------------------------------------------------------ */
/* Whitelisted pages and offsets.                                      */
/* ------------------------------------------------------------------ */
#define Y35A_PM8916_MIC_SID ((uint8_t)1u)

#define Y35A_PM8916_MIC_CDC_D_BASE ((uint16_t)0xf000u)
#define Y35A_PM8916_MIC_CDC_D_SIZE ((uint16_t)0x0100u)
#define Y35A_PM8916_MIC_CDC_A_BASE ((uint16_t)0xf100u)
#define Y35A_PM8916_MIC_CDC_A_SIZE ((uint16_t)0x0100u)

/* Generic PM8916 SPMI peripheral header offsets (verified convention,
 * the bytes they return on these two pages are UNVERIFIED). */
#define Y35A_PM8916_MIC_REG_TYPE_OFF ((uint16_t)0x04u)
#define Y35A_PM8916_MIC_REG_SUBTYPE_OFF ((uint16_t)0x05u)

/* Headset-detect GPIO on the TLMM window. */
#define Y35A_PM8916_MIC_HEADSET_GPIO ((uint8_t)9u)
#define Y35A_PM8916_MIC_HEADSET_FUNC ((uint8_t)0u)
#define Y35A_PM8916_MIC_TLMM_BASE ((uint32_t)0x01000000u)
#define Y35A_PM8916_MIC_GPIO_STRIDE ((uint32_t)0x1000u)
#define Y35A_PM8916_MIC_GPIO_IO_OFFSET ((uint32_t)0x4u)
#define Y35A_PM8916_MIC_GPIO_PAD_BIT ((uint8_t)0u)
#define Y35A_PM8916_MIC_GPIO_OUT_BIT ((uint8_t)1u)
#define Y35A_PM8916_MIC_GPIO_FUNC_SHIFT ((uint8_t)2u)
#define Y35A_PM8916_MIC_GPIO_FUNC_MASK ((uint32_t)0x003cu)

/* Device-tree regulator/clock facts. No codec register offset is claimed
 * for either of these; they are not register bits. */
#define Y35A_PM8916_MIC_RAIL_NAME "8916_l13"
#define Y35A_PM8916_MIC_BIAS_UV ((uint32_t)0x2eebb8u)
#define Y35A_PM8916_MIC_MCLK_HZ ((uint32_t)0x927c00u)
#define Y35A_PM8916_MIC_BIAS_EXTERNAL ((uint8_t)1u)
#define Y35A_PM8916_MIC_MICBIAS1_EXT_CAP ((uint8_t)1u)

/* TERT_MI2S DAI attributes. The physical pin binding is UNVERIFIED. */
#define Y35A_PM8916_MIC_TERT_DEV_ID ((uint32_t)2u)
#define Y35A_PM8916_MIC_TERT_RX_LINES ((uint32_t)0x00u)
#define Y35A_PM8916_MIC_TERT_TX_LINES ((uint32_t)0x03u)

/* ------------------------------------------------------------------ */
/* Read-only callbacks. No write callback exists anywhere in this file. */
/* ------------------------------------------------------------------ */
typedef int (*y35a_pm8916_mic_spmi_read_fn)(void *ctx, uint8_t sid,
                                            uint16_t addr, uint8_t *out_byte);
typedef int (*y35a_pm8916_mic_mmio_read_fn)(void *ctx, uint32_t addr,
                                            uint32_t *out_word);

typedef struct {
  y35a_pm8916_mic_spmi_read_fn spmi_read;
  y35a_pm8916_mic_mmio_read_fn mmio_read;
  void *ctx;
  /* 1 only after the opt-in boot-arg was present and non-zero. */
  int gate_open;
} y35a_pm8916_mic_codec_ops;

/* ------------------------------------------------------------------ */
/* Default-closed whitelist.                                           */
/* ------------------------------------------------------------------ */
typedef struct {
  const char *name;
  uint8_t sid;
  uint16_t base;
  uint16_t size;
} y35a_pm8916_mic_range_t;

enum { Y35A_PM8916_MIC_RANGE_COUNT = 2 };

Y35A_PM8916_MIC_API const y35a_pm8916_mic_range_t *y35a_pm8916_mic_codec_range(
    size_t index) {
  static const y35a_pm8916_mic_range_t table[Y35A_PM8916_MIC_RANGE_COUNT] = {
      {"cdc_d", Y35A_PM8916_MIC_SID, Y35A_PM8916_MIC_CDC_D_BASE,
       Y35A_PM8916_MIC_CDC_D_SIZE},
      {"cdc_a", Y35A_PM8916_MIC_SID, Y35A_PM8916_MIC_CDC_A_BASE,
       Y35A_PM8916_MIC_CDC_A_SIZE}};
  if (index >= (size_t)Y35A_PM8916_MIC_RANGE_COUNT) {
    return NULL;
  }
  return &table[index];
}

/* 1 only for a (sid, addr) pair strictly inside one of the two verified
 * pages. Every other pair returns 0: no wildcard, no "unknown but
 * allowed" outcome. */
Y35A_PM8916_MIC_API int y35a_pm8916_mic_codec_whitelisted(uint8_t sid,
                                                          uint16_t addr) {
  size_t i;

  for (i = 0; i < (size_t)Y35A_PM8916_MIC_RANGE_COUNT; ++i) {
    const y35a_pm8916_mic_range_t *r = y35a_pm8916_mic_codec_range(i);
    uint32_t lo = (uint32_t)r->base;
    uint32_t hi = (uint32_t)r->base + (uint32_t)r->size;
    if (r->sid == sid && (uint32_t)addr >= lo && (uint32_t)addr < hi) {
      return 1;
    }
  }
  return 0;
}

/* The single read entry point that takes a caller-supplied address. It
 * refuses a closed gate and a non-whitelisted pair BEFORE the callback is
 * invoked, so a closed gate never reaches spmi_read. */
Y35A_PM8916_MIC_API int y35a_pm8916_mic_codec_probe_byte(
    const y35a_pm8916_mic_codec_ops *ops, uint8_t sid, uint16_t addr,
    uint8_t *out_byte) {
  if (out_byte == NULL) {
    return -1;
  }
  *out_byte = 0u;
  if (ops == NULL || ops->gate_open == 0 || ops->spmi_read == NULL) {
    return -1;
  }
  if (y35a_pm8916_mic_codec_whitelisted(sid, addr) == 0) {
    return -1;
  }
  return ops->spmi_read(ops->ctx, sid, addr, out_byte);
}

/* ------------------------------------------------------------------ */
/* Read-only identity (TYPE/SUBTYPE) for one codec page.               */
/* ------------------------------------------------------------------ */
typedef struct {
  const char *name;
  uint16_t base;
  uint8_t type;    /* base+0x04 raw; the value is UNVERIFIED */
  uint8_t subtype; /* base+0x05 raw; the value is UNVERIFIED */
  int ok;          /* 1 when both reads below completed */
} y35a_pm8916_mic_identity_t;

Y35A_PM8916_MIC_API int y35a_pm8916_mic_codec_read_identity(
    const y35a_pm8916_mic_codec_ops *ops, const char *name, uint16_t base,
    y35a_pm8916_mic_identity_t *out) {
  if (out == NULL) {
    return -1;
  }
  out->name = name;
  out->base = base;
  out->type = 0u;
  out->subtype = 0u;
  out->ok = 0;
  if (y35a_pm8916_mic_codec_probe_byte(
          ops, Y35A_PM8916_MIC_SID,
          (uint16_t)(base + Y35A_PM8916_MIC_REG_TYPE_OFF), &out->type) != 0) {
    return -1;
  }
  if (y35a_pm8916_mic_codec_probe_byte(
          ops, Y35A_PM8916_MIC_SID,
          (uint16_t)(base + Y35A_PM8916_MIC_REG_SUBTYPE_OFF),
          &out->subtype) != 0) {
    return -1;
  }
  out->ok = 1;
  return 0;
}

/* ------------------------------------------------------------------ */
/* Read-only GPIO9 decode (TLMM CTL pad level and IO latch).           */
/* ------------------------------------------------------------------ */
typedef struct {
  uint8_t pad_level;   /* IO bit 0, raw pad level */
  uint8_t out_latch;   /* IO bit 1, raw output latch */
  uint8_t func_matches; /* 1 when CTL func bits[5:2] equal func 0 */
  uint8_t ok;          /* 1 when both reads completed */
} y35a_pm8916_mic_gpio_report_t;

Y35A_PM8916_MIC_API int y35a_pm8916_mic_codec_gpio_decode(
    const y35a_pm8916_mic_codec_ops *ops,
    y35a_pm8916_mic_gpio_report_t *out) {
  uint32_t ctl = 0u;
  uint32_t io = 0u;
  uint32_t base;

  if (out == NULL) {
    return -1;
  }
  out->pad_level = 0u;
  out->out_latch = 0u;
  out->func_matches = 0u;
  out->ok = 0u;
  if (ops == NULL || ops->gate_open == 0 || ops->mmio_read == NULL) {
    return -1;
  }
  base = Y35A_PM8916_MIC_TLMM_BASE +
         Y35A_PM8916_MIC_GPIO_STRIDE * (uint32_t)Y35A_PM8916_MIC_HEADSET_GPIO;
  if (ops->mmio_read(ops->ctx, base, &ctl) != 0 || ctl == UINT32_MAX) {
    return -1;
  }
  if (ops->mmio_read(ops->ctx, base + Y35A_PM8916_MIC_GPIO_IO_OFFSET, &io) !=
          0 ||
      io == UINT32_MAX) {
    return -1;
  }
  out->pad_level = (uint8_t)((io >> Y35A_PM8916_MIC_GPIO_PAD_BIT) & 1u);
  out->out_latch = (uint8_t)((io >> Y35A_PM8916_MIC_GPIO_OUT_BIT) & 1u);
  out->func_matches = (uint8_t)(
      ((ctl & Y35A_PM8916_MIC_GPIO_FUNC_MASK) >> Y35A_PM8916_MIC_GPIO_FUNC_SHIFT) ==
      Y35A_PM8916_MIC_HEADSET_FUNC);
  out->ok = 1u;
  return 0;
}

/* ------------------------------------------------------------------ */
/* Combined opt-in gate.                                               */
/* ------------------------------------------------------------------ */
typedef enum {
  Y35A_PM8916_MIC_VERDICT_GATE_CLOSED = 0, /* boot-arg absent or 0 */
  Y35A_PM8916_MIC_VERDICT_NOT_READY = 1,   /* a callback is missing */
  Y35A_PM8916_MIC_VERDICT_IO_ERROR = 2,    /* a read-only callback failed */
  Y35A_PM8916_MIC_VERDICT_READY = 3        /* the three reads completed */
} y35a_pm8916_mic_verdict_t;

typedef struct {
  y35a_pm8916_mic_identity_t cdc_d;
  y35a_pm8916_mic_identity_t cdc_a;
  y35a_pm8916_mic_gpio_report_t headset_gpio;
  y35a_pm8916_mic_verdict_t verdict;
} y35a_pm8916_mic_codec_report_t;

Y35A_PM8916_MIC_API const char *y35a_pm8916_mic_verdict_reason(
    y35a_pm8916_mic_verdict_t v) {
  switch (v) {
  case Y35A_PM8916_MIC_VERDICT_GATE_CLOSED:
    return "gate-closed";
  case Y35A_PM8916_MIC_VERDICT_NOT_READY:
    return "not-ready";
  case Y35A_PM8916_MIC_VERDICT_IO_ERROR:
    return "io-error";
  case Y35A_PM8916_MIC_VERDICT_READY:
    return "ready";
  default:
    return "unknown";
  }
}

Y35A_PM8916_MIC_API y35a_pm8916_mic_verdict_t y35a_pm8916_mic_codec_run(
    const y35a_pm8916_mic_codec_ops *ops,
    y35a_pm8916_mic_codec_report_t *out) {
  if (out == NULL) {
    return Y35A_PM8916_MIC_VERDICT_GATE_CLOSED;
  }
  out->verdict = Y35A_PM8916_MIC_VERDICT_GATE_CLOSED;
  if (ops == NULL || ops->gate_open == 0) {
    return out->verdict;
  }
  if (ops->spmi_read == NULL || ops->mmio_read == NULL) {
    out->verdict = Y35A_PM8916_MIC_VERDICT_NOT_READY;
    return out->verdict;
  }
  if (y35a_pm8916_mic_codec_read_identity(
          ops, "cdc_d", Y35A_PM8916_MIC_CDC_D_BASE, &out->cdc_d) != 0) {
    out->verdict = Y35A_PM8916_MIC_VERDICT_IO_ERROR;
    return out->verdict;
  }
  if (y35a_pm8916_mic_codec_read_identity(
          ops, "cdc_a", Y35A_PM8916_MIC_CDC_A_BASE, &out->cdc_a) != 0) {
    out->verdict = Y35A_PM8916_MIC_VERDICT_IO_ERROR;
    return out->verdict;
  }
  if (y35a_pm8916_mic_codec_gpio_decode(ops, &out->headset_gpio) != 0) {
    out->verdict = Y35A_PM8916_MIC_VERDICT_IO_ERROR;
    return out->verdict;
  }
  out->verdict = Y35A_PM8916_MIC_VERDICT_READY;
  return out->verdict;
}

/* ------------------------------------------------------------------ */
/* Honest list of what this file does NOT claim. Every entry is a bit  */
/* or a sub-register that the PD1502 evidence does not pin. None of    */
/* them is defined as a constant above, on purpose.                    */
/* ------------------------------------------------------------------ */
typedef struct {
  const char *name;
  const char *status;
} y35a_pm8916_mic_unverified_t;

enum { Y35A_PM8916_MIC_UNVERIFIED_COUNT = 8 };

Y35A_PM8916_MIC_API const y35a_pm8916_mic_unverified_t *
y35a_pm8916_mic_codec_unverified(size_t index) {
  static const y35a_pm8916_mic_unverified_t table[Y35A_PM8916_MIC_UNVERIFIED_COUNT] = {
      {"mbhc_detect_block", "UNVERIFIED_ON_PD1502"},
      {"mbhc_button_threshold", "UNVERIFIED_ON_PD1502"},
      {"micbias_enable_bit", "UNVERIFIED_ON_PD1502"},
      {"micbias_trim_bits", "UNVERIFIED_ON_PD1502"},
      {"cdc_d_sub_register_layout", "UNVERIFIED_ON_PD1502"},
      {"cdc_a_sub_register_layout", "UNVERIFIED_ON_PD1502"},
      {"cdc_d_cdc_a_type_subtype_values", "UNVERIFIED_ON_PD1502"},
      {"tert_mi2s_physical_pin_binding", "UNVERIFIED_ON_PD1502"}};
  if (index >= (size_t)Y35A_PM8916_MIC_UNVERIFIED_COUNT) {
    return NULL;
  }
  return &table[index];
}

/* This file has no write entry point of any kind; this always returns 0
 * and a READY verdict never authorizes a write. */
Y35A_PM8916_MIC_API int y35a_pm8916_mic_codec_write_permitted(void) {
  return 0;
}

#ifdef __cplusplus
} /* extern "C" */
#endif

#endif /* Y35A_PM8916_MIC_CODEC_RO_V2_H */
