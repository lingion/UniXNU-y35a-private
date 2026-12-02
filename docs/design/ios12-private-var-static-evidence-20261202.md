# iOS 12.4.1 (16G102) `/private/var` static evidence — 2026-12-02

Author: var-mount-v2 (swarm). Scope: read-only static forensics of local IPSW/rootfs artifacts plus repository cross-checks. Companion to `docs/design/data-mount-resolver-v2-design-20261202.md`, `docs/design/CLARIFY-mntonname-exact-match-20261202.md`, and `docs/references/data-mount-resolver-refs-20261202.md`. Board record: #93.

> [!IMPORTANT]
> Evidence class boundary used throughout this document:
> - **DMG-DIRECT** — read directly from the stock 16G102 System OS DMG mounted read-only on the host. Confirms the shipped root filesystem layout, but says nothing about a booted device.
> - **FSTAB-STATIC** — static content facts; proves a config path exists, not that it succeeds at runtime.
> - **BINARY-STATIC** — strings/symbols from shipped Mach-O binaries; proves code paths exist, not that they run.
> - **RUNTIME-UNVERIFIED** — requires device/trace evidence. `device_run_allowed=false` applies.

## 1. Artifacts inspected

| Artifact | Identity check |
| --- | --- |
| `/Volumes/Mobile/unixnu-research/dl/iPad_64bit_12.4.1_16G102.ipsw` | 3,053,369,741 bytes; SHA256 `8a7f0750…` per `docs/board/pivot-ios12.md:21` |
| `/Volumes/Mobile/unixnu-research/dl/048-78033-095.dmg` | 2,826,117,884 bytes == IPSW member size (`unzip -l`); BuildManifest `BuildIdentities:0:Manifest:OS:Info:Path` = `048-78033-095.dmg`, DeviceClass j81ap, RestoreBehavior Erase. SHA1 not recomputed this round (HFS+ USB read ≈15 MB/s, aborted); `pivot-ios12.md:91` records SHA1 == manifest |
| `/Volumes/Mobile/unixnu-research/dl/bm16G102/BuildManifest.plist` | j81ap Erase identity 0: OS=`048-78033-095.dmg`, RestoreRamDisk=`048-78047-096.dmg` |

System DMG attach chain (host, read-only, detached after): `hdiutil attach -readonly -nomount` → `/dev/disk8` GPT (`disk8s1` EFI, `disk8s2` Apple_APFS) → container `/dev/disk10`, single volume `disk10s1`, name `PeaceG16G102.J81J82J85mJ86mJ87mJ96J97OS`, **Case-sensitive APFS**, role "No specific role", volume UUID `943918E9-4137-3834-886B-D09BB564C585`. Mounted with `mount -t apfs -o ro,nobrowse`.

**IPSW composition (DMG-DIRECT):** the IPSW contains **no Data-volume DMG** — only `048-78033-095.dmg` (System OS), `048-78047-096.dmg` (customer RestoreRamDisk, IM4P `rdsk`), `048-76167-096.dmg` (update ramdisk). The Data volume is created on-device during restore; its layout is not shipped in the IPSW and cannot be inspected from these artifacts.

## 2. `/private/var` directory-vs-symlink (DMG-DIRECT, CONFIRMED)

`lstat`/`readlink` on the mounted System volume:

| Path | Type | Details |
| --- | --- | --- |
| `/private` | **Directory** | inode 157391, `drwxr-xr-x root:wheel`, 3 entries: `etc`, `system_data`, `var` |
| `/private/var` | **Directory** | inode 157392, `drwxr-xr-x root:wheel`, 22 entries |
| `/var` | **Symlink** → `private/var` (relative) | inode 170981, `lrwxr-xr-x` |
| `/etc` | Symlink → `private/etc` | inode 157765 |
| `/tmp` | Symlink → `private/var/tmp` | inode 169804 |

`/private/var` ships populated with stub directories: `Keychains`, `db`, `empty`, `folders`, `installd`, `log`, `logs`, `mobile`, `msgs`, `networkd`, `preferences`, `root`, `run`, `staged_system_apps`, `tmp`, `vm`, `wireless`, `Managed Preferences`, `MobileAsset`, `MobileDevice`, `audit`, `buddy`.

Verdicts:

1. **`/private/var` is a real directory that serves as a mount point, not a symlink.** This closes the open question recorded at `docs/coordination/claude-codex-sync/LOG.md:4302`, `:4313`, `:4380` and `docs/design/CLARIFY-mntonname-exact-match-20261202.md:45` ("iOS 上 `/private/var` 是否真的是独立 mount 的挂载点，还是符号链接到 `/var`"). The symlink direction is the reverse: `/var` points **into** `/private/var`.
2. Consequently `vfs_getvfs_by_mntonname("/private/var")` with the literal string is the correct idempotency query key on a stock System root; a `/var`-keyed query would never match any mount (`f_mntonname` is never recorded as `/var` — see §3).
3. `scripts/stage-ios12-root.py:83-86` `ROOT_SYMLINKS` comment ("the iOS flat-root layout the system volume itself uses") is **CONFIRMED**: the RAMDisk-staged root reproduces the stock layout, and `:77-79` `EMPTY_DIRS` creates `private/var/*` as real directories.
4. `scripts/ci/build_y35a_data_apfs_seed.py:118-119` (seeded Data root must have `private` and `private/var` as real directories, no symlink traversal) is **CONSISTENT** with the stock System layout — the seeded Data root mirrors stock shape.

## 3. `f_mntonname` recording (source-static, commit 494ffe1c)

XNU 4903 reference: `/Volumes/Mobile/unixnu-research/UniXNU-y35a/upstream-refresh/2026-11-11/sources/xnu-ios12/repo` @ `494ffe1c29d37ca720c37328feb83069c9641b67`.

- `bsd/vfs/vfs_syscalls.c:773`: `strlcpy(mp->mnt_vfsstat.f_mntonname, cnp->cn_pnbuf, MAXPATHLEN);` — the recorded mount point is the **namei path buffer**.
- `bsd/vfs/vfs_lookup.c:1588-1601`: symlink traversal rewrites `cnp->cn_pnbuf` with the expanded path.

Therefore on a stock System root: `mount("/var")` is recorded as `/private/var` (expansion), and `mount("/private/var")` is recorded literally (no link at that path). Both land on the same `f_mntonname`. The v4/v5 literal `"/private/var"` query has no `/var`-vs-`/private/var` divergence hazard on stock layout. (FIX-7 in the v4 defect list described this mechanism; this document supplies the on-disk fact that makes it a non-issue.)

## 4. fstab (FSTAB-STATIC + BINARY-STATIC)

`/private/etc/fstab` is a **real file, 76 bytes**:

```
/dev/disk0s1 / hfs ro 0 1
/dev/disk0s1s2 /private/var hfs rw,nosuid,nodev 0 2
```

- This is the fstab referenced by `scripts/stage-ios12-root.py:69-71` ("the system fstab names /dev/disk0s1/s2"); that comment is **CONFIRMED** as content.
- The content is an HFS-era placeholder: `disk0s1s2` does not exist on an APFS-device boot, and the type is `hfs`, not `apfs`. **This fstab line cannot be what mounts the Data APFS volume on a real 12.4.1 device.**
- `/sbin/mount` imports `_setfsent`, `_getfsent`, `_getfsspec`, `_getfsfile`, `_endfsent` (`nm -u`), handles `noauto`, `getmntinfo`, and execs `mount_%s` (`%s/%s.fs/%s/mount_%s`). So `mount -a`/`-t nonfs` genuinely consumes fstab and dispatches per-type helpers: `/sbin/mount_apfs` → `../System/Library/Filesystems/apfs.fs/mount_apfs` (38,384 B arm64), `/sbin/mount_hfs` → hfs.fs helper.

## 5. launchd fstab boot job (BINARY-STATIC)

`/sbin/launchd` (310,944 B arm64, links only libSystem.B 1252.250.1) embeds an early-boot job table under a `Boot` key. Extracted via `strings` (adjacent jobs: `keybag`, `restore-datapartition`, `tzinit`, `data-protection`, `recovery-mode`, `fsck-safe`):

```
<key>fstab</key>
<dict>
  <key>RequireSuccess</key><true/>
  <key>RequireRun</key><true/>
  <key>ProgramArguments</key>
  <array>
    <string>mount</string>
    <string>-vat</string>
    <string>nonfs</string>
  </array>
  <key>Program</key>
  <string>/sbin/mount</string>
</dict>
```

**Meaning:** stock userspace **does** have a launchd-owned fstab mount pass (`/sbin/mount -vat nonfs`) that runs after launchd starts, with `RequireSuccess=true`. But per §4 its input fstab content is a stale HFS placeholder, so on a real APFS device this job's success/failure semantics are what matter and are **RUNTIME-UNVERIFIED**.

Non-owners ruled out (DMG-DIRECT):
- `com.apple.mobile.storage_mounter.plist` (LaunchDaemons, 322 daemons total): LaunchEvents match **only removable USB storage** (`IOPropertyMatch removable=1`, parent `IOUSBHostDevice`, class `IOBlockStorageDevice`). Not the internal Data-volume mounter.
- `/usr/libexec/init_data_protection` → symlink to `seputil` (SEP keybag utility). Not a mounter.

## 6. Data-volume ownership conclusion

- **CONFIRMED (static):** a userspace fstab mount pass exists (launchd → `/sbin/mount -vat nonfs`, §5) and fstab names `/private/var` as a mount target (§4). A kernel root-flow mount path exists in principle (root is mounted by `bsd_init`/`vfs_mountroot` per refs doc), but no stock XNU 4903 source shows a `/private/var` Data mount routine (`NONE-FOUND` records in `docs/references/data-mount-resolver-refs-20261202.md:153-159` stand).
- **RUNTIME-UNVERIFIED:** which component actually mounts the real Data APFS volume on a booted 12.4.1 device (kernel pre-launchd, launchd fstab pass with rewritten fstab, or another userspace component) is **not provable from the IPSW**. The IPSW ships no Data volume at all (§1), and the shipped fstab cannot mount APFS Data (§4).
- **Do not** upgrade "launchd owns Data via fstab" to confirmed; the embedded `fstab` job proves a *mechanism*, not a working Data contract. This is consistent with, and now concretizes, the refs doc's `NONE-FOUND launchd/fstab Data mount contract`.

## 7. Design relevance (v4/v5 idempotency, pre-launchd kernel mount HACK)

1. `vfs_getvfs_by_mntonname("/private/var")` literal-key idempotency check is correct against stock layout (§2, §3). REFUTES the "symlink risk" hypothesis in `CLARIFY-mntonname-exact-match-20261202.md:45` for 16G102.
2. On a **stock System DMG root**, `/private/var` exists as a directory pre-launchd (§2) — the pre-launchd kernel `mount()` covers an existing directory vnode, same shape as stock; post-mount `vnode_lookup("/private/var")` resolves through a real dir, no symlink surprises.
3. On the **RAMDisk staged root**, `stage-ios12-root.py:77-79` creates `private/var/*` as real dirs and deliberately excludes fstab (`:69-71`), so launchd's `mount -vat nonfs` job finds no fstab and cannot double-mount the kernel-mounted Data volume. No conflict with the kernel HACK on this path.
4. On a **stock DMG root**, launchd's `fstab` job (`RequireSuccess=true`) will re-read `/etc/fstab` naming nonexistent `/dev/disk0s1s2` (§4). Whether that fails the job and how `RequireSuccess` failure affects boot is **RUNTIME-UNVERIFIED** — a new consideration for any "stock System volume as root" profile.
5. `build_y35a_data_apfs_seed.py:118-119` seed-shape constraint matches stock (§2.4) — keep it.

## 8. UNVERIFIED / blockers

1. Data APFS volume mount owner on a real device — RUNTIME-UNVERIFIED (§6). No device trace exists; `device_run_allowed=false`.
2. SHA1 of `048-78033-095.dmg` not recomputed this round (host I/O bound; relied on `pivot-ios12.md:91` + exact IPSW member size + BuildManifest path match). A future re-verification can reuse the §1 attach chain.
3. RestoreRamDisk `048-78047-096.dmg` (IM4P `rdsk` wrapping raw HFSX, `HX` magic at 0x400) was not mounted this round: `hdiutil attach` refuses raw HFSX without a UDIF wrapper. Its launchd/mount binaries are recorded as byte-identical to the System volume in `pivot-ios12.md:97`, so §5 findings apply to it transitively (BINARY-STATIC via pivot record, not re-verified).
4. Runtime `RequireSuccess` semantics of the launchd `fstab` job against a stale fstab entry (§7.4).
5. DeviceTree/EFI-level volume selection and iBoot Data-partition layout were out of scope (DarwinBoot handoff covers RAM disk only, per refs doc).

## 9. Provenance

- All reads read-only; no worktree edits except this file; nothing written to `/Volumes/Mobile` or device.
- Temp mount state fully torn down: APFS volume detached (`hdiutil detach /dev/disk8`), mountpoints removed, scratch under `/tmp/y35a-var-mount` only.
- Host commands used: `hdiutil attach -readonly -nomount`, `mount -t apfs -o ro,nobrowse`, `ls/stat/readlink/lstat`, `strings`, `nm -u`, `otool -L`, `plutil`, `unzip -l`.
- XNU source refs: `REF bsd/vfs/vfs_syscalls.c:773 494ffe1c`, `REF bsd/vfs/vfs_lookup.c:1588-1601 494ffe1c`.
