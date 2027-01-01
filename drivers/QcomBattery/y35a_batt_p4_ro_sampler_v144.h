/*
 * y35a_batt_p4_ro_sampler_v144.h
 *
 * Read-only, default-off, fail-closed sampler contract for the PD1502
 * (vivo Y35A) real-battery prerequisites (v144 phase P4).
 *
 * Covered hardware (file declarations only, never observed on PD1502):
 *   - SMB358 charger/fuel-gauge front end on i2c4 (QUP4, base 0x78b8000),
 *     7-bit address 0x57, read-only status bytes 0x3D and 0x3E.
 *   - PM8916 VADC: chan@6 (VBAT_SNS, absolute, pre-div 1) and
 *     chan@31 (batt_id, ratiometric, 1800 mV reference).
 *
 * Hard exclusions enforced by this header:
 *   - The SMB358 configuration area 0x00..0x09 is rejected before any
 *     callback runs, on every code path, gate open or closed.
 *   - Only 0x3D and 0x3E may be read. Every other SMB358 register is
 *     rejected, including 0x3F whose bit meaning is unproven.
 *   - GPIO62 is the SMB358 interrupt line (TLMM GPIO62, IRQ 0x3e,
 *     active low, bias pull-up). It is never an output enable. The header
 *     has no GPIO output path and rejects any such request.
 *   - There is no write callback, no register-write function and no MMIO
 *     accessor. The only callbacks are read-only.
 *
 * Honesty contract:
 *   - Y35A_BATT_P4_RO_SAMPLER_ENABLE defaults to 0. While it is 0, no
 *     callback is ever called and every entry point fails closed.
 *   - When the gate is open, the caller must still supply an evidence
 *     struct whose four flags are all exactly 1. Nothing in this header
 *     sets those flags.
 *   - Every value carries its own validity flag. A value without a flag
 *     is published as zero, never as a guess.
 *   - Every sample is tagged UNVERIFIED_ON_PD1502. The publish guard
 *     always refuses to promote a sample to a verified reading.
 *
 * Pure header: C11 and C++17, no allocation, no mutable globals, only
 * <stddef.h> and <stdint.h>.
 *
 * Error codes occupy the independent negative segment -4100..-4109 and
 * collide with no existing battery header (checked against the prep tree
 * and the package worktree on 2027-01-01).
 */
#ifndef Y35A_BATT_P4_RO_SAMPLER_V144_H
#define Y35A_BATT_P4_RO_SAMPLER_V144_H

#include <stddef.h>
#include <stdint.h>

/* Compile-time gate. Default closed. */
#ifndef Y35A_BATT_P4_RO_SAMPLER_ENABLE
#define Y35A_BATT_P4_RO_SAMPLER_ENABLE 0
#endif

/* Independent negative error segment. */
#define Y35A_BATT_P4_RO_ERR_GATED (-4100)
#define Y35A_BATT_P4_RO_ERR_BAD_ARGUMENT (-4101)
#define Y35A_BATT_P4_RO_ERR_NO_DEVICE_EVIDENCE (-4102)
#define Y35A_BATT_P4_RO_ERR_SMB358_CONFIG_REG (-4103)
#define Y35A_BATT_P4_RO_ERR_SMB358_REG_NOT_ALLOWED (-4104)
#define Y35A_BATT_P4_RO_ERR_GPIO_OUTPUT_FORBIDDEN (-4105)
#define Y35A_BATT_P4_RO_ERR_I2C_READ_FAILED (-4106)
#define Y35A_BATT_P4_RO_ERR_VADC_READ_FAILED (-4107)
#define Y35A_BATT_P4_RO_ERR_RAW_OUT_OF_RANGE (-4108)
#define Y35A_BATT_P4_RO_ERR_UNVERIFIED_ON_PD1502 (-4109)

/* SMB358 transport identity (DTB10 declaration; not runtime-verified). */
#define Y35A_BATT_P4_RO_I2C_BUS_ALIAS 4u
#define Y35A_BATT_P4_RO_I2C_QUP4_BASE 0x78b8000u
#define Y35A_BATT_P4_RO_SMB358_ADDR7 0x57u

/* SMB358 status bytes (reference driver; UNVERIFIED on PD1502). */
#define Y35A_BATT_P4_RO_SMB358_STATUS_C_REG 0x3Du
#define Y35A_BATT_P4_RO_SMB358_STATUS_D_REG 0x3Eu

/* SMB358 configuration area, write path, never readable here. */
#define Y35A_BATT_P4_RO_SMB358_CONFIG_REG_MAX 0x09u

/* GPIO62 is the SMB358 interrupt input, never an output enable. */
#define Y35A_BATT_P4_RO_GPIO62 62u
#define Y35A_BATT_P4_RO_GPIO62_IRQ 0x3eu

/* PM8916 VADC channels. */
#define Y35A_BATT_P4_RO_VADC_CHAN_VBAT_SNS 6u
#define Y35A_BATT_P4_RO_VADC_CHAN_BATT_ID 31u
#define Y35A_BATT_P4_RO_VADC_BITS 15u
#define Y35A_BATT_P4_RO_VADC_CODE_MAX 32767u
#define Y35A_BATT_P4_RO_VADC_VREF_MV 1800u

/* Conversion constants. */
#define Y35A_BATT_P4_RO_VBAT_MUL_FACTOR 3u
#define Y35A_BATT_P4_RO_VBAT_CODE_NUM 97656u
#define Y35A_BATT_P4_RO_VBAT_CODE_DEN 1000u

#define Y35A_BATT_P4_RO_VERIFICATION_TAG "UNVERIFIED_ON_PD1502"

#ifdef __cplusplus
extern "C" {
#endif

/* Read-only callbacks. No write variant exists in this contract. */
typedef int (*y35a_batt_p4_ro_i2c_read_fn)(void *ctx, uint8_t bus_alias,
                                           uint8_t addr7, uint8_t reg,
                                           uint8_t *out_byte);
typedef int (*y35a_batt_p4_ro_vadc_read_fn)(void *ctx, uint8_t chan,
                                            uint16_t *out_code);

typedef enum {
  Y35A_BATT_P4_RO_VERIFY_UNVERIFIED_ON_PD1502 = 0
} y35a_batt_p4_ro_verification_t;

typedef struct {
  int i2c_transport_verified;
  int smb358_fields_verified;
  int vadc_transport_verified;
  int vadc_fields_verified;
} y35a_batt_p4_ro_evidence_t;

typedef struct {
  int gate_open;
  int smb358_status_c_valid;
  uint8_t smb358_status_c;
  int smb358_status_d_valid;
  uint8_t smb358_status_d;
  int vbat_valid;
  uint16_t vbat_raw;
  uint32_t vbat_uv;
  int batt_id_valid;
  uint16_t batt_id_raw;
  uint32_t batt_id_mv;
  y35a_batt_p4_ro_verification_t verification;
  int unverified_on_pd1502;
  int i2c_reads;
  int vadc_reads;
} y35a_batt_p4_ro_sample_t;

static inline void y35a_batt_p4_ro_evidence_clear(
    y35a_batt_p4_ro_evidence_t *evidence) {
  if (evidence == NULL) {
    return;
  }
  evidence->i2c_transport_verified = 0;
  evidence->smb358_fields_verified = 0;
  evidence->vadc_transport_verified = 0;
  evidence->vadc_fields_verified = 0;
}

static inline void y35a_batt_p4_ro_sample_clear(
    y35a_batt_p4_ro_sample_t *out) {
  if (out == NULL) {
    return;
  }
  out->gate_open = 0;
  out->smb358_status_c_valid = 0;
  out->smb358_status_c = 0u;
  out->smb358_status_d_valid = 0;
  out->smb358_status_d = 0u;
  out->vbat_valid = 0;
  out->vbat_raw = 0u;
  out->vbat_uv = 0u;
  out->batt_id_valid = 0;
  out->batt_id_raw = 0u;
  out->batt_id_mv = 0u;
  out->verification = Y35A_BATT_P4_RO_VERIFY_UNVERIFIED_ON_PD1502;
  out->unverified_on_pd1502 = 1;
  out->i2c_reads = 0;
  out->vadc_reads = 0;
}

/* 1 only when the compile gate is 1 and every evidence flag is exactly 1. */
static inline int y35a_batt_p4_ro_gate_open(
    const y35a_batt_p4_ro_evidence_t *evidence) {
  if (Y35A_BATT_P4_RO_SAMPLER_ENABLE == 0) {
    return 0;
  }
  if (evidence == NULL) {
    return 0;
  }
  return (evidence->i2c_transport_verified == 1 &&
          evidence->smb358_fields_verified == 1 &&
          evidence->vadc_transport_verified == 1 &&
          evidence->vadc_fields_verified == 1)
             ? 1
             : 0;
}

/* 1 when reg is inside the SMB358 configuration area 0x00..0x09. */
static inline int y35a_batt_p4_ro_smb358_reg_is_config(uint8_t reg) {
  return ((unsigned)reg <= (unsigned)Y35A_BATT_P4_RO_SMB358_CONFIG_REG_MAX)
             ? 1
             : 0;
}

/* 1 only for the two read-only status bytes 0x3D and 0x3E. */
static inline int y35a_batt_p4_ro_smb358_reg_readable(uint8_t reg) {
  return (reg == Y35A_BATT_P4_RO_SMB358_STATUS_C_REG ||
          reg == Y35A_BATT_P4_RO_SMB358_STATUS_D_REG)
             ? 1
             : 0;
}

/* GPIO62 is an interrupt input. It is never an output enable. */
static inline int y35a_batt_p4_ro_gpio62_output_enable(void) { return 0; }

/* Any GPIO output request is rejected. There is no output path here. */
static inline int y35a_batt_p4_ro_guard_gpio_output(uint8_t gpio) {
  (void)gpio;
  return Y35A_BATT_P4_RO_ERR_GPIO_OUTPUT_FORBIDDEN;
}

static inline const char *y35a_batt_p4_ro_verification_tag(void) {
  return Y35A_BATT_P4_RO_VERIFICATION_TAG;
}

/* VBAT_SNS: uv = 3 * floor(raw * 97656 / 1000), raw is a 15-bit code. */
static inline int y35a_batt_p4_ro_vbat_sns_code_to_uv(uint16_t raw,
                                                      uint32_t *out_uv) {
  uint64_t scaled;
  if (out_uv == NULL) {
    return Y35A_BATT_P4_RO_ERR_BAD_ARGUMENT;
  }
  *out_uv = 0u;
  if ((uint32_t)raw > Y35A_BATT_P4_RO_VADC_CODE_MAX) {
    return Y35A_BATT_P4_RO_ERR_RAW_OUT_OF_RANGE;
  }
  scaled = (uint64_t)raw * (uint64_t)Y35A_BATT_P4_RO_VBAT_CODE_NUM;
  scaled = scaled / (uint64_t)Y35A_BATT_P4_RO_VBAT_CODE_DEN;
  scaled = scaled * (uint64_t)Y35A_BATT_P4_RO_VBAT_MUL_FACTOR;
  *out_uv = (uint32_t)scaled;
  return 0;
}

/* batt_id: mv = floor(code * 1800 / 32767), code is a 15-bit code. */
static inline int y35a_batt_p4_ro_batt_id_code_to_mv(uint16_t code,
                                                     uint32_t *out_mv) {
  uint64_t scaled;
  if (out_mv == NULL) {
    return Y35A_BATT_P4_RO_ERR_BAD_ARGUMENT;
  }
  *out_mv = 0u;
  if ((uint32_t)code > Y35A_BATT_P4_RO_VADC_CODE_MAX) {
    return Y35A_BATT_P4_RO_ERR_RAW_OUT_OF_RANGE;
  }
  scaled = (uint64_t)code * (uint64_t)Y35A_BATT_P4_RO_VADC_VREF_MV;
  scaled = scaled / (uint64_t)Y35A_BATT_P4_RO_VADC_CODE_MAX;
  *out_mv = (uint32_t)scaled;
  return 0;
}

/*
 * Single SMB358 register read. Policy checks run before the gate so a
 * forbidden address is rejected even while the sampler is enabled.
 */
static inline int y35a_batt_p4_ro_smb358_read_reg(
    const y35a_batt_p4_ro_evidence_t *evidence,
    y35a_batt_p4_ro_i2c_read_fn read_fn, void *ctx, uint8_t reg,
    uint8_t *out_byte) {
  int rc;
  if (out_byte == NULL) {
    return Y35A_BATT_P4_RO_ERR_BAD_ARGUMENT;
  }
  *out_byte = 0u;
  if (y35a_batt_p4_ro_smb358_reg_is_config(reg) != 0) {
    return Y35A_BATT_P4_RO_ERR_SMB358_CONFIG_REG;
  }
  if (y35a_batt_p4_ro_smb358_reg_readable(reg) == 0) {
    return Y35A_BATT_P4_RO_ERR_SMB358_REG_NOT_ALLOWED;
  }
  if (Y35A_BATT_P4_RO_SAMPLER_ENABLE == 0) {
    return Y35A_BATT_P4_RO_ERR_GATED;
  }
  if (y35a_batt_p4_ro_gate_open(evidence) == 0) {
    return Y35A_BATT_P4_RO_ERR_NO_DEVICE_EVIDENCE;
  }
  if (read_fn == NULL) {
    return Y35A_BATT_P4_RO_ERR_BAD_ARGUMENT;
  }
  rc = read_fn(ctx, Y35A_BATT_P4_RO_I2C_BUS_ALIAS,
               Y35A_BATT_P4_RO_SMB358_ADDR7, reg, out_byte);
  if (rc != 0) {
    *out_byte = 0u;
    return Y35A_BATT_P4_RO_ERR_I2C_READ_FAILED;
  }
  return 0;
}

/* Single PM8916 VADC channel read, limited to chan@6 and chan@31. */
static inline int y35a_batt_p4_ro_vadc_read_code(
    const y35a_batt_p4_ro_evidence_t *evidence,
    y35a_batt_p4_ro_vadc_read_fn read_fn, void *ctx, uint8_t chan,
    uint16_t *out_code) {
  int rc;
  if (out_code == NULL) {
    return Y35A_BATT_P4_RO_ERR_BAD_ARGUMENT;
  }
  *out_code = 0u;
  if (chan != Y35A_BATT_P4_RO_VADC_CHAN_VBAT_SNS &&
      chan != Y35A_BATT_P4_RO_VADC_CHAN_BATT_ID) {
    return Y35A_BATT_P4_RO_ERR_BAD_ARGUMENT;
  }
  if (Y35A_BATT_P4_RO_SAMPLER_ENABLE == 0) {
    return Y35A_BATT_P4_RO_ERR_GATED;
  }
  if (y35a_batt_p4_ro_gate_open(evidence) == 0) {
    return Y35A_BATT_P4_RO_ERR_NO_DEVICE_EVIDENCE;
  }
  if (read_fn == NULL) {
    return Y35A_BATT_P4_RO_ERR_BAD_ARGUMENT;
  }
  rc = read_fn(ctx, chan, out_code);
  if (rc != 0) {
    *out_code = 0u;
    return Y35A_BATT_P4_RO_ERR_VADC_READ_FAILED;
  }
  return 0;
}

/*
 * Full read-only sample: 0x3D, 0x3E, chan@6, chan@31, in that order.
 * Stops at the first failure and returns its error code; values read
 * before the failure keep their validity flags, everything after stays
 * cleared. A success returns 0 and still tags the sample
 * UNVERIFIED_ON_PD1502.
 */
static inline int y35a_batt_p4_ro_sample(
    const y35a_batt_p4_ro_evidence_t *evidence,
    y35a_batt_p4_ro_i2c_read_fn i2c_read_fn, void *i2c_ctx,
    y35a_batt_p4_ro_vadc_read_fn vadc_read_fn, void *vadc_ctx,
    y35a_batt_p4_ro_sample_t *out) {
  int rc;
  uint8_t status_c = 0u;
  uint8_t status_d = 0u;
  uint16_t raw = 0u;
  uint32_t uv = 0u;
  uint32_t mv = 0u;

  if (out == NULL) {
    return Y35A_BATT_P4_RO_ERR_BAD_ARGUMENT;
  }
  y35a_batt_p4_ro_sample_clear(out);
  if (Y35A_BATT_P4_RO_SAMPLER_ENABLE == 0) {
    return Y35A_BATT_P4_RO_ERR_GATED;
  }
  if (y35a_batt_p4_ro_gate_open(evidence) == 0) {
    return Y35A_BATT_P4_RO_ERR_NO_DEVICE_EVIDENCE;
  }
  if (i2c_read_fn == NULL || vadc_read_fn == NULL) {
    return Y35A_BATT_P4_RO_ERR_BAD_ARGUMENT;
  }
  out->gate_open = 1;

  rc = y35a_batt_p4_ro_smb358_read_reg(evidence, i2c_read_fn, i2c_ctx,
                                       Y35A_BATT_P4_RO_SMB358_STATUS_C_REG,
                                       &status_c);
  out->i2c_reads++;
  if (rc != 0) {
    return rc;
  }
  out->smb358_status_c = status_c;
  out->smb358_status_c_valid = 1;

  rc = y35a_batt_p4_ro_smb358_read_reg(evidence, i2c_read_fn, i2c_ctx,
                                       Y35A_BATT_P4_RO_SMB358_STATUS_D_REG,
                                       &status_d);
  out->i2c_reads++;
  if (rc != 0) {
    return rc;
  }
  out->smb358_status_d = status_d;
  out->smb358_status_d_valid = 1;

  rc = y35a_batt_p4_ro_vadc_read_code(evidence, vadc_read_fn, vadc_ctx,
                                      Y35A_BATT_P4_RO_VADC_CHAN_VBAT_SNS,
                                      &raw);
  out->vadc_reads++;
  if (rc != 0) {
    return rc;
  }
  rc = y35a_batt_p4_ro_vbat_sns_code_to_uv(raw, &uv);
  if (rc != 0) {
    return rc;
  }
  out->vbat_raw = raw;
  out->vbat_uv = uv;
  out->vbat_valid = 1;

  rc = y35a_batt_p4_ro_vadc_read_code(evidence, vadc_read_fn, vadc_ctx,
                                      Y35A_BATT_P4_RO_VADC_CHAN_BATT_ID,
                                      &raw);
  out->vadc_reads++;
  if (rc != 0) {
    return rc;
  }
  rc = y35a_batt_p4_ro_batt_id_code_to_mv(raw, &mv);
  if (rc != 0) {
    return rc;
  }
  out->batt_id_raw = raw;
  out->batt_id_mv = mv;
  out->batt_id_valid = 1;
  return 0;
}

/*
 * Publish guard: no sample produced by this header has been observed on
 * PD1502, so it must never be promoted to a verified published value.
 * Returns Y35A_BATT_P4_RO_ERR_UNVERIFIED_ON_PD1502 unconditionally.
 */
static inline int y35a_batt_p4_ro_sample_publishable(
    const y35a_batt_p4_ro_sample_t *sample) {
  (void)sample;
  return Y35A_BATT_P4_RO_ERR_UNVERIFIED_ON_PD1502;
}

#ifdef __cplusplus
}
#endif

#endif
