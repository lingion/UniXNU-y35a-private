# M7 v48: can_update_ Gate Probe Provenance

## Purpose

`IOMFBDisplay::can_update_(bool)` is the function that decides whether QuartzCore
submits a frame at all. On this board backboardd completes two real swaps and
then stops; SpringBoard opens the display, probes it, and closes again without
ever reaching SwapBegin. The driver side is fully correct (every selector
returns 0, SwapWait never times out after the v47 fixes, vsync ticks reach
cnt=14336), so the stop happens inside QuartzCore.

`can_update_` in the 16G102 QuartzCore (`0x185491534`) reads three display words
the dumper has never captured:

- `+0x608`, the high half of the 64-bit layout word. `0x185491584` tests bit 33
  (`tbz x9, #0x21`), which lives in this half. v47 reads only the low half at
  `+0x604`.
- `+0x2fc`, the pending swap id. `0x185491588` loads it and `0x18549158c`
  requires it non-zero before the function will call SwapWait.
- `+0x25c`, the gate at `0x1854915fc`. When it is zero the function branches to
  `0x1854917e0` and the update path is not entered.

Without these three values the stop can only be guessed at. This patch makes
them measurable.

## Chain

v48 keeps the v47 chain (orders 0..96, 97 patches) unchanged and appends:

- order 97 `patches/xnu/native-y35a-cur-bt-v8.patch`
  (sha256 `4e67dbf03da8d72cd03828fab9c3beaafe23ab12569737f51d13c98384410e7a`)

98 patches total. The display driver stays on the swapId-predicate bundle
(`r208-display-bundle-50807185613`).

## Order 97 Changes

File modified: `osfmk/kern/kern_stackshot.c`. Nothing else moves.

1. One declaration beside the v47 locals:
   `uint32_t y35a_d608 = 0, y35a_d2fc = 0, y35a_d25c = 0;`
2. Three reads inside the existing `if (y35a_disp != 0)` guard, after the v47
   `+0x1a0` read, from the same `y35a_disp` pointer: `+0x608`, `+0x2fc`, `+0x25c`.
3. The `y35a_swpx:` format gains three fields at the end:
   `... d1a0=0x%x d608=0x%x d2fc=0x%x d25c=0x%x`
   with the three arguments appended in the same order.

Every existing field keeps its name and position. The prefix through
`d1a0=0x%x` is byte-identical to v47.

## Interpretation

- `d608` bit 1 (bit 33 of the 64-bit word) clear: `can_update_` skips the
  pending-swap wait at `0x185491584` and goes straight to the `+0x25c` gate.
- `d2fc == 0`: no swap is pending, so the wait at `0x185491598` is skipped.
- `d25c == 0`: the function branches to `0x1854917e0` and never enters the
  update loop. This is the most likely reason backboardd stops after two swaps.

## Verification

Offline on the post-order-96 source:

- `xcrun clang -fsyntax-only -Wall -Wextra -Werror -Wformat=2
  -Wno-unused-parameter -include /tmp/w90-harness/shim.h` on the extracted
  block: zero diagnostics.
- Negative control: removing the `d2fc` argument makes clang report
  `-Wformat-insufficient-args`, so the format check is live.
- `tests/test_y35a_v48_bringup_contract.py`: 10 passed, 3 skipped (the kernel
  check waits on Stage 2).
- `tests/test_compile_r208_display_bundle.py` and
  `tests/test_y35a_tf_emmc_root_fallback_v3_patch.py` with `-k 'not v4'`:
  25 passed, 59 subtests passed.

Offline-built. Not device-boot validated.
