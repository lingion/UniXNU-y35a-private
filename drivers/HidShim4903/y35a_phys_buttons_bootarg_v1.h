// SPDX-License-Identifier: BSD-2-Clause-Patent
// y35a_phys_buttons_bootarg_v1.h
//
// Standalone boot-arg gate for the v120 physical/virtual buttons stack
// (y35a_phys_buttons_core_v2.h + y35a_buttons_bridge_v2.h +
// y35a_vkey_home_hit_v2.h + Y35aPhysButtonsGlue_v2.{h,cpp} +
// Y35aButtonsHwReadAdapter_v1.h). Fixes the MISMATCH flagged in
// AWS-y35a-boot-args-registry-v1.md: "y35a_phys_buttons: NOT a boot-arg.
// No PE_parse_boot_argn call for this string exists anywhere. It is only
// a C++ namespace/header name" -- this file is the first, and only, real
// PE_parse_boot_argn("y35a_phys_buttons", ...) call for that string.
//
// Default-off, same convention as every other WIRED row in that registry
// (y35a_sdcc_gpt_ro's sdccGptRoEnabled() in NativeSdcc.cpp:378, mirrored
// here): absent, a parse failure, or value 0 all keep the gate closed;
// any other parsed value enables it. 17 bare key bytes / 20 with "=1"+sp,
// matching the registry's own byte count for this key.
//
// This header does NOT #include anything from unixnu-ci-package-worktree,
// or from the other v120 buttons prep headers (dependency-free, same
// contract Y35aButtonsHwReadAdapter_v1.h and y35a_phys_buttons_core_v2.h
// hold themselves to): it only reads the boot-arg and returns a bool. The
// call site that wires this gate into HidShimEventService::start() reads
// Y35aPhysButtonsBootArgEnabled() there and, only if it returns true,
// constructs/Configure()/Enable()s a Y35aPhysButtonsGlue with
// y35a_buttons_hw_adapter_v1::ReadTlmmGpio107/ReadPonRtSts8 wired in -- so
// HidShimEventService.cpp itself never needs to spell TLMM, SPMI, PON_,
// kpdpwr, or resin: every one of those keywords stays confined to this
// file's two prep-header neighbors, exactly as y35a_phys_buttons_core_v2.h
// and Y35aButtonsHwReadAdapter_v1.h's own banners already require of
// themselves. This file spells none of them either, and reads no
// register of any kind -- its only side effect is the boot-arg read.
//
// C++11, freestanding-friendly: only <cstddef>, no exceptions, no RTTI,
// no virtual functions, no dynamic allocation -- compiles under arm64
// kernel-style flags (-mkernel -fno-rtti -fno-exceptions) as well as
// ordinary userspace/test builds. See
// AWS-buttons-bootarg-glue-v2-report.md for the verification run.

#ifndef UNIXNU_Y35A_PHYS_BUTTONS_BOOTARG_V1_H_
#define UNIXNU_Y35A_PHYS_BUTTONS_BOOTARG_V1_H_

#include <stddef.h>

namespace y35a_phys_buttons_bootarg_v1 {

// Declared, not defined, here -- the real symbol lives in the XNU kernel
// (same forward-declare convention this project's other WIRED boot-arg
// call sites already use, e.g. NativeSdcc.cpp's sdccGptRoEnabled()). A
// host/unit-test translation unit is free to supply its own definition of
// this exact signature to fake the kernel's boot-arg table.
extern "C" int PE_parse_boot_argn(const char *arg_string, void *arg_ptr,
                                   int max_len);

// Default-off runtime gate for the whole v120 buttons stack. Returns
// true only when the boot-arg is present AND its parsed value is
// nonzero; absent, parse failure, or value 0 all keep the stack dark.
// The only unconditional side effect of calling this is the boot-arg
// read itself -- no MMIO/SPMI touched, no IOLog, no other state changed.
inline bool Y35aPhysButtonsBootArgEnabled() {
  int v = 0;
  return PE_parse_boot_argn("y35a_phys_buttons", &v, sizeof(v)) != 0 &&
         v != 0;
}

}  // namespace y35a_phys_buttons_bootarg_v1

#endif  // UNIXNU_Y35A_PHYS_BUTTONS_BOOTARG_V1_H_
