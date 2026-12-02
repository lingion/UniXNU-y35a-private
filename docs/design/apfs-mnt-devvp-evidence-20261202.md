# APFS kext: vfs registration, mnt_devvp ownership and mount-path evidence (static)

Date: 2026-12-02
Author: apfs-binary-v2 (independently verified by apfs-check-v2, board #98/#99/#100/#101/#102/#122/#123)
Status: STATIC binary + source evidence only. `runtime_qualified=false`, `device_run_allowed=false`.

Full disassembly offsets and source citations live in the (non-worktree) report
`/Users/lingion_k/.gemini/antigravity/brain/cafef86b-6071-4004-9d86-972a05392c7d/scratch/apfs-check-v2-report.md`.
Repro artifacts (apfs-check-v2): `/tmp/apfs-check-v2/{apfs_standalone.macho,disasm.txt,macho.py}`.

## 1. Kernel / kext offset mapping

- Embedded APFS Mach-O header: kernel file offset `0x94de80` (9756288), UUID `3908938a-fdeb-30d1-8b4f-a6366d143daf`.
- Prelink plist binds `_PrelinkExecutableLoadAddr=0xfffffff005f71e80`, executable size `0x25f01`, kmod info VA `0xfffffff0077c72ec`.
- `0x1b4289b` is the byte position of the apfs entry inside `__PRELINK_INFO`. It is NOT a segment base. `__PRELINK_INFO` starts at file `0x1ad0000` (size `0x204000`).
- The mapping is per HOST segment, not a single kext slide:
  `file = host.fileoff + (VM - host.vmaddr)`.

| Kext region | VM | Real file offset |
|---|---|---|
| kext `__TEXT` | n/a (header) | `0x94de80` |
| `__TEXT_EXEC` base | `0xfffffff0069b4000` | `0x1390000` |
| `__DATA_CONST` | `0xfffffff006f7ee40` | `0x195ae40` |
| kext `__DATA` (in `__PRELINK_DATA`) | `0xfffffff0077c7080` | `0x1ab3080` |

- The kext Mach-O's own `__DATA fileoff=0x1855200` would map to `0x21a3080`, past EOF. It is stale.
- `/tmp/y35a-ipsw/apfs_kext.macho` has wrong `__DATA` and is malformed. Do NOT use it for data evidence. Use `/tmp/apfs-check-v2/apfs_standalone.macho` instead.

## 2. Registration (`install_apfs_vfs_fs`)

- `install_apfs_vfs_fs` = VM `0xfffffff0069bf6f8` (`__TEXT_EXEC+0xb6f8`).
- Sole `_vfs_fsadd` call at `+0xb77c`, via stub #295 / GOT+0xa48, to kernel `_vfs_fsadd=0xfffffff00720e3f0`.
- The 64-byte `vfs_fsentry` is built on the stack at `sp+24` at runtime. There is no static vfs_fsentry in data.
- `vfe_vfsops=0xfffffff006f840c8` (`__DATA_CONST.__const+0x4598`, file `0x19600c8`); `vopcnt=5`; `vfe_opvdescs=0xfffffff0077c7090` (`__DATA+0x10`).
- fsname `"apfs"` at VM `0xfffffff005f8e547`, file `0x96a547`.
- Handle slot at `__DATA+0xb80` = VM `0xfffffff0077c7b80` = file `0x1ab3c00` (= `0x1ab3080 + 0xb80`).
- `apfs_vfsop_mount` = `0xfffffff0069b4000 + 0x36180` = **`0xfffffff0069ea180`**.

## 3. vfe_flags = 0x00016479

Instructions: `mov w8,#0x6479; movk w8,#1,lsl#16; str w8,[sp,#68]`.

Decodes to: THREADSAFE `0x1` | NOTYPENUM `0x8` | LOCALVOL `0x10` | 64BITREADY `0x20` | NATIVEXATTR `0x40` | READDIR_EXTENDED `0x400` | VNOP_PAGEINV2 `0x2000` | VNOP_PAGEOUTV2 `0x4000` | VNOP_SECLUDE_RENAME `0x10000`.

GENERICMNTARGS `0x200` is clear.

## 4. VFC_VFSLOCALARGS derivation

`VFC_VFSLOCALARGS` is not a literal in the kext. XNU `vfs_fsadd` derives it:
if `(vfe_flags & VFS_TBLLOCALVOL) && !(vfe_flags & VFS_TBLGENERICMNTARGS)` then set `VFC_VFSLOCALARGS` (`kpi_vfs.c:923-927`, source 494ffe1c).
For APFS this gives LOCALARGS=true and GENERICARGS=false.

## 5. mnt_devvp ownership

- Assigned only by VFS `mount_common` (`vfs_syscalls.c:842-936`): the local-args path copies `devpath`, runs namei, validates and opens the vnode, then `mp->mnt_devvp = devvp` at line 936.
- APFS `vfs_mount` (`0xfffffff0069ea180`) only CONSUMES `devvp`: `VNOP_IOCTL(devvp, 0x4006448 /* DKIOCGETBLOCKCOUNT */)` and `vnode_specrdev(devvp)` at `__TEXT_EXEC+0x366f4/+0x36900/+0x36a60`. It has no store to `mp->mnt_devvp`.
- The full `dev_t` from `vnode_specrdev` feeds the APFS dev lookup helper (`__TEXT_EXEC+0x11f00`). Compare the full `dev_t`, not the minor number alone.
- Unmount (`vfs_syscalls.c:2131`) closes the mounted-on vnode only when `mp->mnt_devvp != NULL && VFC_VFSLOCALARGS`.

## 6. kernelmount guard (`vfs_syscalls.c:731`)

- Stock XNU rejects `kernelmount && (vfc_vfsflags & VFC_VFSLOCALARGS)` with EINVAL.
- `kernelmount` is TRUE only via the `kernel_mount()` entry (`vfs_syscalls.c:269 -> mount_common(..., TRUE) at :298`).
- It does NOT apply to the current resolver path. Per apfs-check-v2 #109, `native-y35a-data-mount-v1.patch:143` calls the KPI `mount()` (`:316`) -> `__mac_mount` (`:426`) -> `mount_common(..., FALSE)` (`:387`).
- Provenance note: apfs-binary-v2 has NOT independently re-read patch:143. That call chain is relayed from #109.
- This withdraws the earlier #100 'must patch/bypass' wording and the #103 P0 framing for the current path.
- Condition: if any caller later switches to `kernel_mount()`, :731 becomes a hard EINVAL for apfs.

## 7. Real pre-launchd gates for the mount() route (from #109/#110)

1. `/dev/<bsdName>` must already exist as a VBLK node. `mount_common:842-875` does copyin(devpath) and namei(UIO_USERSPACE), and returns ENOTBLK otherwise. This is a devfs-ordering design gate.
2. The first-exec cred must be uid 0 (`suser()==0`, `kern_prot.c:1881`). For a non-root cred, :705 silently ORs `MNT_NOSUID|MNT_NODEV` (plus `MNT_NOEXEC` if already set), and the rw Data mount hits `vnode_authorize(devvp, READ|WRITE)` at `:885-893`.

Withdrawn: #109 point 3 (scratch/EFAULT). Scratch is allocated with `mach_vm_allocate_kernel` on the first-exec process's own map, so the devpath is user-reachable (#110).

## 8. Evidence boundary / still UNVERIFIED

- All of the above is static binary + source evidence. There is no Y35A runtime or device evidence.
- UNVERIFIED: whether `/private/var` is a snapshot mount. Keep NULL `mnt_devvp` as CONFLICT / fail-closed until proven.
- UNVERIFIED: IOMedia `Content` (vs `Content Hint`) pre-launchd readability and timing (#103).
- UNVERIFIED: runtime Data-volume mount ownership and kernelmount acceptance on real hardware.
- `device_run_allowed=false` is unchanged.
