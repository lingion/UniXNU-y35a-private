# UniXNU Y35A state

Updated: 2026-12-01T10:45:14Z
Goal: iOS 12.4.1 on vivo Y35A to launchd, interactive SpringBoard and driver matrix. D1/D2/D3: NOT_MET.
Branch: `codex/unixnu-ci-package-v2`; remote SHA `2a4768189a60884c2f1ebcd1323a6a6105026814`; three manifest edits and status/lesson sync are local and uncommitted.
Repository: PUBLIC by user instruction; keep it PUBLIC.
Execution: all UniXNU builds/tests/gates/packages only in GitHub Actions. No device/TF/USB/fastboot/adb/serial/persistent write; `device_run_allowed=false`.
Stock boot: exact Mobile path exists, 67,108,864 bytes, SHA `92611f876a022fb5af1138f0591f5dafe2b359a226b2f0b28d292211f2fec012`; current GitHub contents API confirms same tracked path/size. Run `46323458287` extracted QCDT SHA `4e717950b65b1a65a3071d8935f9aa5e47e595ec6df9d80679d306a68342c010`.
R208 run `46625987727` on this SHA: source-hash audit and offline job success; both storage objects compiled and unified `libQcomStorage.a` uploaded. Artifact `15474469075`, digest `sha256:48f73448c12123188a2b2950ee4afcc2afd37512e40cbbac5b54e9356c2de257`; internal archive SHA `f4a0027dbcd788492d988e47aa50465cb533c5260c880d59f1b5e2ddd37fc4ec`, size 238,552; bundle manifest SHA `f760268d1923f4e19333051b159c195b9b347a582bbde2587a1fb2b356408463`.
Package validation `46625987764`: `validate` success; all artifact-producing jobs skipped. APFS provider v2 exact-source apply passed; fallback-v3 exact apply not run because pins were pending at dispatch.
Local manifest edits bind the Phase-A/provider/static-verifier pin values from the exact-SHA Actions audit and update driver artifact identity to `46625987727`; not yet Actions-validated. No native build exists on current SHA. The prior kernel at `f53d41c` is not reusable for this provider-v2 candidate.
Next: commit/push the reconciled metadata and this state; run Actions host/package validation and exact-SHA R208 source audit; refresh all changed `source_files` pins from that audit artifact; require exact fallback/provider source gates and full R208 validation before `execute=true` native build.
Root mount, real eMMC APFS UUID/fallback, `/private/var`, physical card binding, package qualification and D1/D2/D3 remain open. No device permission is active.
