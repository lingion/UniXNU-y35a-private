/*
 * y35a_smb358_status_ro_v144.h
 *
 * Read-only, default-off, fail-closed decode of the SMB358 charger status
 * registers for the PD1502 (vivo Y35A) battery node.
 *
 * Evidence boundary, as of 2027-01-01:
 *   - External I2C node: bus alias 4, 7-bit address 0x57. Verified at the
 *     DTB10 text level only (y35a_pm8916_battery_ro_v1.h). No transport
 *     read has been observed on the PD1502.
 *   - STATUS_C_REG 0x3D and STATUS_D_REG 0x3E, with their bit masks, are
 *     copied from Samsung SM-G360T1 drivers/power/smb358-charger.c (lines
 *     64-65 and 151-164). That is a different board with the same chip
 *     family. These values are UNVERIFIED on the PD1502.
 *   - No other SMB358 register (0x38..0x3C, 0x3F and the rest) is defined
 *     here. No bit meaning is asserted beyond the candidate masks below.
 *
 * Honesty contract:
 *   - Y35A_SMB358_STATUS_RO_ENABLE defaults to 0. While it is 0, the decode
 *     never calls the read callback and never writes any output other than
 *     the cleared state.
 *   - Even when enabled, the gate opens only when the caller supplies
 *     evidence flags set to 1. The evidence struct is zero-initialised and
 *     nothing in this header sets it.
 *   - Each output value carries its own verified flag. A value whose flag
 *     is 0 is published as the safe zero/UNKNOWN state, never as a guess.
 *   - Only two single-byte reads are ever issued (0x3D and 0x3E). There is
 *     no write callback, no register-write function and no MMIO accessor.
 *
 * Pure header, C11 / C++17 compatible, no dynamic allocation, no globals
 * with internal state. Symbols use the y35a_smb358_status_ro_ and
 * Y35A_SMB358_STATUS_RO_ prefixes to avoid collisions with other drivers headers.
 */
#ifndef Y35A_SMB358_STATUS_RO_V144_H
#define Y35A_SMB358_STATUS_RO_V144_H

#include <stddef.h>
#include <stddef.h>
#include <stdint.h>

#ifndef Y35A_SMB358_STATUS_RO_ENABLE
#define Y35A_SMB358_STATUS_RO_ENABLE 0
#endif

#define Y35A_SMB358_STATUS_RO_I2C_BUS_ALIAS 4u
#define Y35A_SMB358_STATUS_RO_I2C_ADDR7 0x57u

#define Y35A_SMB358_STATUS_RO_STATUS_C_REG 0x3Du
#define Y35A_SMB358_STATUS_RO_STATUS_D_REG 0x3Eu

#define Y35A_SMB358_STATUS_RO_C_CHARGING_MASK 0x06u
#define Y35A_SMB358_STATUS_RO_C_HOLD_OFF_BIT 0x08u
#define Y35A_SMB358_STATUS_RO_D_PORT_MASK 0x0Fu
#define Y35A_SMB358_STATUS_RO_D_PORT_SDP 0x04u
#define Y35A_SMB358_STATUS_RO_D_PORT_DCP 0x02u
#define Y35A_SMB358_STATUS_RO_D_PORT_CDP 0x01u

#ifdef __cplusplus
extern "C" {
#endif

typedef int (*y35a_smb358_status_ro_read_fn)(void *ctx, uint8_t reg,
                                             uint8_t *out_byte);

typedef struct {
  int i2c_transport_verified;
  int smb358_fields_verified;
  int charge_source_verified;
} y35a_smb358_status_ro_evidence_t;

typedef enum {
  Y35A_SMB358_STATUS_RO_CHRG_UNKNOWN = 0,
  Y35A_SMB358_STATUS_RO_CHRG_SDP = 1,
  Y35A_SMB358_STATUS_RO_CHRG_DCP = 2,
  Y35A_SMB358_STATUS_RO_CHRG_CDP = 3,
  Y35A_SMB358_STATUS_RO_CHRG_OTHER = 4
} y35a_smb358_status_ro_chrg_type_t;

typedef struct {
  int external_connected;
  int external_connected_verified;
  int is_charging;
  int is_charging_verified;
  y35a_smb358_status_ro_chrg_type_t chrg_type;
  int chrg_type_verified;
  int read_complete;
} y35a_smb358_status_ro_t;

static inline void y35a_smb358_status_ro_clear(y35a_smb358_status_ro_t *out) {
  if (out == NULL) {
    return;
  }
  out->external_connected = 0;
  out->external_connected_verified = 0;
  out->is_charging = 0;
  out->is_charging_verified = 0;
  out->chrg_type = Y35A_SMB358_STATUS_RO_CHRG_UNKNOWN;
  out->chrg_type_verified = 0;
  out->read_complete = 0;
}

static inline void y35a_smb358_status_ro_evidence_clear(
    y35a_smb358_status_ro_evidence_t *evidence) {
  if (evidence == NULL) {
    return;
  }
  evidence->i2c_transport_verified = 0;
  evidence->smb358_fields_verified = 0;
  evidence->charge_source_verified = 0;
}

static inline int y35a_smb358_status_ro_gate_open(
    const y35a_smb358_status_ro_evidence_t *evidence) {
  if (Y35A_SMB358_STATUS_RO_ENABLE == 0) {
    return 0;
  }
  if (evidence == NULL) {
    return 0;
  }
  return (evidence->i2c_transport_verified == 1 &&
          evidence->smb358_fields_verified == 1)
             ? 1
             : 0;
}

static inline y35a_smb358_status_ro_chrg_type_t
y35a_smb358_status_ro_map_port(uint8_t status_d) {
  uint8_t port = (uint8_t)(status_d & Y35A_SMB358_STATUS_RO_D_PORT_MASK);
  if (port == 0u) {
    return Y35A_SMB358_STATUS_RO_CHRG_UNKNOWN;
  }
  if (port == Y35A_SMB358_STATUS_RO_D_PORT_SDP) {
    return Y35A_SMB358_STATUS_RO_CHRG_SDP;
  }
  if (port == Y35A_SMB358_STATUS_RO_D_PORT_DCP) {
    return Y35A_SMB358_STATUS_RO_CHRG_DCP;
  }
  if (port == Y35A_SMB358_STATUS_RO_D_PORT_CDP) {
    return Y35A_SMB358_STATUS_RO_CHRG_CDP;
  }
  return Y35A_SMB358_STATUS_RO_CHRG_OTHER;
}

static inline int y35a_smb358_status_ro_decode(
    const y35a_smb358_status_ro_evidence_t *evidence,
    y35a_smb358_status_ro_read_fn read_fn, void *ctx,
    y35a_smb358_status_ro_t *out) {
  uint8_t status_c = 0u;
  uint8_t status_d = 0u;
  int charging = 0;
  int source_present = 0;

  if (out == NULL) {
    return 0;
  }
  y35a_smb358_status_ro_clear(out);
  if (y35a_smb358_status_ro_gate_open(evidence) == 0) {
    return 0;
  }
  if (read_fn == NULL) {
    return 0;
  }
  if (read_fn(ctx, Y35A_SMB358_STATUS_RO_STATUS_C_REG, &status_c) != 0) {
    return 0;
  }
  if (read_fn(ctx, Y35A_SMB358_STATUS_RO_STATUS_D_REG, &status_d) != 0) {
    return 0;
  }
  out->read_complete = 1;

  if (evidence->smb358_fields_verified == 1) {
    charging = ((status_c & Y35A_SMB358_STATUS_RO_C_CHARGING_MASK) != 0u &&
                (status_c & Y35A_SMB358_STATUS_RO_C_HOLD_OFF_BIT) == 0u)
                   ? 1
                   : 0;
    out->is_charging = charging;
    out->is_charging_verified = 1;
  }

  if (evidence->charge_source_verified == 1) {
    out->chrg_type = y35a_smb358_status_ro_map_port(status_d);
    source_present = (out->chrg_type != Y35A_SMB358_STATUS_RO_CHRG_UNKNOWN)
                         ? 1
                         : 0;
    out->external_connected = source_present;
    out->external_connected_verified = 1;
    out->chrg_type_verified = 1;
  }
  return 1;
}

#ifdef __cplusplus
}
#endif

#endif
