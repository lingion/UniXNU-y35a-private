# UniXNU Y35A state

Updated: 2026-12-02T20:37:00Z. Current branch `codex/unixnu-ci-package-v2` is locally clean at commit `4b5f7955d92f56b02f41bd61c1b04c1e642f6cc1` (three local commits ahead of `origin`).
Goal: iOS 12.4.1 on vivo Y35A to launchd, interactive SpringBoard and driver matrix. D1/D2/D3: NOT_MET.
Repository: PUBLIC by user instruction. All UniXNU build/test/gate/package only in GitHub Actions; no new Actions result exists yet for commit `4b5f795`.
Device: not operated; `device_run_allowed=false`; persistent writes: none.
Stock boot and stock-QCDT bindings remain as previously recorded in the live target; no runtime launchd/SpringBoard/touch evidence exists.
Qualification remains `bootable=false`, `runtime_qualified=false`, `root_selection_status=unverified`, `card_binding=pending`, `emmc_fallback_status=unavailable-no-eMMC-APFS-root-UUID`.
Committed static evidence: `docs/design/apfs-mnt-devvp-evidence-20261202.md`, `docs/design/ios12-private-var-static-evidence-20261202.md`, `docs/design/data-mount-resolver-v2-design-20261202.md`, and `docs/design/d2-d3-offline-driver-matrix-20261202.md`. These do not qualify runtime behavior.
CI wiring committed in `1fbd789`: package workflow runs `tests/test_y35a_data_resolver_source_contract.py`, watches the tracked v1 patch path, and keeps the current v1 source assertions. This is a trigger/gate change, not a v2 implementation.
Data resolver v1b remains REFUTED-AT-DESIGN because pre-launchd `boot-uuid-media` has no demonstrated kernel writer and the original ownership path double-releases. It must not enter a device RUN-PLAN.
APFS binary evidence closes static facts: APFS registers flags `0x16479`, deriving `VFC_VFSLOCALARGS`; `mount_common` assigns `mnt_devvp`; APFS consumes full `dev_t`; `/private/var` System-DMG shape is a real directory. Snapshot status, Content timing/value, runtime Data owner, and Y35A device behavior remain UNVERIFIED.
Current stage: DESIGN/SOURCE preparation. The actual `native-y35a-data-mount-v2.patch` does not exist. Do not run local apply/build/test. Next: select and document v2 decisions, generate the patch, then use GitHub Actions exact-source apply and linked/package/probe gates.
