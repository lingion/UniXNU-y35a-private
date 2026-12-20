# M7 v47 Display Layout Word Diagnostic Provenance

## Purpose

The swap that carries real SpringBoard pixels reaches the QcomDisplay driver with
`valid[0]` equal to zero, and the driver then removes the only layer and skips
compositing. A prior read-only analysis traced that zero to the display layout
word at `IOMFBDisplay + 0x604`: `IOMFBDisplay::finish_update` at `0x185488230`
stores `valid[0] = layout & 0xf5` at `0x18548856c`, and bit 0 of that word is the
only bit that survives the mask. With the word at `0x540100` the store writes
zero. No instruction inside `finish_update` sets bit 0.

Two causes remain possible and they need different fixes:

1. The layout word never gained bit 0, so the display never reached its ready
   state on this board.
2. The layout word has bit 0 at dump time, and the zero is written after it is
   read, so the defect sits between `0x1854881a8` and `0x18548856c`.

One 32-bit read discriminates them. M7 v47 adds exactly that read.

## Chain

M7 v47 keeps the entire v46 patch chain (orders 0 through 95, 96 patches)
unchanged byte for byte, keeps Stage 1 DisplayBundle run `50571724021`
(`libQcomDisplay.a` sha256
`6f13853bdb977d3036e8078f5dfdef22f7ecbef43b97011a93ce7a981e322ab7`) and the
display driver pins unchanged, and appends one patch, 97 patches total:

- order 96 `patches/xnu/native-y35a-cur-bt-v7.patch`
  (sha256 `bf0d1fd70127b4cf524c5bd97d2c63334e9f3e3dbeb5eb962e10d84783d20da4`)

## Order 96 Changes

File modified: `osfmk/kern/kern_stackshot.c`. Nothing else moves.

1. Two locals are added beside the four display words the `y35a_swpx` block
   already holds:
   `uint32_t y35a_d604 = 0, y35a_d1a0 = 0;`
2. Inside the existing `if (y35a_disp != 0)` guard, two reads are added after the
   existing `+0x450` read:
   - `y35a_cbt_read(y35a_disp + 0x604ULL, &y35a_d604, sizeof(y35a_d604))`
   - `y35a_cbt_read(y35a_disp + 0x1a0ULL, &y35a_d1a0, sizeof(y35a_d1a0))`
3. The `y35a_swpx:` format gains two fields at the end:
   `... d450=0x%x d604=0x%x d1a0=0x%x`
   with the two arguments appended in the same order.

Every existing field keeps its name and position. The prefix through
`d450=0x%x` is byte-identical to v46, so any consumer that matches the earlier
text still matches. Every offset order 95 reads is kept exactly as it was. The
display pointer is the same `y35a_disp` the block already obtained from
`CA::WindowServer::Server + 0x58`; no new pointer chase is introduced.

## Why these two words

- `IOMFBDisplay + 0x604` is the layout word `finish_update` reads once and keeps
  in `x25` (`0x185488138`, `0x185488140`, `0x185488144`). Its low 16 bits sit at
  `0x604` and the high 16 at `0x608`, assembled with `bfi` at `0x185488144`.
  Reading the 32-bit half is enough for bit 0.
- `IOMFBDisplay + 0x1a0` is the mode-state word the layout code compares against
  at `0x185488150` (`and w9, w9, #0x8`), and it is also the source of the bit 6
  rewrite at `0x185488184` to `0x185488194`. It tells whether the mode the layout
  describes is the mode the display is in.

## Interpretation

- `d604` bit 0 clear: cause 1. The next step is the writer of the layout word on
  the mode-set path, not the swap parser and not QuartzCore.
- `d604` bit 0 set: cause 2. The next step is the span between the layout read
  and the valid store inside `finish_update`.

Neither fix is applied here. This patch only makes the reading possible.

## Verification

Offline, on a tree carrying orders 1 through 95:

- Reconstructed the post-order-95 source from `/tmp/w93-build/post-v4.c` with
  `patches/xnu/native-y35a-cur-bt-v5.patch` then
  `patches/xnu/native-y35a-cur-bt-v6.patch` (`patch -F 0 -p1`, both exit 0).
- `git apply --check --verbose --whitespace=error-all` on the new patch against
  that tree: exit 0.
- `patch --dry-run -F 0 -p0`: exit 0.
- `xcrun clang -arch arm64 -fsyntax-only -Wall -Wextra -Werror -Wformat=2
  -Wno-unused-parameter -include /tmp/w90-harness/shim.h` on the extracted y35a
  block, from the `Y35A_CBT_NF` define to the `#else /* !XNU_Y35A_A53` line:
  zero diagnostics.
- Negative control on the same block: removing one argument makes clang report
  `-Wformat-insufficient-args`, so the format check is live, not vacuous.
- `tests/test_y35a_v47_bringup_contract.py`: 12 passed, 1 skipped (the kernel
  check waits on Stage 2).
- `tests/test_compile_r208_display_bundle.py` and
  `tests/test_y35a_tf_emmc_root_fallback_v3_patch.py` with `-k 'not v4'`:
  25 passed, 58 subtests passed.

Offline-built. Not device-boot validated.
