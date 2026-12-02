# Data mount 幂等设计 v3（整合四轮独立核验的全部修复项）

日期：2026-12-02
背景：v2 方案（`docs/design/data-mount-resolver-v2-idempotency-v2-20261202.md`）经四个独立执行体（linked-gate-design、ref-resolver、duplicate-uuid-xcheck、apfs-content-xcheck）分别核验，核心机制（`vfs_getvfs_by_mntonname` 查 mountlist 绕开 `vnode_lookup` 跨挂载点问题）被反复确认成立，但累计发现 7 项需要修复的具体缺口。本文档整合全部 7 项，给出 v3 修正合同。v2 文档保留作为历史记录，不删除。

## v3 修正合同

```c
/*
 * native_y35a_data_mount_idempotent_check()
 * 返回: 0 = 应继续走首次挂载路径；1 = 已挂载且目标一致，视为成功；
 *       EBUSY = 已挂载但目标不一致，配置异常。
 */
int
native_y35a_data_mount_idempotent_check(dev_t target_dev)
{
    char canonical_path[MAXPATHLEN];
    mount_t existing_mp;
    vnode_t existing_devvp;
    dev_t   existing_dev;
    int     result;

    /* (d) 路径规范化：不假设调用者传入的是规范路径 */
    if (vn_getpath_fsenter_with_leaf(... "/private/var" ...,
            canonical_path, sizeof(canonical_path)) != 0) {
        /* 规范化失败：fail-closed，不猜测 */
        return EBUSY;
    }

    /* (e) vfs_getvfs_by_mntonname 内部用 strncmp，是固定长度前缀匹配；
     * 这里额外要求返回的 mp 的 f_mntonname 字符串长度严格等于
     * canonical_path 长度，排除“目标路径是另一个挂载点路径前缀”的误判。 */
    existing_mp = vfs_getvfs_by_mntonname(canonical_path);
    if (existing_mp == NULL) {
        return 0; /* 未挂载，走首次挂载路径 */
    }
    if (strlen(existing_mp->mnt_vfsstat.f_mntonname) != strlen(canonical_path)) {
        mount_iterdrop(existing_mp);
        return EBUSY; /* 前缀匹配到了别的挂载点，不是目标路径本身 */
    }

    /* (f) 参照 stock NFS 做法：先 busy 再释放 iterref，
     * 保证读取期间 mp 不会被并发卸载/修改。 */
    if (vfs_busy(existing_mp, LK_NOWAIT) != 0) {
        mount_iterdrop(existing_mp);
        return EBUSY; /* 正在被并发操作，fail-closed */
    }
    mount_iterdrop(existing_mp);

    /* (a) vfs_devvp 返回带 iocount 的 vnode，用完必须 vnode_put */
    existing_devvp = vfs_devvp(existing_mp);
    if (existing_devvp == NULL) {
        vfs_unbusy(existing_mp);
        return EBUSY;
    }
    existing_dev = vnode_specrdev(existing_devvp);
    vnode_put(existing_devvp);

    /* (b) 直接比较 resolver 实际输出的 dev_t，不引入不存在的 resolved_data_devvp */
    /* (g) 设备号相同只是必要条件，还需确认文件系统类型与可写性，
     * 以及（如可行）UUID 与期望一致，避免“同设备号但不是预期目标”的误判。 */
    if (existing_dev == target_dev &&
        strncmp(existing_mp->mnt_vfsstat.f_fstypename, "apfs",
            sizeof(existing_mp->mnt_vfsstat.f_fstypename)) == 0 &&
        (existing_mp->mnt_flag & MNT_RDONLY) == 0) {
        result = 1; /* 幂等：已经是目标设备、目标文件系统、可写，视为成功 */
    } else {
        result = EBUSY; /* 设备不同，或文件系统/可写性不符，配置异常 */
    }

    vfs_unbusy(existing_mp);

    /* (c) TOCTOU：本函数返回 0（未挂载）之后、调用者实际执行 mount 之前
     * 仍存在并发窗口。调用者必须将“本函数返回 0 后的 mount 调用”
     * 视为可能遇到 stock EBUSY 的情况，并在那个分支里重新调用本函数
     * 一次（而不是直接 panic），以处理并发首次挂载的竞态；
     * 不能宣称整个序列是原子的。 */
    return result;
}
```

## 对应 v2→v3 修复项清单

| 编号 | 问题 | v3 修复 |
| --- | --- | --- |
| (a) | `vfs_devvp` 返回带 iocount vnode，未释放 | 读取 `dev_t` 后立即 `vnode_put` |
| (b) | `resolved_data_devvp` 不是 resolver 实际输出 | 改为入参 `dev_t target_dev`，直接比较 |
| (c) | NULL 预检与实际 mount 之间的 TOCTOU | 本函数返回 0 后，调用者 mount 若遇 `EBUSY` 必须重新调用本函数一次，不直接 panic |
| (d) | 路径别名/尾斜杠导致字符串比较失效 | 先做路径规范化（`vn_getpath_fsenter_with_leaf` 或等价 API，具体 API 待 SOURCE 阶段确认） |
| (e) | `vfs_getvfs_by_mntonname` 内部 `strncmp` 固定长度前缀匹配 | 额外比较返回的 `f_mntonname` 字符串长度与目标长度严格相等 |
| (f) | 只用 `iterref`，缺少 busy/unbusy 生命周期保护 | 读取期间 `vfs_busy(mp, LK_NOWAIT)`，读完 `vfs_unbusy` |
| (g) | 仅设备号匹配不能证明是预期目标 | 补充文件系统类型（`f_fstypename == "apfs"`）与可写性（`!(mnt_flag & MNT_RDONLY)`）校验 |

## 待 SOURCE 阶段确认的开放项

- 路径规范化具体使用哪个内核 API（`vn_getpath_fsenter_with_leaf` 是否是 iOS12/XNU 4903 实际存在的符号，本文档尚未核实，只是占位示意），需要在生成实际 patch 前检索确认。
- (c) 的"调用者重新调用一次"约定需要和 `native_y35a_mount_data_before_launchd` 的实际调用点对齐，确认重试不会无限循环（例如限制重试一次）。
- UUID 校验（(g) 的扩展项）本文档未给出具体实现，仅指出方向；如果 resolver 本身已经通过 UUID matching 选中了 IOMedia（见 resolver v2 本身的设计），这里的设备号比较实质上已经间接验证了 UUID，可能不需要额外读取 UUID——这一点需要在 SOURCE 阶段结合 resolver v2 的最终实现一起确认，本文档不代为裁定。

## 核验范围声明

本文档是对四轮独立核验结论的整合，不是新的独立核验——本文档由 coordinator（产出 v1/v2 方案的同一执行体）撰写，按裁决隔离原则，v3 本身在实际进入 SOURCE 之前应再接受至少一次独立核验，确认整合过程没有引入新的遗漏或曲解原始核验意见。

本文档只新建，未修改任何既有文件，未运行构建/测试/git 写操作/设备命令。
