# UniXNU Y35A state

Updated: 2026-11-30T07:00:25Z
Goal: iOS 12.4.1 on vivo Y35A to launchd, interactive SpringBoard and driver matrix. D1/D2/D3: NOT_MET.
Branch: `codex/unixnu-ci-package-v2`; pushed tip `90b3b5753621c9f64027d90e6954fe7097802fd6`; package mirror fallback and native driver-artifact rebind are uncommitted.
Repository: PUBLIC by user instruction; keep it PUBLIC.
Device: not queried or operated; `device_run_allowed=false`; persistent writes: none.
Build/test/package policy: GitHub Actions only; no local UniXNU validation or build.
`/Volumes/Mobile` exact known paths may be read only; no broad scan or write.

## Current evidence

- Exact stock boot is present at the user-identified path and its tracked Git copy matches: 67,108,864 bytes, SHA-256 `92611f876a022fb5af1138f0591f5dafe2b359a226b2f0b28d292211f2fec012`. Actions `46323458287` already extracted stock QCDT SHA `4e717950b65b1a65a3071d8935f9aa5e47e595ec6df9d80679d306a68342c010`; no re-intake is needed.
- Phase-A patch/verifier/provenance/manifest pins were reported by Actions host-validation `46363709695`; the same exact pins were reapplied and re-audited by `46366811219`.
- R208 run `46368249802` passed the full offline job and uploaded `r208-native-storage-drivers-46368249802`, artifact ID `15352978909`, digest `sha256:7ecd1e07b9bf24ea079aacc72a4f475a77df6f3ce0074a91ee64dcf04420ed57`. It compiled both QcomSdcard and QcomSdcc and combined them into `libQcomStorage.a`, SHA `f4a0027dbcd788492d988e47aa50465cb533c5260c880d59f1b5e2ddd37fc4ec`, size 238,552 bytes. Combined object SHA `8da1f84831b26db8de7f5566c5e321c1539dfa6a7a084269fe6e9a81bf886522`, size 213,063 bytes.
- Package run `46368249782` failed before contracts in `Install hash-pinned legacy LZSS decoder`: Tsinghua mirror timed out on `setuptools==72.2.0`; all later steps/jobs were skipped. No package artifact was produced.
- Current uncommitted change adds a mirror-first, bounded official-PyPI fallback for the same `--require-hashes` requirements in both validate/package jobs, a contract test, L-31, and rebinds the native manifest to same-SHA R208 artifact `15352978909`. This workflow/native-plan input change is not yet Actions-validated.

## Next actions

1. Push the mirror fallback and current driver-artifact binding; require package validation to pass dependency install, contracts and exact-source apply at the new SHA.
2. Run native `execute=false` plan at that SHA; require a successful `ok=true` plan consuming artifact `15352978909`.
3. Run one `execute=true` native build on the same SHA, then verify the kernel artifact and consume it in prelink.
4. Continue linked root selection, APFS provider, `/private/var` mount and eMMC fallback. Device remains untouched and `device_run_allowed=false`.

All candidate outputs remain offline-only and unqualified. No Y35A launchd/SpringBoard evidence exists; keep `device_run_allowed=false`.
