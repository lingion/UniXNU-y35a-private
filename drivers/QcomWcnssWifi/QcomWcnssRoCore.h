// SPDX-License-Identifier: BSD-2-Clause-Patent
#ifndef QCOM_WCNSS_RO_CORE_H
#define QCOM_WCNSS_RO_CORE_H

#include "y35a_wcnss_fw_manifest_ro_v1.h"
#include "y35a_wcnss_nv_parser_ro_v1.h"
#include "y35a_wcnss_smd_dxe_core_v1.h"
#include "y35a_wcnss_ieee80211_sta_core_v1.h"
#include "y35a_cmdline_bitmap_v1.h"
#include "y35a_wcnss_dtb10_ro_spec_v1.h"

namespace qcom_wcnss_ro {

enum { kSuccess = 0, kGateClosed = -2801, kBadArgument = -2802,
       kInputsMissing = -2803, kInputsRejected = -2804,
       kInputTooLarge = -2805 };
enum { kSelectorStatus = 0, kSelectorTransport = 1, kSelectorFrame = 2,
       kStatusScalars = 14, kTransportScalars = 5, kFrameScalars = 4 };
static const char kBootArg[] = "y35a_wifi_ro";

// DTB10 metadata-only boundary. Gate closed / bad request / HOLD only.
enum { kDtb10GateClosed = Y35A_WCNSS_GATE_CLOSED,
       kDtb10BadRequest = Y35A_WCNSS_BAD_REQUEST,
       kDtb10HardwareHold = Y35A_WCNSS_HARDWARE_HOLD };
struct Dtb10Summary {
  uint32_t windows;
  uint32_t irqs;
  uint32_t clocks;
  uint32_t supplies;
  uint32_t pin_states;
  uint32_t dt_confirmed;
  uint32_t verified;
};

// Counts are read from the tables, and `verified` is the OR of every row's
// verified flag, so a mutated row cannot hide behind a constant.
inline Dtb10Summary dtb10Summary() {
  Dtb10Summary s{};
  unsigned confirmed = 1u, verified = 0u;
  for (size_t i = 0; i < Y35A_WCNSS_WINDOW_COUNT; ++i) {
    ++s.windows;
    confirmed &= Y35A_WCNSS_WINDOWS[i].dt_confirmed == 1u;
    verified |= Y35A_WCNSS_WINDOWS[i].verified;
  }
  for (size_t i = 0; i < Y35A_WCNSS_IRQ_COUNT; ++i) {
    ++s.irqs;
    confirmed &= Y35A_WCNSS_IRQS[i].dt_confirmed == 1u;
    verified |= Y35A_WCNSS_IRQS[i].verified;
  }
  for (size_t i = 0; i < Y35A_WCNSS_CLOCK_COUNT; ++i) {
    ++s.clocks;
    confirmed &= Y35A_WCNSS_CLOCKS[i].dt_confirmed == 1u;
    verified |= Y35A_WCNSS_CLOCKS[i].verified;
  }
  for (size_t i = 0; i < Y35A_WCNSS_SUPPLY_COUNT; ++i) {
    ++s.supplies;
    confirmed &= Y35A_WCNSS_SUPPLIES[i].dt_confirmed == 1u;
    verified |= Y35A_WCNSS_SUPPLIES[i].verified;
  }
  for (size_t i = 0; i < Y35A_WCNSS_PIN_STATE_COUNT; ++i) {
    ++s.pin_states;
    confirmed &= Y35A_WCNSS_PIN_STATES[i].dt_confirmed == 1u;
    verified |= Y35A_WCNSS_PIN_STATES[i].verified;
  }
  s.dt_confirmed = confirmed;
  s.verified = verified ? 1u : 0u;
  return s;
}

// Metadata-only disposition; never returns a success code, so no caller can
// turn a DTB10 window into a read or a write.
inline int dtb10Disposition(int present, uint32_t value, size_t window,
                            uint64_t address, unsigned width) {
  return y35a_wcnss_hardware_disposition(present, value, window, address, width);
}

// Kernel-owned immutable RAM spans; never physical addresses or file handles.
// The binder owns their lifetime through start(). The device stores no span
// after start. These inputs are never accepted from userspace.
struct Blob { const uint8_t *bytes; size_t size; };
struct Inputs { Blob firmware[Y35A_WCNSS_FW_COUNT]; Blob nv; };

// Fixed-size, privacy-preserving results. No blob bytes, MAC or pointers.
struct Summary {
  uint32_t version;
  uint32_t fw_files_seen;
  uint32_t fw_files_ok;
  int32_t fw_error;
  int32_t nv_error;
  uint32_t nv_bytes;
  uint32_t nv_body_bytes;
  uint32_t nv_trailing_zero;
  uint32_t inputs_verified;
  uint32_t hardware_ready;
  uint32_t smd_state;
  uint32_t mmio_reads;
  uint32_t mmio_writes;
};
struct TransportSummary {
  uint32_t smd_payload_bytes;
  uint32_t smd_type;
  uint32_t wdi_type;
  uint32_t wdi_version;
  uint32_t wdi_bytes;
};
struct FrameSummary {
  uint32_t type;
  uint32_t subtype;
  uint32_t header_bytes;
  uint32_t body_bytes;
};

inline bool gateOpen(int present, uint32_t value) {
  return present != 0 && value == 1u;
}

// Compact y35a_g=<hex> bitmap alias (bit 0). The legacy y35a_wifi_ro key
// keeps priority whenever it is present; a rejected command line (duplicate
// or malformed bitmap, conflicting legacy pair) fails closed for every gate.
inline void gateResolve(int *present, uint32_t *value, const char *line) {
  struct y35a_gate_state state;
  if (y35a_gate_parse(line, Y35A_CMDLINE_FIELD_SIZE, &state) != 0) {
    *present = 0;
    *value = 0;
    return;
  }
  if (*present != 0) return;
  if (y35a_gate_enabled(&state, Y35A_GATE_WIFI_RO)) {
    *present = 1;
    *value = 1u;
  }
}

// No callback, no I/O and no invented transport transition. Firmware uses the
// existing full SHA-256 identity check; NV keeps the v120 sample length pin.
inline int evaluate(int present, uint32_t value, const Inputs *inputs, Summary *out) {
  if (out == nullptr) return kBadArgument;
  *out = Summary{};
  out->version = 1;
  if (!gateOpen(present, value)) return kGateClosed;
  if (inputs == nullptr) {
    out->fw_error = Y35A_WCNSS_FW_ERR_LOAD;
    out->nv_error = Y35A_NV_ERR_NULL;
    return kInputsMissing;
  }
  for (int i = 0; i < Y35A_WCNSS_FW_COUNT; ++i) {
    const Blob &b = inputs->firmware[i];
    int rc = Y35A_WCNSS_FW_ERR_LOAD;
    if (b.bytes != nullptr) {
      ++out->fw_files_seen;
      if (b.size != Y35A_WCNSS_FW_TABLE[i].size) {
        rc = Y35A_WCNSS_FW_ERR_SIZE;
      } else {
        y35a_wcnss_fw_file_result_t f = {};
        rc = y35a_wcnss_fw_validate_one(b.bytes, b.size, i, nullptr, &f);
      }
    }
    if (rc == 0) ++out->fw_files_ok;
    else if (out->fw_error == 0) out->fw_error = rc;
  }
  if (inputs->nv.bytes == nullptr) {
    out->nv_error = Y35A_NV_ERR_NULL;
  } else if (inputs->nv.size != Y35A_NV_SAMPLE_LEN) {
    out->nv_error = Y35A_NV_ERR_SAMPLE_LEN;
  } else {
    y35a_wcnss_nv_info_t n = {};
    out->nv_error = y35a_wcnss_nv_validate(inputs->nv.bytes, inputs->nv.size,
                                          Y35A_NV_SAMPLE_LEN, &n);
    out->nv_bytes = static_cast<uint32_t>(n.len);
    out->nv_body_bytes = static_cast<uint32_t>(n.struct_len);
    out->nv_trailing_zero = static_cast<uint32_t>(n.trailing_zero);
  }
  out->inputs_verified = (out->fw_files_ok == Y35A_WCNSS_FW_COUNT &&
                          out->nv_error == 0) ? 1u : 0u;
  // hardware_ready, SMD CLOSED and MMIO counts remain zero even if files pass.
  return out->inputs_verified ? kSuccess : kInputsRejected;
}

inline int inspectTransport(const uint8_t *bytes, size_t size, TransportSummary *out) {
  if (out == nullptr) return kBadArgument;
  *out = TransportSummary{};
  if (bytes == nullptr) return kBadArgument;
  if (size > Y35A_WCNSS_SD_MAX_MSG) return kInputTooLarge;
  y35a_wcnss_sd_hdr_t smd = {};
  int rc = y35a_wcnss_sd_hdr_decode(bytes, size, &smd);
  if (rc != 0) return rc;
  // This selector validates a complete SMD+WDI message, not a bare SMD header.
  if (smd.len < Y35A_WCNSS_SD_WDI_HDR_LEN) return Y35A_WCNSS_SD_ERR_TRUNC;
  if (smd.len != size - Y35A_WCNSS_SD_HDR_LEN) return Y35A_WCNSS_SD_ERR_LEN;
  y35a_wcnss_sd_wdi_hdr_t wdi = {};
  rc = y35a_wcnss_sd_wdi_hdr_decode(bytes + Y35A_WCNSS_SD_HDR_LEN, smd.len, &wdi);
  if (rc != 0) return rc;
  if (wdi.msg_len != smd.len) return Y35A_WCNSS_SD_ERR_MSG_LEN;
  out->smd_payload_bytes = smd.len;
  out->smd_type = smd.type;
  out->wdi_type = wdi.msg_type;
  out->wdi_version = wdi.msg_version;
  out->wdi_bytes = wdi.msg_len;
  return kSuccess;
}

inline int inspectFrame(const uint8_t *bytes, size_t size, FrameSummary *out) {
  if (out == nullptr) return kBadArgument;
  *out = FrameSummary{};
  if (bytes == nullptr) return kBadArgument;
  if (size > Y35A_WIFI_STA_MAX_FRAME_LEN) return kInputTooLarge;
  y35a_wifi_sta_mac_hdr_t h = {};
  const int rc = y35a_wifi_sta_mac_hdr_parse(bytes, size, &h);
  if (rc != 0) return rc;
  out->type = h.type;
  out->subtype = h.subtype;
  out->header_bytes = h.hdr_len;
  out->body_bytes = static_cast<uint32_t>(size - h.hdr_len);
  return kSuccess;
}

} // namespace qcom_wcnss_ro
#endif
