# UniXNU Y35A state

Updated: 2026-11-30T05:36:19Z
Goal: iOS 12.4.1 on vivo Y35A to launchd, interactive SpringBoard and driver matrix. D1/D2/D3: NOT_MET.
Branch: `codex/unixnu-ci-package-v2`; remote tip `bf2ae1868fed9f3ac4ac7c93e2588d69e1a26b04`; Phase-A/prelink candidate changes remain uncommitted.
Repository: PUBLIC; keep it PUBLIC.
Device: not queried or operated; `device_run_allowed=false`; persistent writes: none.
All UniXNU builds, tests, gates and packages run only in GitHub Actions.
Known user-identified `/Volumes/Mobile` paths may be read exactly; no broad scan or write.

## Latest CI facts

- Native run `46344756751` succeeded on `bf2ae18`; kernel SHA-256 `7ac37ae3dcfd06e1cc25abfc0415a1fbbd0903534eb41ec52beb50600105cd8a`; kernel artifact ID `15343024690`, API digest `sha256:b86dce4fced1cff1bb17de25349daf35a0f24e618584ef5a7ac2e5e49cf79bdf`.
- Prelink run `46345987262` validated and downloaded that artifact and decoded the pinned 16G102 KernelCache, then failed because the selected original AMFI KEXT imports missing `_pmap_lookup_in_loaded_trust_caches`. Diagnostic artifact ID `15343789655`, digest `sha256:9daa4c2af82d457996d99315563aa42a12e6a84c1803d18f98dffa6c5a3c7869`. Package and TF/APFS jobs were skipped.
- The user-identified stock boot is present at `/Volumes/Mobile/unixnu-research/evidence/y35a-20261102/stock-boot.img`, 67,108,864 bytes, SHA-256 `92611f876a022fb5af1138f0591f5dafe2b359a226b2f0b28d292211f2fec012`. The tracked copy matches, and Actions run `46323458287` already extracted the stock QCDT. Do not restart intake or recreate it.

## Current gates and next actions

- Phase-A PID1/request-0x5a policy and prelink binding-closure audit are drafts in the working tree. Both manifests say `pin-audit-pending`; no current-source apply or build has passed.
- Push the source candidate and read exact pins from the GitHub Actions audit report. Apply those values, set status to `phase-a-hack-source-bound`, then require exact-source apply and contract validation on the resulting SHA.
- Only after those gates pass, dispatch one `execute=true` native build for that exact SHA and consume its new kernel artifact in prelink. Run `46344756751` is an older kernel and is not reusable for the new patch.
- APFS provider before `vfs_mountroot()`, linked root selection, `/private/var` mount, physical TF binding, eMMC root UUID/fallback, Y35A launchd and SpringBoard remain unverified. Keep the candidate offline-only and `device_run_allowed=false`.
