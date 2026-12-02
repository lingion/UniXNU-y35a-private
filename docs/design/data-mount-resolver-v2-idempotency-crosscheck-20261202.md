# Data mount 幂等设计交叉核验

日期：2026-12-02  
对象：[data-mount-resolver-v2-idempotency-20261202.md](file:///Users/lingion_k/unixnu-ci-package-worktree/docs/design/data-mount-resolver-v2-idempotency-20261202.md)  
核验人：idempotency-xcheck（独立执行体，非原文作者）  
参考树：`/Volumes/Mobile/unixnu-research/UniXNU-y35a/upstream-refresh/2026-11-11/sources/xnu-ios12/repo`，commit `494ffe1c29d37ca720c37328feb83069c9641b67`（`git rev-parse HEAD` 实测）  
范围：只读核对原文引用的代码行与原文结论；未修改任何既有文件，未运行构建、测试、verifier、apply-check、diff-check 或 Git 写操作。

## 1. 结论

原文的代码引用真实存在，第 1290 行的代码片段与参考树逐字相符。原文的核心事实判断——stock 对"目标 vnode 已是挂载点"的检测不比较设备，直接返回 EBUSY——成立。

原文有两处引用归属不精确（见 §2 第 2、3 行），不影响结论但必须修正，否则后续实现者按"mount() 系统调用实现内"或"卸载时清空"去理解会定位错误。

原文的设计建议"v2 直接复用第 1290 行检测，已挂载即判定成功"**不能原样采用**，原因是该建议把"stock 检测"与"幂等成功判定"混在一起：stock 第 1290 行是**拒绝**路径（EBUSY），不是**成功**路径；stock 从不把"已挂载"视为成功。原文所谓"照搬 stock 行为"实际上是"照搬 stock 的检测条件、反转 stock 的结论"，这是 Y35A 新增语义，不是 stock 复用，必须标注为 HACK 的一部分。

"pre-launchd 阶段不会有其他挂载者"这个前提假设，在 stock XNU 4903 源码范围内站得住：`bsd_init()` 到 `load_init_program()` 之间只有 `vfs_mountroot()`、`imageboot_setup()`、`devfs_kernel_mount("/dev")` 三处内核挂载，没有一处会在 `/private/var` 上挂东西（见 §3.1）。但该假设有三个边界，原文没有写明（见 §3.2 至 §3.4）；其中 §3.4 指出当前 patch 第 148 行的挂载后校验在已挂载场景下读到的不是被覆盖目录，这是一个真实的实现缺陷，原文和当前 patch 都没有覆盖。

## 2. REF 引用逐条核对

| 原文引用 | 核对结果 |
| --- | --- |
| `REF bsd/vfs/vfs_syscalls.c:1290`，代码片段 `if (ISSET(vp->v_flag, VMOUNT) && (vp->v_mountedhere != NULL)) { error = EBUSY; goto out; }` | **逐字匹配。** 第 1290 至 1293 行与原文代码块完全一致，缩进为两个 tab。 |
| 原文称该代码位于"`mount()` 系统调用实现内" | **归属不精确。** 第 1290 行实际位于 `prepare_coveredvp(vnode_t vp, vfs_context_t ctx, struct componentname *cnp, const char *fsname, boolean_t skip_auth)`，函数起于第 1254 行。调用链：`mount()`（第 316 行）→ `__mac_mount()`（namei 第 457 行）→ `mount_common()`（第 594 行）→ `prepare_coveredvp()`（第 736 行调用）。`mount()` 本身只是把参数转给 `__mac_mount()`，不含任何挂载点检测。 |
| `REF bsd/vfs/vfs_syscalls.c:1403`，"挂载成功时：`vp->v_mountedhere = mp;`" | **行号匹配，归属需补全。** 第 1403 行位于 `place_mount_and_checkdirs()`（第 1395 行起），同一函数第 1402 行先 `CLR(vp->v_flag, VMOUNT)` 再写 `v_mountedhere`。注意此函数在 `CONFIG_IMGSRC_ACCESS` 条件编译内（第 212 行声明被 `#ifdef CONFIG_IMGSRC_ACCESS` 包裹）。 |
| `REF bsd/vfs/vfs_syscalls.c:1442`，"卸载时清空：`vp->v_mountedhere = (mount_t)NULL;`" | **行号匹配，描述错误。** 第 1442 行位于 `undo_place_on_covered_vp()`（第 1438 行起），该函数唯一的调用点是第 1725 行，位于 `mount_common()` 的 `out2:` 失败回滚分支——它清空的是**挂载失败后**的现场，不是卸载。真正的卸载清空在 `dounmount()`（第 1994 行起）第 2158 至 2159 行：`coveredvp->v_mountedhere = (struct mount *)0; CLR(coveredvp->v_flag, VMOUNT);`。原文应改引 `REF bsd/vfs/vfs_syscalls.c:2158-2159`。 |
| `REF bsd/vfs/vfs_syscalls.c:1049,2064`，"`mnt_realrootvp` 等字段周边" | **行号匹配。** 两处均为注释，说明 `name_cache_lock()` 加 `mount_generation++` 用于让 `vp->v_mountedhere->mnt_realrootvp` 的缓存失效。它们不是设备比较 API，只是与挂载点相关的旁证。原文把它列为"更严格校验"的参考点是弱引用，见 §4。 |
| `REF bsd/vfs/vfs_subr.c:10036,10060` | **行号匹配。** 两处均在 `trigger_unmount_callback()`（第 10019 行起）：第 10036 行 `mp->mnt_vnodecovered->v_mountedhere == mp`，第 10060 行 `mp == vp->v_mountedhere`。用途是判断"这个 mount 是否正是覆盖在该 vnode 上的那个"，与原文描述一致。 |
| 原文 §核验范围声明称"未检索 `vnode_mount` 的具体实现" | **已核实存在。** `REF bsd/sys/vnode.h:990` 声明 `mount_t vnode_mount(vnode_t vp);`。当前 patch 第 152 行已在用它。见 §3.4 关于其语义的陷阱。 |

## 3. 前提假设"pre-launchd 不会有其他挂载者"的独立判断

### 3.1 stock 内核挂载者枚举

在参考树中枚举 launchd 之前所有会到达 VFS 挂载的路径：

1. `REF bsd/kern/bsd_init.c:925-940`：`bsd_init()` 循环调用 `vfs_mountroot()`。`REF bsd/vfs/vfs_subr.c:1078-1150` 的实现只做 `vfs_rootmountalloc_internal(vfsp, "root_device")` 并直接 `mount_list_add(mp)`，不走 `mount_common()`，不会在 root 之外的任何目录上挂东西。
2. `REF bsd/kern/bsd_init.c:996-1005`：`CONFIG_IMAGEBOOT` 下 `imageboot_needed()` 为真时调用 `imageboot_setup()`，它切换的是 root vnode，不是 `/private/var`。
3. `REF bsd/kern/bsd_init.c:1010-1018`：`devfs_kernel_mount("/dev")`，目标固定为 `/dev`。`REF bsd/miscfs/devfs/devfs_vfsops.c:498` 经 `kernel_mount()` 挂载。
4. 之后进入 `bsdinit_task()`（`REF bsd/kern/bsd_init.c:1046-1073`），经 `vm_init_before_launchd()` 直接到 `load_init_program(p)`。

内核内其他 `kernel_mount()` 使用者：`REF bsd/miscfs/routefs/routefs_ops.c:478`（routefs，由网络栈触发）、`REF bsd/nfs/nfs_vfsops.c:4098`（NFS，由 syscall 触发）。两者都需要用户态或网络栈先运行，pre-launchd 不可达。

`kernel_mount()`（`REF bsd/vfs/vfs_syscalls.c:269-308`）与 syscall `mount()` 一样用 `FOLLOW | WANTPARENT` 做 namei，再进 `mount_common()` → `prepare_coveredvp()`。所以无论 v2 走 syscall 还是 kernel_mount，第 1290 行检测都会被执行，这一点原文结论正确。

结论：在 stock XNU 4903 源码范围内，pre-launchd 阶段没有任何路径会在 `/private/var` 上挂载。前提假设成立。

### 3.2 边界一：Y35A 自己的其他 patch

参考树是 stock，工作树是 Y35A。前提假设要成立，必须同时满足"9 个候选 patch 中没有另一个 patch 也在 pre-launchd 挂 `/private/var`"。`native-y35a-apfs-preroot-provider-v2.patch` 名字含 pre-root，其与 Data mount 的调用顺序在 linked-gate 设计文档里被列为待 gate 项。本次只核对了 stock，**没有**逐一读其他 8 个 patch 的挂载行为，这一条标为 UNVERIFIED，建议在 exact-source gate 里加一条"全部 patch 中 `"/private/var"` 作为 mount path 恰好出现一次"的断言。

### 3.3 边界二：同一函数被调用两次

`load_init_program()`（`REF bsd/kern/kern_exec.c:5361` 起）由 `bsdinit_task()`（`REF bsd/kern/bsd_init.c:1047` 起）调用一次，它自身不会重入。当前 patch 把挂载放在该函数开头、`mach_vm_allocate_kernel` 之后，因此"本 HACK 自己重复调用"在 stock 控制流中不会发生。原文把"重复调用"列为已挂载的可能原因之一，这是对的但可能性极低；真正可能的场景是 §3.4。

### 3.4 边界三（反例，真实缺陷）：已挂载时 patch 第 148 行的校验读到的是错的对象

当前 patch 第 147 至 162 行在 `mount()` 返回后做校验：

```c
error = vnode_lookup("/private/var", 0, &dataRoot, vfs_context_current());
mount_t dataMount = vnode_mount(dataRoot);
vnode_t deviceNode = vfs_devvp(dataMount);
dev_t actual = deviceNode ? vnode_specrdev(deviceNode) : NODEV;
int valid = actual == selected && !readOnly && !strcmp(vfs_statfs(dataMount)->f_fstypename, "apfs");
```

`vnode_lookup(path, 0, ...)` 的 flags 为 0，`REF bsd/vfs/vfs_subr.c:5724-5742` 显示它使用 `FOLLOW` 且不带 `NOCROSSMOUNT`。`REF bsd/vfs/vfs_lookup.c:1401-1426` 的 `lookup_traverse_mountpoints()` 在 `cnp->cn_flags & NOCROSSMOUNT` 不成立时会 `while (dp->v_mountedhere)` 循环进入被挂载文件系统的根。

这意味着：

- 场景 A（正常首次挂载，`/private/var` 原本未挂载）：mount 成功后 lookup 跨越到新挂载的 Data 卷根，`vnode_mount` 返回 Data mount，`vfs_devvp` 返回 Data 设备，`actual == selected` 成立。校验正确。
- 场景 B（`/private/var` 已被别的东西挂载，然后本 HACK 再次调用）：`mount()` 在 `prepare_coveredvp()` 第 1290 行返回 EBUSY，patch 第 144 行 `if (error) return error;` 直接返回，根本到不了第 148 行。调用方 `panic("Y35A Data mount before launchd failed: %d", 16)`。也就是说，**当前 patch 对"已挂载"场景的行为是 panic，不是幂等成功**。
- 场景 C（原文推荐方案：v2 在调 mount 之前检查 `VMOUNT && v_mountedhere != NULL`，已挂载即返回成功）：如果 v2 用 `vnode_lookup("/private/var", 0, ...)` 去取 vnode 再检查 `v_flag`，取到的是**上层文件系统的根 vnode**，它的 `v_mountedhere` 通常为 NULL、`v_flag` 无 VMOUNT，检查会误判为"未挂载"，然后继续调 mount，再被 stock 第 1290 行以 EBUSY 拒绝，再 panic。要正确取到**被覆盖的目录 vnode**，必须用 `vnode_lookup(path, VNODE_LOOKUP_NOCROSSMOUNT, ...)`（`REF bsd/sys/vnode.h:1823`），而且要确认 `/private/var` 不是符号链接（`VNODE_LOOKUP_NOFOLLOW` 与 NOCROSSMOUNT 的组合语义需要实现时确认）。

因此原文"照搬 stock 行为：已挂载就直接判定成功返回"在实现上有一个原文没有提到的陷阱：**检测条件可以照搬，但取 vnode 的方式不能照搬 mount 系统调用的 namei**，否则检测永远为假。这是对原文建议的实质修正。

### 3.5 更直接的 stock 机制：`vfs_getvfs_by_mntonname()`

原文没有提到 `REF bsd/vfs/vfs_subr.c:1279-1298`：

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

`f_mntonname` 在 `mount_common()` 第 773 行由 `cnp->cn_pnbuf` 填充，即调用者传入的路径字符串。因此 `vfs_getvfs_by_mntonname("/private/var")` 能在不做任何 namei、不跨越挂载点的情况下，直接回答"mountlist 里有没有以 `/private/var` 为挂载点的 mount"，并返回持有 iterref 的 mount 对象。stock 用户是 NFS（`REF bsd/nfs/nfs_subs.c:2997,3060,3615`）。

这条路比"vnode_lookup + 检查 v_flag"更适合 v2 幂等检查：没有 namei 副作用，没有符号链接和跨越挂载点的歧义，拿到 `mount_t` 后可直接用 `vfs_devvp()` + `vnode_specrdev()` 与 `selected` 比设备——这正是原文说"stock 没有"的设备比较，而所需 API（`vfs_devvp` `REF bsd/vfs/kpi_vfs.c:793`，`vnode_specrdev` `REF bsd/sys/vnode.h:998`）全是 stock 已有、当前 patch 已在用的。

注意它的匹配是 `strncmp` 且限长 `sizeof(f_mntonname)`，前缀相同的路径（例如 `/private/var2`）不会误命中，因为比较长度是整个缓冲区。但 `f_mntonname` 是调用者传入的原始字符串，若挂载者传入的是 `/private/var/` 或经符号链接解析后的别的拼写，就匹配不到。pre-launchd 阶段唯一的挂载者是本 HACK 自己，拼写由自己控制，这个风险可控。

## 4. 对原文设计建议的逐条意见

1. **"检查时机：在调用 mount 之前先查 v_flag 和 v_mountedhere"** — 方向正确，但按 §3.4，用 `vnode_lookup(path, 0, ...)` 取 vnode 会取错对象。要么用 `VNODE_LOOKUP_NOCROSSMOUNT`，要么改用 §3.5 的 `vfs_getvfs_by_mntonname()`。推荐后者。
2. **"比较依据：照搬 stock 行为（推荐），已挂载就判定成功，不比较设备"** — 不推荐原文的表述。理由：(a) stock 的行为是 EBUSY 拒绝，"已挂载即成功"是 Y35A 新增语义，不能称为"照搬"；(b) 当前 patch 在 mount 成功后已经做了 `actual == selected` 的设备比对（第 159 行），幂等分支不做比对、首挂分支做比对，两条路径的保证强度不一致；(c) 设备比对所需 API 全部是 stock 的，当前 patch 已经在用，"stock 没有的额外实现"这个理由不成立。推荐：幂等分支复用首挂分支的同一组校验（`vfs_devvp` → `vnode_specrdev` → 与 `selected` 比较，加 `f_fstypename == "apfs"` 和非只读），比对通过才返回成功，不通过返回错误码。
3. **"失败策略：若已挂载且设备不匹配，不 panic，返回错误码让调用方统一处理"** — 与 patch 现状一致（第 176 至 178 行调用方 `panic`），同意。但要注意这意味着"设备不匹配"最终仍是 panic，只是 panic 点统一在调用方。原文应直接写明这一点，避免读者误以为"返回错误码"等于"不 panic"。
4. **"更严格校验需要通过 `mnt_vfsstat`（1049,2064 提到的 `mnt_realrootvp`）"** — 原文这里指错了字段。`mnt_realrootvp` 是 root vnode 的缓存，与设备无关。设备信息的正确来源是 `mp->mnt_devvp`（非根挂载在 `mount_common()` 第 936 行写入 `mp->mnt_devvp = devvp`，即 `REF bsd/vfs/vfs_syscalls.c:936`；根挂载在 `vfs_mountroot()` 第 1119 行写入，即 `REF bsd/vfs/vfs_subr.c:1119`），访问器是 `vfs_devvp()`。

## 5. 需要在原文或后续设计中修正的清单

1. `REF bsd/vfs/vfs_syscalls.c:1290` 的归属从"`mount()` 系统调用实现内"改为"`prepare_coveredvp()` 内，由 `mount_common()` 第 736 行调用，syscall `mount()` 和 `kernel_mount()` 两条入口都会经过它"。
2. `REF bsd/vfs/vfs_syscalls.c:1442` 的描述从"卸载时清空"改为"挂载失败回滚时清空（`undo_place_on_covered_vp()`，调用点第 1725 行）"；卸载清空改引 `REF bsd/vfs/vfs_syscalls.c:2158-2159`（`dounmount()`）。
3. 把"照搬 stock 行为"改为"复用 stock 检测条件，结论反转为成功，属 Y35A HACK 新增语义"。
4. 幂等分支的设备比较不应省略；推荐用 `vfs_getvfs_by_mntonname()` 取 mount 后复用首挂分支的校验。
5. 明确写出 `vnode_lookup` 默认跨越挂载点的陷阱，禁止 v2 用 flags 为 0 的 `vnode_lookup` 取被覆盖目录。
6. `mnt_realrootvp` 不是设备信息，更严格校验的字段应改为 `vfs_devvp()`。

## 6. 核验边界

- 只核对了 stock XNU 4903 参考树和 `patches/xnu/native-y35a-data-mount-v1.patch`；没有读其他 8 个候选 patch 的挂载行为（§3.2 标 UNVERIFIED）。
- 没有核对 `VNODE_LOOKUP_NOFOLLOW` 与 `VNODE_LOOKUP_NOCROSSMOUNT` 组合时 `/private/var` 若为符号链接的实际行为；推荐方案 §3.5 不依赖 namei，绕开了这个问题。
- `vfs_getvfs_by_mntonname()` 返回的 mount 持有 iterref，调用者是否需要以及如何释放，本次没有查到 stock 调用方的释放写法，实现时需要对照 `REF bsd/nfs/nfs_subs.c:2997` 附近的用法确认。
- 所有结论基于源码阅读，没有运行时验证；pre-launchd 阶段 `vfs_context_current()` 是否可用、`/private/var` 在 rootfs 上的实际形态，需在真机或 CI 构建上确认。
