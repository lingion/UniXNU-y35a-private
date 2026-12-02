# Data mount 幂等设计 v4 独立核验（xcheck）

日期：2026-12-02
被核验对象：`docs/design/data-mount-resolver-v2-idempotency-v4-20261202.md`（113 行，下文简称 v4）
核验者：独立审计执行体（非 v1/v2/v3/v4 作者）
参考树：`xnu-ios12/repo` @ `494ffe1c29d37ca720c37328feb83069c9641b67`（`git rev-parse HEAD` 直接读取确认）
裁决隔离声明：本报告不采信任何前序核验结论；每条结论均来自本会话直接读取的文件与行号。

**最终裁决：CONFIRMED-WITH-FIXES**

机制与引用计数经逐路径核对**可证明正确且无泄漏**，v1/v2/v3 的三个致命缺陷确实已被真实修复（不是"声称修复"）。但 v4 仍有 4 项必须先补的未声明前提/事实错误，另有 4 项需记录的精度问题。按项目规则 5（"premise has an unstated assumption ⇒ CONFIRMED-WITH-FIXES at best"），不判 CONFIRMED。

---

## 0. 先纠正本会话自身的一次工具误用（透明性）

核验过程中我曾两次误用 `rg -r`（`-r` 是 replace，不是 recursive），产生了两段被替换污染的 grep 输出。这两段输出**未被采信**，相关结论已用 `grep -rn` / `rg -n` 重新取证据。本报告中出现的每条引用均来自修正后的读取。

---

## 1. 逐项核验：(1) v4 代码块中的全部函数是否存在、签名是否匹配

| v4 假定 | 真实定义 | 真实声明 | 返回类型 | 结论 |
|---|---|---|---|---|
| `vfs_getvfs_by_mntonname(char *)` | `bsd/vfs/vfs_subr.c:1279` | `bsd/sys/mount.h:1275`（**在 `#ifdef KERNEL_PRIVATE` 内**，块起点 `mount.h:1270`） | `struct mount *` / `mount_t` | **CONFIRMED** |
| `vfs_busy(mount_t, int)` | `bsd/vfs/vfs_subr.c:914` | `bsd/sys/mount.h:1199` | `int`（0 成功 / 非 0 失败） | **CONFIRMED** |
| `LK_NOWAIT` | — | `bsd/sys/mount.h:1186`：`#define LK_NOWAIT 1` | 宏 | **CONFIRMED** |
| `mount_iterdrop(mount_t)` | `bsd/vfs/vfs_subr.c:849` | `bsd/sys/mount_internal.h:459`（**仅私有头**） | `void` | **CONFIRMED**（但见 FIX-3） |
| `vfs_unbusy(mount_t)` | `bsd/vfs/vfs_subr.c:959` | `bsd/sys/mount.h:1207` | `void` | **CONFIRMED** |
| `vfs_devvp(mount_t)` | `bsd/vfs/kpi_vfs.c:793` | `bsd/sys/mount.h:1277`（KERNEL_PRIVATE 内） | `vnode_t`（带 iocount，失败返回 `NULLVP`） | **CONFIRMED** |
| `vnode_specrdev(vnode_t)` | `bsd/vfs/kpi_vfs.c:1578`，函数体 `return vp->v_rdev;`（`kpi_vfs.c:1580`） | `bsd/sys/vnode.h:998` | `dev_t` | **CONFIRMED** |
| `vnode_put(vnode_t)` | `bsd/vfs/vfs_subr.c:4638` | `bsd/sys/vnode.h:1543` | `int`（v4 当语句用，合法） | **CONFIRMED** |
| `strncmp` | 汇编实现 `osfmk/arm/strncmp.s`（NUL 终止语义，见文件头注释） | `osfmk/libsa/string.h:81` | `int` | **CONFIRMED** |
| `EBUSY` | — | `bsd/sys/errno.h:108`：`16` | 宏 | **CONFIRMED** |

`vfs_devvp` 的 iocount 契约是真实的：`kpi_vfs.c:797` 的 `if ((vp != NULLVP) && (vnode_get(vp) == 0))` —— 成功返回必带 iocount，失败（`NULLVP` 或 `vnode_get` 失败）**不带** iocount。v4 第 58 行无条件 `vnode_put` 只在非 NULL 分支执行，正确。

`vfs_getvfs_by_mntonname` 的参数是 `char *`（非 `const char *`），v4 第 41 行的 `(char *)path` 强制转换是必要的。该函数内部只在 `vfs_subr.c:1286` 用 `strncmp(..., path, sizeof(...))` **只读**路径，不写回，因此抛弃 const 在这里是安全的。

---

## 2. 逐项核验：(2) busy / iterref / vnode_put 引用计数状态机

### 2.1 `vfs_getvfs_by_mntonname` 的 iterref 契约

`vfs_subr.c:1284-1297` 原文顺序：

- `1284` `mount_list_lock();`
- `1285` `TAILQ_FOREACH(mp, &mountlist, mnt_list) {`
- `1286-1287` `if (!strncmp(mp->mnt_vfsstat.f_mntonname, path, sizeof(mp->mnt_vfsstat.f_mntonname))) {`
- `1289` `if (mount_iterref(retmp, 1)) {` → 失败（正在 drain）时
- `1290-1291` `retmp = NULL;`
- `1296-1297` `mount_list_unlock(); return retmp;`

`mount_iterref`（`vfs_subr.c:811-827`）：`mnt_iterref < 0` 时返回 1 且**不**自增（`818-819`）；否则 `mp->mnt_iterref++`（`821`）。`mount_iterdrop`（`vfs_subr.c:849-855`）**无条件** `mp->mnt_iterref--`。

**结论：非 NULL 返回 ⟹ 恰好持有一个 iterref ⟹ 调用方必须 `mount_iterdrop` 且只能一次。** v4 在第 47 行（busy 失败）和第 50 行（busy 成功）各 drop 一次，两条路径互斥，无重复 drop。**CONFIRMED。**

### 2.2 `vfs_busy` 的 busy/unbusy 契约

`bsd/sys/mount.h:1194-1196` 的 KPI 文档原文：`"A successful vfs_busy() must be followed by a vfs_unbusy() to release the lock on the mount."` 以及 `"@return 0 for success, with a lock held; an error code otherwise, with no lock held."`

`vfs_subr.c:914-953` 实现与此一致：失败出口 `918`、`926`、`937` 全部在 `return` 前 `mount_unlock`（或直接未加锁），不持有 rwlock；成功出口 `952 return 0` 时持 `lck_rw_lock_shared`（`942`）。`vfs_unbusy`（`vfs_subr.c:959-962`）唯一动作是 `lck_rw_done(&mp->mnt_rwlock)`。

**结论：v4 第 46-49 行在 busy 失败时只 `mount_iterdrop`、不 `vfs_unbusy`，正确；第 71 行成功路径才 `vfs_unbusy`，正确。CONFIRMED。**

### 2.3 顺序与内核自身的惯用法一致（不是自创）

三处独立内核例证，均为"先 busy、再 iterdrop"：

- `bsd/vfs/vfs_subr.c:5687-5690`（`mount_lookupby_volfsid`）：`vfs_busy(mp, LK_NOWAIT)` → `mount_iterdrop(mp)`
- `bsd/nfs/nfs_subs.c:3617-3618`：`error = vfs_busy(mp, LK_NOWAIT); mount_iterdrop(mp);`
- `bsd/vfs/kpi_vfs.c:3056-3057`：`error = vfs_busy(mp, LK_NOWAIT); mount_iterdrop(mp);`

v4 的 `41→46(busy)→47/50(iterdrop)` 与该惯用法**逐字同构**。**CONFIRMED。**

### 2.4 全部返回路径枚举（泄漏审计）

| 路径 | 行 | 持有资源 | 释放 | 泄漏 |
|---|---|---|---|---|
| A：未挂载 | `42-44` | 无（`existing_mp == NULL`，getvfs 未给 iterref） | — | **无** |
| B：busy 失败 | `46-49` | 1 iterref | `47` iterdrop | **无** |
| C：devvp 为 NULL | `52-56` | 1 iterref（已 `50` 释放）+ 0 iocount（`vfs_devvp` 失败不带 iocount，`kpi_vfs.c:797`） | `54` unbusy | **无** |
| D：正常比较 | `57-72` | 1 iterref（`50`）+ 1 iocount | `58` vnode_put、`71` unbusy | **无** |

**结论：四条返回路径全部无 iterref 泄漏、无 iocount 泄漏、无 busy 泄漏。v2 缺陷 #1（`vfs_devvp` 上 `vnode_put` 泄漏/漏 put）与缺陷 #2（比较不存在的 `resolved_data_devvp` 而非真实 `dev_t`）在本版本中确已按源码语义修复。CONFIRMED。**

---

## 3. 逐项核验：(3) `f_fstypename` 与 `struct vfsstatfs` 布局

v4 第 106 行把"字段确切类型和大小"列为**待确认开放项**。本核验**关闭该项**：

- `struct vfsstatfs` 定义：`bsd/sys/mount.h:164-181`，被 `#pragma pack(4)`（`mount.h:162`）与 `#pragma pack()`（`mount.h:183`）包裹。
- 字段：`mount.h:176` `char f_fstypename[MFSTYPENAMELEN];` —— **是固定长度字符数组，不是指针**。
- 宽度：`mount.h:95` `#define MFSTYPENAMELEN 16 /* length of fs type name including null */`。对照组 `mount.h:94` `#define MFSNAMELEN 15`（不含 null）。v4 用的是 `vfsstatfs`，取 `MFSTYPENAMELEN`，即 **16**。
- 相邻字段确认不是柔性数组/变长：`mount.h:177` `char f_mntonname[MAXPATHLEN];`、`mount.h:178` `char f_mntfromname[MAXPATHLEN];`。

**结论：`f_fstypename[4]` 下标访问在 `MFSTYPENAMELEN == 16` 下不越界，v4 第 62 行的 NUL 检查是合法内存访问。CONFIRMED。**

### 3.1 但 v4 对这项检查的**必要性**描述不准确（DEFECT-4，轻微）

`f_fstypename` 由 `strlcpy(mp->mnt_vfsstat.f_fstypename, vfsp->vfc_name, MFSTYPENAMELEN)` 写入，两处：`bsd/vfs/vfs_syscalls.c:772` 与 `bsd/vfs/vfs_subr.c:1031`。`strlcpy` 保证 NUL 终止。

`strncmp(a, "apfs", 16)`：第二个实参的字面量在第 4 字节是 `'\0'`，`strncmp` 在遇到首个串的 NUL 时终止比较。因此 `a[4] != '\0'` 会使比较在 index 4 返回非 0。即：

> `strncmp(f_fstypename, "apfs", sizeof(f_fstypename)) == 0` **已经蕴含** `f_fstypename[4] == '\0'`。

ARM 实现语义确认：`osfmk/arm/strncmp.s` 文件头注释原文 `"Returns zero if the two NUL-terminated strings s1 and s2 are equal up to n characters."`，且首字节循环 `cmp r3, #1 / cmphs r3, ip / bne L_earlyReturn` 在 NUL 与不等时提前返回。

所以 v4 第 62 行的显式 `[4] == '\0'` 是**冗余但无害**。v4 表（第 101 行）称它"确保是精确的 apfs 四字符，不是以 apfs 为前缀的其他字符串"——该目标已由 `strncmp` 的 NUL 语义自动达成，额外检查不提供新保证。内核自身在同类场景就是这么用的：`vfs_syscalls.c:1753` `if (strncmp(mp->mnt_vfsstat.f_fstypename, "hfs", sizeof("hfs")) != 0)`，`vfs_syscalls.c:1090` 同型。**保留或删除均可，但不能把它描述成"新增的严格性"。**

---

## 4. 逐项核验：(4) 有限重试调用契约

v4 第 79-92 行的伪代码（位于注释块内，本身不可编译，是契约说明）：

迭代展开：
- `attempt=0`：check。返回 `1`→`return 0`；返回 `EBUSY`→`return EBUSY`；返回 `0`→`do_actual_mount`。mount 成功→`return 0`；返回非 EBUSY→`return rc`；返回 EBUSY→`attempt=1`，条件 `1 < 2` 真，继续。
- `attempt=1`：同上。若再次 mount EBUSY→`attempt=2`，条件 `2 < 2` 假，退出→`return EBUSY`。

**最大 2 次 check、最大 2 次 mount、最多 4 个末端返回点，无环依赖，有界。CONFIRMED（无无界循环）。**

**busy/unbusy 配对不因重入而失配**：check 函数自身在第 46 行 busy、在 `54`/`71` 两个出口释放，是自包含的；重试只是再次整体进入函数，每次进入都配对自洽。v4 也不缓存 `existing_mp` 跨调用。**CONFIRMED。**

### 4.1 但"`vfs_busy(LK_NOWAIT)` 不阻塞"这一隐含假设不成立（DEFECT-2）

v4 第 28 行把 `EBUSY` 定义为"并发状态下无法安全判定"，第 102 行称重试仅覆盖"未挂载判定后、首次挂载前发生并发挂载"这一窗口。这暗示 `vfs_busy(LK_NOWAIT)` 会立即返回。

源码显示 `LK_NOWAIT` **只**短路 `MNT_LUNMOUNT` 分支：

- `vfs_subr.c:923-927`：`if (mp->mnt_lflag & MNT_LUNMOUNT) { if (flags & LK_NOWAIT || ...) { mount_unlock(mp); return ENOENT; } }` —— 这里是 NOWAIT 生效点。
- `vfs_subr.c:940-942`：`mount_unlock(mp); lck_rw_lock_shared(&mp->mnt_rwlock);` —— 这是**无条件阻塞**的共享获取，位于 NOWAIT 检查**之后**。

反证：`dounmount` 在 `bsd/vfs/vfs_syscalls.c:2073` `lck_rw_lock_exclusive(&mp->mnt_rwlock)`，而在那之前 `2040` 已置 `MNT_LUNMOUNT`，所以 unmount 路径会被 NOWAIT 拦住。但 `mount_common` 的 **update** 分支在 `vfs_syscalls.c:636` `lck_rw_lock_exclusive(&mp->mnt_rwlock)`，此时 `MNT_LUNMOUNT` **未**置位（update 的 LUNMOUNT 检查在 `630-634` 且仅用于提前 EBUSY）。因此一次并发的 `mount -u` 会让 `vfs_busy(mp, LK_NOWAIT)` 在 `vfs_subr.c:942` 上阻塞。

在 pre-launchd、单线程引导场景下这条是理论问题（`load_init_program` 由 `bsd_ast()` 首个进程触发，`kern_exec.c:5341-5344` 注释说明），但**v4 不能声称该检查是纯非阻塞判定**。必须显式写明。

### 4.2 `vfs_busy` 失败返回的是 `ENOENT`，不是 `EBUSY`（DEFECT-6，精度）

`vfs_subr.c:917-918`（`MNT_LDEAD`）与 `vfs_subr.c:924-927`（`LK_NOWAIT` 且 `MNT_LUNMOUNT`）均 `return ENOENT`。`bsd/sys/errno.h:91` `#define ENOENT 2`。

v4 第 46 行 `if (vfs_busy(existing_mp, LK_NOWAIT) != 0)` 后统一 `return EBUSY`（第 48 行）——**归一化映射，机制上安全**（fail-closed，不误判为"已挂载一致"）。但后果是：一个正在被 unmount 的挂载点（`MNT_LDEAD`）会被映射成 `EBUSY`，而调用方契约第 85 行 `if (rc == EBUSY) return EBUSY;` 使其**终结**而非重试。也就是说"有限重试"实际只覆盖"check 返回 0 → mount"这一窗口，**不覆盖** busy 窗口。这符合 v4 第 102 行的自我限定，但必须在返回值语义里写清"EBUSY 是合并类别，调用方不得据此区分原因"。

---

## 5. 逐项核验：(5) `MNT_RDONLY` 与 `mnt_flag` 语义

- `MNT_RDONLY` 值：`bsd/sys/mount.h:288` `#define MNT_RDONLY 0x00000001 /* read only filesystem */`。
- `mnt_flag` 类型：`bsd/sys/mount_internal.h:117` `uint32_t mnt_flag;`。
- v4 第 63 行 `is_writable = (existing_mp->mnt_flag & MNT_RDONLY) == 0;` 与内核对同一判定的**逐字等价**实现：`bsd/vfs/kpi_vfs.c:486-489`
  ```
  vfs_isrdonly(mount_t mp)
  {
      return mp->mnt_flag & MNT_RDONLY;
  }
  ```
  **CONFIRMED（语义正确）。**

### 5.1 直接读字段 vs `vfs_flags()`：两者对 MNT_RDONLY 等价

`vfs_flags`（`kpi_vfs.c:449-452`）返回 `mp->mnt_flag & (MNT_CMDFLAGS | MNT_VISFLAGMASK)`。`mount.h:337` 的 `MNT_VISFLAGMASK` 首项即 `MNT_RDONLY`。所以 `vfs_flags(mp) & MNT_RDONLY` 与 `mp->mnt_flag & MNT_RDONLY` 同值。v4 用裸字段访问不仅正确，而且与 `vfs_isrdonly` 的实现一致。**无缺陷。**

### 5.2 未加 mount_lock 读 `mnt_flag` 是否安全

`vfs_isrdonly` 本身也不加锁（`kpi_vfs.c:488`）。更关键的是：v4 在 `vfs_busy` 成功之后读该字段，此时持有 `mnt_rwlock` 的共享模式；所有改 `MNT_RDONLY` 的路径都持排他模式（`mount_common` 首次挂载在 `vfs_syscalls.c:796` 于 `mount_list_add`（`1075`）之前完成，update 分支在 `vfs_syscalls.c:636` 持排他）。因此 `MNT_RDONLY` 在 busy 期间稳定。**CONFIRMED。**

---

## 6. 已裁决缺陷清单

### FIX-1（必须修）：`mnt_devvp` 可能为 `NULLVP` —— v4 未声明的核心前提

`mnt_devvp` 的**全部**写入点（本会话穷举）：

- `bsd/vfs/vfs_syscalls.c:936` `mp->mnt_devvp = devvp;`
- `bsd/vfs/vfs_subr.c:1119` `mp->mnt_devvp = rootvp;`
- `bsd/vfs/vfs_subr.c:1137` `mp->mnt_devvp = rootvp;`

`vfs_syscalls.c:936` 被包在 `vfs_syscalls.c:842-843` 的条件里：

```
842: if (vfsp->vfc_vfsflags & VFC_VFSLOCALARGS &&
843:     !(internal_flags & KERNEL_MOUNT_SNAPSHOT)) {
```

也就是说：**若 APFS 未声明 `VFC_VFSLOCALARGS`，或该挂载是 snapshot 挂载，`mnt_devvp` 保持 `bzero`（`vfs_syscalls.c:746`）后的 `NULLVP`，`vfs_devvp` 返回 `NULLVP`（`kpi_vfs.c:797`），v4 第 53-56 行将恒返回 `EBUSY`。**

后果：`/private/var` 每次引导都被判为 CONFLICT，调用方按 v4 契约第 85 行立即返回 EBUSY，`native-y35a-data-mount-v1.patch` 的调用点随后 panic。这不是"偶尔失败"，是**该设备上恒定失败**。

本参考树**不含 APFS 源码**（`ls bsd/ | grep -i apfs` 无输出；`find . -maxdepth 3 -iname "*apfs*"` 无输出），因此该前提在本树内**不可证**。v4 第 104-107 行"待 SOURCE 阶段确认的开放项"只列了 `f_fstypename` 与 UUID 覆盖，**未列此项**。按规则 5，这是未声明前提 → 至少 CONFIRMED-WITH-FIXES。

（旁注：`docs/design/RISK-apfs-mnt-devvp-null-20261202.md` 已由协调者在 14:50 建立，晚于 v4 的 14:22，故 v4 遗漏可理解，但作为 v4 的裁决必须登记。）

### FIX-2（必须修）：`vfs_busy(LK_NOWAIT)` 并非无条件非阻塞

见 §4.1。证据：`vfs_subr.c:942` `lck_rw_lock_shared` 在 `vfs_subr.c:924` 的 NOWAIT 检查之后无条件执行；`vfs_syscalls.c:636` 的 update 路径持排他锁且不置 `MNT_LUNMOUNT`。v4 第 28/102 行的措辞必须改为"不等待 unmount 完成，但仍可能在并发 update 的排他 rwlock 上阻塞"。

### FIX-3（必须修）：编译闭包未声明

`vfs_getvfs_by_mntonname`（`mount.h:1275`）与 `vfs_devvp`（`mount.h:1277`）都在 `#ifdef KERNEL_PRIVATE`（`mount.h:1270` 起）之内；`mount_iterdrop` 只在 `bsd/sys/mount_internal.h:459` 声明，**不在** public KPI 头。

现状可编译，但**仅因为**落点在 `bsd/kern/kern_exec.c`：该文件已 `#include <sys/mount_internal.h>`（`kern_exec.c:94`）与 `#include <sys/vnode_internal.h>`（`kern_exec.c:95`），且 `bsd/sys/mount_internal.h:85` 又 `#include <sys/mount.h>`；`-DKERNEL_PRIVATE` 由 `makedefs/MakeInc.def:100` 全局给出。`strncmp` 经 `kern_exec.c:118` 的 `<libkern/libkern.h>` → `bsd/libkern/libkern.h:75` `<string.h>` → `osfmk/libsa/string.h:81` 可见。

v4 全文**未写落点文件**。若该函数被放进 IOKit BSD 层（如 `iokit/bsddev/IOKitBSDInit.cpp`，那是 `native-y35a-resolve_apfs_volume` 所在处），上述三个符号全部不可见。必须把"必须位于 `bsd/kern/kern_exec.c`（或等价已包含 `mount_internal.h` 的 BSD 文件）"写进合同。

### FIX-4（必须修）："唯一调用点"这一前提与工作树事实不符

v4 第 16 行与第 24-25 行把前提固化为"当前唯一调用点传入字面量 `/private/var`"。实测：

- `patches/xnu/native-y35a-data-mount-v1.patch` 含 `copyout("/private/var", request.path, 13)` 与 `vnode_lookup("/private/var", 0, &dataRoot, vfs_context_current())`；但该文件**不在任何 series 中**（`grep -rn "native-y35a-data-mount" --include=series .` 无输出），且 `patches/xnu/ln-v1.patch`、`patches/xnu/ln.patch` **均不存在**（`find` 与 `git ls-files` 均为空）。
- `patches/xnu/offline-owner-systemos-mount.patch:240` 也有 `(error = copyout("/private/var", request.path, 13))`，`:247` 也有 `vnode_lookup("/private/var", 0, &data_root, vfs_context_current())`，由 `XNU_OWNER_DATA_MOUNT` 守卫（patch:180、patch:288），且该 patch **在活跃 series 中**：`profiles/arch/arm64/patches/xnu/series:41`。

结论：**"路径是编译期字面量"这一属性对两个 in-tree 调用者都成立**（所以 v4 的机制仍然站得住），但**"唯一调用点"不成立**。这有两层影响：(a) v4 的前提陈述应改为"任意调用者都必须是编译期字面量；本树内已知两个符合该属性的调用者"；(b) 两个调用者若同时启用，幂等检查会真正发挥作用（返回 `1` = 已挂载一致），这本身是正确行为，但设计文档必须承认这是真实存在的双调用者场景，而不是"本场景不存在"的过度设计论证。同时 `tests/test_y35a_data_resolver_source_contract.py:9` 指向 `patches/xnu/native-y35a-data-mount-v1.patch`，与该 patch 不在 series 的现状不一致，属独立的追踪性问题，需另一任务处理。

### FIX-5（必须修，可立即关闭）：`f_fstypename` 开放项已可关闭

见 §3。`char[MFSTYPENAMELEN=16]`（`mount.h:95`、`mount.h:176`），`[4]` 在界内。v4 第 106 行应删除该开放项并写入结论。同时修正第 101 行对 `[4]=='\0'` 的"新增严格性"描述（见 §3.1）。

### FIX-6（应记录）：`vfs_getvfs_by_mntonname` 返回 NULL 的语义是二义的

`vfs_subr.c:1289-1291`：正在 drain 的挂载点（`mnt_iterref < 0`）也会令函数返回 `NULL`，与"未挂载"不可区分。v4 第 42-44 行把二者都映射为"返回 0 = 走首次挂载"。

该二义性最终是**良性**的：随后的真实 `mount()` 会在 `prepare_coveredvp` 被拦住——`vfs_syscalls.c:1290-1292`
```
1290: if (ISSET(vp->v_flag, VMOUNT) && (vp->v_mountedhere != NULL)) {
1291:     error = EBUSY;
```
，`dounmount` 在 `vfs_syscalls.c:2158-2159` 之前 `v_mountedhere` 仍非 NULL。因此最坏结果是 mount 返回 EBUSY，被 v4 重试契约有界处理，fail-closed。但 v4 应显式写明这一点，否则读者会误以为 `return 0` 等价于"确证未挂载"。

### FIX-7（应记录）：`/private/var` 是否为真实目录（非符号链接）是未声明的第三前提

若 `/private/var` 是符号链接，`mount_common` 记录的 `f_mntonname` 来自 `vfs_syscalls.c:773` 的 `cnp->cn_pnbuf`，而 `cn_pnbuf` 在 `vfs_lookup.c:1590-1601` 的 symlink 展开中被重写为展开后路径。此时后续 `vfs_getvfs_by_mntonname("/private/var")` 查不到（mountlist 里存的是展开后的目标路径）→ 判定"未挂载"→ 再次 mount 被 `VMOUNT && v_mountedhere` 拦成 EBUSY。仍 fail-closed，但设计文档不能声称"字面量契约"足以保证查找命中。

构建侧对**镜像**做了约束：`scripts/ci/build_y35a_data_apfs_seed.py:118-119`
```
118: if path.is_symlink() or not path.is_dir():
119:     raise ValueError("private/var must not traverse a symlink; both path components must be real directories")
```
但这约束的是构建输入的 System 源树，**不约束运行时的 System 卷**。该前提需单独登记为未验证项。

### FIX-8（可忽略，仅记录）：`NULL` vs `NULLVP`、`vnode_put` 返回值

v4 用 `existing_devvp == NULL`（第 53 行）而非内核惯用的 `NULLVP`（`bsd/sys/vnode.h:809` `#define NULLVP ((struct vnode *)NULL)`）。语义完全相同，仅为风格不一致。`vnode_put` 返回 `int`（`vnode.h:1543`），v4 作语句调用丢弃返回值，合法。

---

## 7. v4 对前序裁决的修复是否真实（对抗性复核）

| 前序缺陷 | v4 是否真修 | 证据 |
|---|---|---|
| v1：`vnode_lookup` with FOLLOW 跨挂载点 | **真修** | v4 改用 `vfs_getvfs_by_mntonname`（`vfs_subr.c:1279`），直接遍历 mountlist（`1285`），不经 namei，不触发 mountpoint crossing |
| v2 #1：`vfs_devvp` 上 `vnode_put` 泄漏 | **真修** | `kpi_vfs.c:797` 证明 iocount 契约；v4 第 53-56 行 NULL 分支不 put、第 58 行非 NULL 分支 put，全路径平衡（见 §2.4） |
| v2 #2：比较不存在的 `resolved_data_devvp` | **真修** | 改用真实 `vnode_specrdev` → `vp->v_rdev`（`kpi_vfs.c:1580`）得到真实 `dev_t` |
| v2 #3：NULL 检查与 mount 之间 TOCTOU | **部分修** | busy 消除了 mountlist 层面的 TOCTOU；但 `return 0` 与真实 mount 之间仍有窗口，靠有界重试 + `prepare_coveredvp`（`vfs_syscalls.c:1290`）兜底。契约第 76 行承认该窗口。**可接受，但 FIX-6 的二义性必须写明** |
| v2 #4：缺路径规范化 | **以契约替代** | v4 第 16 行显式声明前提。前提对两个 in-tree 调用者成立（FIX-4），但"唯一"表述错误；且符号链接前提未声明（FIX-7） |
| v2 #5：缺 busy/unbusy | **真修** | §2.2、§2.3 |
| v2 #6：缺 APFS 类型不匹配检查 | **真修** | 第 60-62 行 `f_fstypename` 比较，字段 `char[16]` 合法（§3）。附加 `[4]=='\0'` 冗余但无害（§3.1） |
| v3：引用不存在的 `vn_getpath_fsenter_with_leaf` | **真修（且方向论证正确）** | 全树 `rg "vn_getpath_fsenter_with_leaf"` **零命中**；真实存在的是 `vnode.h:1652` `int vn_getpath_fsenter(struct vnode *vp, char *pathbuf, int *len);` 与 `vnode.h:1667` `int vn_getpath_fsenter_with_parent(struct vnode *dvp, struct vnode *vp, char *pathbuf, int *len);`，实现分别在 `vfs_subr.c:2734`、`vfs_subr.c:2770`。两者签名均以 `struct vnode *` 为输入，确为 vnode→path 方向，v4 判定 v3 方向错误成立 |

v4 自身引用的行号（第 5-6、12、111 行的 `bsd/sys/vnode.h:1641-1667`、`bsd/vfs/vfs_subr.c:2734,2770`、`bsd/vfs/vfs_subr.c:1279`）**逐条核对全部准确**。这是 v4 相对 v3 的实质改进：引用不再是凭空构造的。

---

## 8. 核验范围与未验证项（严格遵守"不猜"）

**本报告直接读取并引用的文件**：`bsd/vfs/vfs_subr.c`、`bsd/vfs/vfs_syscalls.c`、`bsd/vfs/kpi_vfs.c`、`bsd/vfs/vfs_lookup.c`、`bsd/sys/mount.h`、`bsd/sys/mount_internal.h`、`bsd/sys/vnode.h`、`bsd/sys/vnode_internal.h`、`bsd/sys/errno.h`、`bsd/sys/systm.h`、`bsd/kern/kern_exec.c`、`bsd/libkern/libkern.h`、`osfmk/libsa/string.h`、`osfmk/kern/locks.h`、`osfmk/arm/strncmp.s`、`makedefs/MakeInc.def`、`bsd/nfs/nfs_subs.c`、`bsd/vfs/vfs_bio.c`、`security/mac_vfs.c`；工作树内 `patches/xnu/native-y35a-data-mount-v1.patch`、`patches/xnu/offline-owner-systemos-mount.patch`、`profiles/arch/arm64/patches/xnu/series`、`scripts/ci/build_y35a_data_apfs_seed.py`、`tests/test_y35a_data_resolver_source_contract.py`。

**UNVERIFIED（本报告明确不下结论）**：
1. **APFS 是否声明 `VFC_VFSLOCALARGS`** —— 本参考树无 APFS 源码，无法从源码判定。这是 FIX-1 的根，决定 v4 是否在真机上恒定 fail-closed。需 APFS kext 二进制或真机 `mount`/`ioreg` 证据。
2. **iOS 上 `/private/var` 是否为独立挂载点、是否为符号链接** —— 见 FIX-7。需真机证据。
3. **`dev_t` 粒度是否足以区分 System 与 Data 卷** —— `mnt_devvp` 粒度取决于 `mount()` 的 devpath（`vfs_syscalls.c:842-846`、`936`），取决于 resolver 命中的 IOMedia 层级。源码层面无法闭合。
4. **`f_fstypename` 是否可能被 `MNTK_TYPENAME_OVERRIDE` 改写为 `"apfs"` 以外的值**：`mount_internal.h:249` 定义了该 kern flag，`vfs_syscalls.c:10884` 会置位。本树内未见对 `/private/var` 设置该 override 的路径，但我**未穷举所有 setter**，故标注为未完全验证；若存在 override，`is_apfs` 检查可能误判。
5. **`vfs_busy` 在 `LK_NOWAIT` 下的阻塞是否为真机可观测问题** —— 逻辑上成立（§4.1），但触发需要并发 update mount，pre-launchd 阶段实际不可能发生。属理论精度问题，非实际 failure。

---

## 9. 裁决

**CONFIRMED-WITH-FIXES。**

理由分层：

- **机制层面 CONFIRMED**：v4 使用的 8 个函数全部真实存在，签名与返回类型与假定一致（§1）；引用计数状态机在四条返回路径上可证明无泄漏（§2.4）；`f_fstypename` 是 `char[16]`，`[4]` 索引合法（§3）；`MNT_RDONLY` 用法与 `vfs_isrdonly` 逐字等价（§5）；调用约定有界（§4）。v1/v2/v3 的致命缺陷确已修复（§7）。
- **不能判 CONFIRMED**：v4 有 4 项必须先补的缺口 —— `mnt_devvp` 可能为 NULL 这条**未声明的核心前提**（FIX-1，本树内不可证）、`vfs_busy(LK_NOWAIT)` 非阻塞这一**错误隐含假设**（FIX-2）、**编译闭包未指定落点**（FIX-3）、**"唯一调用点"与工作树事实不符**（FIX-4）。
- **不判 REFUTED**：没有任何一处引用了不存在的函数、不存在的字段、或方向错误的 API；所有 v4 自报行号经核对准确；状态机无泄漏。这与 v3（引用不存在的 `vn_getpath_fsenter_with_leaf`）有本质区别。

进入 SOURCE 前必须完成 FIX-1 至 FIX-5；FIX-6 至 FIX-8 应写入 v5 文档。FIX-1 的答案（APFS 是否设置 `mnt_devvp`）若为否，则整个 `vfs_devvp` 路径不可用，v4 的 `dev_t` 一致性判定需要换方案，届时本裁决应重新评估。

---

本文档只新建，未修改任何既有文件（除按指令在 `docs/coordination/claude-codex-sync/LOG.md` 追加一条裁决记录），未运行构建、测试、`git apply` 或任何设备命令。
