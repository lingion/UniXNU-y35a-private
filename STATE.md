# UniXNU Y35A state

Updated: 2026-11-30T03:01:05Z
Goal: iOS 12.4.1 on vivo Y35A to launchd, interactive SpringBoard and driver matrix. D1/D2/D3: NOT_MET.
Branch: `codex/unixnu-ci-package-v2`; validated code commit `a7d41e82ea3f8bd0d59abaaeadfcfbf79f3fecde`.
Repository: PUBLIC; keep it PUBLIC.
Device: not queried or operated; `device_run_allowed=false`; persistent writes: none.
All UniXNU builds, tests, gates and packages run only in GitHub Actions.
`/Volumes/Mobile` is readable for exact user-identified existing assets; no broad scan or write.

## Latest result

- CI validation run `46343642925` completed success on exact code SHA `a7d41e82ea3f8bd0d59abaaeadfcfbf79f3fecde`.
- The hash-pinned `setuptools==72.2.0` wheel and `lzss==0.3` source built and installed on Ubuntu/Python 3.12. Contract suite: 232 tests passed, 3 expected skips. Exact fallback-v3 XNU apply gate and TF/APFS design gate passed.
- This was a push validation only. `prelink-diagnostic`, `package`, TF/APFS and other execution jobs were skipped; artifact API returned zero artifacts. It did not test the decoder on the pinned IPSW or macOS runner.
- The source failure is confirmed by run `46339562208`: the prelink consumer sent the 16G102 `complzss` payload to `compression_tool -decode -a lzfse`, which failed with `ERROR: decode failed (stream mode)`.
- The exact mobile source `/Volumes/Mobile/unixnu-research/evidence/y35a-20261102/stock-boot.img` is 67,108,864 bytes and hashes to `92611f876a022fb5af1138f0591f5dafe2b359a226b2f0b28d292211f2fec012`; the tracked Git copy has the same size and SHA. Existing Actions already consume the tracked path and extract stock QCDT; no asset re-creation is needed.

## Current gates and next actions

- Prelink now selects LZSS or LZFSE by payload magic, verifies the legacy header/output length/Adler-32, selects a bounded ARM64 Mach-O slice, and checks the known 16G102 output size/SHA. The synthetic contract and source gate passed; actual macOS prelink consumption remains pending.
- Dispatch one `execute=true` fallback-v3 native build from the current branch tip, using XNU `494ffe1c29d37ca720c37328feb83069c9641b67`, manifest `ci/native-build-manifest.r208-fallback-v3.json`, and its pinned unified storage driver artifact. Verify its kernel artifact contract.
- Dispatch prelink against that exact native run, artifact ID/digest and same source SHA. Check macOS dependency installation, actual IPSW decode report, expected cache SHA, and candidate/artifact report. Do not count skipped jobs or validation-only runs as prelink evidence.
- APFS provider registration before `vfs_mountroot()`, linked root selection, launchd-before `/private/var` mount, physical TF binding, eMMC root UUID/fallback, Y35A boot, launchd and SpringBoard remain unverified. Keep the candidate offline-only and `device_run_allowed=false`.
