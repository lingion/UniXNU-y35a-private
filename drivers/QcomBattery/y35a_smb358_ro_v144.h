/*
 * y35a_smb358_ro_v144.h
 *
 * Read-only, default-off, fail-closed SMB358 charger status for the vivo
 * PD1502 (Y35A).  Pure header: no MMIO, no I2C controller code, no writes.
 * The caller injects one "read one SMBus byte" callback and one "sample the
 * I2C clock registers" callback.
 *
 * silicon_verified_total = 0.  Nothing here has run on a device.
 *
 * Evidence (all offline, see CLAUDE-O33-report.md):
 *   [DT]  PD1502 device tree, dtb10-3a9aa2f.dts
 *         sha256 4b2a7fda53ab9b4a69aa3bf9c1247feb7f767b577612914b353f076b391a8714
 *   [KRN] disassembly of the vivo smb358 driver inside the PD1502 boot image
 *         stock-boot.img sha256 92611f876a022fb5af1138f0591f5dafe2b359a226b2f0b28d292211f2fec012
 *         (PD1502A_A_1.18.0, Linux 3.10.49).  The origin of that image file
 *         has no independent record, so [KRN] proves what this image does.
 *
 * Side effect to know before running: 0x35..0x39 are interrupt status
 * registers.  On this charger family a read is expected to clear the latched
 * (odd) bits and release the INT line.  [KRN] does not prove it either way.
 * This header only uses the live (even) bits.  Reading any register also
 * requires the QUP controller itself to be programmed by the transport.
 */
#ifndef Y35A_SMB358_RO_V144_H
#define Y35A_SMB358_RO_V144_H

#include <stddef.h>
#include <stdint.h>

/* Compile-time gate.  While 0, no callback is ever invoked. */
#ifndef Y35A_SMB358_RO_ENABLE
#define Y35A_SMB358_RO_ENABLE 0
#endif
#if Y35A_SMB358_RO_ENABLE != 0 && Y35A_SMB358_RO_ENABLE != 1
#error "Y35A_SMB358_RO_ENABLE must be 0 or 1"
#endif

/* ---- board wiring [DT] -------------------------------------------------- */

#define Y35A_SMB358_RO_BUS_ALIAS 4u                /* i2c4 = /soc/i2c@78b8000 */
#define Y35A_SMB358_RO_ADDR7 0x57u                 /* reg = <0x57> */
#define Y35A_SMB358_RO_QUP_BASE 0x078b8000u        /* BLSP1 QUP4 */
#define Y35A_SMB358_RO_QUP_SIZE 0x1000u
#define Y35A_SMB358_RO_BAM_BASE 0x07884000u
#define Y35A_SMB358_RO_QUP_IRQ_SPI 98u
#define Y35A_SMB358_RO_BUS_HZ 400000u
#define Y35A_SMB358_RO_PINMUX_GPIO_A 14u           /* pmx_i2c_4, func 2 */
#define Y35A_SMB358_RO_PINMUX_GPIO_B 15u
#define Y35A_SMB358_RO_INT_GPIO 62u                /* interrupts = <0x3e 0x08> */
#define Y35A_SMB358_RO_VCC_I2C_UV 1800000u         /* PM8916 L5 */

/* ---- I2C clock gating: GCC offsets [KRN], GCC base [DT] ------------------ */

#define Y35A_SMB358_RO_GCC_BASE 0x01800000u
#define Y35A_SMB358_RO_GCC_QUP4_I2C_CBCR 0x5020u
#define Y35A_SMB358_RO_GCC_BLSP1_AHB_CBCR 0x1008u
#define Y35A_SMB358_RO_GCC_BLSP1_AHB_VOTE 0x45004u /* informative, bit 10 */
#define Y35A_SMB358_RO_CBCR_ENABLE 0x00000001u
/* Same mask the kernel's branch_clk_halt_check tests for "running". */
#define Y35A_SMB358_RO_CBCR_OFF_MASK 0xd0000000u

/* ---- registers and bits [KRN] ------------------------------------------- */

#define Y35A_SMB358_RO_REG_CHG_CURRENT 0x00u  /* [7:5] fast charge code */
#define Y35A_SMB358_RO_REG_INPUT_LIMIT 0x01u  /* [6:4] input limit code */
#define Y35A_SMB358_RO_REG_CMD_A 0x30u
#define Y35A_SMB358_RO_REG_IRQ_A 0x35u
#define Y35A_SMB358_RO_REG_IRQ_B 0x36u
#define Y35A_SMB358_RO_REG_IRQ_C 0x37u
#define Y35A_SMB358_RO_REG_IRQ_D 0x38u
#define Y35A_SMB358_RO_REG_IRQ_E 0x39u
#define Y35A_SMB358_RO_REG_STATUS_C 0x3Du
#define Y35A_SMB358_RO_REG_STATUS_D 0x3Eu

#define Y35A_SMB358_RO_CMD_A_SUSPEND 0x04u
#define Y35A_SMB358_RO_CMD_A_CHG_ENABLE 0x02u
#define Y35A_SMB358_RO_CMD_A_OTG_ENABLE 0x10u

#define Y35A_SMB358_RO_A_COLD_SOFT 0x01u
#define Y35A_SMB358_RO_A_HOT_SOFT 0x04u
#define Y35A_SMB358_RO_A_COLD_HARD 0x10u
#define Y35A_SMB358_RO_A_HOT_HARD 0x40u
#define Y35A_SMB358_RO_B_BATT_MISSING 0x10u
#define Y35A_SMB358_RO_B_BATT_OV 0x40u
#define Y35A_SMB358_RO_C_TERM 0x01u
#define Y35A_SMB358_RO_C_RECHARGE 0x10u
#define Y35A_SMB358_RO_D_PRECHG_TIMEOUT 0x01u
#define Y35A_SMB358_RO_D_SAFETY_TIMEOUT 0x04u
#define Y35A_SMB358_RO_E_USBIN_UV 0x01u /* 1 = no USB input */
#define Y35A_SMB358_RO_E_USBIN_OV 0x04u
#define Y35A_SMB358_RO_SC_PHASE_MASK 0x06u
#define Y35A_SMB358_RO_SC_PHASE_SHIFT 1u
#define Y35A_SMB358_RO_SC_HOLD_OFF 0x08u
#define Y35A_SMB358_RO_SC_CHARGER_ERROR 0x40u
#define Y35A_SMB358_RO_SD_PORT_MASK 0x0Fu

/* ---- results ------------------------------------------------------------ */

typedef enum {
  Y35A_SMB358_RO_OK = 0,
  Y35A_SMB358_RO_DISABLED = 1,     /* compile or runtime gate closed */
  Y35A_SMB358_RO_BAD_ARGUMENT = 2,
  Y35A_SMB358_RO_CLOCK_OFF = 3,    /* clock not proven on: bus not touched */
  Y35A_SMB358_RO_IO_ERROR = 4,     /* NACK, timeout or any callback error */
  Y35A_SMB358_RO_FLOATING = 5,     /* 0xFF status byte, or every byte 0x00 */
  Y35A_SMB358_RO_UNSTABLE = 6,     /* USBIN bits changed during the sample */
  Y35A_SMB358_RO_OTG = 7           /* phone is sourcing VBUS */
} y35a_smb358_ro_status_t;

typedef enum {
  Y35A_SMB358_RO_PHASE_NONE = 0,
  Y35A_SMB358_RO_PHASE_PRECHARGE = 1,
  Y35A_SMB358_RO_PHASE_FAST = 2,
  Y35A_SMB358_RO_PHASE_TAPER = 3
} y35a_smb358_ro_phase_t;

typedef enum {
  Y35A_SMB358_RO_PORT_UNKNOWN = 0,
  Y35A_SMB358_RO_PORT_SDP = 1,   /* nibble 4 [KRN] */
  Y35A_SMB358_RO_PORT_DCP = 2,   /* nibble 2 [KRN] */
  Y35A_SMB358_RO_PORT_CDP = 3,   /* nibble 1, other-board source only */
  Y35A_SMB358_RO_PORT_OTHER = 4
} y35a_smb358_ro_port_t;

#define Y35A_SMB358_RO_FAULT_HOLD_OFF (1u << 0)
#define Y35A_SMB358_RO_FAULT_CHARGER_ERROR (1u << 1)
#define Y35A_SMB358_RO_FAULT_USBIN_OV (1u << 2)
#define Y35A_SMB358_RO_FAULT_BATT_MISSING (1u << 3)
#define Y35A_SMB358_RO_FAULT_BATT_OV (1u << 4)
#define Y35A_SMB358_RO_FAULT_SAFETY_TIMEOUT (1u << 5)
#define Y35A_SMB358_RO_FAULT_PRECHG_TIMEOUT (1u << 6)
#define Y35A_SMB358_RO_FAULT_HOT_HARD (1u << 7)
#define Y35A_SMB358_RO_FAULT_COLD_HARD (1u << 8)
/* Warnings only: they do not clear IsCharging. */
#define Y35A_SMB358_RO_FAULT_HOT_SOFT (1u << 9)
#define Y35A_SMB358_RO_FAULT_COLD_SOFT (1u << 10)
#define Y35A_SMB358_RO_FAULT_BLOCKING 0x01ffu

/* Read order.  IRQ_E is read first and again last to catch a plug event. */
enum {
  Y35A_SMB358_RO_I_IRQ_E = 0,
  Y35A_SMB358_RO_I_CMD_A,
  Y35A_SMB358_RO_I_IRQ_A,
  Y35A_SMB358_RO_I_IRQ_B,
  Y35A_SMB358_RO_I_IRQ_C,
  Y35A_SMB358_RO_I_IRQ_D,
  Y35A_SMB358_RO_I_STATUS_C,
  Y35A_SMB358_RO_I_STATUS_D,
  Y35A_SMB358_RO_I_CHG_CURRENT,
  Y35A_SMB358_RO_I_INPUT_LIMIT,
  Y35A_SMB358_RO_I_IRQ_E_AGAIN,
  Y35A_SMB358_RO_READS
};

typedef struct {
  uint32_t qup4_i2c_cbcr; /* GCC + 0x5020 */
  uint32_t blsp1_ahb_cbcr; /* GCC + 0x1008 */
} y35a_smb358_ro_clocks_t;

typedef struct {
  void *ctx;
  /* Fill both words from GCC.  Return 0 only when both were really read. */
  int (*sample_clocks)(void *ctx, y35a_smb358_ro_clocks_t *out);
  /* SMBus "read byte data".  Return 0 only when the address and the register
   * byte were ACKed and one data byte arrived.  Never write *out otherwise. */
  int (*read_byte)(void *ctx, uint32_t bus_alias, uint8_t addr7, uint8_t reg,
                   uint8_t *out);
} y35a_smb358_ro_transport_t;

/* Zero is "closed".  Nothing in this header sets either member. */
typedef struct {
  uint8_t runtime_enabled;    /* boot argument or equivalent */
  uint8_t transport_verified; /* QUP4 transport proven safe on this device */
} y35a_smb358_ro_gate_t;

/* A value whose *_known flag is 0 is always 0.  There is deliberately no
 * capacity or percentage member. */
typedef struct {
  y35a_smb358_ro_status_t status;
  uint8_t external_known;
  uint8_t external_connected;
  uint8_t charging_known;
  uint8_t is_charging;
  uint8_t full_known;
  uint8_t fully_charged;
  uint8_t detail_known; /* phase, faults, port, cmd_a and limits are valid */
  y35a_smb358_ro_phase_t phase;
  uint32_t faults;
  y35a_smb358_ro_port_t port;
  uint8_t charge_enable_bit;  /* CMD_A bit 1 as read */
  uint8_t suspend_bit;        /* CMD_A bit 2 as read */
  uint16_t input_limit_ma;    /* programmed setting, not a measurement */
  uint16_t fast_charge_ma;    /* programmed setting, not a measurement */
  uint8_t reads_done;
  uint8_t raw[Y35A_SMB358_RO_READS];
} y35a_smb358_ro_state_t;

static inline uint8_t y35a_smb358_ro_reg_at(unsigned i) {
  static const uint8_t regs[Y35A_SMB358_RO_READS] = {
      Y35A_SMB358_RO_REG_IRQ_E,       Y35A_SMB358_RO_REG_CMD_A,
      Y35A_SMB358_RO_REG_IRQ_A,       Y35A_SMB358_RO_REG_IRQ_B,
      Y35A_SMB358_RO_REG_IRQ_C,       Y35A_SMB358_RO_REG_IRQ_D,
      Y35A_SMB358_RO_REG_STATUS_C,    Y35A_SMB358_RO_REG_STATUS_D,
      Y35A_SMB358_RO_REG_CHG_CURRENT, Y35A_SMB358_RO_REG_INPUT_LIMIT,
      Y35A_SMB358_RO_REG_IRQ_E};
  return i < Y35A_SMB358_RO_READS ? regs[i] : 0xffu;
}

static inline int y35a_smb358_ro_clocks_on(const y35a_smb358_ro_clocks_t *c) {
  if (c == NULL) {
    return 0;
  }
  if ((c->qup4_i2c_cbcr & Y35A_SMB358_RO_CBCR_ENABLE) == 0u ||
      (c->qup4_i2c_cbcr & Y35A_SMB358_RO_CBCR_OFF_MASK) != 0u) {
    return 0;
  }
  /* The AHB clock is vote controlled, so only its halt bits are meaningful. */
  if ((c->blsp1_ahb_cbcr & Y35A_SMB358_RO_CBCR_OFF_MASK) != 0u) {
    return 0;
  }
  return 1;
}

/* [KRN] smb358_current_limit_set table. */
static inline uint16_t y35a_smb358_ro_input_limit_ma(uint8_t reg01) {
  static const uint16_t ma[8] = {300u, 500u, 700u, 1000u,
                                 1200u, 1500u, 1800u, 2000u};
  return ma[(reg01 >> 4) & 7u];
}

/* [KRN] smb358_fastchg_current_set table. */
static inline uint16_t y35a_smb358_ro_fast_charge_ma(uint8_t reg00) {
  static const uint16_t ma[8] = {200u, 450u, 600u, 900u,
                                 1300u, 1500u, 1800u, 2000u};
  return ma[(reg00 >> 5) & 7u];
}

static inline y35a_smb358_ro_port_t y35a_smb358_ro_port(uint8_t status_d) {
  switch (status_d & Y35A_SMB358_RO_SD_PORT_MASK) {
  case 0x0u:
    return Y35A_SMB358_RO_PORT_UNKNOWN;
  case 0x1u:
    return Y35A_SMB358_RO_PORT_CDP;
  case 0x2u:
    return Y35A_SMB358_RO_PORT_DCP;
  case 0x4u:
    return Y35A_SMB358_RO_PORT_SDP;
  default:
    return Y35A_SMB358_RO_PORT_OTHER;
  }
}

static inline void y35a_smb358_ro_clear(y35a_smb358_ro_state_t *s) {
  unsigned i;
  if (s == NULL) {
    return;
  }
  s->status = Y35A_SMB358_RO_DISABLED;
  s->external_known = 0u;
  s->external_connected = 0u;
  s->charging_known = 0u;
  s->is_charging = 0u;
  s->full_known = 0u;
  s->fully_charged = 0u;
  s->detail_known = 0u;
  s->phase = Y35A_SMB358_RO_PHASE_NONE;
  s->faults = 0u;
  s->port = Y35A_SMB358_RO_PORT_UNKNOWN;
  s->charge_enable_bit = 0u;
  s->suspend_bit = 0u;
  s->input_limit_ma = 0u;
  s->fast_charge_ma = 0u;
  s->reads_done = 0u;
  for (i = 0u; i < Y35A_SMB358_RO_READS; ++i) {
    s->raw[i] = 0u;
  }
}

static inline uint32_t y35a_smb358_ro_faults(const uint8_t *r) {
  const uint8_t a = r[Y35A_SMB358_RO_I_IRQ_A];
  const uint8_t b = r[Y35A_SMB358_RO_I_IRQ_B];
  const uint8_t d = r[Y35A_SMB358_RO_I_IRQ_D];
  const uint8_t e = r[Y35A_SMB358_RO_I_IRQ_E];
  const uint8_t sc = r[Y35A_SMB358_RO_I_STATUS_C];
  uint32_t f = 0u;
  if (sc & Y35A_SMB358_RO_SC_HOLD_OFF) f |= Y35A_SMB358_RO_FAULT_HOLD_OFF;
  if (sc & Y35A_SMB358_RO_SC_CHARGER_ERROR) f |= Y35A_SMB358_RO_FAULT_CHARGER_ERROR;
  if (e & Y35A_SMB358_RO_E_USBIN_OV) f |= Y35A_SMB358_RO_FAULT_USBIN_OV;
  if (b & Y35A_SMB358_RO_B_BATT_MISSING) f |= Y35A_SMB358_RO_FAULT_BATT_MISSING;
  if (b & Y35A_SMB358_RO_B_BATT_OV) f |= Y35A_SMB358_RO_FAULT_BATT_OV;
  if (d & Y35A_SMB358_RO_D_SAFETY_TIMEOUT) f |= Y35A_SMB358_RO_FAULT_SAFETY_TIMEOUT;
  if (d & Y35A_SMB358_RO_D_PRECHG_TIMEOUT) f |= Y35A_SMB358_RO_FAULT_PRECHG_TIMEOUT;
  if (a & Y35A_SMB358_RO_A_HOT_HARD) f |= Y35A_SMB358_RO_FAULT_HOT_HARD;
  if (a & Y35A_SMB358_RO_A_COLD_HARD) f |= Y35A_SMB358_RO_FAULT_COLD_HARD;
  if (a & Y35A_SMB358_RO_A_HOT_SOFT) f |= Y35A_SMB358_RO_FAULT_HOT_SOFT;
  if (a & Y35A_SMB358_RO_A_COLD_SOFT) f |= Y35A_SMB358_RO_FAULT_COLD_SOFT;
  return f;
}

/* Decode a complete set of bytes.  Pure; the only producer of known values. */
static inline y35a_smb358_ro_status_t
y35a_smb358_ro_decode(y35a_smb358_ro_state_t *s) {
  const uint8_t *r = s->raw;
  uint8_t any = 0u;
  uint8_t input_present;
  unsigned i;

  for (i = 0u; i < Y35A_SMB358_RO_READS; ++i) {
    any |= r[i];
    /* The two current-setting bytes may not veto the status bytes. */
    if (r[i] == 0xffu && i != Y35A_SMB358_RO_I_CHG_CURRENT &&
        i != Y35A_SMB358_RO_I_INPUT_LIMIT) {
      return Y35A_SMB358_RO_FLOATING;
    }
  }
  /* A data line stuck low ACKs everything and would read as "USB present". */
  if (any == 0u) {
    return Y35A_SMB358_RO_FLOATING;
  }
  if (((r[Y35A_SMB358_RO_I_IRQ_E] ^ r[Y35A_SMB358_RO_I_IRQ_E_AGAIN]) &
       (Y35A_SMB358_RO_E_USBIN_UV | Y35A_SMB358_RO_E_USBIN_OV)) != 0u) {
    return Y35A_SMB358_RO_UNSTABLE;
  }

  s->faults = y35a_smb358_ro_faults(r);
  s->phase = (y35a_smb358_ro_phase_t)(
      (r[Y35A_SMB358_RO_I_STATUS_C] & Y35A_SMB358_RO_SC_PHASE_MASK) >>
      Y35A_SMB358_RO_SC_PHASE_SHIFT);
  s->charge_enable_bit =
      (r[Y35A_SMB358_RO_I_CMD_A] & Y35A_SMB358_RO_CMD_A_CHG_ENABLE) ? 1u : 0u;
  s->suspend_bit =
      (r[Y35A_SMB358_RO_I_CMD_A] & Y35A_SMB358_RO_CMD_A_SUSPEND) ? 1u : 0u;
  if (r[Y35A_SMB358_RO_I_CHG_CURRENT] != 0xffu) {
    s->fast_charge_ma =
        y35a_smb358_ro_fast_charge_ma(r[Y35A_SMB358_RO_I_CHG_CURRENT]);
  }
  if (r[Y35A_SMB358_RO_I_INPUT_LIMIT] != 0xffu) {
    s->input_limit_ma =
        y35a_smb358_ro_input_limit_ma(r[Y35A_SMB358_RO_I_INPUT_LIMIT]);
  }
  s->detail_known = 1u;

  /* With OTG boost on, the input node carries our own 5 V. */
  if ((r[Y35A_SMB358_RO_I_CMD_A] & Y35A_SMB358_RO_CMD_A_OTG_ENABLE) != 0u) {
    return Y35A_SMB358_RO_OTG;
  }

  /* [KRN] smb358_charger_probe and smb358_dc_set_property. */
  input_present =
      (r[Y35A_SMB358_RO_I_IRQ_E] & Y35A_SMB358_RO_E_USBIN_UV) ? 0u : 1u;
  s->external_known = 1u;
  s->external_connected = input_present;
  s->charging_known = 1u;
  s->full_known = 1u;
  if (!input_present) {
    return Y35A_SMB358_RO_OK; /* not charging, not full */
  }
  s->port = y35a_smb358_ro_port(r[Y35A_SMB358_RO_I_STATUS_D]);
  if ((s->faults & Y35A_SMB358_RO_FAULT_BLOCKING) != 0u) {
    return Y35A_SMB358_RO_OK;
  }
  if (s->phase != Y35A_SMB358_RO_PHASE_NONE) {
    s->is_charging = 1u;
    return Y35A_SMB358_RO_OK;
  }
  if ((r[Y35A_SMB358_RO_I_IRQ_C] &
       (Y35A_SMB358_RO_C_TERM | Y35A_SMB358_RO_C_RECHARGE)) != 0u) {
    s->fully_charged = 1u;
  }
  return Y35A_SMB358_RO_OK;
}

/* One sample: at most Y35A_SMB358_RO_READS byte reads, clocks checked before
 * each one, first failure ends the sample. */
static inline y35a_smb358_ro_status_t
y35a_smb358_ro_sample(const y35a_smb358_ro_gate_t *gate,
                      const y35a_smb358_ro_transport_t *t,
                      y35a_smb358_ro_state_t *out) {
  unsigned i;

  if (out == NULL) {
    return Y35A_SMB358_RO_BAD_ARGUMENT;
  }
  y35a_smb358_ro_clear(out);
  if (Y35A_SMB358_RO_ENABLE != 1 || gate == NULL ||
      gate->runtime_enabled != 1u || gate->transport_verified != 1u) {
    return out->status;
  }
  if (t == NULL || t->sample_clocks == NULL || t->read_byte == NULL) {
    out->status = Y35A_SMB358_RO_BAD_ARGUMENT;
    return out->status;
  }
  for (i = 0u; i < Y35A_SMB358_RO_READS; ++i) {
    y35a_smb358_ro_clocks_t clk;
    uint8_t byte = 0xffu;
    clk.qup4_i2c_cbcr = 0xffffffffu;
    clk.blsp1_ahb_cbcr = 0xffffffffu;
    if (t->sample_clocks(t->ctx, &clk) != 0 || !y35a_smb358_ro_clocks_on(&clk)) {
      out->status = Y35A_SMB358_RO_CLOCK_OFF;
      return out->status;
    }
    if (t->read_byte(t->ctx, Y35A_SMB358_RO_BUS_ALIAS,
                     (uint8_t)Y35A_SMB358_RO_ADDR7, y35a_smb358_ro_reg_at(i),
                     &byte) != 0) {
      out->status = Y35A_SMB358_RO_IO_ERROR;
      return out->status;
    }
    out->raw[i] = byte;
    out->reads_done = (uint8_t)(i + 1u);
  }
  out->status = y35a_smb358_ro_decode(out);
  return out->status;
}

/* ---- joining the PM8916 USBIN source used by QcomBattery v4 -------------- */

/* Field names follow y35a_pm8916_usbin_derived_t from the CLAUDE-O27 draft,
 * with FullyCharged added. */
typedef struct {
  uint8_t external_known;
  uint8_t external_connected;
  uint8_t charging_known;
  uint8_t is_charging;
  uint8_t full_known;
  uint8_t fully_charged;
} y35a_smb358_ro_flags_t;

/* pm_known / pm_connected: the PM8916 USBIN result, or 0, 0 when unverified.
 * Two known sources that disagree publish nothing.  IsCharging and
 * FullyCharged come from the SMB358 only and require external power. */
static inline void y35a_smb358_ro_merge(uint8_t pm_known, uint8_t pm_connected,
                                        const y35a_smb358_ro_state_t *s,
                                        y35a_smb358_ro_flags_t *out) {
  const int smb_ext = (s != NULL && s->external_known == 1u);
  const int pm_ext = (pm_known == 1u);
  if (out == NULL) {
    return;
  }
  out->external_known = 0u;
  out->external_connected = 0u;
  out->charging_known = 0u;
  out->is_charging = 0u;
  out->full_known = 0u;
  out->fully_charged = 0u;

  if (smb_ext && pm_ext && (s->external_connected != 0u) != (pm_connected != 0u)) {
    return;
  }
  if (smb_ext) {
    out->external_known = 1u;
    out->external_connected = s->external_connected ? 1u : 0u;
  } else if (pm_ext) {
    out->external_known = 1u;
    out->external_connected = pm_connected ? 1u : 0u;
  }
  if (smb_ext && s->charging_known == 1u) {
    out->charging_known = 1u;
    out->is_charging = (uint8_t)(s->is_charging && out->external_connected);
  }
  if (smb_ext && s->full_known == 1u) {
    out->full_known = 1u;
    out->fully_charged = (uint8_t)(s->fully_charged && out->external_connected);
  }
}

#endif /* Y35A_SMB358_RO_V144_H */
