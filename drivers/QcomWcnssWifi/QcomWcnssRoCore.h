// SPDX-License-Identifier: BSD-2-Clause-Patent
#ifndef QCOM_WCNSS_RO_CORE_H
#define QCOM_WCNSS_RO_CORE_H

#include "y35a_wcnss_fw_manifest_ro_v1.h"
#include "y35a_wcnss_nv_parser_ro_v1.h"
#include "y35a_wcnss_smd_dxe_core_v1.h"
#include "y35a_wcnss_ieee80211_sta_core_v1.h"
#include "y35a_cmdline_bitmap_v1.h"
#include "y35a_wcnss_dtb10_ro_spec_v1.h"
#include "y35a_wcnss_wifi_stage3_sm_v1.h"
#include "y35a_wcnss_mdt_parse_v1.h"

// Build-time opt-in is independent of the existing read-only service gate.
#ifndef Y35A_WCNSS_STAGE3_ENABLE
#define Y35A_WCNSS_STAGE3_ENABLE 0
#endif
#if Y35A_WCNSS_STAGE3_ENABLE != 0 && Y35A_WCNSS_STAGE3_ENABLE != 1
#error Y35A_WCNSS_STAGE3_ENABLE must be 0 or 1
#endif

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

static const char kStage3BootArg[] = "y35a_wifi_stage3";
static_assert(Y35A_MDT_REGION_START == Y35A_WCNSS_W3_MDT_REGION_START &&
              Y35A_MDT_REGION_END == Y35A_WCNSS_W3_MDT_REGION_END,
              "MDT parser and Stage-3 placement policy must agree");

// Kernel-only configuration, never accepted by an externalMethod selector.
// descriptors_zeroed is an assertion about RAM, not proof of DMA ownership.
struct Stage3Request {
  uint32_t pas_id, smem_id, ssctl_instance_id;
  uint32_t tx_low_cap, tx_high_cap, rx_low_cap, rx_high_cap;
  uint32_t descriptors_zeroed, smd_edge;
};
struct Stage3Context {
  y35a_wcnss_w3_sm_t sm;
  int32_t status;
  uint32_t failed_after, rollbacks;
};

inline void stage3Init(Stage3Context *out) {
  if (out == nullptr) return;
  *out = Stage3Context{};
  y35a_wcnss_w3_init(&out->sm);
  out->status = Y35A_WCNSS_W3_GATE_CLOSED;
}

// Roll back only provisional metadata. There are no hardware resources or
// borrowed spans to undo. Keep FAULT latched until explicit lifecycle reset.
inline int stage3Rollback(Stage3Context *out, int status) {
  out->failed_after = out->sm.holds;
  out->sm.holds = 0;
  out->sm.state = Y35A_WCNSS_W3_STATE_FAULT;
  ++out->rollbacks;
  out->status = status;
  return status;
}

inline int stage3Record(Stage3Context *out, int status) {
  if (status != Y35A_WCNSS_W3_HARDWARE_HOLD) return stage3Rollback(out, status);
  out->status = status;
  return status;
}

// Offline plan only. Validation comes directly from evaluate() in start();
// mdt is that same immutable, hash-checked firmware[0] span. No loading, PAS
// calls, DXE descriptor writes, SMD offsets/doorbells, or callbacks exist here.
// Even WIFI_READY means plan-ready and returns HARDWARE_HOLD, never success.
inline int stage3Prepare(int ro_present, uint32_t ro_value,
                         int present, uint32_t value, const Summary *validation,
                         Blob mdt, const Stage3Request *request, Stage3Context *out) {
  if (out == nullptr) return Y35A_WCNSS_W3_ERR_ARG;
  if (y35a_wcnss_w3_is_fault(&out->sm))
    return out->status = Y35A_WCNSS_W3_ERR_FAULT_LATCHED;
  // Never inspect borrowed pointers behind either default-closed gate.
  if (!Y35A_WCNSS_STAGE3_ENABLE || !gateOpen(ro_present, ro_value) ||
      !gateOpen(present, value)) return out->status = Y35A_WCNSS_W3_GATE_CLOSED;
  if (out->sm.state != Y35A_WCNSS_W3_STATE_INIT)
    return stage3Rollback(out, Y35A_WCNSS_W3_ERR_STATE);
  if (validation == nullptr || request == nullptr ||
      validation->version != 1u || validation->inputs_verified != 1u ||
      validation->fw_files_seen != Y35A_WCNSS_FW_COUNT ||
      validation->fw_files_ok != Y35A_WCNSS_FW_COUNT ||
      validation->fw_error != 0 || validation->nv_error != 0 ||
      validation->nv_bytes != Y35A_NV_SAMPLE_LEN || mdt.bytes == nullptr ||
      mdt.size != Y35A_WCNSS_FW_TABLE[0].size)
    return stage3Rollback(out, Y35A_WCNSS_W3_BAD_REQUEST);
  y35a_mdt_manifest_t parsed = {};
  if (y35a_mdt_parse(mdt.bytes, mdt.size, &parsed) != Y35A_MDT_OK)
    return stage3Rollback(out, Y35A_WCNSS_W3_BAD_REQUEST);
  int rc = y35a_wcnss_w3_step_mdt_validated(&out->sm, 1,
      static_cast<uint32_t>(parsed.n_load), parsed.min_addr, parsed.max_addr);
  if (stage3Record(out, rc) != Y35A_WCNSS_W3_HARDWARE_HOLD) return out->status;
  rc = y35a_wcnss_w3_step_pil_vote(&out->sm, 1);
  if (stage3Record(out, rc) != Y35A_WCNSS_W3_HARDWARE_HOLD) return out->status;
  rc = y35a_wcnss_w3_step_pil_pas_auth_reset(&out->sm, 1, request->pas_id, request->smem_id);
  if (stage3Record(out, rc) != Y35A_WCNSS_W3_HARDWARE_HOLD) return out->status;
  rc = y35a_wcnss_w3_step_pil_ssr_ready(&out->sm, 1, request->ssctl_instance_id);
  if (stage3Record(out, rc) != Y35A_WCNSS_W3_HARDWARE_HOLD) return out->status;
  rc = y35a_wcnss_w3_step_dxe_ring_sized(&out->sm, 1, request->tx_low_cap,
      request->tx_high_cap, request->rx_low_cap, request->rx_high_cap);
  if (stage3Record(out, rc) != Y35A_WCNSS_W3_HARDWARE_HOLD) return out->status;
  rc = y35a_wcnss_w3_step_dxe_ring_armed(&out->sm, 1, request->descriptors_zeroed == 1u);
  if (stage3Record(out, rc) != Y35A_WCNSS_W3_HARDWARE_HOLD) return out->status;
  rc = y35a_wcnss_w3_step_smd_opening(&out->sm, 1, request->smd_edge);
  if (stage3Record(out, rc) != Y35A_WCNSS_W3_HARDWARE_HOLD) return out->status;
  rc = y35a_wcnss_w3_step_smd_opened(&out->sm, 1);
  if (stage3Record(out, rc) != Y35A_WCNSS_W3_HARDWARE_HOLD) return out->status;
  return stage3Record(out, y35a_wcnss_w3_step_wifi_ready(&out->sm, 1));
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
