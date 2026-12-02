# UniXNU Y35A state

Updated: 2026-12-02T21:22:00Z. Branch `codex/unixnu-ci-package-v2` is pushed and green on GitHub Actions at `b6ec839`; the next local commit records the same state in the ledger.
Goal: iOS 12.4.1 on vivo Y35A to launchd, interactive SpringBoard and driver matrix. D1/D2/D3: NOT_MET.
Repository: PUBLIC by user instruction. All UniXNU build/test/gate/package only in GitHub Actions.
Device: not operated; `device_run_allowed=false`; persistent writes: none.
Qualification remains `bootable=false`, `runtime_qualified=false`, `root_selection_status=unverified`, `card_binding=pending`, `emmc_fallback_status=unavailable-no-eMMC-APFS-root-UUID`.
CI status on the pushed branch: UniXNU validation run `46889562526` success; Y35A CI RAM-boot package run `46889908351` success. The first validation run `46889120905` failed only on trailing whitespace in newly added design docs, fixed in `b26d20c`.
Static evidence committed: APFS kext mapping and flags, `/private/var` System-DMG shape, resolver v2 design with corrected mount-path gates, D2/D3 offline driver matrix.
Data resolver v1b remains REFUTED-AT-DESIGN (no kernel writer for `boot-uuid-media`, plus the inherited double release) and must not enter a device RUN-PLAN.
Resolver v2 patch now exists as `patches/xnu/native-y35a-data-mount-v2.patch` and is deliberately NOT in any build chain. It matches the current CI source-contract strings, fixes the matching-dictionary ownership, and states its open boundaries in the patch header: the boot-argument operand is the lowercase `uuid_unparse()` GPT partition UUID, the v5 mount-idempotency contract is not integrated, and `mnt_devvp` NULL plus `dev_t` granularity risks remain open.
CI gates now run in Actions: resolver source contract test and the new D2/D3 offline fail-closed gate, both wired into the package workflow, which also watches `docs/design/**` because the gate reads those documents.
Next: bring v2 into the chain as one atomic change (patch, source-gate assertions, contract test fixtures, manifest and provenance rebinding, workflow paths), prove exact-source apply and build in Actions, and keep `device_run_allowed=false` until every gate passes.
