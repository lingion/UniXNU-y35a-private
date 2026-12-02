# Data mount 幂等设计 v3 独立交叉核验

日期：2026-12-02  
对象：`docs/design/data-mount-resolver-v2-idempotency-v3-20261202.md`  
范围：独立复核 v3 对四轮核验意见及其后续更正的整合、v3 代码中的符号与生命周期；仅执行只读文件检索，未运行构建、测试、apply-check、verifier 或 Git 写操作，未修改参考树。

## 结论

**有问题待修正，不能进入 SOURCE。** v3 正确保留了 v2 的核心方向和多数已确认修复：mountlist 路径查询、`selected dev_t` 输入、`vnode_put`、一次性 EBUSY 重试契约、APFS/只读检查意图，以及 `vfs_busy`/`vfs_unbusy` 的生命周期方向。但 v3 代码仍有一个明确的新错误、一个未闭合的关键条件，以及一个被后续核验撤回但仍留在 v3 的表述：

1. `vn_getpath_fsenter_with_leaf` 在 pinned XNU iOS12/XNU 4903 源中不存在。存在的是 `vn_getpath_fsenter()` 和 `vn_getpath_fsenter_with_parent()`；而且这两个 API 都以 vnode（及必要的 buffer/length 参数）为输入，不接受代码片段中展示的路径字符串 `"/private/var"`。v3 当前“路径规范化”调用是不可编译的占位伪接口，不能作为已覆盖的修复。
2. v3 在 `vfs_busy(existing_mp)` 成功后先 `mount_iterdrop(existing_mp)`，随后继续访问 `existing_mp` 的字段并调用 `vfs_devvp(existing_mp)`。这与 pinned stock NFS 的“busy 后 drop iterref”顺序一致，且成功 busy 通常提供 mount 活跃保护；但是 v3 必须明确这一点依赖于 `vfs_busy` 成功后的持有语义，不能把 iterref 本身写成保护。应在 source contract 中规定：busy 成功后可在 busy 持有期间访问 mount；任何失败路径必须只 drop iterref；busy 成功路径最终必须 exactly-once `vfs_unbusy`。
3. v3 用 `strncmp(..., sizeof(f_fstypename)) == 0` 检查 `"apfs"`。这不是严格字符串相等；应使用与 stock 代码同样的长度限定方式（例如 `strncmp(field, "apfs", sizeof("apfs")) == 0` 并确认 NUL/字段内容），或明确字段初始化保证。不能把固定字段宽度比较自动称为精确 equality。
4. v3 仅把 APFS 类型和可写性写进可执行条件，没有实现原始第四轮要求的 UUID 校验；“如可行”及开放项不是已闭合的 UUID 合同。若要依赖 resolver 已用 UUID 选出的 `target_dev` 间接证明 UUID，必须明确证明该不变量，否则应增加显式检查或将其标为未闭合。

## 1. 四轮核验意见整合情况

### 已正确整合

- v2 预检从 `vnode_lookup(path, 0, ...)` 改为 `vfs_getvfs_by_mntonname`，继续避免 FOLLOW 跨挂载点问题。
- `vfs_devvp` 的返回 vnode 读取设备号后调用 `vnode_put`。
- 删除不存在的 `resolved_data_devvp`，改用 resolver 已有输出 `dev_t target_dev`。
- NULL 预检后实际 mount 的 TOCTOU 不再被宣称为原子操作；mount 返回 EBUSY 后由 caller 限制重试一次。
- 增加 APFS 文件系统类型与非只读检查。
- 文档保留了“v3 本身需独立核验”的裁决隔离声明。

### 未完整闭合

- 路径规范化被写成未验证且不存在的 `vn_getpath_fsenter_with_leaf`。这不是可接受的实现合同；必须先决定调用点已有哪个 vnode、是否需要路径 canonicalization，以及该 API 是否适合 pre-launchd 场景。
- v3 没有明确 `vfs_busy` 的返回值、mount busy 持有和 `vfs_unbusy` 的 exactly-once 状态机。当前代码路径方向大致正确，但 source gate 需要按状态逐条证明。
- 四轮核验建议的“固定 `/private/var` canonical path 输入”与“canonicalize 失败 fail-closed”不能通过一个伪函数自动满足；如果调用者本来就只传固定字面量，应删除伪 canonicalization，直接使用固定数组/字符串并把别名不等价写入合同。

## 2. 符号逐条核验（pinned XNU iOS12）

参考树：`/Volumes/Mobile/unixnu-research/UniXNU-y35a/upstream-refresh/2026-11-11/sources/xnu-ios12/repo`。

| v3 符号/字段 | 结果 |
|---|---|
| `vfs_getvfs_by_mntonname` | **存在。** `bsd/vfs/vfs_subr.c:1279-1297`；按 `mnt_vfsstat.f_mntonname` 做固定宽度 `strncmp`，命中后内部 `mount_iterref`。 |
| `mount_iterdrop` | **存在。** `bsd/vfs/vfs_subr.c:849-855`；需与 helper 成功返回的 iterref 恰好配对一次。 |
| `vfs_devvp` | **存在。** `bsd/vfs/kpi_vfs.c:793-801`；返回带 iocount 的 vnode，必须 `vnode_put`。 |
| `vnode_specrdev` | **存在。** `bsd/vfs/kpi_vfs.c:1578-1581`。 |
| `vfs_busy` / `vfs_unbusy` | **存在。** `bsd/sys/mount.h:1190-1207`，并有 stock 调用模式；成功 busy 必须 unbusy。 |
| `mnt_vfsstat.f_fstypename` | **字段存在。** `struct vfsstatfs` 的 `f_fstypename` 在 `bsd/sys/mount.h:164-180`；`struct mount` 的 `mnt_vfsstat` 在 `bsd/sys/mount_internal.h:116-123`。`bsd/vfs/vfs_syscalls.c:772` 在 mount 初始化时将 `vfsp->vfc_name` 写入该字段；v3 字段访问方向正确。 |
| `mnt_flag` / `MNT_RDONLY` | **存在。** `bsd/sys/mount.h:288` 定义 `MNT_RDONLY`；stock 多处读取 `mp->mnt_flag`。 |
| `vn_getpath_fsenter_with_leaf` | **不存在。** pinned `bsd` 源搜索无命中。 |
| `vn_getpath_fsenter` | **存在。** `bsd/sys/vnode.h:1641-1652`，实现于 `bsd/vfs/vfs_subr.c:2734`；参数是 `struct vnode *vp, char *pathbuf, int *len`。 |
| `vn_getpath_fsenter_with_parent` | **存在。** `bsd/sys/vnode.h:1655-1667`，实现于 `bsd/vfs/vfs_subr.c:2770`；参数是 parent vnode、target vnode、buffer、length。 |
| `vn_getpath` | **存在。** `bsd/sys/vnode.h:1787-1794`，实现于 `bsd/vfs/vfs_subr.c:2728`；不重新进入文件系统。 |

因此 v3 §“待 SOURCE 阶段确认”虽诚实承认占位，但该占位已被本次独立核验确定为错误符号，不应继续出现在合同代码块中。

## 3. 路径规范化的正确边界

`vn_getpath*` 系列是“从已有 vnode 反向生成路径”，不是“把路径字符串解析/canonicalize 成 vnode 路径”的 API。v3 片段：

```c
vn_getpath_fsenter_with_leaf(... "/private/var" ...,
    canonical_path, sizeof(canonical_path))
```

既缺少真实函数，也缺少输入 vnode 和正确的 `int *len` 参数。可行方向只有两类，需由实现者择一并重新做 source contract：

- 如果 mount wrapper 的目标永远是固定字面量 `/private/var`，不做无意义的反向 canonicalization：使用固定、NUL 结尾的可写字符数组传给 `vfs_getvfs_by_mntonname`，并把尾斜杠/符号链接别名明确规定为不等价。
- 如果确实已有 vnode（例如由受控 namei 取得），再使用真实的 `vn_getpath_fsenter(vp, pathbuf, &len)` 或在确实有 parent vnode 时使用 `vn_getpath_fsenter_with_parent`；同时必须证明该 vnode 获取不会复现原来的跨挂载点错误，并闭合 vnode iocount。这不能用“path string input”伪代码替代。

此外，canonicalization 不能修复 `vfs_getvfs_by_mntonname` 的 fixed-width `strncmp` 语义本身；v3 额外长度比较可以作为防御性检查，但不应再把 `/private/var2` 说成正常情况下会被误命中。应明确 field 的 NUL 终止和字段边界。

## 4. busy/iterref/vnode 生命周期

pinned stock NFS 调用（`bsd/nfs/nfs_subs.c:3615-3621`）采取：

```c
mp = vfs_getvfs_by_mntonname(path);
if (mp) {
    error = vfs_busy(mp, LK_NOWAIT);
    mount_iterdrop(mp);
    if (error) {
        mp = NULL;
    }
}
```

v3 与该顺序一致：busy 失败只 drop iterref；busy 成功 drop iterref 后在 busy 持有期间使用 `mp`，最后 `vfs_unbusy`。这条路径可以成立，但实现需保证：

- `existing_mp != NULL` 后，长度检查失败只执行一次 `mount_iterdrop`，不可 `vfs_unbusy`（尚未 busy）。
- `vfs_busy` 失败只执行一次 `mount_iterdrop`，不可 `vfs_unbusy`。
- `vfs_busy` 成功后，无论 `vfs_devvp` NULL、设备不匹配、文件系统不符、只读或成功，都 exactly once `vfs_unbusy`。
- `vfs_devvp` 非 NULL 后 exactly once `vnode_put`，且必须先读取 `vnode_specrdev`。
- `mount_iterdrop` 不替代 `vnode_put`，两者不能合并成一个“释放 mount”动作。

建议采用单一 cleanup 状态机/`goto out_busy`，以避免未来增加属性检查后在某条失败边漏掉 unbusy 或 vnode_put。

## 5. TOCTOU 与重试合同

v3 正确承认预检返回 0 与 mount 调用之间仍有窗口，并要求 mount EBUSY 后重试一次。但该合同需进一步写清：

- 只有“预检返回 0 → mount 返回 EBUSY”这一特定竞态才允许重新调用幂等检查；其他 mount 错误不得无条件重试。
- 重试次数必须是有限常数（一次），否则 mount/unmount 竞态可能循环。
- 重试后的检查若返回 1，才把调用视为幂等成功；返回 0、EBUSY 或任何其他错误都交给既有 caller fail-closed/panic 策略。
- v3 的函数返回值混用布尔值 `1` 与 errno `EBUSY`，调用方必须按明确 enum/contract 处理，不能把任意非零都当“已成功”。

## 最终判定

- 四轮核验意见整合：**大体准确，但生命周期、UUID 和路径合同仍需收紧。** v3 没有吸收后续对 `/private/var2` 普通前缀误判说法的撤回。
- v3 API 符号真实性：**核心 VFS 符号存在；`vn_getpath_fsenter_with_leaf` 不存在，需替换或删除。**
- v3 是否可进入 SOURCE：**NO-GO。** 先删除/替换伪路径 API，明确固定路径或真实 vnode 输入；补充 busy/iterref/vnode cleanup 状态机；限定 EBUSY 重试和返回值语义；闭合 UUID 身份不变量。

本文件为本次唯一新增文件；未修改其他文件，未运行构建/测试/git 写操作。
