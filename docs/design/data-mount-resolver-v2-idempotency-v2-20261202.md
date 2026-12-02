# Data mount 幂等设计 v2（修正版，取代原 idempotency-20261202.md 的 vnode_lookup 方案）

日期：2026-12-02
背景：原方案（`docs/design/data-mount-resolver-v2-idempotency-20261202.md`）被独立核验（`idempotency-xcheck`，见账本 2026-12-02T04:17:06Z）指出实质缺陷：`vnode_lookup(path, 0, ...)` 默认 `FOLLOW` 会跨越挂载点，已挂载时拿到的是上层卷根而非被覆盖目录本身，导致幂等检查失效，实际效果是 stock `EBUSY` → panic。本文档是修正版，直接使用 mountlist 查询代替 vnode_lookup。

## 修正方案

### 1. 判断是否已挂载：`vfs_getvfs_by_mntonname`

`REF bsd/vfs/vfs_subr.c:1279`（直接读取确认）：

```c
struct mount *
vfs_getvfs_by_mntonname(char *path)
{
	mount_t retmp = (mount_t)0;
	mount_t mp;

	mount_list_lock();
	TAILQ_FOREACH(mp, &mountlist, mnt_list) {
		if (!strncmp(mp->mnt_vfsstat.f_mntonname, path,
		    sizeof(mp->mnt_vfsstat.f_mntonname))) {
			retmp = mp;
			if (mount_iterref(retmp, 1)) {
				retmp = NULL;
			}
			goto out;
		}
	}
out:
	mount_list_unlock();
	return retmp;
}
```

这个函数直接遍历内核的 `mountlist`，按挂载点路径字符串比较，不经过 vnode 查找，因此**不会有 `vnode_lookup` 的跨挂载点问题**——它查的是"这个路径字符串当前是不是某个 mount 的挂载点"，不是"这个路径解析到的 vnode 是什么"。

对 `/private/var` 调用 `vfs_getvfs_by_mntonname("/private/var")`：
- 返回 NULL：未挂载，走正常首次挂载流程。
- 返回非 NULL（记为 `existing_mp`）：已挂载，进入下一步设备比对。

### 2. 比对设备：`vfs_devvp` + `vnode_specrdev`

`REF bsd/vfs/kpi_vfs.c:793`（`vfs_devvp`，直接读取确认）、`REF bsd/vfs/kpi_vfs.c:1578`（`vnode_specrdev`，直接读取确认）。两者的标准配套用法已有 stock 先例：

`REF bsd/vfs/vfs_syscalls.c:1354`（直接读取确认）：

```c
if (vnode_specrdev(vp) != vnode_specrdev(realdevvp)) {
```

这是 stock 代码里比较"两个 vnode 对应的设备号是否相同"的标准写法。

对 Y35A Data mount HACK，具体用法：

```c
existing_mp = vfs_getvfs_by_mntonname("/private/var");
if (existing_mp != NULL) {
    vnode_t existing_devvp = vfs_devvp(existing_mp);
    dev_t   existing_dev   = existing_devvp ? vnode_specrdev(existing_devvp) : NODEV;
    dev_t   target_dev     = vnode_specrdev(resolved_data_devvp); // 由 resolver 解析得到的目标设备

    mount_iterdrop(existing_mp); // 对应 vfs_getvfs_by_mntonname 内部的 mount_iterref，需要配对释放

    if (existing_dev == target_dev) {
        return 0; // 幂等：已经是目标设备挂载在目标路径，视为成功
    } else {
        return EBUSY; // 配置异常：路径已被别的设备占用，不是本 HACK 自己的重复调用
    }
}
// existing_mp == NULL，走正常首次挂载流程
```

### 3. 对原设计的其他结论的保留与修正

- 保留：stock `mount()`（实际在 `prepare_coveredvp()`，`vfs_syscalls.c:1290`，已按 xcheck 纠正函数归属）的 `VMOUNT`+`v_mountedhere` 检测机制仍然是真实存在的事实，但它是 vnode 级别的检测，不适合本场景的路径级幂等判断——本修正方案改用 mountlist 查询，绕开了 vnode_lookup 的跨挂载点问题，是两条不同的技术路径，不是对原机制的"复用"。
- 保留：失败策略仍建议返回错误码而非在检查函数内直接 panic，panic 的决策权留给调用者 `load_init_program` 现有逻辑。
- 已核验：`mount_iterdrop` 真实存在，定义于 `REF bsd/vfs/vfs_subr.c:849`，在 `kpi_vfs.c:3057`、`vfs_subr.c:3142,3738,3857,5498,5511,5690`、`vfs_syscalls.c:1928,2330` 等多处与 `mount_iterref` 配对使用，是 stock 代码里标准的引用计数释放惯例。本文档 §2 代码片段中的 `mount_iterdrop(existing_mp)` 调用有真实依据，不再是待核验假设。

## 核验范围声明

本次核查直接读取确认了 `vfs_getvfs_by_mntonname`（`vfs_subr.c:1279`）、`vfs_devvp`（`kpi_vfs.c:793`）、`vnode_specrdev`（`kpi_vfs.c:1578`，以及其在 `vfs_syscalls.c:1354` 的标准用法）、`mount_iterdrop`（`vfs_subr.c:849`）均真实存在且内容与本文档描述一致。本方案所用全部 API 均已核实，不再有未解决的核验缺口；进入 SOURCE 阶段前仍需按既有 SOP 做 exact-source apply 和 linked gate 验证（这是流程要求，不是本文档特有的遗留问题）。

本文档只新建，未修改任何既有文件，未运行构建/测试/git 写操作/设备命令。
