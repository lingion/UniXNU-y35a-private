# UniXNU Y35A state

Updated: 2026-12-04T07:47:00Z. User explicitly authorized unified push ownership and continued execution. Active worktree remains `/Users/lingion_k/unixnu-ci-package-worktree`; `device_run_allowed=false`; D1/D2/D3 remain `NOT_MET`.
Goal: iOS 12.4.1 on vivo Y35A to launchd, interactive SpringBoard and driver matrix. No device operation, persistent write, `.device.lock` or RUN-PLAN/G0 exists.
Repository: PUBLIC by user instruction. GitHub Actions remains the only formal build, link, package and hash evidence source.
Commits `211c81e2e40499632644b90d19cfcb10d73715f2`, `c00fa49169f68b7156be932cbdb4b109b13d0e8b` and `6a133e33ff2d044b54f9c0897db15d102592164b` are pushed to `origin/codex/unixnu-ci-package-v2`; remote and local SHA match, and host-validation runs `47247119546`, `47248248718` and `47249065298` succeeded. Pre-existing untracked `.audit-probe-workflow.md` and `.audit-producer-contract-design.md` remain excluded.
Latest HEAD is `25e697b60bac0158baa96a996ed5ec9909ca87bb`; `UniXNU validation` run `47285179197` completed successfully with `host-validation` job `144880020420` on that exact SHA. The feature-branch probe consumer workflow is not registered on the default branch (`gh workflow view y35a-probe.yml` returns HTTP 404), and no probe producer run or artifact exists.
Native run `47233963828` succeeded on exact commit `1d4a84df65b70ec7f59335dcc3a89c4c0d60897a`; kernel artifact `15789330308`, API digest `sha256:19a419cb5e3e6e07ea8e985c802f583c51a5a11ff0ff619119f63871203c0c8d`, payload SHA `b33fc6e6408d791de5a20243cd9fedc308a50eb292687a2b3cbc8299d66744b7`.
Native static verification passed with zero missing required driver symbols; this is not runtime or device evidence.
Package run `47237776016` succeeded through `validate` and `package` on the native candidate.
RAM artifact `15790970120` digest `sha256:7d07d70c8efacb54c6b65379a006734748bb8c352c34da0fe73017fa2a3e56d3`.
Root-tree tar artifact `15791075125` digest `sha256:c3b34b16101493e5ba4e5596d94850db031c5730e09911599a5131d90bf95170`.
`y35a-root-tree-47237776016` artifact `15789788407` digest `sha256:ec98cc2b51fe5a26d85ce515397644db9f343886715d8a1037849ac3a4a722ee`.
System-root artifact `15791075103` digest `sha256:4ad85d8ab2d185a3b58f85a9cb96fd845034bf962004deb25f65286db4f48f27`.
Package `SHA256SUMS` passed independently; `boot3.img` SHA is `67c2b185dbc54bac47a40c161db5ebe4154700684075ffa07656dd9aba793117`.
Package status is `offline-package-complete`; candidate is `launchd-diagnostic-ramboot`.
Qualification remains `device_boot=not-run`, `device_run_allowed=false`, `runtime_qualified=false`, `springboard_included=false`, `touch_runtime_validated=false`.
Root selection is `ramdisk-diagnostic` / `rd=md0`; runtime selection is `unverified`; manifest says offline-built experimental image and not device-boot validated.
R208 storage producer remains bound through run `47228600985`, artifact `15785771054`, zip digest `sha256:1b5c25dfc36d70d54bdd77d43337a733699acc94be8612215d3eff18a20e5540`; it is not a complete native, package, probe or runtime result.
Probe closure remains `UNVERIFIED`; the repository has no independent `Y35A probe evidence producer` workflow/job. Existing probe workflow is a consumer/adjudicator only.
The verifier hardening now rejects self-referential probe artifact bindings, empty probe captures, and unbound files in the probe bundle; regular/clear/baseline/candidate/final records carry byte counts. Actions run `47260079849` also passed the focused verifier tests.
Commit `06ac3aeb2341cd537cd6226c8c966bb1b7004046` adds 12 fail-closed probe-contract regression cases for capture bindings, SHA256SUMS, producer metadata, and offline qualification ceilings; synchronization commit `040ff828f06441c5f982f75959a09afc66931424` passed exact-SHA host-validation run `47277931308`. Commit `25e697b60bac0158baa96a996ed5ec9909ca87bb` adds two further negative cases locking `kernel_sha256`/`boot_image_sha256` manifest mismatch rejection, validated by exact-SHA run `47285179197` job `144880020420`.
Reference search found no Y35A/PD1502-specific source in the read-only snapshots; generic MSM8916 fastboot, storage fallback, and XNU imageboot references do not establish board-specific wiring or runtime root selection.
Do not create RUN-PLAN/G0, operate the device, or write GPT/partitions/RPMB/eFuse/QFPROM before probe, runtime, root-selection, card-binding and eMMC-fallback closure.
Temporary branch `ci/package-native-47233963828` points to native exact commit `1d4a84df65b70ec7f59335dcc3a89c4c0d60897a`; retain it for the Actions evidence chain.
Next: independently retain and adjudicate the exact-SHA native/package/hash closure, then wait for a real Y35A probe producer or evidence-backed offline input before any run-plan work.
