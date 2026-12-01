# UniXNU Y35A state

Updated: 2026-12-01T03:25:34Z
Goal: iOS 12.4.1 on vivo Y35A to launchd, interactive SpringBoard and driver matrix. D1/D2/D3: NOT_MET.
Branch: `codex/unixnu-ci-package-v2`; pushed code tip `a5a5952641b7783884f27dbcb80f6036b8d0dbb3`; current status sync is uncommitted.
Repository: PUBLIC by user instruction; keep it PUBLIC.
Device: not queried or operated; `device_run_allowed=false`; persistent writes: none.
Build/test/package policy: GitHub Actions only; no local UniXNU validation or build.
Mobile rule: exact user-identified paths may be read-only checked; no broad scan or write.

## Current evidence

- Stock boot `/Volumes/Mobile/unixnu-research/evidence/y35a-20261102/stock-boot.img` and tracked Git copy both: 67,108,864 bytes, SHA-256 `92611f876a022fb5af1138f0591f5dafe2b359a226b2f0b28d292211f2fec012`. Actions run `46323458287` extracted stock QCDT SHA `4e717950b65b1a65a3071d8935f9aa5e47e595ec6df9d80679d306a68342c010`.
- Native plan `46556790185` and execute `46557884877` succeeded on `f6ba1d8`. Kernel SHA `bb0ecfd4e25f9de12c0853040f4f7834b736c3d06022b4ec01e592b1e309bbff`; artifact `15445146043`, digest `sha256:a9ed15972b0ae96669d5fded5d72776a95a91a01e7337d87f6ddf960ff012ab7`.
- Package `46559490953` succeeded. TF/APFS intermediate `46560211369` succeeded with artifact `15446012023`, digest `sha256:e4c76bc7f436b0947c36ca3e8680a9151a38da2a22874d596c11f7c9846be6f6`; 4 GiB APFS image SHA `973f5932667e227c0e2ea6469be244d42fd428cf04ef31e8d5f55cf4eaa599c3`. It remains `bootable=false`, card binding pending, root selection/mount and eMMC fallback unverified.
- Prelink run `46561877532` failed with pinned XnuPrelink `slide=0`: `Rebased component collides with native __TEXT_EXEC`. Diagnostic artifact `15445059026`, digest `sha256:fa3ce872178007259ab9dbb8ae4eb1ca0dad989a287af2bde06baf9b59db2ed3`.
- Host validation `46567716068` and package validation `46567716092` succeeded on `a5a5952`; 261 package contracts ran, fallback-v3 exact-source apply and APFS pre-root source gate passed. Push validation skipped native, package and prelink execution jobs; no artifact was produced for `a5a5952`.
- Source-backed placement rule: derive one slide from native empty `__PRELINK_TEXT` `0xfffffff004004000` and original 16G102 `__PRELINK_TEXT` `0xfffffff005ca0000`, yielding `-0x1c9c000`; empty placeholders are expected emitter slots. The placement implementation and tests passed source/contract CI, but have not yet run on a new kernel/cache pair.

## Next

1. Push this status correction and validate its final SHA.
2. On that final SHA, run one native plan then one execute build; package and prelink must consume that exact kernel artifact.
3. Continue APFS root provider, TF root selection, Data mount, eMMC fallback and then a gated device plan. Never count offline/intermediate images as boot proof.
