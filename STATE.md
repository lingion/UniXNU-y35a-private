# UniXNU Y35A state

Updated: 2026-11-29T19:30:13Z
Goal: iOS 12.4.1 on vivo Y35A to launchd, then interactive SpringBoard and driver matrix. D1/D2/D3: NOT_MET.
Active branch: `codex/unixnu-ci-package-v2`; pushed HEAD `b4dd588ef92987f5b47a3285686faa3370767cdd`.
Repository visibility: PUBLIC, verified through GitHub API; keep PUBLIC as explicitly requested.
Device: not queried or operated this turn; `device_run_allowed=false`; persistent writes: none.
Build/test/package/static-gate policy: GitHub Actions only. `/Volumes/Mobile` remains forbidden.

## Latest evidence

- R208 validation run `46299215934` succeeded on commit `2415a5a92084864c916ea04fde3527c0b4055638`. It compiled both storage-driver objects and uploaded unified bundle artifact `15325860651`, digest `sha256:ab0c5ff0e3a9da75901987ef44261a5c2896dba0281723960d22d2d349278596`, size `426,935` bytes. Bound archive SHA-256 `f4a0027dbcd788492d988e47aa50465cb533c5260c880d59f1b5e2ddd37fc4ec`; ordered drivers are QcomSdcard/TF then QcomSdcc/eMMC.
- Commit `b4dd588` rebinds fallback-v3 native manifest to that exact producer run/artifact and bundle contents. It has not yet passed native plan validation.
- Package validation run `46300929526` on `b4dd588` failed one stale test assertion expecting run `46064499637`; 206 of 207 tests passed and 3 expected tests skipped. The failing test is being changed to assert producer identity closure and the two driver roles instead of a historical run number. Package jobs and artifact production were skipped.
- Native plan run `46300950330` was cancelled before build after the contract failure surfaced. It produced no kernel artifact and is not a passing gate.

## Next

Commit and push the contract-test and state correction. On the resulting exact SHA, get package contract and native plan gates green, then run one `execute=true` native build pinned to XNU `494ffe1c29d37ca720c37328feb83069c9641b67` and driver producer run `46299215934` / artifact `15325860651`. If native succeeds, consume that exact kernel artifact in package workflow at the identical source SHA. Keep `device_run_allowed=false` until all separate authorization gates are evidenced.

No Y35A boot, launchd, SpringBoard, TF, USB, fastboot, adb, serial, or persistent-partition operation occurred. Offline artifacts and successful CI do not satisfy D1/D2/D3.
