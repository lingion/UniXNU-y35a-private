# Data mount 幂等设计 v4（修正 v3 的 NO-GO：路径规范化方案不可编译）

日期：2026-12-02
背景：v3 被独立核验（idempotency-v3-xcheck，duplicate-uuid-xcheck 承接）判定 NO-GO，具体问题：
1. vn_getpath_fsenter_with_leaf 在本参考树（xnu-ios12, commit 494ffe1c）不存在。
2. 直接读取确认：真实存在的是 vn_getpath_fsenter(struct vnode *vp, char *pathbuf, int *len) 和 vn_getpath_fsenter_with_parent(struct vnode *dvp, struct vnode *vp, ...)（REF bsd/sys/vnode.h:1641-1667、实现 bsd/vfs/vfs_subr.c:2734,2770，均直接读取确认）——两者都要求一个已有的 vnode 作为输入，不能从裸路径字符串反向得到 vnode 再规范化。v3 的伪代码方向整体错误：它想用这个 API 把输入路径字符串转成规范路径，但这个 API 做的是相反的事（vnode -> path），不是（path -> canonical path）。

## v4 修正：去掉路径规范化步骤，改为约束调用者契约

### 关键认识

vfs_getvfs_by_mntonname(char *path)（REF bsd/vfs/vfs_subr.c:1279）本身就是直接接受路径字符串做比较的，不需要先转成 vnode。v3 引入 vn_getpath_fsenter 是多余且方向错误的一步。

本场景的输入路径是 Y35A patch 里硬编码的编译期常量字符串 "/private/var"，不是运行时从用户输入或任意来源拿到的路径——它不会有尾斜杠、不会是符号链接、不会有大小写变体，因为它从头到尾就是源码里写死的一个字符串字面量。v3 试图为"任意输入路径做规范化"这个更通用但本场景不存在的问题设计方案，这是过度设计。

v4 修正：删除路径规范化步骤，改为在合同里显式声明前提：调用方必须传入编译期常量路径字符串（当前唯一调用点传入字面量 "/private/var"），不支持运行时动态路径。如果未来需要支持动态路径，再重新设计规范化方案；本次不做。

### v4 完整合同

```c
/*
 * native_y35a_data_mount_idempotent_check()
 *
 * 前提契约：path 必须是编译期常量字符串字面量（例如 "/private/var"），
 * 不支持运行时拼接或用户输入路径；调用者负责保证这一点。
 *
 * 返回: 0 = 应继续走首次挂载路径；1 = 已挂载且目标一致，视为成功；
 *       EBUSY = 已挂载但目标不一致，或并发状态下无法安全判定，配置异常/fail-closed。
 */
int
native_y35a_data_mount_idempotent_check(const char *path,
                                          dev_t target_dev)
{
    mount_t existing_mp;
    vnode_t existing_devvp;
    dev_t   existing_dev;
    int     is_apfs;
    int     is_writable;
    int     result;

    existing_mp = vfs_getvfs_by_mntonname((char *)path);
    if (existing_mp == NULL) {
        return 0;
    }

    if (vfs_busy(existing_mp, LK_NOWAIT) != 0) {
        mount_iterdrop(existing_mp);
        return EBUSY;
    }
    mount_iterdrop(existing_mp);

    existing_devvp = vfs_devvp(existing_mp);
    if (existing_devvp == NULL) {
        vfs_unbusy(existing_mp);
        return EBUSY;
    }
    existing_dev = vnode_specrdev(existing_devvp);
    vnode_put(existing_devvp);

    is_apfs = (strncmp(existing_mp->mnt_vfsstat.f_fstypename, "apfs",
                   sizeof(existing_mp->mnt_vfsstat.f_fstypename)) == 0) &&
              (existing_mp->mnt_vfsstat.f_fstypename[4] == '\0');
    is_writable = (existing_mp->mnt_flag & MNT_RDONLY) == 0;

    if (existing_dev == target_dev && is_apfs && is_writable) {
        result = 1;
    } else {
        result = EBUSY;
    }

    vfs_unbusy(existing_mp);
    return result;
}
```

调用约定（约束 TOCTOU，有限重试）：

```c
/*
 * int attempt = 0;
 * int rc;
 * do {
 *     rc = native_y35a_data_mount_idempotent_check("/private/var", target_dev);
 *     if (rc == 1) return 0;
 *     if (rc == EBUSY) return EBUSY;
 *     rc = do_actual_mount(...);
 *     if (rc == 0) return 0;
 *     if (rc != EBUSY) return rc;
 *     attempt++;
 * } while (attempt < 2);
 * return EBUSY;
 */
```

## v3->v4 修复对照

| v3 问题 | v4 处理 |
| --- | --- |
| vn_getpath_fsenter_with_leaf 不存在，且 vn_getpath_fsenter/_with_parent 需要 vnode 输入，方向不匹配 | 删除整个路径规范化步骤；改为声明"调用者必须传入编译期常量路径"的前提契约 |
| busy/iterref/vnode cleanup 状态机不清晰 | v4 合同按顺序严格排列：先查 mountlist -> busy（失败则 drop+EBUSY）-> drop iterref（busy 已足够保护）-> devvp->specrdev->put -> 比较 -> unbusy |
| APFS 字符串比较要求更严格 | 比较后显式检查 f_fstypename[4] == '\0'，确保是精确的 "apfs" 四字符，不是以 "apfs" 为前缀的其他字符串 |
| EBUSY 重试语义不明确 | 给出调用点伪代码：最多重试 1 次（即最多调用本检查函数 2 次），不无限循环；重试仅针对"未挂载判定后、首次挂载前发生并发挂载"这一具体竞态窗口 |

## 待 SOURCE 阶段确认的开放项（延续自 v3，仍未解决，本次未处理）

- f_fstypename 字段的确切类型和大小（本文档假设是固定字符数组，需要在 SOURCE 阶段核对 struct vfsstatfs 定义确认下标访问 [4] 不越界）。
- UUID 校验是否已被 resolver 本身的 IOMedia UUID matching 间接覆盖（v3 遗留问题，未解决）。

## 核验范围声明

本文档核实了 vn_getpath_fsenter/vn_getpath_fsenter_with_parent 的真实签名（直接读取 bsd/sys/vnode.h:1641-1667 和 bsd/vfs/vfs_subr.c:2734,2770），确认两者均需 vnode 输入，据此判定 v3 的路径规范化方向本身是错误的，不只是函数名拼写错误——因此 v4 选择删除该步骤而不是替换成另一个 API。本文档由 coordinator（产出 v1/v2/v3 的同一执行体）撰写，按裁决隔离原则，v4 在进入 SOURCE 之前仍需至少一次独立核验。

本文档只新建，未修改任何既有文件，未运行构建/测试/git 写操作/设备命令。
