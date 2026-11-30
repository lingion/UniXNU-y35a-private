# UniXNU Y35A state

Updated: 2026-11-30T05:58:24Z
Goal: iOS 12.4.1 on vivo Y35A to launchd, interactive SpringBoard and driver matrix. D1/D2/D3: NOT_MET.
Branch: `codex/unixnu-ci-package-v2`; remote tip `65d40c84a8e63c949c4e37b489a133fa2e511097`; corrective changes are uncommitted.
Repository: PUBLIC; keep it PUBLIC.
Device: not queried or operated; `device_run_allowed=false`; persistent writes: none.
All UniXNU builds, tests, gates and packages run only in GitHub Actions.
Known user-identified `/Volumes/Mobile` paths may be read exactly; no broad scan or write.

## Latest CI facts

- Native run `46344756751` on `bf2ae18` succeeded with kernel SHA `7ac37ae3dcfd06e1cc25abfc0415a1fbbd0903534eb41ec52beb50600105cd8a`, artifact ID `15343024690`, digest `sha256:b86dce4fced1cff1bb17de25349daf35a0f24e618584ef5a7ac2e5e49cf79bdf`.
- Prelink run `46345987262` validated/downloaded that artifact and decoded the pinned 16G102 cache, then failed because the original AMFI KEXT imports missing `_pmap_lookup_in_loaded_trust_caches`. Diagnostic artifact `15343789655`, digest `sha256:9daa4c2af82d457996d99315563aa42a12e6a84c1803d18f98dffa6c5a3c7869`. Package/TF jobs skipped.
- Stock boot remains present at `/Volumes/Mobile/unixnu-research/evidence/y35a-20261102/stock-boot.img`, 67,108,864 bytes, SHA `92611f876a022fb5af1138f0591f5dafe2b359a226b2f0b28d292211f2fec012`; tracked copy matches and run `46323458287` already extracted its QCDT.
- Candidate push `65d40c8`: validation run `46362546749` failed the shallow-tip text check; package run `46362546542` had one temporary-fixture error and one over-broad prelink assertion; R208 TF run `46362546605` passed source-hash audit but failed manifest validation before host/compile gates.
- R208 source-hash audit artifact `15350432910`, digest `sha256:905c9253c36bfb50b15b720bcb15607bfbebbc618fb121cdd205acc21b9f5cc8`; updated five shared native source pins in the current worktree from this artifact.

## Current gates and next actions

- Phase-A PID1/request-0x5a policy and prelink binding-closure audit remain source candidates. Their manifests say `pin-audit-pending`; no exact-source apply or native build passed for them.
- Current corrective diff fixes the two package tests, changes whitespace checking to compare the explicit push base range, and refreshes R208 manifest hashes from Actions.
- Push the corrective diff and follow package, host-validation and R208 TF runs. Once host validation passes, take Phase-A pins from its CI report, update manifest/provenance, then require exact XNU source apply and package contracts.
- Only after those gates pass, dispatch one `execute=true` native build on that SHA and consume the new artifact in prelink. Do not reuse the older kernel from `46344756751`.
- APFS provider before `vfs_mountroot()`, linked root selection, `/private/var` mount, physical TF binding, eMMC root UUID/fallback, Y35A launchd and SpringBoard remain unverified. Keep offline-only and `device_run_allowed=false`.
