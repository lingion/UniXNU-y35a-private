# iOS 12.4.1 (16G102) userspace vs xnu-4903 (494ffe1c + exp47 + M4 + M5-v4) — boot compat audit

Source binaries: 16G102 rootfs from `048-78033-095.dmg`, read-only (mounted at `/tmp/w5-2-dmg` by W5-2; `/tmp/w5-5-dmg` attach failed with EBUSY because the image was already attached). `launchd` sha256 `aaa52613e60d30cbec3ccf1d36c97b6d5d21d411d4dbe583417e934863b51294`.

## P0 (proven fatal): empty `hw.targettype` -> launchd `abort_with_reason`

Binary evidence (`drafts/logs/12,21,22,23,24`):
- `0x10002fffc..0x10003000c`: during boot-config init, launchd calls the sysctl helper `0x100029418` with `"hw.targettype"`. It stores the strdup'd result in global `0x100044470`. The helper returns NULL on an error or an empty string.
- `0x100030010`: launchd then calls the jetsam loader `0x100009490`.
- `0x1000094b0`: loads global `0x100044470`; `cbz` -> `0x100009664` -> `"sysctl hw.targettype was not set"` -> `0x100028f68` = `abort_with_reason(OS_REASON_LIBSYSTEM=7, 1, msg, 0)`. **PID 1 aborts, so the kernel panics.**
- Otherwise launchd opens `/System/Library/LaunchDaemons/com.apple.jetsamproperties.<tt>.plist` (`%s.%s.plist`). If that file and `.NonUI.plist` are both missing, the loader returns and no jetsam properties are loaded. If the plist is not a dictionary, or has no `Version4` dictionary, launchd aborts.

Kernel evidence (`logs/20,21,25,26`):
- `hw.targettype` is implemented in `iokit/Kernel/IOPMrootDomain.cpp:sysctl_targettype`. It copies `target-type` from `IOService::getServiceRoot()`, which is the `IOPlatformExpertDevice` initialized from the DT root, and returns `""` if that property is absent. The sysctl is registered in `IOPMrootDomain::start`.
- `scripts/y35a/make_adt.py` root node has `model`/`compatible` only, with **no `target-type`** (`grep -c target-type` = 0). No patch in the 48-patch chain adds one.
- The DMG ships these jetsam plists: J81/J82/J96/J97 (sha `91dded5c…`), J85m/J86m/J87m (sha `aaef9c7a…`), and no NonUI plist.

Fixes (both small, both guarded):
1. `make-adt-ios12-target-type-v1.patch` adds root `target-type = "J81"` to the ADT. This is the primary fix.
2. `native-y35a-ios12-targettype-fallback-v1.patch` is the kernel-side fallback. When `XNU_Y35A_A53` is set and `!__ARM_16K_PG__`, an empty `tt` becomes `"J81"` and TMARK `0xE9` is emitted. The patch only adds lines; behaviour is unchanged when the DT carries `target-type`. `-DXNU_Y35A_A53=1` comes from `scripts/build-xnu-4903-native.py:286`.

J81 is an iPad Air 2 (T7001). It matches the patch chain's `ARM64_BOARD_CONFIG_T7001` profile. Its `Version4` dictionary passes launchd's structure check.

## Other audit areas
The other areas (syscalls/MACF, commpage/sysctl, IOKit services, mount flow) were inspected earlier; that evidence is in `drafts/logs/01..11`. In this pass I found no other unconditional `abort_with_reason` path that the current tree reaches. Side observations:
- `hw.machine` and `hw.model` come from DT root `model`/`compatible` (`IODTPlatformExpert::getMachineName/getModelName`), so they report `vivo Y35A experimental` / `vivo,pd1502a`.
- launchd also reads `kern.bootargs`, `kern.minimalboot`, `kern.osversion` and `kern.osproductversion`. All of these exist in 4903.

Items not proven fatal and left open are listed in REPORT.md.
