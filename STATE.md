# UniXNU Y35A state

Updated: 2026-11-30T06:40:30Z
Goal: iOS 12.4.1 on vivo Y35A to launchd, interactive SpringBoard and driver matrix. D1/D2/D3: NOT_MET.
Branch: `codex/unixnu-ci-package-v2`; pushed tip `fe3c5070295b3011759a53ef481bee12f33889ff`; R208 source-hash/SOP corrections are uncommitted.
Repository: PUBLIC by user instruction; keep it PUBLIC.
Device: not queried or operated; `device_run_allowed=false`; persistent writes: none.
Build/test/package policy: GitHub Actions only; no local UniXNU validation or build.
`/Volumes/Mobile` exact known paths may be read only; no broad scan or write.

## Current evidence

- Exact stock boot is present at the user-identified path and its tracked Git copy matches: 67,108,864 bytes, SHA-256 `92611f876a022fb5af1138f0591f5dafe2b359a226b2f0b28d292211f2fec012`. Actions `46323458287` already extracted stock QCDT SHA `4e717950b65b1a65a3071d8935f9aa5e47e595ec6df9d80679d306a68342c010`; no re-intake is needed.
- Phase-A patch/verifier/provenance/manifest pins were reported by Actions host-validation `46363709695`; the same exact pins were reapplied and re-audited by `46366811219`.
- Package validation `46366811211` passed 244 contract tests (3 skipped) and exact XNU 4903 fallback-v3/Phase-A source apply (`ok=true`). Package, prelink and TF/APFS artifact jobs were skipped; no package artifact resulted.
- R208 run `46366811197` produced audit artifact `15352582806`, digest `sha256:5be353eccf180f3fed4cb709ec1120b02fef65793164114d5d3379dbecc6d23e`, and stopped at `Validate manifest` because the `tests/test_ci_native_build_gate.py` source pin was stale. The emitted SHA `4f4793823a25cbfaff03e05c9492359be25b30e069da49a95549f7e312a854ec` is now applied in the uncommitted R208 manifest.
- Updated `UNIXNU-EXECUTION-SOP.md`, `unixnu-evidence-gate/SKILL.md`, and lesson L-30 to require exact-SHA audit artifact pin refresh and full offline validation after any `source_files` change. This diff is not yet Actions-validated.

## Next actions

1. Push the R208 source-hash pin plus SOP/skill/lesson update; follow R208 and package runs to terminal states.
2. Require full R208 manifest/contract/header/two-driver/archive validation, with package exact-source apply still green at that SHA.
3. Run native plan-only, then one exact-SHA `execute=true` build using the hash-bound dual-driver `libQcomStorage.a`; do not reuse old kernel `46344756751`.
4. Consume that exact kernel in prelink and continue root selection, APFS provider, `/private/var` mount and eMMC fallback work.

All candidate outputs remain offline-only and unqualified. No Y35A launchd/SpringBoard evidence exists; keep `device_run_allowed=false`.
