# UniXNU Y35A state

Updated: 2026-12-01T05:13:26Z
Goal: iOS 12.4.1 on vivo Y35A to launchd, interactive SpringBoard and driver matrix. D1/D2/D3: NOT_MET.
Branch: `codex/unixnu-ci-package-v2`; current source SHA `302aba040ed97efcdd6dc4bee74aa61ca5c5c281`.
Repository: PUBLIC by user instruction; keep it PUBLIC.
Device: not queried or operated; `device_run_allowed=false`; persistent writes: none.
Execution: GitHub Actions only for UniXNU builds, tests, gates and packaging.
Mobile: the exact user-identified stock-boot path is readable; recursive scans and writes remain prohibited.

## Current evidence

- `/Volumes/Mobile/unixnu-research/evidence/y35a-20261102/stock-boot.img` and tracked Git copy: 67,108,864 bytes, SHA-256 `92611f876a022fb5af1138f0591f5dafe2b359a226b2f0b28d292211f2fec012`. Actions run `46323458287` extracted stock QCDT SHA-256 `4e717950b65b1a65a3071d8935f9aa5e47e595ec6df9d80679d306a68342c010`.
- Native run `46577663252` succeeded on the current SHA. Kernel SHA-256 `f51eb83e3ca9b3146d2b4b880a1593062dce397589eb46f0c2cc2324b99cbf03`, 12,852,272 bytes; artifact ID `15453941641`, digest `sha256:41212985610d85cb1dab58b9cb7e74abd376c1051ec732e6bd1c6f0d80d2cd9f`.
- Package run `46579694266` succeeded after its failed TF job alone was rerun. RAM package artifact `15455000369` (`sha256:c755ea458861fbdbeac65951e419396c02f1e022ba9d768cc6005d7926654ccc`); System source artifact `15455005592` (`sha256:0e54ccf8ca4de8f5a08662488ca56df97c8e47af380a12f89e5c62798f5ebc93`).
- The same run's TF intermediate job consumed root-tree run `46579151208`, artifact `15454895115` (`sha256:794d64228577615fed9e3f0580a71e7ecc5e40891545501235fed41ce3e66488`), and successfully uploaded TF artifact `15455625337` (`sha256:de0be457e808904274f2e2f34c93b30d341ea9186b3325e7dcb8b4fccc5c57a7`). Internal image: 4,294,967,296 bytes, SHA-256 `7ac5a1292feff20796a1039e47f72acee7e9308865ee1be6286b6fbf99f531d8`, APFS volume UUID `148A8CE6-4BB8-4FF8-9DD6-097B130E4907`. It records stock boot/QCDT provenance, but `bootable=false`, root selection unverified, card binding pending and eMMC fallback unverified.
- Package validation run `46579558724` failed because prelink-only mode received `TF_APFS_HEAD_BRANCH=codex/unixnu-ci-package-v2` with no TF run selected. The uncommitted two-line workflow/test correction clears that field unless `tf_apfs_run_id` is supplied; it still needs Actions validation.

## Next

1. Commit and push the prelink-mode input correction with its regression test and this run's evidence; validate it in GitHub Actions.
2. On the resulting exact source SHA, run native plan/execute, prelink, package/root-tree, stock-QCDT TF intermediate, then the exact prelink-to-TF `boot3` consumer. Do not reuse run `46577663252` or prelink candidates from older SHAs after the source SHA changes.
3. Continue linked root selection, `/private/var` mount, eMMC fallback and card binding. The TF image is an intermediate, not a boot-qualified package. No device operation is authorized by these CI results.
