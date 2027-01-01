/*
 * y35a_batt_stage4_smb358_vmbms_real_ro_v1.h
 *
 * Stage-4 read-only hardware access layer for the two real sources the
 * production battery node depends on:
 *   - SMB358 charger/fuel-gauge-front-end, external I2C node
 *     /soc/i2c@78b8000/smb358-chg-fg@57, alias i2c4, address 0x57
 *     (provenance: y35a_pm8916_battery_ro_v1.h
 *     Y35A_PD1502_SMB358_NODE / _I2C_ADDR7 / _I2C_BUS_ALIAS, themselves
 *     dtb10-stock.dts lines 6918-6977, SHA-256
 *     4b2a7fda53ab9b4a69aa3bf9c1247feb7f767b577612914b353f076b391a8714).
 *   - VM_BMS fuel gauge, SPMI SID0 base 0x4000
 *     (Y35A_PM8916_BATTERY_VM_BMS_SID / _VM_BMS_BASE, same provenance,
 *     cross-checked against XINGCHI-K-vmbms-sid-audit-report.md which
 *     confirms SID0/0x4000/PPID 0x040 against the vendor DTS and rejects
 *     the old SID1/0x0c00 estimate).
 *
 * What this header adds, genuinely new relative to every prior stage:
 *   - The first read-only I2C register-probe callback type in the battery
 *     driver area (y35a_i2c_read_fn). Until this header, the battery node
 *     only had a single SPMI callback (y35a_spmi_read_fn /
 *     qcom_battery_driver::ReadFn) and never touched the SMB358 I2C node
 *     at all -- the four IOPMPowerSource keys this task names
 *     (ExternalConnected, IsCharging, CurrentCapacity, Voltage) therefore
 *     had no real-bus path reaching SMB358, in addition to the VM_BMS SPMI
 *     path never being bound to a real transport either.
 *   - A single-byte, caller-addressed SMB358 register read
 *     (y35a_smb358_read_register): it performs a real bus transaction
 *     through the injected callback for whatever register the caller
 *     names. It defines no internal SMB358 register map of its own: no
 *     STATUS_C/STATUS_D-style address or bit mask is asserted here,
 *     because XINGCHI-S-smb358-align-report.md and
 *     KIMITK-BN-battery-stage3-spec-report.md section 8 both record the
 *     SMB358 internal register layout, bit masks and ADC conversion as
 *     fully UNVERIFIED on this board/strap/chip revision; asserting one
 *     here would be exactly the fabrication this task forbids.
 *   - A VM_BMS identity real-read helper that reuses the EXISTING,
 *     file-verified y35a_pm8916_battery_read_identity() (TYPE/SUBTYPE at
 *     base 0x4000 SID0, y35a_pm8916_battery_ro_v1.h) and records whether a
 *     real bus transaction was reached, separately from whether it is
 *     bound at all. VM_BMS SOC/VBAT/IBAT/TEMP *data* offsets are NOT
 *     touched, re-derived, or shifted here: XINGCHI-K's own recommendation
 *     #3 is explicit that moving the old, still-unverified PM8916 data
 *     offsets onto the corrected 0x4000 base and calling the result real
 *     SOC/voltage/current/temperature is not acceptable without a separate
 *     field-semantics verification pass. This header performs no such
 *     move: y35a_pm8916_battery_read_bms() (v143: reads only the reference
 *     offsets REVISION1 0x00 and OCV_DATA0 0x6A, always fails closed with
 *     ERR_UNVERIFIED; see y35a_pm8916_battery_ro_v1.h) is the only VM_BMS
 *     reader.
 *
 * Honesty contract enforced by construction:
 *   - Y35A_BATT_S4_SMB358_SEMANTICS_VERIFIED and
 *     Y35A_BATT_S4_FIELD_SEMANTICS_VERIFIED are compile-time 0. Every
 *     decode function in this header consults them and returns the
 *     explicit "unknown" state while they are 0 -- they are not consulted
 *     anywhere else and nothing in this file flips them.
 *   - "real_bus_reached" is tracked independently of "decoded value known":
 *     a true real_bus_reached with semantics_verified == 0 means a genuine
 *     transaction completed and a byte was captured, but what the byte
 *     means is still not decoded into ExternalConnected / IsCharging /
 *     CurrentCapacity / Voltage. It is never silently promoted to a
 *     decoded 50% / false value, and a byte is never invented when the
 *     callback is absent or fails (real_bus_reached stays false, raw
 *     fields stay zeroed, `ok` stays 0).
 *   - This header defines no write callback type, no register-write
 *     function, and no MMIO accessor. grep for mmio|volatile|writel|
 *     reg_write finds nothing referencing a charging register in this
 *     file (see AWS-V-real-battery-patch-report.md section 7).
 *
 * Pure header, C11 / C++17 compatible, no STL, no dynamic allocation, no
 * globals with internal state (all state lives in caller-owned structs).
 */
#ifndef Y35A_BATT_STAGE4_SMB358_VMBMS_REAL_RO_V1_H
#define Y35A_BATT_STAGE4_SMB358_VMBMS_REAL_RO_V1_H

#include <stddef.h>
#include <stdint.h>

#include "y35a_spmi_pm8916_status_ro_v1.h"
#include "y35a_pm8916_battery_ro_v1.h"

#ifdef __cplusplus
extern "C" {
#endif

/* Strictly read-only single-byte I2C register read callback. Implementations
 * MUST NOT perform any write beyond the register-pointer handshake an I2C
 * register *read* transaction itself requires, and MUST NOT write any
 * SMB358 configuration, charging-enable, or control register. Return 0 on
 * success, any nonzero value on failure. There is deliberately no
 * corresponding write callback type in this file. */
typedef int (*y35a_i2c_read_fn)(void *ctx, uint8_t bus, uint8_t addr7,
                                 uint8_t reg, uint8_t *out_byte);

enum {
  /* Never flipped by this file. The single gate every SMB358 byte decode
   * in this header consults; see the file banner. */
  Y35A_BATT_S4_SMB358_SEMANTICS_VERIFIED = 0,
  /* Never flipped by this file. Gates any future VM_BMS data-field decode
   * that might be added once XINGCHI-K's field-semantics verification
   * closes; this header adds no such decode itself. */
  Y35A_BATT_S4_FIELD_SEMANTICS_VERIFIED = 0
};

static inline int y35a_batt_s4_smb358_semantics_verified(void) {
  return (int)Y35A_BATT_S4_SMB358_SEMANTICS_VERIFIED;
}
static inline int y35a_batt_s4_field_semantics_verified(void) {
  return (int)Y35A_BATT_S4_FIELD_SEMANTICS_VERIFIED;
}

/* One raw SMB358 register byte, captured from a real transaction or not
 * captured at all. `ok` is 1 only when the callback returned 0; `reg` and
 * `value` stay 0 on any failure or when no callback was ever invoked. */
typedef struct {
  uint8_t reg;
  uint8_t value;
  int ok;
} y35a_smb358_raw_byte_t;

static inline void y35a_smb358_raw_byte_clear(y35a_smb358_raw_byte_t *out) {
  out->reg = 0;
  out->value = 0;
  out->ok = 0;
}

/* Reads one SMB358 register via the injected callback only, at the
 * file-verified node address (i2c4, 0x57). Returns 0 and out->ok = 1 only
 * when the callback itself returned 0; returns -1 on a NULL argument or a
 * nonzero callback return, leaving out cleared. Never invents a value. */
static inline int y35a_smb358_read_register(y35a_i2c_read_fn read_fn,
                                            void *ctx, uint8_t reg,
                                            y35a_smb358_raw_byte_t *out) {
  if (out == NULL) {
    return -1;
  }
  y35a_smb358_raw_byte_clear(out);
  if (read_fn == NULL) {
    return -1;
  }
  uint8_t value = 0;
  int err = read_fn(ctx, Y35A_PD1502_SMB358_I2C_BUS_ALIAS,
                    Y35A_PD1502_SMB358_I2C_ADDR7, reg, &value);
  if (err != 0) {
    return -1;
  }
  out->reg = reg;
  out->value = value;
  out->ok = 1;
  return 0;
}

/* The explicit "unknown" decode: regardless of the raw byte captured, this
 * header asserts no SMB358 bit meaning while the semantics gate is closed
 * (always, in this file). `byte_captured` tells the caller whether a real
 * transaction ever reached the chip, independent of `known` -- a caller
 * must never read `known` as a proxy for `byte_captured`. */
typedef struct {
  int known;           /* 1 only if Y35A_BATT_S4_SMB358_SEMANTICS_VERIFIED */
  int byte_captured;    /* 1 iff the underlying raw read's ok == 1 */
  uint8_t raw_value;    /* the captured byte, 0 if not captured */
} y35a_smb358_decoded_bit_t;

static inline y35a_smb358_decoded_bit_t y35a_smb358_decode_known(
    const y35a_smb358_raw_byte_t *raw) {
  y35a_smb358_decoded_bit_t d;
  d.known = 0;
  d.byte_captured = (raw != NULL && raw->ok != 0) ? 1 : 0;
  d.raw_value = d.byte_captured ? raw->value : 0;
  if (Y35A_BATT_S4_SMB358_SEMANTICS_VERIFIED) {
    /* Unreachable with today's compile-time gate; kept so a future,
     * reviewed flip of the gate has a defined place to add the real
     * decode instead of leaving `known` permanently 0 by omission. */
    d.known = d.byte_captured;
  }
  return d;
}

/* VM_BMS identity real-read: thin, honest wrapper over the existing,
 * file-verified y35a_pm8916_battery_read_identity() at SID0/0x4000. Adds
 * only the real_bus_reached distinction this task asks for; defines no new
 * address, offset, or data-field decode. */
typedef struct {
  y35a_pm8916_battery_identity_t identity;
  int real_bus_reached; /* 1 iff the callback was invoked and returned 0 for
                          * every byte the identity probe reads */
} y35a_vmbms_real_identity_t;

static inline int y35a_vmbms_read_real_identity(
    y35a_spmi_read_fn read_fn, void *ctx,
    y35a_vmbms_real_identity_t *out) {
  if (out == NULL) {
    return -1;
  }
  y35a_pm8916_battery_identity_clear(&out->identity, 0);
  out->real_bus_reached = 0;
  if (read_fn == NULL) {
    y35a_pm8916_battery_identity_clear(&out->identity,
                                       Y35A_PM8916_BATTERY_ERR_UNVERIFIED);
    return -1;
  }
  int err = y35a_pm8916_battery_read_identity(
      read_fn, ctx, Y35A_PM8916_BATTERY_VM_BMS_SID,
      Y35A_PM8916_BATTERY_VM_BMS_BASE, &out->identity);
  out->real_bus_reached = (err == 0) ? 1 : 0;
  return err;
}

/* One combined, per-sample diagnostic snapshot: what stage4 actually
 * reached on the real buses this sample, kept separate from whatever the
 * IOPMPowerSource publish path decides to publish. Never written into by
 * anything that fabricates a byte. */
typedef struct {
  y35a_smb358_raw_byte_t smb358_probe[4];
  unsigned smb358_probe_count; /* 0..4, how many of the slots above are set */
  y35a_vmbms_real_identity_t vmbms_identity;
} y35a_batt_stage4_snapshot_t;

static inline void y35a_batt_stage4_snapshot_clear(
    y35a_batt_stage4_snapshot_t *out) {
  unsigned i;
  for (i = 0; i < 4u; i++) {
    y35a_smb358_raw_byte_clear(&out->smb358_probe[i]);
  }
  out->smb358_probe_count = 0;
  y35a_pm8916_battery_identity_clear(&out->vmbms_identity.identity, 0);
  out->vmbms_identity.real_bus_reached = 0;
}

/* Captures one best-effort diagnostic snapshot: up to `reg_count` SMB358
 * register probes (each independent; one failing does not stop the rest)
 * and one VM_BMS identity probe. Never returns an error for a missing
 * callback -- a NULL callback simply leaves its half of the snapshot at
 * the cleared, not-reached state, exactly like any other real-read
 * failure. Returns the number of SMB358 registers it obtained a real byte
 * for (0..min(reg_count,4)); the VM_BMS identity result is read from
 * out->vmbms_identity.real_bus_reached. */
static inline unsigned y35a_batt_stage4_capture(
    y35a_i2c_read_fn smb358_fn, void *smb358_ctx,
    const uint8_t *smb358_regs, unsigned reg_count,
    y35a_spmi_read_fn vmbms_fn, void *vmbms_ctx,
    y35a_batt_stage4_snapshot_t *out) {
  unsigned i;
  unsigned n;
  unsigned got = 0;
  if (out == NULL) {
    return 0;
  }
  y35a_batt_stage4_snapshot_clear(out);
  n = (smb358_regs == NULL) ? 0u : reg_count;
  if (n > 4u) {
    n = 4u;
  }
  for (i = 0; i < n; i++) {
    if (y35a_smb358_read_register(smb358_fn, smb358_ctx, smb358_regs[i],
                                  &out->smb358_probe[i]) == 0) {
      got++;
    }
  }
  out->smb358_probe_count = n;
  (void)y35a_vmbms_read_real_identity(vmbms_fn, vmbms_ctx,
                                      &out->vmbms_identity);
  return got;
}

#ifdef __cplusplus
} /* extern "C" */
#endif

#endif /* Y35A_BATT_STAGE4_SMB358_VMBMS_REAL_RO_V1_H */
