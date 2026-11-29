# UniXNU Y35A state

Updated: 2026-11-29T23:34:40Z
Goal: iOS 12.4.1 on vivo Y35A to launchd, interactive SpringBoard and driver matrix. D1/D2/D3: NOT_MET.
Active branch: `codex/unixnu-ci-package-v2`; latest pushed SHA `7e382a1d2e58044d9faf89d42a18b3dc82543e75`.
Repository: PUBLIC; it must remain PUBLIC.
Device: not queried or operated; `device_run_allowed=false`; persistent writes: none.
All UniXNU builds, tests, gates and packages run only in GitHub Actions. `/Volumes/Mobile` is forbidden.

## Exact-SHA CI chain

- Native execute `46322191623` succeeded on `7e382a1d2e58044d9faf89d42a18b3dc82543e75`; kernel SHA `3ce7c82d8ba2c5f652b9037c2c82a2f905d1baf3e68eeadff36d904e7922328a`; artifact `15335036232`, digest `sha256:76f19e9d99521a3c6ac6b66fe6570f980295873d509cbb9bd929b3cab1ebb921`.
- Package producer `46323101690` succeeded on `7e382a1d2e58044d9faf89d42a18b3dc82543e75`; root-tree artifact `15334687183`, digest `sha256:79ca39b72567e18cbc8a3b3f9d39091ac32cfafcd747cc143cbf2316d6d6ff46`.
- TF/APFS intermediate `46323458287` succeeded on `7e382a1d2e58044d9faf89d42a18b3dc82543e75`; artifact `15335136697`, digest `sha256:b96a5764268cd220b0ac5f23d5df14a0e430d5b2cb0b182cf6f3a617a1159c6c`; stock boot `92611f876a022fb5af1138f0591f5dafe2b359a226b2f0b28d292211f2fec012`; QCDT `4e717950b65b1a65a3071d8935f9aa5e47e595ec6df9d80679d306a68342c010`; TF image `4b9794f979e72c754107a99ea8f8a7c8554639a43499ed18adfb346c871982e2`; UUID `3F77ECE0-9BC3-4BE6-8E7E-98E843022243`.
- Exact consumer `46323696955` succeeded; artifact `15335102651`, digest `sha256:d341529559d178634757100b4f36fd88c7293ce596d1bddd7c3dbcfa73501295`.

## Current blockers

- The consumer is an offline external-root diagnostic bundle: `bootable=false`, `runtime_qualified=false`, `root_selection_status=unverified`.
- No APFS provider/prelink linked gate, `/private/var` mount evidence, physical card binding, eMMC root UUID, or eMMC fallback runtime evidence exists.
- No Y35A launchd/SpringBoard/touch evidence exists; no device run plan is authorized.

## Next

Use exact XNU 4903 source/reference evidence to add the APFS provider/prelink and linked root/mount/fallback gates in GitHub Actions. Keep device and persistent-write gates closed until those gates and a production package exist.
