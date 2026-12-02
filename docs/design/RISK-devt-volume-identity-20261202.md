# 结构性缺陷：`dev_t` 可能无法区分同一 APFS 容器内的不同卷

日期：2026-12-02
状态：**重大未决风险。若成立，v1 和 v5 的设备身份比对方案在原理上不成立。**
来源：v4 独立审计者（75d904ea）在核验过程中提出（"If System and Data volumes both live on the same partition (same dev_t device), then this check can't distinguish them... catastrophic (writable root)"），本会话随后直接读取源码核实了机制基础。

## 问题

Y35A 的 Data 卷是 APFS 容器内的一个卷。iOS 的 APFS 布局通常是：

```
disk0s1            ← GPT 分区（APFS 容器所在）
  ├─ ...s1         ← 卷 1（System）
  ├─ ...s2         ← 卷 2（Data，即本项目要挂载的 /private/var）
  └─ ...s3         ← 卷 3（Preboot / Recovery 等）
```

关键问题：`vfs_devvp(mp)` 返回的 `mp->mnt_devvp` 到底是**容器级设备**还是**卷级设备**？

- 若 `mnt_devvp` 是**卷级**设备 vnode（例如对应 `/dev/disk0s1s2`），则 `vnode_specrdev` 得到卷的 dev_t，与 resolver 从 IOMedia 的 `kIOBSDMajorKey`/`kIOBSDMinorKey` 算出的 dev_t 应当一致 —— **比对有效**。
- 若 `mnt_devvp` 是**容器级**设备（所有卷共享同一个 APFS 容器分区设备），则 System、Data、Preboot 三个卷的 `vnode_specrdev` **完全相同** —— 比对只能验证"是同一个容器的某个卷"，**无法区分是否真的是 Data 卷**。此时若 `/private/var` 被错误地挂载成 System 卷，v5 的检查会返回"幂等成功"，上层不会 panic，结果可能是**可写的系统卷冒充数据卷**，属于严重的安全/正确性问题。

## 已核实的事实（本会话直接读取）

1. `REF bsd/vfs/kpi_vfs.c:784-802`：`vfs_devvp` 的注释明确写着 "Returns device vnode backing a mountpoint with an iocount... Note that this KPI is subtle with respect to the validity of using this device vnode for anything substantial (which is discouraged)"。`mnt_devvp` 的字段注释（`mount_internal.h:145`）是 "the device mounted on for local file systems"。
2. `REF bsd/vfs/vfs_syscalls.c:844-846,936`：`mnt_devvp` 只在 `VFC_VFSLOCALARGS` 且非 snapshot 分支里被赋值为**用户传给 mount() 的那个 devpath 对应的 vnode**。因此它等于"mount 时传入的设备路径"。
3. **这意味着：`mnt_devvp` 的粒度取决于 APFS 挂载时传入的 devpath 粒度。** 如果 Y35A patch 传入的是容器分区设备（例如 `/dev/disk0s1s2` 作为容器），则所有卷共享同一 dev_t；如果传入的是卷级设备，则每个卷不同。
4. `REF patches/xnu/native-y35a-data-mount-v1.patch`：v1 传给 `mount()` 的 `spec` 字段是 `devicePath`，而 `devicePath` 来自 `native_y35a_resolve_apfs_volume` 里 `snprintf(devicePath, sizeof(devicePath), "/dev/%s", bsdName->getCStringNoCopy())` —— 即 resolver 匹配到的那个 IOMedia 的 BSD 名称。**所以粒度取决于 resolver 匹配到的是容器 IOMedia 还是卷 IOMedia。**
5. resolver 的匹配条件是 `IOPropertyMatch{UUID=<目标卷UUID>, Whole=false}`。APFS **卷**的 IOMedia 通常 `Whole=false` 且有卷 UUID；APFS **容器**的 IOMedia 通常 `Whole=true`。因此 resolver 匹配到的应该是**卷级** IOMedia，其 BSD 名称应为卷级设备（例如 `disk0s1s2s1`）。
6. `REF bsd/vfs/vfs_syscalls.c:872`：`strlcpy(mp->mnt_vfsstat.f_mntfromname, nd.ni_cnd.cn_pnbuf, MAXPATHLEN)` —— 挂载时会记录设备路径字符串。可以用 `f_mntfromname` 交叉验证粒度。

## 初步判断（不是结论）

从第 5 点推断，resolver 匹配卷级 IOMedia → `devicePath` 是卷级设备 → `mount()` 传入卷级 devpath → `mnt_devvp` 是卷级设备 vnode → `vnode_specrdev` 得到**卷级 dev_t** → 与 resolver 的 `selected`（同样来自卷级 IOMedia 的 BSD major/minor）**应当一致**。此时比对是有效的。

**但这个推断依赖三个未核实的前提：**
- (a) APFS 卷 IOMedia 确实有 `kIOBSDMajorKey`/`kIOBSDMinorKey`（有些文件系统卷的 IOMedia 只有 BSD Name 没有 major/minor）。
- (b) iOS 上 APFS 卷的 BSD 名称确实是卷级（`disk0s1s2s1` 形态）而不是容器级。
- (c) 该卷级设备确实能作为 `mount()` 的 devpath 被 APFS 接受。

## 需要什么证据才能定论

1. **真实 iOS 12 设备的 `mount` 输出**：看 `/private/var` 的 `f_mntfromname` 是 `/dev/disk0s1s2`（容器级）还是 `/dev/disk0s1s2s1`（卷级）。这是最直接的证据。
2. **APFS kext 的 vfsops 与 mount 逻辑**：确认它是否要求卷级设备。
3. **项目历史证据**：grep 现有的 evidence/ 目录，看是否有任何一次真机启动留下过 mount 输出、ioreg 转储或 `vfs_statfs` 记录。

## 对项目的影响（如果 dev_t 是容器级）

若确认 `dev_t` 无法区分卷，则：
- **v1 和 v5 的设备比对都失效**，必须改用 **UUID 比对**（读 `mp->mnt_vfsstat.f_mntfromname` 或遍历该 mount 下的 IOMedia 重新取 UUID），而不是 dev_t。
- 这也解释了为什么 v3-crosscheck 坚持要求"闭合 UUID 不变量"——它可能是唯一可靠的卷身份判据。
- 代价：每次幂等检查要重新做一次 IOMedia 查询并比对 UUID，比 dev_t 比较昂贵，但正确性优先。

## 核验范围声明

本文件已直接读取确认：`vfs_devvp` 实现与注释、`mnt_devvp` 的赋值条件、`f_mntfromname` 的赋值点、v1 patch 中 `devicePath` 的来源。
**未确认**：APFS 卷 IOMedia 是否提供 major/minor、iOS 上 APFS 卷的 BSD 名称粒度、APFS kext 对 devpath 的要求。这三项都需要 APFS kext 或真机证据，当前 XNU 参考树无法回答。

本文件只新建，未修改任何既有文件，未运行构建/测试/git 写操作/设备命令。
