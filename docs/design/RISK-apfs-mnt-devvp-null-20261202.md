# 关键结构性风险：APFS 挂载的 `mnt_devvp` 可能为 NULL

日期：2026-12-02
状态：**未定论，需要在 SOURCE 阶段前核实。若成立，将同时影响 v1 和 v5 的设计。**

## 问题

`vfs_devvp(mp)`（`REF bsd/vfs/kpi_vfs.c:792-802`）只是返回 `mp->mnt_devvp` 并 `vnode_get` 一次。如果 `mp->mnt_devvp == NULLVP`，它返回 `NULLVP`。

而 `mp->mnt_devvp` **不是所有挂载都会设置**。直接读取 `bsd/vfs/vfs_syscalls.c:844-846`：

```c
if (vfsp->vfc_vfsflags & VFC_VFSLOCALARGS &&
    !(internal_flags & KERNEL_MOUNT_SNAPSHOT)) {
    /* 解析 devpath、lookup 设备 vnode、VNOP_OPEN */
    ...
    mp->mnt_devvp = devvp;      /* 第 936 行 */
}
```

只有当该文件系统的 `vfsops` 声明了 `VFC_VFSLOCALARGS` **且** 挂载不是 snapshot 挂载（`KERNEL_MOUNT_SNAPSHOT`）时，`mnt_devvp` 才会被设置。否则 `mp->mnt_devvp` 保持 `vfs_rootmountalloc_internal` 的 `bzero` 初始值（`NULLVP`）。

另一条设置路径是 root mount：`REF bsd/vfs/vfs_subr.c:1119`（`mp->mnt_devvp = rootvp`）和 `:1137`（rootvp 被 vfc_mountroot 替换时修正）。这是**系统根**挂载专用，不是普通的 Data 卷挂载。

## 对本项目的具体影响

### 影响 v1（已 REFUTED，但用于说明风险范围）

`REF patches/xnu/native-y35a-data-mount-v1.patch` 的挂载后验证：

```c
mount_t dataMount = vnode_mount(dataRoot);
vnode_t deviceNode = vfs_devvp(dataMount);
dev_t actual = deviceNode ? vnode_specrdev(deviceNode) : NODEV;
...
int valid = actual == selected && !readOnly && ...;
return valid ? 0 : EAUTH;
```

若 `mnt_devvp` 为 NULL → `deviceNode` 为 NULL → `actual = NODEV` → `valid = false` → 返回 `EAUTH` → 调用点 `panic("Y35A Data mount before launchd failed: 4")`。

**即：如果 APFS 不设置 `mnt_devvp`，v1 的挂载后自检会必然失败并 panic，这与 `boot-uuid-media` 缺陷是两个独立的致命问题。**

### 影响 v5

v5 的幂等检查 `existing_dev = vnode_specrdev(vfs_devvp(mp))` 是**整个设备比对的核心**。若 `mnt_devvp` 为 NULL：
- `devvp == NULL` → `goto out` → 返回 `CONFLICT`
- 即：**任何已存在的 `/private/var` 挂载都会被判定为"冲突"**，幂等永远不可能成功，每次都会 panic。

## 未知量（必须核实）

1. **APFS 文件系统的 `vfsops` 是否声明 `VFC_VFSLOCALARGS`？** APFS 是独立的 kext，不在本 XNU 参考树内（`bsd/vfs/` 只有 VFS 框架，没有 APFS 实现）。无法从当前参考树确认。
2. **iOS 的 `/private/var` 挂载是否是 snapshot 挂载？** 如果是 `KERNEL_MOUNT_SNAPSHOT`，即使 APFS 有 `VFC_VFSLOCALARGS` 也不会设置 `mnt_devvp`。
3. `vfs_rootmountalloc_internal`（`vfs_subr.c:995-996`）对 `struct mount` 做 `bzero`，之后只有上述两条路径设置 `mnt_devvp`。这确认了"未设置即为 NULL"的判断。

## 可选的规避/替代方案（若风险成立）

1. **改用 `f_mntfromname` 字符串比对**：`mp->mnt_vfsstat.f_mntfromname` 在 `vfs_syscalls.c:872` 由 `strlcpy(mp->mnt_vfsstat.f_mntfromname, nd.ni_cnd.cn_pnbuf, MAXPATHLEN)` 设置——但这也在 `VFC_VFSLOCALARGS` 分支内，**同样依赖同一条件**，不能作为替代。
2. **改用 `mp->mnt_vfsstat.f_fsid` 比对**：`fsid` 由 `vfs_getnewfsid` 生成（`vfs_subr.c:1305+`），对所有挂载都会设置。但 `fsid` 是运行时生成的，不直接对应 UUID 或设备号，需要在首次挂载后记录，适合"第二次调用时确认是不是同一个 mount"但不适合"确认是不是目标设备"。
3. **改为在 resolver 侧返回 IOMedia 的 BSD 名称，并在幂等检查里用 `mp->mnt_vfsstat.f_mntonname` + 已挂载卷的 `vfs_statfs` 其它字段比对**——需要重新设计。
4. **最保守**：承认在 `mnt_devvp == NULL` 时无法可靠判断"是否同一目标"，此时幂等检查退化为"只要已挂载就视为成功"（因为 pre-launchd 阶段不会有第三方挂载 `/private/var`），并把这个退化登记为 HACK。

## 核验范围声明

本条已直接读取确认：
- `vfs_devvp` 实现（`kpi_vfs.c:792-802`）：只返回 `mnt_devvp`，NULL 时返回 NULLVP。
- `mnt_devvp` 的两条设置路径（`vfs_syscalls.c:936` 在 `VFC_VFSLOCALARGS && !KERNEL_MOUNT_SNAPSHOT` 分支内；`vfs_subr.c:1119,1137` 是 root mount）。
- `struct mount` 的 `bzero` 初始化（`vfs_subr.c:995-996`）。
- 未确认：APFS 的 `vfsops.vfc_vfsflags` 是否含 `VFC_VFSLOCALARGS`；iOS `/private/var` 是否 snapshot 挂载。这两项 APFS 内部实现不在当前参考树内，需要其它来源（APFS kext 反汇编、iOS 运行时 ioreg 输出、或社区资料）才能确认。

本文件只新建，未修改任何既有文件，未运行构建/测试/git 写操作/设备命令。
