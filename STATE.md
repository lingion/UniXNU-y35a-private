# UniXNU Y35A state

Updated: 2026-11-29T12:57:23Z
Goal: iOS 12.4.1 on vivo Y35A to launchd, then interactive SpringBoard and driver matrix. D1/D2/D3: NOT_MET.
Active branch: `codex/unixnu-ci-package-v2`, HEAD `e5d5f5145d7b2424b60bbc81bd6bb16f006868f6`.
Repository visibility: PUBLIC, verified by GitHub API.
Device: not queried or operated; `device_run_allowed=false`; persistent writes: none.
Local UniXNU build/test/static gates forbidden. `/Volumes/Mobile` forbidden; `/Volumes/Portable` is temporary artifact staging only.

## Latest CI evidence

- Native fallback-v3 run `46086948983` succeeded on commit `332843f94ee4eb5cb541a5b956f1c75ba3172eb8`; kernel artifact ID `15239965878`, digest `sha256:f388776022526f45628e1d7593adc247a97198eabfbc4a1dece5782402ab5578`; kernel SHA-256 `ca948860a1e99542d2e4d8e45498a45ecbf1b454d64d672f124415504fdc0137`.
- Fallback-v3 source package run `46264024745` succeeded on current commit; RAM artifact ID `15311024334`, digest `sha256:77f7df35e9fb9db1af87f75d498404694db986683014cf361b4dd52804a072dd`; root-tree ID `15310754075`, digest `sha256:cf01e8924825ba9204cf987b02a4f7084c6545855e31628e0e8e5173e2336b9e`.
- Same run produced the stock-QCDT TF intermediate: ID `15311580300`, digest `sha256:ee408f867c23b60cbc7d03c93887733f7c6076ae1ca0381e81040bf20ad3aaf3`.
- Final package consumer `46264620802` succeeded and uploaded `y35a-tf-root-diagnostic-46264620802`, ID `15311685750`, digest `sha256:bf66fbcfc9b5bbb92f2a99264f00cbc0eab8d3322a1018d87c716b709d41dc54`.
- Stock boot is tracked at `evidence/y35a-20261102/stock-boot.img`, 67,108,864 bytes, SHA-256 `92611f876a022fb5af1138f0591f5dafe2b359a226b2f0b28d292211f2fec012`; extracted stock QCDT SHA-256 is `4e717950b65b1a65a3071d8935f9aa5e47e595ec6df9d80679d306a68342c010`.

## Current boundary

The final artifact is hash-closed but explicitly diagnostic: `bootable=false`, `runtime_qualified=false`, `device_run_allowed=false`, `runtime_selection_status=unverified`, and `emmc_fallback_status=unavailable-no-eMMC-APFS-root-UUID`.

Next: link and verify TF `IOFindBSDRoot`/`vfs_mountroot` selection, `/private/var` mount behavior, eMMC UUID/fallback paths, package/probe gates, and only then design a single device MVE. Do not access the device, TF, USB, `/Volumes/Mobile`, or persistent partitions.
