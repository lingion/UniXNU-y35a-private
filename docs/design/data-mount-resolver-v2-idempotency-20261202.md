# Data mount 幂等设计核查（coordinator 直接核实，替代原 idempotency-mount-design 任务）

日期：2026-12-02
核查人：coordinator（主线程），因原 sub-agent 判断任务为注入攻击未执行，由主线程直接读取源码代替。

## 核心发现：stock VFS 已有现成的"已挂载"检测机制

`REF bsd/vfs/vfs_syscalls.c:1290`（直接读取确认，`mount()` 系统调用实现内）：

```c
if (ISSET(vp->v_flag, VMOUNT) && (vp->v_mountedhere != NULL)) {
    error = EBUSY;
    goto out;
}
```

这是 stock mount 路径对"目标 vnode 是否已经是挂载点"的标准判断：检查 `vp->v_flag` 的 `VMOUNT` 位，以及 `vp->v_mountedhere` 是否非空（`v_mountedhere` 存的是覆盖在该 vnode 上的 `mount_t`）。如果已挂载，直接返回 `EBUSY`，不做"比较设备是否相同"的额外逻辑——**stock 行为是：已挂载就拒绝，不管挂载的是不是同一个设备**。

相关字段设置点（`REF bsd/vfs/vfs_syscalls.c:1403,1442`，直接读取确认）：
- 挂载成功时：`vp->v_mountedhere = mp;`（第 1403 行区域）
- 卸载时清空：`vp->v_mountedhere = (mount_t)NULL;`（第 1442 行区域）

`REF bsd/vfs/vfs_subr.c:10036,10060`：还有多处用 `mp->mnt_vnodecovered->v_mountedhere == mp` 或 `mp == vp->v_mountedhere` 做"这个 mount 对象是否正好覆盖在这个 vnode 上"的一致性检查，属于同一机制的衍生用法。

## 对 resolver v2 / Y35A Data mount HACK 的设计建议

native_y35a_mount_data_before_launchd 的目标路径 `/private/var` 对应一个 vnode。可以照搬 stock 的判断方式：

1. **检查时机**：在调用 `mount()`（或等价的内核内 mount 路径）之前，先查目标 vnode 的 `v_flag & VMOUNT` 和 `v_mountedhere`。
2. **比较依据**：stock 只看"是否已挂载"，不比较设备。Y35A HACK 场景下，如果已挂载，有两种选择：
   - **照搬 stock 行为（推荐）**：已挂载就直接判定成功返回（因为这是 pre-launchd 阶段，不可能有用户态进程抢先挂载了别的东西到 `/private/var`，如果已挂载，必然是本 HACK 自己重复调用，或者是更早的某个阶段已经做过），不需要去比较"挂载的是不是同一个设备"这种 stock 都没做的额外校验。
   - **更严格**：如果要加设备校验，需要通过 `vp->v_mountedhere->mnt_vfsstat`（`REF bsd/vfs/vfs_syscalls.c:1049,2064` 提到的 `mnt_realrootvp` 等字段周边）读取已挂载 mount 的设备信息做比较，但这是 stock 没有的额外实现，需要明确标注为 v2 新增。
3. **失败策略**：若已挂载且（如选择更严格校验）设备不匹配，不应该 panic——因为这意味着系统状态比预期更复杂（可能是真实的双重挂载冲突），比起直接 panic，返回错误码让上层 `load_init_program` 的现有 `panic("Y35A Data mount before launchd failed: %d", error)` 逻辑统一处理更一致（即：幂等检查本身返回错误码，不在检查函数内部直接 panic，panic 的决策权留给调用者现有逻辑）。

## 核验范围声明

本次核查确认了 stock `mount()` 对已挂载状态的检测机制（`VMOUNT` + `v_mountedhere`），这是可直接复用的现成模式；未检索 `vnode_mount`（题目最初猜测的函数名，实际未在 grep 结果中出现，可能是别名或不存在于此版本）的具体实现，也未深入检索 `mnt_vfsstat` 结构体字段用于设备比较的具体 API——如果 v2 选择"更严格"的设备校验方案，需要在实现阶段补充这部分检索。

本文档只新建，未修改任何既有文件，未运行构建/测试/git 写操作/设备命令。
