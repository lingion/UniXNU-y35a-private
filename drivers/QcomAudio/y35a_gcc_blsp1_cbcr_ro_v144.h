#ifndef Y35A_GCC_BLSP1_CBCR_RO_V144_H
#define Y35A_GCC_BLSP1_CBCR_RO_V144_H

#include <stddef.h>
#include <stdint.h>

#ifndef Y35A_GCC_BLSP1_CBCR_RO_ENABLE
#define Y35A_GCC_BLSP1_CBCR_RO_ENABLE 0
#endif

#define Y35A_GCC_RO_OK                   0
#define Y35A_GCC_RO_ERR_DISABLED         (-4500)
#define Y35A_GCC_RO_ERR_NULL_ARG         (-4501)
#define Y35A_GCC_RO_ERR_BAD_TARGET       (-4502)
#define Y35A_GCC_RO_ERR_READ_FAILED      (-4503)
#define Y35A_GCC_RO_ERR_NOT_WHITELISTED  (-4504)

#define Y35A_GCC_RO_PA_AHB_VOTE   0x01845004u
#define Y35A_GCC_RO_PA_AHB_CBCR   0x01801008u
#define Y35A_GCC_RO_PA_QUP4_CBCR  0x01805020u
#define Y35A_GCC_RO_PA_QUP6_CBCR  0x01807020u

#define Y35A_GCC_RO_AHB_VOTE_BIT      10u
#define Y35A_GCC_RO_CBCR_CLK_OFF_BIT  31u

typedef enum y35a_gcc_ro_target {
  Y35A_GCC_RO_TARGET_AHB_VOTE = 0,
  Y35A_GCC_RO_TARGET_AHB_CBCR = 1,
  Y35A_GCC_RO_TARGET_QUP4_CBCR = 2,
  Y35A_GCC_RO_TARGET_QUP6_CBCR = 3,
  Y35A_GCC_RO_TARGET_COUNT = 4
} y35a_gcc_ro_target_t;

typedef int (*y35a_gcc_ro_read32_fn)(const void *ctx, uint32_t pa, uint32_t *out_value);

typedef struct y35a_gcc_ro_status {
  uint32_t pa;
  uint32_t raw;
  int is_cbcr;
  int clk_off;
  int vote_bit;
} y35a_gcc_ro_status_t;

static inline int y35a_gcc_ro_target_is_valid(int target) {
  return target >= 0 && target < (int)Y35A_GCC_RO_TARGET_COUNT;
}

static inline uint32_t y35a_gcc_ro_target_pa(int target) {
  switch (target) {
    case Y35A_GCC_RO_TARGET_AHB_VOTE:
      return Y35A_GCC_RO_PA_AHB_VOTE;
    case Y35A_GCC_RO_TARGET_AHB_CBCR:
      return Y35A_GCC_RO_PA_AHB_CBCR;
    case Y35A_GCC_RO_TARGET_QUP4_CBCR:
      return Y35A_GCC_RO_PA_QUP4_CBCR;
    case Y35A_GCC_RO_TARGET_QUP6_CBCR:
      return Y35A_GCC_RO_PA_QUP6_CBCR;
    default:
      return 0u;
  }
}

static inline int y35a_gcc_ro_target_is_cbcr(int target) {
  return target == (int)Y35A_GCC_RO_TARGET_AHB_CBCR ||
         target == (int)Y35A_GCC_RO_TARGET_QUP4_CBCR ||
         target == (int)Y35A_GCC_RO_TARGET_QUP6_CBCR;
}

static inline int y35a_gcc_ro_pa_is_whitelisted(uint32_t pa) {
  return pa == Y35A_GCC_RO_PA_AHB_VOTE ||
         pa == Y35A_GCC_RO_PA_AHB_CBCR ||
         pa == Y35A_GCC_RO_PA_QUP4_CBCR ||
         pa == Y35A_GCC_RO_PA_QUP6_CBCR;
}

static inline int y35a_gcc_blsp1_cbcr_ro_read(y35a_gcc_ro_read32_fn read32,
                                              const void *ctx,
                                              int target,
                                              y35a_gcc_ro_status_t *out) {
#if Y35A_GCC_BLSP1_CBCR_RO_ENABLE
  uint32_t pa;
  uint32_t raw = 0u;
  int cbcr;
  if (read32 == NULL || out == NULL) {
    return Y35A_GCC_RO_ERR_NULL_ARG;
  }
  if (!y35a_gcc_ro_target_is_valid(target)) {
    return Y35A_GCC_RO_ERR_BAD_TARGET;
  }
  pa = y35a_gcc_ro_target_pa(target);
  if (!y35a_gcc_ro_pa_is_whitelisted(pa)) {
    return Y35A_GCC_RO_ERR_NOT_WHITELISTED;
  }
  cbcr = y35a_gcc_ro_target_is_cbcr(target);
  if (read32(ctx, pa, &raw) != 0) {
    return Y35A_GCC_RO_ERR_READ_FAILED;
  }
  out->pa = pa;
  out->raw = raw;
  out->is_cbcr = cbcr;
  out->clk_off = cbcr ? (int)((raw >> Y35A_GCC_RO_CBCR_CLK_OFF_BIT) & 1u) : 0;
  out->vote_bit = cbcr ? 0 : (int)((raw >> Y35A_GCC_RO_AHB_VOTE_BIT) & 1u);
  return Y35A_GCC_RO_OK;
#else
  (void)read32;
  (void)ctx;
  (void)target;
  (void)out;
  return Y35A_GCC_RO_ERR_DISABLED;
#endif
}

#endif
