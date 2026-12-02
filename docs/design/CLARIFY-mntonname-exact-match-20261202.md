# 澄清：`vfs_getvfs_by_mntonname` 的 `strncmp` 是精确匹配，不是前缀匹配

日期：2026-12-02
目的：纠正一个在 v4 审计过程中被提出的误读，避免后续设计基于错误前提。

## 被纠正的说法

v4 审计者（`75d904ea`）曾提出：

> "vfs_getvfs_by_mntonname compares strncmp(mp->mnt_vfsstat.f_mntonname, path, sizeof(...)) — so a prefix match! This means '/private/var' would match a mount whose mntonname is '/private/var/foo...' too... Also the reverse hazard: path='/private/var/foo' would match mount at '/private/var'!"

## 为什么这是误读

`strncmp(s1, s2, n)` 的语义（C 标准）：比较至多 n 个字符，**遇到任一字符串的 NUL 终止符后停止比较后续字符**。

具体到本场景，`vfs_getvfs_by_mntonname` 的代码（`REF bsd/vfs/vfs_subr.c:1286-1287`，直接读取）：

```c
if (!strncmp(mp->mnt_vfsstat.f_mntonname, path,
    sizeof(mp->mnt_vfsstat.f_mntonname))) {
```

逐例验证：

| 挂载点名 | 查询路径 | 比较过程 | 结果 |
| --- | --- | --- | --- |
| `/private` | `/private/var` | index 0-7 全等；index 8：挂载名 `\0` vs 查询 `/` | **不等**，返回非零 |
| `/private/var` | `/private/var` | 逐字节全等，index 12 双方均 `\0` | **相等**，返回 0 |
| `/private/var2` | `/private/var` | index 12：`2` vs `\0` | **不等** |
| `/private/var` | `/private/var2` | index 12：`\0` vs `2` | **不等** |
| `/private/var` | `/private/var/foo` | index 12：`\0` vs `/` | **不等** |

结论：**这是精确全路径匹配，两个方向都不会误命中。** 审计者把 `strncmp` 的"最多比较 n 字节"误当成"前缀即匹配"，忽略了 NUL 终止符的语义。

## 对设计的影响

- v4/v5 使用固定字面量 `"/private/var"` 做查询是**安全的**，不存在"误匹配父目录或子路径"的风险。
- 此前 v2 轮次中 `idempotency-v2-xcheck` 已经正确指出过这一点（"源码传入 sizeof(f_mntonname) 并比较 NUL，因此不会误命中"），v4 审计者的说法是**回退到已被推翻的错误结论**。本文件再次确认：以前的撤回是对的。
- 不需要为此添加任何额外校验（v3 曾提议的"额外比较长度"对精确匹配而言是冗余的，但保留也无害）。

## 仍需保留的真实风险

虽然路径匹配是精确的，但以下**不同**的问题仍然存在（不要混淆）：

1. **`/private/var` 是否真的是一次独立 mount 的挂载点**：在 iOS 上 `/private/var` 通常是真实挂载点，但也可能是符号链接到 `/var`。如果是符号链接而非挂载点，`vfs_getvfs_by_mntonname("/private/var")` 会返回 NULL（因为 mountlist 里没有这个路径），幂等检查会误判为"未挂载"，然后尝试挂载并失败。**这是需要核实的真实风险**，与 strncmp 语义无关。
2. **`dev_t` 能否区分同一 APFS 容器内的不同卷**：见 `RISK-devt-volume-identity-20261202.md`。
3. **APFS 是否设置 `mnt_devvp`**：见 `RISK-apfs-mnt-devvp-null-20261202.md`。

## 核验范围声明

本文件直接读取确认了 `vfs_getvfs_by_mntonname` 的实现（`vfs_subr.c:1279-1298`）与 `strncmp` 的标准语义（C89/C99 标准行为，非推测）。逐例推演是逻辑推导而非运行测试。未运行任何代码验证，但该推导不依赖任何平台特定行为，可由任何了解 C 标准库的读者复核。

本文件只新建，未修改任何既有文件，未运行构建/测试/git 写操作/设备命令。
