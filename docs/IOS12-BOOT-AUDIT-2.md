# IOS12-BOOT-AUDIT-2 (W6-4) — 16G102 blockers beyond hw.targettype

Base: work clone `/tmp/w6-4-work` @ d42bceac; XNU `/tmp/w6-4-xnu` = 494ffe1c + 50/50 `ios12-bringup-v1` patches applied cleanly.
DMG `048-78033-095.dmg` was attached read-only at `/tmp/w6-4-dmg`, then detached (`mount | grep` was empty).

## P0 (proven, or very likely to abort/shutdown)

### P0-1 Stock `/etc/fstab` against an APFS root plus a kernel-premounted /private/var
- `private/etc/fstab` (stock): `/dev/disk0s1 / hfs ro 0 1` and `/dev/disk0s2 /private/var hfs rw,nosuid,nodev 0 2`.
- launchd's embedded boot task `fstab` runs `/sbin/mount -vat nonfs` with `RequireSuccess=true, RequireRun=true`.
- launchd strings show the failure path: `boot task failure: %s - %s` / `Boot task failed: %s` / `Shutting down in 3 seconds.`
- Y35A root is APFS (preroot-provider-v2 / tf-emmc-root-fallback-v4). `/private/var` is mounted in the kernel by `native-y35a-data-mount-v2` (an `apfs` mount() from `load_init_program`).
- Result: the `/private/var` line names the wrong device node and fs type (hfs). The root line asks for an hfs update on an APFS mount. `/sbin/mount` exits non-zero, which makes this a RequireSuccess failure and launchd shuts down. Static inference is strong: the strings and the policy were both read. A runtime exit code has not been observed.
- Fix: `drafts/patches/w6-4-stage-fstab-jetsam-256mb.patch` adds `--fstab-root-dev` and stages `<dev> / apfs ro 0 1` with no /private/var line.

## P1 (hang/thrash risk, or benign with caveats)

### P1-1 MACF / Sandbox without Sandbox.kext
- `__mac_syscall` (security/mac_base.c): if no `mpc_name` match, `error = ENOPOLICY` (103). `CONFIG_MACF` is on (config/MASTER:521).
- Imports: launchd uses `sandbox_check_by_audit_token` and `SANDBOX_CHECK_NO_REPORT` (plus `abort_with_reason` and `memorystatus_control`). notifyd uses `sandbox_check`. amfid, backboardd and SpringBoard import no sandbox_init/__mac_syscall.
- libsystem_sandbox treats a failed `__mac_syscall` as an error return, not an abort. launchd's `abort_with_reason` import is shared with the hw.targettype path. No sandbox-specific abort string was found. **The per-call-site branch was not disassembled (open item).** Expected effect: checks fail open or closed per caller. Jobs with `SandboxProfile` may fail to spawn (P1), and the essential daemons have none.

### P1-2 APFS RO->RW MNT_UPDATE
- vfs_syscalls.c `mount_common` MNT_UPDATE path rejects with: EINVAL (not VROOT), EBUSY (unmount in progress), ENOTSUP (RELOAD on rw), EINVAL (dropping CPROTECT), ENOTSUP (downgrading MNTK_BACKS_ROOT), suser, and `mac_mount_check_remount`.
- None of these block a root rw-upgrade by uid 0. Whether APFS accepts it is decided by apfs.kext's `vfs_mount` update path. For sealed/snapshot roots apfs normally needs the snapshot to be writable, or it rejects with EPERM. This was not proven here.
- With the staged fstab line `ro`, no RW upgrade is requested, which removes the question. RW root is not needed because /private/var is writable.
- Note from the data-mount-v2 header: if /private/var is already mounted, mount() returns EBUSY and the kernel panics before launchd. This can only happen if another pre-launchd mount ran first.

### P1-3 Jetsam on 256 MB
- J81 plist: backboardd `ActiveSoftMemoryLimit -1, JetsamPriority 17`. notifyd soft limit 30 MB. SpringBoard has `EnablePressuredExit 0`.
- Kernel: thresholds scale with `max_mem` (`critical_threshold_percentage=5`, delta %). There is an explicit `max_mem <= 512MB` branch (JLD 8 s window). A 256 MB machine gives a critical threshold of about 12.8 MB.
- J81 was sized for 2 GB. Unlimited backboardd and SpringBoard plus the 1.2 GB DSC mappings (file-backed, purgeable) put thrash/kill pressure on SpringBoard (P1, not a launchd kill). launchd is not a jetsam candidate.
- No kernel clamp is required. If needed, use the existing boot-arg `kern.jetsam_critical_threshold` instead of a code patch.
- Mitigation: `--jetsam-profile y35a-256mb` (SpringBoard 96, backboardd 48, notifyd 8, Global 16 MB, total < 256). A plist is data, not code, so it needs no TrustCache entry. Overlay integrity is still covered by the manifest sha256.

### P1-4 IOKit / sysctl waits
- launchd: `hw.targettype` (known P0, already handled), `kern.bootargs`, `kern.minimalboot`, `kern.osversion` etc. Only hw.targettype has an abort string (`sysctl hw.targettype was not set`).
- backboardd and SpringBoard import IOServiceMatching/GetMatchingService(s)/IORegistryEntryFromPath and sysctlbyname. A missing IOMobileFramebuffer or IOHIDSystem service makes them wait or crash-loop (P1 hang). No abort string was proven statically. notifyd has no IOKit imports (benign).

## TMARK
Used: 0x56 0x57 0xC2 0xC9 0xDE 0xDF 0xE2 0xE9. 0xEA..0xEF are free. The new patch is userspace-only and uses no TMARK.

## Open items
1. Disassemble the launchd/libsandbox branch after `sandbox_check_by_audit_token`.
2. Runtime check of APFS `MNT_UPDATE` rw on the Y35A root.
3. Run-time IOKit service list for backboardd.
