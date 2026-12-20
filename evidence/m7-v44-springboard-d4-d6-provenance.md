# M7 v44 SpringBoard Depth 4 to Depth 6 Layer Tree Dump Provenance

## Purpose

M7 v43 (`d5b28be72af4d225b798eba4ee3cb0d1a33cf314596aa03d397af408a86b34b1`) proved that the `backboardd` boot overlay (`ci=2`, `lvl=2999.0f`) already has opacity 0 on both `_backgroundLayer` and `_contentLayer`. The solid black frame (`updb8=0x10`, `fullNz=0`, `why=2`) originates inside `SpringBoard` (`ci=1`, `pid=35`, `lvl=0.0f`), where `d=2 j=0` has solid black background `(0, 0, 0, 1.0)` and `d=3 j=0` (`ptr=0x10135ff00`) holds 12 sublayers that M7 v43 stopped before descending into.

M7 v44 keeps the entire v43 patch chain (orders 0 through 91, 92 patches) unchanged byte for byte, keeps Stage 1 DisplayBundle run `50571724021` (`libQcomDisplay.a` sha256 `6f13853bdb977d3036e8078f5dfdef22f7ecbef43b97011a93ce7a981e322ab7`) unchanged, and appends order 92 `patches/xnu/native-y35a-cur-bt-v4.patch` (sha256 `941efd4841d30e9bd9f692164d7991a3e6b1439fb636dffd8df5755a8df441a5`, 93 patches total).

## Order 92 Changes

File modified: `osfmk/kern/kern_stackshot.c` (read-only diagnostic helper `y35a_cbt_log_layer` and `y35a_log_cur_bt`).

1. `y35a_cbt_log_layer` now takes parent index `p` and shared-region `slide`, returns the layer `opacity` byte (0 when skipped or empty), and reads these verified QuartzCore 16G102 `CA::Render::Layer` offsets: flags `+0x08`, `bg_rgba` `+0x10`, opacity u8 `+0x20`, bitfields `+0x24`, bounds width and height `+0x50` and `+0x58`, contents `+0x60` (plus vtable `+0x00` unslid against `slide`, and `LayerHost` fields `+0x0c` and `+0x10`), sublayers array `+0x68` (count `+0x0c`, items `+0x10`), and `ext` `+0x78` (animations `+0x08`).
2. `y35a_log_cur_bt` increases the line budget `y35a_lrem` from 48 to 96 and walks only `ci=1` (`SpringBoard`) on the first `swp2` (`why=2`) swap: depths 0 through 3 (`j < 2` each), then pass 1 dumps all up to 16 `d=4` windows under `d=3`, and pass 2 descends into `d=5` (`j5 < 6`) and `d=6` (`j6 < 4`) for every `d=4` window whose opacity is greater than 0 and whose child count is greater than 0.

## Verification

- `git apply --check --verbose --whitespace=error-all patches/xnu/native-y35a-cur-bt-v4.patch` on post-order-91 `osfmk/kern/kern_stackshot.c`: passed.
- `patch --dry-run -F 0 -p1` on post-order-91 `osfmk/kern/kern_stackshot.c`: passed.
- `xcrun clang -arch arm64 -fsyntax-only -Wall -Wextra -Werror -Wformat=2 -Wno-unused-parameter` on extracted block with `/tmp/w90-harness/shim.h`: passed with zero warnings.
- Stage 2 CI run ID: `50606467738` (head commit `6700fef7158991565e36778aa3fe08d3f320aaf4`, `kernel_static_verification` passed).
- Kernel sha256: `323c15bf2f721432da83b5e17a3b8ced6a8fd5932cfca81dc8ec63ea10a99ea6`.
