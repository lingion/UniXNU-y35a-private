// SPDX-License-Identifier: BSD-2-Clause-Patent
// InputBundle builds this file and Y35aPhysButtonsGlue_v2.cpp once each.
// The native kernel link supplies the M7 codec through libY35aAux v18.
// A v124 kernel or a boot-argument change alone does not add these readers.
// The board must expose device-safe mappings and serialize the EE0 observer
// channel for this APID. A mapping alone cannot establish bus fault safety.
#include <IOKit/IOLib.h>
#include <IOKit/IOMemoryDescriptor.h>
#include <libkern/OSByteOrder.h>
#include <mach/mach_time.h>
#include "HidShimEventService.h"

#if HIDSHIM_PHASEC_WIRE12
#include "Y35aButtonsHwReadAdapter_v1.h"
#include "Y35aPhysButtonsGlue_v2.h"

namespace {
namespace hw = y35a_buttons_hw_adapter_v1;
namespace arb = hw::arb;
namespace regs = y35a_phys_buttons_v2::regs;
using y35a_phys_buttons_v2::kDeadReadSentinel;

static_assert(regs::kTlmmGpio107IoAddr == 0x0106B004u && regs::kTlmmInBit == 0,
              "Vol+ is GPIO 107, active-low bit 0");
static_assert(regs::kPm8916PonSid == 0 && regs::kPonRtStsAddr == 0x810u &&
              regs::kPonResinOnBit == 1 && regs::kPonKpdpwrOnBit == 0,
              "One SID0 PON_RT_STS byte supplies Vol- and Power");

// Use the adapter's address and command definitions, never its identity-
// mapped RealMmio accessor. All register arguments below are map-relative.
IOMemoryMap *mapRegisters(uint32_t address, uint32_t length, bool command = false) {
  IOMemoryDescriptor *memory = IOMemoryDescriptor::withPhysicalAddress(
      address, length, command ? kIODirectionInOut : kIODirectionIn);
  if (!memory) return nullptr;
  IOOptionBits options = kIOMapAnywhere | kIOMapInhibitCache;
  if (!command) options |= kIOMapReadOnly;
  IOMemoryMap *map = memory->map(options);
  memory->release();
  if (map && (!map->getVirtualAddress() || map->getLength() < length)) {
    map->release();
    return nullptr;
  }
  return map;
}

uint32_t readRegister(IOMemoryMap *map, uint32_t offset) {
  return OSReadLittleInt32(reinterpret_cast<const void *>(map->getVirtualAddress()), offset);
}

void dispatchPhysicalKey(uint32_t usage, bool down, uint64_t timestamp, void *ctx) {
  HidShimButtons *peer = static_cast<HidShimButtons *>(ctx);
  const bool open = peer ? peer->wireOpen() : false;
#if Y35A_K7_TELEMETRY
  const IOReturn rc =
      peer ? peer->dispatchPolledKey(usage, down, timestamp) : kIOReturnNotReady;
#else
  const IOReturn rc =
      peer ? peer->dispatchKey(usage, down, timestamp) : kIOReturnNotReady;
#endif
  // Bounded per-edge diagnostic: the first 32 physical key edges per boot log
  // the consumer usage, direction, wire state and dispatch return code, so one
  // Vol+/Vol-/Power press is visible in the serial console without K7 telemetry.
  static uint32_t edges = 0;
  if (edges < 32) {
    ++edges;
    IOLog("Y35A-HID: phys key usage=0x%x down=%d wire=%d rc=%d ts=%llu\n",
          unsigned(usage), int(down), int(open), int(rc),
          (unsigned long long)timestamp);
  }
}
}  // namespace

// One instance per Consumer peer. The digitizer owns the only polling loop.
struct Y35aPhysicalKeys {
  y35a_buttons_glue_v2::Y35aPhysButtonsGlue glue;
  IOMemoryMap *gpio = nullptr;
  IOMemoryMap *core = nullptr;
  IOMemoryMap *config = nullptr;
  IOMemoryMap *observer = nullptr;
  unsigned apid = 0;
#if Y35A_K7_TELEMETRY
  uint32_t k7Gpio = kDeadReadSentinel, k7Pon = kDeadReadSentinel;
#endif

  static void *operator new(size_t size) noexcept { return IOMalloc(size); }
  static void operator delete(void *p) noexcept { IOFree(p, sizeof(Y35aPhysicalKeys)); }

  ~Y35aPhysicalKeys() {
    if (observer) observer->release();
    if (config) config->release();
    if (core) core->release();
    if (gpio) gpio->release();
  }

  bool isPonApid() const {
    const uint32_t offset = arb::kApidMapBase + apid * arb::kApidMapStride;
    if (offset + 4u > arb::kCoreSize) return false;
    const uint32_t entry = readRegister(core, offset);
    return ((entry >> arb::kPpidShift) & arb::kPpidMask) ==
           arb::Ppid(regs::kPm8916PonSid, hw::regs::kPonPeriph);
  }

  unsigned ownerEe() const { return readRegister(config, arb::OwnerOffset(apid)) & 7u; }

  bool start(HidShimButtons *peer) {
    gpio = mapRegisters(regs::kTlmmGpio107IoAddr, sizeof(uint32_t));
    if (!gpio) return false;
    core = mapRegisters(arb::kCoreBase, arb::kCoreSize);
    if (!core) return false;
    while (apid < arb::kMaxPeriphs && !isPonApid()) ++apid;
    if (!arb::OwnerInWindow(apid)) return false;
    config = mapRegisters(arb::kCnfgBase, arb::kCnfgSize);
    if (!config) return false;
    const unsigned owner = ownerEe();
    if (owner != hw::regs::kExpectedOwnerEe) return false;
    observer = mapRegisters(arb::kObsrvrBase + arb::ObsOffset(apid, owner),
                            arb::kObsRdata0 + sizeof(uint32_t), true);
    if (!observer) return false;

    y35a_buttons_glue_v2::Y35aPhysButtonsGlueConfig cfg;
    cfg.mmioRead32 = &readGpio;
    cfg.mmioCtx = this;
    cfg.spmiObserverRead8 = &readPon;
    cfg.spmiCtx = this;
    cfg.dispatchKey = &dispatchPhysicalKey;
    cfg.dispatchCtx = peer;
    // F11 already feeds the Home bridge. PollPhys owns only the three switches.
    glue.Configure(cfg);
    // Glue accepts a nonzero authorization token. Bit zero represents the
    // verified EE0 owner, whose numeric EE ID alone would disable the glue.
    return glue.Enable(1u << owner);
  }

  static uint32_t readGpio(uint32_t address, void *ctx) {
    if (address != regs::kTlmmGpio107IoAddr) return kDeadReadSentinel;
    Y35aPhysicalKeys *keys = static_cast<Y35aPhysicalKeys *>(ctx);
    const uint32_t data = readRegister(keys->gpio, 0);
#if Y35A_K7_TELEMETRY
    keys->k7Gpio = data;
#endif
    return data;
  }

  static uint32_t readPon(unsigned sid, uint8_t periph, uint8_t reg, void *ctx) {
    Y35aPhysicalKeys *keys = static_cast<Y35aPhysicalKeys *>(ctx);
    if (sid != regs::kPm8916PonSid || periph != hw::regs::kPonPeriph ||
        reg != hw::regs::kPonRtStsReg || !keys->isPonApid() ||
        keys->ownerEe() != hw::regs::kExpectedOwnerEe) return kDeadReadSentinel;

    // Only the observer read CMD is writable. No PMIC WDATA or TLMM writes.
    IOMemoryMap *obs = keys->observer;
    __atomic_thread_fence(__ATOMIC_SEQ_CST);
    OSWriteLittleInt32(reinterpret_cast<void *>(obs->getVirtualAddress()),
                       arb::kObsCmd, arb::ReadCmd(reg));
    __atomic_thread_fence(__ATOMIC_SEQ_CST);
    for (unsigned i = 0; i < arb::kTimeoutPolls; ++i) {
      const uint32_t status = readRegister(obs, arb::kObsStatus);
      if (status & (arb::kStFailure | arb::kStDenied | arb::kStDropped)) break;
      if (status & arb::kStDone) {
        __atomic_thread_fence(__ATOMIC_SEQ_CST);
        const uint32_t data = readRegister(obs, arb::kObsRdata0);
        const uint32_t result = data == kDeadReadSentinel ? data : data & 0xffu;
#if Y35A_K7_TELEMETRY
        keys->k7Pon = result;
#endif
        return result;
      }
    }
    return kDeadReadSentinel;
  }
};

void HidShimButtons::startPhysicalKeys() {
  if (_physicalKeys) return;
  Y35aPhysicalKeys *keys = new Y35aPhysicalKeys;
  if (!keys || !keys->start(this)) {
    delete keys;
    IOLog("Y35A-HID: physical keys unavailable\n");
    return;
  }
  _physicalKeys = keys;
}

void HidShimButtons::pollPhysicalKeys(uint64_t timestamp) {
  if (!_physicalKeys) return;
#if Y35A_K7_TELEMETRY
  _physicalKeys->k7Gpio = _physicalKeys->k7Pon = kDeadReadSentinel;
  k7Begin(timestamp);
#endif
  _physicalKeys->glue.PollPhys(timestamp);
#if Y35A_K7_TELEMETRY
  k7Physical(_physicalKeys->k7Gpio, _physicalKeys->k7Pon);
#endif
}

void HidShimButtons::stopPhysicalKeys() {
  Y35aPhysicalKeys *keys = _physicalKeys;
  if (!keys) return;
  _physicalKeys = nullptr;
  keys->glue.Disable(mach_absolute_time());
  delete keys;
}
#endif
