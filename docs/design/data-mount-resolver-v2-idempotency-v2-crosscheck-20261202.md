# Data mount 幂等设计 v2 交叉核验

日期：2026-12-02  
对象：[data-mount-resolver-v2-idempotency-v2.md](file:///Users/lingion_k/unixnu-ci-package-worktree/docs/design/data-mount-resolver-v2-idempotency-v2-20261202.md)  
范围：只读核对 VFS 引用、路径匹配、设备比较和并发边界；未运行构建、测试、verifier 或 Git 写操作。

## 1. REF 核验

| 引用 | 结果 |
| --- | --- |
| `REF bsd/vfs/vfs_subr.c:1279` | **匹配。** `vfs_getvfs_by_mntonname(char *path)` 在 1279 行定义；1284-1297 锁住 `mountlist`，遍历 `mnt_vfsstat.f_mntonname`，命中后调用 `mount_iterref(retmp, 1)`，解锁并返回。 |
| `REF bsd/vfs/kpi_vfs.c:793` | **匹配。** `vfs_devvp(mount_t mp)` 取 `mp->mnt_devvp`，成功 `vnode_get()` 后返回带 iocount 的 vnode，调用者必须 `vnode_put()`。文档修正方案没有显式写出这个 `vnode_put()`，属于资源闭包遗漏。 |
| `REF bsd/vfs/kpi_vfs.c:1578` | **匹配。** `vnode_specrdev(vnode_t vp)` 返回 `vp->v_rdev`。 |
| `REF bsd/vfs/vfs_syscalls.c:1354` | **匹配。** `vnode_specrdev(vp) != vnode_specrdev(realdevvp)` 是 stock 的设备号比较；后续 1380 行释放 `realdevvp`。 |
| `REF bsd/vfs/vfs_subr.c:849` | **匹配。** `mount_iterdrop()` 在 mount list lock 下递减 `mnt_iterref` 并 wakeup。 |
| 设计中列举的其他 `mount_iterdrop` 配对位置 | **方向匹配。** 例如 `vfs_syscalls.c:1923-1930` 先 lookup，再 `mount_ref`、`mount_iterdrop`，将 mount ref 交给后续卸载；该先后顺序说明 iterator ref 与 mount ref 是不同的生命周期。 |

## 2. 路径匹配是否绕过 vnode 跨挂载点问题

结论：**是。** `vfs_getvfs_by_mntonname()` 直接在 `mountlist` 上比较 `mp->mnt_vfsstat.f_mntonname` 与传入 path（`vfs_subr.c:1284-1297`），不经过 `namei`、`vnode_lookup` 或 mount-point FOLLOW 解析。因此它能识别路径字符串正好作为挂载点的 mount，避免原方案 `vnode_lookup("/private/var", 0, ...)` 跨过挂载点拿到上层卷根的问题。

边界：代码使用 `strncmp(..., sizeof(f_mntonname))`，没有单独 canonicalize path、处理尾部 `/` 或别名路径。调用方必须固定传入内核 mountlist 使用的规范字符串 `"/private/var"`；`/private/var/`、重复斜杠、符号链接别名不应作为等价输入，除非另有规范化合同。

## 3. mount_iterref/mount_iterdrop 配对

设计对 `vfs_getvfs_by_mntonname()` 返回非 NULL 的基本配对是正确的：

```text
vfs_getvfs_by_mntonname
  -> mount_iterref(retmp, 1)  (+1 under mount_list_lock)
caller
  -> use existing_mp while iterator reference is held
  -> mount_iterdrop(existing_mp) (-1 under mount_list_lock)
```

因此文档所写的单次 `mount_iterdrop(existing_mp)` 不是重复释放；`vfs_getvfs_by_mntonname()` 已经增加了一次 iterator ref，外部需要恰好释放一次。

但设计代码还有两个生命周期缺口：

1. `vfs_devvp(existing_mp)` 返回带 iocount 的 `existing_devvp`，必须在读取 `vnode_specrdev(existing_devvp)` 后调用 `vnode_put(existing_devvp)`；否则 vnode iocount 泄漏。
2. 设计中 `target_dev = vnode_specrdev(resolved_data_devvp)`，但现有 resolver 合同返回的是 `dev_t` 与 `/dev/<name>`，不是 `vnode_t resolved_data_devvp`。这段是未闭合的伪接口。实现应直接比较 resolver 返回的 `selected dev_t` 与 existing mount 的 `vnode_specrdev(existing_devvp)`，或先通过明确的 `/dev` vnode 解析形成 target vnode并完整管理其 iocount；前者更小、更符合现有 resolver 输出。

## 4. 并发和 TOCTOU

`mount_iterref` 防止 mount 在 iterator 引用持有期间被 drain，但设计在设备比较后立即 `mount_iterdrop(existing_mp)`，随后才返回。已挂载同设备分支仅返回成功，因此 drop 后其他线程可以卸载/替换 mount；这通常不破坏“已检查到同设备”的瞬时事实，但若调用者把返回成功理解为 mount 在之后仍然稳定存在，则没有原子保证。

更重要的是 NULL 分支存在典型检查-使用竞态：

```text
call A: vfs_getvfs_by_mntonname -> NULL
call B: vfs_getvfs_by_mntonname -> NULL
A/B: both call mount("apfs", "/private/var")
```

mount 系统调用自己的 covered-vnode/VMOUNT 检查可以让后来的调用返回 `EBUSY`，但 caller 仍会把该错误转为 launchd 前 panic；这不是幂等成功。若 v2 要保证并发重复调用成功，必须增加串行化/锁定或接受“并发第二调用 fail-closed”的合同。现有修正版没有说明这一选择。

建议最低合同：

- 已存在 mount：在 iterator ref 持有期间完成 `vfs_devvp`、device compare、`vnode_put`，再 `mount_iterdrop`；同设备返回 0，异设备返回 `EBUSY`。
- 不存在 mount：进入首次 mount；任何竞态导致 mount 返回 `EBUSY` 都保持错误返回，由 launchd caller 依既有策略 panic，不宣称幂等成功。
- 若要并发幂等，新增 Y35A 专用锁/serialization contract，并证明与 VFS mountlist lock 的获取顺序不死锁；当前源材料没有这个新锁的正例，标 `UNVERIFIED`，不要默认添加。

## 5. 其他边界

- `vfs_getvfs_by_mntonname()` 只证明路径字符串对应某个 mount，不证明该 mount 是 APFS、可写或目标 UUID；设备 compare 和既有 post-mount `f_fstypename`/`MNT_RDONLY` 检查仍不可省略。
- `vfs_devvp()` 注释明确说只有在 mount 仍有效的保证下才适合调用；iterator ref 提供了这一段生命周期保护，但调用代码必须保持 ref 到 `vfs_devvp` 和 `vnode_put` 完成。
- 当 `existing_mp` 的 `mnt_devvp == NULL` 或 `vfs_devvp` 失败，必须 fail-closed 返回 `ENXIO`/`EBUSY`，不能把 `NODEV == NODEV` 当作同设备成功。
- `vnode_specrdev()` 只比较 `dev_t`，不比较 UUID；在这个设计中，resolver 先用 UUID 找到 target IOMedia 并生成 target dev_t，现有 mount 再按 dev_t 比对，合同上足够但必须写明“UUID 比对发生在 resolver，mount idempotence 比对发生在 dev_t”。

## 6. 交叉核验结论

修正版的核心选择是正确的：`vfs_getvfs_by_mntonname` 直接遍历 mountlist，不会重现 vnode_lookup 跨挂载点缺陷；其内部 `mount_iterref` 与外部单次 `mount_iterdrop` 的基本配对也正确。

但文档当前不能写“全部 API 核验闭合、没有遗留缺口”。至少需要补充并修正：

1. 对 `vfs_devvp` 返回 vnode 的 `vnode_put`；
2. 把不存在的 `resolved_data_devvp` 伪接口改成现有 resolver 返回的 `selected dev_t`；
3. 明确 NULL 检查后首次 mount 的并发 TOCTOU：默认允许第二调用收到 `EBUSY` 并 fail-closed，或另行设计锁；
4. 固定 `/private/var` canonical path 输入，说明尾斜杠/别名不等价；
5. 将“复用 stock 检测条件，新增 Y35A 幂等成功语义”与 stock mount 行为区分，不声称 stock API 本身提供幂等成功。

在这些点修正前，source design 可以保留方向，但不应进入 v2 patch 实现或 linked/package pin 更新。
