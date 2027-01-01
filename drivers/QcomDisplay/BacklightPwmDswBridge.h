// SPDX-License-Identifier: BSD-2-Clause-Patent
// BacklightPwmDswBridge -- pure, host-testable glue between the read-only
// PD1502/DTB10 backlight PWM spec (pd1502_dtb10_backlight_pwm_ro_spec.h) and
// the display lock/wake state machine (display_sleep_wake_contract.h), for
// the self-authored NativeDisplay (QcomDisplay) skeleton.
//
// Default-off by construction: `enabled` starts false and nothing in this
// file ever performs a bus read or write. blro_hardware_access_allowed()
// stays 0 (pd1502_dtb10_backlight_pwm_ro_spec.h) and DSW_HARDWARE_GATE stays
// 0u (display_sleep_wake_contract.h); this bridge only ever touches those
// two headers' pure in-memory state machine and static DT metadata table.
// Every method below is a no-op (returns DSW_IGNORED, mutates nothing) while
// `enabled` is false, which is the default and is never flipped by this
// file itself.
//
// UNCONFIRMED: the mapping from IOMobileFramebuffer selector 12
// (RequestPowerChange)'s one input scalar to a lock/wake request
// (onRequestPowerChange below) is a design choice, not an extracted ABI
// fact -- docs/IOMFB-16G102-ABI.md has no entry for selector 12 (checked at
// commit deb2a973). The convention used (0 == off/lock request, nonzero ==
// on/wake request) mirrors the common IOFramebuffer power-state convention
// but is NOT verified against a captured trace on this device. It stays
// inert unless NativeDisplay explicitly enables this bridge (boot-arg
// y35a_bl_pwm_ro_dsw=1) and never substitutes for a confirmed ABI fact.
//
// onFrameComposited, by contrast, is driven from an already-real, already-
// confirmed event (a SwapEnd that actually completed a frame) -- it is not
// a new assumption about the ABI.
//
// onBacklightOffAck/onBacklightOnAck are reserved for a future confirmed
// backlight-ack source (e.g. once the PWM period/duty register offsets in
// pd1502_dtb10_backlight_pwm_ro_spec.h move from UNCONFIRMED to DTB-verified
// and a real ack path exists). No selector in this patch calls them; they
// exist so a later, separately-reviewed patch can wire one in without
// reshaping this bridge. Until then DSW_QUIESCING can only leave by timeout
// (DSW_EV_TIMEOUT -> DSW_RECOVERY), which is the anti-stuck fallback this
// patch is required to provide.
//
// Dialect: must compile as host C++11/14/17 and kernel gnu++14/gnu++17 (no
// exceptions, no RTTI, no std library) -- same constraint as DisplayCore.h.
#ifndef QCOMDISPLAY_BACKLIGHT_PWM_DSW_BRIDGE_H
#define QCOMDISPLAY_BACKLIGHT_PWM_DSW_BRIDGE_H

#include "display_sleep_wake_contract.h"
#include "pd1502_dtb10_backlight_pwm_ro_spec.h"

namespace displaycore {

struct BacklightPwmDswBridge {
  dsw_context dsw = {};
  bool enabled = false;  // default-off: every onXxx() below is then a no-op

  void init(uint64_t nowMs) {
    dsw_init(&dsw, nowMs);
    enabled = false;
  }

  // Never touches a register; only records caller intent in memory.
  void setEnabled(bool on) { enabled = on; }

  // UNCONFIRMED selector->event mapping; see file header. Returns
  // DSW_IGNORED without mutating `dsw` while disabled, so the reply
  // DisplayCore.h::dispatch() gives kSelRequestPowerChange is byte-for-byte
  // unchanged from before this patch (still produce(c,0); return Ok;).
  dsw_result onRequestPowerChange(uint32_t requestedState, uint64_t nowMs) {
    if (!enabled) return DSW_IGNORED;
    return dsw_step(&dsw, requestedState == 0 ? DSW_EV_LOCK : DSW_EV_WAKE_EDGE,
                     nowMs);
  }

  // Real, already-meaningful event: a SwapEnd that actually completed a
  // frame. Only fed to the state machine while this bridge is enabled.
  dsw_result onFrameComposited(uint64_t nowMs) {
    if (!enabled) return DSW_IGNORED;
    return dsw_step(&dsw, DSW_EV_FRAME_READY, nowMs);
  }

  // Periodic liveness check. No production caller exists in 1575b07a; a
  // clock-aware caller should use touchSuspended(nowMs) below instead. Purely
  // advances the contract's own timeout bookkeeping; never touches hardware.
  // DSW_QUIESCING/DSW_OFF/DSW_WAKING time out to DSW_RECOVERY, and
  // DSW_RECOVERY times out back to DSW_ON (touch released).
  dsw_result onTimeoutTick(uint64_t nowMs) {
    if (!enabled) return DSW_IGNORED;
    return dsw_step(&dsw, DSW_EV_TIMEOUT, nowMs);
  }

  // Reserved for a future confirmed backlight-ack source; see file header.
  // Not called by any selector in this patch.
  dsw_result onBacklightOffAck(uint64_t nowMs) {
    if (!enabled) return DSW_IGNORED;
    return dsw_step(&dsw, DSW_EV_BACKLIGHT_OFF_ACK, nowMs);
  }
  dsw_result onBacklightOnAck(uint64_t nowMs) {
    if (!enabled) return DSW_IGNORED;
    return dsw_step(&dsw, DSW_EV_BACKLIGHT_ON_ACK, nowMs);
  }

  // "Screen-off touch suppression hook": touch is allowed only in DSW_ON,
  // mirroring dsw_touch_allowed(). Always false while disabled, so a QcomTouch
  // caller sees zero behaviour change on the default (disabled) path.
  bool touchSuspended() const { return enabled && !dsw_touch_allowed(&dsw); }

  // Lazy anti-stuck path: applies the contract's timeouts against nowMs before
  // reporting suppression, so a clock-aware touch query releases a stuck
  // state without any vsync timer or onTimeoutTick() caller.
  bool touchSuspended(uint64_t nowMs) {
    if (!enabled) return false;
    (void)onTimeoutTick(nowMs);
    return !dsw_touch_allowed(&dsw);
  }

  // Pure, read-only metadata passthrough: no SID/base/length returned here
  // is a bus address this function reads or writes; blro_hardware_access_
  // allowed() stays 0 regardless of what the caller does with the result.
  static bool pmicWindowInfo(uint32_t endpoint, uint32_t *sid, uint32_t *base,
                              uint32_t *length) {
    const blro_pmic_block *b = blro_pmic_at(endpoint);
    if (!b || !sid || !base || !length) return false;
    *sid = b->sid;
    *base = b->base;
    *length = b->length;
    return true;
  }
};

}  // namespace displaycore
#endif  // QCOMDISPLAY_BACKLIGHT_PWM_DSW_BRIDGE_H
