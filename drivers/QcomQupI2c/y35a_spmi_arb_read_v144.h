/* y35a_spmi_arb_read_v144.h
 * DRAFT, host-only. Gate closed by default (Y35A_SPMI_ARB_READ_V144_ENABLE=0).
 * One read primitive: EXT_READL through the PMIC arbiter observer channel,
 * restricted to (sid 0, 0x406A..0x406B) OCV_DATA0 and (sid 1, 0xF000..0xF1FF)
 * PM8916 CDC_D/CDC_A. The header defines no WRITE, EXT_WRITEL or RESET opcode
 * and has no write callback. The observer CMD store that starts a read is the
 * EXT_READL transaction itself, not a PMIC write.
 * UNVERIFIED_ON_PD1502: arbiter register offsets, the v2 version band, and the
 * SID-less command word layout follow msm8916-mainline references. No on-device
 * baseline exists for PD1502.
 */
#ifndef Y35A_SPMI_ARB_READ_V144_H
#define Y35A_SPMI_ARB_READ_V144_H

#include <stddef.h>
#include <stdint.h>

#ifndef Y35A_SPMI_ARB_READ_V144_ENABLE
#define Y35A_SPMI_ARB_READ_V144_ENABLE 0
#endif

#define Y35A_SPMI_ARB_V144_ERR_GATE_CLOSED (-4800)
#define Y35A_SPMI_ARB_V144_ERR_NULL_ARG (-4801)
#define Y35A_SPMI_ARB_V144_ERR_NOT_WHITELISTED (-4802)
#define Y35A_SPMI_ARB_V144_ERR_NOT_READY (-4803)
#define Y35A_SPMI_ARB_V144_ERR_MMIO_FAULT (-4804)
#define Y35A_SPMI_ARB_V144_ERR_VERSION (-4805)
#define Y35A_SPMI_ARB_V144_ERR_NOT_MAPPED (-4806)
#define Y35A_SPMI_ARB_V144_ERR_TIMEOUT (-4807)
#define Y35A_SPMI_ARB_V144_ERR_HW_DENIED (-4808)
#define Y35A_SPMI_ARB_V144_ERR_HW_FAILURE (-4809)

#define Y35A_SPMI_ARB_V144_OP_EXT_READL 1u
#define Y35A_SPMI_ARB_V144_CORE_VERSION 0x0000u
#define Y35A_SPMI_ARB_V144_CORE_SIZE 0x1000u
#define Y35A_SPMI_ARB_V144_APID_MAP_BASE 0x800u
#define Y35A_SPMI_ARB_V144_MAP_SLOTS 512u
#define Y35A_SPMI_ARB_V144_OBS_CHANNELS 128u
#define Y35A_SPMI_ARB_V144_OBS_APID_STRIDE 0x8000u
#define Y35A_SPMI_ARB_V144_OBS_CMD 0x00u
#define Y35A_SPMI_ARB_V144_OBS_STATUS 0x08u
#define Y35A_SPMI_ARB_V144_OBS_RDATA0 0x18u
#define Y35A_SPMI_ARB_V144_ST_DONE (1u << 0)
#define Y35A_SPMI_ARB_V144_ST_FAILURE (1u << 1)
#define Y35A_SPMI_ARB_V144_ST_DENIED (1u << 2)
#define Y35A_SPMI_ARB_V144_ST_DROPPED (1u << 3)
#define Y35A_SPMI_ARB_V144_POLL_MAX 1000u
#define Y35A_SPMI_ARB_V144_VERSION_V2_MIN 0x20010000u
#define Y35A_SPMI_ARB_V144_VERSION_V3_MIN 0x30000000u

#if defined(__GNUC__) || defined(__clang__)
#define Y35A_SPMI_ARB_V144_API static inline __attribute__((unused))
#else
#define Y35A_SPMI_ARB_V144_API static inline
#endif

typedef struct y35a_spmi_arb_v144_ops {
  void *ctx;
  int gate_open;
  int (*core_read32)(void *ctx, uint32_t off, uint32_t *out);
  int (*obs_read32)(void *ctx, uint32_t off, uint32_t *out);
  int (*obs_cmd_store32)(void *ctx, uint32_t off, uint32_t cmd);
  void (*poll_delay)(void *ctx);
} y35a_spmi_arb_v144_ops;

Y35A_SPMI_ARB_V144_API int y35a_spmi_arb_v144_whitelisted(uint8_t sid, uint16_t addr) {
  if (sid == 0u) {
    return addr == 0x406Au || addr == 0x406Bu;
  }
  if (sid == 1u) {
    return addr >= 0xF000u && addr <= 0xF1FFu;
  }
  return 0;
}

Y35A_SPMI_ARB_V144_API int y35a_spmi_arb_v144_is_v2(uint32_t ver) {
  return ver >= Y35A_SPMI_ARB_V144_VERSION_V2_MIN &&
         ver < Y35A_SPMI_ARB_V144_VERSION_V3_MIN;
}

Y35A_SPMI_ARB_V144_API uint32_t y35a_spmi_arb_v144_cmd_word(uint8_t reg) {
  return (Y35A_SPMI_ARB_V144_OP_EXT_READL << 27) | ((uint32_t)reg << 4);
}

#if Y35A_SPMI_ARB_READ_V144_ENABLE
Y35A_SPMI_ARB_V144_API int y35a_spmi_arb_v144_read_enabled(const y35a_spmi_arb_v144_ops *ops,
                                                  uint8_t sid, uint16_t addr,
                                                  uint8_t *out) {
  uint32_t ver = 0u;
  uint32_t word = 0u;
  uint32_t want = 0u;
  uint32_t base = 0u;
  uint32_t status = 0u;
  uint32_t rdata = 0u;
  unsigned slot = 0u;
  unsigned apid = 0u;
  unsigned poll = 0u;
  int found = 0;

  if (ops == NULL || ops->gate_open == 0) {
    return Y35A_SPMI_ARB_V144_ERR_GATE_CLOSED;
  }
  if (!y35a_spmi_arb_v144_whitelisted(sid, addr)) {
    return Y35A_SPMI_ARB_V144_ERR_NOT_WHITELISTED;
  }
  if (ops->core_read32 == NULL || ops->obs_read32 == NULL ||
      ops->obs_cmd_store32 == NULL || ops->poll_delay == NULL) {
    return Y35A_SPMI_ARB_V144_ERR_NOT_READY;
  }
  if (ops->core_read32(ops->ctx, Y35A_SPMI_ARB_V144_CORE_VERSION, &ver) != 0) {
    return Y35A_SPMI_ARB_V144_ERR_MMIO_FAULT;
  }
  if (!y35a_spmi_arb_v144_is_v2(ver)) {
    return Y35A_SPMI_ARB_V144_ERR_VERSION;
  }
  want = ((uint32_t)sid << 8) | ((uint32_t)addr >> 8);
  for (slot = 0u; slot < Y35A_SPMI_ARB_V144_MAP_SLOTS; ++slot) {
    const uint32_t off = Y35A_SPMI_ARB_V144_APID_MAP_BASE + 4u * slot;
    if (off + 4u > Y35A_SPMI_ARB_V144_CORE_SIZE) {
      break;
    }
    if (ops->core_read32(ops->ctx, off, &word) != 0) {
      return Y35A_SPMI_ARB_V144_ERR_MMIO_FAULT;
    }
    if (word == 0u) {
      continue;
    }
    if (((word >> 8) & 0xFFFu) == want) {
      apid = slot;
      found = 1;
      break;
    }
  }
  if (!found || apid >= Y35A_SPMI_ARB_V144_OBS_CHANNELS) {
    return Y35A_SPMI_ARB_V144_ERR_NOT_MAPPED;
  }
  base = (uint32_t)apid * Y35A_SPMI_ARB_V144_OBS_APID_STRIDE;
  if (ops->obs_cmd_store32(ops->ctx, base + Y35A_SPMI_ARB_V144_OBS_CMD,
                           y35a_spmi_arb_v144_cmd_word((uint8_t)(addr & 0xFFu))) != 0) {
    return Y35A_SPMI_ARB_V144_ERR_MMIO_FAULT;
  }
  for (poll = 0u; poll < Y35A_SPMI_ARB_V144_POLL_MAX; ++poll) {
    if (ops->obs_read32(ops->ctx, base + Y35A_SPMI_ARB_V144_OBS_STATUS, &status) != 0) {
      return Y35A_SPMI_ARB_V144_ERR_MMIO_FAULT;
    }
    if ((status & Y35A_SPMI_ARB_V144_ST_DONE) != 0u) {
      if ((status & Y35A_SPMI_ARB_V144_ST_DENIED) != 0u) {
        return Y35A_SPMI_ARB_V144_ERR_HW_DENIED;
      }
      if ((status & (Y35A_SPMI_ARB_V144_ST_FAILURE | Y35A_SPMI_ARB_V144_ST_DROPPED)) != 0u) {
        return Y35A_SPMI_ARB_V144_ERR_HW_FAILURE;
      }
      if (ops->obs_read32(ops->ctx, base + Y35A_SPMI_ARB_V144_OBS_RDATA0, &rdata) != 0) {
        return Y35A_SPMI_ARB_V144_ERR_MMIO_FAULT;
      }
      *out = (uint8_t)(rdata & 0xFFu);
      return 0;
    }
    ops->poll_delay(ops->ctx);
  }
  return Y35A_SPMI_ARB_V144_ERR_TIMEOUT;
}
#endif

Y35A_SPMI_ARB_V144_API int y35a_spmi_arb_v144_read_byte(const y35a_spmi_arb_v144_ops *ops,
                                               uint8_t sid, uint16_t addr,
                                               uint8_t *out) {
  if (out == NULL) {
    return Y35A_SPMI_ARB_V144_ERR_NULL_ARG;
  }
  *out = 0u;
#if Y35A_SPMI_ARB_READ_V144_ENABLE
  return y35a_spmi_arb_v144_read_enabled(ops, sid, addr, out);
#else
  (void)ops;
  (void)sid;
  (void)addr;
  return Y35A_SPMI_ARB_V144_ERR_GATE_CLOSED;
#endif
}

#endif
