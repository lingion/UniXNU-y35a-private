# UniXNU Y35A state

Updated: 2026-11-29T19:58:20Z
Goal: iOS 12.4.1 on vivo Y35A to launchd, then interactive SpringBoard and driver matrix. D1/D2/D3: NOT_MET.
Active branch: `codex/unixnu-ci-package-v2`; pushed HEAD `cc02c4bbbd7180ba6a5f09ed7618263c77771e2f`.
Repository visibility: PUBLIC, verified through GitHub API; keep PUBLIC as explicitly requested.
Device: not queried or operated this turn; `device_run_allowed=false`; persistent writes: none.
Build/test/package/static-gate policy: GitHub Actions only. `/Volumes/Mobile` remains forbidden.

## Latest evidence

- R208 validation run `46299215934` succeeded on commit `2415a5a92084864c916ea04fde3527c0b4055638`. It compiled both storage-driver objects and uploaded unified bundle artifact `15325860651`, digest `sha256:ab0c5ff0e3a9da75901987ef44261a5c2896dba0281723960d22d2d349278596`, size `426,935` bytes. Bound archive SHA-256 `f4a0027dbcd788492d988e47aa50465cb533c5260c880d59f1b5e2ddd37fc4ec`; ordered drivers are QcomSdcard/TF then QcomSdcc/eMMC.
- Commit `b4dd588` rebinds fallback-v3 native manifest to that exact producer run/artifact and bundle contents. It has not yet passed native plan validation.
- Package run `46301801996` on `cc02c4b` completed successfully in `validate`: package contract tests, fallback-v3 exact-XNU source apply gate and TF/APFS package-design contract passed. Native run resolution, package, and TF/APFS intermediate jobs were skipped because this push event supplied no native run ID; there is no new package artifact.
- UniXNU validation run `46301801876` on the same commit completed successfully in `host-validation`.
- The previous package run `46300929526` failed one stale run-ID assertion; the updated test passed in `46301801996`. Native plan run `46300950330` was cancelled before build and produced no kernel.
- Native plan run `46302269567` reported overall success but is invalid: `Validate native manifest and print command` emitted `ok:false` because manifest verifier SHA `0368793c...` differed from provenance SHA `8cfd9e10...`; missing `pipefail` let `tee` hide the failure. `execute=false`; no kernel artifact. Do not treat as a passed plan.
- R208 validation run `46303610453` on `f38d0ea` failed at `Validate manifest` because source pins for the changed native workflow and its contract test were stale. Audit-only run `46303625272` succeeded and uploaded artifact `15326956582`, digest `sha256:2b4a615bfcbf842e64112da6370f837b6d6b3a1fdc12db686cff8a34be7db00f`, with the exact replacement hashes. No object compile or producer ran in `46303610453`.
- Native plan run `46300950330` was cancelled before build after the contract failure surfaced. It produced no kernel artifact and is not a passing gate.

## Next

Finish source manifest binding: update native workflow/test hashes from audit `46303625272`, record R208 successful bundle `46299215934` / artifact `15325860651` in `latest_ci` and `expected.driver_archive_sha256`, and update the corresponding contract fixture. Commit/push, refresh any changed pins with exact-SHA Actions audit, and pass full R208 validation. Then run fallback-v3 plan-only and require both job conclusion success and plan JSON `ok=true`. Only then execute one native build at the same SHA; package only its exact kernel artifact. `device_run_allowed=false`.

No Y35A boot, launchd, SpringBoard, TF, USB, fastboot, adb, serial, or persistent-partition operation occurred. Offline artifacts and successful CI do not satisfy D1/D2/D3.
