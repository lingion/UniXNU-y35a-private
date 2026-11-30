# UniXNU Y35A state

Updated: 2026-11-30T06:26:08Z
Goal: iOS 12.4.1 on vivo Y35A to launchd, interactive SpringBoard and driver matrix. D1/D2/D3: NOT_MET.
Branch: `codex/unixnu-ci-package-v2`; pushed tip `5033eff724920b0379d56c8bd517188fdb24437b`; current source-pin/test corrections are uncommitted.
Repository: PUBLIC by user instruction; keep it PUBLIC.
Device: not queried or operated; `device_run_allowed=false`; persistent writes: none.
Build/test/package policy: GitHub Actions only; no local UniXNU validation or build.
`/Volumes/Mobile` exact known paths may be read only; no broad scan or write.

## Current evidence

- Exact stock boot is present at the user-identified path and its tracked Git copy matches: 67,108,864 bytes, SHA-256 `92611f876a022fb5af1138f0591f5dafe2b359a226b2f0b28d292211f2fec012`. Actions `46323458287` already extracted stock QCDT SHA `4e717950b65b1a65a3071d8935f9aa5e47e595ec6df9d80679d306a68342c010`; no re-intake is needed.
- Host validation `46363709695` passed at `5033eff`. Actions pin audit reported Phase-A patch `ca9856c120096d64fb100865961239d06f088e29231a93561b7faf264681c49b`, verifier `2a0f4d32de6d2f4107e75435c260baace4f4c1db6b1563cb80b2615c30ae6c3c`, provenance `79606a77a24b66030b7d4a31554f76a705c652b9ae9bdbaea09d4249d5f4ce28`, manifest `7948d9221a1fe14c7ab87838aecafc356a429978b7d21244995a8f719cbf48d9`.
- Package validation `46363709704` passed contract/source-state checks only; package, prelink and TF/APFS execution jobs were skipped.
- R208 run `46363709697` failed one test in `Test native link input binding contracts`; other host/storage contract steps passed, but exact XNU fetch/header/object compilation were skipped. R208 audit artifact `15350988959`, digest `sha256:8a06a60a754119645ca15f6dfb7a50c2fd3a3054505ac335b968832bf0336967`.
- Current uncommitted diff applies the Actions-reported Phase-A pins and fixes the test's shared mutable fixture. It has not yet passed CI. The R208 source manifest still needs hashes from an audit of the next exact commit.

## Next actions

1. Push the current pin/test correction and follow package, host-validation and R208 runs.
2. Refresh R208 source-file hashes only from the new Actions audit artifact, then rerun until the full offline job and exact XNU source apply pass.
3. Run native plan-only, then one exact-SHA `execute=true` build using the hash-bound dual-driver `libQcomStorage.a`; do not reuse old kernel `46344756751`.
4. Consume that exact kernel in prelink and continue root selection, APFS provider, `/private/var` mount and eMMC fallback work.

All candidate outputs remain offline-only and unqualified. No Y35A launchd/SpringBoard evidence exists; keep `device_run_allowed=false`.
