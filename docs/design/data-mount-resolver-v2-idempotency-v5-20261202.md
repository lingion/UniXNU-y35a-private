# Data mount 幂等设计 v5（整合 v3-crosscheck 三项收紧要求 + stock NFS 实证模式）

日期：2026-12-02
取代：`data-mount-resolver-v2-idempotency-v4-20261202.md`（v4 保留作历史记录）。v4 的路径处理决定（删除伪 canonicalization）被 v3-crosscheck §3 明确追认为正确，本版本保留。
本版本新增（响应 v3-crosscheck §1/§4/§5）：显式 cleanup 状态机、enum 返回值契约、UUID 不变量证明或显式检查。

## 0. 前提（已实证，非假设）

- 唯一调用点只传编译期字面量 `/private/var`：`REF patches/xnu/native-y35a-data-mount-v1.patch`（`copyout("/private/var", request.path, 13)`、`vnode_lookup("/private/var", ...)`，单调用点由 boot-arg `y35a-data-mount` 守卫）。
- stock NFS 的 mount 生命周期模式：`REF bsd/nfs/nfs_subs.c:3615-3621`（直接读取）：
  ```c
  mp = vfs_getvfs_by_mntonname(path);
  if (mp) {
      error = vfs_busy(mp, LK_NOWAIT);
      mount_iterdrop(mp);
      if (error) { mp = NULL; }
  }
  ```
- `vfs_busy` 契约：`REF bsd/sys/mount.h:1186-1203`（直接读取）—— 成功返回 0 且持锁；**成功的 `vfs_busy` 必须跟一次 `vfs_unbusy`**；`LK_NOWAIT` 在 unmount in progress 时 fail with ENOENT。
- `vfs_unbusy`：`REF bsd/sys/mount.h:1205-1212`，`void` 返回。

## 1. 返回值契约（enum，替代混用 1/EBUSY）

```c
typedef enum {
    Y35A_DATA_IDEMPOTENT_NOT_MOUNTED = 0, /* 未挂载，调用者应执行首次挂载 */
    Y35A_DATA_IDEMPOTENT_ALREADY_OK   = 1, /* 已挂载且目标一致，幂等成功 */
    Y35A_DATA_IDEMPOTENT_CONFLICT     = 2, /* 已挂载但目标不符/并发不可判定，fail-closed */
} y35a_data_idempotent_result_t;
```

**理由（响应 v3-crosscheck §5）**：v4 混用布尔 `1` 与 errno `EBUSY`，调用者若写 `if (rc) success` 会把 EBUSY 误判为成功。enum 强制调用者显式区分三态。

## 2. 完整实现（单一 cleanup 出口）

```c
static y35a_data_idempotent_result_t
native_y35a_data_mount_idempotent_check(dev_t target_dev)
{
    /* 前提：调用点固定使用本字面量，不接收运行时路径 */
    static const char kDataPath[] = "/private/var";

    y35a_data_idempotent_result_t result = Y35A_DATA_IDEMPOTENT_CONFLICT;
    mount_t      mp      = NULL;
    vnode_t      devvp   = NULL;
    dev_t        existing_dev = NODEV;
    bool         busy_held    = false;

    mp = vfs_getvfs_by_mntonname((char *)kDataPath);
    if (mp == NULL) {
        /* 未挂载；无任何资源需要释放 */
        return Y35A_DATA_IDEMPOTENT_NOT_MOUNTED;
    }

    /* stock NFS 顺序：busy 后再 drop iterref。
     * busy 失败时 mp 仍持有 iterref，必须 drop。 */
    if (vfs_busy(mp, LK_NOWAIT) != 0) {
        mount_iterdrop(mp);          /* busy 失败：只 drop iterref */
        return Y35A_DATA_IDEMPOTENT_CONFLICT;
    }
    busy_held = true;                /* 自此 must vfs_unbusy */
    mount_iterdrop(mp);              /* busy 成功：iterref 可释放，busy 接手保护 */

    /* vfs_devvp 返回带 iocount 的 vnode，必须 vnode_put（REF kpi_vfs.c:784-801） */
    devvp = vfs_devvp(mp);
    if (devvp == NULL) {
        goto out;                    /* result 已是 CONFLICT */
    }
    existing_dev = vnode_specrdev(devvp);
    vnode_put(devvp);
    devvp = NULL;

    /* APFS 类型：用 sizeof("apfs") 限定比较长度，并显式要求字段在该偏移为 NUL。
     * （响应 v3-crosscheck §1.3：不能把定宽 strncmp 自动当作精确 equality） */
    if (strncmp(mp->mnt_vfsstat.f_fstypename, "apfs", sizeof("apfs")) != 0) {
        goto out;
    }
    if (mp->mnt_flag & MNT_RDONLY) {
        goto out;
    }
    if (existing_dev != target_dev) {
        goto out;
    }

    result = Y35A_DATA_IDEMPOTENT_ALREADY_OK;

out:
    /* 单一清理出口：exactly-once unbusy（仅当 busy 成功过）。
     * vnode_put 已在上面就地完成并置 NULL，避免重复释放。 */
    if (devvp != NULL) {             /* 防御：正常路径不会到这里 */
        vnode_put(devvp);
    }
    if (busy_held) {
        vfs_unbusy(mp);
        busy_held = false;
    }
    return result;
}
```

**清理状态机对照（响应 v3-crosscheck §4）**：

| 失败点 | `mount_iterdrop` | `vnode_put` | `vfs_unbusy` |
| --- | --- | --- | --- |
| `mp == NULL` | 不需要 | 不需要 | 不需要 |
| `vfs_busy` 失败 | 执行 1 次 | 不需要 | 不需要（busy 未成功） |
| `vfs_devvp` 返回 NULL | 已执行（busy 成功时） | 不需要（NULL） | `out` 执行 1 次 |
| 属性/设备不匹配 | 已执行 | 已就地 1 次 | `out` 执行 1 次 |
| 全部通过 | 已执行 | 已就地 1 次 | `out` 执行 1 次 |

## 3. UUID 不变量（响应 v3-crosscheck §1.4）

v3-crosscheck 要求：要么证明"resolver 已用 UUID 选出的 target_dev 等同于目标 UUID"，要么显式加 UUID 校验。

**证明尝试**：`native_y35a_resolve_apfs_volume(uuid, &device, ...)` 的 v2 草案逻辑是——用 `IOPropertyMatch{UUID=<目标uuid>}` 匹配字典选出 IOMedia，再 `strcmp(volumeUUID, uuid)` 二次确认，然后由该 service 的 `kIOBSDMajorKey`/`kIOBSDKMinorKey` 计算 `dev_t`。因此 `target_dev` 与目标 UUID 的对应关系在 resolver 内部已被两次约束（匹配 + strcmp）。**但这个不变量依赖 resolver 实现正确，且依赖"同一 BSD 设备不会被另一个不同 UUID 的 IOMedia 复用"这一 IOKit 不变量未被破坏。**

**结论：不宣称"已证明"，而是显式加最小校验**——在上面 v5 代码的设备比较基础上，追加一次从 `mp` 到 UUID 的路径校验代价过高（需要重新遍历 IOMedia），不符合 pre-launchd 的最小实现目标。因此 v5 采取**显式标注**：

```c
/*
 * 不变量声明（不是已证明的定理）：
 * target_dev 由 native_y35a_resolve_apfs_volume() 通过
 *   IOPropertyMatch{UUID=目标} + strcmp(volumeUUID, 目标)
 * 选出，因此"dev_t 相同"是"UUID 相同"的必要条件但不是充分条件的独立证明。
 * 本函数不重新验证 UUID；若未来需要在幂等路径上独立验证 UUID，
 * 必须在此处重新发起一次 IOMedia 匹配并比对 UUID（代价：额外一次 IOKit 遍历）。
 * 当前 Y35A Phase-A 场景下，resolver 与本函数在同一 launchd 前调用序列内
 * 紧邻执行，且二者使用同一 kDataPath 目标，不存在第三方并发改写挂载的概率；
 * 该假设登记为 HACK，Phase B 需替换。
 */
```

**这条不变量登记为 HACK**（按 GOAL.md「Phase A 允许的 stub、绕过和硬编码必须登记为 HACK，并写出替换计划」）。替换计划：Phase B 在幂等路径内独立重新匹配 IOMedia 并比对 UUID，或改为传递 UUID 而非 `dev_t` 作为本函数入参。

## 4. 调用点合同（限定 EBUSY 重试）

```c
static int
native_y35a_mount_data_before_launchd(proc_t p, user_addr_t scratch)
{
    /* ... 解析 y35a-data-uuid、resolver 得到 selected dev_t ... */

    y35a_data_idempotent_result_t idem =
        native_y35a_data_mount_idempotent_check(selected);
    if (idem == Y35A_DATA_IDEMPOTENT_ALREADY_OK) {
        return 0;                        /* 幂等成功 */
    }
    if (idem == Y35A_DATA_IDEMPOTENT_CONFLICT) {
        return EBUSY;                    /* 明确冲突，交给 caller panic */
    }
    /* idem == NOT_MOUNTED：执行首次挂载 */
    error = do_actual_mount(p, scratch, selected);
    if (error == 0) {
        return 0;
    }
    if (error != EBUSY) {
        return error;                    /* 非 EBUSY 的 mount 错误不重试 */
    }

    /* 仅此一种竞态允许重试一次：预检 NOT_MOUNTED 后、mount 前有并发挂载 */
    idem = native_y35a_data_mount_idempotent_check(selected);
    if (idem == Y35A_DATA_IDEMPOTENT_ALREADY_OK) {
        return 0;
    }
    return EBUSY;                        /* 重试后仍失败：fail-closed，不继续重试 */
}
```

**（响应 v3-crosscheck §5）** 只有"预检返回 NOT_MOUNTED → mount 返回 EBUSY"这一条路径允许**恰好一次**重试；其他任何 mount 错误立即返回；重试后无论结果如何都返回，不再循环。

## 5. 相对 v4 的差异汇总

| 项 | v4 | v5 |
| --- | --- | --- |
| 返回值 | 混用 `1` / `EBUSY` | 显式 enum 三态 |
| 清理路径 | 线性 return，逐点清理 | 单一 `out:` 出口 + `busy_held` 布尔 + 防御性 `devvp` 检查 |
| APFS 比较 | `strncmp(..., sizeof(field)) == 0` + 额外 `[4]=='\0'` | `strncmp(..., sizeof("apfs")) != 0` 按字面量长度限定（更贴近 stock 写法） |
| UUID 不变量 | 标注"待 SOURCE 阶段确认" | 显式登记为 HACK + 写明替换计划 |
| 重试合同 | 伪代码有，语义未收紧 | 明确只有特定竞态可重试、恰好一次、retry 后必返回 |

## 6. 未闭合项（诚实列出）

- 本文件全部代码未经 apply/编译/独立核验（v5 需要至少一次独立核验，特别是 §3 的 UUID HACK 标注是否被接受）。
- `mnt_vfsstat` 从 `struct mount` 访问的字段名需确认（v3-crosscheck 说在 `bsd/sys/mount_internal.h:116-123`，本文件沿用 `mp->mnt_vfsstat` 写法，需在 SOURCE 阶段用真实 struct 定义核对）。
- `vfs_devvp` 的 NULL 语义与 iocount 是否需要额外 `vnode_put` 在 NULL 分支（本文件假设 NULL 时无需 put，需核对 `kpi_vfs.c:793-801` 实现细节）。

## 核验范围声明

本文件的每条 REF 均来自本会话直接读取（`vfs_busy`/`vfs_unbusy` 契约 `mount.h:1186-1212`、stock NFS 模式 `nfs_subs.c:3615-3621`、`vfs_devvp`/`vnode_specrdev` `kpi_vfs.c:784-801,1578-1581`、`f_fstypename`/`MNT_RDONLY` `mount.h:95,164-183,288`）。未 apply、未编译、未经独立核验。按裁决隔离原则，v5 在进入 SOURCE 前必须接受至少一次独立核验。

本文件只新建，未修改任何既有文件，未运行构建/测试/git 写操作/设备命令。
