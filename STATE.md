# UniXNU Y35A state

Updated: 2026-11-29T16:52:16Z
Goal: iOS 12.4.1 on vivo Y35A to launchd, then interactive SpringBoard and driver matrix. D1/D2/D3: NOT_MET.
Active branch: `codex/unixnu-ci-package-v2`; local implementation commits `800096316413ce7d640828f5d80a0b01355da55d` and `0c6877d212a6d55c7950e9b2d9f93a8aa29622f4` are not yet pushed; origin is still `a942506b1123f5a88851aad6ba34897f41a1da05`.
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

Current-source package producer run `46272836501` and same-source stock-QCDT TF intermediate run `46277622766` succeeded on `a942506b1123f5a88851aad6ba34897f41a1da05`. TF intermediate ID `15316094786`, digest `sha256:0d58d547aeed6266dd43f4e892a8f040f57f00b1cd19405a5d7c460e889b8fb4`; stock boot SHA-256 `92611f876a022fb5af1138f0591f5dafe2b359a226b2f0b28d292211f2fec012`; extracted QCDT SHA-256 `4e717950b65b1a65a3071d8935f9aa5e47e595ec6df9d80679d306a68342c010`.

Final consumer `46278152005` succeeded and uploaded diagnostic ID `15316769088`, digest `sha256:5007af4f759ac9ac5f8fc773f1846df0fc55572d6f736cbb2b2695e2e8ac0540`, inner APFS image SHA-256 `ad45c7cf3531e00f6a3a18c2c337d4c2bd70034c31836ff8a74b734b971c27c8`. It used old native run `46086948983` from `332843f…`, not `a942506`; its link input was only `libQcomSdcard.a` and it contains zero `_native_sdcc_*` symbols. Do not reuse it as current-source kernel.

Two WIP commits, `800096316413ce7d640828f5d80a0b01355da55d` and `0c6877d212a6d55c7950e9b2d9f93a8aa29622f4`, stage a single `libQcomStorage.a` containing shared IOStorage objects plus QcomSdcard and QcomSdcc. The bundle contract binds ordered roles, producer code hashes, source/object/compile-report hashes, combined-object bytes, archive members and payload. No Actions verification has been run for these commits; source hashes are pending. Next: push the staged commits, run the R208 `audit_only` workflow input, pin its actual hashes, then run the normal dual-driver producer. Rebind its exact artifact in the fallback-v3 manifest before one `execute=true` native build on the package source commit. Package only that exact native artifact. `device_run_allowed=false`; no device or persistent write.
