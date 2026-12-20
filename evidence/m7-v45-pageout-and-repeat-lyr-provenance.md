# M7 v45 Page-Shortage Kill Switch and Repeated Layer Tree Dump Provenance

## Purpose

M7 v44 (`323c15bf2f721432da83b5e17a3b8ced6a8fd5932cfca81dc8ec63ea10a99ea6`) dumps the
`SpringBoard` (`ci=1`) `CA::Render::Layer` tree once, on the first `swp2` (`why=2`)
swap, with a 96-line budget. It shows the black background at depths 2 and 3 on that
first frame, but it cannot say whether the tree fills in on later frames. Separately,
the bringup kernel boots with the root volume on HFS over a slow Android-backed block
device. When the external pager is throttled there, the stock `vm_pageout_scan` code
counts the throttling as a page shortage and asks jetsam to kill the largest process,
which on a healthy system is `SpringBoard`.

M7 v45 keeps the entire v44 patch chain (orders 0 through 92, 93 patches) unchanged
byte for byte, keeps Stage 1 DisplayBundle run `50571724021`
(`libQcomDisplay.a` sha256
`6f13853bdb977d3036e8078f5dfdef22f7ecbef43b97011a93ce7a981e322ab7`) unchanged, and
appends two patches, 95 patches total:

- order 93 `patches/xnu/native-y35a-pageout-shortage-fail-closed-v1.patch`
  (sha256 `adbf0c0c9329f2791379565b636a018b82c01c110376e22775fd31c568fc114e`)
- order 94 `patches/xnu/native-y35a-cur-bt-v5.patch`
  (sha256 `cc2e4cbb70f47ba9cbc2d55d3a26c4dcc7b7f39099538c6ad502daa30950f0ae`)

## Order 93 Changes

File modified: `osfmk/vm/vm_pageout.c` (no earlier patch touches this file, so its
post-order-92 content is the pristine tree file).

1. A new compile-time switch `#define VM_PAGEOUT_SHORTAGE_KILL 0` sits at the top of
   the file next to the `VM_PAGEOUT_*` tunables (the `VM_PAGEOUT_DEBUG` macro itself
   lives in `vm_pageout.h`; the switch is a value toggle for `vm_pageout.c`, so it
   goes with that file's own defines).
2. In `vm_pageout_scan`, the block that fires when
   `vm_pageout_inactive_external_forced_reactivate_limit` reaches zero keeps the limit
   recomputation common, then splits on `#if VM_PAGEOUT_SHORTAGE_KILL`:
   - the true arm is the original body byte for byte: the assert, `vm_object_unlock`,
     `object = VM_OBJECT_NULL`, `vm_page_unlock_queues`, the two
     `VM_DEBUG_CONSTANT_EVENT` calls, the `memorystatus_kill_on_VM_page_shortage(FALSE)`
     call, and `vm_page_lock_queues` plus `delayed_unlock = 1`;
   - the false arm holds only a comment and the single statement
     `force_anonymous = TRUE;`. The comment explains that the root volume is HFS on a
     slow Android-backed block device, so a throttled external pager is not memory
     pressure.
3. The file still contains exactly one
   `memorystatus_kill_on_VM_page_shortage(FALSE)` call (line 3113 of the patched
   file), and `force_anonymous` is already in scope in `vm_pageout_scan` (declared at
   line 1839).

## Order 94 Changes

File modified: `osfmk/kern/kern_stackshot.c` (`y35a_log_cur_bt`).

1. The one-shot `y35a_lyr_done` flag is replaced by a static round counter
   `y35a_lyr_round`. The dump gate becomes
   `b == 2U && a <= 8U && y35a_lyr_round < 6U`, so the dump fires on every `why=2`
   swap whose swap number `a` is at most 8, up to six rounds total.
2. Each round gets a fresh line budget: `y35a_lrem = 96` for round 1 and `40` for
   later rounds.
3. Before each dump, one header line is printed with the format string
   `y35a_lyr_begin: swap=%u round=%u ctxn=%llu`.
4. The per-layer line format is unchanged from v44, and no offset the dumper reads
   changes.

## Verification

Run against a tree holding the post-order-92 content of both files (post-order-92
`kern_stackshot.c` from `/tmp/w93-build/post-v4.c`; `vm_pageout.c` from the pristine
tree at `/private/tmp/w89-v41-kxnu/osfmk/vm/vm_pageout.c`).

- `git apply --check --verbose --whitespace=error-all` order 93: `Checking patch
  osfmk/vm/vm_pageout.c...`, exit 0.
- `git apply --check --verbose --whitespace=error-all` order 94: `Checking patch
  osfmk/kern/kern_stackshot.c...`, exit 0.
- `patch --dry-run -F 0 -p1` order 93: `patching file 'osfmk/vm/vm_pageout.c'`,
  exit 0.
- `patch --dry-run -F 0 -p1` order 94: `patching file 'osfmk/kern/kern_stackshot.c'`,
  exit 0.
- Negative control: order 94 against the pristine (pre-y35a) `kern_stackshot.c` fails
  with `patch does not apply`, confirming the check is meaningful.
- Order 94 syntax check: extracted the block from `#define Y35A_CBT_NF` to the line
  beginning with `#else /* !XNU_Y35A_A53`, then
  `xcrun clang -arch arm64 -fsyntax-only -Wall -Wextra -Werror -Wformat=2
  -Wno-unused-parameter -include /tmp/w90-harness/shim.h`: exit 0, zero warnings. A
  deliberate `%llu` to `%u` format change fails under the same flags, so the check is
  live.
- Order 93 textual proof: the full patched file has one
  `memorystatus_kill_on_VM_page_shortage(FALSE)` call; the `#else
  /* !VM_PAGEOUT_SHORTAGE_KILL */` arm contains `force_anonymous = TRUE;`.
- Order 93 balance: with the switch emulated at 1 and at 0, the edited block is brace,
  paren and bracket balanced (0/0/0), the switch-at-1 arm has one
  `memorystatus_kill_on_VM_page_shortage(FALSE)` call, and the switch-at-0 arm has
  zero such calls and one `force_anonymous = TRUE;`. Each arm also parses cleanly
  under `clang -fsyntax-only -Wall -Werror` against stub declarations.
- Order 94 behavior: a standalone mirror of the round gate fires on swaps 0 through 5
  with budgets 96 then 40 and stops after six rounds, ignoring swaps above 8.
- `validate_native_provenance` on the v45 manifest: passed.

Stage 2 CI run ID and kernel sha256 are filled in by the follow-up pin commit once the
build finishes.
