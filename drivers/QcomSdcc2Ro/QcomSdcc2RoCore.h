// SPDX-License-Identifier: BSD-2-Clause-Patent
// Read-only SDCC2 (MSM8916 / Y35A) IOService shell core.
// Reuses only the whitelist read contract of the DTB10 spec header. No MMIO
// write, no card power switch, no card command, no data write, no IRQ ack.
// Every field below describes a claim that has not been observed on silicon:
// verified stays 0 for every path.
#ifndef QCOM_SDCC2_RO_CORE_H
#define QCOM_SDCC2_RO_CORE_H

#include "y35a_sdcc2_dtb10_ro_spec_v1.h"

/* BSD-2-Clause: adapted from v142 y35a_sdcc2_stage3_pw_sm.h/.c.
 * Pure C11/C++17 planning only. GPIO38 is caller-sampled, active low;
 * power_request_out jointly describes 8916_l11 (VDD) / 8916_l12 (VDD_IO).
 * It is NOT a regulator, reset or clock operation. Rail ordering, voltages
 * and timing values remain UNVERIFIED. There is deliberately no I/O API.
 * Embedded here to preserve the existing four-file bundle source closure.
 */
#ifndef Y35A_SDCC2_STAGE3_COMPILED
#define Y35A_SDCC2_STAGE3_COMPILED 0
#endif
#if Y35A_SDCC2_STAGE3_COMPILED != 0 && Y35A_SDCC2_STAGE3_COMPILED != 1
#error Y35A_SDCC2_STAGE3_COMPILED_must_be_zero_or_one
#endif
#define Y35A_SDCC2_S3_CD_GPIO 38u
#define Y35A_SDCC2_S3_CD_ACTIVE_LOW 1u

enum sdcc2_s3_state {
  SDCC2_S3_ST_DEBOUNCE, SDCC2_S3_ST_ABSENT, SDCC2_S3_ST_IDLE_PRESENT,
  SDCC2_S3_ST_POWER_SETTLE, SDCC2_S3_ST_RESET_HOLD, SDCC2_S3_ST_READY,
  SDCC2_S3_ST_FAULT
};
enum sdcc2_s3_request {
  SDCC2_S3_REQ_NONE, SDCC2_S3_REQ_POWER_ON, SDCC2_S3_REQ_POWER_OFF
};
enum sdcc2_s3_card {
  SDCC2_S3_CARD_UNKNOWN = -1, SDCC2_S3_CARD_ABSENT, SDCC2_S3_CARD_PRESENT
};
enum sdcc2_s3_status {
  SDCC2_S3_OK, SDCC2_S3_REJECTED_NO_CARD, SDCC2_S3_REJECTED_BAD_STATE,
  SDCC2_S3_REJECTED_BAD_ARGUMENT, SDCC2_S3_FAULTED
};
typedef struct {
  uint32_t debounce_stable_ms, power_settle_ms, reset_hold_ms;
  unsigned active_low;
} sdcc2_s3_config;
typedef struct {
  sdcc2_s3_config config;
  int phase, card, candidate_card;
  uint32_t candidate_elapsed_ms, phase_elapsed_ms;
  int faulted;
  unsigned initialized;
} sdcc2_s3_ctx;
typedef struct {
  int state, card;
  unsigned power_request_out, reset_assert_out, clock_enable_out;
  int status;
  unsigned rejected;
} sdcc2_s3_result;

static inline void sdcc2_s3_safe_result(sdcc2_s3_result *out, int status)
{
  out->state = SDCC2_S3_ST_FAULT;
  out->card = SDCC2_S3_CARD_UNKNOWN;
  out->power_request_out = 0u;
  out->reset_assert_out = 1u;
  out->clock_enable_out = 0u;
  out->status = status;
  out->rejected = 1u;
}

static inline void sdcc2_s3_enter_fault(sdcc2_s3_ctx *ctx,
                                        sdcc2_s3_result *out)
{
  ctx->faulted = 1;
  ctx->phase = 0;
  ctx->card = ctx->candidate_card = SDCC2_S3_CARD_UNKNOWN;
  ctx->candidate_elapsed_ms = ctx->phase_elapsed_ms = 0u;
  sdcc2_s3_safe_result(out, SDCC2_S3_FAULTED);
}

/* Explicit init is the only way out of FAULT. Invalid init leaves no live
 * context, including when called on an already initialized context. */
static inline int sdcc2_s3_init(sdcc2_s3_ctx *ctx,
                                const sdcc2_s3_config *config)
{
  sdcc2_s3_config saved;
  if (ctx == NULL) return SDCC2_S3_REJECTED_BAD_ARGUMENT;
  if (config != NULL) saved = *config; /* allow &ctx->config */
  ctx->initialized = 0u;
  ctx->phase = 0;
  ctx->card = ctx->candidate_card = SDCC2_S3_CARD_UNKNOWN;
  ctx->candidate_elapsed_ms = ctx->phase_elapsed_ms = 0u;
  ctx->faulted = 0;
  if (config == NULL || saved.debounce_stable_ms == 0u ||
      saved.power_settle_ms == 0u || saved.reset_hold_ms == 0u ||
      saved.active_low > 1u) return SDCC2_S3_REJECTED_BAD_ARGUMENT;
  ctx->config = saved;
  ctx->initialized = 1u;
  return SDCC2_S3_OK;
}

static inline uint32_t sdcc2_s3_add_ms(uint32_t a, uint32_t b)
{
  return b > UINT32_MAX - a ? UINT32_MAX : a + b;
}

/* Delta belongs to the interval ending at this fresh sample. A new edge
 * starts at zero; time before its first observation is never counted.
 * A raw absent sample immediately cancels a live plan; insertion still
 * requires debounce and a separate explicit POWER_ON. Large deltas advance
 * at most one phase and never reuse settle time as reset-hold time. */
static inline int sdcc2_s3_step(sdcc2_s3_ctx *ctx, uint32_t delta_ms,
                                unsigned raw, int request,
                                sdcc2_s3_result *out)
{
  sdcc2_s3_result discarded;
  int present;
  if (out == NULL) {
    if (ctx != NULL && ctx->initialized == 1u)
      sdcc2_s3_enter_fault(ctx, &discarded);
    return SDCC2_S3_REJECTED_BAD_ARGUMENT;
  }
  sdcc2_s3_safe_result(out, SDCC2_S3_REJECTED_BAD_ARGUMENT);
  if (ctx == NULL || ctx->initialized != 1u)
    return SDCC2_S3_REJECTED_BAD_ARGUMENT;
  if (ctx->faulted || raw > 1u || request < SDCC2_S3_REQ_NONE ||
      request > SDCC2_S3_REQ_POWER_OFF || ctx->phase < 0 || ctx->phase > 3 ||
      ctx->card < -1 || ctx->card > 1 ||
      ctx->candidate_card < -1 || ctx->candidate_card > 1 ||
      (ctx->phase != 0 && ctx->card != SDCC2_S3_CARD_PRESENT) ||
      ctx->config.debounce_stable_ms == 0u ||
      ctx->config.power_settle_ms == 0u || ctx->config.reset_hold_ms == 0u ||
      ctx->config.active_low > 1u) {
    sdcc2_s3_enter_fault(ctx, out);
    return SDCC2_S3_FAULTED;
  }
  present = ctx->config.active_low ? raw == 0u : raw == 1u;
  if (!present) {
    ctx->phase = 0;
    ctx->phase_elapsed_ms = 0u;
  }
  if (present == ctx->card) {
    ctx->candidate_card = ctx->card;
    ctx->candidate_elapsed_ms = 0u;
  } else if (present != ctx->candidate_card) {
    ctx->candidate_card = present;
    ctx->candidate_elapsed_ms = 0u;
  } else {
    ctx->candidate_elapsed_ms = sdcc2_s3_add_ms(ctx->candidate_elapsed_ms, delta_ms);
    if (ctx->candidate_elapsed_ms >= ctx->config.debounce_stable_ms) {
      ctx->card = present;
      ctx->candidate_elapsed_ms = 0u;
    }
  }
  out->status = SDCC2_S3_OK;
  out->rejected = 0u;
  if (request == SDCC2_S3_REQ_POWER_OFF) {
    ctx->phase = 0;
    ctx->phase_elapsed_ms = 0u;
  } else if (request == SDCC2_S3_REQ_POWER_ON) {
    if (!present || ctx->card != SDCC2_S3_CARD_PRESENT) {
      out->status = SDCC2_S3_REJECTED_NO_CARD;
      out->rejected = 1u;
    } else if (ctx->phase != 0) {
      out->status = SDCC2_S3_REJECTED_BAD_STATE;
      out->rejected = 1u;
    } else {
      ctx->phase = 1;
      ctx->phase_elapsed_ms = 0u;
    }
  } else if (ctx->phase == 1 || ctx->phase == 2) {
    const uint32_t limit = ctx->phase == 1 ? ctx->config.power_settle_ms
                                         : ctx->config.reset_hold_ms;
    ctx->phase_elapsed_ms = sdcc2_s3_add_ms(ctx->phase_elapsed_ms, delta_ms);
    if (ctx->phase_elapsed_ms >= limit) {
      ++ctx->phase;
      ctx->phase_elapsed_ms = 0u;
    }
  }
  out->card = ctx->card;
  out->power_request_out = (unsigned)(ctx->phase != 0);
  out->reset_assert_out = (unsigned)(ctx->phase != 3);
  out->clock_enable_out = (unsigned)(ctx->phase == 3);
  out->state = ctx->phase != 0 ? SDCC2_S3_ST_POWER_SETTLE + ctx->phase - 1 :
      (ctx->card == -1 ? SDCC2_S3_ST_DEBOUNCE :
       (ctx->card == 0 ? SDCC2_S3_ST_ABSENT : SDCC2_S3_ST_IDLE_PRESENT));
  return out->status;
}

#ifdef __cplusplus
namespace qcom_sdcc2_ro {

enum { kSuccess = 0, kGateClosed = -2801, kBadArgument = -2802,
       kNotReady = -2803 };
enum { kSelectorStatus = 0, kStatusScalars = 12 };
static const char kBootArg[] = "y35a_sdcc2_ro";
static const char kDtbNode[] = "/soc/sdhci@07864000";
static const char kProvenance[] = "UNVERIFIED_ON_PD1502";

// Fixed-size, privacy-preserving result. Raw register values are kept, but
// nothing in this structure may be read as a card-presence, power or
// controller-readiness claim.
struct Summary {
  uint32_t version;
  int32_t status;
  uint32_t valid_mask;
  uint32_t reads_attempted;
  uint32_t reads_ok;
  uint32_t failed_index;
  uint32_t mmio_writes;
  uint32_t card_writes;
  uint32_t power_switches;
  uint32_t verified;
  uint32_t raw[Y35A_SDCC2_REGISTER_COUNT];
};

/* Explicit byte loops keep the kernel object free of libc imports. */
inline bool tokenEqual(const char *a, const char *b, size_t n) {
  for (size_t i = 0u; i < n; ++i)
    if (a[i] != b[i]) return false;
  return true;
}

inline void zeroBytes(void *dst, size_t n) {
  unsigned char *p = static_cast<unsigned char *>(dst);
  for (size_t i = 0u; i < n; ++i) p[i] = 0u;
}

inline void copyBytes(void *dst, const void *src, size_t n) {
  unsigned char *d = static_cast<unsigned char *>(dst);
  const unsigned char *s = static_cast<const unsigned char *>(src);
  for (size_t i = 0u; i < n; ++i) d[i] = s[i];
}

// Pure parser. Returns true only when the bounded boot-args buffer contains
// exactly one literal "y35a_sdcc2_ro=1" token. Missing, duplicate, malformed,
// non-printable or unbounded input fails closed. No strlen on caller data and
// no prefix or substring matching.
inline bool requested(const char *args, size_t capacity) {
  static const char key[] = "y35a_sdcc2_ro";
  const size_t key_len = sizeof(key) - 1u;
  size_t end = 0u, pos = 0u;
  unsigned seen = 0u;
  bool enabled = false;
  if (args == nullptr || capacity == 0u ||
      capacity > Y35A_SDCC2_BOOTARGS_MAX)
    return false;
  while (end < capacity && args[end] != '\0') {
    const unsigned char ch = static_cast<unsigned char>(args[end]);
    if (ch < 32u || ch > 126u) return false;
    ++end;
  }
  if (end == capacity) return false;
  while (pos < end) {
    size_t first, len;
    while (pos < end && args[pos] == ' ') ++pos;
    first = pos;
    while (pos < end && args[pos] != ' ') ++pos;
    len = pos - first;
    if (len >= key_len && tokenEqual(args + first, key, key_len) &&
        (len == key_len || args[first + key_len] == '=')) {
      ++seen;
      if (seen != 1u) return false;
      enabled = len == key_len + 2u && args[first + key_len] == '=' &&
                args[first + key_len + 1u] == '1';
    }
  }
  return seen == 1u && enabled;
}

// Exact gate: one literal "y35a_sdcc2_ro=1" token, nothing else. This is the
// single named decision point the device consults before any side effect.
inline bool gateOpen(const char *args, size_t capacity) {
  return requested(args, capacity);
}

struct Stage3Plan {
  sdcc2_s3_ctx ctx;
  sdcc2_s3_result result;
  bool configured;
};

inline void clearStage3Plan(Stage3Plan *plan) {
  zeroBytes(plan, sizeof(*plan));
  sdcc2_s3_safe_result(&plan->result, SDCC2_S3_REJECTED_BAD_STATE);
}

// Compile-time OFF and two exact, bounded boot tokens. A planning opt-in
// grants no permission to touch either regulator or any hardware backend.
inline bool stage3GateOpen(const char *args, size_t capacity) {
  if (Y35A_SDCC2_STAGE3_COMPILED != 1 || !requested(args, capacity))
    return false;
  static const char key[] = "y35a_sdcc2_stage3_plan";
  const size_t key_len = sizeof(key) - 1u;
  size_t pos = 0u;
  unsigned seen = 0u;
  bool enabled = false;
  while (args[pos] != '\0') {
    while (args[pos] == ' ') ++pos;
    const size_t first = pos;
    while (args[pos] != '\0' && args[pos] != ' ') ++pos;
    const size_t len = pos - first;
    if (len >= key_len && tokenEqual(args + first, key, key_len) &&
        (len == key_len || args[first + key_len] == '=')) {
      if (++seen != 1u) return false;
      enabled = len == key_len + 2u && args[first + key_len] == '=' &&
                args[first + key_len + 1u] == '1';
    }
  }
  return seen == 1u && enabled;
}

inline int configureStage3Plan(const char *args, size_t capacity,
                               const sdcc2_s3_config *cfg, Stage3Plan *plan) {
  if (plan == nullptr) return kBadArgument;
  if (plan->configured) return kNotReady; // cannot clear a live/sticky FAULT
  clearStage3Plan(plan);
  if (!stage3GateOpen(args, capacity)) return kGateClosed;
  if (cfg == nullptr || cfg->active_low != 1u ||
      sdcc2_s3_init(&plan->ctx, cfg) != SDCC2_S3_OK) return kBadArgument;
  plan->configured = true;
  (void)sdcc2_s3_step(&plan->ctx, 0u, 1u, SDCC2_S3_REQ_NONE, &plan->result);
  return kSuccess;
}

inline int advanceStage3Plan(Stage3Plan *plan, uint32_t delta_ms,
                             unsigned raw, unsigned sample_valid, int request,
                             sdcc2_s3_result *out) {
  if (out == nullptr) {
    if (plan != nullptr && plan->configured)
      sdcc2_s3_enter_fault(&plan->ctx, &plan->result);
    return kBadArgument;
  }
  sdcc2_s3_safe_result(out, SDCC2_S3_REJECTED_BAD_STATE);
  if (plan == nullptr || !plan->configured) return kNotReady;
  const int rc = sdcc2_s3_step(&plan->ctx, delta_ms,
                              sample_valid == 1u ? raw : 2u, request,
                              &plan->result);
  *out = plan->result;
  return rc;
}

inline void stopStage3Plan(Stage3Plan *plan) {
  if (plan->configured) sdcc2_s3_enter_fault(&plan->ctx, &plan->result);
}

inline void clearSummary(Summary *out) {
  zeroBytes(out, sizeof(*out));
  out->failed_index = UINT32_MAX;
}

// Build the bounded read configuration. The boot-args buffer is borrowed
// caller-owned memory valid until readSnapshot() returns; it is never retained.
inline int makeConfig(const char *args, size_t capacity,
                      unsigned dtb_identity_attested,
                      unsigned hc_access_attested,
                      y35a_sdcc2_read_fn read, void *ctx,
                      y35a_sdcc2_ro_config *out) {
  if (out == nullptr) return kBadArgument;
  zeroBytes(out, sizeof(*out));
  out->bootargs = args;
  out->bootargs_capacity = capacity;
  out->dtb_identity_attested = dtb_identity_attested;
  out->hc_access_attested = hc_access_attested;
  out->read = read;
  out->ctx = ctx;
  return kSuccess;
}

// Single bounded probe through the spec header. No callback, no write path,
// no fallback address, no retry. verified is forced to 0 on every path.
inline int readSnapshot(const y35a_sdcc2_ro_config *cfg, Summary *out) {
  y35a_sdcc2_ro_snapshot snap;
  int rc;
  if (out == nullptr) return kBadArgument;
  clearSummary(out);
  out->version = 1u;
  rc = y35a_sdcc2_probe(cfg, &snap);
  out->status = rc;
  out->valid_mask = snap.valid_mask;
  out->reads_attempted = snap.reads_attempted;
  out->reads_ok = snap.reads_ok;
  out->failed_index = snap.failed_index;
  out->mmio_writes = snap.mmio_writes;
  out->card_writes = snap.card_writes;
  out->power_switches = snap.power_switches;
  out->verified = Y35A_SDCC2_SILICON_VERIFIED;
  for (size_t i = 0u; i < Y35A_SDCC2_REGISTER_COUNT; ++i)
    out->raw[i] = snap.raw[i];
  if (rc != Y35A_SDCC2_OK) return rc;
  return kSuccess;
}

} // namespace qcom_sdcc2_ro
#endif /* __cplusplus */
#endif
