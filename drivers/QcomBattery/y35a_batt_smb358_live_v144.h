// SPDX-License-Identifier: BSD-2-Clause-Patent
//
// One SMB358 charger sample for the battery driver: the precondition checks of
// the order-176 probe, then the register decode of y35a_smb358_ro_v144.h over
// the QUP4 transfer engine of y35a_smb358_qup4_ro_v144.h.
//
// The kernel adapter at the bottom (built only with
// Y35A_SMB358_LIVE_KERNEL_ADAPTER) is the one place in the battery bundle that
// touches MMIO. It maps whole pages, and every access it is asked for has
// already passed the transport allow lists.
//
// SMB358 has no fuel gauge: nothing here produces a capacity or a percentage.

#ifndef Y35A_BATT_SMB358_LIVE_V144_H
#define Y35A_BATT_SMB358_LIVE_V144_H

#include <stddef.h>
#include <stdint.h>

#define Y35A_SMB358_RO_ENABLE 1
#include "y35a_smb358_ro_v144.h"
#include "y35a_smb358_qup4_ro_v144.h"

typedef struct y35a_smb358_live_diag {
  int rc; /* Y35A_Q46_* of the step that stopped the sample, 0 when none */
  uint32_t vote, ahb, apps, rcg, hw_version, i2c_status;
  uint32_t pin14, pin15;
  uint32_t refused; /* accesses the allow lists stopped (expected 0) */
} y35a_smb358_live_diag_t;

typedef struct y35a_smb358_live_ctx {
  y35a_q46_run_t run;
  y35a_smb358_live_diag_t *diag;
  uint32_t clk_ctl;
} y35a_smb358_live_ctx_t;

static inline int y35a_smb358_live_sample_clocks(void *ctx,
                                                 y35a_smb358_ro_clocks_t *out) {
  y35a_smb358_live_ctx_t *c = (y35a_smb358_live_ctx_t *)ctx;
  int rc = y35a_q46_clocks(&c->run, Y35A_Q46_QUP4_CBCR, &c->diag->vote,
                           &c->diag->ahb, &c->diag->apps);
  if (rc != Y35A_Q46_OK) {
    c->diag->rc = rc;
    return -1;
  }
  out->qup4_i2c_cbcr = c->diag->apps;
  out->blsp1_ahb_cbcr = c->diag->ahb;
  return 0;
}

static inline int y35a_smb358_live_read_byte(void *ctx, uint32_t bus_alias,
                                             uint8_t addr7, uint8_t reg,
                                             uint8_t *out) {
  y35a_smb358_live_ctx_t *c = (y35a_smb358_live_ctx_t *)ctx;
  uint8_t byte = 0u;
  int rc;
  if (bus_alias != Y35A_SMB358_RO_BUS_ALIAS || addr7 != c->run.addr7) {
    return -1;
  }
  rc = y35a_q46_read_reg(&c->run, reg, 1u, c->clk_ctl, &byte);
  if (rc != Y35A_Q46_OK) {
    c->diag->rc = rc;
    c->diag->i2c_status = c->run.last_i2c_status;
    return -1;
  }
  *out = byte;
  return 0;
}

/* Read-only preconditions, in the order the probe checked them. Nothing is
 * stored into any register while one of them fails. */
static inline int y35a_smb358_live_ready(y35a_smb358_live_ctx_t *c) {
  y35a_smb358_live_diag_t *d = c->diag;
  int rc = y35a_q46_clocks(&c->run, Y35A_Q46_QUP4_CBCR, &d->vote, &d->ahb,
                           &d->apps);
  if (rc != Y35A_Q46_OK) return rc;
  rc = y35a_q46_rd(&c->run, Y35A_Q46_QUP4_RCG_CFG, &d->rcg);
  if (rc != Y35A_Q46_OK) return rc;
  c->clk_ctl = y35a_q46_clk_ctl(d->rcg);
  rc = y35a_q46_rd(&c->run, Y35A_Q46_TLMM_CFG(14), &d->pin14);
  if (rc != Y35A_Q46_OK) return rc;
  rc = y35a_q46_rd(&c->run, Y35A_Q46_TLMM_CFG(15), &d->pin15);
  if (rc != Y35A_Q46_OK) return rc;
  if ((d->pin14 & Y35A_Q46_PIN_FUNC_MASK) != Y35A_Q46_PIN_FUNC_I2C ||
      (d->pin15 & Y35A_Q46_PIN_FUNC_MASK) != Y35A_Q46_PIN_FUNC_I2C) {
    return Y35A_Q46_ERR_PINMUX;
  }
  rc = y35a_q46_se_rd(&c->run, Y35A_Q46_SE_HW_VERSION, &d->hw_version);
  if (rc != Y35A_Q46_OK) return rc;
  if (!y35a_q46_hw_version_ok(d->hw_version)) return Y35A_Q46_ERR_HW_VERSION;
  rc = y35a_q46_se_rd(&c->run, Y35A_Q46_SE_I2C_STATUS, &d->i2c_status);
  if (rc != Y35A_Q46_OK) return rc;
  if ((d->i2c_status & Y35A_Q46_I2C_BUS_ACTIVE) != 0u) {
    return Y35A_Q46_ERR_BUS_BUSY;
  }
  return Y35A_Q46_OK;
}

/* One sample. out->external_known is 1 only when every byte arrived, decoded
 * cleanly and the controller was handed back. */
static inline void y35a_smb358_live_sample(const y35a_q46_ops_t *ops,
                                           y35a_smb358_ro_state_t *out,
                                           y35a_smb358_live_diag_t *diag) {
  static const y35a_smb358_live_diag_t empty_diag = {};
  static const y35a_q46_run_t empty_run = {};
  y35a_smb358_live_ctx_t c;
  y35a_smb358_ro_transport_t t;
  y35a_smb358_ro_gate_t gate = {1u, 1u};
  int rc;

  if (out == NULL || diag == NULL) return;
  y35a_smb358_ro_clear(out);
  *diag = empty_diag;
  if (ops == NULL || ops->read32 == NULL || ops->write32 == NULL ||
      ops->delay_us == NULL) {
    diag->rc = Y35A_Q46_ERR_DISABLED;
    return;
  }
  c.run = empty_run;
  c.run.ops = ops;
  c.run.probe = Y35A_Q46_PROBE_SMB358;
  c.run.base = Y35A_Q46_QUP4_BASE;
  c.run.addr7 = (uint8_t)Y35A_Q46_SMB_ADDR7;
  c.diag = diag;
  c.clk_ctl = 0u;

  rc = y35a_smb358_live_ready(&c);
  if (rc != Y35A_Q46_OK) {
    diag->rc = rc;
    out->status = (rc == Y35A_Q46_ERR_BUS_CLOCK || rc == Y35A_Q46_ERR_APPS_CLOCK)
                      ? Y35A_SMB358_RO_CLOCK_OFF
                      : Y35A_SMB358_RO_IO_ERROR;
  } else {
    t.ctx = &c;
    t.sample_clocks = y35a_smb358_live_sample_clocks;
    t.read_byte = y35a_smb358_live_read_byte;
    (void)y35a_smb358_ro_sample(&gate, &t, out);
  }
  /* Leave the controller idle, and only while its clocks are still on. */
  if (c.run.se_written) {
    uint32_t vote = 0u, ahb = 0u, apps = 0u;
    if (y35a_q46_clocks(&c.run, Y35A_Q46_QUP4_CBCR, &vote, &ahb, &apps) !=
            Y35A_Q46_OK ||
        y35a_q46_se_wr(&c.run, Y35A_Q46_SE_SW_RESET, 1u) != Y35A_Q46_OK) {
      if (diag->rc == Y35A_Q46_OK) diag->rc = Y35A_Q46_ERR_RESTORE;
      out->external_known = 0u;
      out->charging_known = 0u;
      out->full_known = 0u;
    }
  }
  diag->refused = c.run.refused;
}

#if defined(Y35A_SMB358_LIVE_KERNEL_ADAPTER)
#include <IOKit/IODeviceMemory.h>
#include <IOKit/IOLib.h>
#include <IOKit/IOMemoryDescriptor.h>

/* 2 GCC AHB, 1 GCC QUP4, 2 TLMM, 1 QUP4. */
#define Y35A_SMB358_LIVE_PAGES 6u

typedef struct y35a_smb358_live_pages {
  uint32_t pa[Y35A_SMB358_LIVE_PAGES];
  IOMemoryMap *map[Y35A_SMB358_LIVE_PAGES];
  uint32_t count;
} y35a_smb358_live_pages_t;

static inline uintptr_t y35a_smb358_live_va(y35a_smb358_live_pages_t *p,
                                            uint32_t pa) {
  const uint32_t page = pa & ~0xfffu;
  uint32_t i;
  for (i = 0u; i < p->count; ++i) {
    if (p->pa[i] == page) {
      return static_cast<uintptr_t>(p->map[i]->getVirtualAddress()) +
             (pa & 0xfffu);
    }
  }
  if (p->count >= Y35A_SMB358_LIVE_PAGES) return 0u;
  IODeviceMemory *dm = IODeviceMemory::withRange(page, 0x1000u);
  IOMemoryMap *mm = dm ? dm->map(kIOMapInhibitCache) : nullptr;
  if (dm) dm->release();
  if (mm == nullptr || mm->getLength() < 0x1000u) {
    if (mm) mm->release();
    return 0u;
  }
  p->pa[p->count] = page;
  p->map[p->count] = mm;
  ++p->count;
  return static_cast<uintptr_t>(mm->getVirtualAddress()) + (pa & 0xfffu);
}

static inline int y35a_smb358_live_read32(void *ctx, uint32_t pa,
                                          uint32_t *value) {
  const uintptr_t va =
      y35a_smb358_live_va(static_cast<y35a_smb358_live_pages_t *>(ctx), pa);
  if (va == 0u || (pa & 3u) != 0u) return -1;
  *value = *reinterpret_cast<const volatile uint32_t *>(va);
  return 0;
}

static inline int y35a_smb358_live_write32(void *ctx, uint32_t pa,
                                           uint32_t value) {
  const uintptr_t va =
      y35a_smb358_live_va(static_cast<y35a_smb358_live_pages_t *>(ctx), pa);
  if (va == 0u || (pa & 3u) != 0u) return -1;
  *reinterpret_cast<volatile uint32_t *>(va) = value;
  __asm__ volatile("dsb sy" ::: "memory");
  return 0;
}

static inline void y35a_smb358_live_delay_us(void *ctx, uint32_t us) {
  (void)ctx;
  IODelay(us);
}

/* Maps, samples, unmaps. Called only from the battery refresh work loop. */
static inline void y35a_smb358_live_kernel_sample(void *ctx,
                                                  y35a_smb358_ro_state_t *out,
                                                  y35a_smb358_live_diag_t *diag) {
  static const y35a_smb358_live_pages_t empty_pages = {};
  y35a_smb358_live_pages_t pages = empty_pages;
  y35a_q46_ops_t ops;
  uint32_t i;
  (void)ctx;
  ops.ctx = &pages;
  ops.read32 = y35a_smb358_live_read32;
  ops.write32 = y35a_smb358_live_write32;
  ops.delay_us = y35a_smb358_live_delay_us;
  ops.emit = nullptr;
  y35a_smb358_live_sample(&ops, out, diag);
  for (i = 0u; i < pages.count; ++i) {
    pages.map[i]->release();
  }
}
#endif /* Y35A_SMB358_LIVE_KERNEL_ADAPTER */

#endif /* Y35A_BATT_SMB358_LIVE_V144_H */
