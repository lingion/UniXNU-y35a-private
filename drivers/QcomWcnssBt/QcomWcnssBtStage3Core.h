// SPDX-License-Identifier: BSD-2-Clause-Patent
#ifndef QCOM_WCNSS_BT_STAGE3_CORE_H
#define QCOM_WCNSS_BT_STAGE3_CORE_H

// Pure in-memory C++17 integration wrapper around the already-specified,
// already-tested WCN3620 Bluetooth HCI-over-SMD stage-3 header (same
// directory, byte-identical copy of
// v142-aws-bt-smd-stage3-plan/y35a_bt_hci_smd_stage3_v1.h). This wrapper
// adds nothing to the wrapped header's hardware contract: 0 MMIO, 0 SMD
// write, 0 doorbell ring, 0 firmware load, 0 device I/O. It only gives the
// wrapped header the same shape drivers/QcomWcnssWifi/QcomWcnssRoCore.h
// already gives the WiFi read-only core: a default-closed boot-arg gate
// plus a fixed-size Summary struct, so a later IOService integration
// layer (out of scope here; see the accompanying report) has one
// consistent call surface instead of calling the wrapped header's C API
// directly.
//
// Role mapping is UNVERIFIED_ON_PD1502 (unchanged from the wrapped
// header's file comment) and stays that way here: this wrapper never
// calls y35a_bt_stage3_default_role_for_pkt_type() on a caller's behalf.
// Every function below takes role as an explicit caller-supplied
// argument and passes it straight through; none of them guesses a role,
// and Summary::role_mapping_confirmed is always 0 for that reason -- it
// is not a flag a caller can set, only a fixed reminder of that fact.
#include "y35a_bt_hci_smd_stage3_v1.h"

namespace qcom_wcnss_bt_stage3 {

// Integration-layer status codes for THIS wrapper's own argument/gate
// checks only. A code returned by the wrapped header (Y35A_BT_STAGE3_*,
// range -2700..-2799) is never relabeled: it is passed through unchanged
// as both this function's return value and Summary::last_rc. This
// wrapper's own range (-2900..-2909) cannot collide with the wrapped
// header's range or with drivers/QcomWcnssWifi/QcomWcnssRoCore.h's
// (-2801..-2805).
enum { kSuccess = 0, kGateClosed = -2900, kBadArgument = -2901 };

// Default-closed: absent boot-arg (present == 0) or any value other than
// exactly 1 leaves the gate closed. This is a new, independent
// off-by-default switch; it does not read or repurpose any bit in
// drivers/QcomWcnssWifi/y35a_cmdline_bitmap_v1.h.
static const char kBootArg[] = "y35a_bt_smd_ro";

inline bool gateOpen(int present, uint32_t value) {
  return present != 0 && value == 1u;
}

// Fixed-size, hardware-free snapshot of the wrapped transport plus this
// call's outcome. last_rc is the raw Y35A_BT_STAGE3_* code from the call
// that produced this Summary; it is 0 only when the gate was closed and
// the wrapped header was never called (0 is not then a claim that the
// wrapped header returned OK).
struct Summary {
  uint32_t version;
  unsigned transport_inited;
  int acl_state;
  int cmd_state;
  uint32_t holds;
  uint32_t rejects;
  int last_rc;
  unsigned role_mapping_confirmed; // always 0; see file header
};

inline void snapshot(const y35a_bt_stage3_transport_t &t, Summary *out) {
  out->transport_inited = t.inited;
  out->acl_state = t.acl_state;
  out->cmd_state = t.cmd_state;
  out->holds = t.holds;
  out->rejects = t.rejects;
}

// Fail-closed bring-up. A closed gate never calls y35a_bt_stage3_init():
// *t is left untouched (caller-owned memory; this wrapper does not even
// zero it) and *out reports an all-zero, uninitialized snapshot with
// last_rc == 0. An open gate initializes *t and returns the wrapped
// header's own result (Y35A_BT_STAGE3_OK), mirroring
// qcom_wcnss_ro::evaluate()'s "closed gate never reads the inputs"
// contract in drivers/QcomWcnssWifi/QcomWcnssRoCore.h.
inline int bringUp(int present, uint32_t value, y35a_bt_stage3_transport_t *t,
                   Summary *out) {
  if (t == nullptr || out == nullptr) return kBadArgument;
  *out = Summary{};
  out->version = 1;
  out->role_mapping_confirmed = 0u;
  if (!gateOpen(present, value)) return kGateClosed;
  out->last_rc = y35a_bt_stage3_init(t);
  snapshot(*t, out);
  return out->last_rc;
}

// Thin, explicit-role pass-through to the wrapped state machine. Never
// infers a role and never relabels the wrapped header's return value;
// an accepted transition still returns ERR_HARDWARE_HOLD, never OK,
// exactly as in the wrapped header.
inline int step(y35a_bt_stage3_transport_t *t, int role, int ev, Summary *out) {
  if (t == nullptr || out == nullptr) return kBadArgument;
  *out = Summary{};
  out->version = 1;
  out->role_mapping_confirmed = 0u;
  out->last_rc = y35a_bt_stage3_smd_step(t, role, ev);
  snapshot(*t, out);
  return out->last_rc;
}

// Thin, explicit-role pass-through to the wrapped frame gate. Same
// fail-closed ceiling as the wrapped header: a well-formed frame
// addressed to an OPENED channel still only returns ERR_HARDWARE_HOLD.
inline int frame(y35a_bt_stage3_transport_t *t, int role, uint8_t pkt_type,
                 size_t frame_len, size_t cap, Summary *out) {
  if (t == nullptr || out == nullptr) return kBadArgument;
  *out = Summary{};
  out->version = 1;
  out->role_mapping_confirmed = 0u;
  out->last_rc = y35a_bt_stage3_frame_gate(t, role, pkt_type, frame_len, cap);
  snapshot(*t, out);
  return out->last_rc;
}

} // namespace qcom_wcnss_bt_stage3
#endif
