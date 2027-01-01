// SPDX-License-Identifier: BSD-2-Clause-Patent
// Read-only SDCC2 (MSM8916 / Y35A) IOService shell core.
// Reuses only the whitelist read contract of the DTB10 spec header. No MMIO
// write, no card power switch, no card command, no data write, no IRQ ack.
// Every field below describes a claim that has not been observed on silicon:
// verified stays 0 for every path.
#ifndef QCOM_SDCC2_RO_CORE_H
#define QCOM_SDCC2_RO_CORE_H

#include "y35a_sdcc2_dtb10_ro_spec_v1.h"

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
#endif
