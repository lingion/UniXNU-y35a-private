# UniXNU Y35A state

Updated: 2026-12-01T04:23:19Z
Goal: iOS 12.4.1 on vivo Y35A to launchd, interactive SpringBoard and driver matrix. D1/D2/D3: NOT_MET.
Branch: `codex/unixnu-ci-package-v2`; source SHA `83599cfe6ba5e06cfe261f1ed524b2284e6f9ff9`.
Repository: PUBLIC by user instruction; keep it PUBLIC.
Device: not queried or operated this turn; `device_run_allowed=false`; persistent writes: none.
Build/test/package policy: GitHub Actions only; no local UniXNU validation or build.
Mobile: exact user-identified paths are allowed read-only; no broad scan or write.

## Current evidence

- Exact Mobile stock boot and tracked Git copy match: 67,108,864 bytes, SHA-256 `92611f876a022fb5af1138f0591f5dafe2b359a226b2f0b28d292211f2fec012`; Actions `46323458287` extracted QCDT SHA `4e717950b65b1a65a3071d8935f9aa5e47e595ec6df9d80679d306a68342c010`.
- Native run `46570233781` succeeded on this SHA. Kernel SHA `b2943050561c1abdfb5a5a5e2bda4de053c959c12a9ce24a4fcf1625d405e189`, size 12,852,272; artifact `15450277809`, digest `sha256:db4010435002b5d98cb61db4c7270f4ff1318216e641d59db1037eb0eeb08e48`. Provenance binds eight ordered patches and unified TF/eMMC archive.
- Prelink run `46571764852` completed success on the same SHA using that exact kernel artifact. Candidate SHA `dc401639da973fce13cdf6d7d69e8b5a0ba52405d3200d3cc9fabab60b79a302`; placement slide `-0x1c9c000`; four emitted segment ranges passed and native collisions=0. Candidate report SHA `5bb6bd85451ed0e2d918f2d61e6ac428f0f6d1e2b78f110042e49bc9dd2da58e`.
- Diagnostic artifact `15449799456`, digest `sha256:b1771756a3a4d83c97ebe743d4eca93dad9048a1e714bbe4938ef34b47a51e92`, size 5,528,781. Candidate remains `loadable=false`, `bootable=false`, `runtime_qualified=false`; root/Data mount and card binding are unverified; eMMC fallback is not bound. Package, TF/APFS and System/Data jobs were skipped in this run.

## Next

1. Finish the prelink-artifact-to-TF `boot3` consumer and run its package contracts plus exact-source/manifest gates in GitHub Actions; the code is unverified until those jobs pass.
2. At the resulting source SHA, rebuild native/prelink/root-tree/stock-QCDT TF inputs and use the new consumer to produce a hash-bound prelinked external-root bundle. Do not reuse run 46570233781/46571764852 across a changed source SHA.
3. Then close `/private/var` Data mounting and eMMC root/fallback. Keep device authorization false until linked/package/probe gates and a new run plan/G0 pass; no offline artifact counts as boot evidence.
