# UniXNU Y35A state

Updated: 2026-11-30T02:00:38Z
Goal: iOS 12.4.1 on vivo Y35A to launchd, interactive SpringBoard and driver matrix. D1/D2/D3: NOT_MET.
Active branch: `codex/unixnu-ci-package-v2`; latest pushed SHA `35c7bd63b47ac41795233a6967fa28179589495b`.
Repository: PUBLIC; it must remain PUBLIC.
Device: not queried or operated; `device_run_allowed=false`; persistent writes: none.
All UniXNU builds, tests, gates and packages run only in GitHub Actions. `/Volumes/Mobile` is forbidden.

## Latest CI

- Package validation `46335019723` and host validation `46335019737` passed on `0506d42`.
- Native execute `46335116288` succeeded on the same SHA; kernel SHA `d04eacf2b4f500e1ffe2ffdb43f767ae62dc170c9a9341aaa468ac1626396688`; artifact `15340490019`, digest `sha256:a68d2908af4526b19b78a8323485584c6bb85d1454462d92abb621cf3eae8a2f`.
- TF/APFS intermediate `46333713824` produced artifact `15339196805`, digest `sha256:e1ca61d8df97351bee0d494a54f1291f9a5664e45a187906d94ffa249d788940`.
- External-root consumer `46334176795` produced diagnostic artifact `15338848200`, digest `sha256:1b7a258a24ef9666116f9b681f41970bf487da99c060d311382805ae13b9b73e`; it remains `bootable=false`, root selection unverified, card binding pending, eMMC fallback unavailable.
- Prelink consumer `46336214868` failed after exact API binding/download: artifact contents were nested under `native-kernel/unixnu-kernel-46335116288/`, but the validator expected the artifact root. No prelink candidate or artifact was produced.
- Repair commits `e4b899b` and `35c7bd6` add flattened artifact extraction, early evidence staging, mode exclusion and a job-scoped combined-image assertion. Package validation `46337755500` passed on exact SHA `35c7bd6` (215 contract tests, exact XNU fallback-v3 apply and TF/APFS design gate); host validation `46337755606` passed. Push event correctly skipped prelink and native jobs; the repair still needs a prelink workflow_dispatch and current-SHA native build.

## Current gates

- Prelink artifact extraction/evidence staging and mode-exclusion changes are committed and host/package-contract validated. Actual prelink consumption has not yet rerun; current SHA does not have a bound native artifact.
- XNU 4903 exact-source review: `vfsinit()` precedes `vfs_mountroot()` and the static VFS table has no APFS provider. `mountroot_post_hook` runs after root mount and PID 1 bootstrap; it cannot provide APFS root mounting.
- APFS prelink/load/register, linked root selection, launchd-before `/private/var` mount, TF card binding, eMMC APFS root UUID/fallback remain unverified. No Y35A launchd or SpringBoard evidence exists.

## Next (maximum three actions)

1. Run one `execute=true` native build on the final source SHA, and verify its kernel artifact contract and unified storage archive.
2. Dispatch prelink against that exact run/artifact and inspect report/log; fix any source/tool geometry failure through Actions.
3. Use the pinned XNU source contract to implement APFS load/register before `vfs_mountroot()` and validate it in Actions.
