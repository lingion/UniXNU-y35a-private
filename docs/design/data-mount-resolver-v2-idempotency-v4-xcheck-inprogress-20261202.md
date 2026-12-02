# v4 独立核验进行中（摘录，未完成）

状态：**INCOMPLETE — 审计者（75d904ea）仍在运行**。本文件是对其已产出的源码级核验发现的整理，不是最终裁决。最终报告由审计者自己写入 `data-mount-resolver-v2-idempotency-v4-xcheck-20261202.md`。

## 已被独立确认的源码事实（审计者直接读取，与本会话 coordinator 核查一致）

| 事实 | 证据 | 一致性 |
| --- | --- | --- |
| `vfs_getvfs_by_mntonname` 返回时已持有 `mount_iterref` | `vfs_subr.c:1279-1298`，第 1289 行 `if (mount_iterref(retmp, 1)) { retmp = NULL; }` | ✅ 与 coordinator 核查一致 |
| `mount_iterref` 在 `mnt_iterref < 0`（已 drain）时返回 1 | `vfs_subr.c:811-827` | ✅ 新增细节 |
| `mount_iterdrop` 就是 `mnt_iterref--` + wakeup | `vfs_subr.c:849-855` | ✅ |
| `mount_iterdrain` 等待 iterref 归零后置 -1 | `vfs_subr.c:857-867` | ✅ 印证 iterref 只保护结构生命周期 |
| `vfs_busy` 成功返回 **0**；失败返回 **ENOENT**（不是 EBUSY） | `vfs_subr.c:914-953`（917/926/937 均 `return ENOENT`，952 为 `return 0`） | ⚠️ **新发现**：v4/v5 统一映射成 EBUSY 是语义简化 |
| `vfs_busy` 带 `LK_NOWAIT` 时遇 `MNT_LUNMOUNT` 立即返回 ENOENT，不阻塞 | `vfs_subr.c:923-928` | ✅ |
| `vfs_unbusy` 就是 `lck_rw_done(&mp->mnt_rwlock)` | `vfs_subr.c:958-962` | ✅ 印证 exactly-once 要求 |
| `vfs_devvp` 返回带 iocount 的 vnode，必须 `vnode_put` | `kpi_vfs.c:783-802`（注释 784-790 明确写出），第 797 行 `vnode_get(vp)` | ✅ |
| `vfs_devvp` 在 `mnt_devvp == NULLVP` 或 `vnode_get` 失败时返回 `NULLVP` | `kpi_vfs.c:797-801` | ✅ |
| `vnode_specrdev` 存在 | `kpi_vfs.c:1578`、`vnode.h:998` | ✅ |

## 审计者新提出的风险（需后续核实，尚未定论）

1. **`vfs_busy` 失败错误码语义**：失败只可能是 `ENOENT`（mount dead 或 unmounting），v4/v5 把它映射成 `EBUSY`/`CONFLICT` 会掩盖"挂载点正在消失"与"挂载点被别的设备占用"这两种完全不同的情况。调用者若据此决定 panic 还是回退，可能做出错误选择。**建议 v5 保留并传递 `vfs_busy` 的原始 errno**，或在 CONFLICT 枚举里再区分两个子类。
2. **APFS 快照挂载的 `devvp` 可能为 NULLVP**：审计者的观察（"For APFS on iOS, /private/var is a snapshot mount... The devvp for APFS root snapshot may be NULLVP"）——**这是需要单独核实的关键风险**。如果 iOS 的 APFS `/private/var` 挂载点的 `mnt_devvp` 为 NULL，则 `vfs_devvp` 返回 NULL，v5 的整个设备比对逻辑会永远走 `devvp == NULL → CONFLICT`，幂等检查失效。**必须在 SOURCE 阶段前核实 iOS APFS 挂载是否设置 `mnt_devvp`**。

## 尚未被审计者覆盖的部分

审计者在被截断时仍在处理 `vfs_devvp` 相关逻辑，尚未输出对以下内容的结论：
- `f_fstypename` / `struct vfsstatfs` 字段布局（coordinator 已独立核实为 `char[16]`，`mount.h:95,176`）
- `MNT_RDONLY` 语义
- EBUSY 重试合同
- 最终 CONFIRMED / CONFIRMED-WITH-FIXES / REFUTED 裁决

## 对 v5 的影响（预判，待最终报告确认）

- 若风险 1 成立 → v5 需要修改：`vfs_busy` 失败时保留 ENOENT 语义，CONFLICT 拆成 `CONFLICT_UNMOUNTING`（ENOENT）与 `CONFLICT_DEVICE_MISMATCH` 两个子状态，调用者据此区分"重试"vs"panic"。
- 若风险 2 成立 → v5 的设备比对方案从根本上需要重做（不能依赖 `vfs_devvp`），这是**结构性阻断**，优先级高于其他所有未决项。

## 核验范围声明

本文件是对一个**仍在运行**的审计过程的摘录整理，不是完整核验结论。审计者最终报告落盘后，必须以其原文为准重新整理，本文件不得作为独立核验证据使用。
