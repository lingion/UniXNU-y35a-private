/*
 * y35a_pm8916_cdc_ro_probe_v144.h
 *
 * Opt-in, strictly READ-ONLY identity probe for the PM8916 analog codec
 * pages CDC_D (0xf000) and CDC_A (0xf100) on SPMI slave ID 1, PD1502
 * (vivo Y35A). The caller supplies one single-byte read callback; this
 * header touches no bus, no MMIO and no clock by itself.
 *
 * Gate: Y35A_PM8916_CDC_RO_PROBE_V144_ENABLED defaults to 0. With the gate
 * closed every entry point returns Y35A_PM8916_CDC_V144_DISABLED before
 * any callback is invoked, so a closed gate performs zero reads.
 *
 * No write path: there is no write callback typedef, no write function,
 * and y35a_pm8916_cdc_v144_write_permitted() always returns 0.
 *
 * Fixed, not caller-selectable: SID 1, page bases 0xf000 and 0xf100, and
 * offsets TYPE +0x04 and SUBTYPE +0x05. The caller chooses only the page
 * index 0 (CDC_D) or 1 (CDC_A). There is no free address argument.
 *
 * UNVERIFIED on PD1502: the byte values that TYPE and SUBTYPE return. No
 * datasheet or live read backs them. Treat them as raw data, not identity.
 *
 * TFA9897 route (annotation only, not used by the probe):
 *   TFA9897 sits on the PRIMARY MI2S path, not SEC_MI2S.
 *   dtb10.dts:8371 qcom,msm-ext-pa = "primary"
 *   dtb10.dts:6271 qcom,msm-dai-q6-mi2s-dev-id = 0x00 (prim)
 *   The SEC_MI2S assumption in the v141 and v142 headers is rejected.
 *
 * DTS facts: SID 1 at dtb10.dts:7506-7508; CDC_D 0xf000/0x100 at 7744-7746;
 * CDC_A 0xf100/0x100 at 7775-7777; MCLK 0x927c00 (9.6 MHz) at 7765 and
 * 8372; mic-bias 8916_l13 at 0x2eebb8 (3.075 V) at 7763.
 *
 * Freestanding: C11 and C++17, includes only <stddef.h> and <stdint.h>,
 * no libc call, no dynamic allocation, no floating point, no mutable
 * static state.
 */

#ifndef Y35A_PM8916_CDC_RO_PROBE_V144_H
#define Y35A_PM8916_CDC_RO_PROBE_V144_H

#include <stddef.h>
#include <stdint.h>

#ifdef __cplusplus
extern "C" {
#endif

#ifndef Y35A_PM8916_CDC_RO_PROBE_V144_ENABLED
#define Y35A_PM8916_CDC_RO_PROBE_V144_ENABLED 0
#endif
#if Y35A_PM8916_CDC_RO_PROBE_V144_ENABLED != 0 && Y35A_PM8916_CDC_RO_PROBE_V144_ENABLED != 1
#error Y35A_PM8916_CDC_RO_PROBE_V144_ENABLED_must_be_zero_or_one
#endif

#if defined(__GNUC__) || defined(__clang__)
#define Y35A_PM8916_CDC_V144_API static inline __attribute__((unused))
#else
#define Y35A_PM8916_CDC_V144_API static inline
#endif

#define Y35A_PM8916_CDC_V144_SID ((uint8_t)1u)
#define Y35A_PM8916_CDC_V144_CDC_D_BASE ((uint16_t)0xf000u)
#define Y35A_PM8916_CDC_V144_CDC_A_BASE ((uint16_t)0xf100u)
#define Y35A_PM8916_CDC_V144_PAGE_SIZE ((uint16_t)0x0100u)
#define Y35A_PM8916_CDC_V144_TYPE_OFF ((uint16_t)0x04u)
#define Y35A_PM8916_CDC_V144_SUBTYPE_OFF ((uint16_t)0x05u)
#define Y35A_PM8916_CDC_V144_PAGE_COUNT 2
#define Y35A_PM8916_CDC_V144_TFA_ROUTE "PRI_MI2S"

enum {
  Y35A_PM8916_CDC_V144_OK = 0,
  Y35A_PM8916_CDC_V144_DISABLED = -4960,
  Y35A_PM8916_CDC_V144_NULL_ARG = -4961,
  Y35A_PM8916_CDC_V144_NO_CALLBACK = -4962,
  Y35A_PM8916_CDC_V144_BAD_PAGE = -4963,
  Y35A_PM8916_CDC_V144_IO = -4964
};

typedef int (*y35a_pm8916_cdc_v144_spmi_read_byte_fn)(void *ctx, uint8_t sid,
                                                      uint16_t addr,
                                                      uint8_t *out_byte);

typedef struct {
  y35a_pm8916_cdc_v144_spmi_read_byte_fn spmi_read_byte;
  void *ctx;
} y35a_pm8916_cdc_v144_ops;

typedef struct {
  const char *name;
  uint16_t base;
  uint16_t size;
} y35a_pm8916_cdc_v144_page_t;

typedef struct {
  uint8_t type;
  uint8_t subtype;
  int ok;
} y35a_pm8916_cdc_v144_identity_t;

typedef struct {
  y35a_pm8916_cdc_v144_identity_t cdc_d;
  y35a_pm8916_cdc_v144_identity_t cdc_a;
} y35a_pm8916_cdc_v144_report_t;

Y35A_PM8916_CDC_V144_API int y35a_pm8916_cdc_v144_write_permitted(void) {
  return 0;
}

Y35A_PM8916_CDC_V144_API const y35a_pm8916_cdc_v144_page_t *
y35a_pm8916_cdc_v144_page(size_t index) {
  static const y35a_pm8916_cdc_v144_page_t pages[Y35A_PM8916_CDC_V144_PAGE_COUNT] = {
      {"cdc_d", Y35A_PM8916_CDC_V144_CDC_D_BASE, Y35A_PM8916_CDC_V144_PAGE_SIZE},
      {"cdc_a", Y35A_PM8916_CDC_V144_CDC_A_BASE, Y35A_PM8916_CDC_V144_PAGE_SIZE}};
  if (index >= (size_t)Y35A_PM8916_CDC_V144_PAGE_COUNT) {
    return NULL;
  }
  return &pages[index];
}

Y35A_PM8916_CDC_V144_API int y35a_pm8916_cdc_v144_read_identity(
    const y35a_pm8916_cdc_v144_ops *ops, size_t page_index,
    y35a_pm8916_cdc_v144_identity_t *out) {
  const y35a_pm8916_cdc_v144_page_t *page;
  uint8_t type_byte = 0u;
  uint8_t subtype_byte = 0u;

  if (out == NULL) {
    return Y35A_PM8916_CDC_V144_NULL_ARG;
  }
  out->type = 0u;
  out->subtype = 0u;
  out->ok = 0;
  if (Y35A_PM8916_CDC_RO_PROBE_V144_ENABLED == 0) {
    return Y35A_PM8916_CDC_V144_DISABLED;
  }
  if (ops == NULL) {
    return Y35A_PM8916_CDC_V144_NULL_ARG;
  }
  if (ops->spmi_read_byte == NULL) {
    return Y35A_PM8916_CDC_V144_NO_CALLBACK;
  }
  page = y35a_pm8916_cdc_v144_page(page_index);
  if (page == NULL) {
    return Y35A_PM8916_CDC_V144_BAD_PAGE;
  }
  if (Y35A_PM8916_CDC_V144_TYPE_OFF >= page->size ||
      Y35A_PM8916_CDC_V144_SUBTYPE_OFF >= page->size) {
    return Y35A_PM8916_CDC_V144_BAD_PAGE;
  }
  if (ops->spmi_read_byte(ops->ctx, Y35A_PM8916_CDC_V144_SID,
                          (uint16_t)(page->base + Y35A_PM8916_CDC_V144_TYPE_OFF),
                          &type_byte) != 0) {
    return Y35A_PM8916_CDC_V144_IO;
  }
  if (ops->spmi_read_byte(
          ops->ctx, Y35A_PM8916_CDC_V144_SID,
          (uint16_t)(page->base + Y35A_PM8916_CDC_V144_SUBTYPE_OFF),
          &subtype_byte) != 0) {
    return Y35A_PM8916_CDC_V144_IO;
  }
  out->type = type_byte;
  out->subtype = subtype_byte;
  out->ok = 1;
  return Y35A_PM8916_CDC_V144_OK;
}

Y35A_PM8916_CDC_V144_API int y35a_pm8916_cdc_v144_probe(
    const y35a_pm8916_cdc_v144_ops *ops, y35a_pm8916_cdc_v144_report_t *out) {
  int status;

  if (out == NULL) {
    return Y35A_PM8916_CDC_V144_NULL_ARG;
  }
  out->cdc_a.type = 0u;
  out->cdc_a.subtype = 0u;
  out->cdc_a.ok = 0;
  status = y35a_pm8916_cdc_v144_read_identity(ops, 0u, &out->cdc_d);
  if (status != Y35A_PM8916_CDC_V144_OK) {
    return status;
  }
  return y35a_pm8916_cdc_v144_read_identity(ops, 1u, &out->cdc_a);
}

#ifdef __cplusplus
} /* extern "C" */
#endif

#endif /* Y35A_PM8916_CDC_RO_PROBE_V144_H */
