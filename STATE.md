# UniXNU Y35A state

Updated: 2026-12-03T01:07:00Z. Branch `codex/unixnu-ci-package-v2` is clean and pushed at commit `32c4e71`.
Goal: iOS 12.4.1 on vivo Y35A to launchd, interactive SpringBoard and driver matrix. D1/D2/D3: NOT_MET.
Repository: PUBLIC by user instruction. All UniXNU build/test/gate/package only in GitHub Actions.
Device: not operated; `device_run_allowed=false`; persistent writes: none.
Qualification remains `bootable=false`, `runtime_qualified=false`, `root_selection_status=unverified`, `card_binding=pending`, `emmc_fallback_status=unavailable-no-eMMC-APFS-root-UUID`.
CI on the pushed branch: UniXNU validation `46901579312` success; Y35A CI RAM-boot package `46901579491` success. Package log confirms order-8 Data patch is v2, source provenance SHA matches, `data_mount_patch` reports v2, and exact-source apply passed. Native plan-only `46914377323` was canceled after 15 minutes because no hosted macOS arm64 runner was acquired after repeated attempts; no native artifact exists. Earlier `46904533497` was canceled for the same capacity class. Native validation is `WAITING_FOR_CI`; the latest monitor query also hit a GitHub API TLS handshake timeout, with no new run created.
Static evidence committed: APFS kext mapping and flags, `/private/var` System-DMG shape, resolver v2 design with corrected mount-path gates, D2/D3 offline driver matrix.
Data resolver v1b remains REFUTED-AT-DESIGN and must not enter a device RUN-PLAN.
Resolver v2 patch `patches/xnu/native-y35a-data-mount-v2.patch` is now order 8 in the source chain. It matches the v2 source gate, fixes matching-dictionary ownership, and documents its boot-argument operand as the lowercase `uuid_unparse()` GPT partition UUID. v5 mount idempotency is not integrated; `mnt_devvp` NULL, `dev_t` granularity, duplicate UUID, Content timing, and runtime owner remain UNVERIFIED.
CI gates now run in Actions: resolver source contract, D2/D3 offline fail-closed gate, and workflow path coverage contract. Package workflow watches gate inputs including `docs/design/**`, `devices.toml`, `components.toml`, and the patch series.
Next: retry the same-SHA native plan-only only when hosted macOS runner capacity recovers; then complete native build/link/package/probe and independent adjudication. Keep `device_run_allowed=false` until all prerequisites and G0 pass.
