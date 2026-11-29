# UniXNU Y35A state

Updated: 2026-11-29T22:54:31Z
Goal: iOS 12.4.1 on vivo Y35A to launchd, interactive SpringBoard and driver matrix. D1/D2/D3: NOT_MET.
Active branch: `codex/unixnu-ci-package-v2`; latest pushed SHA `63bad1178bcaac744579d4762480dc92839593f8`.
Repository: PUBLIC; it must remain PUBLIC.
Device: not queried or operated; `device_run_allowed=false`; persistent writes: none.
All UniXNU builds, tests, gates and packages run only in GitHub Actions. `/Volumes/Mobile` is forbidden.

## Latest CI evidence

- Native execute `46317437468` succeeded on `63bad117`; kernel SHA `1e8c20e7e82ea7967d598872559542b2769bcbb483be7a2fbd82188d70cd89f2`; artifact `15332842190`, digest `sha256:6fc7ab98af832ea82a034c5df225c1cc64a39e551c2b3da77d6b5695b7a6b2b7`.
- Package producer `46318835566` succeeded; root-tree artifact `15333077194`, digest `sha256:e5023989ac1b435c6fd2c86e66f02abf16e57d8098cac811091f2b39fd123200`.
- Combined System/Data APFS run `46315529407` succeeded; artifact `15332977821`, digest `sha256:1921a01957e6c6ac894c4796345f24aaaefb22b8258fb007530d90bb97fccebe`; offline and non-bootable.
- TF/APFS intermediate `46319265547` succeeded; artifact `15333012807`, digest `sha256:b5dbe545de2dfc5ccd646566057b6b28f62bc05922f3296b94acb8b1db958d5d`; stock QCDT provenance passed.
- External-root diagnostic package `46319763991` succeeded; artifact `15333825175`, digest `sha256:2641026d475e54516b46cb9389bf6fe0e1b774f4baf1f16d629524da8efab491`.

## Current blockers

- Package qualification is `bootable=false`, `runtime_qualified=false`, `root_selection_status=unverified`, `emmc_fallback_status=unavailable`, and `device_run_allowed=false`.
- TF UUID is bound into the diagnostic boot args, but linked `IOFindBSDRoot` behavior, `/private/var` Data mounting, physical card binding and eMMC fallback are not verified.
- No device run plan is authorized; D1/D2/D3 remain unmet.

## Next

Use exact XNU 4903 source/reference evidence to implement and CI-verify the linked TF root-selection, Data mount and first-read/card-failure eMMC fallback path. Keep all device and persistent-write gates closed until those linked/package/probe gates exist.
