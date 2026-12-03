# UniXNU Y35A state

Updated: 2026-12-03T09:40:00Z. User explicitly authorized on-device validation and local acceleration. Active worktree remains `/Users/lingion_k/unixnu-ci-package-worktree`; local build outputs must use `/Volumes/Mobile/UniXNU-build/` and remain `local-only-diagnostic=true`, `ci-evidence=false`. `device_run_allowed=false`; D1/D2/D3 remain `NOT_MET`.
Goal: iOS 12.4.1 on vivo Y35A to launchd, interactive SpringBoard and driver matrix. D1/D2/D3: NOT_MET.
Repository: PUBLIC by user instruction. Formal build, gate and package evidence remains in GitHub Actions.
Device: not operated; persistent writes: none; no `.device.lock`; no RUN-PLAN/G0.
Native run `47072851824` on HEAD `ac9cc9c53441c6659ef1b09504265c3f9e257af3` succeeded. Kernel artifact ID `15703431242`, API digest `sha256:c9a70a8487a3e5791f4958e3654d62b91a61a5eff4e02aae16f889cfcfaf619e`; kernel SHA `4c8430359ef6dc7f991f4aca65898d43e2a06d875b5e54a57bd80601eab81d6b`, size `12852680`.
Native static verification and required storage-driver symbol checks passed. The artifact records `runtime_qualified=false` and `bootable=false`; no runtime claim is made.
Package dispatch `47076689246` failed in validate before packaging: one fixture omitted `data_mount.version=2`, one test expected the old string archive schema, and the R208 pull_request path list lacked five explicit gate paths. All package/probe jobs were skipped.
Local minimal repair is present but not yet Actions-validated: add the fixture version, assert structured archive name/hash/size, and add the five explicit PR path entries.
Qualification remains `bootable=false`, `runtime_qualified=false`, `root_selection_status=unverified`, `card_binding=pending`, `emmc_fallback_status=unavailable-no-eMMC-APFS-root-UUID`.
Resolver v2 remains the current source candidate; Data mount idempotency, `mnt_devvp`, `dev_t` granularity, duplicate UUID, Content timing and runtime owner remain UNVERIFIED.
Next: push the repair and wait for fresh exact-SHA validation/R208/package evidence. Only after package/probe evidence is complete may a RUN-PLAN/G0 be considered. Do not reuse older-SHA artifacts.
