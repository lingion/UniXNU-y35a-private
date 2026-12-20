# M7 v46 Full Sibling Layer Walk Provenance

## Purpose

The `y35a_lyr` diagnostic in `osfmk/kern/kern_stackshot.c` dumps a
`CA::Render::Layer` tree for the `backboardd` compositor. Through v45 (order 94,
`patches/xnu/native-y35a-cur-bt-v5.patch`) the walk followed only the first child
at every level, with a small fixed fan-out below that, and it printed the bounds
width and height but never the layer position and never the flag bits.

Two independent analyses agreed on the consequence:

- Context index 1 (`SpringBoard`, pid 35) has 12 children under the depth 3 node,
  but only the first child of each parent was printed.
- The measured depth 4 layers all look empty (contents null, one child, that child
  empty). That is an artefact of the one-chain walk, not of the tree.

M7 v46 keeps the entire v45 patch chain (orders 0 through 94, 95 patches) unchanged
byte for byte, keeps Stage 1 DisplayBundle run `50571724021` (`libQcomDisplay.a`
sha256 `6f13853bdb977d3036e8078f5dfdef22f7ecbef43b97011a93ce7a981e322ab7`) and
the display driver pins unchanged, and appends one patch, 96 patches total:

- order 95 `patches/xnu/native-y35a-cur-bt-v6.patch`
  (sha256 `e30b58a94e6789bec890704e1a8e808655ce0fbbc2030a19c26b367d5befb627`)

## Order 95 Changes

File modified: `osfmk/kern/kern_stackshot.c`. Nothing else moves.

### Layer line additions

1. Two position doubles are read as raw 64-bit words at `layer + 0x28` and
   `layer + 0x30` and printed as hex like the existing width and height.
2. The 64-bit word already read at `+0x24` is decoded into three booleans: bit 24
   is `hid` (hidden), bit 31 is `opq` (opaque), bit 29 is `msb` (masksToBounds).
3. Every existing field keeps its name and order. The new format string is
   `y35a_lyr: ci=%u d=%u p=%u j=%u ptr=0x%llx fl=0x%x lb=0x%llx op=%u bg=%x,%x,%x,%x cnt=0x%llx cvt=0x%llx cid=0x%x/%x sub=%u anim=0x%llx w=0x%llx h=0x%llx px=0x%llx py=0x%llx hid=%u opq=%u msb=%u`
   followed by a newline. The prefix through `h=0x%llx` is byte-identical to v45,
   so the existing contract test strings still match the binary.
4. Every offset read that order 94 performs is kept exactly as it was.

### Walk

1. Two constants sit next to `Y35A_CBT_FP_SPAN`:
   `#define Y35A_LYR_MAXD 7U` and `#define Y35A_LYR_SIBS 20U`. Depth 0 is the
   root layer.
2. One helper, `y35a_cbt_walk(ci, layer, depth, parent, index, slide, &rem)`,
   prints one layer, then recurses over every child of that layer, in item order,
   up to `Y35A_LYR_SIBS` children per parent.
3. The single-chain nested loop in `y35a_log_cur_bt`, including its `y35a_ci == 1`
   special case, is removed. For every attached context with a non-zero
   `rooth`, the root layer is read at `rooth + 0x18` and `y35a_cbt_walk` is called
   once with depth 0.
4. Before each walk, one line is printed with the format
   `y35a_ctx_walk: swap=%u ci=%u pid=%u rooth=0x%llx lrem=%u`, which costs one line
   of the budget.
5. The v45 round mechanism is kept: `y35a_lyr_round` gates the dump to the first
   six `why=2` swaps with swap number `a` at most 8, the `y35a_lyr_begin:` header is
   kept, and the line budget `y35a_lrem` is 96 for round 1 and 40 after.

## Termination

Depth cap: `Y35A_LYR_MAXD` = 7. Sibling cap: `Y35A_LYR_SIBS` = 20 per level.
Both gate the recursive call:

- the helper returns early when `depth > Y35A_LYR_MAXD`, and again when
  `depth >= Y35A_LYR_MAXD`, so it only descends from depths 0 through 6 and a child
  is only visited at depth at most 7;
- the child loop condition is `k < Y35A_LYR_SIBS && k < subn && *rem > 0`, so at
  most 20 recursive calls are made per parent, and the loop stops as soon as the
  shared line budget is exhausted;
- every recursive call consumes one line from `*rem`, so the total number of lines
  per round is bounded by the round budget (96 or 40) regardless of the tree.

## Verification

Post-order-94 source: `/tmp/w93-build/post-v4.c` (its content is the post-order-94
`kern_stackshot.c`) was patched with `patches/xnu/native-y35a-cur-bt-v5.patch`
(`patch -F 0 -p1`, exit 0) to produce the post-order-94 file, saved as
`/tmp/w96-build/post-v5.c`. The reverse direction with `patch -R` reproduced the
pre-order-94 file with `y35a_lyr_done` present.

- `git apply --check --verbose --whitespace=error-all` order 95 against the
  post-order-94 tree: `Checking patch osfmk/kern/kern_stackshot.c...`, exit 0.
- `patch --dry-run -F 0 -p1` order 95 against the post-order-94 tree: `patching
  file 'osfmk/kern/kern_stackshot.c'`, exit 0.
- Applying order 95 to the post-order-94 tree and regenerating the diff
  reproduces the checked-in patch exactly (added and removed line sets identical
  to the pre-order-94 and post-order-95 files; hunk headers carry no function
  context and a trailing context line the hand-made patch omits).
- Negative control: order 95 against the pre-order-94 file
  (`/private/tmp/w93-build/a/osfmk/kern/kern_stackshot.c`, the v44 file with
  `y35a_lyr_done`) fails with `6 out of 7 hunks failed while patching`, exit 1,
  so the check is meaningful.
- Order 95 syntax check: extracted the block from `#define Y35A_CBT_NF` up to but
  not including the line beginning with `#else /* !XNU_Y35A_A53`, then
  `xcrun clang -arch arm64 -fsyntax-only -Wall -Wextra -Werror -Wformat=2
  -Wno-unused-parameter -include /tmp/w90-harness/shim.h`: exit 0, zero
  diagnostics (empty output). Live check: a deliberate `%u` to `%llx` change, a
  broken declaration and an unused variable each fail under the same flags.
- Walk termination mirror: a standalone C copy of the helper, where every node
  reports 100 children, was built with `clang -Wall -Werror` and run. With the
  v45 round-1 budget of 96 lines it printed 96 lines, stopped at depth 7 and left
  the budget at 0. With an effectively unbounded budget it terminated on the
  depth cap (maximum depth seen 7, highest sibling index seen 19, which is 20
  siblings).
- Contract test mutation check: the order-95 tests of
  `tests/test_y35a_v46_bringup_contract.py` pass on the real patch (3 passed).
  With the v5 patch substituted, both tests fail (2 failed, 1 passed). With one
  format field renamed (`px` to `qx`) in the v6 patch, the layer-line test fails.
  With the pre-order-94 source as the apply base, the layer-line test fails.
- `validate_native_provenance` on the v46 manifest: passed (covered by
  `tests/test_y35a_v46_bringup_contract.py`).
- `python3 -I -m pytest -p no:cacheprovider -rs
  tests/test_y35a_v46_bringup_contract.py`: 5 passed, 3 skipped (the three kernel
  tests skip because `KERNEL_RUN` is 0 and `KERNEL_SHA` is empty).
- `python3 -I -m pytest -p no:cacheprovider -q
  tests/test_compile_r208_display_bundle.py
  tests/test_y35a_tf_emmc_root_fallback_v3_patch.py -k 'not v4'`: 25 passed,
  57 subtests passed.

Stage 2 CI run ID and kernel sha256 are filled in by the follow-up pin commit once
the build finishes.
