# UniXNU Y35A state

Updated: 2026-12-01T06:50:12Z
Goal: iOS 12.4.1 on vivo Y35A to launchd, interactive SpringBoard and driver matrix. D1/D2/D3: NOT_MET.
Branch: `codex/unixnu-ci-package-v2`; remote SHA `7a913667f06747bc04215546b25654e6a2336adf`; current preflight edits are uncommitted.
Repository: PUBLIC by user instruction; keep it PUBLIC.
Device: not queried or operated; `device_run_allowed=false`; persistent writes: none.
Execution: all UniXNU build, test, gate, package and hash validation runs in GitHub Actions only.
Mobile asset: exact known stock-boot path is reusable read-only; no recursive scans or writes.

## Current evidence

- Stock boot `/Volumes/Mobile/unixnu-research/evidence/y35a-20261102/stock-boot.img`: 67,108,864 bytes; SHA-256 `92611f876a022fb5af1138f0591f5dafe2b359a226b2f0b28d292211f2fec012`. Git-tracked copy matches. Actions run `46323458287` extracted stock QCDT SHA-256 `4e717950b65b1a65a3071d8935f9aa5e47e595ec6df9d80679d306a68342c010`.
- System source run `46586947609`, branch SHA `7a913667f06747bc04215546b25654e6a2336adf`, package job success. System artifact `15457368303`, name `y35a-ios12-system-root-46586947609`, digest `sha256:b1cb846ca6bbb720af160d38ee7ef9e62b0bf811ecbd6c8d8fea143542697abc`, not expired.
- Runs `46588643613` and `46588724748` failed before download/build because both dispatches supplied a truncated artifact digest. The API artifact record otherwise matched producer run, branch, package job and artifact ID/name. Neither run produced an APFS image.
- Corrected-input System control run `46590640924` passed the exact run/artifact resolver and downloaded the producer artifact. Its `Build full-System GPT/APFS offline control` step is still running; no output artifact is available yet. A prior successful same step (`46173739478`) took about 58 minutes.
- Duplicate Data seed dispatch `46591521682` was cancelled while pending. Local uncommitted changes add a fail-fast artifact identity preflight before macOS jobs and a contract test; Actions validation is pending.

## Next

1. Wait for `46590640924`; verify terminal job result, report, image SHA, artifact ID/digest and nonbootable qualification.
2. Push the preflight/test/lesson/SOP/state update and require host/package validation. Then dispatch Data seed with the exact API digest so Actions executes the new preflight and builds the needed Data artifact once.
3. Build the combined System/Data APFS control from exact artifacts, then continue linked root selection, `/private/var` mount, TF/card binding and eMMC fallback. No current APFS image or diagnostic bundle is device-qualified.

No local UniXNU validation/build or device/TF/USB/fastboot/adb/serial/persistent-write operation. PUBLIC and CI-only constraints remain. `device_run_allowed=false`; D1/D2/D3 NOT_MET.
