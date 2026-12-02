# UniXNU Y35A state

Updated: 2026-12-02T01:20:00Z. Takeover of paused Codex session 01a1bbf9 recorded in LOG (INTAKE 2026-12-02T01:10Z)
Goal: iOS 12.4.1 on vivo Y35A to launchd, interactive SpringBoard and driver matrix. D1/D2/D3: NOT_MET.
Branch: `codex/unixnu-ci-package-v2`; SHA `41fed8ffd7256dc1c130be750b0550a50d37f790`.
Repository: PUBLIC by user instruction. All UniXNU build/test/gate/package only in GitHub Actions.
Device: not operated; `device_run_allowed=false`; persistent writes: none.
Stock boot: `/Volumes/Mobile/unixnu-research/evidence/y35a-20261102/stock-boot.img`, 67,108,864 bytes, SHA `92611f876a022fb5af1138f0591f5dafe2b359a226b2f0b28d292211f2fec012`; stock QCDT SHA `4e717950b65b1a65a3071d8935f9aa5e47e595ec6df9d80679d306a68342c010`.
Native: run `46771265920` success; kernel artifact `15553727760`, digest `sha256:a85b536eef5f401412925c31ba4ebe96a17095d453b97b040f6c0d122435e82d`.
Package producer: run `46774084789` success; root-tree artifact `15554101762`, digest `sha256:6ad0fe3f8ecc73f0ccaf6beb39f1e8bf1f464b8f5d4c19b0b050e77e24acbd51`.
TF intermediate: run `46775998675` success; artifact `15555131432`, digest `sha256:85adf41799e84d45274c27dae878e1a89db8f5181b5fa0e76aaf49b3ec6bc604`; image SHA `0d35ceba1d67cb36b7df8e17d7089916d6188e007f0613dd3b6be08fa29d64f9`; UUID `3A9B2106-5711-4136-8A77-9027F7505EB6`.
Final consumer: run `46778259029` success; artifact `15556165930`, digest `sha256:1e45319ba5de363d05ddd220d8b47c11581386ef4dfb9a6a3650da886172e586`; Portable copy SHA256SUMS passed.
Qualification: `bootable=false`, `runtime_qualified=false`, `root_selection_status=unverified`, `card_binding=pending`, `emmc_fallback_status=unavailable-no-eMMC-APFS-root-UUID`, `device_run_allowed=false`; no launchd/SpringBoard/touch evidence.
Current blocker: linked/runtime Data UUID to BSD/GPT/APFS parent mapping, `/private/var` mount before launchd, real eMMC root UUID/fallback, physical TF binding and device evidence remain open.
Candidate (UNVERIFIED, uncommitted): Data resolver v1b in `patches/xnu/native-y35a-data-mount-v1.patch` drops the IOMedia class dependency and uses getProperty Whole/UUID/Content plus getParentEntry; fallback-v3 verifier extended; Phase-A/APFS-provider/Data-mount pins reset to pending (SHAs zeroed). Codex's uncommitted version backed up at `/Volumes/Mobile/unixnu-research/reboot-checkpoints/data-mount-resolver-takeover-20261202/` (SHA 585d7816...). No Actions evidence yet; local checks run this session are excluded (L-2026-12-02-01).
Next: push, take the same-SHA source-hash-audit pin prediction from Actions, bind pins in one edit, then require exact-source apply; add verifier negative tests; then rebuild the resulting exact SHA in Actions; only then prepare a device plan. Do not access device or write TF.
