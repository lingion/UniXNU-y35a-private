# UniXNU Y35A state

Updated: 2026-11-29T20:09:25Z
Goal: iOS 12.4.1 on vivo Y35A to launchd, interactive SpringBoard and driver matrix. D1/D2/D3: NOT_MET.
Active branch: `codex/unixnu-ci-package-v2`; latest pushed SHA `f237dc4766e34d2a0bcffdc8460ca8282b806c11`.
Repository: PUBLIC; user explicitly requires it remain PUBLIC.
Device: not queried or operated; `device_run_allowed=false`; persistent writes: none.
All UniXNU builds, tests, gates and packages run only in GitHub Actions. `/Volumes/Mobile` is forbidden.

## Current CI evidence

- R208 validation `46304438905` succeeded on `f237dc4`: source manifest, host/contracts, fallback-v3 exact XNU apply, XNU/IOStorageFamily headers, both storage object compiles, unified archive verification and upload passed.
- Latest driver artifact `r208-native-storage-drivers-46304438905`: ID `15327552181`, digest `sha256:7396a616fa979782e515764f9ea25e57e25bb3d8b43665fb19a1c78e4ad3cf8e`, size 426,935 bytes. Unified archive SHA `f4a0027dbcd788492d988e47aa50465cb533c5260c880d59f1b5e2ddd37fc4ec`, size 238,552 bytes. This is only the storage bundle, not an XNU kernel.
- Fallback-v3 native manifest is pinned to prior verified bundle run `46299215934` / artifact `15325860651`; it has the same unified archive SHA and producer source/implementation inputs as the latest producer. Native build plan on final SHA is pending.
- Native plan `46302269567` is invalid despite overall success: its JSON said `ok=false` for a verifier/provenance SHA mismatch; missing `pipefail` let `tee` mask failure. The manifest pin and workflow were corrected; no kernel was built by that run.
- Source-pin refresh failures `46303610453` and `46304102296` stopped before compile; exact audit hashes were applied. Full R208 validation then passed at `46304438905`.

## Next

Dispatch fallback-v3 native plan-only on exact SHA `f237dc4766e34d2a0bcffdc8460ca8282b806c11`, with XNU `494ffe1c29d37ca720c37328feb83069c9641b67`, manifest `ci/native-build-manifest.r208-fallback-v3.json`, and driver run `46299215934` / artifact `15325860651`. Require both job success and plan JSON `ok=true`; then run one `execute=true` native build on the same SHA. Package only the exact successful kernel run/artifact at the same source SHA.

No Y35A boot, launchd, SpringBoard, TF, USB, fastboot, adb, serial or persistent-partition operation has occurred this turn. Offline/CI artifacts do not meet D1/D2/D3.
