#ifndef Y35A_QUP6_SNAPSHOT_PRODUCER_V144_H
#define Y35A_QUP6_SNAPSHOT_PRODUCER_V144_H

#ifndef Y35A_QUP6_SNAPSHOT_PRODUCER_V144
#define Y35A_QUP6_SNAPSHOT_PRODUCER_V144 0
#endif
#if Y35A_QUP6_SNAPSHOT_PRODUCER_V144 != 0 && Y35A_QUP6_SNAPSHOT_PRODUCER_V144 != 1
#error Y35A_QUP6_SNAPSHOT_PRODUCER_V144_must_be_zero_or_one
#endif

#include <stddef.h>
#include <stdint.h>
#include "y35a_qup6_ro_snapshot.h"

enum : int {
  Y35A_QUP6_PRODUCER_DISABLED = -4200,
  Y35A_QUP6_PRODUCER_BAD_ARG = -4201,
  Y35A_QUP6_PRODUCER_NO_READ_OP = -4202,
  Y35A_QUP6_PRODUCER_ADDR_REJECTED = -4203,
  Y35A_QUP6_PRODUCER_READ_FAILED = -4204,
  Y35A_QUP6_PRODUCER_GATES_UNSTABLE = -4205,
  Y35A_QUP6_PRODUCER_POWER_UNVERIFIED = -4206,
  Y35A_QUP6_PRODUCER_WIRE_UNAUTHORIZED = -4207,
  Y35A_QUP6_PRODUCER_WIRE_REJECTED = -4208,
  Y35A_QUP6_PRODUCER_POWER_ADDR = -4209
};

#if Y35A_QUP6_SNAPSHOT_PRODUCER_V144 && Y35A_QUP6_M0_ENABLED
#define Y35A_QUP6_PRODUCER_ACTIVE 1

#ifdef __cplusplus

#define Y35A_QUP6_PRODUCER_WINDOW_BYTES 0x1000u

struct Y35aQup6ReadOps {
  int (*read32)(void *ctx, uint32_t pa, uint32_t *value);
};

struct Y35aQup6WireCapture {
  bool authorized;
  uint8_t reg;
  int count;
  uint8_t wire[2];
};

struct Y35aQup6ProducerInput {
  IOService *provider;
  bool rulesVerified;
  y35a_tfa_rule powerRule;
  uint32_t powerPa;
  bool includeStatus;
  Y35aQup6WireCapture revisionWire;
  Y35aQup6WireCapture statusWire;
};

static inline bool y35a_qup6_producer_in_qup6_window(uint32_t pa)
{
  const uint32_t base = (uint32_t)Y35A_TFA_QUP6_BASE;
  return pa >= base && pa - base < Y35A_QUP6_PRODUCER_WINDOW_BYTES;
}

static inline int y35a_qup6_producer_read_set(const Y35aQup6ReadOps *ops, void *ctx,
                                              uint32_t powerPa, uint32_t out[4])
{
  const uint32_t pas[4] = {Y35A_GCC_APCS_CLOCK_BRANCH_ENA_VOTE, Y35A_GCC_BLSP1_AHB_CBCR,
                           Y35A_GCC_BLSP1_QUP6_I2C_APPS_CBCR, powerPa};
  for (unsigned i = 0; i < 4; ++i) {
    uint32_t value = UINT32_MAX;
    if (ops->read32(ctx, pas[i], &value) != 0 || value == UINT32_MAX)
      return Y35A_QUP6_PRODUCER_READ_FAILED;
    out[i] = value;
  }
  return 0;
}

static inline int y35a_qup6_producer_wire_ok(const Y35aQup6WireCapture &wire, uint8_t expectedReg)
{
  if (!wire.authorized) return Y35A_QUP6_PRODUCER_WIRE_UNAUTHORIZED;
  if (wire.reg != expectedReg) return Y35A_QUP6_PRODUCER_WIRE_REJECTED;
  const bool success = wire.count == 2;
  const bool negativeTfaError = wire.count < 0 && wire.count >= Y35A_TFA_DISABLED;
  if (!success && !negativeTfaError) return Y35A_QUP6_PRODUCER_WIRE_REJECTED;
  return 0;
}

static inline int y35a_qup6_producer_fill_sample(const Y35aQup6ReadOps *ops, void *ctx,
                                                 uint32_t powerPa,
                                                 const Y35aQup6WireCapture &wire,
                                                 uint8_t expectedReg, Y35aQup6Sample *sample)
{
  uint32_t first[4] = {0, 0, 0, 0};
  uint32_t second[4] = {0, 0, 0, 0};
  int rc = y35a_qup6_producer_read_set(ops, ctx, powerPa, first);
  if (rc) return rc;
  rc = y35a_qup6_producer_read_set(ops, ctx, powerPa, second);
  if (rc) return rc;
  for (unsigned i = 0; i < 4; ++i)
    if (first[i] != second[i]) return Y35A_QUP6_PRODUCER_GATES_UNSTABLE;
  rc = y35a_qup6_producer_wire_ok(wire, expectedReg);
  if (rc) return rc;

  sample->gatesStable = true;
  sample->apcsClockBranchEnaVote = {Y35A_GCC_APCS_CLOCK_BRANCH_ENA_VOTE, first[0]};
  sample->blsp1AhbCbcr = {Y35A_GCC_BLSP1_AHB_CBCR, first[1]};
  sample->blsp1Qup6I2cAppsCbcr = {Y35A_GCC_BLSP1_QUP6_I2C_APPS_CBCR, first[2]};
  sample->powerGood = first[3];
  sample->authorized = true;
  sample->reg = expectedReg;
  sample->count = wire.count;
  sample->wire[0] = wire.wire[0];
  sample->wire[1] = wire.wire[1];
  return 0;
}

static inline int y35a_qup6_snapshot_fill(const Y35aQup6ReadOps *ops, void *ctx,
                                          const Y35aQup6ProducerInput *input,
                                          Y35aQup6Snapshot *out)
{
  if (!ops || !input || !out || !input->provider) return Y35A_QUP6_PRODUCER_BAD_ARG;
  if (!ops->read32) return Y35A_QUP6_PRODUCER_NO_READ_OP;
  if (!input->rulesVerified || input->powerRule.must_set == 0 ||
      (input->powerRule.must_set & input->powerRule.must_clear))
    return Y35A_QUP6_PRODUCER_POWER_UNVERIFIED;
  if (input->powerPa == 0) return Y35A_QUP6_PRODUCER_POWER_ADDR;
  if (y35a_qup6_producer_in_qup6_window(input->powerPa)) return Y35A_QUP6_PRODUCER_ADDR_REJECTED;

  Y35aQup6Snapshot staged{};
  staged.provider = input->provider;
  staged.base = (uint32_t)Y35A_TFA_QUP6_BASE;
  staged.addr7 = (uint8_t)Y35A_TFA_ADDR7;
  staged.rulesVerified = true;
  staged.powerRule = input->powerRule;
  staged.includeStatus = input->includeStatus;

  int rc = y35a_qup6_producer_fill_sample(ops, ctx, input->powerPa, input->revisionWire,
                                          (uint8_t)Y35A_TFA_REG_REV, &staged.revision);
  if (rc) return rc;
  if (input->includeStatus) {
    rc = y35a_qup6_producer_fill_sample(ops, ctx, input->powerPa, input->statusWire,
                                        (uint8_t)Y35A_TFA_REG_STATUS, &staged.status);
    if (rc) return rc;
  }
  *out = staged;
  return 0;
}

#else
#define Y35A_QUP6_PRODUCER_ACTIVE 0
#endif

#else
#define Y35A_QUP6_PRODUCER_ACTIVE 0
#endif

#if !Y35A_QUP6_PRODUCER_ACTIVE
static inline int y35a_qup6_snapshot_fill_closed(void)
{
  return Y35A_QUP6_PRODUCER_DISABLED;
}
#endif

#endif  // Y35A_QUP6_SNAPSHOT_PRODUCER_V144_H
