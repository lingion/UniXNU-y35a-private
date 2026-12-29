// SPDX-License-Identifier: BSD-2-Clause-Patent
// Y35aPhysButtonsGlue_v2.cpp
//
// Implementation. See Y35aPhysButtonsGlue_v2.h for the full contract and
// AWS-buttons-glue-v2-report.md for the verification run. No logic here
// duplicates anything from the three prep headers this file wires
// together; it only adapts their callback shapes to the four injected
// callbacks this module actually reads (mmioRead32/spmiObserverRead8/
// touchSample/dispatchKey). Unchanged from Y35aPhysButtonsGlue_v1.cpp
// except for the header it includes (Y35aPhysButtonsGlue_v2.h, which
// pulls in y35a_buttons_bridge_v2.h instead of _v1.h) and the enclosing
// namespace (y35a_buttons_glue_v2 instead of _v1).

#include "Y35aPhysButtonsGlue_v2.h"

namespace y35a_buttons_glue_v2 {

namespace {

// regs::kPonRtStsAddr (0x810) split into SPMI periph/reg halves. Derived
// from the locked `regs` constant rather than hardcoded, so a future
// (static_assert-guarded) change to kPonRtStsAddr cannot silently desync
// this file's periph/reg split from it; the two static_asserts below
// additionally lock the split itself to the exact periph 0x08 / reg 0x10
// this module is specified to read.
const uint8_t kPonPeriph = static_cast<uint8_t>(
    (y35a_phys_buttons_v2::regs::kPonRtStsAddr >> 8) & 0xffu);
const uint8_t kPonReg =
    static_cast<uint8_t>(y35a_phys_buttons_v2::regs::kPonRtStsAddr & 0xffu);

}  // namespace

static_assert(((y35a_phys_buttons_v2::regs::kPonRtStsAddr >> 8) & 0xffu) ==
                  0x08u,
              "PON RT_STS periph must split out to 0x08");
static_assert((y35a_phys_buttons_v2::regs::kPonRtStsAddr & 0xffu) == 0x10u,
              "PON RT_STS register must split out to 0x10");

Y35aPhysButtonsGlueConfig::Y35aPhysButtonsGlueConfig()
    : mmioRead32(nullptr),
      spmiObserverRead8(nullptr),
      touchSample(nullptr),
      dispatchKey(nullptr),
      mmioCtx(nullptr),
      spmiCtx(nullptr),
      touchCtx(nullptr),
      dispatchCtx(nullptr),
      maxTouchSlots(0),
      vkeyConfig(),
      debounceSamples(0),
      stuckHighMaxTicks(0) {}

Y35aPhysButtonsGlue::Y35aPhysButtonsGlue()
    : vkey_(y35a_vkey_v2::Config()), enabled_(false) {}

void Y35aPhysButtonsGlue::Configure(const Y35aPhysButtonsGlueConfig &cfg) {
  cfg_ = cfg;

  y35a_phys_buttons_v2::PhysButtonsConfig polCfg;
  polCfg.readSynapticsHomeVkey = nullptr;  // Home: touch/vkey path only.
  polCfg.readTlmmGpio107 = &Y35aPhysButtonsGlue::TlmmTrampoline;
  polCfg.readPm8916Pon08 = &Y35aPhysButtonsGlue::PonTrampoline;
  polCfg.onEdge = &Y35aPhysButtonsGlue::PhysEdgeTrampoline;
  polCfg.readCtx = this;
  polCfg.edgeCtx = &bridge_;
  if (cfg_.debounceSamples != 0u) {
    polCfg.debounceSamples = cfg_.debounceSamples;
  }
  polCfg.stuckHighMaxTicks = cfg_.stuckHighMaxTicks;
  poller_.Configure(polCfg);

  bridge_.SetEdgeCallback(&Y35aPhysButtonsGlue::DispatchTrampoline, this);

  y35a_vkey_v2::Config vcfg = cfg_.vkeyConfig;
  vcfg.enabled = enabled_;  // preserve current gate state across reconfigure
  vkey_.setConfig(vcfg);
}

bool Y35aPhysButtonsGlue::Enable(uint32_t ee) {
  if (ee == 0u) {
    // EE==0 deny-safe abort: never touch any callback; make sure anything
    // already down is released, and stay disabled.
    Disable(0);
    return false;
  }

  poller_.Enable();
  bridge_.Enable();
  y35a_vkey_v2::Config vcfg = cfg_.vkeyConfig;
  vcfg.enabled = true;
  vkey_.setConfig(vcfg);
  enabled_ = true;
  return true;
}

void Y35aPhysButtonsGlue::Disable(uint64_t ts) {
  // Release-all on suspend, in an order that lets every real release
  // reach dispatchKey (through the bridge) before the bridge itself goes
  // disabled:
  //   1. PhysButtonsPoller's own release-all (Vol+/Vol-/Power), forwarded
  //      through PhysEdgeTrampoline into ButtonsBridge::OnPhysEdge.
  poller_.OnSuspend(ts);

  //   2. Every currently-captured touch/vkey slot, force-released through
  //      HomeHitTesterV2::classify()'s own release branch -- the only
  //      public API that reports which VKey was captured -- then
  //      forwarded into ButtonsBridge::OnVkeyEdge.
  const unsigned slots = ActiveTouchSlots();
  for (unsigned slot = 0; slot < slots; ++slot) {
    if (!vkey_.isCaptured(slot)) continue;
    y35a_vkey_v2::VKey key = y35a_vkey_v2::VKey::kNone;
    bool pressEdge = false;
    bool releaseEdge = false;
    vkey_.classify(slot, /*on=*/false, /*x=*/0, /*y=*/0, &key, &pressEdge,
                   &releaseEdge);
    if (releaseEdge) bridge_.OnVkeyEdge(key, false, ts);
  }
  y35a_vkey_v2::Config vcfg = cfg_.vkeyConfig;
  vcfg.enabled = false;
  vkey_.setConfig(vcfg);

  //   3. ButtonsBridge's own release-all + disable -- defensive (should
  //      already be all-zero after steps 1-2) and what actually disables
  //      it.
  bridge_.OnSuspend(ts);

  enabled_ = false;
}

void Y35aPhysButtonsGlue::PollPhys(uint64_t ts) {
  if (!enabled_) return;
  poller_.Poll(ts);
}

void Y35aPhysButtonsGlue::PollTouch(uint64_t ts) {
  if (!enabled_) return;
  if (cfg_.touchSample == nullptr) return;

  const unsigned slots = ActiveTouchSlots();
  for (unsigned slot = 0; slot < slots; ++slot) {
    bool on = false;
    unsigned x = 0;
    unsigned y = 0;
    const bool ok = cfg_.touchSample(slot, &on, &x, &y, cfg_.touchCtx);
    if (!ok) continue;  // read-error fail-safe: skip this slot this tick.

    y35a_vkey_v2::VKey key = y35a_vkey_v2::VKey::kNone;
    bool pressEdge = false;
    bool releaseEdge = false;
    vkey_.classify(slot, on, x, y, &key, &pressEdge, &releaseEdge);
    if (pressEdge) bridge_.OnVkeyEdge(key, true, ts);
    if (releaseEdge) bridge_.OnVkeyEdge(key, false, ts);
  }
}

unsigned Y35aPhysButtonsGlue::ActiveTouchSlots() const {
  unsigned slots = cfg_.maxTouchSlots;
  if (slots == 0u || slots > y35a_vkey_v2::kMaxFingerSlots) {
    slots = y35a_vkey_v2::kMaxFingerSlots;
  }
  return slots;
}

uint32_t Y35aPhysButtonsGlue::TlmmTrampoline(void *ctx) {
  return static_cast<Y35aPhysButtonsGlue *>(ctx)->ReadTlmmRaw();
}

uint32_t Y35aPhysButtonsGlue::PonTrampoline(void *ctx) {
  return static_cast<Y35aPhysButtonsGlue *>(ctx)->ReadPonRaw();
}

uint32_t Y35aPhysButtonsGlue::ReadTlmmRaw() const {
  if (cfg_.mmioRead32 == nullptr) {
    return y35a_phys_buttons_v2::kDeadReadSentinel;
  }
  const uint32_t raw = cfg_.mmioRead32(
      y35a_phys_buttons_v2::regs::kTlmmGpio107IoAddr, cfg_.mmioCtx);
  if (raw == y35a_phys_buttons_v2::kDeadReadSentinel) return raw;
  return (raw >> y35a_phys_buttons_v2::regs::kTlmmInBit) & 1u;
}

uint32_t Y35aPhysButtonsGlue::ReadPonRaw() const {
  if (cfg_.spmiObserverRead8 == nullptr) {
    return y35a_phys_buttons_v2::kDeadReadSentinel;
  }
  return cfg_.spmiObserverRead8(y35a_phys_buttons_v2::regs::kPm8916PonSid,
                                kPonPeriph, kPonReg, cfg_.spmiCtx);
}

void Y35aPhysButtonsGlue::PhysEdgeTrampoline(uint32_t usage, bool down,
                                             uint64_t ts, void *ctx) {
  static_cast<y35a_buttons_bridge::ButtonsBridge *>(ctx)->OnPhysEdge(
      usage, down, ts);
}

void Y35aPhysButtonsGlue::DispatchTrampoline(uint32_t usage, bool down,
                                             uint64_t ts, void *ctx) {
  Y35aPhysButtonsGlue *self = static_cast<Y35aPhysButtonsGlue *>(ctx);
  if (self->cfg_.dispatchKey != nullptr) {
    self->cfg_.dispatchKey(usage, down, ts, self->cfg_.dispatchCtx);
  }
}

}  // namespace y35a_buttons_glue_v2
