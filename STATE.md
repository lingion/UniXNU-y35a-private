# UniXNU Y35A state

Updated: 2026-12-01T11:31:29Z
Goal: iOS 12.4.1 on vivo Y35A to launchd, interactive SpringBoard and driver matrix. D1/D2/D3: NOT_MET.
Branch: `codex/unixnu-ci-package-v2`; remote SHA `ec97d5623be46de43ad523f3c278946f717f75f7`; local commit `7272a1d` contains pin-audit fix/test, not yet pushed; state sync remains uncommitted.
Repository: PUBLIC by user instruction; keep PUBLIC. All UniXNU build/test/gate/package only in GitHub Actions.
Device: not operated; `device_run_allowed=false`; persistent writes: none.
Stock boot `/Volumes/Mobile/unixnu-research/evidence/y35a-20261102/stock-boot.img`: 67,108,864 bytes, SHA `92611f876a022fb5af1138f0591f5dafe2b359a226b2f0b28d292211f2fec012`; current GitHub Contents API confirms tracked path/size. Run `46323458287` extracted QCDT SHA `4e717950b65b1a65a3071d8935f9aa5e47e595ec6df9d80679d306a68342c010`.
R208 driver bundle run `46625987727` passed on parent SHA `2a47681`; artifact `15474469075`, digest `sha256:48f73448c12123188a2b2950ee4afcc2afd37512e40cbbac5b54e9356c2de257`; internal archive SHA `f4a0027dbcd788492d988e47aa50465cb533c5260c880d59f1b5e2ddd37fc4ec`.
Package run `46631767037` on ec97d56: validate success, all artifact jobs skipped; fallback-v3 and APFS provider v2 exact source gates both passed. No native build/package on ec97d56.
Host run `46631766349`: tracked-text check passed; fallback-v3 pin audit failed because audit helper rejects source-bound pins. Local commit `7272a1d` adds pending audit, bound verification and stale bound pin rejection; it is not yet pushed or Actions-validated. No local validation was run.
R208 audit-only run `46631765888` passed; source-hash artifact `15478654756`, digest `sha256:c6b0d7ce8b119cd161cf51e16f9f12db06a2611ce261b98459b951347f8e270a`; exact artifact values were used to refresh the R208 source map.
Local native manifest edit now binds exact-SHA R208 artifact `15480347943` from run `46634893644` (same source SHA `2dc124d`); this metadata change is uncommitted and awaits its own exact-SHA audit. Next: push the binding and state, refresh source pins from the new SHA audit, require host/package/R208 gates, then dispatch `execute=true` native build with the exact bound bundle.
Root selection runtime, TF card binding, APFS root/Data mount, eMMC APFS UUID/fallback, SpringBoard/touch and D1/D2/D3 remain unqualified. No active device permission.
