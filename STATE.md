# UniXNU Y35A state

Updated: 2026-11-29T20:16:29Z
Goal: iOS 12.4.1 on vivo Y35A to launchd, interactive SpringBoard and driver matrix. D1/D2/D3: NOT_MET.
Active branch: `codex/unixnu-ci-package-v2`; latest pushed SHA `87e1e7f25a7d01d4ea89dcfca535e32084abf22b`.
Repository: PUBLIC; user explicitly requires it remain PUBLIC.
Device: not queried or operated; `device_run_allowed=false`; persistent writes: none.
All UniXNU builds, tests, gates and packages run only in GitHub Actions. `/Volumes/Mobile` is forbidden.

## Current CI evidence

- Full R208 validation `46305228378` succeeded on `87e1e7f`: manifest and all host/link contracts, exact XNU/IOStorageFamily source, generated headers, QcomSdcard and QcomSdcc objects, unified archive verification and upload passed.
- Latest producer artifact ID `15327552181`, digest `sha256:7396a616fa979782e515764f9ea25e57e25bb3d8b43665fb19a1c78e4ad3cf8e`, size 426,935 bytes. Archive SHA-256 `f4a0027dbcd788492d988e47aa50465cb533c5260c880d59f1b5e2ddd37fc4ec`, size 238,552 bytes. It contains the unified TF/eMMC driver bundle, not a kernel.
- Fallback-v3 native manifest remains pinned to immutable bundle run `46299215934` / artifact `15325860651` with the same archive SHA; no native kernel artifact exists for current source SHA.
- Native plan `46302269567` is invalid despite its overall `success`: plan JSON `ok=false` because static-verifier hashes disagreed; missing `pipefail` hid the failure. Workflow, manifest pin and regression test are corrected, but a fresh plan has not yet run.
- Package run `46301801996` passed validation and source-apply gates, while package/TF jobs skipped because no native run was supplied. It produced no package artifact.

## Next

Dispatch fallback-v3 native plan-only against exact SHA `87e1e7f25a7d01d4ea89dcfca535e32084abf22b`, XNU `494ffe1c29d37ca720c37328feb83069c9641b67`, manifest `ci/native-build-manifest.r208-fallback-v3.json`, driver run `46299215934` / artifact `15325860651`. Require job success and plan JSON `ok=true`; only then execute one native build on the same SHA. Package only its exact successful kernel artifact and source commit.

No Y35A boot, launchd, SpringBoard, TF, USB, fastboot, adb, serial or persistent-partition operation has occurred. Offline/CI artifacts do not meet D1/D2/D3.
