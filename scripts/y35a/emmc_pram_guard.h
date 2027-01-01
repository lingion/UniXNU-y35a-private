// SPDX-License-Identifier: BSD-2-Clause-Patent
// Guard for the eMMC probe's pram report window.
//
// emmc_probe.cpp clears 0x859e0000..0x859f1000 (the XNU pram panic region,
// DT pram reg 0x859e0000 + 0x10000) and buffers sectors from 0x859e0800 up.
// The Y35A earlylog ring (ELRYLOG2, Option B) and the v1 console ring
// (Y35ACON1) both place their header at pram+0x1000, and the boot shim
// stamps Y35AXNU2 at pram+0xF000. A blind clear would erase them, so the
// probe refuses unless the standalone hardware-characterization run is
// explicitly acknowledged and no ring magic is present.
#ifndef Y35A_EMMC_PRAM_GUARD_H
#define Y35A_EMMC_PRAM_GUARD_H
#include <stdint.h>

namespace y35a_emmc_guard {

static constexpr uintptr_t kPramBase = 0x859e0000;
static constexpr uintptr_t kClearBytes = 0x11000;
static constexpr uintptr_t kRingHdrOff = 0x1000;
static constexpr uintptr_t kStampOff = 0xF000;
static constexpr uint64_t kEarlylogMagic = 0x32474F4C59524C45ULL; // "ELRYLOG2" little-endian
static constexpr uint64_t kConsoleRingMagic = 0x314E4F4341353359ULL; // "Y35ACON1" little-endian
static constexpr uint64_t kBootShimMagic = 0x32554E5835333359ULL; // "Y35AXNU2" little-endian

static_assert(kRingHdrOff + 8 <= kClearBytes, "ring header must sit inside the cleared window");
static_assert(kStampOff + 8 <= kClearBytes, "shim stamp page must sit inside the cleared window");

enum Verdict {
  kAllow = 1,
  kRefuseRing = 0,
  kRefuseShimStamp = -1,
  kRefuseNoAck = -2,
};

// pram_base points at the physical pram window. acknowledged is the explicit
// standalone-probe switch: -DY35A_EMMC_PROBE_ALLOW_PRAM=1 at compile time, or
// a linked object defining y35a_emmc_probe_allow_pram = 1.
static inline int check(uintptr_t pram_base, bool acknowledged)
{
  const uint64_t ring = *(volatile uint64_t *)(pram_base + kRingHdrOff);
  if (ring == kEarlylogMagic || ring == kConsoleRingMagic) return kRefuseRing;
  const uint64_t stamp = *(volatile uint64_t *)(pram_base + kStampOff);
  if (stamp == kBootShimMagic && !acknowledged) return kRefuseShimStamp;
  if (!acknowledged) return kRefuseNoAck;
  return kAllow;
}

} // namespace y35a_emmc_guard
#endif
