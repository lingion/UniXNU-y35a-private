# 关键事实：项目现有的 Data mount 验证全部是 mock，从未接触真实 APFS

日期：2026-12-02
意义：这把"devvp/dev_t 风险"从"待核实"变成"已知无法从现有证据回答"，是当前最重要的状态判断。

## 直接证据

`REF scripts/check-native-data-mount-path.py`（本会话直接读取全文）——它是项目里检查 `native_owner_data_prepare()` 的宿主脚本。关键内容：

1. **脚本自己的 docstring 写明**：
   > "Host-check the actual native Data mount decision path with API fault injection.
   > **The API stand-ins do not execute APFS or qualify hardware integration.**"

2. **所有内核 API 都被替换成桩函数**：
   ```c
   static int native_ram_block_volume_seed(...) { ... /* 返回硬编码 dev=42, /dev/disk2s1 */ }
   static int copyout(...) { ... }
   static int mount(proc_t p, struct mount_args *a, int32_t *result) { ... return 0; }
   static vnode_t vfs_devvp(mount_t m) { return m; }          /* 桩：直接返回入参 */
   static dev_t vnode_specrdev(vnode_t v) { return scenario==5?43:42; }  /* 桩：硬编码 */
   static unsigned vfs_flags(mount_t m) { ... }                /* 桩：硬编码 */
   static struct statfs *vfs_statfs(mount_t m) { ... }         /* 桩：硬编码 "apfs" */
   ```

3. **脚本输出的 report.json 明确标注**：
   ```json
   {
     "passed": true,
     "cases": 9,
     "apis_mocked": true,
     "actual_apfs": false,
     "hardware_observed": false
   }
   ```

## 结论

**项目从未在真实 APFS 上验证过 `native_owner_data_prepare()`（以及现在 v1/v5 的同类逻辑）。** 它验证的只是"控制流在桩函数下是否按预期分支"，不是"真实 APFS 挂载后 `vfs_devvp` 是否返回有效 vnode""`vnode_specrdev` 得到的 dev_t 是卷级还是容器级""`f_fstypename` 是否真是 apfs"。

这意味着：

| 问题 | 状态 | 能否从现有证据回答 |
| --- | --- | --- |
| APFS 是否设置 `mnt_devvp` | **UNRESOLVED** | 不能。只有 mock。 |
| `dev_t` 是卷级还是容器级 | **UNRESOLVED** | 不能。只有 mock（硬编码 42）。 |
| iOS 上 `/private/var` 是挂载点还是符号链接 | **UNRESOLVED** | 不能。mock 里 `vnode_lookup` 直接返回假 vnode。 |
| `f_fstypename` 真实值 | **UNRESOLVED** | 不能。mock 硬编码返回 "apfs"。 |

## 这不是"设计不够好"，是"证据层级不够"

前 5 轮迭代（v1→v5）和 7 次独立核验，全部停留在**源码阅读 + 逻辑推演**层面。源码阅读能确认"代码写的是不是真的存在这个 API""控制流是否正确"，但**不能确认"真实 APFS 运行时这个 API 返回什么"**。后一类问题只有三种途径能回答：

1. **真机运行证据**（最直接）：在 Y35A 上 boot 到能挂载 `/private/var` 的阶段，抓 `mount` 输出或 `ioreg`/`vfs_statfs` 转储。
2. **APFS kext 二进制分析**：反汇编 `com.apple.filesystems.apfs`，看它的 `vfsops` 是否声明 `VFC_VFSLOCALARGS`、`mount` 时是否设置 `mnt_devvp`、卷的 BSD 设备命名粒度。
3. **已有的 iOS 设备证据**：如果项目历史上任何一次真机启动（哪怕是其他版本、哪怕是失败启动）留下了 mount 表或 ioreg 转储。

## 对项目当前状态的判断

按 GOAL.md 的状态机，Data resolver 现在处于 **DESIGN 阶段无法自行闭合** 的位置：
- 源码层面的设计（v5）已经做到能做的极限。
- 剩下的关键未知量全部需要 **SOURCE/BUILD/RUN 阶段** 才能获得（真机或 kext 二进制），而当前 `device_run_allowed=false`、TF 路线未闭合，无法上机。
- 继续迭代 v6、v7 只会重复推演已知的源码事实，**信息增益为零**，违反 GOAL.md "连续八次没有信息增益时，升级方法层级或记录暂不可行"的约束（本项已远超八次）。

## 建议的下一步（按优先级）

1. **优先获取 APFS 二进制证据**：如果本地有 iOS 12 IPSW 或 kernelcache，提取 APFS kext 反汇编，直接回答 `VFC_VFSLOCALARGS` 与 `mnt_devvp` 问题。这是唯一不需要设备就能推进的路径。
2. **查历史真机证据**：grep 所有 evidence/ 与 reboot-checkpoints/ 下的每一次启动日志，看是否有任何 mount 表快照。
3. **若 1、2 都无结果**：把 Data mount 子项标记为 `WAITING_FOR_DEVICE_EVIDENCE`，停止继续设计迭代，转向其他不依赖该未知量的工作（例如 TF/SD 路线的其它环节、或 P0 驱动的离线准备）。

## 核验范围声明

本文件直接读取了 `scripts/check-native-data-mount-path.py` 全文（包括 docstring、桩函数定义、report.json 字段），以及 `patches/xnu/offline-owner-systemos-mount.patch` 的 `native_owner_data_prepare` 实现。结论"项目从未在真实 APFS 上验证过"来自脚本自身的 `actual_apfs: false, hardware_observed: false` 声明，不是推测。

本文件只新建，未修改任何既有文件，未运行构建/测试/git 写操作/设备命令。
